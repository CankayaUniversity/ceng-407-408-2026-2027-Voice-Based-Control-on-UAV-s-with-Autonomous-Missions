#pragma once

#include <QGeoCoordinate>

#include "Commands.h"

/// PX4 guided navigation at the current altitude. A waypoint refers to a QGC plan item number.
class NavigationCommand final : public Command
{
public:
    using Command::Command;
    static constexpr double defaultRadiusM = 10.0;

    bool hasValidParameters() const override;
    bool resolveTarget(Vehicle* vehicle, QGeoCoordinate& target, QString* reason) const;
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;
    bool execute(Vehicle* vehicle) override;
    bool checkPostCondition(Vehicle* vehicle) const override;
    bool isCompleted(Vehicle* vehicle) const override;
    void cancel(Vehicle* vehicle) override;

private:
    bool orbit() const { return _intent.action == VoiceCommandAction::Orbit; }
    double radius() const;
    QGeoCoordinate _target;
};
