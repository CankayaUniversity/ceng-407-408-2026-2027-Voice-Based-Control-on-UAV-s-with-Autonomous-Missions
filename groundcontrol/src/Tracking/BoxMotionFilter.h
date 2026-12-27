#pragma once

#include <QtCore/QRectF>

/// \brief Predicts where a moving box will be (Kalman filter with nearly constant velocity).
///
/// Works with elapsed time instead of frame counts, so frames may arrive at irregular intervals. Coordinates are
/// normalized to the picture; the center of the box never leaves it.
class BoxMotionFilter
{
public:
    explicit BoxMotionFilter(const QRectF& rect);

    /// Moves the box forward in time.
    void predict(double seconds);

    /// Corrects the prediction with the box that was really detected.
    void correct(const QRectF& rect);

    QRectF rect() const;

private:
    /// Horizontal or vertical movement. Both directions are independent of each other.
    struct Axis
    {
        double position = 0.0;
        double velocity = 0.0;  ///< Per second
        double positionVariance = 0.0;
        double covariance = 0.0;
        double velocityVariance = 0.0;

        Axis(double center, double size);
        void predict(double seconds, double size);
        void correct(double center, double deviation);
    };

    Axis _x;
    Axis _y;
    double _width = 0.0;
    double _height = 0.0;
};
