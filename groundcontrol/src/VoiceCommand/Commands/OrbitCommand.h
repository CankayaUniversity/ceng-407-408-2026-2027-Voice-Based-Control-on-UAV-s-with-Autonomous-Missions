#pragma once

#include "NavigationCommand.h"

class OrbitCommand final : public NavigationCommand
{
public:
    using NavigationCommand::NavigationCommand;
    bool hasValidParameters() const override;
    bool checkSequencePreCondition(Vehicle* vehicle, bool isLast, QString* reason = nullptr) const override;
    bool isCompleted(Vehicle* vehicle) const override;

private:
    MAV_CMD commandId() const override { return MAV_CMD_DO_ORBIT; }

    double radius() const override;
    bool resolveTarget(Vehicle* vehicle, QGeoCoordinate& target, QString* reason) const override;
    bool dispatch(Vehicle* vehicle) override;
};
