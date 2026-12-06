#include "VoiceCommandQueueRunner.h"

#include <utility>

#include "Commands/VoiceCommandFactory.h"
#include "MultiVehicleManager.h"
#include "Vehicle.h"

namespace {

QString commandDisplayName(const MissionIntent& intent)
{
    const QString summary = intent.displaySummary.trimmed();
    return summary.isEmpty() ? QStringLiteral("Voice") : summary;
}

}  // namespace

VoiceCommandQueueRunner::VoiceCommandQueueRunner(QObject* parent) : QObject(parent)
{
    _builder = [](const MissionIntent& intent) { return VoiceCommandFactory::create(intent); };

    _pollTimer.setInterval(100);

    _postConditionTimer.setSingleShot(true);
    _postConditionTimer.setTimerType(Qt::PreciseTimer);
    _postConditionTimer.setInterval(3000);

    _completionTimer.setSingleShot(true);
    _completionTimer.setInterval(60000);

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
    if (!_running || !_vehicleAvailable()) {
        if (_running) {
            _fail(tr("Vehicle is not available"));
        }
        return;
    }

    if (_index < 0 || _index >= _intents.size()) {
        _clear(false);
        emit sequenceFinished();
        return;
    }

    _command = _builder(_intents.at(_index));
    if (!_command) {
        _fail(tr("Unsupported voice command"));
        return;
    }

    const quint64 generation = _generation;
    emit stepStarted(_index);

    if (!_running || generation != _generation) {
        return;
    }

    if (!_vehicleAvailable()) {
        if (_running) {
            _fail(tr("Vehicle is not available"));
        }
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

    if (!_command->execute(_vehicle)) {
        _fail(tr("%1 command is failed while executing").arg(commandDisplayName(_intents.at(_index))));
        return;
    }

    if (!_running || generation != _generation) {
        return;
    }

    if (!_command->hasPostCondition()) {
        const int completedIndex = _index;
        _command.reset();

        emit stepCompleted(completedIndex);
        if (!_running || generation != _generation) {
            return;
        }

        if (_isCommandsFinished()) {
            return;
        }

        ++_index;
        QTimer::singleShot(0, this, [this, generation]() {
            if (_running && generation == _generation) {
                _startNext();
            }
        });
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
    // Is Command running ?
    if (!_running) {
        return;
    }

    // Is there Active Vehicle ?
    if (!_vehicleAvailable()) {
        _fail(tr("Vehicle is not available"));
        return;
    }

    // Is Command failed or not ? Failling
    if (_command->isFailed(_vehicle)) {
        _fail(tr("%1 command is failed while executing").arg(commandDisplayName(_intents.at(_index))));
        return;
    }

    // Is command post-condition is satisfied ?
    if (!_postConditionSatisfied) {
        if (_postConditionElapsed.elapsed() > 3000) {
            _fail(tr("%1 command is failed while executing").arg(_intents.at(_index).displaySummary));
            return;
        }
        if (!_command->checkPostCondition(_vehicle)) {
            return;
        }

        _postConditionSatisfied = true;
        _postConditionTimer.stop();
        _completionTimer.start();
    }

    // Is command completion is satisfied ?
    if (!_command->isCompleted(_vehicle)) {
        return;
    }

    const int completedIndex = _index;
    const quint64 generation = _generation;
    _pollTimer.stop();
    _completionTimer.stop();
    _disconnectTelemetry();
    _command.reset();

    emit stepCompleted(completedIndex);
    if (!_running || generation != _generation) {
        return;
    }

    // Checks commands in list finished
    if (_isCommandsFinished()) {
        return;
    }

    // Starts next command in list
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

    QPointer<Vehicle> activeVehicle = _vehicle;
    std::unique_ptr<VoiceCommandInterface> activeCommand = std::move(_command);

    _command.reset();
    _intents.clear();
    _vehicle.clear();
    _index = 0;
    _postConditionSatisfied = false;

    if (cancelActiveCommand && activeCommand) {
        activeCommand->cancel(activeVehicle);
    }

    activeCommand.reset();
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

bool VoiceCommandQueueRunner::_isCommandsFinished()
{
    if (_index + 1 >= _intents.size()) {
        _clear(false);

        emit sequenceFinished();
        return true;
    }

    return false;
}