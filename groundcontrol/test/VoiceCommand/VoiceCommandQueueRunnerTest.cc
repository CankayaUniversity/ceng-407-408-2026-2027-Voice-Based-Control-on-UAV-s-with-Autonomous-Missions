#include "VoiceCommandQueueRunnerTest.h"

#include <QtCore/QElapsedTimer>
#include <QtTest/QSignalSpy>
#include <functional>
#include <memory>
#include <utility>

#include "Vehicle.h"
#include "VoiceCommandQueueRunner.h"

namespace {

class StubCommand final : public VoiceCommandInterface
{
public:
    using Check = std::function<bool()>;
    using CancelCallback = std::function<void(Vehicle*)>;

    StubCommand(Check pre, Check execute, Check post, Check completed, Check failed = {},
                QString preConditionReason = {}, CancelCallback onCancel = {}, bool hasPost = true)
        : _pre(std::move(pre)),
          _execute(std::move(execute)),
          _post(std::move(post)),
          _completed(std::move(completed)),
          _failed(std::move(failed)),
          _preConditionReason(std::move(preConditionReason)),
          _onCancel(std::move(onCancel)),
          _hasPost(hasPost)
    {}

    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override
    {
        if (!vehicle || !_pre()) {
            if (reason && !_preConditionReason.isEmpty()) {
                *reason = _preConditionReason;
            }
            return false;
        }
        return true;
    }

    bool execute(Vehicle* vehicle) override { return vehicle && _execute(); }

    bool hasPostCondition() const override { return _hasPost; }

    bool checkPostCondition(Vehicle* vehicle) const override { return vehicle && _post(); }

    bool isCompleted(Vehicle* vehicle) const override { return vehicle && _completed(); }

    bool isFailed(Vehicle* vehicle) const override { return vehicle && _failed && _failed(); }

    void cancel(Vehicle* vehicle) override
    {
        if (_onCancel) {
            _onCancel(vehicle);
        }
    }

private:
    Check _pre;
    Check _execute;
    Check _post;
    Check _completed;
    Check _failed;
    QString _preConditionReason;
    CancelCallback _onCancel;
    bool _hasPost;
};

MissionIntent intent(VoiceCommandAction action)
{
    MissionIntent result;
    result.action = action;
    result.displaySummary = QStringLiteral("Test step");
    return result;
}

}  // namespace

void VoiceCommandQueueRunnerTest::init()
{
    VehicleTest::init();
    ignoreLogMessage("ComponentInformation.CompInfoGeneral", QtWarningMsg,
                     QRegularExpression(QStringLiteral(
                         "Failed to open schema resource: :/json/component_metadata/general.schema.json")));
    ignoreLogMessage("ComponentInformation.CompInfoParam", QtWarningMsg,
                     QRegularExpression(QStringLiteral(
                         "Failed to open schema resource: :/json/component_metadata/parameter.schema.json")));
}

void VoiceCommandQueueRunnerTest::_testSequenceValidationBeforeDispatch()
{
    VoiceCommandQueueRunner runner;
    QSignalSpy started(&runner, &VoiceCommandQueueRunner::stepStarted);
    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    auto waypoint = intent(VoiceCommandAction::GotoWaypoint);
    waypoint.targetVehicleId = vehicle()->id();
    waypoint.parameters.insert(VoiceCommandParam::waypointNumber(), 42);
    runner.start({intent(VoiceCommandAction::Arm), intent(VoiceCommandAction::Takeoff), waypoint}, vehicle());
    QCOMPARE(started.count(), 0);
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.takeFirst().first().toInt(), 2);
    QVERIFY(!runner.isRunning());

    runner.start({intent(VoiceCommandAction::Arm), intent(VoiceCommandAction::Orbit), intent(VoiceCommandAction::Hold)},
                 vehicle());
    QCOMPARE(started.count(), 0);
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.first().at(0).toInt(), 1);
    QVERIFY(failed.first().at(1).toString().contains(QStringLiteral("last step")));

    waypoint.parameters.clear();
    runner.start({intent(VoiceCommandAction::Arm), waypoint}, vehicle());
    QCOMPARE(started.count(), 0);
    QCOMPARE(failed.count(), 2);
    QCOMPARE(failed.last().first().toInt(), 1);
}

