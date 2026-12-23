#include "GoalExpanderTest.h"

#include "ConfirmationQueue.h"
#include "NLU/GoalExpander.h"

namespace {

MissionIntent makeIntent(VoiceCommandAction action, const QVariantMap& parameters = {}, int targetVehicleId = -1,
                         const QString& displaySummary = {})
{
    return MissionIntent{
        .action = action,
        .parameters = parameters,
        .targetVehicleId = targetVehicleId,
        .displaySummary = displaySummary,
    };
}

VehicleStateSnapshot makeState(bool connected, bool armed, bool flying, double altM = 0.0)
{
    VehicleStateSnapshot state;
    state.isConnected = connected;
    state.isArmed = armed;
    state.isFlying = flying;
    state.currentAltitudeM = altM;
    state.vehicleId = 1;
    return state;
}

}  // namespace

void GoalExpanderTest::_testEmptyInput()
{
    const GoalExpander expander;
    QVERIFY(expander.expand(QList<MissionIntent>{}, makeState(false, false, false)).isEmpty());
    QVERIFY(expander.expand(QList<MissionIntent>{}, makeState(true, true, false)).isEmpty());
    QVERIFY(expander.expand(QList<MissionIntent>{}, makeState(true, true, true, 15.0)).isEmpty());
}

void GoalExpanderTest::_testAtomicActionsNeverAutoExpand()
{
    const GoalExpander expander;
    const QList<MissionIntent> atomicCases{
        makeIntent(VoiceCommandAction::Arm, {}, 3, QStringLiteral("Arm")),
        makeIntent(VoiceCommandAction::Disarm, {}, 3, QStringLiteral("Disarm")),
        makeIntent(VoiceCommandAction::Takeoff, {{VoiceCommandParam::altitude(), 12.0}}, 3,
                   QStringLiteral("Take off to 12 m")),
        makeIntent(VoiceCommandAction::Land, {}, 3, QStringLiteral("Land")),
        makeIntent(VoiceCommandAction::Hold, {}, 3, QStringLiteral("Hold position")),
        makeIntent(VoiceCommandAction::ReturnToLaunch, {}, 3, QStringLiteral("Return to launch")),
        makeIntent(VoiceCommandAction::ChangeAltitude, {{VoiceCommandParam::altitude(), 20.0}}, 3,
                   QStringLiteral("Change altitude to 20 m")),
        makeIntent(VoiceCommandAction::ChangeHeading, {{VoiceCommandParam::heading(), 90.0}}, 3,
                   QStringLiteral("Change heading to 90°")),
        makeIntent(VoiceCommandAction::Move,
                   {{VoiceCommandParam::direction(), QStringLiteral("forward")},
                    {VoiceCommandParam::distance(), 15.0},
                    {VoiceCommandParam::speed(), 4.0}},
                   3, QStringLiteral("Move forward 15 m at 4 m/s")),
        makeIntent(VoiceCommandAction::EmergencyStop, {}, 3, QStringLiteral("Emergency stop")),
    };

    const QList<VehicleStateSnapshot> states{
        makeState(true, false, false),
        makeState(true, true, false),
        makeState(true, true, true, 15.0),
    };

    for (const VehicleStateSnapshot& state : states) {
        for (const MissionIntent& intent : atomicCases) {
            const QList<MissionIntent> expanded = expander.expand(intent, state);
            QCOMPARE(expanded.size(), 1);
            QCOMPARE(expanded.first(), intent);
            QCOMPARE(expanded.first().targetVehicleId, 3);
            QVERIFY(!expanded.first().parameters.contains(QStringLiteral("targetVehicleId")));
        }
    }
}

