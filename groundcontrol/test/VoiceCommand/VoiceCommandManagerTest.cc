#include "VoiceCommandManagerTest.h"

#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtGui/QKeyEvent>
#include <QtTest/QSignalSpy>
#include <atomic>
#include <functional>

#include "AudioCapture.h"
#include "AudioDeviceManager.h"
#include "Commands/TrackingCommands.h"
#include "ConfirmationQueue.h"
#include "DetectionController.h"
#include "NLU/IntentParserInterface.h"
#include "NLU/NluModelManager.h"
#include "NLU/NluService.h"
#include "PttShortcutHandler.h"
#include "STT/SpeechToTextInterface.h"
#include "STT/SttService.h"
#include "SettingsManager.h"
#include "VoiceCommandManager.h"
#include "VoiceCommandQueueRunner.h"
#include "VoiceCommandSettings.h"

namespace {

class MockSttEngine : public SpeechToTextInterface
{
public:
    bool initialize(const SttConfig& config) override
    {
        if (_onInitStart) {
            _onInitStart();
        }
        if (_initDelayMs > 0) {
            QThread::msleep(static_cast<unsigned long>(_initDelayMs));
        }
        _config = config;
        _loaded = true;
        _lastInitThread = QThread::currentThread();
        _initCount++;
        if (_onInitEnd) {
            _onInitEnd();
        }
        return true;
    }

    void unload() override
    {
        _loaded = false;
        _unloadCount++;
    }

    bool isLoaded() const override { return _loaded; }

    SttConfig config() const override { return _config; }

    SttResult transcribe(const QByteArray& pcm16kMono) override
    {
        Q_UNUSED(pcm16kMono);
        _transcribeCount++;
        return _mockResult;
    }

    QString backendName() const override { return QStringLiteral("mock"); }

    SttEngineType engineType() const override { return SttEngineType::Custom; }

    bool _loaded = false;
    int _initCount = 0;
    int _unloadCount = 0;
    int _transcribeCount = 0;
    int _initDelayMs = 0;
    std::atomic<QThread*> _lastInitThread{nullptr};
    std::function<void()> _onInitStart;
    std::function<void()> _onInitEnd;
    SttConfig _config;
    SttResult _mockResult{true, QStringLiteral("arm the drone"), 0.95f, 10, QString()};
};

class RejectingParser : public IntentParserInterface
{
public:
    IntentParseResult parse(const QString& transcript, const VehicleStateSnapshot&) override
    {
        return {false, transcript, {}, QStringLiteral("Unrecognized command")};
    }
};

class MockIntentParser : public IntentParserInterface
{
public:
    bool initialize(const NluConfig& config) override
    {
        if (_onInitStart) {
            _onInitStart();
        }
        _lastConfig = config;
        _loaded = true;
        _lastInitThread = QThread::currentThread();
        ++_initCount;
        return _initResult;
    }

    void unload() override
    {
        _loaded = false;
        _lastUnloadThread = QThread::currentThread();
        ++_unloadCount;
    }

    bool isLoaded() const override { return _loaded; }

    NluConfig config() const override { return _lastConfig; }

    IntentParseResult parse(const QString& transcript, const VehicleStateSnapshot&) override
    {
        _lastParseThread = QThread::currentThread();
        ++_parseCount;
        if (_parseDelayMs > 0) {
            QThread::msleep(static_cast<unsigned long>(_parseDelayMs));
        }
        IntentParseResult res = _mockResult;
        res.rawTranscript = transcript;
        return res;
    }

    QString backendName() const override { return QStringLiteral("mock-nlu"); }

    NluEngineType engineType() const override { return NluEngineType::Custom; }

    std::atomic<bool> _loaded{true};
    bool _initResult = true;
    int _parseDelayMs = 0;
    std::atomic<int> _initCount{0};
    std::atomic<int> _unloadCount{0};
    std::atomic<int> _parseCount{0};
    std::atomic<QThread*> _lastInitThread{nullptr};
    std::atomic<QThread*> _lastUnloadThread{nullptr};
    std::atomic<QThread*> _lastParseThread{nullptr};
    std::function<void()> _onInitStart;
    NluConfig _lastConfig;
    IntentParseResult _mockResult{true, QString(), {}, QString(), 0.95f, 5};
};

}  // namespace

void VoiceCommandManagerTest::init()
{
    UnitTest::init();
    ignoreLogMessage("qt.multimedia.pipewire.registry", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Failed to connect to pipewire")));
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("PulseAudioService|secure directory")));
    ignoreLogMessage("Utilities.AudioCapture", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Cannot start capture: No valid active microphone\\.")));
    VoiceCommandManager::instance()->init(nullptr);
    VoiceCommandManager::instance()->setPushToTalkKey(QStringLiteral("P"));
    VoiceCommandManager::instance()->setVehicleCheckEnabled(false);
    VoiceCommandManager::instance()->setSttModelCheckEnabled(false);
    VoiceCommandManager::instance()->setSttEngine(nullptr, false);
    VoiceCommandManager::instance()->setIntentParser(nullptr);
    VoiceCommandManager::instance()->setIdleUnloadTimeout(300000);
    VoiceCommandManager::instance()->setKeepModelInMemory(false);
    VoiceCommandManager::instance()->setNluIdleUnloadTimeout(300000);
    VoiceCommandManager::instance()->setKeepNluModelInMemory(false);
    VoiceCommandManager::instance()->resetSession();
}

void VoiceCommandManagerTest::cleanup()
{
    VoiceCommandManager::instance()->stopRecognitionTest();
    if (VoiceCommandManager::instance()->isRecording()) {
        VoiceCommandManager::instance()->stopRecording();
    }
    VoiceCommandManager::instance()->resetSession();
    VoiceCommandManager::instance()->setSttEngine(nullptr, false);
    VoiceCommandManager::instance()->setIntentParser(nullptr);
    VoiceCommandManager::instance()->setIdleUnloadTimeout(300000);
    VoiceCommandManager::instance()->setKeepModelInMemory(false);
    VoiceCommandManager::instance()->setNluIdleUnloadTimeout(300000);
    VoiceCommandManager::instance()->setKeepNluModelInMemory(false);
    if (VoiceCommandManager::instance()->sttModelManager()) {
        VoiceCommandManager::instance()->sttModelManager()->setSearchOverride(QString(), false);
    }
    if (VoiceCommandManager::instance()->nluModelManager()) {
        VoiceCommandManager::instance()->nluModelManager()->setSearchOverride(QString(), false);
    }
    VoiceCommandManager::instance()->init(nullptr);
    VoiceCommandManager::instance()->setSttModelCheckEnabled(false);
    UnitTest::cleanup();
}

void VoiceCommandManagerTest::_testInitialState()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    QVERIFY(manager != nullptr);
    QCOMPARE(manager->isRecording(), false);
    QCOMPARE(manager->pushToTalkKey(), QStringLiteral("P"));
    QCOMPARE(manager->isMicrophoneActive(), AudioDeviceManager::instance()->isMicrophoneActive());
}

void VoiceCommandManagerTest::_testPushToTalkKeyConfiguration()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    QSignalSpy spy(manager, &VoiceCommandManager::pushToTalkKeyChanged);

    manager->setPushToTalkKey(QStringLiteral("V"));
    QCOMPARE(manager->pushToTalkKey(), QStringLiteral("V"));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.first().first().toString(), QStringLiteral("V"));

    // Setting same key should not re-emit
    manager->setPushToTalkKey(QStringLiteral("V"));
    QCOMPARE(spy.count(), 1);

    // Setting empty key should be ignored
    manager->setPushToTalkKey(QStringLiteral(""));
    QCOMPARE(manager->pushToTalkKey(), QStringLiteral("V"));
}

