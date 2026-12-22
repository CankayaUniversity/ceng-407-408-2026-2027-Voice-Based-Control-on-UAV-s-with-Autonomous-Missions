#include "NavigationCommand.h"

#include <cmath>

#include "Fact.h"
#include "FirmwarePlugin.h"
#include "FlyViewSettings.h"
#include "MissionItem.h"
#include "MissionManager.h"
#include "PX4FirmwarePlugin.h"
#include "SettingsManager.h"
#include "Vehicle.h"

bool NavigationCommand::validWaypointNumber() const
{
    const auto& params = _intent.parameters;
    const double number = params.value(VoiceCommandParam::waypointNumber()).toDouble();
    return number >= 1 && number <= 65535 && std::floor(number) == number;
}

bool NavigationCommand::resolveTarget(Vehicle* vehicle, QGeoCoordinate& target, QString* reason) const
{
    if (!checkGuided(vehicle, reason)) {
        return false;
    }
    if (!qobject_cast<PX4FirmwarePlugin*>(vehicle->firmwarePlugin()) || !vehicle->multiRotor()) {
        return failPreCondition(reason, QStringLiteral("Voice navigation requires a supported PX4 multicopter"));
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
             item->frame() != MAV_FRAME_GLOBAL_TERRAIN_ALT) ||
            !item->coordinate().isValid()) {
            return failPreCondition(reason,
                                    QStringLiteral("Upload a mission with a waypoint at plan item %1").arg(number));
        }
        target = item->coordinate();
    }
    target.setAltitude(altitude);
    const double limit =
        SettingsManager::instance()->flyViewSettings()->maxGoToLocationDistance()->rawValue().toDouble();
    if (position.distanceTo(target) + radius() > limit) {
        return failPreCondition(reason, QStringLiteral("Navigation exceeds the Go To distance limit"));
    }
    return true;
}

bool NavigationCommand::checkSequencePreCondition(Vehicle* vehicle, bool, QString* reason) const
{
    if (_intent.targetVehicleId < 0) {
        return failPreCondition(reason, QStringLiteral("Repeat the navigation command with a connected vehicle"));
    }
    QGeoCoordinate target;
    return resolveTarget(vehicle, target, reason);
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
    const MAV_CMD command = commandId();
    if (vehicle->isMavCommandPending(vehicle->defaultComponentId(), command)) {
        return false;
    }
    dispatched(vehicle);
    watchForAck(vehicle, command);
    if (!dispatch(vehicle)) {
        resetDispatch();
        return false;
    }
    return true;
}

bool NavigationCommand::checkPostCondition(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) && acknowledgedBy(vehicle);
}

void NavigationCommand::cancel(Vehicle* vehicle)
{
    Command::cancel(vehicle);
    pauseIfFlying(vehicle);
}
