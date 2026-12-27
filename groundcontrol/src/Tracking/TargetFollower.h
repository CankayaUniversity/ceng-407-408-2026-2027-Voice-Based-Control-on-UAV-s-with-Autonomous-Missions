#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtPositioning/QGeoCoordinate>
#include <QtQmlIntegration/QtQmlIntegration>
#include <functional>

#include "FollowControlLaw.h"
#include "FollowVehicleInterface.h"

class ObjectSelection;

/// \brief Makes the vehicle follow the selected object, and decides when it must stop.
///
/// start() and stop() are the only ways to control it, no matter whether the request comes from a button or from
/// another part of the application. Following never starts or continues by itself.
///
/// While following, velocity commands are sent in Offboard mode. When it ends, the vehicle is switched to Hold, but
/// only if it is still in Offboard mode: a mode that was chosen by the operator is never changed. Nothing is sent
/// afterwards.
class TargetFollower : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_DISABLE_COPY_MOVE(TargetFollower)

    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    /// The vehicle is controlled by this object.
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)
    /// Describes the state to the user. After following has ended, tells why.
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    /// Following ended for a reason that the user did not ask for.
    Q_PROPERTY(bool endedByProblem READ endedByProblem NOTIFY stateChanged)
    /// Whole seconds since the start.
    Q_PROPERTY(int elapsedSeconds READ elapsedSeconds NOTIFY progressChanged)
    /// Whole meters from the position at the start.
    Q_PROPERTY(int distanceMeters READ distanceMeters NOTIFY progressChanged)
    /// The vehicle flies where its camera does not look.
    Q_PROPERTY(bool movingBackward READ movingBackward NOTIFY movingBackwardChanged)
    /// Whole meters flown backward without a pause.
    Q_PROPERTY(int backwardMeters READ backwardMeters NOTIFY progressChanged)

    Q_PROPERTY(bool canStart READ canStart NOTIFY startConditionsChanged)
    /// Tells why following cannot be started now. Empty if it can.
    Q_PROPERTY(QString startProblem READ startProblem NOTIFY startConditionsChanged)
    /// Something that the operator should know before the start. Usually empty.
    Q_PROPERTY(QString startWarning READ startWarning NOTIFY startConditionsChanged)
    /// Number of the vehicle that would follow, 0 if there is none.
    Q_PROPERTY(int vehicleId READ vehicleId NOTIFY startConditionsChanged)

    Q_PROPERTY(double maxSpeed READ maxSpeed CONSTANT)  ///< m/s
    Q_PROPERTY(int maxDurationSeconds READ maxDurationSeconds CONSTANT)
    Q_PROPERTY(double maxDistanceMeters READ maxDistanceMeters CONSTANT)
    Q_PROPERTY(double maxBackwardSpeed READ maxBackwardSpeed CONSTANT)  ///< m/s
    Q_PROPERTY(double maxBackwardMeters READ maxBackwardMeters CONSTANT)

