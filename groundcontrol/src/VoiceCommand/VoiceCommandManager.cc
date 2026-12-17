#include "VoiceCommandManager.h"

#include <QtCore/QMetaObject>

#include "AudioCapture.h"
#include "AudioDeviceManager.h"
#include "Execution/VoiceCommandExecutor.h"
#include "Fact.h"
#include "MultiVehicleManager.h"
#include "NLU/NluModelResolver.h"
#include "PttShortcutHandler.h"
#include "QGCLoggingCategory.h"
#include "STT/SttEngineFactory.h"
#include "Vehicle.h"
#include "VoiceCommandQueueRunner.h"
#include "VoiceCommandWorker.h"

QGC_LOGGING_CATEGORY(VoiceCommandManagerLog, "VoiceCommand.VoiceCommandManager")

Q_APPLICATION_STATIC(VoiceCommandManager, _voiceCommandManager);

VoiceCommandManager::VoiceCommandManager(AudioCapture* capture, AudioDeviceManager* deviceManager,
                                         SttModelManager* modelManager, QObject* parent)
    : QObject(parent),
      _audioCapture(capture ? capture : AudioCapture::instance()),
      _deviceManager(deviceManager ? deviceManager : AudioDeviceManager::instance()),
      _modelManager(modelManager ? modelManager : SttModelManager::instance()),
      _confirmationQueue(new ConfirmationQueue(this)),
      _executor(new VoiceCommandExecutor(this)),
      _idleUnloadTimer(new QTimer(this)),
      _nluIdleUnloadTimer(new QTimer(this)),
      _queueRunner(_executor->queueRunner())
{
    qRegisterMetaType<SttConfig>("SttConfig");
    qRegisterMetaType<SttResult>("SttResult");
    qRegisterMetaType<NluConfig>("NluConfig");
    qRegisterMetaType<VehicleStateSnapshot>("VehicleStateSnapshot");
    qRegisterMetaType<IntentParseResult>("IntentParseResult");
    qRegisterMetaType<VoiceCommandManager::SessionState>("VoiceCommandManager::SessionState");

    _pttHandler = new PttShortcutHandler([this]() { return isVehicleConnected(); }, this);
    (void) connect(_pttHandler, &PttShortcutHandler::pushToTalkKeyChanged, this,
                   &VoiceCommandManager::pushToTalkKeyChanged);
    (void) connect(_pttHandler, &PttShortcutHandler::pttPressed, this, [this]() { (void) startRecording(); });
    (void) connect(_pttHandler, &PttShortcutHandler::pttReleased, this, [this]() {
        if (!_isRecognitionTestActive) {
            stopRecording();
        }
    });

    (void) connect(_confirmationQueue, &ConfirmationQueue::changed, this, &VoiceCommandManager::pendingIntentsChanged);

    (void) connect(_executor, &VoiceCommandExecutor::stepsChanged, this, &VoiceCommandManager::executionStepsChanged);
    (void) connect(_executor, &VoiceCommandExecutor::canClearStepsChanged, this,
                   &VoiceCommandManager::canClearExecutionStepsChanged);
    (void) connect(_executor, &VoiceCommandExecutor::sequenceFinished, this, [this]() {
        _setSessionState(SessionState::Idle);
        emit canClearExecutionStepsChanged();
        emit voiceCommandNotification(tr("Voice command applied"));
    });
    (void) connect(_executor, &VoiceCommandExecutor::sequenceFailed, this, [this](const QString& message) {
        _setSessionState(SessionState::Idle);
        emit canClearExecutionStepsChanged();
        emit voiceCommandWarning(message);
    });

    _worker = new VoiceCommandWorker();
    _worker->moveToThread(&_workerThread);

    // VoiceCommand Worker
    (void) connect(&_workerThread, &QThread::finished, _worker, &QObject::deleteLater);
    (void) connect(this, &VoiceCommandManager::_requestInitializeModel, _worker, &VoiceCommandWorker::initializeModel);
    (void) connect(this, &VoiceCommandManager::_requestUnloadModel, _worker, &VoiceCommandWorker::unloadModel);
    (void) connect(this, &VoiceCommandManager::_requestTranscribeAudio, _worker, &VoiceCommandWorker::transcribeAudio);
    (void) connect(this, &VoiceCommandManager::_requestInitializeNluModel, _worker,
                   &VoiceCommandWorker::initializeNluModel);
    (void) connect(this, &VoiceCommandManager::_requestUnloadNluModel, _worker, &VoiceCommandWorker::unloadNluModel);
    (void) connect(this, &VoiceCommandManager::_requestParseIntent, _worker, &VoiceCommandWorker::parseIntent);
    (void) connect(_worker, &VoiceCommandWorker::modelInitialized, this, &VoiceCommandManager::_onModelInitialized);
    (void) connect(_worker, &VoiceCommandWorker::modelUnloaded, this, &VoiceCommandManager::_onModelUnloaded);
    (void) connect(_worker, &VoiceCommandWorker::transcriptionFinished, this,
                   &VoiceCommandManager::_onTranscriptionFinished);
    (void) connect(_worker, &VoiceCommandWorker::nluModelInitialized, this,
                   &VoiceCommandManager::_onNluModelInitialized);
    (void) connect(_worker, &VoiceCommandWorker::nluModelUnloaded, this, &VoiceCommandManager::_onNluModelUnloaded);
    (void) connect(_worker, &VoiceCommandWorker::intentParsingFinished, this,
                   &VoiceCommandManager::_onIntentParsingFinished);

    _workerThread.setObjectName(QStringLiteral("VoiceCommandWorkerThread"));
    _workerThread.start();

    _idleUnloadTimer->setSingleShot(true);
    (void) connect(_idleUnloadTimer, &QTimer::timeout, this, &VoiceCommandManager::_onIdleTimeout);

    _nluIdleUnloadTimer->setSingleShot(true);
    (void) connect(_nluIdleUnloadTimer, &QTimer::timeout, this, &VoiceCommandManager::_onNluIdleTimeout);

    // Audio Capture
    if (_audioCapture) {
        (void) connect(_audioCapture, &AudioCapture::recordingFinished, this,
                       &VoiceCommandManager::_onRecordingFinished);
        (void) connect(_audioCapture, &AudioCapture::recordingSafetyLimitReached, this,
                       &VoiceCommandManager::_onRecordingSafetyLimitReached);
        (void) connect(_audioCapture, &AudioCapture::captureStateChanged, this,
                       &VoiceCommandManager::_onCaptureStateChanged);
    }

    // Device Manager
    if (_deviceManager) {
        (void) connect(_deviceManager, &AudioDeviceManager::isMicrophoneActiveChanged, this,
                       &VoiceCommandManager::_onMicrophoneActiveChanged);
    }

    // Stt Model Manager
    if (_modelManager) {
        (void) connect(_modelManager, &SttModelManager::isModelAvailableChanged, this,
                       &VoiceCommandManager::_onSttModelAvailableChanged);

        (void) connect(_modelManager, &SttModelManager::selectedModelChanged, this,
                       &VoiceCommandManager::_onSttFactValueChanged);
    }

    // Multi Vehicle Manager
    if (MultiVehicleManager::instance()) {
        (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged, this, [this]() {
            emit vehicleConnectedChanged(isVehicleConnected());
            emit readyChanged(isReady());
        });
    }
}