void VoiceCommandQueueRunnerTest::_testOrderedHandoff()
{
    VoiceCommandQueueRunner runner;
    bool armed = false;
    bool flying = false;
    bool reachedAltitude = false;
    bool moveAccepted = false;
    bool moveCompleted = false;
    QList<VoiceCommandAction> dispatched;
    runner.setCommandBuilder([&](const MissionIntent& step) -> std::unique_ptr<VoiceCommandInterface> {
        switch (step.action) {
            case VoiceCommandAction::Arm:
                return std::make_unique<StubCommand>([&]() { return !armed; },
                                                     [&]() {
                                                         dispatched.append(VoiceCommandAction::Arm);
                                                         armed = true;
                                                         return true;
                                                     },
                                                     [&]() { return armed; }, []() { return true; });
            case VoiceCommandAction::Takeoff:
                return std::make_unique<StubCommand>([&]() { return armed && !flying; },
                                                     [&]() {
                                                         dispatched.append(VoiceCommandAction::Takeoff);
                                                         flying = true;
                                                         return true;
                                                     },
                                                     [&]() { return flying; }, [&]() { return reachedAltitude; });
            case VoiceCommandAction::Move:
                return std::make_unique<StubCommand>([&]() { return armed && flying && reachedAltitude; },
                                                     [&]() {
                                                         dispatched.append(VoiceCommandAction::Move);
                                                         return true;
                                                     },
                                                     [&]() { return moveAccepted; }, [&]() { return moveCompleted; });
            default:
                return nullptr;
        }
    });

    QSignalSpy completed(&runner, &VoiceCommandQueueRunner::stepCompleted);
    QSignalSpy finished(&runner, &VoiceCommandQueueRunner::sequenceFinished);
    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    runner.start(
        {intent(VoiceCommandAction::Arm), intent(VoiceCommandAction::Takeoff), intent(VoiceCommandAction::Move)},
        vehicle());
    QCOMPARE(dispatched, (QList<VoiceCommandAction>{VoiceCommandAction::Arm}));
    QTRY_COMPARE_WITH_TIMEOUT(dispatched.size(), 2, 1000);
    QCOMPARE(completed.count(), 1);
    QCOMPARE(completed.at(0).at(0).toInt(), 0);
    QCOMPARE(dispatched.at(1), VoiceCommandAction::Takeoff);
    QVERIFY(!finished.wait(200));  // Post-condition passed; still climbing.
    QCOMPARE(dispatched.size(), 2);
    QCOMPARE(completed.count(), 1);
    QCOMPARE(finished.count(), 0);

    reachedAltitude = true;
    QTRY_COMPARE_WITH_TIMEOUT(dispatched.size(), 3, 1000);
    QCOMPARE(completed.count(), 2);
    QCOMPARE(completed.at(1).at(0).toInt(), 1);
    QCOMPARE(dispatched.at(2), VoiceCommandAction::Move);
    QVERIFY(!finished.wait(200));  // Neither initiation nor physical movement finished yet.
    QCOMPARE(completed.count(), 2);
    QCOMPARE(finished.count(), 0);
    moveAccepted = true;
    QVERIFY(!finished.wait(200));  // Initiated, but distance is not covered.
    QCOMPARE(completed.count(), 2);
    QCOMPARE(finished.count(), 0);
    moveCompleted = true;
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 1000);
    QCOMPARE(completed.count(), 3);
    QCOMPARE(completed.at(2).at(0).toInt(), 2);
    QCOMPARE(failed.count(), 0);
    QVERIFY(!runner.isRunning());
}

