#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QTimer>

#include "TargetFollower.h"

class DetectionListModel;
class ObjectSelection;

/// \brief Finds the object that the operator has described, selects it, and starts TargetFollower.
///
/// The object may not be visible yet, and the vehicle may still be changing its mode, so the request waits for a short
/// time. It never chooses between several objects. All conditions are those of TargetFollower::start().
class FollowRequest : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FollowRequest)

public:
    struct Target
    {
        QString label;      ///< Class of the object
        int objectId = 0;   ///< 0 if the operator has not said a number
        int vehicleId = 0;  ///< Vehicle that the operator has agreed to
    };

    enum class State
    {
        Waiting,    ///< Following cannot be started yet
        Starting,   ///< TargetFollower has accepted the request
        Following,  ///< Done. Following continues without this object.
        Failed,
    };
    Q_ENUM(State)

    static constexpr int kTimeoutMs = 10000;

    /// Without a number, the object must be the only one for this long. Other objects may get their number later.
    static constexpr int kOnlyObjectMs = 1000;

    FollowRequest(const DetectionListModel* detections, ObjectSelection* selection, TargetFollower* follower,
                  const Target& target, QObject* parent = nullptr, TargetFollower::Clock clock = nullptr);

    /// Checks everything again. Called by a timer.
    void update();

    /// Prevents the start, or stops the vehicle if it does not follow yet.
    void cancel();

    State state() const { return _state; }

    /// Tells the operator why the request has failed.
    QString errorText() const { return _errorText; }

private:
    void _updateWaiting();
    void _updateStarting();

    /// Returns the number of the object, or 0 if it is not clear yet. Can end the request.
    int _findObject();
    void _fail(const QString& errorText);

    const QPointer<const DetectionListModel> _detections;
    const QPointer<ObjectSelection> _selection;
    const QPointer<TargetFollower> _follower;
    const Target _target;
    const TargetFollower::Clock _clock;
    const qint64 _startTime;
    QTimer _timer;
    State _state = State::Waiting;
    QString _problem;  ///< Why the request is still waiting
    QString _errorText;
    int _onlyObjectId = 0;
    qint64 _onlyObjectTime = 0;
    int _selectedId = 0;  ///< Object that this request has selected
};
