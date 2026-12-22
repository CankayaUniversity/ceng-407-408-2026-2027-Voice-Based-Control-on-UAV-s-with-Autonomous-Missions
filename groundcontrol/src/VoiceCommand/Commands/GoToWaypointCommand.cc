#include "GoToWaypointCommand.h"

#include "Vehicle.h"

bool GoToWaypointCommand::hasValidParameters() const
{
    return _intent.parameters.size() == 1 && validWaypointNumber();
}

bool GoToWaypointCommand::dispatch(Vehicle* vehicle)
{
    return vehicle->guidedModeGotoLocation(_target);
}

bool GoToWaypointCommand::isCompleted(Vehicle* vehicle) const
{
    return checkPostCondition(vehicle) && vehicle->flying() && vehicle->coordinate().isValid() &&
           vehicle->coordinate().distanceTo(_target) <= 2.0;
}
