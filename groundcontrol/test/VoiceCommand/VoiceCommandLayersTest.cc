#include "VoiceCommandLayersTest.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QKeyEvent>
#include <QtTest/QSignalSpy>

#include "ConfirmationQueue.h"
#include "Execution/VoiceCommandExecutor.h"
#include "PttShortcutHandler.h"
#include "VoiceCommandQueueRunner.h"

void VoiceCommandLayersTest::_testPttShortcutHandler()
{
    bool allowActivation = false;
    PttShortcutHandler handler([&allowActivation]() { return allowActivation; });

    QSignalSpy keyChangedSpy(&handler, &PttShortcutHandler::pushToTalkKeyChanged);
    QSignalSpy pressedSpy(&handler, &PttShortcutHandler::pttPressed);
    QSignalSpy releasedSpy(&handler, &PttShortcutHandler::pttReleased);

    QCOMPARE(handler.pushToTalkKey(), QStringLiteral("P"));
    handler.setPushToTalkKey(QStringLiteral(" "));
    QCOMPARE(handler.pushToTalkKey(), QStringLiteral("P"));

    handler.setPushToTalkKey(QStringLiteral("V"));
    QCOMPARE(handler.pushToTalkKey(), QStringLiteral("V"));
    QCOMPARE(keyChangedSpy.count(), 1);

    // Gate rejects activation
    QKeyEvent pressV(QEvent::KeyPress, Qt::Key_V, Qt::NoModifier, QStringLiteral("v"));
    QCOMPARE(handler.eventFilter(nullptr, &pressV), false);
    QCOMPARE(handler.isKeyPressed(), false);
    QCOMPARE(pressedSpy.count(), 0);

    // Gate allows activation
    allowActivation = true;
    QCOMPARE(handler.eventFilter(nullptr, &pressV), true);
    QCOMPARE(handler.isKeyPressed(), true);
    QCOMPARE(pressedSpy.count(), 1);

    // Auto-repeat is ignored
    QKeyEvent autoRepeat(QEvent::KeyPress, Qt::Key_V, Qt::NoModifier, QStringLiteral("v"), true);
    QCOMPARE(handler.eventFilter(nullptr, &autoRepeat), false);
    QCOMPARE(pressedSpy.count(), 1);

    // Release clears state and emits pttReleased
    QKeyEvent releaseV(QEvent::KeyRelease, Qt::Key_V, Qt::NoModifier, QStringLiteral("v"));
    QCOMPARE(handler.eventFilter(nullptr, &releaseV), true);
    QCOMPARE(handler.isKeyPressed(), false);
    QCOMPARE(releasedSpy.count(), 1);
}

void VoiceCommandLayersTest::_testConfirmationQueue()
{
    ConfirmationQueue queue;
    QSignalSpy changedSpy(&queue, &ConfirmationQueue::changed);

    QVERIFY(queue.isEmpty());
    queue.clear();
    QCOMPARE(changedSpy.count(), 0);

    const QList<MissionIntent> intents{
        {VoiceCommandAction::Arm, {}, -1, QStringLiteral("Arm")},
        {VoiceCommandAction::Takeoff, {}, -1, QStringLiteral("Take off")},
        {VoiceCommandAction::Land, {}, -1, QStringLiteral("Land")},
    };
    queue.setPending(intents, QStringLiteral("arm takeoff land"));
    QCOMPARE(changedSpy.count(), 1);
    QVERIFY(!queue.isEmpty());
    QCOMPARE(queue.transcript(), QStringLiteral("arm takeoff land"));
    QCOMPARE(queue.intentsVariant().size(), 3);
    QCOMPARE(queue.enabledVariant(), QVariantList({true, true, true}));
    QCOMPARE(queue.activeCount(), 3);

    // Out-of-bounds toggles are ignored
    queue.toggle(-1);
    queue.toggle(3);
    QCOMPARE(changedSpy.count(), 1);

    queue.toggle(1);
    QCOMPARE(changedSpy.count(), 2);
    QCOMPARE(queue.activeCount(), 2);
    QCOMPARE(queue.enabledVariant(), QVariantList({true, false, true}));

    const QList<MissionIntent> approved = queue.approvedIntents();
    QCOMPARE(approved.size(), 2);
    QCOMPARE(approved.at(0).action, VoiceCommandAction::Arm);
    QCOMPARE(approved.at(1).action, VoiceCommandAction::Land);

    queue.clear();
    QCOMPARE(changedSpy.count(), 3);
    QVERIFY(queue.isEmpty());
    QVERIFY(queue.transcript().isEmpty());
}

