#pragma once

#include "UnitTest.h"

class LinearAssignmentTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testBestTotalWins();
    void _testForbiddenPairs();
    void _testInvalidInput();
    void _testMatchesExhaustiveSearch();
};