void VoiceCommandQueueRunnerTest::_testNoPostConditionResolvesOnDispatch()
{
    VoiceCommandQueueRunner runner;
    int dispatches = 0;
    runner.setCommandBuilder([&](const MissionIntent&) -> std::unique_ptr<VoiceCommandInterface> {
        return std::make_unique<StubCommand>([]() { return true; },
                                             [&]() {
                                                 ++dispatches;
                                                 return true;
                                             },
                                             []() { return false; }, []() { return false; }, StubCommand::Check{},
                                             QString{}, StubCommand::CancelCallback{}, false);
    });
    QSignalSpy completed(&runner, &VoiceCommandQueueRunner::stepCompleted);
    QSignalSpy finished(&runner, &VoiceCommandQueueRunner::sequenceFinished);
    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    runner.start({intent(VoiceCommandAction::Arm), intent(VoiceCommandAction::Hold)}, vehicle());
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 1000);
    QCOMPARE(dispatches, 2);
    QCOMPARE(completed.count(), 2);
    QCOMPARE(completed.at(0).at(0).toInt(), 0);
    QCOMPARE(completed.at(1).at(0).toInt(), 1);
    QCOMPARE(failed.count(), 0);
    QVERIFY(!runner.isRunning());
}

void VoiceCommandQueueRunnerTest::_testJustInTimePreConditionFailure()
{
    VoiceCommandQueueRunner runner;
    bool armed = false;
    int dispatches = 0;
    runner.setCommandBuilder([&](const MissionIntent& step) -> std::unique_ptr<VoiceCommandInterface> {
        return std::make_unique<StubCommand>(
            [&, action = step.action]() { return action == VoiceCommandAction::Arm ? !armed : false; },
            [&]() {
                ++dispatches;
                armed = true;
                return true;
            },
            [&]() { return armed; }, []() { return true; });
    });
    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    runner.start({intent(VoiceCommandAction::Arm), intent(VoiceCommandAction::Move), intent(VoiceCommandAction::Land)},
                 vehicle());
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 1000);
    QCOMPARE(failed.at(0).at(0).toInt(), 1);
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Pre-condition of the command is not satisfied"));
    QCOMPARE(dispatches, 1);
    QVERIFY(!runner.isRunning());
}

void VoiceCommandQueueRunnerTest::_testPostConditionTimeout()
{
    VoiceCommandQueueRunner runner;
    QElapsedTimer sinceDispatch;
    int dispatches = 0;
    runner.setCommandBuilder([&](const MissionIntent&) -> std::unique_ptr<VoiceCommandInterface> {
        return std::make_unique<StubCommand>([]() { return true; },
                                             [&]() {
                                                 ++dispatches;
                                                 sinceDispatch.start();
                                                 return true;
                                             },
                                             []() { return false; }, []() { return true; });
    });
    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    runner.start({intent(VoiceCommandAction::Arm), intent(VoiceCommandAction::Takeoff)}, vehicle());
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 4000);
    QVERIFY(sinceDispatch.elapsed() >= 3000);
    QCOMPARE(dispatches, 1);
    QCOMPARE(failed.at(0).at(0).toInt(), 0);
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Test step command is failed while executing"));
    QVERIFY(!runner.isRunning());
}

void VoiceCommandQueueRunnerTest::_testCompletionTimeout()
{
    VoiceCommandQueueRunner runner;
    runner.setCompletionTimeout(350);
    int dispatches = 0;
    runner.setCommandBuilder([&](const MissionIntent&) -> std::unique_ptr<VoiceCommandInterface> {
        return std::make_unique<StubCommand>([]() { return true; },
                                             [&]() {
                                                 ++dispatches;
                                                 return true;
                                             },
                                             []() { return true; }, []() { return false; });
    });
    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    runner.start({intent(VoiceCommandAction::Takeoff), intent(VoiceCommandAction::Move)}, vehicle());
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 1500);
    QCOMPARE(failed.at(0).at(0).toInt(), 0);
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Test step command timed out before completion"));
    QCOMPARE(dispatches, 1);
    QVERIFY(!runner.isRunning());
}