VoiceCommandManager::~VoiceCommandManager()
{
    if (_idleUnloadTimer) {
        _idleUnloadTimer->stop();
    }
    if (_nluIdleUnloadTimer) {
        _nluIdleUnloadTimer->stop();
    }

    _workerThread.quit();
    _workerThread.wait();
}

VoiceCommandManager* VoiceCommandManager::instance()
{
    return _voiceCommandManager();
}

void VoiceCommandManager::init(Fact* pushToTalkKeyFact, Fact* sttSelectedModelFact, Fact* sttLanguageFact,
                               Fact* sttUseGpuFact, Fact* sttIdleUnloadTimeoutFact)
{
    if (_sttLanguageFact) {
        disconnect(_sttLanguageFact, &Fact::rawValueChanged, this, &VoiceCommandManager::_onSttFactValueChanged);
    }
    if (_sttUseGpuFact) {
        disconnect(_sttUseGpuFact, &Fact::rawValueChanged, this, &VoiceCommandManager::_onSttFactValueChanged);
    }
    if (_sttIdleUnloadTimeoutFact) {
        disconnect(_sttIdleUnloadTimeoutFact, &Fact::rawValueChanged, this,
                   &VoiceCommandManager::_onSttFactValueChanged);
    }

    _sttLanguageFact = sttLanguageFact;
    _sttUseGpuFact = sttUseGpuFact;
    _sttIdleUnloadTimeoutFact = sttIdleUnloadTimeoutFact;

    if (_sttLanguageFact) {
        (void) connect(_sttLanguageFact, &Fact::rawValueChanged, this, &VoiceCommandManager::_onSttFactValueChanged);
    }

    if (_sttUseGpuFact) {
        (void) connect(_sttUseGpuFact, &Fact::rawValueChanged, this, &VoiceCommandManager::_onSttFactValueChanged);
    }

    if (_sttIdleUnloadTimeoutFact) {
        _idleUnloadTimeoutMs = _sttIdleUnloadTimeoutFact->rawValue().toInt() * 1000;
        _keepModelInMemory = (_idleUnloadTimeoutMs == 0);
        (void) connect(_sttIdleUnloadTimeoutFact, &Fact::rawValueChanged, this,
                       &VoiceCommandManager::_onSttFactValueChanged);
    }

    if (_modelManager) {
        _modelManager->init(sttSelectedModelFact);
    }

    _pttHandler->init(pushToTalkKeyFact);

    emit microphoneActiveChanged(isMicrophoneActive());
    emit readyChanged(isReady());
}

