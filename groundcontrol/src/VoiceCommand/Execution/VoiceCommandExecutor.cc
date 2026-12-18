#include "VoiceCommandExecutor.h"

#include <QtCore/QPointer>
#include <QtCore/QTimer>

#include "MultiVehicleManager.h"
#include "Vehicle.h"
#include "VoiceCommandQueueRunner.h"

VoiceCommandExecutor::VoiceCommandExecutor(QObject* parent)
    : QObject(parent), _queueRunner(new VoiceCommandQueueRunner(this))
{
    (void) connect(_queueRunner, &VoiceCommandQueueRunner::stepStarted, this, &VoiceCommandExecutor::_onStepStarted);
    (void) connect(_queueRunner, &VoiceCommandQueueRunner::stepCompleted, this,
                   &VoiceCommandExecutor::_onStepCompleted);
    (void) connect(_queueRunner, &VoiceCommandQueueRunner::sequenceFinished, this,
                   &VoiceCommandExecutor::_onSequenceFinished);
    (void) connect(_queueRunner, &VoiceCommandQueueRunner::sequenceFailed, this,
                   &VoiceCommandExecutor::_onSequenceFailed);
}

void VoiceCommandExecutor::execute(const QList<MissionIntent>& intents)
{
    _steps.clear();
    _steps.reserve(intents.size());
    for (const MissionIntent& intent : intents) {
        const QString summary = intent.displaySummary.trimmed();
        _steps.append({
            .displaySummary = summary.isEmpty() ? QStringLiteral("Voice") : summary,
            .targetVehicleId = intent.targetVehicleId,
            .status = StepStatus::Pending,
            .failureReason = {},
        });
    }

    _isExecuting = true;
    const quint64 generation = ++_approvalGeneration;
    emit stepsChanged();
    emit canClearStepsChanged();

    MultiVehicleManager* manager = MultiVehicleManager::instance();
    const QPointer<Vehicle> vehicle = manager ? manager->activeVehicle() : nullptr;
    QTimer::singleShot(0, this, [this, intents, vehicle, generation]() {
        if (_isExecuting && _approvalGeneration == generation) {
            _queueRunner->start(intents, vehicle);
        }
    });
}

void VoiceCommandExecutor::cancel()
{
    ++_approvalGeneration;
    _isExecuting = false;
    _queueRunner->cancel();

    bool updated = false;
    for (StepItem& step : _steps) {
        if (step.status == StepStatus::Executing) {
            step.status = StepStatus::Failed;
            step.failureReason = tr("Execution cancelled");
            updated = true;
        }
    }
    if (updated) {
        emit stepsChanged();
    }
    emit canClearStepsChanged();
}

bool VoiceCommandExecutor::clearSteps(bool forceBlocked)
{
    if (forceBlocked || isExecuting() || _steps.isEmpty()) {
        return false;
    }

    _steps.clear();
    emit stepsChanged();
    emit canClearStepsChanged();
    return true;
}

bool VoiceCommandExecutor::isExecuting() const
{
    return _isExecuting || (_queueRunner && _queueRunner->isRunning());
}

QVariantList VoiceCommandExecutor::stepsVariant() const
{
    QVariantList list;
    list.reserve(_steps.size());
    for (const StepItem& step : _steps) {
        QVariantMap item;
        item.insert(QStringLiteral("displaySummary"), step.displaySummary);
        item.insert(QStringLiteral("targetVehicleId"), step.targetVehicleId);
        item.insert(QStringLiteral("status"), static_cast<int>(step.status));
        item.insert(QStringLiteral("failureReason"), step.failureReason);
        list.append(item);
    }
    return list;
}

void VoiceCommandExecutor::_onStepStarted(int index)
{
    if (index < 0 || index >= _steps.size()) {
        return;
    }

    for (int i = 0; i < index; ++i) {
        if (_steps[i].status == StepStatus::Executing) {
            _steps[i].status = StepStatus::Completed;
        }
    }

    _steps[index].status = StepStatus::Executing;
    _steps[index].failureReason.clear();
    emit stepsChanged();
}

void VoiceCommandExecutor::_onStepCompleted(int index)
{
    if (index < 0 || index >= _steps.size()) {
        return;
    }

    _steps[index].status = StepStatus::Completed;
    emit stepsChanged();
}

void VoiceCommandExecutor::_onSequenceFinished()
{
    _isExecuting = false;
    bool updated = false;
    for (StepItem& step : _steps) {
        if (step.status == StepStatus::Executing) {
            step.status = StepStatus::Completed;
            updated = true;
        }
    }
    if (updated) {
        emit stepsChanged();
    }

    emit canClearStepsChanged();
    emit sequenceFinished();
}

void VoiceCommandExecutor::_onSequenceFailed(int index, const QString& message)
{
    _isExecuting = false;
    if (index >= 0 && index < _steps.size()) {
        _steps[index].status = StepStatus::Failed;
        _steps[index].failureReason = message;
        emit stepsChanged();
    }

    emit canClearStepsChanged();
    emit sequenceFailed(message);
}