void GoalExpanderTest::_testCompositeGoalsStateTransitions()
{
    const GoalExpander expander;

    for (const VoiceCommandAction goalAction : {VoiceCommandAction::Orbit, VoiceCommandAction::GotoWaypoint}) {
        const MissionIntent goal = makeIntent(goalAction, {{VoiceCommandParam::altitude(), 25.0}}, 4);

        // Disarmed & on ground -> [Arm, Takeoff(10m), Goal]
        const QList<MissionIntent> fromDisarmed = expander.expand(goal, makeState(true, false, false));
        QCOMPARE(fromDisarmed.size(), 3);
        QCOMPARE(fromDisarmed.at(0).action, VoiceCommandAction::Arm);
        QCOMPARE(fromDisarmed.at(0).targetVehicleId, 4);
        QVERIFY(fromDisarmed.at(0).parameters.isEmpty());
        QCOMPARE(fromDisarmed.at(0).displaySummary, QStringLiteral("Arm"));

        QCOMPARE(fromDisarmed.at(1).action, VoiceCommandAction::Takeoff);
        QCOMPARE(fromDisarmed.at(1).targetVehicleId, 4);
        QCOMPARE(fromDisarmed.at(1).parameters.value(VoiceCommandParam::altitude()).toDouble(), 10.0);
        QCOMPARE(fromDisarmed.at(1).displaySummary, QStringLiteral("Take off to 10 m"));

        QCOMPARE(fromDisarmed.at(2).action, goalAction);
        QCOMPARE(fromDisarmed.at(2).targetVehicleId, 4);
        auto expected = goal.parameters;
        if (goalAction == VoiceCommandAction::Orbit) {
            expected.insert(VoiceCommandParam::distance(), 10.0);
            QVERIFY(fromDisarmed.at(2).displaySummary.contains(QStringLiteral("radius 10 m")));
        }
        QCOMPARE(fromDisarmed.at(2).parameters, expected);
        QVERIFY(!fromDisarmed.at(2).displaySummary.isEmpty());

        // Armed & on ground -> [Takeoff(10m), Goal]
        const QList<MissionIntent> fromArmedGround = expander.expand(goal, makeState(true, true, false));
        QCOMPARE(fromArmedGround.size(), 2);
        QCOMPARE(fromArmedGround.at(0).action, VoiceCommandAction::Takeoff);
        QCOMPARE(fromArmedGround.at(0).parameters.value(VoiceCommandParam::altitude()).toDouble(), 10.0);
        QCOMPARE(fromArmedGround.at(1).action, goalAction);

        // Armed & flying -> [Goal]
        const QList<MissionIntent> fromFlying = expander.expand(goal, makeState(true, true, true, 18.0));
        QCOMPARE(fromFlying.size(), 1);
        QCOMPARE(fromFlying.at(0).action, goalAction);

        // Anomalous flying & disarmed -> [Goal] (never synthesize mid-air Arm/Takeoff)
        const QList<MissionIntent> fromAnomalousFlying = expander.expand(goal, makeState(true, false, true, 18.0));
        QCOMPARE(fromAnomalousFlying.size(), 1);
        QCOMPARE(fromAnomalousFlying.at(0).action, goalAction);

        // Disconnected default snapshot -> deterministic [Arm, Takeoff(10m), Goal]
        const QList<MissionIntent> fromDisconnected = expander.expand(goal, VehicleStateSnapshot{});
        QCOMPARE(fromDisconnected.size(), 3);
        QCOMPARE(fromDisconnected.at(0).action, VoiceCommandAction::Arm);
        QCOMPARE(fromDisconnected.at(1).action, VoiceCommandAction::Takeoff);
        QCOMPARE(fromDisconnected.at(2).action, goalAction);
    }
}

