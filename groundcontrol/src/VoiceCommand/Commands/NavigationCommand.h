#pragma once

#include <QGeoCoordinate>

#include "Commands.h"

/// Shared guided navigation checks and ACK handling. Resolve the target again at dispatch.
class NavigationCommand : public Command
{
public:
    using Command::Command;
    bool checkSequencePreCondition(Vehicle* vehicle, bool isLast, QString* reason = nullptr) const override;
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;
    bool execute(Vehicle* vehicle) override;
    bool checkPostCondition(Vehicle* vehicle) const override;
    void cancel(Vehicle* vehicle) override;

protected:
    bool validWaypointNumber() const;
    virtual bool resolveTarget(Vehicle* vehicle, QGeoCoordinate& target, QString* reason) const;
    virtual MAV_CMD commandId() const = 0;
    virtual bool dispatch(Vehicle* vehicle) = 0;

    virtual double radius() const { return 0.0; }

    QGeoCoordinate _target;
};