void VoiceCommandManagerTest::_testRecordingLifecycleDelegation()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    AudioCapture* capture = AudioCapture::instance();

    QSignalSpy spyRecordingChanged(manager, &VoiceCommandManager::isRecordingChanged);

    if (manager->isMicrophoneActive()) {
        const bool started = manager->startRecording();
        QVERIFY(started);
        QVERIFY(manager->isRecording());
        QVERIFY(capture->isRecording());

        manager->stopRecording();
        QCOMPARE(manager->isRecording(), false);
        QCOMPARE(capture->isRecording(), false);
    } else {
        // Without active microphone, recording cannot start
        const bool started = manager->startRecording();
        QCOMPARE(started, false);
        QCOMPARE(manager->isRecording(), false);
    }
}

void VoiceCommandManagerTest::_testSignalPropagation()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    manager->setSttEngine(new MockSttEngine(), true);
    QSignalSpy spyRecorded(manager, &VoiceCommandManager::voiceCommandRecorded);

    // Canonical 16kHz Int16 Mono requires >=16000 bytes for >=500ms
    const QByteArray testPcm(16000, '\0');
    QAudioFormat format;
    format.setSampleRate(16000);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);

    manager->_onRecordingFinished(testPcm, format);

    QCOMPARE(spyRecorded.count(), 1);
    QCOMPARE(spyRecorded.first().at(0).toByteArray(), testPcm);
}

void VoiceCommandManagerTest::_testKeyEventFilter()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    manager->setPushToTalkKey(QStringLiteral("P"));

    // Create a key press event for 'P'
    QKeyEvent pressEvent(QEvent::KeyPress, Qt::Key_P, Qt::NoModifier, QStringLiteral("p"));
    const bool handledPress = manager->eventFilter(nullptr, &pressEvent);

    QVERIFY(handledPress);
    QVERIFY(manager->_pttHandler->isKeyPressed());

    // Create a key release event for 'P'
    QKeyEvent releaseEvent(QEvent::KeyRelease, Qt::Key_P, Qt::NoModifier, QStringLiteral("p"));
    const bool handledRelease = manager->eventFilter(nullptr, &releaseEvent);

    QVERIFY(handledRelease);
    QCOMPARE(manager->_pttHandler->isKeyPressed(), false);
}

void VoiceCommandManagerTest::_testAutoRepeatIgnored()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    manager->setPushToTalkKey(QStringLiteral("P"));

    // Auto-repeat press should be ignored
    QKeyEvent autoRepeatPress(QEvent::KeyPress, Qt::Key_P, Qt::NoModifier, QStringLiteral("p"), true);
    const bool handledAutoPress = manager->eventFilter(nullptr, &autoRepeatPress);
    QCOMPARE(handledAutoPress, false);

    // Auto-repeat release should be ignored
    QKeyEvent autoRepeatRelease(QEvent::KeyRelease, Qt::Key_P, Qt::NoModifier, QStringLiteral("p"), true);
    const bool handledAutoRelease = manager->eventFilter(nullptr, &autoRepeatRelease);
    QCOMPARE(handledAutoRelease, false);
}

void VoiceCommandManagerTest::_testVehicleConnectedGating()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    manager->setVehicleCheckEnabled(true);

    // In unit test environment without an active vehicle, vehicle connection must be false
    QCOMPARE(manager->isVehicleConnected(), false);

    // When no vehicle is connected, startRecording must immediately fail
    const bool started = manager->startRecording();
    QCOMPARE(started, false);
    QCOMPARE(manager->isRecording(), false);

    // Keyboard press must also be ignored when no vehicle is connected
    QKeyEvent pressEvent(QEvent::KeyPress, Qt::Key_P, Qt::NoModifier, QStringLiteral("p"));
    const bool handledPress = manager->eventFilter(nullptr, &pressEvent);
    QCOMPARE(handledPress, false);

    // Restore vehicle check disabled for test harness
    manager->setVehicleCheckEnabled(false);
    QCOMPARE(manager->isVehicleConnected(), true);
}

void VoiceCommandManagerTest::_testSttModelAvailableGating()
{
    ignoreLogMessage("VoiceCommand.VoiceCommandManager", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Model for voice recognition is not found")));

    VoiceCommandManager* manager = VoiceCommandManager::instance();
    SttModelManager* modelManager = manager->sttModelManager();
    QVERIFY(modelManager != nullptr);

    QTemporaryDir emptyModelDir;
    QVERIFY(emptyModelDir.isValid());

    manager->setSttModelCheckEnabled(true);
    modelManager->setSearchOverride(emptyModelDir.path(), true);

    // 1. When no model files exist on disk, SttModelManager has 0 models and VoiceCommandManager is not ready
    QCOMPARE(modelManager->isModelAvailable(), false);
    QCOMPARE(manager->isSttModelAvailable(), false);
    QCOMPARE(manager->isReady(), false);
    QVERIFY(modelManager->availableModels().isEmpty());
    QCOMPARE(modelManager->selectedModelIndex(), -1);

    QSignalSpy warningSpy(manager, &VoiceCommandManager::voiceCommandWarning);

    // Calling startRecording (e.g. pressing disabled PTT button) must emit "Model for voice recognition is not found"
    const bool started = manager->startRecording();
    QCOMPARE(started, false);
    QCOMPARE(manager->isRecording(), false);
    QCOMPARE(warningSpy.count(), 1);
    QCOMPARE(warningSpy.first().first().toString(), QStringLiteral("Model for voice recognition is not found"));

    // Pressing PTT shortcut key when no model is found must also emit the warning and not start recording
    QKeyEvent pressEvent(QEvent::KeyPress, Qt::Key_P, Qt::NoModifier, QStringLiteral("p"));
    const bool handledPress = manager->eventFilter(nullptr, &pressEvent);
    QCOMPARE(handledPress, true);
    QCOMPARE(manager->isRecording(), false);
    QCOMPARE(warningSpy.count(), 2);
    QCOMPARE(warningSpy.last().first().toString(), QStringLiteral("Model for voice recognition is not found"));

    // 2. Dropping a valid .bin model into the directory and calling modelManager->refreshModels() makes it ready
    const QString modelFile = QDir(emptyModelDir.path()).filePath(QStringLiteral("ggml-base.en.bin"));
    QFile f(modelFile);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("GGML_MODEL");
    f.close();

    modelManager->refreshModels();
    QCOMPARE(modelManager->isModelAvailable(), true);
    QCOMPARE(manager->isSttModelAvailable(), true);
    QCOMPARE(modelManager->availableModels().size(), 1);
    QCOMPARE(modelManager->selectedModel(), QStringLiteral("ggml-base.en.bin"));
    QCOMPARE(modelManager->selectedModelIndex(), 0);
}

void VoiceCommandManagerTest::_testMinimumDurationValidation()
{
    ignoreLogMessage("VoiceCommand.VoiceCommandManager", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Voice Command is too short to recognize")));

    VoiceCommandManager* manager = VoiceCommandManager::instance();
    manager->setSttEngine(new MockSttEngine(), true);
    QSignalSpy spyWarning(manager, &VoiceCommandManager::voiceCommandWarning);
    QSignalSpy spyRecorded(manager, &VoiceCommandManager::voiceCommandRecorded);

    QAudioFormat format;
    format.setSampleRate(16000);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);

    // 1. Audio shorter than 500ms (<16000 bytes at 16kHz Int16 Mono) must be rejected
    const QByteArray shortPcm(8000, '\0');  // 250ms
    manager->_onRecordingFinished(shortPcm, format);

    QCOMPARE(spyRecorded.count(), 0);
    QCOMPARE(spyWarning.count(), 1);
    QCOMPARE(spyWarning.first().first().toString(), QStringLiteral("Voice Command is too short to recognize"));
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);

    // 2. Audio >= 500ms (>=16000 bytes) must pass through
    const QByteArray validPcm(16000, '\0');  // exactly 500ms
    manager->_onRecordingFinished(validPcm, format);

    QCOMPARE(spyRecorded.count(), 1);
    QCOMPARE(spyWarning.count(), 1);  // no new warning emitted
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Processing);
}

