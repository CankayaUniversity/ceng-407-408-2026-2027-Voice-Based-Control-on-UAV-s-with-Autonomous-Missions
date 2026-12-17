#include "VoiceCommandLayersTest.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QThread>
#include <QtGui/QKeyEvent>
#include <QtTest/QSignalSpy>
#include <atomic>

#include "ConfirmationQueue.h"
#include "Execution/VoiceCommandExecutor.h"
#include "NLU/NluModelManager.h"
#include "NLU/NluService.h"
#include "PttShortcutHandler.h"
#include "STT/SttModelManager.h"
#include "STT/SttService.h"
#include "VoiceCommandQueueRunner.h"

namespace {

class IsolatedSttEngine : public SpeechToTextInterface
{
public:
    bool initialize(const SttConfig& config) override
    {
        _config = config;
        _loaded = true;
        return true;
    }

    void unload() override
    {
        _loaded = false;
        ++_unloadCount;
    }

    bool isLoaded() const override { return _loaded; }

    SttConfig config() const override { return _config; }

    SttResult transcribe(const QByteArray&) override
    {
        _transcribeThread = QThread::currentThread();
        return {true, QStringLiteral("arm"), 0.95f, 5, QString()};
    }

    QString backendName() const override { return QStringLiteral("isolated-stt"); }

    SttEngineType engineType() const override { return SttEngineType::Custom; }

    std::atomic<bool> _loaded{true};
    std::atomic<int> _unloadCount{0};
    std::atomic<QThread*> _transcribeThread{nullptr};
    SttConfig _config;
};

class IsolatedIntentParser : public IntentParserInterface
{
public:
    bool initialize(const NluConfig& config) override
    {
        _config = config;
        _loaded = true;
        return true;
    }

    void unload() override
    {
        _loaded = false;
        ++_unloadCount;
    }

    bool isLoaded() const override { return _loaded; }

    NluConfig config() const override { return _config; }

    IntentParseResult parse(const QString& transcript, const VehicleStateSnapshot&) override
    {
        _parseThread = QThread::currentThread();
        if (_delayMs > 0) {
            QThread::msleep(static_cast<unsigned long>(_delayMs));
        }
        return {
            true,
            transcript,
            {MissionIntent{VoiceCommandAction::Arm, {}, -1, QStringLiteral("Arm")}},
            QString(),
            0.9f,
            3,
        };
    }

    QString backendName() const override { return QStringLiteral("isolated-nlu"); }

    NluEngineType engineType() const override { return NluEngineType::Custom; }

    std::atomic<bool> _loaded{true};
    std::atomic<int> _unloadCount{0};
    std::atomic<QThread*> _parseThread{nullptr};
    int _delayMs = 0;
    NluConfig _config;
};

}  // namespace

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

void VoiceCommandLayersTest::_testSttServiceWorkerIsolation()
{
    SttModelManager modelManager;
    SttService service(&modelManager, []() { return false; });

    auto* engine = new IsolatedSttEngine();
    service.setEngine(engine, true);
    service.setIdleUnloadTimeout(50);
    service.setKeepModelInMemory(false);

    QSignalSpy transcribedSpy(&service, &SttService::transcriptionFinished);
    QSignalSpy loadedSpy(&service, &SttService::modelLoadedChanged);

    service.transcribe(QByteArray(16000, '\0'));
    QVERIFY(transcribedSpy.wait(1000));
    QCOMPARE(transcribedSpy.first().first().value<SttResult>().text, QStringLiteral("arm"));
    QCOMPARE(engine->_transcribeThread.load(), service.workerThread());
    QVERIFY(engine->_transcribeThread.load() != QThread::currentThread());

    QVERIFY(loadedSpy.wait(1000));
    QCOMPARE(service.isModelLoaded(), false);
    QCOMPARE(engine->_unloadCount.load(), 1);
}

void VoiceCommandLayersTest::_testNluServiceWorkerIsolation()
{
    NluModelManager modelManager;
    NluService service(&modelManager, []() { return false; }, []() { return 0; });

    auto* parser = new IsolatedIntentParser();
    service.setIntentParser(parser, true);
    service.setIdleUnloadTimeout(50);
    service.setKeepModelInMemory(false);

    QSignalSpy parsedSpy(&service, &NluService::parsingFinished);
    QSignalSpy loadedSpy(&service, &NluService::modelLoadedChanged);

    service.parse(QStringLiteral("arm"), VehicleStateSnapshot{});
    QVERIFY(parsedSpy.wait(1000));
    QCOMPARE(parsedSpy.first().first().value<IntentParseResult>().success, true);
    QCOMPARE(parser->_parseThread.load(), service.workerThread());
    QVERIFY(parser->_parseThread.load() != QThread::currentThread());

    // Cancelled parse does not emit parsingFinished
    parsedSpy.clear();
    parser->_delayMs = 50;
    service.parse(QStringLiteral("arm"), VehicleStateSnapshot{});
    service.cancelInFlightParse();
    QTest::qWait(100);
    QCOMPARE(parsedSpy.count(), 0);

    // Idle unload releases NLU parser on worker thread
    QTRY_COMPARE_WITH_TIMEOUT(service.isModelLoaded(), false, 1000);
    QCOMPARE(parser->_unloadCount.load(), 1);
    QVERIFY(loadedSpy.count() >= 1);
}

UT_REGISTER_TEST(VoiceCommandLayersTest, TestLabel::Unit, TestLabel::Utilities)
