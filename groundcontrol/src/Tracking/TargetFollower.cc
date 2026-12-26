#include "TargetFollower.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QStringList>
#include <algorithm>
#include <utility>

#include "FactMetaData.h"
#include "ObjectSelection.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(TargetFollowerLog, "Tracking.TargetFollower")

using Mode = FollowVehicleStatus::Mode;

namespace {

// Values of COM_OBL_RC_ACT
constexpr int kConnectionLossReturn = 3;
constexpr int kConnectionLossHold = 5;

TargetFollower::Clock steadyClock()
{
    QElapsedTimer timer;
    timer.start();
    return [timer]() { return timer.elapsed(); };
}

QString horizontalDistance(double meters)
{
    return QStringLiteral("%1 %2")
        .arg(qRound(FactMetaData::metersToAppSettingsHorizontalDistanceUnits(meters).toDouble()))
        .arg(FactMetaData::appSettingsHorizontalDistanceUnitsString());
}

QString verticalDistance(double meters)
{
    return QStringLiteral("%1 %2")
        .arg(qRound(FactMetaData::metersToAppSettingsVerticalDistanceUnits(meters).toDouble()))
        .arg(FactMetaData::appSettingsVerticalDistanceUnitsString());
}

QString followableClassNames()
{
    QStringList names;
    for (const std::string_view name : kFollowableClasses) {
        names.append(QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size())));
    }
    return names.join(QStringLiteral(", "));
}

}  // namespace

TargetFollower::TargetFollower(FollowVehicleInterface* vehicle, ObjectSelection* selection, QObject* parent,
                               Clock clock)
    : QObject(parent), _vehicle(vehicle), _selection(selection), _clock(clock ? std::move(clock) : steadyClock())
{
    _timer.setTimerType(Qt::PreciseTimer);
    _timer.setInterval(kFollowUpdateIntervalMs);
    (void) connect(&_timer, &QTimer::timeout, this, &TargetFollower::update);
    (void) connect(_selection, &ObjectSelection::changed, this, &TargetFollower::_onSelectionChanged);
    (void) connect(_vehicle, &FollowVehicleInterface::voiceCommandStarting, this,
                   &TargetFollower::_onVoiceCommandStarting, Qt::DirectConnection);
    _updateStartConditions();
}

TargetFollower::~TargetFollower()
{
    if (active()) {
        _requestHoldAtOnce();
    }
}

bool TargetFollower::start(int objectId, int vehicleId)
{
    _updateStartConditions();
    if (!canStart() || objectId != _selection->objectId() || vehicleId != _vehicleId) {
        return false;
    }
    _vehicle->lock();
    const FollowVehicleStatus status = _vehicle->status();
    _targetId = objectId;
    _targetName = tr("%1 #%2").arg(_selection->label()).arg(objectId);
    _startAltitude = status.altitude;
    _startPosition = status.position;
    _startMode = status.mode;
    _startTime = _clock();
    _endReason = EndReason::None;
    _offboardRequested = false;
    _offboardActive = false;
    _targetLost = false;
    _videoLost = false;
    _holdRequests = 0;
    _holdFailed = false;
    _elapsedSeconds = 0;
    _distanceMeters = 0;
    _forwardSpeed = 0.0;
    _backwardUpdateTime = _startTime;
    _lastBackwardTime = _startTime;
    _backwardDistance = 0.0;
    _backwardMeters = 0;
    _controlLaw.reset();
    qCDebug(TargetFollowerLog) << "Start following" << _targetName << "with vehicle" << status.id;
    _setState(State::Starting);
    emit progressChanged();
    _updateStartConditions();
    _timer.start();
    update();
    return true;
}

void TargetFollower::stop()
{
    _end(EndReason::StoppedByUser);
}

void TargetFollower::prepareToClose()
{
    if (active()) {
        _end(EndReason::Closing);
        _requestHoldAtOnce();
    }
}

void TargetFollower::setDetectionRunning(bool running)
{
    _detectionRunning = running;
    if (!running) {
        if (_state == State::Stopping && _endReason == EndReason::SelectionChanged) {
            // Detection removes all objects just before it reports that it has stopped.
            _endReason = EndReason::DetectionStopped;
            emit stateChanged();
        }
        _end(EndReason::DetectionStopped);
    }
    _updateStartConditions();
}

void TargetFollower::update()
{
    if (_state == State::Idle) {
        if (_selection->objectId() == 0) {
            _timer.stop();
        }
        _updateStartConditions();
        return;
    }
    const FollowVehicleStatus status = _vehicle->status();
    if (_state == State::Stopping) {
        _updateStopping(status);
    } else if (_checkConditions(status)) {
        _updateProgress(status);
        if (_state == State::Starting) {
            _updateStarting(status);
        } else {
            _updateFollowing(status);
        }
    }
    _updateStartConditions();
}

