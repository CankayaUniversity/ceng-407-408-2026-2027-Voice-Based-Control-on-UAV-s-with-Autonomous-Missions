#pragma once

#include "Commands.h"

/// Voice command that pauses an airborne vehicle in place (Hold/Loiter mode).
class HoldCommand final : public Command
{
public:
    /// Constructs a HoldCommand from the parsed MissionIntent.
    explicit HoldCommand(const MissionIntent& intent);

    /// Requires guided mode, pauseVehicle() support, and an armed, flying vehicle.
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;

    /// Commands the vehicle to pause via vehicle->pauseVehicle().
    bool execute(Vehicle* vehicle) override;

    /// Succeeds once flightMode() matches firmwarePlugin()->pauseFlightMode() (if defined).
    bool checkPostCondition(Vehicle* vehicle) const override;
};
