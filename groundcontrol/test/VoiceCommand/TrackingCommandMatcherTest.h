#pragma once

#include "UnitTest.h"

/// Commands for object detection and tracking, recognized by the complete DeterministicMatcher.
class TrackingCommandMatcherTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testSimpleCommands_data();
    void _testSimpleCommands();
    void _testStartTracking_data();
    void _testStartTracking();
    void _testAllClasses();
    void _testRejected_data();
    void _testRejected();
    void _testSequence_data();
    void _testSequence();
};