SttConfig VoiceCommandManager::_currentResolvedConfig() const
{
    if (!_modelManager) {
        return SttConfig();
    }
    const int langIdx = _sttLanguageFact ? _sttLanguageFact->rawValue().toInt() : 0;
    const bool useGpu = _sttUseGpuFact ? _sttUseGpuFact->rawValue().toBool() : false;
    return _modelManager->currentResolvedConfig(langIdx, useGpu);
}

NluConfig VoiceCommandManager::_currentResolvedNluConfig() const
{
    const int langIdx = _sttLanguageFact ? _sttLanguageFact->rawValue().toInt() : 0;
    return NluModelResolver::resolveConfig(langIdx, QString(), false);
}

VehicleStateSnapshot VoiceCommandManager::_vehicleStateSnapshot() const
{
    VehicleStateSnapshot snapshot;

    MultiVehicleManager* mvm = MultiVehicleManager::instance();
    Vehicle* vehicle = mvm ? mvm->activeVehicle() : nullptr;
    if (!vehicle) {
        return snapshot;
    }

    snapshot.isConnected = true;
    snapshot.isArmed = vehicle->armed();
    snapshot.isFlying = vehicle->flying();
    snapshot.flightMode = vehicle->flightMode();
    snapshot.vehicleId = vehicle->id();
    snapshot.currentAltitudeM = vehicle->altitudeRelative()->rawValue().toDouble();
    return snapshot;
}

void VoiceCommandManager::_onSttFactValueChanged()
{
    if (_sttIdleUnloadTimeoutFact) {
        _idleUnloadTimeoutMs = _sttIdleUnloadTimeoutFact->rawValue().toInt() * 1000;
        setKeepModelInMemory(_idleUnloadTimeoutMs == 0);
    }

    if (_isModelLoaded && _modelManager && _modelManager->isModelAvailable()) {
        const SttConfig cfg = _currentResolvedConfig();

        qCDebug(VoiceCommandManagerLog) << "STT settings updated, re-initializing loaded model:" << "Model:"
                                        << cfg.modelPath << "Language:" << cfg.language << "Use GPU:" << cfg.useGpu;

        emit _requestInitializeModel(cfg);
    }
}

QString VoiceCommandManager::sessionStateString() const
{
    switch (_sessionState) {
        case SessionState::Idle:
            return QStringLiteral("Idle");

        case SessionState::Listening:
            return QStringLiteral("Listening");

        case SessionState::Processing:
            return QStringLiteral("Processing");

        case SessionState::Confirming:
            return QStringLiteral("Confirming");

        case SessionState::Executing:
            return QStringLiteral("Executing");
    }
    return QStringLiteral("Idle");
}