void VoiceCommandManagerTest::_testSessionStateMachine()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
    QCOMPARE(manager->sessionStateString(), QStringLiteral("Idle"));

    QSignalSpy spyState(manager, &VoiceCommandManager::sessionStateChanged);

    if (manager->isMicrophoneActive()) {
        manager->startRecording();
        QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Listening);
        QCOMPARE(manager->sessionStateString(), QStringLiteral("Listening"));
        QVERIFY(spyState.count() >= 1);

        manager->resetSession();
        QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
    }
}

void VoiceCommandManagerTest::_testPreWarmingOnPttPress()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    QTemporaryDir modelDir;
    QVERIFY(modelDir.isValid());
    QFile model(QDir(modelDir.path()).filePath(QStringLiteral("ggml-base.en.bin")));
    QVERIFY(model.open(QIODevice::WriteOnly));
    QVERIFY(model.write("GGML_MODEL") > 0);
    model.close();
    manager->sttModelManager()->setSearchOverride(modelDir.path(), true);

    auto* mockEngine = new MockSttEngine();
    mockEngine->_loaded = false;
    manager->setSttEngine(mockEngine, true);

    QSignalSpy spyLoaded(manager, &VoiceCommandManager::modelLoadedChanged);

    if (manager->isMicrophoneActive()) {
        manager->startRecording();
        QVERIFY(spyLoaded.wait(1000) || manager->isSttModelLoaded());
        manager->stopRecording();
    }
}

void VoiceCommandManagerTest::_testIdleUnloadTimer()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    auto* mockEngine = new MockSttEngine();
    mockEngine->_loaded = true;
    manager->setSttEngine(mockEngine, true);
    QVERIFY(manager->isSttModelLoaded());

    manager->setIdleUnloadTimeout(50);  // 50ms
    manager->setKeepModelInMemory(false);

    QSignalSpy spyLoaded(manager, &VoiceCommandManager::modelLoadedChanged);

    SttResult res;
    res.success = true;
    res.text = QStringLiteral("land");
    manager->_onTranscriptionFinished(res);

    QVERIFY(spyLoaded.wait(1000));
    QCOMPARE(manager->isSttModelLoaded(), false);

    manager->resetSession();
    mockEngine->_loaded = true;
    manager->_onModelInitialized(true);
    QVERIFY(manager->isSttModelLoaded());
    QVERIFY(spyLoaded.wait(1000));
    QCOMPARE(manager->isSttModelLoaded(), false);

    mockEngine->_loaded = true;
    manager->_onModelInitialized(true);
    QAudioFormat format;
    format.setSampleRate(16000);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);
    manager->_onRecordingFinished(QByteArray(8000, '\0'), format);
    QVERIFY(spyLoaded.wait(1000));
    QCOMPARE(manager->isSttModelLoaded(), false);
}

void VoiceCommandManagerTest::_testAsynchronousWorkerTranscription()
{
    ignoreLogMessage("VoiceCommand.VoiceCommandManager", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Voice Command is Failed|STT transcription failed:.*")));

    VoiceCommandManager* manager = VoiceCommandManager::instance();
    auto* mockEngine = new MockSttEngine();
    mockEngine->_mockResult = SttResult{true, QStringLiteral("take off"), 0.98f, 20, QString()};
    manager->setSttEngine(mockEngine, true);

    QSignalSpy spyTranscribed(manager, &VoiceCommandManager::voiceCommandTranscribed);
    QSignalSpy spyConfirmation(manager, &VoiceCommandManager::commandConfirmationRequested);

    QAudioFormat format;
    format.setSampleRate(16000);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);

    const QByteArray validPcm(16000, '\0');  // 500ms
    manager->_onRecordingFinished(validPcm, format);

    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Processing);

    QVERIFY(spyTranscribed.wait(1000));
    QCOMPARE(spyTranscribed.count(), 1);
    QCOMPARE(spyTranscribed.first().at(0).toString(), QStringLiteral("take off"));
    QVERIFY(spyConfirmation.count() == 1 || spyConfirmation.wait(1000));
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Confirming);
    QCOMPARE(spyConfirmation.count(), 1);
    const auto parsed = spyConfirmation.first().first().value<IntentParseResult>();
    QCOMPARE(parsed.intents.size(), 1);
    QCOMPARE(parsed.intents.first().action, VoiceCommandAction::Takeoff);

    // Test failure scenario
    auto* failEngine = new MockSttEngine();
    failEngine->_mockResult = SttResult{false, QString(), 0.0f, 10, QStringLiteral("Inference error")};
    manager->setSttEngine(failEngine, true);

    QSignalSpy spyWarning(manager, &VoiceCommandManager::voiceCommandWarning);
    QSignalSpy spyState(manager, &VoiceCommandManager::sessionStateChanged);
    manager->_onRecordingFinished(validPcm, format);

    QVERIFY(spyWarning.wait(1000));
    QCOMPARE(spyWarning.count(), 1);
    QCOMPARE(spyWarning.first().first().toString(), QStringLiteral("Voice Command is Failed"));
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
    QCOMPARE(spyState.count(), 2);
    QCOMPARE(spyState.at(0).first().value<VoiceCommandManager::SessionState>(),
             VoiceCommandManager::SessionState::Processing);
    QCOMPARE(spyState.at(1).first().value<VoiceCommandManager::SessionState>(),
             VoiceCommandManager::SessionState::Idle);
    QCOMPARE(spyConfirmation.count(), 1);
}

