#pragma once

#include "UnitTest.h"

class NonMaxSuppressionTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testIntersectionOverUnion_data();
    void _testIntersectionOverUnion();
    void _testKeepsMostConfidentOfOverlapping();
    void _testKeepsOverlappingDifferentClasses();
    void _testSuppressedBoxDoesNotSuppressOthers();
    void _testOverlapAtThresholdIsKept();
    void _testMaxDetections();
    void _testEmptyInput();
};
