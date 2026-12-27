#pragma once

#include <memory>

#include "VehicleTest.h"

class FollowVehicle;
class ObjectSelection;
class QTimer;
class TargetFollower;

/// Following with a simulated MAVLink vehicle and the real voice command manager.
class FollowVehicleTest : public VehicleTest
{
    Q_OBJECT

private slots:
    void init() override;
    void cleanup() override;

    void _testStatus();
    void _testVelocityMessage();
    void _testStopSendsHold();
    void _testOperatorMode_data();
    void _testOperatorMode();
    void _testVoiceCommand_data();
    void _testVoiceCommand();
    void _testVoiceCommandForDetection();
    void _testConnectionLost();
    void _testVehicleRemoved();

private:
    /// A message that can move the vehicle or change its mode.
    struct SentMessage
    {
        uint32_t id = 0;
        uint8_t frame = 0;    ///< Of velocity commands
        uint32_t mode = 0;    ///< Of mode requests
        bool isZero = false;  ///< Velocity command to stand still
    };

    void _takeOff();
    void _startFollowing();
    void _recordMessages();

    std::unique_ptr<ObjectSelection> _selection;
    std::unique_ptr<FollowVehicle> _followVehicle;
    std::unique_ptr<TargetFollower> _follower;
    std::unique_ptr<QTimer> _video;
    QList<SentMessage> _sent;
};