void VoiceCommandLayersTest::_testVoiceCommandExecutor()
{
    VoiceCommandExecutor executor;
    QSignalSpy stepsSpy(&executor, &VoiceCommandExecutor::stepsChanged);
    QSignalSpy canClearSpy(&executor, &VoiceCommandExecutor::canClearStepsChanged);
    QSignalSpy finishedSpy(&executor, &VoiceCommandExecutor::sequenceFinished);
    QSignalSpy failedSpy(&executor, &VoiceCommandExecutor::sequenceFailed);

    QVERIFY(!executor.hasSteps());
    QVERIFY(!executor.isExecuting());
    QVERIFY(!executor.canClearSteps());
    QVERIFY(!executor.clearSteps());

    // Cancel before deferred singleShot(0) executes prevents stale start and clears executing flag
    executor.execute({
        {VoiceCommandAction::Arm, {}, -1, QStringLiteral("Arm")},
        {VoiceCommandAction::Takeoff, {}, -1, QStringLiteral("Take off")},
    });
    QVERIFY(executor.hasSteps());
    QVERIFY(executor.isExecuting());
    QVERIFY(!executor.canClearSteps());
    QVERIFY(!executor.clearSteps());
    QCOMPARE(stepsSpy.count(), 1);

    emit executor.queueRunner()->stepStarted(0);
    QCOMPARE(executor.stepsVariant().at(0).toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandExecutor::StepStatus::Executing));

    executor.cancel();
    QCoreApplication::processEvents();
    QVERIFY(!executor.isExecuting());
    QVERIFY(executor.canClearSteps());
    QCOMPARE(executor.stepsVariant().at(0).toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandExecutor::StepStatus::Failed));
    QCOMPARE(executor.stepsVariant().at(0).toMap().value(QStringLiteral("failureReason")).toString(),
             QStringLiteral("Execution cancelled"));

    QVERIFY(executor.clearSteps());
    QVERIFY(!executor.hasSteps());
    QVERIFY(!executor.canClearSteps());

    // Successful sequence completion & failure propagation
    executor.execute({{VoiceCommandAction::Hold, {}, -1, QStringLiteral("Hold")}});
    emit executor.queueRunner()->stepStarted(0);
    emit executor.queueRunner()->stepCompleted(0);
    emit executor.queueRunner()->sequenceFinished();
    QCOMPARE(finishedSpy.count(), 1);
    QVERIFY(!executor.isExecuting());
    QCOMPARE(executor.stepsVariant().at(0).toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandExecutor::StepStatus::Completed));

    executor.execute({{VoiceCommandAction::Land, {}, -1, QStringLiteral("Land")}});
    emit executor.queueRunner()->stepStarted(0);
    emit executor.queueRunner()->sequenceFailed(0, QStringLiteral("Land failed"));
    QCOMPARE(failedSpy.count(), 1);
    QCOMPARE(failedSpy.first().first().toString(), QStringLiteral("Land failed"));
    QCOMPARE(executor.stepsVariant().at(0).toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandExecutor::StepStatus::Failed));
    QCOMPARE(executor.stepsVariant().at(0).toMap().value(QStringLiteral("failureReason")).toString(),
             QStringLiteral("Land failed"));
    QVERIFY(canClearSpy.count() >= 4);
}

UT_REGISTER_TEST(VoiceCommandLayersTest, TestLabel::Unit, TestLabel::Utilities)