void VoiceCommandManager::_setSessionState(SessionState newState)
{
    if (_sessionState != newState) {
        _sessionState = newState;
        emit sessionStateChanged(_sessionState);
        emit canClearExecutionStepsChanged();
        qCDebug(VoiceCommandManagerLog) << "Session state changed to:" << sessionStateString();
    }
}

void VoiceCommandManager::resetSession()
{
    ++_parseGeneration;
    _inFlightParseGeneration = 0;
    _executor->cancel();

    if (isRecording()) {
        stopRecording();
    }

    _confirmationQueue->clear();
    _setSessionState(SessionState::Idle);
    emit canClearExecutionStepsChanged();
}

QVariantList VoiceCommandManager::pendingIntentsVariant() const
{
    return _confirmationQueue->intentsVariant();
}

QVariantList VoiceCommandManager::pendingIntentEnabledVariant() const
{
    return _confirmationQueue->enabledVariant();
}

int VoiceCommandManager::activePendingIntentCount() const
{
    return _confirmationQueue->activeCount();
}

void VoiceCommandManager::togglePendingIntent(int index)
{
    if (_sessionState != SessionState::Confirming) {
        return;
    }

    _confirmationQueue->toggle(index);
}

void VoiceCommandManager::approvePendingCommand()
{
    if (_sessionState != SessionState::Confirming || _confirmationQueue->isEmpty()) {
        return;
    }

    const QList<MissionIntent> approved = _confirmationQueue->approvedIntents();
    if (approved.isEmpty()) {
        qCDebug(VoiceCommandManagerLog) << "Approval ignored: no active voice command steps selected";
        return;
    }

    qCDebug(VoiceCommandManagerLog) << "Operator approved" << approved.size() << "of"
                                    << _confirmationQueue->intents().size() << "voice command step(s)";

    _confirmationQueue->clear();
    _setSessionState(SessionState::Executing);
    _executor->execute(approved);
    emit canClearExecutionStepsChanged();

    emit commandApproved(approved);
}

QVariantList VoiceCommandManager::executionStepsVariant() const
{
    return _executor->stepsVariant();
}

bool VoiceCommandManager::hasExecutionSteps() const
{
    return _executor->hasSteps();
}

bool VoiceCommandManager::isExecuting() const
{
    return _sessionState == SessionState::Executing || _executor->isExecuting();
}

bool VoiceCommandManager::canClearExecutionSteps() const
{
    return _executor->canClearSteps(_sessionState == SessionState::Executing);
}

bool VoiceCommandManager::clearExecutionSteps()
{
    return _executor->clearSteps(_sessionState == SessionState::Executing);
}

void VoiceCommandManager::rejectPendingCommand()
{
    if (_sessionState != SessionState::Confirming && _confirmationQueue->isEmpty()) {
        return;
    }

    qCDebug(VoiceCommandManagerLog) << "Operator rejected pending voice command sequence";

    _confirmationQueue->clear();
    _setSessionState(SessionState::Idle);

    emit commandRejected();
}

bool VoiceCommandManager::isRecording() const
{
    return _audioCapture ? _audioCapture->isRecording() : false;
}

QString VoiceCommandManager::pushToTalkKey() const
{
    return _pttHandler->pushToTalkKey();
}

void VoiceCommandManager::setPushToTalkKey(const QString& key)
{
    _pttHandler->setPushToTalkKey(key);
}

bool VoiceCommandManager::isMicrophoneActive() const
{
    return _deviceManager ? _deviceManager->isMicrophoneActive() : false;
}

bool VoiceCommandManager::isVehicleConnected() const
{
    if (!_vehicleCheckEnabled) {
        return true;
    }

    MultiVehicleManager* mvm = MultiVehicleManager::instance();
    return mvm ? (mvm->activeVehicle() != nullptr) : false;
}

