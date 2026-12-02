#pragma once

#include "Commands.h"

/// Voice command that lands an armed, flying vehicle at its current position.
class LandCommand final : public Command
{
public:
    /// Constructs a LandCommand from the parsed MissionIntent.
    explicit LandCommand(const MissionIntent& intent);

    /// Requires guided mode and an armed, flying vehicle.
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;

    /// Dispatches guided-mode landing via vehicle->guidedModeLand().
    bool execute(Vehicle* vehicle) override;

    /// Succeeds once vehicle enters landFlightMode() or finishes flying.
    bool checkPostCondition(Vehicle* vehicle) const override;

    /// Completes physically once vehicle->flying() becomes false.
    bool isCompleted(Vehicle* vehicle) const override;

    /// Safety maneuver: detaches ACK tracking without interrupting landing into hover.
    void cancel(Vehicle* vehicle) override;
};
