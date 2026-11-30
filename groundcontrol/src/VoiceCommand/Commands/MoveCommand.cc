#include "MoveCommand.h"

#include <QtCore/QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

#include "Fact.h"
#include "FlyViewSettings.h"
#include "LinkInterface.h"
#include "MAVLinkProtocol.h"
#include "SettingsManager.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

MoveCommand::MoveCommand(const MissionIntent& intent) : Command(intent) {}

MoveCommand::~MoveCommand()
{
    stop();
}

double MoveCommand::maxDistance() const
{
    double limit = std::numeric_limits<double>::quiet_NaN();

    if (auto* settings = SettingsManager::instance()) {
        if (auto* flyView = settings->flyViewSettings()) {
            limit = CommandHelpers::tightenLimit(limit, flyView->maxGoToLocationDistance()->rawValue().toDouble());
        }
    }

    limit = CommandHelpers::tightenLimit(
        limit, CommandHelpers::positiveVehicleParam(targetVehicle(), QStringLiteral("GF_MAX_HOR_DIST")));

    return std::isfinite(limit) ? limit : 100.0;
}

double MoveCommand::maxSpeed(Vehicle* vehicle) const
{
    Vehicle* resolved = vehicle ? vehicle : targetVehicle();

    if (resolved) {
        const double vehicleLimit = resolved->maximumHorizontalSpeedMultirotorMetersSecond();

        if (std::isfinite(vehicleLimit) && vehicleLimit > 0.0) {
            return vehicleLimit;
        }
    }

    return 5.0;
}

bool MoveCommand::hasValidParameters() const
{
    const auto& p = _intent.parameters;
    const QString direction = p.value(VoiceCommandParam::direction()).toString();

    if (direction != QStringLiteral("forward") && direction != QStringLiteral("backward") &&
        direction != QStringLiteral("left") && direction != QStringLiteral("right") &&
        direction != QStringLiteral("north") && direction != QStringLiteral("south") &&
        direction != QStringLiteral("east") && direction != QStringLiteral("west")) {
        return false;
    }

    return CommandHelpers::positiveNumberInRange(p.value(VoiceCommandParam::distance()), maxDistance()) &&
           (!p.contains(VoiceCommandParam::speed()) ||
            CommandHelpers::positiveNumberInRange(p.value(VoiceCommandParam::speed()), maxSpeed()));
}

double MoveCommand::moveSpeed(Vehicle* vehicle) const
{
    if (_intent.parameters.contains(VoiceCommandParam::speed())) {
        return _intent.parameters.value(VoiceCommandParam::speed()).toDouble();
    }

    const double cruise = vehicle->defaultCruiseSpeed();

    return std::min(std::isfinite(cruise) && cruise > 0.0 ? cruise : 1.0, maxSpeed(vehicle));
}

bool MoveCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    if (!checkGuided(vehicle, reason)) {
        return false;
    }

    if (!vehicle->multiRotor()) {
        return failPreCondition(reason, QStringLiteral("Move command is only supported on multirotor vehicles"));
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

    if (offboardMode(vehicle).isEmpty()) {
        return failPreCondition(reason, QStringLiteral("Vehicle does not support Offboard mode"));
    }

    const double speed = moveSpeed(vehicle);
    const double limit = maxSpeed(vehicle);
    if (speed <= 0.0 || speed > limit) {
        return failPreCondition(reason,
                                QStringLiteral("Requested speed exceeds maximum limit (%1 m/s)").arg(limit, 0, 'f', 1));
    }

    return true;
}

bool MoveCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }

    const QString direction = _intent.parameters.value(VoiceCommandParam::direction()).toString();
    double azimuth = 0.0;

    if (direction == QStringLiteral("north")) {
        azimuth = 0.0;
    } else if (direction == QStringLiteral("east")) {
        azimuth = 90.0;
    } else if (direction == QStringLiteral("south")) {
        azimuth = 180.0;
    } else if (direction == QStringLiteral("west")) {
        azimuth = 270.0;
    } else {
        azimuth = vehicle->heading()->rawValue().toDouble();
        if (direction == QStringLiteral("right")) {
            azimuth += 90.0;
        } else if (direction == QStringLiteral("backward")) {
            azimuth += 180.0;
        } else if (direction == QStringLiteral("left")) {
            azimuth -= 90.0;
        }
    }

    _north = std::cos(qDegreesToRadians(azimuth));
    _east = std::sin(qDegreesToRadians(azimuth));
    _start = vehicle->coordinate();
    _distance = _intent.parameters.value(VoiceCommandParam::distance()).toDouble();
    _speed = moveSpeed(vehicle);
    _mode = offboardMode(vehicle);

    dispatched(vehicle);

    QObject::connect(&_timer, &QTimer::timeout, &_timer, [this]() { update(); });
    _timer.setInterval(100);  // PX4 requires >2 Hz setpoints before and during Offboard.
    _elapsed.start();

    if (!sendVelocity(_speed)) {
        stop();
        return false;
    }

    _timer.start();

    return true;
}