void VoiceCommandManagerTest::_testIntentMappingFailure()
{
    ignoreLogMessage("VoiceCommand.VoiceCommandManager", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Voice intent mapping failed:.*|STT transcription failed:.*")));

    VoiceCommandManager* manager = VoiceCommandManager::instance();
    RejectingParser parser;
    manager->setIntentParser(&parser);
    QSignalSpy warning(manager, &VoiceCommandManager::voiceCommandWarning);
    QSignalSpy confirmation(manager, &VoiceCommandManager::commandConfirmationRequested);
    QSignalSpy states(manager, &VoiceCommandManager::sessionStateChanged);

    manager->_setSessionState(VoiceCommandManager::SessionState::Processing);
    states.clear();
    manager->_onTranscriptionFinished({true, QStringLiteral("unknown command"), 0.9f, 10, {}});
    QVERIFY(warning.count() == 1 || warning.wait(1000));
    QCOMPARE(warning.size(), 1);
    QCOMPARE(warning.first().first().toString(), QStringLiteral("Voice Command is Failed"));
    QCOMPARE(confirmation.size(), 0);
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
    QCOMPARE(states.size(), 1);
    QCOMPARE(states.first().first().value<VoiceCommandManager::SessionState>(),
             VoiceCommandManager::SessionState::Idle);

    manager->setIntentParser(nullptr);
    manager->_setSessionState(VoiceCommandManager::SessionState::Processing);
    states.clear();
    manager->_onTranscriptionFinished({true, QStringLiteral("not a command"), 0.9f, 10, {}});
    QVERIFY(warning.count() == 2 || warning.wait(1000));
    QCOMPARE(warning.size(), 2);
    QCOMPARE(confirmation.size(), 0);
    QCOMPARE(states.size(), 1);
    QCOMPARE(states.first().first().value<VoiceCommandManager::SessionState>(),
             VoiceCommandManager::SessionState::Idle);

    manager->_setSessionState(VoiceCommandManager::SessionState::Processing);
    states.clear();
    manager->_onTranscriptionFinished({true, QStringLiteral("  "), 0.9f, 10, {}});
    QCOMPARE(warning.size(), 3);
    QCOMPARE(confirmation.size(), 0);
    QCOMPARE(states.size(), 1);
    QCOMPARE(states.first().first().value<VoiceCommandManager::SessionState>(),
             VoiceCommandManager::SessionState::Idle);

    // Resetting the injected, non-owning parser restores the built-in matcher.
    manager->_onTranscriptionFinished({true, QStringLiteral("arm"), 0.9f, 10, {}});
    QVERIFY(confirmation.count() == 1 || confirmation.wait(1000));
    QCOMPARE(confirmation.size(), 1);
    QCOMPARE(confirmation.first().first().value<IntentParseResult>().intents.first().action, VoiceCommandAction::Arm);
}

void VoiceCommandManagerTest::_testRecognitionTestTranscription()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    auto* engine = new MockSttEngine();
    engine->_mockResult = {true, QStringLiteral("  this is only a test  "), 0.9f, 10, {}};
    manager->setSttEngine(engine, true);

    QSignalSpy transcribed(manager, &VoiceCommandManager::voiceCommandTranscribed);
    QSignalSpy confirmation(manager, &VoiceCommandManager::commandConfirmationRequested);
    QSignalSpy resultChanged(manager, &VoiceCommandManager::recognitionTestResultChanged);
    QSignalSpy activeChanged(manager, &VoiceCommandManager::recognitionTestActiveChanged);
    QSignalSpy warnings(manager, &VoiceCommandManager::voiceCommandWarning);

    // Simulate a completed settings test; no microphone or vehicle is needed for inference.
    manager->_isRecognitionTestActive = true;
    QCOMPARE(manager->startRecording(), false);
    QAudioFormat format = AudioCapture::canonicalAudioFormat();
    manager->_onRecordingFinished(QByteArray(16000, '\0'), format);

    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Processing);
    QTRY_COMPARE_WITH_TIMEOUT(manager->isRecognitionTestActive(), false, 1000);
    QCOMPARE(activeChanged.count(), 1);
    QCOMPARE(manager->recognitionTestTranscript(), QStringLiteral("this is only a test"));
    QVERIFY(manager->recognitionTestError().isEmpty());
    QVERIFY(manager->recognitionTestIntent().isEmpty());
    QCOMPARE(manager->isRecognitionTestActive(), false);
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
    QCOMPARE(resultChanged.count(), 1);
    QCOMPARE(transcribed.count(), 0);
    QCOMPARE(confirmation.count(), 0);
    QCOMPARE(warnings.count(), 0);

    // Settings recognition test routes through the active selected/injected NLU parser (REQ-CORE-101).
    RejectingParser rejectingParser;
    manager->setIntentParser(&rejectingParser);
    manager->_isRecognitionTestActive = true;
    manager->_onTranscriptionFinished({true, QStringLiteral("arm and then take off to 5 meters"), 0.9f, 10, {}});
    QTRY_COMPARE_WITH_TIMEOUT(manager->isRecognitionTestActive(), false, 1000);
    QCOMPARE(manager->recognitionTestTranscript(), QStringLiteral("arm and then take off to 5 meters"));
    QVERIFY(manager->recognitionTestIntent().isEmpty());
    QCOMPARE(confirmation.count(), 0);
    QCOMPARE(warnings.count(), 0);

    // Clearing the injected parser restores DeterministicMatcher on NluWorker.
    manager->setIntentParser(nullptr);
    manager->_isRecognitionTestActive = true;
    manager->_onTranscriptionFinished({true, QStringLiteral("arm and then take off to 5 meters"), 0.9f, 10, {}});
    QTRY_COMPARE_WITH_TIMEOUT(manager->isRecognitionTestActive(), false, 1000);
    QCOMPARE(manager->recognitionTestTranscript(), QStringLiteral("arm and then take off to 5 meters"));
    QCOMPARE(manager->recognitionTestIntent(), QStringLiteral("Arm → Take off to 5 m"));
    QCOMPARE(resultChanged.count(), 3);
    QCOMPARE(confirmation.count(), 0);
    QCOMPARE(warnings.count(), 0);

    // A partial match must not show a misleading action.
    manager->_isRecognitionTestActive = true;
    manager->_onTranscriptionFinished({true, QStringLiteral("arm and then nonsense"), 0.9f, 10, {}});
    QTRY_COMPARE_WITH_TIMEOUT(manager->isRecognitionTestActive(), false, 1000);
    QCOMPARE(manager->recognitionTestTranscript(), QStringLiteral("arm and then nonsense"));
    QVERIFY(manager->recognitionTestIntent().isEmpty());
    QCOMPARE(confirmation.count(), 0);
    manager->setIntentParser(nullptr);
}

void VoiceCommandManagerTest::_testRecognitionTestErrors()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    QSignalSpy warnings(manager, &VoiceCommandManager::voiceCommandWarning);
    QSignalSpy confirmation(manager, &VoiceCommandManager::commandConfirmationRequested);
    QAudioFormat format = AudioCapture::canonicalAudioFormat();

    manager->_isRecognitionTestActive = true;
    manager->_onTranscriptionFinished({true, QStringLiteral("arm"), 0.9f, 10, {}});
    QTRY_COMPARE_WITH_TIMEOUT(manager->isRecognitionTestActive(), false, 1000);
    QCOMPARE(manager->recognitionTestIntent(), QStringLiteral("Arm"));

    manager->_isRecognitionTestActive = true;
    manager->_onRecordingFinished(QByteArray(8000, '\0'), format);
    QVERIFY(!manager->isRecognitionTestActive());
    QVERIFY(manager->recognitionTestError().contains(QStringLiteral("too short")));
    QVERIFY(manager->recognitionTestIntent().isEmpty());
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
    QCOMPARE(warnings.count(), 0);

    manager->_isRecognitionTestActive = true;
    manager->_onTranscriptionFinished({false, {}, 0.0f, 10, QStringLiteral("Model error")});
    QCOMPARE(manager->recognitionTestError(), QStringLiteral("Speech recognition failed: Model error"));
    QVERIFY(manager->recognitionTestTranscript().isEmpty());
    QVERIFY(manager->recognitionTestIntent().isEmpty());
    QCOMPARE(confirmation.count(), 0);
    QCOMPARE(warnings.count(), 0);

    manager->_isRecognitionTestActive = true;
    manager->_onTranscriptionFinished({true, QStringLiteral("  "), 0.0f, 10, {}});
    QCOMPARE(manager->recognitionTestError(), QStringLiteral("No speech recognized. Try speaking again."));
    QVERIFY(manager->recognitionTestIntent().isEmpty());
    QCOMPARE(confirmation.count(), 0);
    QCOMPARE(warnings.count(), 0);
}

