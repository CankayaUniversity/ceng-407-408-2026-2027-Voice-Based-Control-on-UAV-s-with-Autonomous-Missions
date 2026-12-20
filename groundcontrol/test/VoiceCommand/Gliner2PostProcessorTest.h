#pragma once

#include "UnitTest.h"

class Gliner2PostProcessorTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testParseNumberDigitsAndWords();
    void _testParseDistanceSpeedHeading();
    void _testParseDirectionAndVehicleId();
    void _testSplitClauses();
    void _testSchemaAndSpanNms();
    void _testBuildIntentAllActions();
    void _testOodAndConfidenceRejection();
    void _testInvalidAndMissingParamsRejection();
    void _testTargetVehicleIdIsolation();
};