QString TargetFollower::statusText() const
{
    switch (_state) {
        case State::Idle:
            break;
        case State::Starting:
            return tr("Starting to follow %1").arg(_targetName);
        case State::Following:
            return tr("Following %1").arg(_targetName);
        case State::TargetLost:
            return _videoLost ? tr("No video, waiting for %1").arg(_targetName)
                              : tr("Target lost: %1").arg(_targetName);
        case State::Stopping:
            return tr("Stopping");
    }

    QString text;
    switch (_endReason) {
        case EndReason::None:
            return QString();
        case EndReason::StoppedByUser:
        case EndReason::Closing:
            text = tr("Tracking stopped");
            break;
        case EndReason::TargetNotFound:
            text = tr("Tracking ended: target lost");
            break;
        case EndReason::VideoLost:
            text = tr("Tracking ended: no video");
            break;
        case EndReason::SelectionChanged:
            text = tr("Tracking ended: the selection has changed");
            break;
        case EndReason::ModeChanged:
            text = tr("Tracking ended: the flight mode was changed");
            break;
        case EndReason::VoiceCommand:
            text = tr("Tracking ended: voice command");
            break;
        case EndReason::DetectionStopped:
            text = tr("Tracking ended: object detection stopped");
            break;
        case EndReason::LowBattery:
            text = tr("Tracking ended: the battery is low");
            break;
        case EndReason::TimeLimit:
            text = tr("Tracking ended: time limit of %1 s").arg(maxDurationSeconds());
            break;
        case EndReason::DistanceLimit:
            text = tr("Tracking ended: distance limit of %1").arg(horizontalDistance(kFollowMaxDistance));
            break;
        case EndReason::BackwardLimit:
            text = tr("Tracking ended: backward limit of %1").arg(horizontalDistance(kFollowMaxBackwardDistance));
            break;
        case EndReason::VehicleChanged:
            text = tr("Tracking ended: another vehicle is active");
            break;
        case EndReason::Landed:
            text = tr("Tracking ended: the vehicle has landed");
            break;
        case EndReason::ConnectionLost:
            text = tr("Tracking ended: connection to the vehicle lost");
            break;
        case EndReason::OffboardRefused:
            text = tr("Tracking ended: the vehicle did not accept Offboard mode");
            break;
    }
    return _holdFailed ? tr("%1. The vehicle did not confirm Hold mode!").arg(text) : text;
}

bool TargetFollower::endedByProblem() const
{
    if (active() || _endReason == EndReason::None) {
        return false;
    }
    return _holdFailed || (_endReason != EndReason::StoppedByUser && _endReason != EndReason::Closing &&
                           _endReason != EndReason::VoiceCommand && _endReason != EndReason::ModeChanged);
}

void TargetFollower::_onSelectionChanged()
{
    const int objectId = _selection->objectId();
    if (objectId != _measuredId) {
        _controlLaw.reset();
        _measuredId = objectId;
    }
    if (_selection->state() == ObjectSelection::State::Visible) {
        (void) _controlLaw.addMeasurement(_selection->boundingBox(), _clock());
    }

    if (_state == State::Idle) {
        if (objectId != 0 && !_timer.isActive()) {
            _timer.start();
        }
        _updateStartConditions();
    } else if (_state != State::Stopping) {
        if (objectId == _targetId) {
            _targetLost = _selection->state() == ObjectSelection::State::Lost;
            if (_targetLost) {
                update();  // Stop without waiting for the timer
            }
        } else if (objectId == 0 && (_targetLost || _state == State::TargetLost)) {
            _end(_videoLost ? EndReason::VideoLost : EndReason::TargetNotFound);  // Forgotten by the tracker
        } else {
            _end(EndReason::SelectionChanged);
        }
    }
}

void TargetFollower::_onVoiceCommandStarting()
{
    if (active()) {
        // The voice command is sent next. Nothing may be sent after it, so do not wait for the vehicle.
        _requestHoldAtOnce();
        _finish(EndReason::VoiceCommand);
    }
}

void TargetFollower::_updateStartConditions()
{
    const FollowVehicleStatus status = _vehicle->status();
    QString problem;
    if (active()) {
        problem = tr("Tracking is active");
    } else {
        problem = _findTargetProblem();
        if (problem.isEmpty()) {
            problem = _findVehicleProblem(status);
        }
    }
    const QString warning = _findWarning(status);
    if (problem != _startProblem || warning != _startWarning || status.id != _vehicleId) {
        _startProblem = problem;
        _startWarning = warning;
        _vehicleId = status.id;
        emit startConditionsChanged();
    }
}

