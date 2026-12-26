#pragma once

#include "UnitTest.h"

class VoiceCommandManagerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void _testInitialState();
    void _testPushToTalkKeyConfiguration();
    void _testRecordingLifecycleDelegation();
    void _testSignalPropagation();
    void _testKeyEventFilter();
    void _testAutoRepeatIgnored();
    void _testVehicleConnectedGating();
    void _testSttModelAvailableGating();

    // Issue #38
    void _testMinimumDurationValidation();

    // Issue #58
    void _testSessionStateMachine();
    void _testPreWarmingOnPttPress();
    void _testIdleUnloadTimer();
    void _testAsynchronousWorkerTranscription();
    void _testIntentMappingFailure();
    void _testRecognitionTestTranscription();
    void _testRecognitionTestErrors();
    void _testRecognitionTestRecordingWithoutVehicle();

    // Issue #33
    void _testConfirmationApproveFlow();
    void _testConfirmationRejectFlow();
    void _testConfirmationStepToggling();
    void _testApprovedSequenceWithoutVehicleFails();

    // Issues #48, #49, #112
    void _testExecutionStateNotifications();
    void _testExecutionStepTrackingAndClear();

    // Issue #84
    void _testAsyncIntentParsingRunsOnWorkerThread();
    void _testNluPreWarmAndIdleUnloadLifecycle();
    void _testStaleParseIgnoredAfterResetSession();

    // Issue #185
    void _testSequentialPreWarmOrdersSttBeforeNlu();

    // Issue #184
    void _testNluSettingsHotSwapAndFallback();
    void _testNluConfidenceThresholdRejection();

    void _testTrackingNeedsDetectionEngine();
    void _testTrackingWarningsFollowEnabledSteps();
    void _testVehicleCommandStarting_data();
    void _testVehicleCommandStarting();
};
