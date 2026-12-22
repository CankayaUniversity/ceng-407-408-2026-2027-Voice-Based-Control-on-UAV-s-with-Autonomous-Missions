#pragma once

#include "NavigationCommand.h"

class GoToWaypointCommand final : public NavigationCommand
{
public:
    using NavigationCommand::NavigationCommand;
    bool hasValidParameters() const override;
    bool isCompleted(Vehicle* vehicle) const override;

private:
    MAV_CMD commandId() const override { return MAV_CMD_DO_REPOSITION; }

    bool dispatch(Vehicle* vehicle) override;
};