void VoiceCommandManagerTest::_testRecognitionTestRecordingWithoutVehicle()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    manager->setVehicleCheckEnabled(true);
    QCOMPARE(manager->isVehicleConnected(), false);

    if (!manager->isMicrophoneActive()) {
        QCOMPARE(manager->startRecognitionTest(), false);
        return;
    }

    manager->setSttEngine(new MockSttEngine(), true);
    QSignalSpy confirmation(manager, &VoiceCommandManager::commandConfirmationRequested);
    QAudioFormat format = AudioCapture::canonicalAudioFormat();
    QByteArray pcm(16000, '\0');
    QBuffer input(&pcm);
    AudioCapture::instance()->setAudioInputDeviceForTesting(&input, format);

    manager->_isRecognitionTestActive = true;
    manager->_onTranscriptionFinished({true, QStringLiteral("land"), 0.9f, 10, {}});
    QTRY_COMPARE_WITH_TIMEOUT(manager->isRecognitionTestActive(), false, 1000);
    QCOMPARE(manager->recognitionTestIntent(), QStringLiteral("Land"));

    QVERIFY(manager->startRecognitionTest());
    QVERIFY(manager->isRecognitionTestActive());
    QVERIFY(manager->isRecording());
    QVERIFY(manager->recognitionTestIntent().isEmpty());
    manager->stopRecognitionTest();
    QTRY_COMPARE_WITH_TIMEOUT(manager->isRecognitionTestActive(), false, 1000);
    QCOMPARE(manager->recognitionTestTranscript(), QStringLiteral("arm the drone"));
    QCOMPARE(manager->recognitionTestIntent(), QStringLiteral("Arm"));
    QCOMPARE(confirmation.count(), 0);
    AudioCapture::instance()->setAudioInputDeviceForTesting(nullptr);
}

void VoiceCommandManagerTest::_testConfirmationApproveFlow()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    QSignalSpy confirmation(manager, &VoiceCommandManager::commandConfirmationRequested);
    QSignalSpy approved(manager, &VoiceCommandManager::commandApproved);
    QSignalSpy rejected(manager, &VoiceCommandManager::commandRejected);
    QSignalSpy pendingChanged(manager, &VoiceCommandManager::pendingIntentsChanged);

    manager->_onTranscriptionFinished({true, QStringLiteral("takeoff"), 0.95f, 10, {}});

    QVERIFY(confirmation.count() == 1 || confirmation.wait(1000));
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Confirming);
    QVERIFY(manager->hasPendingConfirmation());
    QVERIFY(!manager->pendingIntents().isEmpty());
    QCOMPARE(manager->pendingIntentsVariant().size(), manager->pendingIntents().size());
    QCOMPARE(manager->pendingTranscript(), QStringLiteral("takeoff"));
    QCOMPARE(confirmation.count(), 1);
    QCOMPARE(pendingChanged.count(), 1);

    // Cannot start a new recording while awaiting operator confirmation
    QCOMPARE(manager->startRecording(), false);

    const QList<MissionIntent> expectedIntents = manager->pendingIntents();
    manager->approvePendingCommand();

    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Executing);
    QCOMPARE(manager->startRecording(), false);
    QCOMPARE(manager->startRecognitionTest(), false);
    QVERIFY(!manager->hasPendingConfirmation());
    QVERIFY(manager->pendingIntents().isEmpty());
    QVERIFY(manager->pendingTranscript().isEmpty());
    QCOMPARE(approved.count(), 1);
    QCOMPARE(approved.takeFirst().at(0).value<QList<MissionIntent>>(), expectedIntents);
    QCOMPARE(rejected.count(), 0);
}

void VoiceCommandManagerTest::_testConfirmationRejectFlow()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    QSignalSpy approved(manager, &VoiceCommandManager::commandApproved);
    QSignalSpy rejected(manager, &VoiceCommandManager::commandRejected);

    manager->_onTranscriptionFinished({true, QStringLiteral("land"), 0.92f, 10, {}});

    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Confirming, 1000);
    QVERIFY(manager->hasPendingConfirmation());
    QVERIFY(!manager->pendingIntents().isEmpty());

    manager->rejectPendingCommand();

    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
    QVERIFY(!manager->hasPendingConfirmation());
    QVERIFY(manager->pendingIntents().isEmpty());
    QVERIFY(manager->pendingTranscript().isEmpty());
    QCOMPARE(rejected.count(), 1);
    QCOMPARE(approved.count(), 0);
}

void VoiceCommandManagerTest::_testConfirmationStepToggling()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    QSignalSpy approved(manager, &VoiceCommandManager::commandApproved);

    manager->_onTranscriptionFinished(
        {true, QStringLiteral("arm and then take off to 5 meters and then land"), 0.95f, 10, {}});

    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Confirming, 1000);
    QCOMPARE(manager->pendingIntents().size(), 3);
    QCOMPARE(manager->activePendingIntentCount(), 3);
    QCOMPARE(manager->pendingIntentEnabledVariant(), QVariantList({true, true, true}));

    // Disable all steps -> approve must be ignored and session remains Confirming
    manager->togglePendingIntent(0);
    manager->togglePendingIntent(1);
    manager->togglePendingIntent(2);
    QCOMPARE(manager->activePendingIntentCount(), 0);
    manager->approvePendingCommand();
    QCOMPARE(approved.count(), 0);
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Confirming);

    // Re-enable index 0 (Arm) and index 2 (Land), leaving index 1 (Takeoff) skipped
    manager->togglePendingIntent(0);
    manager->togglePendingIntent(2);
    QCOMPARE(manager->activePendingIntentCount(), 2);
    QCOMPARE(manager->pendingIntentEnabledVariant(), QVariantList({true, false, true}));

    const QList<MissionIntent> allIntents = manager->pendingIntents();
    manager->approvePendingCommand();

    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Executing);
    QCOMPARE(approved.count(), 1);
    const QList<MissionIntent> emitted = approved.takeFirst().at(0).value<QList<MissionIntent>>();
    QCOMPARE(emitted.size(), 2);
    QCOMPARE(emitted.at(0), allIntents.at(0));
    QCOMPARE(emitted.at(1), allIntents.at(2));
}

void VoiceCommandManagerTest::_testApprovedSequenceWithoutVehicleFails()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    QSignalSpy warning(manager, &VoiceCommandManager::voiceCommandWarning);
    manager->_onTranscriptionFinished({true, QStringLiteral("arm"), 0.95f, 10, {}});
    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Confirming, 1000);
    manager->approvePendingCommand();
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Executing);
    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Idle, 1000);
    QCOMPARE(warning.count(), 1);
    QCOMPARE(warning.first().first().toString(), QStringLiteral("Vehicle is not available"));
}

void VoiceCommandManagerTest::_testExecutionStateNotifications()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    QSignalSpy notificationSpy(manager, &VoiceCommandManager::voiceCommandNotification);
    QSignalSpy warningSpy(manager, &VoiceCommandManager::voiceCommandWarning);

    manager->_setSessionState(VoiceCommandManager::SessionState::Executing);
    emit manager->_queueRunner->sequenceFinished();
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
    QCOMPARE(notificationSpy.count(), 1);
    QCOMPARE(notificationSpy.takeFirst().first().toString(), QStringLiteral("Voice command applied"));
    QCOMPARE(warningSpy.count(), 0);

    manager->_setSessionState(VoiceCommandManager::SessionState::Executing);
    emit manager->_queueRunner->sequenceFailed(
        0, QStringLiteral("Pre-condition of the command is not satisfied: Vehicle is not armed"));
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
    QCOMPARE(warningSpy.count(), 1);
    QCOMPARE(warningSpy.takeFirst().first().toString(),
             QStringLiteral("Pre-condition of the command is not satisfied: Vehicle is not armed"));

    manager->_setSessionState(VoiceCommandManager::SessionState::Executing);
    emit manager->_queueRunner->sequenceFailed(1, QStringLiteral("Takeoff command is failed while executing"));
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
    QCOMPARE(warningSpy.count(), 1);
    QCOMPARE(warningSpy.takeFirst().first().toString(), QStringLiteral("Takeoff command is failed while executing"));
}

