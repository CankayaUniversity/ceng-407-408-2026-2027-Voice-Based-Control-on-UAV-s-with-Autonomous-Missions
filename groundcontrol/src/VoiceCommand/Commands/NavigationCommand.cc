#include "NavigationCommand.h"

#include <cmath>

#include "Fact.h"
#include "FirmwarePlugin.h"
#include "FlyViewSettings.h"
#include "MissionItem.h"
#include "MissionManager.h"
#include "QGCMapCircle.h"
#include "SettingsManager.h"
#include "Vehicle.h"
#include "VehicleSupports.h"

double NavigationCommand::radius() const
{
    return orbit() ? _intent.parameters.value(VoiceCommandParam::distance(), defaultRadiusM).toDouble() : 0.0;
}

bool NavigationCommand::hasValidParameters() const
{
    const auto& params = _intent.parameters;
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        if (it.key() != VoiceCommandParam::waypointNumber() && !(orbit() && it.key() == VoiceCommandParam::distance())) {
            return false;
        }
    }
    if (orbit() && (!std::isfinite(radius()) || radius() < 1.0 || radius() > 1000.0)) {
        return false;
    }
    if (!params.contains(VoiceCommandParam::waypointNumber())) {
        return orbit();
    }
    const double number = params.value(VoiceCommandParam::waypointNumber()).toDouble();
    return number >= 1 && number <= 65535 && std::floor(number) == number;
}

bool NavigationCommand::resolveTarget(Vehicle* vehicle, QGeoCoordinate& target, QString* reason) const
{
    if (!checkGuided(vehicle, reason)) {
        return false;
    }
    if (!vehicle->px4Firmware() || !vehicle->multiRotor() || (orbit() && !vehicle->supports()->orbitMode())) {
        return failPreCondition(reason, QStringLiteral("Voice navigation requires a supported PX4 multicopter"));
    }
    if (!hasValidParameters()) {
        return failPreCondition(reason, QStringLiteral("Invalid waypoint, orbit radius or unsupported navigation parameters"));
    }
    bool ok = false;
    const double altitude = vehicle->altitudeAMSL()->rawValue().toDouble(&ok);
    const auto position = vehicle->coordinate();
    if (!position.isValid() || !ok || !std::isfinite(altitude)) {
        return failPreCondition(reason, QStringLiteral("Waiting for vehicle position and altitude"));
    }
    target = position;
    if (_intent.parameters.contains(VoiceCommandParam::waypointNumber())) {
        auto* mission = vehicle->missionManager();
        if (!mission || mission->inProgress()) {
            return failPreCondition(reason, QStringLiteral("Wait for mission sync to finish"));
        }
        // PX4 sequence zero is the first plan item after QGC's planned home.
        const int number = _intent.parameters.value(VoiceCommandParam::waypointNumber()).toDouble();
        const int sequence = number - (vehicle->firmwarePlugin()->sendHomePositionToVehicle() ? 0 : 1);
        const auto* item = mission->missionItems().value(sequence);
        if (!item || item->sequenceNumber() != sequence || item->command() != MAV_CMD_NAV_WAYPOINT ||
            (item->frame() != MAV_FRAME_GLOBAL && item->frame() != MAV_FRAME_GLOBAL_RELATIVE_ALT &&
             item->frame() != MAV_FRAME_GLOBAL_TERRAIN_ALT) || !item->coordinate().isValid()) {
            return failPreCondition(reason, QStringLiteral("Upload a mission with a waypoint at plan item %1").arg(number));
        }
        target = item->coordinate();
    }
    target.setAltitude(altitude);
    const double limit = SettingsManager::instance()->flyViewSettings()->maxGoToLocationDistance()->rawValue().toDouble();
    if (position.distanceTo(target) + radius() > limit) {
        return failPreCondition(reason, QStringLiteral("Navigation exceeds the Go To distance limit"));
    }
    const double maxRadius = CommandHelpers::positiveVehicleParam(vehicle, QStringLiteral("MC_ORBIT_RAD_MAX"));
    if (orbit() && radius() > maxRadius) {
        return failPreCondition(reason, QStringLiteral("Orbit exceeds MC_ORBIT_RAD_MAX"));
    }
    return true;
}

bool NavigationCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    QGeoCoordinate target;
    if (!resolveTarget(vehicle, target, reason)) {
        return false;
    }
    return (vehicle->armed() && vehicle->flying()) ||
           failPreCondition(reason, QStringLiteral("Navigation requires an armed, flying vehicle"));
}

bool NavigationCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !resolveTarget(vehicle, _target, nullptr) || !vehicle->armed() || !vehicle->flying()) {
        return false;
    }
    const MAV_CMD command = orbit() ? MAV_CMD_DO_ORBIT : MAV_CMD_DO_REPOSITION;
    if (vehicle->isMavCommandPending(vehicle->defaultComponentId(), command)) {
        return false;
    }
    dispatched(vehicle);
    watchForAck(vehicle, command);
    if (orbit()) {
        vehicle->guidedModeOrbit(_target, radius(), _target.altitude());
        return true;
    }
    return vehicle->guidedModeGotoLocation(_target);
}

bool NavigationCommand::checkPostCondition(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) && acknowledgedBy(vehicle);
}

bool NavigationCommand::isCompleted(Vehicle* vehicle) const
{
    if (!checkPostCondition(vehicle) || !vehicle->flying() || !vehicle->coordinate().isValid()) {
        return false;
    }
    if (!orbit()) {
        return vehicle->coordinate().distanceTo(_target) <= 2.0;
    }
    // Orbit runs continuously. Require telemetry for this circle before reporting activation.
    auto* circle = vehicle->orbitMapCircle();
    return vehicle->orbitActive() && circle && circle->center().isValid() &&
           circle->center().distanceTo(_target) <= 2.0 &&
           std::abs(circle->radius()->rawValue().toDouble() - radius()) < 0.1;
}

void NavigationCommand::cancel(Vehicle* vehicle)
{
    Command::cancel(vehicle);
    pauseIfFlying(vehicle);
}
