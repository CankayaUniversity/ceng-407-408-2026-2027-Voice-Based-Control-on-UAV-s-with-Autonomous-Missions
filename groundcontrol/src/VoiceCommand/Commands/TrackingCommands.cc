#include "TrackingCommands.h"

#include "DetectionController.h"
#include "FollowParameters.h"
#include "FollowRequest.h"
#include "Vehicle.h"
#include "VideoManager.h"

bool isTrackingAction(VoiceCommandAction action)
{
    switch (action) {
        case VoiceCommandAction::StartDetection:
        case VoiceCommandAction::StopDetection:
        case VoiceCommandAction::StartTracking:
        case VoiceCommandAction::StopTracking:
            return true;
        default:
            return false;
    }
}

DetectionController* TrackingCommand::controller()
{
    return DetectionController::supported() ? DetectionController::instance() : nullptr;
}

bool TrackingCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    Q_UNUSED(vehicle);
    if (!DetectionController::supported()) {
        return failPreCondition(reason, DetectionController::unsupportedText());
    }
    if (!controller()) {
        return failPreCondition(reason, QStringLiteral("Object detection is not available"));
    }
    return true;
}

bool StartDetectionCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    if (!TrackingCommand::checkPreCondition(vehicle, reason)) {
        return false;
    }
    // The button for detection is hidden in the same cases.
    const VideoManager* const videoManager = VideoManager::instance();
    if (!videoManager->hasVideo() || videoManager->isUvc()) {
        return failPreCondition(reason,
                                QStringLiteral("There is no video stream to analyze. Check the video settings."));
    }
    return true;
}

bool StartDetectionCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }
    dispatched(vehicle);
    controller()->start();
    return true;
}

bool StartDetectionCommand::isCompleted(Vehicle*) const
{
    return controller() && controller()->state() == DetectionController::State::On;
}

bool StartDetectionCommand::isFailed(Vehicle*) const
{
    return _dispatched && (!controller() || controller()->state() == DetectionController::State::Error ||
                           controller()->state() == DetectionController::State::Off);
}

QString StartDetectionCommand::failureReason() const
{
    const QString error = controller() ? controller()->errorText() : QString();
    return error.isEmpty() ? QStringLiteral("Object detection was switched off") : error;
}

bool StopDetectionCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }
    dispatched(vehicle);
    controller()->stop();
    return true;
}

bool StopDetectionCommand::isCompleted(Vehicle*) const
{
    DetectionController* const detection = controller();
    return !detection || (detection->state() == DetectionController::State::Off && !detection->follower()->active());
}

StartTrackingCommand::StartTrackingCommand(const MissionIntent& intent) : TrackingCommand(intent) {}

StartTrackingCommand::~StartTrackingCommand() = default;

bool StartTrackingCommand::hasValidParameters() const
{
    const QVariant objectId = _intent.parameters.value(VoiceCommandParam::targetObjectId());
    return isFollowableClass(_intent.parameters.value(VoiceCommandParam::targetClass()).toString()) &&
           (!objectId.isValid() || objectId.toInt() > 0);
}

bool StartTrackingCommand::checkPreCondition(Vehicle* vehicle, QString* reason) const
{
    if (!TrackingCommand::checkPreCondition(vehicle, reason) || !checkAvailable(vehicle, reason)) {
        return false;
    }
    if (controller()->state() == DetectionController::State::Off ||
        controller()->state() == DetectionController::State::Error) {
        return failPreCondition(reason, QStringLiteral("Object detection is off. Say \"start detection\" first."));
    }
    if (!vehicle->flying()) {
        return failPreCondition(reason, QStringLiteral("Vehicle is not flying"));
    }
    return true;
}

bool StartTrackingCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }
    dispatched(vehicle);
    DetectionController* const detection = controller();
    _request = std::make_unique<FollowRequest>(
        detection->detections(), detection->selection(), detection->follower(),
        FollowRequest::Target{.label = _intent.parameters.value(VoiceCommandParam::targetClass()).toString(),
                              .objectId = _intent.parameters.value(VoiceCommandParam::targetObjectId()).toInt(),
                              .vehicleId = vehicle->id()});
    return true;
}

bool StartTrackingCommand::isCompleted(Vehicle*) const
{
    return _request && _request->state() == FollowRequest::State::Following;
}

bool StartTrackingCommand::isFailed(Vehicle*) const
{
    return _request && _request->state() == FollowRequest::State::Failed;
}

QString StartTrackingCommand::failureReason() const
{
    return _request ? _request->errorText() : QString();
}

void StartTrackingCommand::cancel(Vehicle* vehicle)
{
    Command::cancel(vehicle);
    if (_request) {
        _request->cancel();
    }
}

bool StopTrackingCommand::execute(Vehicle* vehicle)
{
    if (_dispatched || !checkPreCondition(vehicle)) {
        return false;
    }
    dispatched(vehicle);
    controller()->follower()->stop();
    return true;
}

bool StopTrackingCommand::isCompleted(Vehicle*) const
{
    // Also if the vehicle did not confirm Hold mode: the next command, for example landing, must still be sent. The
    // status of the follower shows that problem.
    return !controller() || !controller()->follower()->active();
}
