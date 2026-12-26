#include "BoxMotionFilter.h"

#include <cmath>

namespace {

// All values are relative to the size of the box: a near object moves faster across the picture than a far one.
constexpr double kMeasurementDeviation = 0.05;
constexpr double kInitialSpeedDeviation = 5.0;  ///< Box sizes per second; the speed of a new object is unknown

/// Expected change of the speed within one second. With lower values the prediction overshoots when the camera turns,
/// and small neighbors take each other's number. With higher values it follows the shrinking box of a partly hidden
/// object, and people who cross each other take each other's number.
constexpr double kSpeedChange = 2.0;

/// Time in which the predicted speed drops to 37 %. Stops the prediction from running away while an object is lost.
constexpr double kSpeedDecaySeconds = 3.0;

/// Weight of a newly detected size. Low, so that a partly hidden object keeps its real size for a while.
constexpr double kSizeGain = 0.2;

constexpr double square(double value)
{
    return value * value;
}

}  // namespace

BoxMotionFilter::Axis::Axis(double center, double size)
    : position(center),
      positionVariance(square(kMeasurementDeviation * size)),
      velocityVariance(square(kInitialSpeedDeviation * size))
{}

void BoxMotionFilter::Axis::predict(double seconds, double size)
{
    const double decay = std::exp(-seconds / kSpeedDecaySeconds);
    const double travelTime = kSpeedDecaySeconds * (1.0 - decay);
    position += velocity * travelTime;
    velocity *= decay;
    if (position < 0.0 || position > 1.0) {
        // Wait at the edge of the picture, where the object is most likely to come back.
        position = position < 0.0 ? 0.0 : 1.0;
        velocity = 0.0;
    }

    const double noise = square(kSpeedChange * size);
    positionVariance += 2.0 * travelTime * covariance + square(travelTime) * velocityVariance +
                        noise * seconds * seconds * seconds / 3.0;
    covariance = decay * (covariance + travelTime * velocityVariance) + noise * seconds * seconds / 2.0;
    velocityVariance = square(decay) * velocityVariance + noise * seconds;
}

void BoxMotionFilter::Axis::correct(double center, double deviation)
{
    const double totalVariance = positionVariance + square(deviation);
    if (totalVariance <= 0.0) {
        return;
    }
    const double positionGain = positionVariance / totalVariance;
    const double velocityGain = covariance / totalVariance;
    const double error = center - position;
    position += positionGain * error;
    velocity += velocityGain * error;
    velocityVariance -= velocityGain * covariance;
    covariance *= 1.0 - positionGain;
    positionVariance *= 1.0 - positionGain;
}

BoxMotionFilter::BoxMotionFilter(const QRectF& rect)
    : _x(rect.center().x(), rect.width()),
      _y(rect.center().y(), rect.height()),
      _width(rect.width()),
      _height(rect.height())
{}

void BoxMotionFilter::predict(double seconds)
{
    if (seconds > 0.0) {
        _x.predict(seconds, _width);
        _y.predict(seconds, _height);
    }
}

void BoxMotionFilter::correct(const QRectF& rect)
{
    // An object that is partly hidden has a smaller box with a shifted center, which must not look like a movement. The
    // center is wrong by up to half of the difference in size.
    const double widthError = std::abs(rect.width() - _width) / 2.0;
    const double heightError = std::abs(rect.height() - _height) / 2.0;
    _x.correct(rect.center().x(), kMeasurementDeviation * rect.width() + widthError);
    _y.correct(rect.center().y(), kMeasurementDeviation * rect.height() + heightError);
    _width += kSizeGain * (rect.width() - _width);
    _height += kSizeGain * (rect.height() - _height);
}

QRectF BoxMotionFilter::rect() const
{
    return QRectF(_x.position - _width / 2.0, _y.position - _height / 2.0, _width, _height);
}