void VoiceCommandManagerTest::_testExecutionStepTrackingAndClear()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    manager->resetSession();
    manager->clearExecutionSteps();

    QVERIFY(!manager->hasExecutionSteps());
    QVERIFY(manager->executionStepsVariant().isEmpty());
    QVERIFY(!manager->canClearExecutionSteps());
    QVERIFY(!manager->clearExecutionSteps());

    QSignalSpy stepsChanged(manager, &VoiceCommandManager::executionStepsChanged);
    QSignalSpy canClearChanged(manager, &VoiceCommandManager::canClearExecutionStepsChanged);

    // 1. Failed sequence populates pending -> executing -> completed/failed + reason, then allows Clear
    manager->_onTranscriptionFinished(
        {true, QStringLiteral("arm and then take off to 10 meters and then move forward 5 meters"), 0.95f, 10, {}});
    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Confirming, 1000);
    manager->approvePendingCommand();

    QVERIFY(manager->isExecuting());
    QVERIFY(manager->hasExecutionSteps());
    QVERIFY(!manager->canClearExecutionSteps());
    QVERIFY(!manager->clearExecutionSteps());  // Blocked while active command is executing

    QVariantList steps = manager->executionStepsVariant();
    QCOMPARE(steps.size(), 3);
    for (const QVariant& entry : steps) {
        QCOMPARE(entry.toMap().value(QStringLiteral("status")).toInt(),
                 static_cast<int>(VoiceCommandManager::ExecutionStepStatus::StepPending));
    }

    emit manager->_queueRunner->stepStarted(0);
    steps = manager->executionStepsVariant();
    QCOMPARE(steps.at(0).toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandManager::ExecutionStepStatus::StepExecuting));
    QCOMPARE(steps.at(1).toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandManager::ExecutionStepStatus::StepPending));

    emit manager->_queueRunner->stepCompleted(0);
    emit manager->_queueRunner->stepStarted(1);
    const QString reason = QStringLiteral("Pre-condition of the command is not satisfied: Vehicle is not armed");
    emit manager->_queueRunner->sequenceFailed(1, reason);

    QVERIFY(!manager->isExecuting());
    QVERIFY(manager->canClearExecutionSteps());

    steps = manager->executionStepsVariant();
    QCOMPARE(steps.at(0).toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandManager::ExecutionStepStatus::StepCompleted));
    QCOMPARE(steps.at(1).toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandManager::ExecutionStepStatus::StepFailed));
    QCOMPARE(steps.at(1).toMap().value(QStringLiteral("failureReason")).toString(), reason);
    QCOMPARE(steps.at(2).toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandManager::ExecutionStepStatus::StepPending));

    QVERIFY(manager->clearExecutionSteps());
    QVERIFY(!manager->hasExecutionSteps());
    QVERIFY(manager->executionStepsVariant().isEmpty());
    QVERIFY(!manager->canClearExecutionSteps());
    QVERIFY(stepsChanged.count() >= 4);
    QVERIFY(canClearChanged.count() >= 3);

    // 2. Successful sequence marks all steps StepCompleted and allows Clear
    manager->_onTranscriptionFinished({true, QStringLiteral("arm and then take off"), 0.95f, 10, {}});
    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Confirming, 1000);
    manager->approvePendingCommand();
    emit manager->_queueRunner->stepStarted(0);
    emit manager->_queueRunner->stepCompleted(0);
    emit manager->_queueRunner->stepStarted(1);
    emit manager->_queueRunner->stepCompleted(1);
    emit manager->_queueRunner->sequenceFinished();

    QVERIFY(!manager->isExecuting());
    QVERIFY(manager->canClearExecutionSteps());
    steps = manager->executionStepsVariant();
    QCOMPARE(steps.size(), 2);
    QCOMPARE(steps.at(0).toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandManager::ExecutionStepStatus::StepCompleted));
    QCOMPARE(steps.at(1).toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandManager::ExecutionStepStatus::StepCompleted));
    QVERIFY(manager->clearExecutionSteps());

    // 3. Cancellation via resetSession() marks in-flight step failed with cancellation reason and unlocks Clear
    manager->_onTranscriptionFinished({true, QStringLiteral("take off"), 0.95f, 10, {}});
    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Confirming, 1000);
    manager->approvePendingCommand();
    emit manager->_queueRunner->stepStarted(0);
    manager->resetSession();

    QVERIFY(!manager->isExecuting());
    QVERIFY(manager->canClearExecutionSteps());
    steps = manager->executionStepsVariant();
    QCOMPARE(steps.size(), 1);
    QCOMPARE(steps.at(0).toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandManager::ExecutionStepStatus::StepFailed));
    QCOMPARE(steps.at(0).toMap().value(QStringLiteral("failureReason")).toString(),
             QStringLiteral("Execution cancelled"));
    QVERIFY(manager->clearExecutionSteps());

    // Flush any deferred singleShot(0) from approvePendingCommand() to verify stale generations are ignored.
    QCoreApplication::processEvents();
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
    QVERIFY(!manager->hasExecutionSteps());
}

void VoiceCommandManagerTest::_testAsyncIntentParsingRunsOnWorkerThread()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    auto* mockParser = new MockIntentParser();
    mockParser->_mockResult = {
        true,      QString(), {MissionIntent{VoiceCommandAction::Takeoff, {}, -1, QStringLiteral("Take off")}},
        QString(), 0.92f,     4,
    };
    manager->setIntentParser(mockParser, true);

    QSignalSpy confirmationSpy(manager, &VoiceCommandManager::commandConfirmationRequested);
    manager->_onTranscriptionFinished({true, QStringLiteral("take off"), 0.95f, 10, {}});

    QVERIFY(confirmationSpy.count() == 1 || confirmationSpy.wait(1000));
    QCOMPARE(mockParser->_parseCount.load(), 1);
    QVERIFY(mockParser->_lastParseThread.load() != nullptr);
    QVERIFY(mockParser->_lastParseThread.load() != QThread::currentThread());
    QVERIFY(manager->_nluService->workerThread() != manager->_sttService->workerThread());
    QCOMPARE(mockParser->_lastParseThread.load(), manager->_nluService->workerThread());
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Confirming);

    const IntentParseResult emitted = confirmationSpy.first().first().value<IntentParseResult>();
    QCOMPARE(emitted.intents.size(), 1);
    QCOMPARE(emitted.intents.first().action, VoiceCommandAction::Takeoff);

    // Non-owning parser seam works and clearing restores default DeterministicMatcher on worker thread
    manager->resetSession();
    MockIntentParser stackParser;
    stackParser._mockResult = {
        true, QString(), {MissionIntent{VoiceCommandAction::Land, {}, -1, QStringLiteral("Land")}}, QString(), 0.88f, 2,
    };
    manager->setIntentParser(&stackParser, false);
    manager->_onTranscriptionFinished({true, QStringLiteral("custom utterance"), 0.95f, 10, {}});
    QVERIFY(confirmationSpy.count() == 2 || confirmationSpy.wait(1000));
    QCOMPARE(stackParser._parseCount.load(), 1);
    QCOMPARE(stackParser._lastParseThread.load(), manager->_nluService->workerThread());

    manager->resetSession();
    manager->setIntentParser(nullptr);
    manager->_onTranscriptionFinished({true, QStringLiteral("arm"), 0.95f, 10, {}});
    QVERIFY(confirmationSpy.count() == 3 || confirmationSpy.wait(1000));
    QVERIFY(manager->intentParser() != nullptr);
    QCOMPARE(manager->intentParser()->backendName(), QStringLiteral("deterministic"));
}

