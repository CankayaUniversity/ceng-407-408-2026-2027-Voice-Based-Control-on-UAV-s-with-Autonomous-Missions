#pragma once

#include "UnitTest.h"

class DetectionServiceTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testLogsProcessor_data();
    void _testLogsProcessor();
    void _testDetectsObjects();
    void _testStartAndStop();
    void _testRapidToggling();
    void _testSkipsFramesWhileBusy();
    void _testRateLimit_data();
    void _testRateLimit();
    void _testStopDuringInference();
    void _testLateResultIsDiscarded();
    void _testVideoStops();
    void _testVideoStopsDuringInference();
    void _testObjectsAreLostWithoutVideo();
    void _testShortVideoInterruption();
    void _testObjectsAtLowFrameRate();
    void _testStartFailure_data();
    void _testStartFailure();
    void _testInferenceFailure();
    void _testGpuLoadFailure();
    void _testGpuInferenceFailure();
    void _testGpuAndCpuFailure_data();
    void _testGpuAndCpuFailure();
    void _testGpuRateLimit();
    void _testFailureAfterVideoStopped();
    void _testUnreadableFrame();
    void _testShutdown_data();
    void _testShutdown();
    void _testTimingStats();
    void _testTimingSummaryIsPeriodic();
};
