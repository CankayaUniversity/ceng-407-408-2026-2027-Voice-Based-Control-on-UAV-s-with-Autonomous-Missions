#include "VoiceCommandQueueRunner.h"

#include <utility>

#include "Commands/VoiceCommandFactory.h"
#include "MultiVehicleManager.h"
#include "Vehicle.h"

namespace {

constexpr int kPollIntervalMs = 100;
constexpr int kPostConditionTimeoutMs = 3000;
constexpr int kDefaultCompletionTimeoutMs = 60000;

QString commandDisplayName(const MissionIntent& intent)
{
    const QString summary = intent.displaySummary.trimmed();
    return summary.isEmpty() ? QStringLiteral("Voice") : summary;
}

}  // namespace

VoiceCommandQueueRunner::VoiceCommandQueueRunner(QObject* parent) : QObject(parent)
{
    _builder = [](const MissionIntent& intent) { return VoiceCommandFactory::create(intent); };

    _pollTimer.setInterval(kPollIntervalMs);

    _postConditionTimer.setSingleShot(true);
    _postConditionTimer.setTimerType(Qt::PreciseTimer);
    _postConditionTimer.setInterval(kPostConditionTimeoutMs);

    _completionTimer.setSingleShot(true);
    _completionTimer.setInterval(kDefaultCompletionTimeoutMs);

    (void) connect(&_pollTimer, &QTimer::timeout, this, &VoiceCommandQueueRunner::_evaluate);

    (void) connect(&_postConditionTimer, &QTimer::timeout, this, [this]() {
        const quint64 generation = _generation;
        const int index = _index;

        _evaluate();

        if (_running && _generation == generation && _index == index && !_postConditionSatisfied) {
            _fail(tr("%1 command is failed while executing").arg(commandDisplayName(_intents.at(_index))));
        }
    });

    (void) connect(&_completionTimer, &QTimer::timeout, this, [this]() {
        const quint64 generation = _generation;
        const int index = _index;

        _evaluate();

        if (_running && _generation == generation && _index == index) {
            _fail(tr("%1 command timed out before completion").arg(commandDisplayName(_intents.at(_index))));
        }
    });
}

void VoiceCommandQueueRunner::setCommandBuilder(CommandBuilder builder)
{
    if (!_running && builder) {
        _builder = std::move(builder);
    }
}

void VoiceCommandQueueRunner::setCompletionTimeout(int milliseconds)
{
    if (!_running && milliseconds > 0) {
        _completionTimer.setInterval(milliseconds);
    }
}

void VoiceCommandQueueRunner::start(const QList<MissionIntent>& intents, Vehicle* vehicle)
{
    if (_running) {
        return;
    }

    ++_generation;
    _intents = intents;
    _vehicle = vehicle;
    _index = 0;
    _running = true;

    if (!_vehicleAvailable()) {
        _fail(tr("Vehicle is not available"));
    } else if (_intents.isEmpty()) {
        _fail(tr("No commands to execute"));
    } else {
        _commands.reserve(_intents.size());
        for (_index = 0; _index < _intents.size(); ++_index) {
            auto command = _builder(_intents.at(_index));
            if (!command) {
                _fail(tr("Unsupported voice command or invalid parameters"));
                return;
            }
            QString reason;
            if (!command->checkSequencePreCondition(_vehicle, _index + 1 == _intents.size(), &reason)) {
                _fail(reason.isEmpty() ? tr("Command sequence precondition failed") : reason);
                return;
            }
            _commands.push_back(std::move(command));
        }
        _index = 0;
        _startNext();
    }
}

bool VoiceCommandQueueRunner::_vehicleAvailable() const
{
    MultiVehicleManager* manager = MultiVehicleManager::instance();

    return _vehicle && manager && manager->activeVehicle() == _vehicle;
}

