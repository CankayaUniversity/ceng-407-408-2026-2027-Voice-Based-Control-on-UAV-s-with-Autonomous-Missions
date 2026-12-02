#pragma once

#include "Commands.h"

/// Voice command that arms a disarmed, grounded vehicle.
class ArmCommand final : public Command
{
public:
    /// Constructs an ArmCommand from the parsed MissionIntent.
    explicit ArmCommand(const MissionIntent& intent);

    /// Requires the vehicle to be available, disarmed, and not flying.
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;

    /// Sends the arm request to vehicle via setArmedShowError(true).
    bool execute(Vehicle* vehicle) override;

    /// Succeeds once vehicle telemetry reports armed() == true.
    bool checkPostCondition(Vehicle* vehicle) const override;
};
