#pragma once

#include <QtCore/QObject>
#include <QtPositioning/QGeoCoordinate>
#include <limits>

/// \brief Everything that TargetFollower must know about the vehicle.
struct FollowVehicleStatus
{
    enum class Mode
    {
        Other,
        Hold,
        Position,
        Offboard,
    };

    int id = 0;              ///< 0 if there is no vehicle
    bool connected = false;  ///< False without a vehicle, and after the connection was lost
    bool active = false;     ///< This is the vehicle that the user interface controls
    bool supported = false;  ///< PX4 multicopter
    bool flying = false;
    bool batteryLow = false;
    bool voiceCommandRunning = false;                            ///< Except for the command that starts following
    Mode mode = Mode::Other;
    qint64 heartbeatAgeMs = std::numeric_limits<qint64>::max();  ///< Age of the reported mode
    double altitude = std::numeric_limits<double>::quiet_NaN();  ///< Meters above the takeoff position
    QGeoCoordinate position;
    int connectionLossAction = -1;                               ///< Value of COM_OBL_RC_ACT, -1 if unknown
};

/// \brief Connection of TargetFollower to a vehicle. Tests use a simulated one.
class FollowVehicleInterface : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    /// Status of the locked vehicle, or of the active vehicle if none is locked.
    virtual FollowVehicleStatus status() const = 0;

    /// Uses the active vehicle until release(), even if another one becomes active.
    virtual void lock() = 0;
    virtual void release() = 0;

    /// Speeds in m/s relative to the heading of the vehicle, and the turn rate in rad/s, positive to the right.
    virtual void sendVelocity(double forward, double down, double yawRate) = 0;

    virtual void requestOffboard() = 0;
    virtual void requestHold() = 0;

signals:
    /// Emitted before an approved voice command sends anything to the vehicle. Not emitted for the voice commands that
    /// control object detection and tracking.
    void voiceCommandStarting();
};
