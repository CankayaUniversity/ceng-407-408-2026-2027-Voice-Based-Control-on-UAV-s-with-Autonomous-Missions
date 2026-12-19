#pragma once

#include "UnitTest.h"

class MissionIntentTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testActionMetadataAndClassification();
    void _testStandardParameterKeys();
    void _testEqualityAndAggregateInit();
    void _testJsonSerializationRoundTrip();
    void _testJsonDeserializationRejection();
};