void VoiceCommandManager::setVehicleCheckEnabled(bool enabled)
{
    if (_vehicleCheckEnabled != enabled) {
        _vehicleCheckEnabled = enabled;

        emit vehicleConnectedChanged(isVehicleConnected());
        emit readyChanged(isReady());
    }
}

bool VoiceCommandManager::isSttModelAvailable() const
{
    if (!_sttModelCheckEnabled) {
        return true;
    }

    return _modelManager ? _modelManager->isModelAvailable() : false;
}

bool VoiceCommandManager::isReady() const
{
    return isMicrophoneActive() && isVehicleConnected() && isSttModelAvailable();
}

void VoiceCommandManager::setSttModelCheckEnabled(bool enabled)
{
    if (_sttModelCheckEnabled != enabled) {
        _sttModelCheckEnabled = enabled;

        emit sttModelAvailableChanged(isSttModelAvailable());
        emit readyChanged(isReady());
    }
}

bool VoiceCommandManager::isSttModelLoaded() const
{
    return _isModelLoaded;
}

bool VoiceCommandManager::isNluModelLoaded() const
{
    return _isNluModelLoaded;
}

void VoiceCommandManager::setSttEngine(SpeechToTextInterface* engine, bool takeOwnership)
{
    if (_worker) {
        if (_workerThread.isRunning()) {
            QMetaObject::invokeMethod(
                _worker, [worker = _worker, engine, takeOwnership]() { worker->setEngine(engine, takeOwnership); },
                Qt::BlockingQueuedConnection);
        } else {
            _worker->setEngine(engine, takeOwnership);
        }
    }

    _isModelLoaded = (engine && engine->isLoaded());
    emit modelLoadedChanged(_isModelLoaded);
}

SpeechToTextInterface* VoiceCommandManager::sttEngine() const
{
    return _worker ? _worker->engine() : nullptr;
}

void VoiceCommandManager::setIntentParser(IntentParserInterface* parser, bool takeOwnership)
{
    if (_worker) {
        if (_workerThread.isRunning()) {
            QMetaObject::invokeMethod(
                _worker, [worker = _worker, parser, takeOwnership]() { worker->setIntentParser(parser, takeOwnership); },
                Qt::BlockingQueuedConnection);
        } else {
            _worker->setIntentParser(parser, takeOwnership);
        }
    }

    const bool loaded = (parser && parser->isLoaded());
    if (_isNluModelLoaded != loaded) {
        _isNluModelLoaded = loaded;
        emit nluModelLoadedChanged(_isNluModelLoaded);
    }
}

IntentParserInterface* VoiceCommandManager::intentParser() const
{
    return _worker ? _worker->intentParser() : nullptr;
}

void VoiceCommandManager::setIdleUnloadTimeout(int timeoutMs)
{
    _idleUnloadTimeoutMs = timeoutMs;
}

void VoiceCommandManager::setKeepModelInMemory(bool keepInMemory)
{
    _keepModelInMemory = keepInMemory;

    if (_keepModelInMemory && _idleUnloadTimer) {
        _idleUnloadTimer->stop();

    } else if (_isModelLoaded && _sessionState != SessionState::Listening &&
               _sessionState != SessionState::Processing && _idleUnloadTimeoutMs > 0) {
        _idleUnloadTimer->start(_idleUnloadTimeoutMs);
    }
}

void VoiceCommandManager::setNluIdleUnloadTimeout(int timeoutMs)
{
    _nluIdleUnloadTimeoutMs = timeoutMs;
}

void VoiceCommandManager::setKeepNluModelInMemory(bool keepInMemory)
{
    _keepNluModelInMemory = keepInMemory;

    if (_keepNluModelInMemory && _nluIdleUnloadTimer) {
        _nluIdleUnloadTimer->stop();
    } else if (_isNluModelLoaded && _sessionState != SessionState::Listening &&
               _sessionState != SessionState::Processing && _nluIdleUnloadTimeoutMs > 0) {
        _nluIdleUnloadTimer->start(_nluIdleUnloadTimeoutMs);
    }
}

