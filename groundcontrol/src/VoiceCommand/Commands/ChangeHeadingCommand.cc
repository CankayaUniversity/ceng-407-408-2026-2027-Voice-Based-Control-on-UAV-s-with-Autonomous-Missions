#include "ChangeHeadingCommand.h"

#include <cmath>

#include "Fact.h"
#include "Vehicle.h"
#include "VehicleSupports.h"

ChangeHeadingCommand::ChangeHeadingCommand(const MissionIntent& intent) : Command(intent) {}

bool ChangeHeadingCommand::hasValidParameters() const
{
    bool ok = false;
    const double heading = _intent.parameters.value(VoiceCommandParam::heading()).toDouble(&ok);

    return ok && std::isfinite(heading) && heading >= 0.0 && heading <= 360.0;
}

bool ChangeHeadingCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    if (!checkGuided(vehicle, reason)) {
        return false;
    }

    if (!vehicle->supports()->changeHeading()) {
        return failPreCondition(reason, QStringLiteral("Vehicle does not support changing heading"));
    }

    if (!vehicle->armed()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is not armed"));
    }

    if (!vehicle->flying()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is not flying"));
    }

    if (!vehicle->coordinate().isValid()) {
        return failPreCondition(reason, QStringLiteral("Vehicle GPS position is unavailable"));
    }

    if (!vehicle->heading()->rawValue().isValid() || !std::isfinite(vehicle->heading()->rawValue().toDouble())) {
        return failPreCondition(reason, QStringLiteral("Vehicle heading telemetry is unavailable"));
    }

    return true;
}

bool ChangeHeadingCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }

    _target = _intent.parameters.value(VoiceCommandParam::heading()).toDouble();

    const MAV_CMD ackCommand = guidedChangeAckCommand(vehicle);
    if (ackCommand != MAV_CMD_ENUM_END && vehicle->isMavCommandPending(vehicle->defaultComponentId(), ackCommand)) {
        return false;
    }

    dispatched(vehicle);

    watchForAck(vehicle, ackCommand);
    vehicle->guidedModeChangeHeading(vehicle->coordinate().atDistanceAndAzimuth(10.0, _target));

    return true;
}

bool ChangeHeadingCommand::checkPostCondition(Vehicle* vehicle) const
{
    return acknowledgedBy(vehicle);
}

bool ChangeHeadingCommand::isCompleted(Vehicle* vehicle) const
{
    if (!dispatchedTo(vehicle)) {
        return false;
    }

    const double heading = vehicle->heading()->rawValue().toDouble();

    return std::isfinite(heading) && std::abs(std::remainder(heading - _target, 360.0)) <= 5.0;
}

void ChangeHeadingCommand::cancel(Vehicle* vehicle)
{
    Command::cancel(vehicle);
    pauseIfFlying(vehicle);
}
