#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QPointer>

#include "FollowVehicleInterface.h"
#include "MAVLinkMessageType.h"

class Vehicle;

/// \brief Lets TargetFollower control a PX4 vehicle with velocity commands in Offboard mode.
class FollowVehicle : public FollowVehicleInterface
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FollowVehicle)

public:
    explicit FollowVehicle(QObject* parent = nullptr);

    FollowVehicleStatus status() const override;
    void lock() override;
    void release() override;
    void sendVelocity(double forward, double down, double yawRate) override;
    void requestOffboard() override;
    void requestHold() override;

private:
    void _setVehicle(Vehicle* vehicle);
    void _onMessage(const mavlink_message_t& message);

    QPointer<Vehicle> _vehicle;
    bool _locked = false;
    QElapsedTimer _heartbeatTimer;
};
