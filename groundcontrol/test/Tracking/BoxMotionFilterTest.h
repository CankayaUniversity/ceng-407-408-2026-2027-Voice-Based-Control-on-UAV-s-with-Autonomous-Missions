#pragma once

#include "UnitTest.h"

class BoxMotionFilterTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testLearnsSpeedAtIrregularIntervals();
    void _testStandsStill();
    void _testWaitsAtTheEdge();
};
