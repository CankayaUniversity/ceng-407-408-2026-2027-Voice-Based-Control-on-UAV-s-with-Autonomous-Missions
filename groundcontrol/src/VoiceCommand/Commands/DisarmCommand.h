#pragma once

#include "Commands.h"

/// Voice command that disarms an armed, grounded vehicle.
class DisarmCommand final : public Command
{
public:
    /// Constructs a DisarmCommand from the parsed MissionIntent.
    explicit DisarmCommand(const MissionIntent& intent);

    /// Requires the vehicle to be available, armed, and not flying.
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;

    /// Sends the disarm request to vehicle via setArmedShowError(false).
    bool execute(Vehicle* vehicle) override;

    /// Succeeds once vehicle telemetry reports armed() == false.
    bool checkPostCondition(Vehicle* vehicle) const override;
};