void VoiceCommandQueueRunnerTest::_testCompletionTimeoutStartsAfterTransition()
{
    VoiceCommandQueueRunner runner;
    runner.setCompletionTimeout(250);
    bool accepted = false;
    runner.setCommandBuilder([&](const MissionIntent&) -> std::unique_ptr<VoiceCommandInterface> {
        return std::make_unique<StubCommand>([]() { return true; }, []() { return true; }, [&]() { return accepted; },
                                             []() { return false; });
    });
    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    runner.start({intent(VoiceCommandAction::Takeoff)}, vehicle());
    QVERIFY(!failed.wait(400));  // Dispatch must not start the physical-completion timer.
    accepted = true;
    Vehicle* currentVehicle = vehicle();
    emit currentVehicle->mavCommandResult(currentVehicle->id(), currentVehicle->defaultComponentId(),
                                          MAV_CMD_NAV_TAKEOFF, MAV_RESULT_ACCEPTED,
                                          Vehicle::MavCmdResultCommandResultOnly);
    QVERIFY(!failed.wait(100));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 1000);
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Test step command timed out before completion"));
}

void VoiceCommandQueueRunnerTest::_testAsynchronousFailure()
{
    VoiceCommandQueueRunner runner;
    bool commandFailed = false;
    int dispatches = 0;
    runner.setCommandBuilder([&](const MissionIntent&) -> std::unique_ptr<VoiceCommandInterface> {
        return std::make_unique<StubCommand>([]() { return true; },
                                             [&]() {
                                                 ++dispatches;
                                                 return true;
                                             },
                                             []() { return true; }, []() { return false; },
                                             [&]() { return commandFailed; });
    });
    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    runner.start({intent(VoiceCommandAction::Move), intent(VoiceCommandAction::Land)}, vehicle());
    commandFailed = true;
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 1000);
    QCOMPARE(failed.at(0).at(0).toInt(), 0);
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Test step command is failed while executing"));
    QCOMPARE(dispatches, 1);
    QVERIFY(!runner.isRunning());
}

void VoiceCommandQueueRunnerTest::_testCompletedPostConditionStopsWatchdog()
{
    VoiceCommandQueueRunner runner;
    bool accepted = false;
    bool maneuverComplete = false;
    runner.setCommandBuilder([&](const MissionIntent&) -> std::unique_ptr<VoiceCommandInterface> {
        return std::make_unique<StubCommand>([]() { return true; }, []() { return true; }, [&]() { return accepted; },
                                             [&]() { return maneuverComplete; });
    });
    QSignalSpy finished(&runner, &VoiceCommandQueueRunner::sequenceFinished);
    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    runner.start({intent(VoiceCommandAction::Takeoff)}, vehicle());
    accepted = true;
    Vehicle* currentVehicle = vehicle();
    emit currentVehicle->flightModeChanged(QStringLiteral("Takeoff"));
    QVERIFY(!failed.wait(3200));
    QCOMPARE(failed.count(), 0);
    QVERIFY(runner.isRunning());
    maneuverComplete = true;
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 1000);
    QCOMPARE(failed.count(), 0);
}

void VoiceCommandQueueRunnerTest::_testCancelStopsSequence()
{
    VoiceCommandQueueRunner runner;
    int dispatches = 0;
    runner.setCommandBuilder([&](const MissionIntent&) -> std::unique_ptr<VoiceCommandInterface> {
        return std::make_unique<StubCommand>([]() { return true; },
                                             [&]() {
                                                 ++dispatches;
                                                 return true;
                                             },
                                             []() { return true; }, []() { return false; });
    });
    QSignalSpy finished(&runner, &VoiceCommandQueueRunner::sequenceFinished);
    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    runner.start({intent(VoiceCommandAction::Takeoff), intent(VoiceCommandAction::Move)}, vehicle());
    QCOMPARE(dispatches, 1);
    runner.cancel();
    QVERIFY(!finished.wait(200));
    QCOMPARE(finished.count(), 0);
    QCOMPARE(failed.count(), 0);
    QCOMPARE(dispatches, 1);
    QVERIFY(!runner.isRunning());
}

