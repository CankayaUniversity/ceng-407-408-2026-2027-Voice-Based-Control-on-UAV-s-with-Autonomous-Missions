#include "FollowSimulation.h"

#include <QtCore/QtMath>
#include <cmath>

namespace {

constexpr int kStepMs = 10;
constexpr int kCommandIntervalMs = 100;
constexpr int kCaptureTimeMs = 1100;  ///< The person is observed for this long before the vehicle may move

// Time in which the vehicle reaches 63 % of a new speed
constexpr double kSpeedDelay = 0.4;
constexpr double kYawRateDelay = 0.2;

constexpr double kPersonHeight = 1.8;
constexpr double kPersonWidth = 0.6;
constexpr double kPictureAspectRatio = 4.0 / 3.0;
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
                            qRadiansToDegrees(std::atan2(person.y, person.x)), _command, _box().has_value()});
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
    const double verticalScale = horizontalScale * kPictureAspectRatio;

    // The box of a walking person changes with every step.
    const double phase = 2.0 * M_PI * kStepsPerSecond * static_cast<double>(_timeMs) / 1000.0;
    const double height = kPersonHeight * (1.0 + 0.03 * std::sin(phase));
    const double width = kPersonWidth * (1.0 + 0.3 * std::sin(phase));

    const QRectF box(0.5 + (person.y - width / 2.0) * horizontalScale,
                     0.5 + (_config.altitude - height) * verticalScale, width * horizontalScale,
                     height * verticalScale);
    const QRectF visible = box.intersected(QRectF(0.0, 0.0, 1.0, 1.0));
    return visible.isEmpty() ? std::nullopt : std::optional(visible);
}

void FollowSimulation::_move(double seconds)
{
    _speed += (_command.forwardSpeed - _speed) * seconds / kSpeedDelay;
    _yawRate += (_command.yawRate - _yawRate) * seconds / kYawRateDelay;
    _heading += _yawRate * seconds;
    _vehicle.x += std::cos(_heading) * _speed * seconds;
    _vehicle.y += std::sin(_heading) * _speed * seconds;
}
