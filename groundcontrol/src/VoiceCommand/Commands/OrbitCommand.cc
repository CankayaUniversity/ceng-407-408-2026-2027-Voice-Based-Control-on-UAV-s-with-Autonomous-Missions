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
    return (!params.contains(VoiceCommandParam::waypointNumber()) ||
            CommandHelpers::validWaypointNumber(_intent.parameters.value(VoiceCommandParam::waypointNumber()))) &&
           VoiceCommandParam::isValidOrbitRadius(radius());
}

bool OrbitCommand::checkSequencePreCondition(Vehicle* vehicle, bool isLast, QString* reason) const
{
    if (!isLast) {
        return failPreCondition(reason, QStringLiteral("Continuous orbit must be the last step"));
    }
    QGeoCoordinate target;
    return resolveTarget(vehicle, target, reason);
}

bool OrbitCommand::resolveTarget(Vehicle* vehicle, QGeoCoordinate& target, QString* reason) const
{
    if (!resolveGuidedTarget(vehicle, target, radius(), reason)) {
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

bool OrbitCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    if (!checkSequencePreCondition(vehicle, true, reason)) {
        return false;
    }
    return (vehicle->armed() && vehicle->flying()) ||
           failPreCondition(reason, QStringLiteral("Navigation requires an armed, flying vehicle"));
}

bool OrbitCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !resolveTarget(vehicle, _target, nullptr) || !vehicle->armed() || !vehicle->flying() ||
        vehicle->isMavCommandPending(vehicle->defaultComponentId(), MAV_CMD_DO_ORBIT)) {
        return false;
    }
    dispatched(vehicle);
    watchForAck(vehicle, MAV_CMD_DO_ORBIT);
    vehicle->guidedModeOrbit(_target, radius(), _target.altitude());
    return true;
}

bool OrbitCommand::checkPostCondition(Vehicle* vehicle) const
{
    return acknowledgedBy(vehicle);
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

void OrbitCommand::cancel(Vehicle* vehicle)
{
    Command::cancel(vehicle);
    pauseIfFlying(vehicle);
}
