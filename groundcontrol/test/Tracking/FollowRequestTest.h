#pragma once

#include "UnitTest.h"

class FollowRequestTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testOnlyObject();
    void _testNumber();
    void _testObjectAppearsLate();
    void _testSeveralObjects();
    void _testSecondObjectAppearsWhileWaiting();
    void _testLostObjectIsNotIgnored();
    void _testSelectedObjectStaysSelected();
    void _testReplacesSelection();
    void _testWaitsForVehicle();
    void _testFailure_data();
    void _testFailure();
    void _testOffboardRefused();
    void _testCancel_data();
    void _testCancel();
    void _testSelectionChangedByOperator();
};
