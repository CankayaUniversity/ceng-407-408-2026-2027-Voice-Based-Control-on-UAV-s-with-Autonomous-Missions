#include "ArmCommand.h"

#include "Vehicle.h"

ArmCommand::ArmCommand(const MissionIntent& intent) : Command(intent) {}

bool ArmCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    if (!checkAvailable(vehicle, reason)) {
        return false;
    }

    if (vehicle->armed()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is already armed"));
    }

    if (vehicle->flying()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is already flying"));
    }

    return true;
}

bool ArmCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }

    dispatched(vehicle);

    vehicle->setArmedShowError(true);
    return true;
}

bool ArmCommand::checkPostCondition(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) && vehicle->armed();
}
