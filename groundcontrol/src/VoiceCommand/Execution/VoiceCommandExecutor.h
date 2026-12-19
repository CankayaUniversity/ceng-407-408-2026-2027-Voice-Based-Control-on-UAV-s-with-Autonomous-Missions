#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <cstdint>

#include "MissionIntent.h"

class VoiceCommandQueueRunner;

/// \brief Owns approved voice command execution orchestration via VoiceCommandQueueRunner,
/// stepwise execution status tracking, generation-guarded dispatch, and clear-list gating.
class VoiceCommandExecutor : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(VoiceCommandExecutor)

public:
    enum class StepStatus : uint8_t
    {
        Pending = 0,
        Executing,
        Completed,
        Failed
    };

    explicit VoiceCommandExecutor(QObject* parent = nullptr);

    VoiceCommandQueueRunner* queueRunner() const { return _queueRunner; }

    void execute(const QList<MissionIntent>& intents);
    void cancel();
    bool clearSteps(bool forceBlocked = false);

    bool hasSteps() const { return !_steps.isEmpty(); }

    bool isExecuting() const;

    bool canClearSteps(bool forceBlocked = false) const { return !forceBlocked && !isExecuting() && !_steps.isEmpty(); }

    QVariantList stepsVariant() const;

signals:
    void stepsChanged();
    void canClearStepsChanged();
    void sequenceFinished();
    void sequenceFailed(const QString& message);

private slots:
    void _onStepStarted(int index);
    void _onStepCompleted(int index);
    void _onSequenceFinished();
    void _onSequenceFailed(int index, const QString& message);

private:
    struct StepItem
    {
        QString displaySummary;
        int targetVehicleId = -1;
        StepStatus status = StepStatus::Pending;
        QString failureReason;
    };

    VoiceCommandQueueRunner* _queueRunner = nullptr;
    QList<StepItem> _steps;
    quint64 _approvalGeneration = 0;
    bool _isExecuting = false;
};
