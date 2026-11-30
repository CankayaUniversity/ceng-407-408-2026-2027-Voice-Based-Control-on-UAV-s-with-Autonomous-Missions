#pragma once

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
    virtual ~VoiceCommandInterface() = default;

    virtual bool checkPreCondition(Vehicle* vehicle) const = 0;
    virtual bool execute(Vehicle* vehicle) = 0;

    /// Commands without a state-transition post-condition succeed as soon as dispatch succeeds.
    virtual bool hasPostCondition() const { return true; }

    virtual bool checkPostCondition(Vehicle* vehicle) const = 0;

    /// Physical completion is separate from the initial state-transition post-condition.
    virtual bool isCompleted(Vehicle*) const { return true; }

    /// A command can fail after dispatch (for example, a rejected ACK or a stopped setpoint stream).
    virtual bool isFailed(Vehicle*) const { return false; }
};

/// Returns nullptr for unsupported actions or missing/invalid parameters.
/// Does not execute or validate telemetry; the queue checks pre-conditions just in time.
std::unique_ptr<VoiceCommandInterface> makeVoiceCommand(const MissionIntent& intent);