QString TargetFollower::_findTargetProblem() const
{
    if (!_detectionRunning) {
        return tr("Object detection is off");
    }
    if (_selection->state() == ObjectSelection::State::None) {
        return tr("Select an object");
    }
    if (!isFollowableClass(_selection->label())) {
        return tr("Can only track: %1").arg(followableClassNames());
    }
    if (_selection->state() == ObjectSelection::State::Lost) {
        return tr("The object is lost");
    }
    if (!_controlLaw.hasRecentMeasurement(_clock())) {
        return tr("No current video");
    }
    const QRectF box = _selection->boundingBox();
    const double edgeMargin = FollowParameters().edgeMargin;
    if (box.height() > kFollowMaxBoxHeight) {
        return tr("The object is too close");
    }
    if (box.top() <= edgeMargin || box.bottom() >= 1.0 - edgeMargin) {
        return tr("The object is not completely visible");
    }
    if (box.height() < kFollowMinBoxHeight) {
        return tr("The object is too far away");
    }
    return QString();
}

QString TargetFollower::_findVehicleProblem(const FollowVehicleStatus& status)
{
    if (!status.connected) {
        return tr("No connected vehicle");
    }
    if (!status.supported) {
        return tr("Needs a PX4 multicopter");
    }
    if (status.voiceCommandRunning) {
        return tr("A voice command is running");
    }
    if (!status.flying) {
        return tr("The vehicle is not flying");
    }
    if (status.batteryLow) {
        return tr("The battery is low");
    }
    if (status.mode != Mode::Hold && status.mode != Mode::Position) {
        return tr("Switch to Hold or Position mode");
    }
    if (!(status.altitude >= kFollowMinAltitude)) {  // Also true for NaN
        return tr("Climb to at least %1").arg(verticalDistance(kFollowMinAltitude));
    }
    if (!status.position.isValid()) {
        return tr("The vehicle position is unknown");
    }
    return QString();
}

QString TargetFollower::_findWarning(const FollowVehicleStatus& status)
{
    if (!status.connected || !status.supported) {
        return QString();
    }
    switch (status.connectionLossAction) {
        case kConnectionLossReturn:
        case kConnectionLossHold:
            return QString();
        case -1:
            return tr("It is unknown what the vehicle does if the connection is lost (COM_OBL_RC_ACT).");
        default:
            return tr("The vehicle will neither hold nor return if the connection is lost (COM_OBL_RC_ACT).");
    }
}

bool TargetFollower::_checkConditions(const FollowVehicleStatus& status)
{
    if (!status.connected) {
        // Probably does not arrive. Nothing more is sent, because the mode may have changed in the meantime.
        _standStill();
        _finish(EndReason::ConnectionLost);
        return false;
    }

    // This comes before everything that leads to Hold mode, because the operator's choice has priority.
    if (_offboardRequested && status.mode == Mode::Offboard) {
        _offboardActive = true;
    } else if (_offboardActive || status.mode != _startMode) {
        _finish(EndReason::ModeChanged);
        return false;
    }

    _updateBackwardDistance();
    if (!status.active) {
        _end(EndReason::VehicleChanged);
    } else if (!status.flying) {
        _end(EndReason::Landed);
    } else if (status.batteryLow) {
        _end(EndReason::LowBattery);
    } else if (_clock() - _startTime >= kFollowMaxDurationMs) {
        _end(EndReason::TimeLimit);
    } else if (status.position.distanceTo(_startPosition) >= kFollowMaxDistance) {
        _end(EndReason::DistanceLimit);
    } else if (_backwardDistance >= kFollowMaxBackwardDistance) {
        _end(EndReason::BackwardLimit);
    }
    return _state != State::Stopping;
}

void TargetFollower::_updateStarting(const FollowVehicleStatus& status)
{
    _standStill();
    const qint64 now = _clock();
    const qint64 elapsed = now - _startTime;
    if (_offboardActive) {
        _setState(State::Following);
        _updateFollowing(status);
    } else if (elapsed >= kFollowStartTimeoutMs) {
        _end(_offboardRequested ? EndReason::OffboardRefused : EndReason::TargetNotFound);
    } else if (!_offboardRequested && elapsed >= kFollowPrepareMs && _findTargetProblem().isEmpty() &&
               _controlLaw.captureDistance(now)) {
        _offboardRequested = true;
        _lastModeRequest = now;
        _vehicle->requestOffboard();
    }
}

