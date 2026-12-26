#pragma once

#include "UnitTest.h"

class TargetFollowerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testStart();
    void _testStartConditions_data();
    void _testStartConditions();
    void _testStartChecksAgain();
    void _testStartNeedsApprovedTarget();
    void _testObjectChangesBeforeOffboard();
    void _testWarning_data();
    void _testWarning();
    void _testStartCanceled_data();
    void _testStartCanceled();
    void _testStoppedBeforeOffboardIsReported_data();
    void _testStoppedBeforeOffboardIsReported();
    void _testOffboardRefused();
    void _testFollows();
    void _testKeepsAltitude();
    void _testTargetLost();
    void _testTargetReturns();
    void _testVideoStops();
    void _testSelectionChanged_data();
    void _testSelectionChanged();
    void _testStop_data();
    void _testStop();
    void _testHoldIsRepeated();
    void _testHoldNotConfirmed();
    void _testOperatorChangesMode_data();
    void _testOperatorChangesMode();
    void _testVoiceCommand_data();
    void _testVoiceCommand();
    void _testDetectionStopped();
    void _testLowBattery();
    void _testCriticalBattery();
    void _testTimeLimit();
    void _testDistanceLimit();
    void _testMovingBackward();
    void _testBackwardLimit();
    void _testBackwardLimitAfterPause_data();
    void _testBackwardLimitAfterPause();
    void _testVehicleChanged();
    void _testLanded();
    void _testOldTelemetry();
    void _testConnectionLost();
    void _testClosing_data();
    void _testClosing();
    void _testDestroyed();
    void _testCanBeStartedAgain();
};