void VoiceCommandManagerTest::_testNluPreWarmAndIdleUnloadLifecycle()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    const int initialSttTimeout = manager->idleUnloadTimeout();

    auto* mockParser = new MockIntentParser();
    mockParser->_loaded = false;
    mockParser->_mockResult = {
        true, QString(), {MissionIntent{VoiceCommandAction::Land, {}, -1, QStringLiteral("Land")}}, QString(), 0.95f, 3,
    };
    manager->setIntentParser(mockParser, true);
    QCOMPARE(manager->isNluModelLoaded(), false);

    QSignalSpy nluLoadedSpy(manager, &VoiceCommandManager::nluModelLoadedChanged);
    manager->_prewarmNluModel();

    QVERIFY(nluLoadedSpy.wait(1000));
    QCOMPARE(manager->isNluModelLoaded(), true);
    QCOMPARE(mockParser->_initCount.load(), 1);
    QCOMPARE(mockParser->_lastInitThread.load(), manager->_nluService->workerThread());

    // Independent NLU idle unload timer releases memory without modifying STT idle timeout (ADR-0018)
    manager->setNluIdleUnloadTimeout(50);
    manager->setKeepNluModelInMemory(false);
    QCOMPARE(manager->idleUnloadTimeout(), initialSttTimeout);

    nluLoadedSpy.clear();
    manager->_onTranscriptionFinished({true, QStringLiteral("land"), 0.95f, 10, {}});
    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Confirming, 1000);
    QVERIFY(nluLoadedSpy.wait(1000));
    QCOMPARE(manager->isNluModelLoaded(), false);
    QCOMPARE(mockParser->_unloadCount.load(), 1);
    QCOMPARE(mockParser->_lastUnloadThread.load(), manager->_nluService->workerThread());

    // keepNluModelInMemory prevents idle unload after re-initialization
    manager->resetSession();
    manager->setKeepNluModelInMemory(true);
    nluLoadedSpy.clear();
    manager->_prewarmNluModel();
    QVERIFY(nluLoadedSpy.wait(1000));
    QCOMPARE(manager->isNluModelLoaded(), true);
    QTest::qWait(120);
    QCOMPARE(manager->isNluModelLoaded(), true);
}

void VoiceCommandManagerTest::_testStaleParseIgnoredAfterResetSession()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    auto* slowParser = new MockIntentParser();
    slowParser->_parseDelayMs = 80;
    slowParser->_mockResult = {
        true, QString(), {MissionIntent{VoiceCommandAction::Arm, {}, -1, QStringLiteral("Arm")}}, QString(), 0.95f, 80,
    };
    manager->setIntentParser(slowParser, true);

    QSignalSpy confirmationSpy(manager, &VoiceCommandManager::commandConfirmationRequested);
    manager->_setSessionState(VoiceCommandManager::SessionState::Processing);
    manager->_onTranscriptionFinished({true, QStringLiteral("arm"), 0.95f, 10, {}});
    manager->resetSession();

    QTest::qWait(180);
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
    QCOMPARE(confirmationSpy.count(), 0);
    QVERIFY(manager->pendingIntents().isEmpty());
}

void VoiceCommandManagerTest::_testSequentialPreWarmOrdersSttBeforeNlu()
{
    VoiceCommandManager* manager = VoiceCommandManager::instance();
    QTemporaryDir modelDir;
    QVERIFY(modelDir.isValid());
    QFile model(QDir(modelDir.path()).filePath(QStringLiteral("ggml-base.en.bin")));
    QVERIFY(model.open(QIODevice::WriteOnly));
    QVERIFY(model.write("GGML_MODEL") > 0);
    model.close();
    manager->sttModelManager()->setSearchOverride(modelDir.path(), true);

    std::atomic<int> sequence{0};
    std::atomic<int> sttStartSeq{0};
    std::atomic<int> sttEndSeq{0};
    std::atomic<int> nluStartSeq{0};

    auto* mockStt = new MockSttEngine();
    mockStt->_loaded = false;
    mockStt->_initDelayMs = 40;
    mockStt->_onInitStart = [&sequence, &sttStartSeq]() { sttStartSeq = ++sequence; };
    mockStt->_onInitEnd = [&sequence, &sttEndSeq]() { sttEndSeq = ++sequence; };
    manager->setSttEngine(mockStt, true);

    auto* mockNlu = new MockIntentParser();
    mockNlu->_loaded = false;
    mockNlu->_onInitStart = [&sequence, &nluStartSeq]() { nluStartSeq = ++sequence; };
    manager->setIntentParser(mockNlu, true);

    QCOMPARE(manager->isSttModelLoaded(), false);
    QCOMPARE(manager->isNluModelLoaded(), false);

    QSignalSpy sttLoadedSpy(manager, &VoiceCommandManager::modelLoadedChanged);
    QSignalSpy nluLoadedSpy(manager, &VoiceCommandManager::nluModelLoadedChanged);

    manager->_startSequentialPrewarm();

    QTRY_COMPARE_WITH_TIMEOUT(manager->isSttModelLoaded(), true, 1000);
    QTRY_COMPARE_WITH_TIMEOUT(manager->isNluModelLoaded(), true, 1000);
    QVERIFY(sttLoadedSpy.count() >= 1);
    QVERIFY(nluLoadedSpy.count() >= 1);

    QVERIFY(sttStartSeq.load() > 0);
    QVERIFY(sttEndSeq.load() > sttStartSeq.load());
    QVERIFY(nluStartSeq.load() > sttEndSeq.load());

    QVERIFY(mockStt->_lastInitThread.load() != nullptr);
    QVERIFY(mockNlu->_lastInitThread.load() != nullptr);
    QVERIFY(mockStt->_lastInitThread.load() != QThread::currentThread());
    QVERIFY(mockNlu->_lastInitThread.load() != QThread::currentThread());
    QVERIFY(mockStt->_lastInitThread.load() != mockNlu->_lastInitThread.load());
}

