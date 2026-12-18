#pragma once

#include <QtCore/QMetaType>
#include <QtCore/QString>

struct VehicleStateSnapshot
{
    bool isConnected = false;
    bool isArmed = false;
    bool isFlying = false;
    double currentAltitudeM = 0.0;
    QString flightMode;
    int vehicleId = -1;
};

Q_DECLARE_METATYPE(VehicleStateSnapshot)
