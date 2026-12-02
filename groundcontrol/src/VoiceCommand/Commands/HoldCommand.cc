#include "HoldCommand.h"

#include "FirmwarePlugin.h"
#include "Vehicle.h"
#include "VehicleSupports.h"

HoldCommand::HoldCommand(const MissionIntent& intent) : Command(intent) {}

bool HoldCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    if (!checkGuided(vehicle, reason)) {
        return false;
    }

    if (!vehicle->supports()->pauseVehicle()) {
        return failPreCondition(reason, QStringLiteral("Vehicle does not support hold/pause"));
    }

    if (!vehicle->armed()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is not armed"));
    }

    if (!vehicle->flying()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is not flying"));
    }

    return true;
}

bool HoldCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }

    dispatched(vehicle);

    vehicle->pauseVehicle();

    return true;
}

bool HoldCommand::checkPostCondition(Vehicle* vehicle) const
{
    if (!dispatchedTo(vehicle)) {
        return false;
    }

    const QString mode = vehicle->firmwarePlugin()->pauseFlightMode();

    return mode.isEmpty() || vehicle->flightMode() == mode;
}
