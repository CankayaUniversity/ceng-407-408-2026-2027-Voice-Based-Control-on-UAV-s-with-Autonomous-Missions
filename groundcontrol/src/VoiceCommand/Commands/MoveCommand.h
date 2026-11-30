#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QTimer>
#include <QtPositioning/QGeoCoordinate>

#include "Commands.h"

/// Voice command that translates a flying multirotor along a direction/distance using an Offboard velocity stream.
class MoveCommand final : public Command
{
public:
    /// Constructs a MoveCommand from the parsed MissionIntent.
    explicit MoveCommand(const MissionIntent& intent);

    /// Ensures the velocity setpoint timer stops and Offboard motion halts on destruction.
    ~MoveCommand() override;

    /// Validates direction token, positive distance within limits, and optional speed within limits.
    bool hasValidParameters() const override;

    /// Requires guided multirotor flying state, valid GPS/heading, Offboard mode support, and safe speed.
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;

    /// Computes NED unit vector, starts the 10Hz velocity setpoint stream, and primes Offboard entry.
    bool execute(Vehicle* vehicle) override;

    /// Succeeds once vehicle switches into Offboard flight mode (or completes short move).
    bool checkPostCondition(Vehicle* vehicle) const override;

    /// Completes physically once along-track distance reaches _distance.
    bool isCompleted(Vehicle* vehicle) const override;

    /// Returns true if telemetry loss, mode drop, link failure, or Offboard timeout aborted the move.
    bool isFailed(Vehicle* vehicle) const override;

    /// Stops the velocity setpoint stream and pauses the vehicle when cancelled.
    void cancel(Vehicle* vehicle) override;

private:
    /// Finds the vehicle's Offboard flight mode name (case-insensitive), or returns empty if unsupported.
    static QString offboardMode(Vehicle* vehicle);

    /// Returns the maximum permitted travel distance (meters) from settings, geofence, or default 100m.
    double maxDistance() const;

    /// Returns the maximum permitted horizontal speed (m/s) from vehicle parameters or default 5.0 m/s.
    double maxSpeed(Vehicle* vehicle = nullptr) const;

    /// Resolves effective movement speed from intent parameter or clamped default cruise speed.
    double moveSpeed(Vehicle* vehicle) const;

    /// Packs and transmits one MAV_FRAME_LOCAL_NED velocity setpoint at the given speed (m/s).
    bool sendVelocity(double speed);

    /// Periodic 100ms tick updating along-track progress, speed ramping, Offboard switching, and safety timeouts.
    void update();

    /// Stops setpoint streaming and sends a zero-velocity + pauseVehicle() halt if Offboard is active.
    void stop();

    /// Marks the move as failed and halts motion via stop().
    void fail();

    /// 100ms (10Hz) timer driving update() to sustain PX4's >2Hz Offboard setpoint requirement.
    QTimer _timer;

    /// Elapsed time since execute() started, used to sequence Offboard priming and enforce a 30s safety cap.
    QElapsedTimer _elapsed;

    /// Reference coordinate captured when Offboard movement begins to measure along-track distance.
    QGeoCoordinate _start;

    /// Exact Offboard flight mode string resolved from the target vehicle.
    QString _mode;

    /// North component of the unit movement vector in NED coordinates.
    double _north = 0.0;

    /// East component of the unit movement vector in NED coordinates.
    double _east = 0.0;

    /// Requested horizontal travel distance in meters.
    double _distance = 0.0;

    /// Commanded horizontal speed in meters per second.
    double _speed = 0.0;

    /// True once Offboard mode switch has been requested after priming the setpoint stream.
    bool _modeRequested = false;

    /// True once vehicle telemetry confirms entry into Offboard flight mode.
    bool _offboardActive = false;

    /// True once remaining along-track distance reaches zero.
    bool _complete = false;

    /// True if an error or safety timeout terminated the move before completion.
    bool _failed = false;
};
