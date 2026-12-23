#include "GoToWaypointCommand.h"

#include "Vehicle.h"

bool GoToWaypointCommand::hasValidParameters() const
{
    return _intent.parameters.size() == 1 &&
           CommandHelpers::validWaypointNumber(_intent.parameters.value(VoiceCommandParam::waypointNumber()));
}

bool GoToWaypointCommand::checkSequencePreCondition(Vehicle* vehicle, bool, QString* reason) const
{
    QGeoCoordinate target;
    return resolveGuidedTarget(vehicle, target, 0.0, reason);
}

bool GoToWaypointCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    if (!checkSequencePreCondition(vehicle, true, reason)) {
        return false;
    }
    return (vehicle->armed() && vehicle->flying()) ||
           failPreCondition(reason, QStringLiteral("Navigation requires an armed, flying vehicle"));
}

bool GoToWaypointCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !resolveGuidedTarget(vehicle, _target, 0.0, nullptr) || !vehicle->armed() ||
        !vehicle->flying() || vehicle->isMavCommandPending(vehicle->defaultComponentId(), MAV_CMD_DO_REPOSITION)) {
        return false;
    }
    dispatched(vehicle);
    watchForAck(vehicle, MAV_CMD_DO_REPOSITION);
    if (!vehicle->guidedModeGotoLocation(_target)) {
        resetDispatch();
        return false;
    }
    return true;
}

bool GoToWaypointCommand::checkPostCondition(Vehicle* vehicle) const
{
    return acknowledgedBy(vehicle);
}

bool GoToWaypointCommand::isCompleted(Vehicle* vehicle) const
{
    return checkPostCondition(vehicle) && vehicle->flying() && vehicle->coordinate().isValid() &&
           vehicle->coordinate().distanceTo(_target) <= 2.0;
}

void GoToWaypointCommand::cancel(Vehicle* vehicle)
{
    Command::cancel(vehicle);
    pauseIfFlying(vehicle);
}
