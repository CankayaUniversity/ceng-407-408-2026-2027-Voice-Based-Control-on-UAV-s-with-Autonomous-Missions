#pragma once

#include "UnitTest.h"

class ObjectSelectionTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testToggle();
    void _testFollowsNumber();
    void _testLostObject();
    void _testUnknownObject();
};
