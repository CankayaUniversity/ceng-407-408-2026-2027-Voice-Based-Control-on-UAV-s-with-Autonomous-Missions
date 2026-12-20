#include "EmergencyStopCommand.h"

#include "Vehicle.h"

EmergencyStopCommand::EmergencyStopCommand(const MissionIntent& intent) : Command(intent) {}

bool EmergencyStopCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    if (!checkAvailable(vehicle, reason)) {
        return false;
    }

    if (!vehicle->armed()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is already disarmed"));
    }

    return true;
}

bool EmergencyStopCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }

    dispatched(vehicle);
    watchForAck(vehicle, MAV_CMD_COMPONENT_ARM_DISARM);
    vehicle->emergencyStop();

    return true;
}

bool EmergencyStopCommand::checkPostCondition(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) && !vehicle->armed();
}
