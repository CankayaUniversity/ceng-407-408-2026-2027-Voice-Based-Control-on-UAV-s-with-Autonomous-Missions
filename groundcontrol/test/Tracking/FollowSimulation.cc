#include "FollowSimulation.h"

#include <QtCore/QtMath>
#include <cmath>

namespace {

constexpr int kStepMs = 10;
constexpr int kCommandIntervalMs = 100;
constexpr int kCaptureTimeMs = 1100;  ///< The person is observed for this long before the vehicle may move

// Measured with the simulated vehicle of PX4 (gz_x500). It starts to react to a new speed after the first time and
// reaches 63 % of it after the second one.
constexpr int kSpeedDeadTimeMs = 300;
constexpr double kSpeedDelay = 0.4;
constexpr double kYawRateDelay = 0.2;
constexpr double kPitchDelay = 0.15;
constexpr double kDrag = 0.15;         ///< Deceleration per speed, 1/s
constexpr double kGravity = 9.81;
constexpr double kCameraOffset = 0.2;  ///< Meters above the reference point of the altitude

constexpr double kPersonHeight = 1.8;
constexpr double kPersonWidth = 0.6;
constexpr double kStepsPerSecond = 2.0;

}  // namespace

QList<FollowSimulation::Sample> FollowSimulation::run(double seconds)
{
    QList<Sample> samples;
    const qint64 end = _timeMs + qRound64(seconds * 1000.0);
    for (; _timeMs < end; _timeMs += kStepMs) {
        if (_timeMs % _config.frameIntervalMs == 0) {
            if (const std::optional<QRectF> box = _box()) {
                _delayedBoxes.emplace_back(_timeMs + _config.latencyMs, *box);
            }
        }
        while (!_delayedBoxes.empty() && _delayedBoxes.front().first <= _timeMs) {
            (void) _controlLaw.addMeasurement(_delayedBoxes.front().second, _timeMs);
            _delayedBoxes.pop_front();
        }
        if (_timeMs % kCommandIntervalMs == 0) {
            if (!_captured && _timeMs >= kCaptureTimeMs) {
                _captured = _controlLaw.captureDistance(_timeMs);
            }
            _command = _controlLaw.update(_timeMs);
            const Point person = _relativePosition();
            samples.append({static_cast<double>(_timeMs) / 1000.0, std::hypot(person.x, person.y),
                            qRadiansToDegrees(std::atan2(person.y, person.x)), _command, _speed, _box().has_value()});
        }
        _move(kStepMs / 1000.0);
    }
    return samples;
}

FollowSimulation::Point FollowSimulation::_relativePosition() const
{
    const Point person = _config.path(static_cast<double>(_timeMs) / 1000.0);
    const double x = person.x - _vehicle.x;
    const double y = person.y - _vehicle.y;
    return {std::cos(_heading) * x + std::sin(_heading) * y, -std::sin(_heading) * x + std::cos(_heading) * y};
}

std::optional<QRectF> FollowSimulation::_box() const
{
    const Point person = _relativePosition();
    if (person.x <= 0.1) {
        return std::nullopt;
    }
    const double focalLength = 0.5 / std::tan(qDegreesToRadians(kCameraHorizontalFovDeg) / 2.0);
    const double horizontalScale = focalLength / person.x;

    // The box of a walking person changes with every step.
    const double phase = 2.0 * M_PI * kStepsPerSecond * static_cast<double>(_timeMs) / 1000.0;
    const double height = kPersonHeight * (1.0 + 0.03 * std::sin(phase));
    const double width = kPersonWidth * (1.0 + 0.3 * std::sin(phase));

    const auto verticalPosition = [&](double heightAboveGround) {
        const double down = std::atan((_config.altitude + kCameraOffset - heightAboveGround) / person.x);
        return 0.5 + std::tan(down + _pitch) * focalLength * kCameraAspectRatio;
    };
    const double top = verticalPosition(height);
    const QRectF box(0.5 + (person.y - width / 2.0) * horizontalScale, top, width * horizontalScale,
                     verticalPosition(0.0) - top);
    const QRectF visible = box.intersected(QRectF(0.0, 0.0, 1.0, 1.0));
    return visible.isEmpty() ? std::nullopt : std::optional(visible);
}

void FollowSimulation::_move(double seconds)
{
    _delayedSpeeds.push_back(_command.forwardSpeed);
    if (_delayedSpeeds.size() > kSpeedDeadTimeMs / kStepMs) {
        _delayedSpeeds.pop_front();
    }
    const double acceleration = (_delayedSpeeds.front() - _speed) / kSpeedDelay;
    _pitch += (-(acceleration + kDrag * _speed) / kGravity - _pitch) * seconds / kPitchDelay;
    _speed += acceleration * seconds;
    _yawRate += (_command.yawRate - _yawRate) * seconds / kYawRateDelay;
    _heading += _yawRate * seconds;
    _vehicle.x += std::cos(_heading) * _speed * seconds;
    _vehicle.y += std::sin(_heading) * _speed * seconds;
}
