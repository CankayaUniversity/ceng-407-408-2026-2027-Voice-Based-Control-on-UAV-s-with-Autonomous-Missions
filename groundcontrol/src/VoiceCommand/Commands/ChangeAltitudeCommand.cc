#include "ChangeAltitudeCommand.h"

#include <cmath>
#include <limits>

#include "Fact.h"
#include "FlyViewSettings.h"
#include "SettingsManager.h"
#include "Vehicle.h"

ChangeAltitudeCommand::ChangeAltitudeCommand(const MissionIntent& intent) : Command(intent) {}

bool ChangeAltitudeCommand::hasValidParameters() const
{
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

bool ChangeAltitudeCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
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

    if (!vehicle->altitudeRelative()->rawValue().isValid() ||
        !std::isfinite(vehicle->altitudeRelative()->rawValue().toDouble())) {
        return failPreCondition(reason, QStringLiteral("Vehicle relative altitude telemetry is unavailable"));
    }

    if (!vehicle->homePosition().isValid() || !std::isfinite(vehicle->homePosition().altitude())) {
        return failPreCondition(reason, QStringLiteral("Vehicle home position is unavailable"));
    }

    return true;
}

bool ChangeAltitudeCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }

    _target = _intent.parameters.value(VoiceCommandParam::altitude()).toDouble();

    const double difference = _target - vehicle->altitudeRelative()->rawValue().toDouble();
    const MAV_CMD ackCommand = std::abs(difference) > 0.5 ? guidedChangeAckCommand(vehicle) : MAV_CMD_ENUM_END;

    if (ackCommand != MAV_CMD_ENUM_END && vehicle->isMavCommandPending(vehicle->defaultComponentId(), ackCommand)) {
        return false;
    }

    dispatched(vehicle);

    if (std::abs(difference) > 0.5) {
        watchForAck(vehicle, ackCommand);
        vehicle->guidedModeChangeAltitude(difference, false);
    }

    return true;
}

bool ChangeAltitudeCommand::checkPostCondition(Vehicle* vehicle) const
{
    return acknowledgedBy(vehicle);
}

bool ChangeAltitudeCommand::isCompleted(Vehicle* vehicle) const
{
    if (!dispatchedTo(vehicle) || !vehicle->altitudeRelative()->rawValue().isValid()) {
        return false;
    }

    const double altitude = vehicle->altitudeRelative()->rawValue().toDouble();
    return std::isfinite(altitude) && std::abs(altitude - _target) <= 0.5;
}

void ChangeAltitudeCommand::cancel(Vehicle* vehicle)
{
    Command::cancel(vehicle);
    pauseIfFlying(vehicle);
}
