#pragma once

#include "Commands.h"

/// Voice command that immediately stops motors via emergency disarm, even while airborne.
class EmergencyStopCommand final : public Command
{
public:
    /// Constructs an EmergencyStopCommand from the parsed MissionIntent.
    explicit EmergencyStopCommand(const MissionIntent& intent);

    /// Requires the vehicle to be available and armed; allowed even when flying.
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;

    /// Dispatches Vehicle::emergencyStop() and tracks the MAV_CMD_COMPONENT_ARM_DISARM ACK.
    bool execute(Vehicle* vehicle) override;

    /// Succeeds once vehicle telemetry reports armed() == false.
    bool checkPostCondition(Vehicle* vehicle) const override;
};
