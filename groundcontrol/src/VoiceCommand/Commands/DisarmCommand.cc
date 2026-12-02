#include "DisarmCommand.h"

#include "Vehicle.h"

DisarmCommand::DisarmCommand(const MissionIntent& intent) : Command(intent) {}

bool DisarmCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    if (!checkAvailable(vehicle, reason)) {
        return false;
    }

    if (!vehicle->armed()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is already disarmed"));
    }

    if (vehicle->flying()) {
        return failPreCondition(reason, QStringLiteral("Cannot disarm while vehicle is flying"));
    }

    return true;
}

bool DisarmCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }

    dispatched(vehicle);

    vehicle->setArmedShowError(false);

    return true;
}

bool DisarmCommand::checkPostCondition(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) && !vehicle->armed();
}
