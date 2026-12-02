#include "LandCommand.h"

#include "FirmwarePlugin.h"
#include "Vehicle.h"

LandCommand::LandCommand(const MissionIntent& intent) : Command(intent) {}

bool LandCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    if (!checkGuided(vehicle, reason)) {
        return false;
    }

    if (!vehicle->armed()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is not armed"));
    }

    if (!vehicle->flying()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is not flying"));
    }

    return true;
}

bool LandCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }

    dispatched(vehicle);

    vehicle->guidedModeLand();

    return true;
}

bool LandCommand::checkPostCondition(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) &&
           (!vehicle->flying() || (!vehicle->firmwarePlugin()->landFlightMode().isEmpty() &&
                                   vehicle->flightMode() == vehicle->firmwarePlugin()->landFlightMode()));
}

bool LandCommand::isCompleted(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) && !vehicle->flying();
}

void LandCommand::cancel(Vehicle* vehicle)
{
    // Safety maneuver: do not interrupt landing back into hover on sequence abort or cancellation.
    Command::cancel(vehicle);
}
