#pragma once

#include "VehicleTest.h"

class VoiceCommandInterfaceTest : public VehicleTest
{
    Q_OBJECT

private slots:
    void init() override;
    void _testFactory();
    void _testNavigationVehicleSelection();
    void _testFutureActionRegistration();
    void _testArmDisarmTransition();
    void _testJustInTimePreconditions();
    void _testGuidedChangeAckSelection();
    void _testDispatchRollback();
    void _testAltitude();
    void _testRejectedAltitudeAck();
    void _testHeadingAndMove();
    void _testRejectedHeadingAck();
    void _testTakeoffAckBeforeClimb();
    void _testFlightModeActions();
    void _testPreConditionReasons();
    void _testCancellationContract();
};