void GoalExpanderTest::_testConfirmationDependencies()
{
    const auto waypoint = makeIntent(VoiceCommandAction::GotoWaypoint, {{VoiceCommandParam::waypointNumber(), 2}});
    const auto orbit = makeIntent(VoiceCommandAction::Orbit);
    const auto grounded = makeState(true, false, false);
    ConfirmationQueue queue;
    const auto expanded = GoalExpander::expandIntents({waypoint, orbit}, grounded);
    queue.setPending(expanded, {});
    QCOMPARE(queue.enabledVariant(), QVariantList({true, true, true, true}));
    QVERIFY(queue.intentsVariant().last().value<MissionIntent>().displaySummary.contains(QStringLiteral("waypoint 2")));

    // Generated rows follow their dependents, not direct clicks.
    queue.toggle(0);
    queue.toggle(1);
    QCOMPARE(queue.activeCount(), 4);
    queue.toggle(3);
    QCOMPARE(queue.enabledVariant(), QVariantList({true, true, true, false}));
    QCOMPARE(queue.approvedIntents(), expanded.mid(0, 3));
    queue.toggle(2);
    QVERIFY(queue.approvedIntents().isEmpty());
    queue.toggle(3);
    QCOMPARE(queue.enabledVariant(), QVariantList({true, true, false, true}));
    QVERIFY(queue.intentsVariant().last().value<MissionIntent>().displaySummary.contains(
        QStringLiteral("current position")));
    QVERIFY(!queue.approvedIntents().last().parameters.contains(VoiceCommandParam::waypointNumber()));
    queue.toggle(2);
    QCOMPARE(queue.approvedIntents(), expanded);

    // Clearing a generated sequence must not affect the next, explicit sequence.
    queue.toggle(3);
    queue.clear();
    QVERIFY(queue.enabledVariant().isEmpty());
    QVERIFY(queue.approvedIntents().isEmpty());
    queue.setPending({makeIntent(VoiceCommandAction::Arm), makeIntent(VoiceCommandAction::Takeoff)}, {});
    queue.toggle(0);
    QCOMPARE(queue.enabledVariant(), QVariantList({false, true}));

    // An explicit arm stays selected even when both goals are removed.
    queue.setPending(GoalExpander::expandIntents({makeIntent(VoiceCommandAction::Arm), waypoint, orbit}, grounded), {});
    queue.toggle(2);
    queue.toggle(3);
    QCOMPARE(queue.enabledVariant(), QVariantList({true, false, false, false}));

    // No arm is needed when already armed. Airborne goals have no generated dependencies.
    queue.setPending(GoalExpander::expandIntents({waypoint, orbit}, makeState(true, true, false)), {});
    queue.toggle(2);
    QCOMPARE(queue.enabledVariant(), QVariantList({true, true, false}));
    queue.setPending(GoalExpander::expandIntents({waypoint, orbit}, makeState(true, true, true)), {});
    queue.toggle(1);
    QCOMPARE(queue.enabledVariant(), QVariantList({true, false}));

    // A new flight has its own prerequisites.
    queue.setPending(GoalExpander::expandIntents({waypoint, makeIntent(VoiceCommandAction::Disarm), orbit}, grounded),
                     {});
    queue.toggle(6);
    QCOMPARE(queue.enabledVariant(), QVariantList({true, true, true, true, false, false, false}));
}

