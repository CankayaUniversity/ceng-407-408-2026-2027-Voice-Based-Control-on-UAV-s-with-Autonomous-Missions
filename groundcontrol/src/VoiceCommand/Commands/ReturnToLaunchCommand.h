#pragma once

#include "Commands.h"

/// Voice command that commands an armed, flying vehicle to return to its launch point.
class ReturnToLaunchCommand final : public Command
{
public:
    /// Constructs a ReturnToLaunchCommand from the parsed MissionIntent.
    explicit ReturnToLaunchCommand(const MissionIntent& intent);

    /// Requires guided mode, RTL flight mode support, and an armed, flying vehicle.
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;

    /// Dispatches Return-to-Launch via vehicle->guidedModeRTL(false).
    bool execute(Vehicle* vehicle) override;

    /// Succeeds once vehicle enters rtlFlightMode() or finishes flying.
    bool checkPostCondition(Vehicle* vehicle) const override;

    /// Completes physically once vehicle->flying() becomes false.
    bool isCompleted(Vehicle* vehicle) const override;

    /// Safety maneuver: detaches ACK tracking without interrupting RTL into hover.
    void cancel(Vehicle* vehicle) override;
};
