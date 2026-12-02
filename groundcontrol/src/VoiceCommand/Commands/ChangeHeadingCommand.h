#pragma once

#include "Commands.h"

/// Voice command that rotates a flying vehicle to a target compass heading in degrees.
class ChangeHeadingCommand final : public Command
{
public:
    /// Constructs a ChangeHeadingCommand from the parsed MissionIntent.
    explicit ChangeHeadingCommand(const MissionIntent& intent);

    /// Validates that heading parameter is a finite angle in [0, 360] degrees.
    bool hasValidParameters() const override;

    /// Requires guided mode, heading-change support, armed/flying state, valid coordinate, and valid heading.
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;

    /// Dispatches guided heading change toward _target degrees and watches for MAVLink ACK.
    bool execute(Vehicle* vehicle) override;

    /// Succeeds once the autopilot acknowledges the heading-change command.
    bool checkPostCondition(Vehicle* vehicle) const override;

    /// Completes physically once vehicle heading is within 5 degrees of _target.
    bool isCompleted(Vehicle* vehicle) const override;

    /// Halts an in-progress heading change via pauseIfFlying() when cancelled.
    void cancel(Vehicle* vehicle) override;

private:
    /// Desired compass heading in degrees [0, 360].
    double _target = 0.0;
};
