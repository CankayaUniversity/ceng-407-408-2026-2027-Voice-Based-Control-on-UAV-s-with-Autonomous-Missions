#pragma once

#include <QtCore/QRectF>
#include <QtCore/QtTypes>
#include <optional>

#include "FollowParameters.h"

/// \brief Movement of the vehicle, relative to its own heading. The altitude does not change.
struct FollowCommand
{
    double forwardSpeed = 0.0;  ///< m/s, negative to fly backward
    double yawRate = 0.0;       ///< rad/s, positive to turn right
};

/// \brief Calculates how the vehicle must move to keep an object in the center of the picture and at its distance.
///
/// The camera is fixed and looks forward. The horizontal position of the box controls the turn rate. The height of the
/// box controls the speed, because it is inversely proportional to the distance and, unlike the width, changes little
/// while a person walks. Knows nothing about the vehicle, the user interface or whether it is safe to fly.
///
/// All times are milliseconds on the same clock, which never goes back. Boxes and updates may come at any interval.
class FollowControlLaw
{
public:
    explicit FollowControlLaw(const FollowParameters& parameters = FollowParameters());

    /// Forgets the object and its distance. The next command starts at standstill.
    void reset();

    /// Makes the next command start at standstill again. Keeps the object and its distance.
    void halt()
    {
        _command = {};
        _lastUpdate.reset();
    }

    /// Sets the detected box in normalized [0.0, 1.0] video coordinates. Returns false and ignores it if it is invalid.
    bool addMeasurement(const QRectF& box, qint64 timeMs);

    /// Makes the current distance the one to be kept. Returns false if it is unknown, because there is no recent box or
    /// the box is cut off at the edge of the picture.
    bool captureDistance(qint64 timeMs);

    bool hasRecentMeasurement(qint64 timeMs) const;

    /// Returns the next command. Slows down to a standstill without a recent box or before captureDistance().
    FollowCommand update(qint64 timeMs);

private:
    struct BoxHeight
    {
        double current = 0.0;  ///< Smoothed
        double wanted = 0.0;   ///< 0 until captureDistance()
    };

    void _updateHeight(BoxHeight& height, double measured, double seconds, double timeConstant) const;
    double _withoutDistortion(const QRectF& box) const;
    double _targetYawRate() const;
    double _targetForwardSpeed() const;

    FollowParameters _parameters;
    std::optional<qint64> _lastMeasurement;
    std::optional<qint64> _lastUpdate;
    double _angle = 0.0;        ///< Smoothed direction of the object in rad, positive on the right
    BoxHeight _height;          ///< As in the picture, for flying forward
    BoxHeight _apparentHeight;  ///< Without the distortion of the picture, for flying backward
    bool _cutOff = false;       ///< The object continues above or below the picture
    FollowCommand _command;
};