void TargetFollower::_updateFollowing(const FollowVehicleStatus& status)
{
    const qint64 now = _clock();
    if (!_targetVisible()) {
        _controlLaw.halt();
        _standStill();
        if (_state == State::Following) {
            _videoLost = _selection->state() == ObjectSelection::State::Visible;
            _lostTime = now;
            _setState(State::TargetLost);
        } else if (now - _lostTime >= kFollowLostTimeoutMs) {
            _end(_videoLost ? EndReason::VideoLost : EndReason::TargetNotFound);
        }
        return;
    }
    _setState(State::Following);
    if (status.heartbeatAgeMs > kFollowTelemetryTimeoutMs) {
        // The altitude and the mode are outdated.
        _controlLaw.halt();
        _standStill();
        return;
    }
    const FollowCommand command = _controlLaw.update(now);
    const double down = std::clamp(kFollowAltitudeGain * (status.altitude - _startAltitude), -kFollowMaxVerticalSpeed,
                                   kFollowMaxVerticalSpeed);
    _sendVelocity(command.forwardSpeed, down, command.yawRate);
}

void TargetFollower::_updateStopping(const FollowVehicleStatus& status)
{
    if (!_offboardRequested || !status.connected) {
        _finish(_endReason);
        return;
    }

    // Only a mode that was reported after the last request tells whether the operator has changed it.
    const qint64 now = _clock();
    const qint64 reportTime = now - status.heartbeatAgeMs;
    if (reportTime > _stopTime && reportTime >= _lastModeRequest + kFollowModeDelayMs) {
        if (status.mode != Mode::Offboard) {
            _finish(_endReason);
            return;
        }
        if (_holdRequests < kFollowMaxHoldRequests) {
            _standStill();
            _requestHold();
            return;
        }
    } else if (now - _stopTime < kFollowStopTimeoutMs) {
        _standStill();
        return;
    }
    _holdFailed = true;
    _finish(_endReason);
}

void TargetFollower::_updateProgress(const FollowVehicleStatus& status)
{
    const int seconds = static_cast<int>((_clock() - _startTime) / 1000);
    const int meters = qRound(status.position.distanceTo(_startPosition));
    const int backwardMeters = static_cast<int>(_backwardDistance);
    if (seconds != _elapsedSeconds || meters != _distanceMeters || backwardMeters != _backwardMeters) {
        _elapsedSeconds = seconds;
        _distanceMeters = meters;
        _backwardMeters = backwardMeters;
        emit progressChanged();
    }
}

bool TargetFollower::_targetVisible() const
{
    return _selection->objectId() == _targetId && _selection->state() == ObjectSelection::State::Visible &&
           _controlLaw.hasRecentMeasurement(_clock());
}

void TargetFollower::_end(EndReason reason)
{
    if (_state == State::Idle || _state == State::Stopping) {
        return;
    }
    qCDebug(TargetFollowerLog) << "Stop following:" << reason;
    _endReason = reason;
    _stopTime = _clock();
    if (_offboardRequested) {
        _standStill();
    }
    _setState(State::Stopping);
}

void TargetFollower::_finish(EndReason reason)
{
    qCDebug(TargetFollowerLog) << "Following ended:" << reason;
    _endReason = reason;
    _offboardRequested = false;
    _vehicle->release();
    _setMovingBackward(false);
    _setState(State::Idle);
    _updateStartConditions();
}

void TargetFollower::_standStill()
{
    _sendVelocity(0.0, 0.0, 0.0);
}

void TargetFollower::_sendVelocity(double forward, double down, double yawRate)
{
    _updateBackwardDistance();
    _forwardSpeed = forward;
    _vehicle->sendVelocity(forward, down, yawRate);
    _setMovingBackward(forward <= -kFollowBackwardNotice);
}

void TargetFollower::_updateBackwardDistance()
{
    // Calculated from the commands, because the reported position is not exact enough for short distances.
    const qint64 now = _clock();
    if (_forwardSpeed < 0.0) {
        _backwardDistance -= _forwardSpeed * static_cast<double>(now - _backwardUpdateTime) / 1000.0;
        _lastBackwardTime = now;
    } else if (now - _lastBackwardTime >= kFollowBackwardPauseMs) {
        _backwardDistance = 0.0;
    }
    _backwardUpdateTime = now;
}

void TargetFollower::_setMovingBackward(bool movingBackward)
{
    if (_movingBackward != movingBackward) {
        _movingBackward = movingBackward;
        emit movingBackwardChanged();
    }
}

void TargetFollower::_requestHoldAtOnce()
{
    const FollowVehicleStatus status = _vehicle->status();
    const bool leftOffboard = _offboardActive && status.mode != Mode::Offboard;
    if (_offboardRequested && _holdRequests == 0 && status.connected && !leftOffboard) {
        _standStill();
        _requestHold();
    }
}

void TargetFollower::_requestHold()
{
    ++_holdRequests;
    _lastModeRequest = _clock();
    _vehicle->requestHold();
}

void TargetFollower::_setState(State state)
{
    if (_state != state) {
        _state = state;
        emit stateChanged();
    }
}