void GoalExpanderTest::_testMultiStepSequenceProjection()
{
    const GoalExpander expander;
    const VehicleStateSnapshot disarmed = makeState(true, false, false);
    const VehicleStateSnapshot flying = makeState(true, true, true, 12.0);

    // Multiple composite goals from disarmed state only synthesize Arm + Takeoff once.
    const QList<MissionIntent> twoGoals = expander.expand(
        {makeIntent(VoiceCommandAction::Orbit), makeIntent(VoiceCommandAction::GotoWaypoint)}, disarmed);
    QCOMPARE(twoGoals.size(), 4);
    QCOMPARE(twoGoals.at(0).action, VoiceCommandAction::Arm);
    QCOMPARE(twoGoals.at(1).action, VoiceCommandAction::Takeoff);
    QCOMPARE(twoGoals.at(2).action, VoiceCommandAction::Orbit);
    QCOMPARE(twoGoals.at(3).action, VoiceCommandAction::GotoWaypoint);

    // Explicit Arm before composite goal only synthesizes Takeoff.
    const QList<MissionIntent> armThenOrbit =
        expander.expand({makeIntent(VoiceCommandAction::Arm), makeIntent(VoiceCommandAction::Orbit)}, disarmed);
    QCOMPARE(armThenOrbit.size(), 3);
    QCOMPARE(armThenOrbit.at(0).action, VoiceCommandAction::Arm);
    QCOMPARE(armThenOrbit.at(1).action, VoiceCommandAction::Takeoff);
    QCOMPARE(armThenOrbit.at(2).action, VoiceCommandAction::Orbit);

    // Explicit Arm + Takeoff(20m) before GotoWaypoint synthesizes nothing extra.
    const QList<MissionIntent> armTakeoffGoal =
        expander.expand({makeIntent(VoiceCommandAction::Arm),
                         makeIntent(VoiceCommandAction::Takeoff, {{VoiceCommandParam::altitude(), 20.0}}),
                         makeIntent(VoiceCommandAction::GotoWaypoint)},
                        disarmed);
    QCOMPARE(armTakeoffGoal.size(), 3);
    QCOMPARE(armTakeoffGoal.at(0).action, VoiceCommandAction::Arm);
    QCOMPARE(armTakeoffGoal.at(1).action, VoiceCommandAction::Takeoff);
    QCOMPARE(armTakeoffGoal.at(1).parameters.value(VoiceCommandParam::altitude()).toDouble(), 20.0);
    QCOMPARE(armTakeoffGoal.at(2).action, VoiceCommandAction::GotoWaypoint);

    // Land mid-sequence drops isFlying, so a subsequent composite goal prepends Takeoff (still armed).
    const QList<MissionIntent> orbitLandGoto =
        expander.expand({makeIntent(VoiceCommandAction::Orbit), makeIntent(VoiceCommandAction::Land),
                         makeIntent(VoiceCommandAction::GotoWaypoint)},
                        flying);
    QCOMPARE(orbitLandGoto.size(), 4);
    QCOMPARE(orbitLandGoto.at(0).action, VoiceCommandAction::Orbit);
    QCOMPARE(orbitLandGoto.at(1).action, VoiceCommandAction::Land);
    QCOMPARE(orbitLandGoto.at(2).action, VoiceCommandAction::Takeoff);
    QCOMPARE(orbitLandGoto.at(3).action, VoiceCommandAction::GotoWaypoint);

    // EmergencyStop mid-sequence clears both armed & flying, so subsequent goal prepends Arm + Takeoff.
    const QList<MissionIntent> orbitEstopGoto =
        expander.expand({makeIntent(VoiceCommandAction::Orbit), makeIntent(VoiceCommandAction::EmergencyStop),
                         makeIntent(VoiceCommandAction::GotoWaypoint)},
                        flying);
    QCOMPARE(orbitEstopGoto.size(), 5);
    QCOMPARE(orbitEstopGoto.at(0).action, VoiceCommandAction::Orbit);
    QCOMPARE(orbitEstopGoto.at(1).action, VoiceCommandAction::EmergencyStop);
    QCOMPARE(orbitEstopGoto.at(2).action, VoiceCommandAction::Arm);
    QCOMPARE(orbitEstopGoto.at(3).action, VoiceCommandAction::Takeoff);
    QCOMPARE(orbitEstopGoto.at(4).action, VoiceCommandAction::GotoWaypoint);

    // Atomic Takeoff while disarmed does not pretend vehicle is flying; following Orbit still gets Arm + Takeoff.
    const QList<MissionIntent> disarmedTakeoffThenOrbit =
        expander.expand({makeIntent(VoiceCommandAction::Takeoff), makeIntent(VoiceCommandAction::Orbit)}, disarmed);
    QCOMPARE(disarmedTakeoffThenOrbit.size(), 4);
    QCOMPARE(disarmedTakeoffThenOrbit.at(0).action, VoiceCommandAction::Takeoff);
    QCOMPARE(disarmedTakeoffThenOrbit.at(1).action, VoiceCommandAction::Arm);
    QCOMPARE(disarmedTakeoffThenOrbit.at(2).action, VoiceCommandAction::Takeoff);
    QCOMPARE(disarmedTakeoffThenOrbit.at(3).action, VoiceCommandAction::Orbit);
}

void GoalExpanderTest::_testParameterTargetAndSummaryPreservation()
{
    const QVariantMap allParams{
        {VoiceCommandParam::speed(), 4.5},     {VoiceCommandParam::altitude(), 30.0},
        {VoiceCommandParam::distance(), 25.0}, {VoiceCommandParam::direction(), QStringLiteral("north")},
        {VoiceCommandParam::heading(), 180.0},
    };

    const MissionIntent orbitWithExplicitSummary =
        makeIntent(VoiceCommandAction::Orbit, allParams, 9, QStringLiteral("Custom orbit summary"));
    const QList<MissionIntent> expandedCustom =
        GoalExpander::expandIntents({orbitWithExplicitSummary}, makeState(true, false, false));
    QCOMPARE(expandedCustom.size(), 3);
    for (const MissionIntent& step : expandedCustom) {
        QCOMPARE(step.targetVehicleId, 9);
        QVERIFY(!step.parameters.contains(QStringLiteral("targetVehicleId")));
    }
    QCOMPARE(expandedCustom.last().parameters, allParams);
    QCOMPARE(expandedCustom.last().displaySummary, QStringLiteral("Custom orbit summary"));

    // Empty displaySummary is automatically populated for #33 confirmation modal.
    const MissionIntent orbitNoSummary = makeIntent(VoiceCommandAction::Orbit, allParams, -1);
    const QList<MissionIntent> expandedAutoSummary =
        GoalExpander::expandIntents({orbitNoSummary}, makeState(true, true, true, 20.0));
    QCOMPARE(expandedAutoSummary.size(), 1);
    QCOMPARE(expandedAutoSummary.first().targetVehicleId, -1);
    QCOMPARE(expandedAutoSummary.first().parameters, allParams);
    QVERIFY(expandedAutoSummary.first().displaySummary.contains(QStringLiteral("Orbit")));
    QVERIFY(expandedAutoSummary.first().displaySummary.contains(QStringLiteral("30 m")));

    const MissionIntent gotoNoSummary =
        makeIntent(VoiceCommandAction::GotoWaypoint,
                   {{VoiceCommandParam::altitude(), 25.0}, {VoiceCommandParam::speed(), 6.0}}, 2);
    const QString gotoSummary = GoalExpander::formatDisplaySummary(gotoNoSummary);
    QVERIFY(gotoSummary.contains(QStringLiteral("waypoint"), Qt::CaseInsensitive));
    QVERIFY(gotoSummary.contains(QStringLiteral("25 m")));
    QVERIFY(gotoSummary.contains(QStringLiteral("6 m/s")));
}