public:
    enum class State
    {
        Idle,
        Starting,    ///< Stands still until the vehicle is in Offboard mode
        Following,
        TargetLost,  ///< Stands still and waits for the object
        Stopping,    ///< Stands still until the vehicle has left Offboard mode
    };
    Q_ENUM(State)

    enum class EndReason
    {
        None,
        StoppedByUser,
        TargetNotFound,  ///< The object was lost and did not come back in time
        VideoLost,
        SelectionChanged,
        ModeChanged,
        VoiceCommand,
        DetectionStopped,
        LowBattery,
        TimeLimit,
        DistanceLimit,
        BackwardLimit,
        VehicleChanged,
        Landed,
        ConnectionLost,
        OffboardRefused,
        Closing,
    };
    Q_ENUM(EndReason)

    /// Returns milliseconds that never go back.
    using Clock = std::function<qint64()>;

    /// vehicle and selection must outlive this object. Tests can use their own clock and call update() themselves.
    TargetFollower(FollowVehicleInterface* vehicle, ObjectSelection* selection, QObject* parent = nullptr,
                   Clock clock = nullptr);
    ~TargetFollower() override;

    /// Starts following. The numbers are those that the operator has agreed to: nothing happens and false is returned
    /// if another object is selected, another vehicle is active, or canStart is false.
    Q_INVOKABLE bool start(int objectId, int vehicleId);

    /// Stops the vehicle at once, then switches it to Hold.
    Q_INVOKABLE void stop();

    /// Like stop(), but does not wait for the current mode, because the connection may be closed soon.
    Q_INVOKABLE void prepareToClose();

    /// Must be called when object detection starts, stops or fails.
    void setDetectionRunning(bool running);

    /// Checks all conditions and sends the next command. Called by a timer.
    void update();

    State state() const { return _state; }

    bool active() const { return _state != State::Idle; }

    EndReason endReason() const { return _endReason; }

    QString statusText() const;
    bool endedByProblem() const;

    int elapsedSeconds() const { return _elapsedSeconds; }

    int distanceMeters() const { return _distanceMeters; }

    bool movingBackward() const { return _movingBackward; }

    int backwardMeters() const { return _backwardMeters; }

    bool canStart() const { return _startProblem.isEmpty(); }

    QString startProblem() const { return _startProblem; }

    QString startWarning() const { return _startWarning; }

    int vehicleId() const { return _vehicleId; }

    static double maxSpeed() { return FollowParameters().maxForwardSpeed; }

    static int maxDurationSeconds() { return kFollowMaxDurationMs / 1000; }

    static double maxDistanceMeters() { return kFollowMaxDistance; }

    static double maxBackwardSpeed() { return FollowParameters().maxBackwardSpeed; }

    static double maxBackwardMeters() { return kFollowMaxBackwardDistance; }

signals:
    void stateChanged();
    void progressChanged();
    void movingBackwardChanged();
    void startConditionsChanged();

private:
    void _onSelectionChanged();
    void _onVoiceCommandStarting();

    void _updateStartConditions();
    QString _findTargetProblem() const;
    static QString _findVehicleProblem(const FollowVehicleStatus& status);
    static QString _findWarning(const FollowVehicleStatus& status);

    /// Ends following if the vehicle or a limit requires it. Returns false in this case.
    bool _checkConditions(const FollowVehicleStatus& status);
    void _updateStarting(const FollowVehicleStatus& status);
    void _updateFollowing(const FollowVehicleStatus& status);
    void _updateStopping(const FollowVehicleStatus& status);
    void _updateProgress(const FollowVehicleStatus& status);
    bool _targetVisible() const;

    void _end(EndReason reason);
    void _finish(EndReason reason);
    void _standStill();

    /// Sends the command and measures how far the vehicle flies backward.
    void _sendVelocity(double forward, double down, double yawRate);
    void _updateBackwardDistance();
    void _setMovingBackward(bool movingBackward);

    /// Requests Hold without waiting for the current mode, unless the vehicle has already left Offboard mode.
    void _requestHoldAtOnce();
    void _requestHold();
    void _setState(State state);

    FollowVehicleInterface* const _vehicle;
    ObjectSelection* const _selection;
    const Clock _clock;
    QTimer _timer;
    FollowControlLaw _controlLaw;
    int _measuredId = 0;  ///< Object that the control law knows
    bool _detectionRunning = false;

    State _state = State::Idle;
    EndReason _endReason = EndReason::None;
    int _targetId = 0;
    QString _targetName;
    double _startAltitude = 0.0;
    QGeoCoordinate _startPosition;
    FollowVehicleStatus::Mode _startMode = FollowVehicleStatus::Mode::Other;
    qint64 _startTime = 0;
    qint64 _lostTime = 0;
    qint64 _stopTime = 0;
    qint64 _lastModeRequest = 0;
    bool _offboardRequested = false;
    bool _offboardActive = false;  ///< The vehicle has reported Offboard mode
    bool _targetLost = false;      ///< The object was lost when the selection changed for the last time
    bool _videoLost = false;       ///< The object was not lost, but there were no new boxes
    int _holdRequests = 0;
    bool _holdFailed = false;
    int _elapsedSeconds = 0;
    int _distanceMeters = 0;

    double _forwardSpeed = 0.0;  ///< Of the last command
    qint64 _backwardUpdateTime = 0;
    qint64 _lastBackwardTime = 0;
    double _backwardDistance = 0.0;  ///< Meters without a pause
    int _backwardMeters = 0;
    bool _movingBackward = false;

    QString _startProblem;
    QString _startWarning;
    int _vehicleId = 0;
};
