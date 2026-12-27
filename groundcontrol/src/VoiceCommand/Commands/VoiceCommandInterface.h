#pragma once

#include <QtCore/QString>
#include <QtCore/QtGlobal>
#include <memory>

#include "../MissionIntent.h"

class Vehicle;

/// A single, approved intent. The queue owns the command throughout its execution and
/// checks its post-condition and completion against fresh vehicle telemetry until it succeeds or times out.
/// execute() reports dispatch, not completion; destroying a MOVE command stops its
/// setpoint stream, so the queue must retain it until success or cancellation.
class VoiceCommandInterface
{
public:
    /// Virtual destructor so concrete command subclasses clean up safely when released by the queue.
    virtual ~VoiceCommandInterface() = default;

    /// Checks constraints that must hold before the first step. Do not require effects of earlier steps here.
    virtual bool checkSequencePreCondition(Vehicle*, bool /*isLast*/, QString* = nullptr) const { return true; }

    /// Evaluates just-in-time vehicle pre-conditions; optionally populates reason when returning false.
    virtual bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const = 0;

    /// Dispatches the command to the vehicle; returns true if transmission started (not completion).
    virtual bool execute(Vehicle* vehicle) = 0;

    /// Commands without a state-transition post-condition succeed as soon as dispatch succeeds.
    virtual bool hasPostCondition() const { return true; }

    /// Verifies that the autopilot accepted the command and transitioned into the expected state or mode.
    virtual bool checkPostCondition(Vehicle* vehicle) const = 0;

    /// Physical completion is separate from the initial state-transition post-condition.
    virtual bool isCompleted(Vehicle*) const { return true; }

    /// A command can fail after dispatch (for example, a rejected ACK or a stopped setpoint stream).
    virtual bool isFailed(Vehicle*) const { return false; }

    /// Explicitly halts or cancels an in-flight maneuver when a sequence is aborted or cancelled.
    virtual void cancel(Vehicle* vehicle) { Q_UNUSED(vehicle); }
};

/// Returns nullptr for unsupported actions or missing/invalid parameters.
/// Does not execute or validate telemetry; the queue checks pre-conditions just in time.
std::unique_ptr<VoiceCommandInterface> makeVoiceCommand(const MissionIntent& intent);
