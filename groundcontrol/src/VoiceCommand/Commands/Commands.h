#pragma once

#include <QtCore/QMetaObject>
#include <QtCore/QPointer>

#include "VoiceCommandInterface.h"

namespace CommandHelpers {
bool positiveNumberInRange(const QVariant& value, double maxValue);
double positiveVehicleParam(Vehicle* vehicle, const QString& name);
double tightenLimit(double current, double candidate);
}  // namespace CommandHelpers

class Command : public VoiceCommandInterface
{
public:
    explicit Command(const MissionIntent& intent) : _intent(intent) {}

    ~Command() override;
    
    virtual bool hasValidParameters() const { return true; }
    bool isFailed(Vehicle* vehicle) const override;

protected:
    Vehicle* targetVehicle() const;
    bool available(Vehicle* vehicle) const;
    bool guided(Vehicle* vehicle) const;
    bool dispatchedTo(Vehicle* vehicle) const;
    void dispatched(Vehicle* vehicle);
    static MAV_CMD guidedChangeAckCommand(Vehicle* vehicle);
    void watchForAck(Vehicle* vehicle, MAV_CMD command);
    bool acknowledgedBy(Vehicle* vehicle) const;

    MissionIntent _intent;
    QPointer<Vehicle> _vehicle;
    bool _dispatched = false;

private:
    QMetaObject::Connection _ackConnection;
    bool _awaitingAck = false;
    bool _ackAccepted = false;
    bool _ackFailed = false;
};
