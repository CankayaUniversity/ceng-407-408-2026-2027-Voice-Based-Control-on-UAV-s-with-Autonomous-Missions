#include "ReturnToLaunchCommand.h"

#include "FirmwarePlugin.h"
#include "Vehicle.h"

ReturnToLaunchCommand::ReturnToLaunchCommand(const MissionIntent& intent) : Command(intent) {}

bool ReturnToLaunchCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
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

    if (vehicle->firmwarePlugin()->rtlFlightMode().isEmpty()) {
        return failPreCondition(reason, QStringLiteral("Vehicle does not support Return to Launch mode"));
    }

    return true;
}

bool ReturnToLaunchCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }

    dispatched(vehicle);
    vehicle->guidedModeRTL(false);

    return true;
}

bool ReturnToLaunchCommand::checkPostCondition(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) &&
           (!vehicle->flying() || vehicle->flightMode() == vehicle->firmwarePlugin()->rtlFlightMode());
}

bool ReturnToLaunchCommand::isCompleted(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) && !vehicle->flying();
}

void ReturnToLaunchCommand::cancel(Vehicle* vehicle)
{
    // Safety maneuver: do not interrupt Return to Launch back into hover on sequence abort or cancellation.
    Command::cancel(vehicle);
}
