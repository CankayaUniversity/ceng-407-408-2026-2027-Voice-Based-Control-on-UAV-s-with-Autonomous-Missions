#include "FollowRequest.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QStringList>
#include <utility>

#include "DetectionListModel.h"
#include "FollowParameters.h"
#include "ObjectSelection.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(FollowRequestLog, "Tracking.FollowRequest")

namespace {

TargetFollower::Clock steadyClock()
{
    QElapsedTimer timer;
    timer.start();
    return [timer]() { return timer.elapsed(); };
}

}  // namespace

FollowRequest::FollowRequest(const DetectionListModel* detections, ObjectSelection* selection, TargetFollower* follower,
                             const Target& target, QObject* parent, TargetFollower::Clock clock)
    : QObject(parent),
      _detections(detections),
      _selection(selection),
      _follower(follower),
      _target(target),
      _clock(clock ? std::move(clock) : steadyClock()),
      _startTime(_clock())
{
    _timer.setInterval(kFollowUpdateIntervalMs);
    (void) connect(&_timer, &QTimer::timeout, this, &FollowRequest::update);
    _timer.start();
    update();
}

void FollowRequest::update()
{
    if (_state != State::Waiting && _state != State::Starting) {
        return;
    }
    if (!_detections || !_selection || !_follower) {
        _fail(tr("Object detection is not available"));
    } else if (_state == State::Waiting) {
        _updateWaiting();
    } else {
        _updateStarting();
    }
}

void FollowRequest::cancel()
{
    if (_state == State::Starting && _follower) {
        _follower->stop();
    }
    if (_state == State::Waiting || _state == State::Starting) {
        _fail(tr("Tracking was canceled"));
    }
}

void FollowRequest::_updateWaiting()
{
    if (_follower->active()) {
        _fail(tr("Tracking is already active. Say \"stop tracking\" first."));
        return;
    }
    const int objectId = _findObject();
    if (_state == State::Failed) {
        return;
    }
    if (objectId != 0) {
        // The operator can still select something else while the request waits. That has priority.
        const int selectedId = _selection->objectId();
        if (_selectedId != 0 && selectedId != _selectedId && (selectedId != 0 || objectId == _selectedId)) {
            _fail(tr("The selection has changed"));
            return;
        }
        if (selectedId != objectId) {
            _selection->toggle(objectId);
        }
        _selectedId = objectId;
        if (_follower->start(objectId, _target.vehicleId)) {
            qCDebug(FollowRequestLog) << "Start following" << _target.label << objectId;
            _state = State::Starting;
            return;
        }
        if (_follower->canStart()) {
            _fail(tr("The active vehicle has changed"));
            return;
        }
        _problem = _follower->startProblem();
    }
    if (_clock() - _startTime >= kTimeoutMs) {
        _fail(_problem);
    }
}

void FollowRequest::_updateStarting()
{
    switch (_follower->state()) {
        case TargetFollower::State::Starting:
        case TargetFollower::State::Stopping:
            break;
        case TargetFollower::State::Following:
        case TargetFollower::State::TargetLost:
            _state = State::Following;
            _timer.stop();
            break;
        case TargetFollower::State::Idle:
            _fail(_follower->statusText());
            break;
    }
}

int FollowRequest::_findObject()
{
    QStringList visible;
    int visibleId = 0;
    int known = 0;
    for (int row = 0; row < _detections->rowCount(); ++row) {
        const QModelIndex index = _detections->index(row);
        const int objectId = index.data(DetectionListModel::ObjectIdRole).toInt();
        const QString label = index.data(DetectionListModel::LabelRole).toString();
        if (_target.objectId != 0 && objectId != _target.objectId) {
            continue;
        }
        if (label != _target.label) {
            if (_target.objectId != 0) {
                _fail(tr("Object #%1 is not a %2, but a %3").arg(objectId).arg(_target.label, label));
                return 0;
            }
            continue;
        }
        ++known;
        if (!index.data(DetectionListModel::LostRole).toBool()) {
            visible.append(QStringLiteral("#%1").arg(objectId));
            visibleId = objectId;
        }
    }

    if (_target.objectId != 0) {
        _problem = tr("%1 #%2 is not visible").arg(_target.label).arg(_target.objectId);
        return visibleId;
    }
    if (visible.size() > 1) {
        _fail(tr("There is more than one %1 (%2). Say the number, for example \"follow %1 %3\".")
                  .arg(_target.label, visible.join(QStringLiteral(", ")))
                  .arg(visibleId));
        return 0;
    }
    // A lost object could be the one that the operator means.
    const int onlyId = known == 1 ? visibleId : 0;
    if (onlyId != _onlyObjectId) {
        _onlyObjectId = onlyId;
        _onlyObjectTime = _clock();
    }
    if (onlyId == 0) {
        _problem = tr("No %1 is visible").arg(_target.label);
        return 0;
    }
    if (_clock() - _onlyObjectTime < kOnlyObjectMs) {
        _problem = tr("The %1 was not visible long enough").arg(_target.label);
        return 0;
    }
    return onlyId;
}

void FollowRequest::_fail(const QString& errorText)
{
    qCDebug(FollowRequestLog) << "Request failed:" << errorText;
    _state = State::Failed;
    _errorText = errorText;
    _timer.stop();
}
