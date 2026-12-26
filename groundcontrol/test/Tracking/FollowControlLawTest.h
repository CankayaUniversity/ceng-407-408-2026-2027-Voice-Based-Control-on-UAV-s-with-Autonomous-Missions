#pragma once

#include "UnitTest.h"

class FollowControlLawTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testFollowableClasses();
    void _testTurnDirection_data();
    void _testTurnDirection();
    void _testTurnRateUsesFieldOfView();
    void _testDistance_data();
    void _testDistance();
    void _testDeadband();
    void _testSpeedLimits();
    void _testAccelerationLimits();
    void _testChangeOfDirection();
    void _testBoxAtEdge_data();
    void _testBoxAtEdge();
    void _testGrowingBoxAtEdge();
    void _testLeaningVehicle();
    void _testCutOffWhileTooNear();
    void _testWrongBox_data();
    void _testWrongBox();
    void _testWideAngle();
    void _testNearObject();
    void _testIrregularFrames();
    void _testLateUpdate();
    void _testInvalidMeasurement_data();
    void _testInvalidMeasurement();
    void _testOldMeasurement();
    void _testCaptureDistance();
    void _testReset();
    void _testClosedLoop_data();
    void _testClosedLoop();
    void _testClosedLoopApproachingPerson_data();
    void _testClosedLoopApproachingPerson();
    void _testClosedLoopTurningPerson_data();
    void _testClosedLoopTurningPerson();
};
