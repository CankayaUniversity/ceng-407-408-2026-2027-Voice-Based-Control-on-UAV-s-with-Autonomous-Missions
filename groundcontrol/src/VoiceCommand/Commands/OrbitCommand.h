#pragma once

#include <QGeoCoordinate>

#include "Commands.h"

class OrbitCommand final : public Command
{
public:
    using Command::Command;

    bool hasValidParameters() const override;
    bool checkSequencePreCondition(Vehicle* vehicle, bool isLast, QString* reason = nullptr) const override;
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override;
    bool execute(Vehicle* vehicle) override;
    bool checkPostCondition(Vehicle* vehicle) const override;
    bool isCompleted(Vehicle* vehicle) const override;
    void cancel(Vehicle* vehicle) override;

private:
    double radius() const;
    bool resolveTarget(Vehicle* vehicle, QGeoCoordinate& target, QString* reason) const;
    QGeoCoordinate _target;
};
