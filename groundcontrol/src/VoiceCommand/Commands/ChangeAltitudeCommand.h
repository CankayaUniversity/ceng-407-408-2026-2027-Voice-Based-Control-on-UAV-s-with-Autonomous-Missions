#pragma once

#include "Commands.h"

/// Voice command that climbs or descends a flying vehicle to a target relative altitude.
class ChangeAltitudeCommand final : public Command
{
public:
    /// Constructs a ChangeAltitudeCommand from the parsed MissionIntent.
    explicit ChangeAltitudeCommand(const MissionIntent& intent);

    /// Validates target altitude against guided maximum altitude and geofence vertical limits.
    bool hasValidParameters() const override;

    /// Requires guided mode, armed/flying state, valid relative altitude telemetry, and valid home position.
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;

    /// Dispatches relative altitude change and registers an ACK watch when delta exceeds 0.5m.
    bool execute(Vehicle* vehicle) override;

    /// Succeeds once the autopilot acknowledges the altitude-change command (or immediately if no-op).
    bool checkPostCondition(Vehicle* vehicle) const override;

    /// Completes physically once relative altitude is within 0.5m of _target.
    bool isCompleted(Vehicle* vehicle) const override;

    /// Halts an in-progress altitude change via pauseIfFlying() when cancelled.
    void cancel(Vehicle* vehicle) override;

private:
    /// Desired relative altitude (meters above home) from intent parameters.
    double _target = 0.0;
};
