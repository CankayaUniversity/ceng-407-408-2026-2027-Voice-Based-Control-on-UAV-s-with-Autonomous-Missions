#pragma once

#include "Commands.h"

/// Voice command that launches an armed, grounded vehicle to a target takeoff altitude.
class TakeoffCommand final : public Command
{
public:
    /// Constructs a TakeoffCommand from the parsed MissionIntent.
    explicit TakeoffCommand(const MissionIntent& intent);

    /// Validates optional altitude parameter against guided maximum altitude and geofence limits.
    bool hasValidParameters() const override;

    /// Requires guided mode, armed state, not flying, and valid AMSL altitude telemetry.
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;

    /// Computes target AMSL altitude and dispatches guided takeoff via vehicle->guidedModeTakeoff().
    bool execute(Vehicle* vehicle) override;

    /// Succeeds once vehicle->flying() transitions to true.
    bool checkPostCondition(Vehicle* vehicle) const override;

    /// Completes physically once AMSL altitude reaches _targetAltitudeAMSL (within 0.5m).
    bool isCompleted(Vehicle* vehicle) const override;

    /// Halts an in-progress takeoff into hover via pauseIfFlying() when cancelled.
    void cancel(Vehicle* vehicle) override;

private:
    // Keeps initial flight mode before takeoff command executed
    QString _initialFlightMode;

    /// Relative takeoff altitude (meters) requested by intent or vehicle minimum default.
    double _targetAltitude = 0.0;

    /// Expected final AMSL altitude (meters) computed at dispatch for completion gating.
    double _targetAltitudeAMSL = 0.0;
};