void VoiceCommandQueueRunnerTest::_testPreConditionFailureIncludesReason()
{
    VoiceCommandQueueRunner runner;
    int dispatches = 0;
    runner.setCommandBuilder([&](const MissionIntent& step) -> std::unique_ptr<VoiceCommandInterface> {
        if (step.action == VoiceCommandAction::Takeoff) {
            return std::make_unique<StubCommand>([]() { return false; },
                                                 [&]() {
                                                     ++dispatches;
                                                     return true;
                                                 },
                                                 []() { return true; }, []() { return true; }, StubCommand::Check{},
                                                 QStringLiteral("Vehicle is not armed"));
        }
        return std::make_unique<StubCommand>([]() { return true; },
                                             [&]() {
                                                 ++dispatches;
                                                 return true;
                                             },
                                             []() { return true; }, []() { return true; });
    });

    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    runner.start({intent(VoiceCommandAction::Takeoff), intent(VoiceCommandAction::Move)}, vehicle());
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toInt(), 0);
    QCOMPARE(failed.at(0).at(1).toString(),
             QStringLiteral("Pre-condition of the command is not satisfied: Vehicle is not armed"));
    QCOMPARE(dispatches, 0);
    QVERIFY(!runner.isRunning());
}

void VoiceCommandQueueRunnerTest::_testExecuteFailureAbortsAndFlushesQueue()
{
    VoiceCommandQueueRunner runner;
    int dispatches = 0;
    bool failExecute = true;
    runner.setCommandBuilder([&](const MissionIntent&) -> std::unique_ptr<VoiceCommandInterface> {
        return std::make_unique<StubCommand>([]() { return true; },
                                             [&]() {
                                                 ++dispatches;
                                                 return !failExecute;
                                             },
                                             []() { return true; }, []() { return true; });
    });

    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    QSignalSpy finished(&runner, &VoiceCommandQueueRunner::sequenceFinished);
    MissionIntent first = intent(VoiceCommandAction::Takeoff);
    first.displaySummary = QStringLiteral("Takeoff");
    runner.start({first, intent(VoiceCommandAction::Move)}, vehicle());
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toInt(), 0);
    QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("Takeoff command is failed while executing"));
    QCOMPARE(dispatches, 1);
    QVERIFY(!runner.isRunning());

    // Queue was flushed cleanly, so a subsequent sequence runs from scratch.
    failExecute = false;
    runner.start({intent(VoiceCommandAction::Arm)}, vehicle());
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 1000);
    QCOMPARE(dispatches, 2);
}

void VoiceCommandQueueRunnerTest::_testAbortCancelsActiveCommand()
{
    VoiceCommandQueueRunner runner;
    int dispatches = 0;
    int cancelledCount = 0;
    Vehicle* cancelledVehicle = nullptr;
    bool commandFailed = false;
    runner.setCommandBuilder([&](const MissionIntent&) -> std::unique_ptr<VoiceCommandInterface> {
        return std::make_unique<StubCommand>([]() { return true; },
                                             [&]() {
                                                 ++dispatches;
                                                 return true;
                                             },
                                             []() { return true; }, []() { return false; },
                                             [&]() { return commandFailed; }, QString{},
                                             [&](Vehicle* v) {
                                                 ++cancelledCount;
                                                 cancelledVehicle = v;
                                             });
    });

    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
    runner.start({intent(VoiceCommandAction::Move), intent(VoiceCommandAction::Land)}, vehicle());
    QCOMPARE(dispatches, 1);
    commandFailed = true;
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 1000);
    QCOMPARE(dispatches, 1);
    QCOMPARE(cancelledCount, 1);
    QCOMPARE(cancelledVehicle, vehicle());
    QVERIFY(!runner.isRunning());

    // Explicit runner.cancel() also invokes activeCommand->cancel(vehicle).
    commandFailed = false;
    cancelledVehicle = nullptr;
    runner.start({intent(VoiceCommandAction::Takeoff), intent(VoiceCommandAction::Move)}, vehicle());
    QCOMPARE(dispatches, 2);
    runner.cancel();
    QCOMPARE(cancelledCount, 2);
    QCOMPARE(cancelledVehicle, vehicle());
    QVERIFY(!runner.isRunning());
}

