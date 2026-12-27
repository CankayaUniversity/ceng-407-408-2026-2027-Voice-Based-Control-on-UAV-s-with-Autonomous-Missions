#pragma once

#include "UnitTest.h"

class ObjectTrackerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testNumbers();
    void _testFalseDetections();
    void _testConfirmationDelay_data();
    void _testConfirmationDelay();
    void _testFrameRateDrop();
    void _testCrossingObjects_data();
    void _testCrossingObjects();
    void _testPartlyHiddenObject_data();
    void _testPartlyHiddenObject();
    void _testShortLoss_data();
    void _testShortLoss();
    void _testLongLoss();
    void _testLostObjectIsNotReplaced();
    void _testFastMovement_data();
    void _testFastMovement();
    void _testSuddenTurn();
    void _testSmoothTurn_data();
    void _testSmoothTurn();
    void _testMovingCamera();
    void _testUncertainDetections();
    void _testClassChange();
    void _testDuplicateIsDiscarded();
    void _testConfidenceIsSmoothed();
    void _testNumbersAreNeverReused();
};