void GoalExpanderTest::_testCustomOptionsAndRuleRegistration()
{
    const GoalExpander customAltExpander(GoalExpander::Options{.defaultTakeoffAltitudeM = 15.0});
    QCOMPARE(customAltExpander.options().defaultTakeoffAltitudeM, 15.0);

    const QList<MissionIntent> customExpanded =
        customAltExpander.expand(makeIntent(VoiceCommandAction::GotoWaypoint), makeState(true, true, false));
    QCOMPARE(customExpanded.size(), 2);
    QCOMPARE(customExpanded.at(0).action, VoiceCommandAction::Takeoff);
    QCOMPARE(customExpanded.at(0).parameters.value(VoiceCommandParam::altitude()).toDouble(), 15.0);
    QCOMPARE(customExpanded.at(0).displaySummary, QStringLiteral("Take off to 15 m"));

    const GoalExpander noDefaultAltExpander(GoalExpander::Options{.defaultTakeoffAltitudeM = 0.0});
    const QList<MissionIntent> noAltExpanded =
        noDefaultAltExpander.expand(makeIntent(VoiceCommandAction::Orbit), makeState(true, true, false));
    QCOMPARE(noAltExpanded.size(), 2);
    QCOMPARE(noAltExpanded.at(0).action, VoiceCommandAction::Takeoff);
    QVERIFY(!noAltExpanded.at(0).parameters.contains(VoiceCommandParam::altitude()));
    QCOMPARE(noAltExpanded.at(0).displaySummary, QStringLiteral("Take off"));

    GoalExpander extensible;
    for (const VoiceCommandAction action :
         {VoiceCommandAction::Arm, VoiceCommandAction::Disarm, VoiceCommandAction::Takeoff, VoiceCommandAction::Land,
          VoiceCommandAction::Hold, VoiceCommandAction::ReturnToLaunch, VoiceCommandAction::ChangeAltitude,
          VoiceCommandAction::ChangeHeading, VoiceCommandAction::Move, VoiceCommandAction::Orbit,
          VoiceCommandAction::EmergencyStop, VoiceCommandAction::GotoWaypoint}) {
        QVERIFY(extensible.hasRule(action));
    }

    // Null rule must be ignored.
    extensible.registerRule(VoiceCommandAction::Orbit, {});
    QCOMPARE(extensible.expand(makeIntent(VoiceCommandAction::Orbit), makeState(true, false, false)).size(), 3);

    // Custom rule overrides default rule cleanly.
    extensible.registerRule(
        VoiceCommandAction::Orbit, [](const MissionIntent& intent, VehicleStateSnapshot&, const GoalExpander::Options&,
                                      QList<MissionIntent>& outSequence) {
            outSequence.append(
                makeIntent(VoiceCommandAction::Hold, {}, intent.targetVehicleId, QStringLiteral("Custom rule")));
        });
    const QList<MissionIntent> overridden =
        extensible.expand(makeIntent(VoiceCommandAction::Orbit, {}, 5), makeState(true, false, false));
    QCOMPARE(overridden.size(), 1);
    QCOMPARE(overridden.first().action, VoiceCommandAction::Hold);
    QCOMPARE(overridden.first().targetVehicleId, 5);
    QCOMPARE(overridden.first().displaySummary, QStringLiteral("Custom rule"));
}

UT_REGISTER_TEST(GoalExpanderTest, TestLabel::Unit, TestLabel::Utilities)
