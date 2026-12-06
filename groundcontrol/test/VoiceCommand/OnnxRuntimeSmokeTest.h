#pragma once

#include "UnitTest.h"

class OnnxRuntimeSmokeTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testOrtEnvAndProviders();
    void _testOrtSessionCreationAndInference();
    void _testGpuRequestFallbackToCpu();
};