void VoiceCommandQueueRunnerTest::_testNoPostConditionSingleStepAndMixedSequence()
{
    // Single-step sequence with hasPostCondition() == false.
    {
        VoiceCommandQueueRunner runner;
        int dispatches = 0;
        runner.setCommandBuilder([&](const MissionIntent&) -> std::unique_ptr<VoiceCommandInterface> {
            return std::make_unique<StubCommand>([]() { return true; },
                                                 [&]() {
                                                     ++dispatches;
                                                     return true;
                                                 },
                                                 []() { return false; }, []() { return false; }, StubCommand::Check{},
                                                 QString{}, StubCommand::CancelCallback{}, false);
        });

        QSignalSpy started(&runner, &VoiceCommandQueueRunner::stepStarted);
        QSignalSpy completed(&runner, &VoiceCommandQueueRunner::stepCompleted);
        QSignalSpy finished(&runner, &VoiceCommandQueueRunner::sequenceFinished);
        QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
        runner.start({intent(VoiceCommandAction::Hold)}, vehicle());
        QCOMPARE(started.count(), 1);
        QCOMPARE(started.at(0).at(0).toInt(), 0);
        QCOMPARE(completed.count(), 1);
        QCOMPARE(completed.at(0).at(0).toInt(), 0);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(failed.count(), 0);
        QCOMPARE(dispatches, 1);
        QVERIFY(!runner.isRunning());
    }

    // Mixed sequence: post-condition, no-post-condition, post-condition, no-post-condition.
    {
        VoiceCommandQueueRunner runner;
        QList<VoiceCommandAction> dispatched;
        bool takeoffAccepted = false;
        bool takeoffCompleted = false;
        bool moveAccepted = false;
        bool moveCompleted = false;
        runner.setCommandBuilder([&](const MissionIntent& step) -> std::unique_ptr<VoiceCommandInterface> {
            switch (step.action) {
                case VoiceCommandAction::Takeoff:
                    return std::make_unique<StubCommand>([]() { return true; },
                                                         [&]() {
                                                             dispatched.append(VoiceCommandAction::Takeoff);
                                                             return true;
                                                         },
                                                         [&]() { return takeoffAccepted; },
                                                         [&]() { return takeoffCompleted; });
                case VoiceCommandAction::Hold:
                    return std::make_unique<StubCommand>([]() { return true; },
                                                         [&]() {
                                                             dispatched.append(VoiceCommandAction::Hold);
                                                             return true;
                                                         },
                                                         []() { return false; }, []() { return false; },
                                                         StubCommand::Check{}, QString{}, StubCommand::CancelCallback{},
                                                         false);
                case VoiceCommandAction::Move:
                    return std::make_unique<StubCommand>([]() { return true; },
                                                         [&]() {
                                                             dispatched.append(VoiceCommandAction::Move);
                                                             return true;
                                                         },
                                                         [&]() { return moveAccepted; },
                                                         [&]() { return moveCompleted; });
                case VoiceCommandAction::Land:
                    return std::make_unique<StubCommand>([]() { return true; },
                                                         [&]() {
                                                             dispatched.append(VoiceCommandAction::Land);
                                                             return true;
                                                         },
                                                         []() { return false; }, []() { return false; },
                                                         StubCommand::Check{}, QString{}, StubCommand::CancelCallback{},
                                                         false);
                default:
                    return nullptr;
            }
        });

        QSignalSpy completed(&runner, &VoiceCommandQueueRunner::stepCompleted);
        QSignalSpy finished(&runner, &VoiceCommandQueueRunner::sequenceFinished);
        QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
        runner.start({intent(VoiceCommandAction::Takeoff), intent(VoiceCommandAction::Hold),
                      intent(VoiceCommandAction::Move), intent(VoiceCommandAction::Land)},
                     vehicle());

        takeoffAccepted = true;
        takeoffCompleted = true;
        QTRY_COMPARE_WITH_TIMEOUT(dispatched.size(), 3, 1000);
        QCOMPARE(completed.count(), 2);
        QCOMPARE(completed.at(0).at(0).toInt(), 0);
        QCOMPARE(completed.at(1).at(0).toInt(), 1);

        moveAccepted = true;
        moveCompleted = true;
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 1000);
        QCOMPARE(dispatched, (QList<VoiceCommandAction>{VoiceCommandAction::Takeoff, VoiceCommandAction::Hold,
                                                        VoiceCommandAction::Move, VoiceCommandAction::Land}));
        QCOMPARE(completed.count(), 4);
        QCOMPARE(completed.at(2).at(0).toInt(), 2);
        QCOMPARE(completed.at(3).at(0).toInt(), 3);
        QCOMPARE(failed.count(), 0);
        QVERIFY(!runner.isRunning());
    }
}