bool VoiceCommandManager::startRecording()
{
    if (_isRecognitionTestActive || _sessionState == SessionState::Confirming ||
        _sessionState == SessionState::Executing) {
        return false;
    }

    if (!_audioCapture) {
        qCWarning(VoiceCommandManagerLog) << "Cannot start recording: AudioCapture unavailable";
        return false;
    }

    if (!isVehicleConnected()) {
        qCDebug(VoiceCommandManagerLog) << "Cannot start recording: No active vehicle connected";
        return false;
    }

    if (!isSttModelAvailable()) {
        const QString msg = tr("Model for voice recognition is not found");
        qCWarning(VoiceCommandManagerLog) << msg;

        emit voiceCommandWarning(msg);

        return false;
    }

    if (!isMicrophoneActive()) {
        qCDebug(VoiceCommandManagerLog) << "Cannot start recording: Microphone is not active";
        return false;
    }

    if (isRecording()) {
        return true;
    }

    qCDebug(VoiceCommandManagerLog) << "Starting Push-to-Talk voice recording...";

    const bool started = _audioCapture->startRecording();
    if (started) {
        _idleUnloadTimer->stop();
        _nluIdleUnloadTimer->stop();
        _setSessionState(SessionState::Listening);

        _prewarmModel();
        _prewarmNluModel();
    }
    return started;
}

void VoiceCommandManager::stopRecording()
{
    if (!_audioCapture || !isRecording()) {
        return;
    }

    qCDebug(VoiceCommandManagerLog) << "Stopping Push-to-Talk voice recording...";
    (void) _audioCapture->stopRecording();
}

void VoiceCommandManager::_prewarmModel()
{
    if (!_isModelLoaded && _modelManager && _modelManager->isModelAvailable()) {
        const SttConfig config = _currentResolvedConfig();
        qCDebug(VoiceCommandManagerLog) << "Pre-warming STT model:" << config.modelPath;

        emit _requestInitializeModel(config);
    }
}

void VoiceCommandManager::_prewarmNluModel()
{
    if (!_isNluModelLoaded) {
        const NluConfig config = _currentResolvedNluConfig();
        qCDebug(VoiceCommandManagerLog)
            << "Pre-warming NLU model:"
            << (config.modelPath.isEmpty() ? QStringLiteral("deterministic") : config.modelPath);

        emit _requestInitializeNluModel(config);
    }
}

void VoiceCommandManager::_scheduleNluIdleUnload()
{
    if (_isNluModelLoaded && !_keepNluModelInMemory && _nluIdleUnloadTimeoutMs > 0) {
        _nluIdleUnloadTimer->start(_nluIdleUnloadTimeoutMs);
    }
}

bool VoiceCommandManager::startRecognitionTest()
{
    if (!_audioCapture || !isMicrophoneActive() || !isSttModelAvailable() || isRecording() ||
        _sessionState == SessionState::Processing || _sessionState == SessionState::Executing ||
        _isRecognitionTestActive) {
        return false;
    }
    if (!_audioCapture->startRecording()) {
        return false;
    }

    _recognitionTestTranscript.clear();
    _recognitionTestError.clear();
    _recognitionTestIntent.clear();

    emit recognitionTestResultChanged();

    _isRecognitionTestActive = true;
    emit recognitionTestActiveChanged(true);

    _idleUnloadTimer->stop();
    _nluIdleUnloadTimer->stop();

    _setSessionState(SessionState::Listening);
    _prewarmModel();

    return true;
}

void VoiceCommandManager::stopRecognitionTest()
{
    if (_isRecognitionTestActive && isRecording()) {
        (void) _audioCapture->stopRecording();
    }
}

void VoiceCommandManager::_finishRecognitionTest(const QString& transcript, const QString& error)
{
    _recognitionTestTranscript = transcript;
    _recognitionTestError = error;
    _recognitionTestIntent.clear();

    if (error.isEmpty() && !transcript.isEmpty()) {
        const IntentParseResult parsed = _defaultIntentParser.parse(transcript, _vehicleStateSnapshot());

        if (parsed.success) {
            QStringList summaries;

            for (const MissionIntent& intent : parsed.intents) {
                summaries.append(intent.displaySummary);
            }

            _recognitionTestIntent = summaries.join(QStringLiteral(" → "));
        }
    }

    emit recognitionTestResultChanged();

    _isRecognitionTestActive = false;
    emit recognitionTestActiveChanged(false);

    _setSessionState(SessionState::Idle);
}

