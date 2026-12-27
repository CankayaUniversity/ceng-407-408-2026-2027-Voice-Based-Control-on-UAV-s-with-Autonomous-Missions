#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QList>
#include <QtCore/QMetaObject>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <functional>
#include <memory>
#include <vector>

#include "Commands/VoiceCommandInterface.h"

class Vehicle;

/// Executes an approved sequence against one vehicle, one step at a time.
class VoiceCommandQueueRunner : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(VoiceCommandQueueRunner)

public:
    /// Factory callback that instantiates an executable command for a single parsed intent.
    using CommandBuilder = std::function<std::unique_ptr<VoiceCommandInterface>(const MissionIntent&)>;

    /// Constructs the queue runner and configures its polling, post-condition, and completion timers.
    explicit VoiceCommandQueueRunner(QObject* parent = nullptr);

    /// Returns true while a command sequence is actively executing.
    bool isRunning() const { return _running; }

    /// Starts sequential execution of intents against one pinned vehicle; switching vehicles aborts the sequence.
    void start(const QList<MissionIntent>& intents, Vehicle* vehicle);

    /// Aborts the active sequence, cancels the in-flight command if any, and flushes remaining queued steps.
    void cancel();

    /// Allows tests and future dispatchers to supply commands without changing queue logic.
    void setCommandBuilder(CommandBuilder builder);

    /// Overrides the maximum wait time (in ms) for physical maneuver completion when idle.
    void setCompletionTimeout(int milliseconds);

signals:
    /// Emitted immediately before evaluating pre-conditions and executing the step at index.
    void stepStarted(int index);

    /// Emitted once the step at index has satisfied both its post-condition and completion check.
    void stepCompleted(int index);

    /// Emitted once all queued steps satisfy their post-conditions and completion checks.
    void sequenceFinished();

    /// Emitted when step at index fails (pre-condition, dispatch, post-condition, or completion timeout) and the queue
    /// aborts.
    void sequenceFailed(int index, const QString& message);

private:
    /// Instantiates the current command, verifies its pre-condition just in time, dispatches it, and starts watchdogs.
    void _startNext();

    /// Polls vehicle availability, failure state, post-condition transition, and physical completion for the active
    /// step.
    void _evaluate();

    /// Aborts the sequence, cancels any active command, and emits sequenceFailed with the failure message.
    void _fail(const QString& message);

    /// Returns true if the pinned vehicle still exists and remains the active vehicle.
    bool _vehicleAvailable() const;

    /// Disconnects all active vehicle telemetry signal connections used during command evaluation.
    void _disconnectTelemetry();

    /// Resets queue state and timers; if cancelActiveCommand is true, invokes cancel() on the active command first.
    void _clear(bool cancelActiveCommand = false);

    /// Finalizes the active step, emits stepCompleted, and either finishes the sequence or schedules the next step.
    void _completeCurrentStep(quint64 generation);

    /// Approved command intents queued for sequential execution.
    QList<MissionIntent> _intents;

    /// Pinned target vehicle guarded against destruction or active-vehicle switches during execution.
    QPointer<Vehicle> _vehicle;

    /// Built and validated once before dispatching any step.
    std::vector<std::unique_ptr<VoiceCommandInterface>> _commands;

    /// Owns the currently executing command instance until it completes, fails, or is cancelled.
    std::unique_ptr<VoiceCommandInterface> _command;

    /// Builder used to create VoiceCommandInterface instances from MissionIntent steps.
    CommandBuilder _builder;

    /// Periodic 100ms timer driving _evaluate() while awaiting post-conditions and maneuver completion.
    QTimer _pollTimer;

    /// Single-shot 3000ms watchdog enforcing prompt autopilot state/mode transition after dispatch.
    QTimer _postConditionTimer;

    /// Single-shot watchdog bounding total physical maneuver duration before timing out.
    QTimer _completionTimer;

    /// Elapsed timer enforcing the post-condition transition timeout.
    QElapsedTimer _postConditionElapsed;

    /// Active vehicle telemetry signal connections retained while evaluating the current command.
    QList<QMetaObject::Connection> _telemetryConnections;

    /// Zero-based index of the currently executing step inside _intents.
    int _index = 0;

    /// Monotonic token incremented on start/clear to ignore stale queued callbacks from previous runs.
    quint64 _generation = 0;

    /// True from start() until the sequence finishes, fails, or is cancelled.
    bool _running = false;

    /// Tracks whether the active command has already satisfied its initial state-transition post-condition.
    bool _postConditionSatisfied = false;
};
