#pragma once

#include "UnitTest.h"

class OnnxSttEngineTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testFactoryCreation();
    void _testManifestResolution();
    void _testAutoDetectionAndModelResolver();
    void _testProviderSelectionAndGpuFallback();
    void _testLifecycleAndErrorHandling();
    void _testWorkerSwitchingBetweenWhisperAndOnnx();
    void _testRealTranscriptionIfModelAvailable();
};