bool VoiceCommandManager::eventFilter(QObject* watched, QEvent* event)
{
    return _pttHandler ? _pttHandler->eventFilter(watched, event) : false;
}

void VoiceCommandManager::_onRecordingFinished(const QByteArray& recordedPcmData, const QAudioFormat& format)
{
    qCDebug(VoiceCommandManagerLog) << "Recording finished, buffer bytes:" << recordedPcmData.size();

    constexpr int kMinPcmBytes = 16000;
    const qint64 durationUs = format.isValid() ? format.durationForBytes(recordedPcmData.size())
                                               : (recordedPcmData.size() * 1000000LL / 32000LL);

    if (durationUs < 500000 || recordedPcmData.size() < kMinPcmBytes) {
        qCDebug(VoiceCommandManagerLog) << "Utterance rejected: duration" << durationUs << "us (< 500ms) or size"
                                        << recordedPcmData.size() << "bytes (< 16000 bytes)";

        if (_isRecognitionTestActive) {
            _finishRecognitionTest(QString(), tr("Recording too short. Speak for at least half a second."));
        } else {
            _setSessionState(SessionState::Idle);

            const QString msg = tr("Voice Command is too short to recognize");
            emit voiceCommandWarning(msg);
        }
        if (_isModelLoaded && !_keepModelInMemory && _idleUnloadTimeoutMs > 0) {
            _idleUnloadTimer->start(_idleUnloadTimeoutMs);
        }
        _scheduleNluIdleUnload();

        return;
    }

    if (!_isRecognitionTestActive) {
        emit voiceCommandRecorded(recordedPcmData, format);
    }

    _setSessionState(SessionState::Processing);

    const SttConfig config = _currentResolvedConfig();
    emit _requestTranscribeAudio(recordedPcmData, config);
}

void VoiceCommandManager::_onRecordingSafetyLimitReached(const QByteArray& recordedPcmData, const QAudioFormat& format)
{
    qCWarning(VoiceCommandManagerLog) << "Voice command hit 60s memory safety ceiling!";

    emit recordingSafetyLimitReached(recordedPcmData, format);
    _onRecordingFinished(recordedPcmData, format);
}

void VoiceCommandManager::_onMicrophoneActiveChanged(bool active)
{
    emit microphoneActiveChanged(active);
    emit readyChanged(isReady());
}

void VoiceCommandManager::_onSttModelAvailableChanged(bool available)
{
    Q_UNUSED(available);

    emit sttModelAvailableChanged(isSttModelAvailable());
    emit readyChanged(isReady());
}

void VoiceCommandManager::_onCaptureStateChanged()
{
    emit isRecordingChanged(isRecording());
}

void VoiceCommandManager::_onModelInitialized(bool success)
{
    if (_isModelLoaded != success) {
        _isModelLoaded = success;
        emit modelLoadedChanged(_isModelLoaded);
    }
    if (success && _sessionState == SessionState::Idle && !_keepModelInMemory && _idleUnloadTimeoutMs > 0) {
        _idleUnloadTimer->start(_idleUnloadTimeoutMs);
    }

    qCDebug(VoiceCommandManagerLog) << "STT model initialized in worker thread, loaded:" << _isModelLoaded;
}

void VoiceCommandManager::_onModelUnloaded()
{
    if (_isModelLoaded) {
        _isModelLoaded = false;
        emit modelLoadedChanged(false);
    }

    qCDebug(VoiceCommandManagerLog) << "STT model unloaded in worker thread";
}

