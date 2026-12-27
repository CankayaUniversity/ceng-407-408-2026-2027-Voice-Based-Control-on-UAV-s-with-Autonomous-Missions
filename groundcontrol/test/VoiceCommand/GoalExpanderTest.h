#pragma once

#include "UnitTest.h"

class GoalExpanderTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testEmptyInput();
    void _testAtomicActionsNeverAutoExpand();
    void _testCompositeGoalsStateTransitions();
    void _testMultiStepSequenceProjection();
    void _testConfirmationDependencies();
    void _testParameterTargetAndSummaryPreservation();
    void _testCustomOptionsAndRuleRegistration();
};
