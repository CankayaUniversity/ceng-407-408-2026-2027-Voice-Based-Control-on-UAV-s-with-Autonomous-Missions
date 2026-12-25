#pragma once

#include "UnitTest.h"

class YoloPostprocessorTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testDecodesBoxToVideoCoordinates();
    void _testPicksBestClass();
    void _testConfidenceThreshold();
    void _testClassAwareSuppression();
    void _testDropsBoxesInPadding();
    void _testIgnoresUnusableValues_data();
    void _testIgnoresUnusableValues();
    void _testInvalidInput_data();
    void _testInvalidInput();
    void _testReuseClearsPreviousResults();
};