void VoiceCommandQueueRunnerTest::_testReentrancyOnStepCompletedAndExecute()
{
    // Cancel inside stepCompleted prevents subsequent steps from starting.
    {
        VoiceCommandQueueRunner runner;
        int dispatches = 0;
        runner.setCommandBuilder([&](const MissionIntent&) -> std::unique_ptr<VoiceCommandInterface> {
            return std::make_unique<StubCommand>([]() { return true; },
                                                 [&]() {
                                                     ++dispatches;
                                                     return true;
                                                 },
                                                 []() { return false; }, []() { return false; }, StubCommand::Check{},
                                                 QString{}, StubCommand::CancelCallback{}, false);
        });

        QObject::connect(&runner, &VoiceCommandQueueRunner::stepCompleted, &runner, [&runner](int index) {
            if (index == 0) {
                runner.cancel();
            }
        });

        QSignalSpy finished(&runner, &VoiceCommandQueueRunner::sequenceFinished);
        QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
        runner.start({intent(VoiceCommandAction::Arm), intent(VoiceCommandAction::Hold)}, vehicle());
        QVERIFY(!finished.wait(100));
        QCOMPARE(dispatches, 1);
        QCOMPARE(finished.count(), 0);
        QCOMPARE(failed.count(), 0);
        QVERIFY(!runner.isRunning());
    }

    // Cancel + restart inside stepCompleted runs only the replacement sequence.
    {
        VoiceCommandQueueRunner runner;
        QList<VoiceCommandAction> dispatched;
        bool restarted = false;
        runner.setCommandBuilder([&](const MissionIntent& step) -> std::unique_ptr<VoiceCommandInterface> {
            return std::make_unique<StubCommand>([]() { return true; },
                                                 [&, action = step.action]() {
                                                     dispatched.append(action);
                                                     return true;
                                                 },
                                                 []() { return false; }, []() { return false; }, StubCommand::Check{},
                                                 QString{}, StubCommand::CancelCallback{}, false);
        });

        QObject::connect(&runner, &VoiceCommandQueueRunner::stepCompleted, &runner, [&]() {
            if (!restarted) {
                restarted = true;
                runner.cancel();
                runner.start({intent(VoiceCommandAction::Land)}, vehicle());
            }
        });

        QSignalSpy finished(&runner, &VoiceCommandQueueRunner::sequenceFinished);
        QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
        runner.start({intent(VoiceCommandAction::Arm), intent(VoiceCommandAction::Hold)}, vehicle());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 1000);
        QCOMPARE(dispatched, (QList<VoiceCommandAction>{VoiceCommandAction::Arm, VoiceCommandAction::Land}));
        QCOMPARE(failed.count(), 0);
        QVERIFY(!runner.isRunning());
    }

    // Re-entrant cancel() inside execute() returning false must not crash or emit sequenceFailed.
    {
        VoiceCommandQueueRunner runner;
        runner.setCommandBuilder([&](const MissionIntent&) -> std::unique_ptr<VoiceCommandInterface> {
            return std::make_unique<StubCommand>([]() { return true; },
                                                 [&]() {
                                                     runner.cancel();
                                                     return false;
                                                 },
                                                 []() { return true; }, []() { return true; });
        });

        QSignalSpy finished(&runner, &VoiceCommandQueueRunner::sequenceFinished);
        QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);
        runner.start({intent(VoiceCommandAction::Arm)}, vehicle());
        QCOMPARE(failed.count(), 0);
        QCOMPARE(finished.count(), 0);
        QVERIFY(!runner.isRunning());
    }
}

