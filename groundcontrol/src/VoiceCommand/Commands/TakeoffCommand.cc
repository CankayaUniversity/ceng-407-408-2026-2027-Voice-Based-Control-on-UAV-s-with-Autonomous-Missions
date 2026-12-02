#include "TakeoffCommand.h"

#include <cmath>
#include <limits>

#include "Fact.h"
#include "FirmwarePlugin.h"
#include "FlyViewSettings.h"
#include "SettingsManager.h"
#include "Vehicle.h"

TakeoffCommand::TakeoffCommand(const MissionIntent& intent) : Command(intent) {}

bool TakeoffCommand::hasValidParameters() const
{
    if (!_intent.parameters.contains(VoiceCommandParam::altitude())) {
        return true;
    }

    double maxAltitude = std::numeric_limits<double>::quiet_NaN();

    if (auto* settings = SettingsManager::instance()) {
        if (auto* flyView = settings->flyViewSettings()) {
            maxAltitude =
                CommandHelpers::tightenLimit(maxAltitude, flyView->guidedMaximumAltitude()->rawValue().toDouble());
        }
    }

    maxAltitude = CommandHelpers::tightenLimit(
        maxAltitude, CommandHelpers::positiveVehicleParam(targetVehicle(), QStringLiteral("GF_MAX_VER_DIST")));

    return CommandHelpers::positiveNumberInRange(_intent.parameters.value(VoiceCommandParam::altitude()),
                                                 std::isfinite(maxAltitude) ? maxAltitude : 120.0);
}

bool TakeoffCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    if (!checkGuided(vehicle, reason)) {
        return false;
    }

    if (!vehicle->armed()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is not armed"));
    }

    if (vehicle->flying()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is already flying"));
    }

    if (!vehicle->altitudeAMSL()->rawValue().isValid() ||
        !std::isfinite(vehicle->altitudeAMSL()->rawValue().toDouble())) {
        return failPreCondition(reason, QStringLiteral("Vehicle altitude telemetry is unavailable"));
    }

    return true;
}

bool TakeoffCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }

    _targetAltitude = _intent.parameters.contains(VoiceCommandParam::altitude())
                          ? _intent.parameters.value(VoiceCommandParam::altitude()).toDouble()
                          : vehicle->minimumTakeoffAltitudeMeters();

    if (!std::isfinite(_targetAltitude) || _targetAltitude <= 0.0) {
        return false;
    }

    _targetAltitudeAMSL = vehicle->altitudeAMSL()->rawValue().toDouble() + _targetAltitude;
    if (!std::isfinite(_targetAltitudeAMSL)) {
        return false;
    }

    if (vehicle->isMavCommandPending(vehicle->defaultComponentId(), MAV_CMD_NAV_TAKEOFF)) {
        return false;
    }

    _initialFlightMode = vehicle->flightMode();
    dispatched(vehicle);
    watchForAck(vehicle, MAV_CMD_NAV_TAKEOFF);
    vehicle->guidedModeTakeoff(_targetAltitude);

    return true;
}

bool TakeoffCommand::checkPostCondition(Vehicle* vehicle) const
{
    if (!dispatchedTo(vehicle)) {
        return false;
    }

    const QString takeoffMode = vehicle->firmwarePlugin()->takeOffFlightMode();
    return vehicle->flying() || acknowledgedBy(vehicle) ||
           (!takeoffMode.isEmpty() && _initialFlightMode != takeoffMode && vehicle->flightMode() == takeoffMode);
}

bool TakeoffCommand::isCompleted(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) && vehicle->flying() && vehicle->altitudeAMSL()->rawValue().isValid() &&
           std::isfinite(vehicle->altitudeAMSL()->rawValue().toDouble()) &&
           vehicle->altitudeAMSL()->rawValue().toDouble() >= _targetAltitudeAMSL - 0.5;
}

void TakeoffCommand::cancel(Vehicle* vehicle)
{
    Command::cancel(vehicle);
    pauseIfFlying(vehicle);
}
