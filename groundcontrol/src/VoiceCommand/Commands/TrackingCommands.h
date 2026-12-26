#pragma once

#include <memory>

#include "Commands.h"

class DetectionController;
class FollowRequest;

namespace VoiceCommandParam {

/// Class of the object to track, named as in the label file of the detection model.
inline QString targetClass()
{
    return QStringLiteral("targetClass");
}

/// Number of the object to track. Missing if the operator has not said one.
inline QString targetObjectId()
{
    return QStringLiteral("targetObjectId");
}

}  // namespace VoiceCommandParam

/// Returns true for the commands in this file. All others move the vehicle or change its state, which ends tracking.
bool isTrackingAction(VoiceCommandAction action);

/// Base of the commands for object detection and tracking. They operate the same objects as the buttons.
class TrackingCommand : public Command
{
public:
    using Command::Command;

    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;

    /// Everything that can take time is part of the completion, which has a longer time limit.
    bool checkPostCondition(Vehicle*) const override { return true; }

protected:
    /// Null if this build has no object detection, or before the user interface is loaded.
    static DetectionController* controller();
};

/// Switches object detection on. Completed when the model is loaded.
class StartDetectionCommand : public TrackingCommand
{
public:
    using TrackingCommand::TrackingCommand;

    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;
    bool execute(Vehicle* vehicle) override;
    bool isCompleted(Vehicle* vehicle) const override;
    bool isFailed(Vehicle* vehicle) const override;
    QString failureReason() const override;
};

/// Switches object detection off, which also ends tracking. Completed at once if it is already off.
class StopDetectionCommand : public TrackingCommand
{
public:
    using TrackingCommand::TrackingCommand;

    bool execute(Vehicle* vehicle) override;
    bool isCompleted(Vehicle* vehicle) const override;
};

/// Lets the vehicle follow an object. Completed when it follows, not when following ends.
class StartTrackingCommand : public TrackingCommand
{
public:
    explicit StartTrackingCommand(const MissionIntent& intent);
    ~StartTrackingCommand() override;

    bool hasValidParameters() const override;
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;
    bool execute(Vehicle* vehicle) override;
    bool isCompleted(Vehicle* vehicle) const override;
    bool isFailed(Vehicle* vehicle) const override;
    QString failureReason() const override;
    void cancel(Vehicle* vehicle) override;

private:
    std::unique_ptr<FollowRequest> _request;
};

/// Ends tracking. Completed when the vehicle is no longer controlled, at once if there was no tracking.
class StopTrackingCommand : public TrackingCommand
{
public:
    using TrackingCommand::TrackingCommand;

    bool execute(Vehicle* vehicle) override;
    bool isCompleted(Vehicle* vehicle) const override;
};
