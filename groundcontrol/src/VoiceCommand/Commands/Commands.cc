#include "Commands.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "MultiVehicleManager.h"
#include "PX4FirmwarePlugin.h"
#include "ParameterManager.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"
#include "VehicleSupports.h"

namespace CommandHelpers {

bool positiveNumberInRange(const QVariant& value, double maxValue)
{
    bool ok = false;
    const double number = value.toDouble(&ok);

    return ok && std::isfinite(number) && number > 0.0 && number <= maxValue;
}

double positiveVehicleParam(Vehicle* vehicle, const QString& name)
{
    if (!vehicle || !vehicle->parameterManager() ||
        !vehicle->parameterManager()->parameterExists(ParameterManager::defaultComponentId, name)) {
        return std::numeric_limits<double>::quiet_NaN();
    }

    const double value =
        vehicle->parameterManager()->getParameter(ParameterManager::defaultComponentId, name)->rawValue().toDouble();

    return std::isfinite(value) && value > 0.0 ? value : std::numeric_limits<double>::quiet_NaN();
}

double tightenLimit(double current, double candidate)
{
    if (!std::isfinite(candidate) || candidate <= 0.0) {
        return current;
    }

    return std::isfinite(current) && current > 0.0 ? std::min(current, candidate) : candidate;
}

}  // namespace CommandHelpers

Vehicle* Command::targetVehicle() const
{
    auto* manager = MultiVehicleManager::instance();

    if (!manager) {
        return nullptr;
    }

    return _intent.targetVehicleId != -1 ? manager->getVehicleById(_intent.targetVehicleId) : manager->activeVehicle();
}

Command::~Command()
{
    QObject::disconnect(_ackConnection);
}

bool Command::available(Vehicle* vehicle) const
{
    return vehicle && (_intent.targetVehicleId == -1 || _intent.targetVehicleId == vehicle->id()) &&
           vehicle->vehicleLinkManager() && vehicle->vehicleLinkManager()->primaryLink().lock();
}

bool Command::guided(Vehicle* vehicle) const
{
    return available(vehicle) && vehicle->supports() && vehicle->supports()->guidedMode() && vehicle->firmwarePlugin();
}

bool Command::dispatchedTo(Vehicle* vehicle) const
{
    return _dispatched && _vehicle == vehicle && available(vehicle);
}

void Command::dispatched(Vehicle* vehicle)
{
    _vehicle = vehicle;
    _dispatched = true;
}

MAV_CMD Command::guidedChangeAckCommand(Vehicle* vehicle)
{
    // PX4 sends DO_REPOSITION for guided altitude and heading changes. Other
    // plugins use different messages, so their completion is telemetry-only.
    return vehicle && qobject_cast<PX4FirmwarePlugin*>(vehicle->firmwarePlugin()) ? MAV_CMD_DO_REPOSITION
                                                                                  : MAV_CMD_ENUM_END;
}

void Command::watchForAck(Vehicle* vehicle, MAV_CMD command)
{
    if (!vehicle || command == MAV_CMD_ENUM_END) {
        return;
    }

    _awaitingAck = true;
    const int component = vehicle->defaultComponentId();
    _ackConnection = QObject::connect(
        vehicle, &Vehicle::mavCommandResult, vehicle,
        [this, vehicle, component, command](int vehicleId, int targetComponent, int resultCommand, int result,
                                            int failureCode) {
            if (vehicleId != vehicle->id() || targetComponent != component || resultCommand != command) {
                return;
            }
            _ackAccepted = result == MAV_RESULT_ACCEPTED && failureCode == Vehicle::MavCmdResultCommandResultOnly;
            _ackFailed = !_ackAccepted;
            QObject::disconnect(_ackConnection);
        });
}

bool Command::acknowledgedBy(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) && (!_awaitingAck || _ackAccepted);
}

bool Command::isFailed(Vehicle* vehicle) const
{
    return vehicle && _dispatched && _vehicle == vehicle && _ackFailed;
}