void VoiceCommandQueueRunnerTest::_testClearDisconnectsTelemetryOnCancelAndFailure()
{
    VoiceCommandQueueRunner runner;
    int seq2PostChecks = 0;
    int seq3PostChecks = 0;
    bool seq2Fail = false;

    runner.setCommandBuilder([&](const MissionIntent& step) -> std::unique_ptr<VoiceCommandInterface> {
        if (step.action == VoiceCommandAction::Arm) {
            return std::make_unique<StubCommand>([]() { return true; }, []() { return true; }, []() { return false; },
                                                 []() { return false; });
        }
        if (step.action == VoiceCommandAction::Takeoff) {
            return std::make_unique<StubCommand>([]() { return true; }, []() { return true; },
                                                 [&]() {
                                                     ++seq2PostChecks;
                                                     return false;
                                                 },
                                                 []() { return false; }, [&]() { return seq2Fail; });
        }
        return std::make_unique<StubCommand>([]() { return true; }, []() { return true; },
                                             [&]() {
                                                 ++seq3PostChecks;
                                                 return false;
                                             },
                                             []() { return false; });
    });

    Vehicle* currentVehicle = vehicle();
    QSignalSpy failed(&runner, &VoiceCommandQueueRunner::sequenceFailed);

    // Sequence 1 cancelled while awaiting post-condition.
    runner.start({intent(VoiceCommandAction::Arm)}, currentVehicle);
    runner.cancel();
    QVERIFY(!runner.isRunning());

    // Sequence 2 should only receive one post-condition check per telemetry signal (no leaked connection from seq 1).
    runner.start({intent(VoiceCommandAction::Takeoff)}, currentVehicle);
    seq2PostChecks = 0;
    emit currentVehicle->flightModeChanged(QStringLiteral("Takeoff"));
    QCOMPARE(seq2PostChecks, 1);

    // Fail sequence 2 via telemetry signal.
    seq2Fail = true;
    emit currentVehicle->flightModeChanged(QStringLiteral("Takeoff"));
    QCOMPARE(failed.count(), 1);
    QVERIFY(!runner.isRunning());

    // Sequence 3 should only receive one post-condition check per telemetry signal (no leaked connection from seq 2).
    runner.start({intent(VoiceCommandAction::Land)}, currentVehicle);
    seq3PostChecks = 0;
    emit currentVehicle->flightModeChanged(QStringLiteral("Land"));
    QCOMPARE(seq3PostChecks, 1);

    runner.cancel();
    QVERIFY(!runner.isRunning());
}

UT_REGISTER_TEST(VoiceCommandQueueRunnerTest, TestLabel::Integration, TestLabel::Vehicle)
