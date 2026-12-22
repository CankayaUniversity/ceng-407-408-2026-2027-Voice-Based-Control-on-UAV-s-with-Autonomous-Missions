#pragma once

#include "VehicleTest.h"

class VoiceCommandQueueRunnerTest : public VehicleTest
{
    Q_OBJECT

private slots:
    void init() override;
    void _testOrderedHandoff();
    void _testSequenceValidationBeforeDispatch();
    void _testNoPostConditionResolvesOnDispatch();
    void _testJustInTimePreConditionFailure();
    void _testPostConditionTimeout();
    void _testCompletionTimeout();
    void _testCompletionTimeoutStartsAfterTransition();
    void _testAsynchronousFailure();
    void _testCompletedPostConditionStopsWatchdog();
    void _testCancelStopsSequence();
    void _testPreConditionFailureIncludesReason();
    void _testExecuteFailureAbortsAndFlushesQueue();
    void _testAbortCancelsActiveCommand();
    void _testNoPostConditionSingleStepAndMixedSequence();
    void _testReentrancyOnStepCompletedAndExecute();
    void _testClearDisconnectsTelemetryOnCancelAndFailure();
};
