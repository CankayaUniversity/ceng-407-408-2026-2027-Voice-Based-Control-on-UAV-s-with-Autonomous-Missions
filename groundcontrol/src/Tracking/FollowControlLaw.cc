#include "FollowControlLaw.h"

#include <QtCore/QtMath>
#include <algorithm>
#include <cmath>

namespace {

/// Tolerance for boxes that end exactly at the edge of the picture.
constexpr double kRounding = 1e-6;

/// Weight of a new value in a low-pass filter that is updated at irregular intervals.
double smoothingWeight(double seconds, double timeConstant)
{
    return timeConstant > 0.0 ? 1.0 - std::exp(-seconds / timeConstant) : 1.0;
}

/// Reduces the size of a value, so that it does not jump at the limit of the deadband.
double applyDeadband(double value, double deadband)
{
    return std::copysign(std::max(std::abs(value) - deadband, 0.0), value);
}

double moveTowards(double value, double target, double maxChange)
{
    return value + std::clamp(target - value, -maxChange, maxChange);
}

/// Changes a speed with different limits for getting faster and slower. A change of direction stops at zero first.
double changeSpeed(double speed, double target, double maxIncrease, double maxDecrease)
{
    if (speed * target < 0.0) {
        return moveTowards(speed, 0.0, maxDecrease);
    }
    return moveTowards(speed, target, std::abs(target) > std::abs(speed) ? maxIncrease : maxDecrease);
}

}  // namespace

FollowControlLaw::FollowControlLaw(const FollowParameters& parameters) : _parameters(parameters) {}

void FollowControlLaw::reset()
{
    *this = FollowControlLaw(_parameters);
}

bool FollowControlLaw::addMeasurement(const QRectF& box, qint64 timeMs)
{
    // The comparisons are also false for NaN.
    const bool valid = box.width() > 0.0 && box.height() > 0.0 && box.left() >= -kRounding && box.top() >= -kRounding &&
                       box.right() <= 1.0 + kRounding && box.bottom() <= 1.0 + kRounding;
    if (!valid || (_lastMeasurement && timeMs <= *_lastMeasurement)) {
        return false;
    }

    const double halfWidth = std::tan(qDegreesToRadians(_parameters.horizontalFovDeg) / 2.0);
    const double angle = std::atan((2.0 * box.center().x() - 1.0) * halfWidth);
    const bool cutOff = box.top() <= _parameters.edgeMargin || box.bottom() >= 1.0 - _parameters.edgeMargin;

    if (hasRecentMeasurement(timeMs)) {
        const double seconds = static_cast<double>(timeMs - *_lastMeasurement) / 1000.0;
        _angle += smoothingWeight(seconds, _parameters.angleSmoothingSec) * (angle - _angle);
        // The object is at least as high as the visible part, so only a higher box tells something new.
        if (!cutOff || box.height() > _boxHeight) {
            _boxHeight += smoothingWeight(seconds, _parameters.heightSmoothingSec) * (box.height() - _boxHeight);
        }
    } else {
        _angle = angle;
        _boxHeight = box.height();
    }
    _cutOff = cutOff;
    _lastMeasurement = timeMs;
    return true;
}

bool FollowControlLaw::captureDistance(qint64 timeMs)
{
    if (!hasRecentMeasurement(timeMs) || _cutOff) {
        return false;
    }
    _wantedBoxHeight = _boxHeight;
    return true;
}

bool FollowControlLaw::hasRecentMeasurement(qint64 timeMs) const
{
    return _lastMeasurement && timeMs - *_lastMeasurement < _parameters.measurementTimeoutMs;
}

FollowCommand FollowControlLaw::update(qint64 timeMs)
{
    const qint64 interval =
        _lastUpdate ? std::clamp<qint64>(timeMs - *_lastUpdate, 0, _parameters.maxUpdateIntervalMs) : 0;
    const double seconds = static_cast<double>(interval) / 1000.0;
    _lastUpdate = timeMs;

    FollowCommand target;
    if (_wantedBoxHeight > 0.0 && hasRecentMeasurement(timeMs)) {
        target = {_targetForwardSpeed(), _targetYawRate()};
    }
    _command.forwardSpeed = changeSpeed(_command.forwardSpeed, target.forwardSpeed,
                                        _parameters.maxAcceleration * seconds, _parameters.maxDeceleration * seconds);
    _command.yawRate =
        moveTowards(_command.yawRate, target.yawRate, qDegreesToRadians(_parameters.maxYawAccelDeg) * seconds);
    return _command;
}

double FollowControlLaw::_targetYawRate() const
{
    const double maxRate = qDegreesToRadians(_parameters.maxYawRateDeg);
    const double error = applyDeadband(_angle, qDegreesToRadians(_parameters.yawDeadbandDeg));
    return std::clamp(_parameters.yawGain * error, -maxRate, maxRate);
}

double FollowControlLaw::_targetForwardSpeed() const
{
    const double error = applyDeadband(_wantedBoxHeight / _boxHeight - 1.0, _parameters.distanceDeadband);
    const double gain = _parameters.distanceGain * std::min(_parameters.fullGainBoxHeight / _wantedBoxHeight, 1.0);
    const double speed = std::clamp(gain * error, -_parameters.maxBackwardSpeed, _parameters.maxForwardSpeed);
    if (speed <= 0.0) {
        return speed;
    }
    if (_cutOff) {
        return 0.0;  // The object looks farther away than it is.
    }
    const double angle = qRadiansToDegrees(std::abs(_angle));
    const double range = _parameters.noForwardAngleDeg - _parameters.slowdownAngleDeg;
    return speed * std::clamp((_parameters.noForwardAngleDeg - angle) / range, 0.0, 1.0);
}
