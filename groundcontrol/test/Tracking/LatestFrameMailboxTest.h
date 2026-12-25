#pragma once

#include "UnitTest.h"

class LatestFrameMailboxTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testLatestFrameWins();
    void _testNotifiesOnlyWhenEmpty();
    void _testInvalidFrameIsIgnored();
    void _testReleasesReplacedAndClearedFrames();
    void _testConcurrentPutAndTake();
    void _testConcurrentWakeUps();
};