bool MoveCommand::checkPostCondition(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) && (_complete || (_modeRequested && vehicle->flightMode() == _mode));
}

bool MoveCommand::isCompleted(Vehicle* vehicle) const
{
    return dispatchedTo(vehicle) && _complete;
}

bool MoveCommand::isFailed(Vehicle* vehicle) const
{
    return vehicle && _dispatched && _vehicle == vehicle && _failed;
}

QString MoveCommand::offboardMode(Vehicle* vehicle)
{
    for (const QString& mode : vehicle->flightModes()) {
        if (mode.compare(QStringLiteral("Offboard"), Qt::CaseInsensitive) == 0) {
            return mode;
        }
    }

    return {};
}

bool MoveCommand::sendVelocity(double speed)
{
    if (!_vehicle || !available(_vehicle)) {
        return false;
    }

    const auto link = _vehicle->vehicleLinkManager()->primaryLink().lock();

    if (!link) {
        return false;
    }

    mavlink_message_t message{};

    // Ignore position, acceleration and yaw; velocity is in earth-fixed NED.
    constexpr uint16_t velocityOnlyMask = 0x0DC7;

    mavlink_msg_set_position_target_local_ned_pack_chan(
        MAVLinkProtocol::instance()->getSystemId(), MAVLinkProtocol::getComponentId(), link->mavlinkChannel(), &message,
        0, _vehicle->id(), _vehicle->defaultComponentId(), MAV_FRAME_LOCAL_NED, velocityOnlyMask, 0, 0, 0,
        static_cast<float>(speed * _north), static_cast<float>(speed * _east), 0, 0, 0, 0, 0, 0);

    return _vehicle->sendMessageOnLinkThreadSafe(link.get(), message);
}

void MoveCommand::update()
{
    // Independent safety limit in case the caller fails to release a timed-out command.
    if (!_vehicle || !available(_vehicle) || !_vehicle->armed() || !_vehicle->flying() || _elapsed.elapsed() >= 30000) {
        fail();
        return;
    }

    const QGeoCoordinate position = _vehicle->coordinate();
    if (!position.isValid()) {
        fail();
        return;
    }

    double commandedSpeed = _speed;
    if (_modeRequested && _vehicle->flightMode() == _mode) {
        if (!_offboardActive) {
            _offboardActive = true;
            _start = position;
        }

        const double traveled = _start.distanceTo(position);
        const double bearing = qDegreesToRadians(_start.azimuthTo(position));
        const double alongTrack = traveled * (std::cos(bearing) * _north + std::sin(bearing) * _east);
        const double remaining = _distance - alongTrack;

        if (remaining <= 0.0) {
            _complete = true;
            stop();
            return;
        }

        // Ramp down linearly over the last ~1s of travel to reduce overshoot without stalling.
        commandedSpeed = std::min(_speed, std::max(0.5, remaining));
    } else if (_offboardActive) {
        fail();
        return;
    }

    if (!sendVelocity(commandedSpeed)) {
        fail();
        return;
    }

    // Prime the Offboard stream for at least a second before switching modes.
    if (!_modeRequested && _elapsed.elapsed() >= 1100) {
        _modeRequested = true;
        _vehicle->setFlightMode(_mode);
    }

    if (_modeRequested && !_offboardActive && _elapsed.elapsed() >= 4000) {
        fail();
    }
}

void MoveCommand::fail()
{
    _failed = true;
    stop();
}

void MoveCommand::cancel(Vehicle* vehicle)
{
    Command::cancel(vehicle);
    stop();
}

void MoveCommand::stop()
{
    _timer.stop();

    if (_vehicle && _modeRequested && _vehicle->flightMode() == _mode) {
        (void) sendVelocity(0.0);
        _vehicle->pauseVehicle();
    }

    _modeRequested = false;
    _offboardActive = false;
}
