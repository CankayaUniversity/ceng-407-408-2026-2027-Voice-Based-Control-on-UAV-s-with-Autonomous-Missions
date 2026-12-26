#include "FollowVehicle.h"

#include "BatteryFactGroupListModel.h"
#include "Fact.h"
#include "LinkInterface.h"
#include "MAVLinkProtocol.h"
#include "MultiVehicleManager.h"
#include "PX4FirmwarePlugin.h"
#include "ParameterManager.h"
#include "QmlObjectListModel.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"
#include "VoiceCommandManager.h"

namespace {

/// Uses velocity and yaw rate, ignores position, acceleration and yaw.
constexpr uint16_t kVelocityAndYawRateMask = POSITION_TARGET_TYPEMASK_X_IGNORE | POSITION_TARGET_TYPEMASK_Y_IGNORE |
                                             POSITION_TARGET_TYPEMASK_Z_IGNORE | POSITION_TARGET_TYPEMASK_AX_IGNORE |
                                             POSITION_TARGET_TYPEMASK_AY_IGNORE | POSITION_TARGET_TYPEMASK_AZ_IGNORE |
                                             POSITION_TARGET_TYPEMASK_YAW_IGNORE;

// The names of the modes are translated by the firmware plugin.
QString offboardMode()
{
    return PX4FirmwarePlugin::tr("Offboard");
}

FollowVehicleStatus::Mode currentMode(const Vehicle* vehicle)
{
    const QString mode = vehicle->flightMode();
    if (mode == offboardMode()) {
        return FollowVehicleStatus::Mode::Offboard;
    }
    if (mode == vehicle->pauseFlightMode()) {
        return FollowVehicleStatus::Mode::Hold;
    }
    if (mode == PX4FirmwarePlugin::tr("Position")) {
        return FollowVehicleStatus::Mode::Position;
    }
    return FollowVehicleStatus::Mode::Other;
}

bool isBatteryLow(Vehicle* vehicle)
{
    QmlObjectListModel* const batteries = vehicle->batteries();
    for (int i = 0; i < batteries->count(); ++i) {
        auto* const battery = qobject_cast<BatteryFactGroup*>((*batteries)[i]);
        const int state = battery ? battery->chargeState()->rawValue().toInt() : MAV_BATTERY_CHARGE_STATE_UNDEFINED;
        if (state >= MAV_BATTERY_CHARGE_STATE_LOW && state <= MAV_BATTERY_CHARGE_STATE_UNHEALTHY) {
            return true;
        }
    }
    return false;
}

int connectionLossAction(Vehicle* vehicle)
{
    ParameterManager* const parameters = vehicle->parameterManager();
    const QString name = QStringLiteral("COM_OBL_RC_ACT");
    if (!parameters->parameterExists(ParameterManager::defaultComponentId, name)) {
        return -1;
    }
    return parameters->getParameter(ParameterManager::defaultComponentId, name)->rawValue().toInt();
}

}  // namespace

FollowVehicle::FollowVehicle(QObject* parent) : FollowVehicleInterface(parent)
{
    MultiVehicleManager* const manager = MultiVehicleManager::instance();
    (void) connect(manager, &MultiVehicleManager::activeVehicleChanged, this, [this](Vehicle* vehicle) {
        if (!_locked) {
            _setVehicle(vehicle);
        }
    });
    _setVehicle(manager->activeVehicle());

    // The manager changes its state before it starts the command. The direct connection makes sure that following has
    // ended by then.
    (void) connect(
        VoiceCommandManager::instance(), &VoiceCommandManager::sessionStateChanged, this,
        [this](VoiceCommandManager::SessionState state) {
            if (state == VoiceCommandManager::SessionState::Executing) {
                emit voiceCommandStarting();
            }
        },
        Qt::DirectConnection);
}

FollowVehicleStatus FollowVehicle::status() const
{
    FollowVehicleStatus status;
    status.voiceCommandRunning =
        VoiceCommandManager::instance()->sessionState() == VoiceCommandManager::SessionState::Executing;
    if (!_vehicle) {
        return status;
    }
    const VehicleLinkManager* const linkManager = _vehicle->vehicleLinkManager();
    status.id = _vehicle->id();
    status.connected = !linkManager->communicationLost() && !linkManager->primaryLink().expired();
    status.active = _vehicle == MultiVehicleManager::instance()->activeVehicle();
    status.supported = _vehicle->px4Firmware() && _vehicle->multiRotor();
    status.flying = _vehicle->flying();
    status.batteryLow = isBatteryLow(_vehicle);
    status.mode = currentMode(_vehicle);
    if (_heartbeatTimer.isValid()) {
        status.heartbeatAgeMs = _heartbeatTimer.elapsed();
    }
    status.altitude = _vehicle->altitudeRelative()->rawValue().toDouble();
    status.position = _vehicle->coordinate();
    status.connectionLossAction = connectionLossAction(_vehicle);
    return status;
}

void FollowVehicle::lock()
{
    _locked = true;
}

void FollowVehicle::release()
{
    _locked = false;
    _setVehicle(MultiVehicleManager::instance()->activeVehicle());
}

void FollowVehicle::sendVelocity(double forward, double down, double yawRate)
{
    if (!_vehicle) {
        return;
    }
    const SharedLinkInterfacePtr link = _vehicle->vehicleLinkManager()->primaryLink().lock();
    if (!link) {
        return;
    }
    mavlink_message_t message{};
    (void) mavlink_msg_set_position_target_local_ned_pack_chan(
        MAVLinkProtocol::instance()->getSystemId(), MAVLinkProtocol::getComponentId(), link->mavlinkChannel(), &message,
        0, _vehicle->id(), _vehicle->defaultComponentId(), MAV_FRAME_BODY_NED, kVelocityAndYawRateMask, 0, 0, 0,
        static_cast<float>(forward), 0, static_cast<float>(down), 0, 0, 0, 0, static_cast<float>(yawRate));
    (void) _vehicle->sendMessageOnLinkThreadSafe(link.get(), message);
}

void FollowVehicle::requestOffboard()
{
    if (_vehicle) {
        _vehicle->setFlightMode(offboardMode());
    }
}

void FollowVehicle::requestHold()
{
    // Not pauseVehicle(): while its MAV_CMD_DO_REPOSITION waits for an answer, the same command from a voice command
    // that follows would be rejected as a duplicate.
    if (_vehicle) {
        _vehicle->setFlightMode(_vehicle->pauseFlightMode());
    }
}

void FollowVehicle::_setVehicle(Vehicle* vehicle)
{
    if (_vehicle == vehicle) {
        return;
    }
    if (_vehicle) {
        disconnect(_vehicle, nullptr, this, nullptr);
    }
    _vehicle = vehicle;
    _heartbeatTimer.invalidate();
    if (_vehicle) {
        (void) connect(_vehicle, &Vehicle::mavlinkMessageReceived, this, &FollowVehicle::_onMessage);
    }
}

void FollowVehicle::_onMessage(const mavlink_message_t& message)
{
    if (message.msgid == MAVLINK_MSG_ID_HEARTBEAT && message.compid == _vehicle->defaultComponentId()) {
        _heartbeatTimer.start();
    }
}