void VoiceCommandQueueRunner::_startNext()
{
    if (!_running) {
        return;
    }

    if (!_vehicleAvailable()) {
        _fail(tr("Vehicle is not available"));
        return;
    }

    if (_index < 0) {
        _fail(tr("Invalid voice command queue index"));
        return;
    }

    if (_index >= _intents.size()) {
        _clear(false);
        emit sequenceFinished();
        return;
    }

    _command = std::move(_commands.at(_index));

    const quint64 generation = _generation;
    emit stepStarted(_index);

    if (!_running || generation != _generation) {
        return;
    }

    if (!_vehicleAvailable()) {
        _fail(tr("Vehicle is not available"));
        return;
    }

    // The previous step may have changed armed/flying/mode telemetry. Never
    // validate later commands against the state at approval time.
    QString preConditionReason;
    if (!_command->checkPreCondition(_vehicle, &preConditionReason)) {
        const QString message = preConditionReason.isEmpty()
                                    ? tr("Pre-condition of the command is not satisfied")
                                    : tr("Pre-condition of the command is not satisfied: %1").arg(preConditionReason);

        _fail(message);
        return;
    }

    const bool executed = _command->execute(_vehicle);
    if (!_running || generation != _generation) {
        return;
    }

    if (!executed) {
        _fail(tr("%1 command is failed while executing").arg(commandDisplayName(_intents.at(_index))));
        return;
    }

    if (!_command->hasPostCondition()) {
        _completeCurrentStep(generation);
        return;
    }

    _postConditionSatisfied = false;
    _postConditionElapsed.start();
    _postConditionTimer.start();
    _telemetryConnections.append(connect(_vehicle, &Vehicle::armedChanged, this, [this]() { _evaluate(); }));
    _telemetryConnections.append(connect(_vehicle, &Vehicle::flightModeChanged, this, [this]() { _evaluate(); }));
    _telemetryConnections.append(connect(_vehicle, &Vehicle::flyingChanged, this, [this]() { _evaluate(); }));
    _telemetryConnections.append(connect(_vehicle, &Vehicle::mavCommandResult, this, [this]() { _evaluate(); }));
    _pollTimer.start();

    _evaluate();
}

void VoiceCommandQueueRunner::_evaluate()
{
    if (!_running || !_command) {
        return;
    }

    if (!_vehicleAvailable()) {
        _fail(tr("Vehicle is not available"));
        return;
    }

    if (_command->isFailed(_vehicle)) {
        _fail(tr("%1 command is failed while executing").arg(commandDisplayName(_intents.at(_index))));
        return;
    }

    if (!_postConditionSatisfied) {
        if (_postConditionElapsed.elapsed() > kPostConditionTimeoutMs) {
            _fail(tr("%1 command is failed while executing").arg(commandDisplayName(_intents.at(_index))));
            return;
        }
        if (!_command->checkPostCondition(_vehicle)) {
            return;
        }

        _postConditionSatisfied = true;
        _postConditionTimer.stop();
        _completionTimer.start();
    }

    if (!_command->isCompleted(_vehicle)) {
        return;
    }

    _completeCurrentStep(_generation);
}

void VoiceCommandQueueRunner::_completeCurrentStep(quint64 generation)
{
    const int completedIndex = _index;
    _pollTimer.stop();
    _postConditionTimer.stop();
    _completionTimer.stop();
    _disconnectTelemetry();
    _command.reset();

    emit stepCompleted(completedIndex);
    if (!_running || generation != _generation) {
        return;
    }

    if (_index + 1 >= _intents.size()) {
        _clear(false);
        emit sequenceFinished();
        return;
    }

    ++_index;
    QTimer::singleShot(0, this, [this, generation]() {
        if (_running && generation == _generation) {
            _startNext();
        }
    });
}

void VoiceCommandQueueRunner::_disconnectTelemetry()
{
    for (const auto& connection : std::as_const(_telemetryConnections)) {
        QObject::disconnect(connection);
    }
    _telemetryConnections.clear();
}

void VoiceCommandQueueRunner::_clear(bool cancelActiveCommand)
{
    ++_generation;
    _running = false;
    _pollTimer.stop();
    _postConditionTimer.stop();
    _completionTimer.stop();
    _disconnectTelemetry();

    QPointer<Vehicle> activeVehicle = _vehicle;
    std::unique_ptr<VoiceCommandInterface> activeCommand = std::move(_command);

    _commands.clear();
    _intents.clear();
    _vehicle.clear();
    _index = 0;
    _postConditionSatisfied = false;

    if (cancelActiveCommand && activeCommand) {
        activeCommand->cancel(activeVehicle);
    }
}

void VoiceCommandQueueRunner::cancel()
{
    if (_running) {
        _clear(true);
    }
}

void VoiceCommandQueueRunner::_fail(const QString& message)
{
    const int index = _index;
    _clear(true);

    emit sequenceFailed(index, message);
}