void VoiceCommandManager::_onTranscriptionFinished(const SttResult& result)
{
    qCDebug(VoiceCommandManagerLog) << "STT inference finished. Success:" << result.success
                                    << "Time:" << result.inferenceTimeMs << "ms";

    if (!_keepModelInMemory && _idleUnloadTimeoutMs > 0) {
        _idleUnloadTimer->start(_idleUnloadTimeoutMs);
    }

    if (_isRecognitionTestActive) {
        if (!result.success) {
            _finishRecognitionTest(QString(), result.errorMessage.isEmpty()
                                                  ? tr("Speech recognition failed.")
                                                  : tr("Speech recognition failed: %1").arg(result.errorMessage));

        } else if (result.text.trimmed().isEmpty()) {
            _finishRecognitionTest(QString(), tr("No speech recognized. Try speaking again."));
        } else {
            _isModelLoaded = true;
            _finishRecognitionTest(result.text.trimmed(), QString());
        }
        return;
    }

    if (!result.success || result.text.trimmed().isEmpty()) {
        qCWarning(VoiceCommandManagerLog) << "STT transcription failed:" << result.errorMessage;
        const QString msg = tr("Voice Command is Failed");
        emit voiceCommandWarning(msg);

        _setSessionState(SessionState::Idle);

        return;
    }

    _isModelLoaded = true;

    const QString transcript = result.text.trimmed();
    qCDebug(VoiceCommandManagerLog) << "Transcription output:" << transcript;

    emit voiceCommandTranscribed(transcript, result.confidence);

    _inFlightParseGeneration = ++_parseGeneration;
    emit _requestParseIntent(transcript, _vehicleStateSnapshot());
}

void VoiceCommandManager::_onNluModelInitialized(bool success)
{
    if (_isNluModelLoaded != success) {
        _isNluModelLoaded = success;
        emit nluModelLoadedChanged(_isNluModelLoaded);
    }
    if (success && _sessionState == SessionState::Idle) {
        _scheduleNluIdleUnload();
    }

    qCDebug(VoiceCommandManagerLog) << "NLU model initialized in worker thread, loaded:" << _isNluModelLoaded;
}

void VoiceCommandManager::_onNluModelUnloaded()
{
    if (_isNluModelLoaded) {
        _isNluModelLoaded = false;
        emit nluModelLoadedChanged(false);
    }

    qCDebug(VoiceCommandManagerLog) << "NLU model unloaded in worker thread";
}

void VoiceCommandManager::_onIntentParsingFinished(const IntentParseResult& parsed)
{
    qCDebug(VoiceCommandManagerLog) << "NLU intent parsing finished. Success:" << parsed.success
                                    << "Time:" << parsed.inferenceTimeMs << "ms";

    if (!_keepNluModelInMemory && _nluIdleUnloadTimeoutMs > 0) {
        _nluIdleUnloadTimer->start(_nluIdleUnloadTimeoutMs);
    }

    if (_inFlightParseGeneration == 0 || _inFlightParseGeneration != _parseGeneration) {
        return;
    }
    _inFlightParseGeneration = 0;

    if (!parsed.success || parsed.intents.isEmpty()) {
        qCWarning(VoiceCommandManagerLog) << "Voice intent mapping failed:" << parsed.errorMessage;
        const QString msg = tr("Voice Command is Failed");
        emit voiceCommandWarning(msg);

        _setSessionState(SessionState::Idle);

        return;
    }

    _confirmationQueue->setPending(parsed.intents, parsed.rawTranscript);
    _setSessionState(SessionState::Confirming);

    emit commandConfirmationRequested(parsed);
}

void VoiceCommandManager::_onNluIdleTimeout()
{
    if (_sessionState != SessionState::Listening && _sessionState != SessionState::Processing && !_keepNluModelInMemory) {
        qCDebug(VoiceCommandManagerLog) << "NLU idle unload timeout reached; releasing NLU model from memory";

        emit _requestUnloadNluModel();
    } else if (!_keepNluModelInMemory && _nluIdleUnloadTimeoutMs > 0) {
        _nluIdleUnloadTimer->start(_nluIdleUnloadTimeoutMs);
    }
}

void VoiceCommandManager::_onIdleTimeout()
{
    if (_sessionState != SessionState::Listening && _sessionState != SessionState::Processing && !_keepModelInMemory) {
        qCDebug(VoiceCommandManagerLog) << "Idle unload timeout reached; releasing STT model from memory";

        emit _requestUnloadModel();
    } else if (!_keepModelInMemory && _idleUnloadTimeoutMs > 0) {
        _idleUnloadTimer->start(_idleUnloadTimeoutMs);
    }
}