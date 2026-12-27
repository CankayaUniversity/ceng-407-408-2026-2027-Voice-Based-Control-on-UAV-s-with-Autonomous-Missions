#pragma once

#include "UnitTest.h"

class SpokenNumbersTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testParse_data();
    void _testParse();
    void _testReplaceBeforeUnits_data();
    void _testReplaceBeforeUnits();
};
