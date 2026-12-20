#pragma once

#include "UnitTest.h"

class Gliner2IntentParserTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testSyntheticModularOnnxRoundTrip();
    void _testSyntheticBoundaryExtractorRoundTrip();
    void _testGpuFallbackAndErrorHandling();
    void _testAtomicAndEmergencyStopCommands();
    void _testParameterizedCommands();
    void _testMultiStepSequenceAndSingleClauseFallback();
    void _testOodAndLowConfidenceRejection();
    void _testGoalExpanderIntegrationAndIdempotency();
    void _testOptionalRealModelSmoke();
};
