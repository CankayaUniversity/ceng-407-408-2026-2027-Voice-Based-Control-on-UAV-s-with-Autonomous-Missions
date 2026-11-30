#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QTimer>
#include <QtPositioning/QGeoCoordinate>

#include "Commands.h"

class MoveCommand final : public Command
{
public:
    explicit MoveCommand(const MissionIntent& intent);

    ~MoveCommand() override;

    bool hasValidParameters() const override;
    bool checkPreCondition(Vehicle* vehicle) const override;
    bool execute(Vehicle* vehicle) override;
    bool checkPostCondition(Vehicle* vehicle) const override;
    bool isCompleted(Vehicle* vehicle) const override;
    bool isFailed(Vehicle* vehicle) const override;

private:
    static QString offboardMode(Vehicle* vehicle);
    double maxDistance() const;
    double maxSpeed(Vehicle* vehicle = nullptr) const;
    double moveSpeed(Vehicle* vehicle) const;
    bool sendVelocity(double speed);
    void update();
    void stop();
    void fail();

    QTimer _timer;
    QElapsedTimer _elapsed;
    QGeoCoordinate _start;
    QString _mode;
    double _north = 0.0;
    double _east = 0.0;
    double _distance = 0.0;
    double _speed = 0.0;
    bool _modeRequested = false;
    bool _offboardActive = false;
    bool _complete = false;
    bool _failed = false;
};