void VoiceCommandManagerTest::_testNluSettingsHotSwapAndFallback()
{
    ignoreLogMessage("VoiceCommand.IntentParserFactory", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Requested NLU engine type .*")));

    VoiceCommandManager* manager = VoiceCommandManager::instance();
    VoiceCommandSettings* settings = SettingsManager::instance()->voiceCommandSettings();
    QVERIFY(settings != nullptr);

    const QVariant origModel = settings->nluSelectedModel()->rawValue();
    const QVariant origTimeout = settings->nluIdleUnloadTimeout()->rawValue();
    const QVariant origGpu = settings->nluUseGpu()->rawValue();
    const QVariant origThreshold = settings->nluConfidenceThreshold()->rawValue();

    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    QFile fakeOnnx(QDir(tempRoot.path()).filePath(QStringLiteral("gliner2-base.onnx")));
    QVERIFY(fakeOnnx.open(QIODevice::WriteOnly));
    QVERIFY(fakeOnnx.write("ONNX_DATA") > 0);
    fakeOnnx.close();

    settings->nluSelectedModel()->setRawValue(QStringLiteral("deterministic"));
    settings->nluIdleUnloadTimeout()->setRawValue(300);
    settings->nluUseGpu()->setRawValue(false);
    settings->nluConfidenceThreshold()->setRawValue(0.5);

    manager->initFromSettings(settings);
    manager->nluModelManager()->setSearchOverride(tempRoot.path(), true);
    QCOMPARE(manager->nluModelManager()->availableModels().size(), 2);

    // Selecting an unavailable ML backend hot-swaps and falls back cleanly to DeterministicMatcher
    QSignalSpy statusSpy(manager, &VoiceCommandManager::nluStatusChanged);
    manager->nluModelManager()->setSelectedModel(QStringLiteral("gliner2-base.onnx"));
    QTRY_VERIFY_WITH_TIMEOUT(!manager->nluStatusWarning().isEmpty(), 1000);
    QCOMPARE(manager->activeNluBackend(), QStringLiteral("deterministic"));
    QVERIFY(statusSpy.count() >= 1);

    // Parsing still works seamlessly via fallback
    QSignalSpy confirmationSpy(manager, &VoiceCommandManager::commandConfirmationRequested);
    manager->_setSessionState(VoiceCommandManager::SessionState::Processing);
    manager->_onTranscriptionFinished({true, QStringLiteral("arm"), 0.95f, 10, {}});
    QVERIFY(confirmationSpy.wait(1000));
    QCOMPARE(confirmationSpy.first().first().value<IntentParseResult>().intents.first().action,
             VoiceCommandAction::Arm);

    // Switching back to deterministic clears the fallback warning
    manager->resetSession();
    manager->nluModelManager()->setSelectedModel(QStringLiteral("deterministic"));
    QTRY_VERIFY_WITH_TIMEOUT(manager->nluStatusWarning().isEmpty(), 1000);
    QCOMPARE(manager->activeNluBackend(), QStringLiteral("deterministic"));

    settings->nluSelectedModel()->setRawValue(origModel);
    settings->nluIdleUnloadTimeout()->setRawValue(origTimeout);
    settings->nluUseGpu()->setRawValue(origGpu);
    settings->nluConfidenceThreshold()->setRawValue(origThreshold);
}

void VoiceCommandManagerTest::_testNluConfidenceThresholdRejection()
{
    ignoreLogMessage("VoiceCommand.VoiceCommandManager", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Voice intent mapping failed:.*")));

    VoiceCommandManager* manager = VoiceCommandManager::instance();
    VoiceCommandSettings* settings = SettingsManager::instance()->voiceCommandSettings();
    QVERIFY(settings != nullptr);

    const QVariant origThreshold = settings->nluConfidenceThreshold()->rawValue();
    settings->nluConfidenceThreshold()->setRawValue(0.8);
    manager->initFromSettings(settings);

    auto* lowConfidenceParser = new MockIntentParser();
    lowConfidenceParser->_mockResult = {
        true, QString(), {MissionIntent{VoiceCommandAction::Arm, {}, -1, QStringLiteral("Arm")}}, QString(), 0.4f, 5,
    };
    manager->setIntentParser(lowConfidenceParser, true);

    QSignalSpy warningSpy(manager, &VoiceCommandManager::voiceCommandWarning);
    QSignalSpy confirmationSpy(manager, &VoiceCommandManager::commandConfirmationRequested);

    manager->_setSessionState(VoiceCommandManager::SessionState::Processing);
    manager->_onTranscriptionFinished({true, QStringLiteral("arm"), 0.95f, 10, {}});

    QVERIFY(warningSpy.wait(1000));
    QCOMPARE(warningSpy.first().first().toString(), QStringLiteral("Voice Command is Failed"));
    QCOMPARE(confirmationSpy.count(), 0);
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);

    settings->nluConfidenceThreshold()->setRawValue(origThreshold);
}

void VoiceCommandManagerTest::_testTrackingNeedsDetectionEngine()
{
    VoiceCommandManager* const manager = VoiceCommandManager::instance();
    QSignalSpy confirmation(manager, &VoiceCommandManager::commandConfirmationRequested);
    QSignalSpy warning(manager, &VoiceCommandManager::voiceCommandWarning);

    for (const QString& text :
         {QStringLiteral("follow the person"), QStringLiteral("arm and take off to five meters and start detection")}) {
        manager->_onTranscriptionFinished({true, text, 0.95f, 10, {}});
        if (DetectionController::supported()) {
            QTRY_COMPARE_WITH_TIMEOUT(confirmation.count(), 1, 1000);
            QCOMPARE(warning.count(), 0);
            manager->rejectPendingCommand();
        } else {
            // Nothing of the sequence can be approved.
            QTRY_COMPARE_WITH_TIMEOUT(warning.count(), 1, 1000);
            QCOMPARE(warning.first().first().toString(),
                     QStringLiteral("This version of QGroundControl does not include object detection."));
            QCOMPARE(confirmation.count(), 0);
        }
        QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Idle);
        confirmation.clear();
        warning.clear();
    }

    // Other commands do not need the engine.
    manager->_onTranscriptionFinished({true, QStringLiteral("land"), 0.95f, 10, {}});
    QTRY_COMPARE_WITH_TIMEOUT(confirmation.count(), 1, 1000);
}

void VoiceCommandManagerTest::_testTrackingWarningsFollowEnabledSteps()
{
    if (!DetectionController::supported()) {
        QSKIP("This build rejects the command");
    }
    VoiceCommandManager* const manager = VoiceCommandManager::instance();
    QVERIFY(!manager->pendingStartsTracking());
    manager->_onTranscriptionFinished({true, QStringLiteral("start detection and follow the person"), 0.95f, 10, {}});
    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Confirming, 1000);
    QVERIFY(manager->pendingStartsTracking());
    manager->togglePendingIntent(1);
    QVERIFY(!manager->pendingStartsTracking());
    manager->togglePendingIntent(1);
    QVERIFY(manager->pendingStartsTracking());
    manager->rejectPendingCommand();
    QVERIFY(!manager->pendingStartsTracking());
}

void VoiceCommandManagerTest::_testVehicleCommandStarting_data()
{
    QTest::addColumn<QList<MissionIntent>>("intents");
    QTest::addColumn<bool>("onApproval");

    using Action = VoiceCommandAction;
    const auto intent = [](Action action) { return MissionIntent{action, {}, -1, {}}; };
    for (const Action action : {Action::Arm, Action::Disarm, Action::Takeoff, Action::Land, Action::Hold,
                                Action::ReturnToLaunch, Action::ChangeAltitude, Action::ChangeHeading, Action::Move,
                                Action::Orbit, Action::EmergencyStop, Action::GotoWaypoint}) {
        QTest::newRow(qPrintable(voiceCommandActionName(action))) << QList<MissionIntent>{intent(action)} << true;
    }
    for (const Action action :
         {Action::StartDetection, Action::StopDetection, Action::StartTracking, Action::StopTracking}) {
        QTest::newRow(qPrintable(voiceCommandActionName(action))) << QList<MissionIntent>{intent(action)} << false;
    }
    QTest::newRow("tracking-then-land") << QList<MissionIntent>{intent(Action::StartTracking), intent(Action::Land)}
                                        << true;
    QTest::newRow("only-tracking") << QList<MissionIntent>{intent(Action::StartDetection),
                                                           intent(Action::StartTracking)}
                                   << false;
}

void VoiceCommandManagerTest::_testVehicleCommandStarting()
{
    QFETCH(QList<MissionIntent>, intents);
    QFETCH(bool, onApproval);

    VoiceCommandManager* const manager = VoiceCommandManager::instance();
    QVERIFY(!manager->executingAction());
    manager->_confirmationQueue->setPending(intents, QString());
    manager->_setSessionState(VoiceCommandManager::SessionState::Confirming);
    QVERIFY(!manager->executingAction());

    QSignalSpy starting(manager, &VoiceCommandManager::vehicleCommandStarting);
    manager->approvePendingCommand();
    QCOMPARE(starting.count(), onApproval ? 1 : 0);
    QVERIFY(manager->executingAction() == intents.first().action);

    // Again before every step that needs it
    for (int i = 0; i < intents.size(); ++i) {
        starting.clear();
        emit manager->_queueRunner->stepStarted(i);
        QVERIFY(manager->executingAction() == intents[i].action);
        QCOMPARE(starting.count(), isTrackingAction(intents[i].action) ? 0 : 1);
    }
    manager->resetSession();
    QVERIFY(!manager->executingAction());
}

UT_REGISTER_TEST(VoiceCommandManagerTest, TestLabel::Unit, TestLabel::Utilities)
