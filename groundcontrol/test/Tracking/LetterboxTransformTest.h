#pragma once

#include "UnitTest.h"

class LetterboxTransformTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testContentRect_data();
    void _testContentRect();
    void _testInvalidSizes_data();
    void _testInvalidSizes();
    void _testNormalizedMapping_data();
    void _testNormalizedMapping();
};
