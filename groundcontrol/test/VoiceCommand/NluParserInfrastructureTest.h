#pragma once

#include "UnitTest.h"

class NluParserInfrastructureTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testNluConfigDefaultsAndThreadCount();
    void _testIntentParseResultMetricsAndLifecycle();
    void _testFactoryInferEngineType();
    void _testFactoryCreate();
    void _testDynamicModelDiscovery();
    void _testSearchCascadePrecedenceAndShadowing();
    void _testResolveModelAndConfig();
};
