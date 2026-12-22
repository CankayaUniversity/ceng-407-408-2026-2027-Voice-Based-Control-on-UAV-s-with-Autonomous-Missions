#include "OrbitCommand.h"

#include <cmath>

#include "Fact.h"
#include "QGCMapCircle.h"
#include "Vehicle.h"
#include "VehicleSupports.h"

double OrbitCommand::radius() const
{
    return _intent.parameters.value(VoiceCommandParam::distance(), VoiceCommandParam::defaultOrbitRadiusM).toDouble();
}

bool OrbitCommand::hasValidParameters() const
{
    const auto& params = _intent.parameters;
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        if (it.key() != VoiceCommandParam::waypointNumber() && it.key() != VoiceCommandParam::distance()) {
            return false;
        }
    }
    return (!params.contains(VoiceCommandParam::waypointNumber()) || validWaypointNumber()) &&
           std::isfinite(radius()) && radius() >= 1.0;
}

bool OrbitCommand::checkSequencePreCondition(Vehicle* vehicle, bool isLast, QString* reason) const
{
    if (!isLast) {
        return failPreCondition(reason, QStringLiteral("Continuous orbit must be the last step"));
    }
    return NavigationCommand::checkSequencePreCondition(vehicle, isLast, reason);
}

bool OrbitCommand::resolveTarget(Vehicle* vehicle, QGeoCoordinate& target, QString* reason) const
{
    if (!NavigationCommand::resolveTarget(vehicle, target, reason)) {
        return false;
    }
    if (!vehicle->supports()->orbitMode()) {
        return failPreCondition(reason, QStringLiteral("Vehicle does not support orbit"));
    }
    const double maximum = CommandHelpers::positiveVehicleParam(vehicle, QStringLiteral("MC_ORBIT_RAD_MAX"));
    if (std::isfinite(maximum) && radius() > maximum) {
        return failPreCondition(reason, QStringLiteral("Orbit exceeds MC_ORBIT_RAD_MAX"));
    }
    return true;
}

bool OrbitCommand::dispatch(Vehicle* vehicle)
{
    vehicle->guidedModeOrbit(_target, radius(), _target.altitude());
    return true;
}

bool OrbitCommand::isCompleted(Vehicle* vehicle) const
{
    if (!checkPostCondition(vehicle) || !vehicle->flying() || !vehicle->coordinate().isValid()) {
        return false;
    }
    // Orbit runs continuously. Require telemetry for this circle before reporting activation.
    auto* circle = vehicle->orbitMapCircle();
    return vehicle->orbitActive() && circle && circle->center().isValid() &&
           circle->center().distanceTo(_target) <= 2.0 &&
           std::abs(circle->radius()->rawValue().toDouble() - radius()) < 0.1;
}
