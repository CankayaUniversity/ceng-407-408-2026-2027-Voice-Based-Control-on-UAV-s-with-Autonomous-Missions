#pragma once

#include <QtCore/QList>
#include <QtCore/QRectF>
#include <QtCore/QtTypes>
#include <deque>
#include <functional>
#include <optional>
#include <utility>

#include "FollowControlLaw.h"

/// \brief Simplified flight behind a walking person, to test FollowControlLaw in a closed loop.
///
/// The vehicle reacts to commands with a delay, and the control law sees the boxes later than they were recorded. The
/// camera is fixed to the vehicle, so the object moves in the picture when the vehicle leans to get faster or slower.
class FollowSimulation
{
public:
    struct Point
    {
        double x = 0.0;  ///< Meters, straight ahead of the vehicle at the start
        double y = 0.0;  ///< Meters, on the right of the vehicle at the start
    };

    struct Config
    {
        std::function<Point(double seconds)> path;  ///< Position of the person
        int latencyMs = 250;                        ///< Age of a box when the control law gets it
        int frameIntervalMs = 50;
        double altitude = 5.0;
    };

    struct Sample
    {
        double seconds = 0.0;
        double distance = 0.0;  ///< Meters between the vehicle and the person
        double angleDeg = 0.0;  ///< Real direction of the person, positive on the right
        FollowCommand command;
        double speed = 0.0;     ///< Real forward speed of the vehicle
        bool visible = false;
    };

    explicit FollowSimulation(Config config) : _config(std::move(config)) {}

    /// Flies for the given time and returns one sample per command. Can be called again to continue the flight.
    QList<Sample> run(double seconds);

private:
    Point _relativePosition() const;
    std::optional<QRectF> _box() const;
    void _move(double seconds);

    const Config _config;
    FollowControlLaw _controlLaw;
    std::deque<std::pair<qint64, QRectF>> _delayedBoxes;
    FollowCommand _command;
    std::deque<double> _delayedSpeeds;  ///< One commanded speed per step
    qint64 _timeMs = 0;
    bool _captured = false;             ///< The distance to keep is set only once
    Point _vehicle;
    double _heading = 0.0;
    double _speed = 0.0;
    double _pitch = 0.0;  ///< rad, positive with the nose up
    double _yawRate = 0.0;
};
