#include "VoiceCommandManager.h"

#include "AudioCapture.h"
#include "AudioDeviceManager.h"
#include "Commands/NavigationCommand.h"
#include "Execution/VoiceCommandExecutor.h"
#include "NLU/GoalExpander.h"
#include "MultiVehicleManager.h"
#include "NLU/NluService.h"
#include "PttShortcutHandler.h"
#include "QGCLoggingCategory.h"
#include "STT/SttService.h"
#include "Vehicle.h"
#include "VoiceCommandSettings.h"

#include <algorithm>

QGC_LOGGING_CATEGORY(VoiceCommandManagerLog, "VoiceCommand.VoiceCommandManager")

Q_APPLICATION_STATIC(VoiceCommandManager, _voiceCommandManager);

VoiceCommandManager::VoiceCommandManager(AudioCapture* capture, AudioDeviceManager* deviceManager,
                                         SttModelManager* modelManager, QObject* parent,
                                         NluModelManager* nluModelManager)
    : QObject(parent),
      _audioCapture(capture ? capture : AudioCapture::instance()),
      _deviceManager(deviceManager ? deviceManager : AudioDeviceManager::instance()),
      _confirmationQueue(new ConfirmationQueue(this)),
      _executor(new VoiceCommandExecutor(this)),
      _queueRunner(_executor->queueRunner())
{
    qRegisterMetaType<VoiceCommandManager::SessionState>("VoiceCommandManager::SessionState");

    auto isSessionBusy = [this]() {
        return _sessionState == SessionState::Listening || _sessionState == SessionState::Processing;
    };

    _pttHandler = new PttShortcutHandler([this]() { return isVehicleConnected(); }, this);
    _sttService = new SttService(modelManager, isSessionBusy, this);
    _nluService = new NluService(
        nluModelManager, isSessionBusy, [this]() { return _sttService ? _sttService->languageSettingIndex() : 0; },
        this);

    (void) connect(_pttHandler, &PttShortcutHandler::pushToTalkKeyChanged, this,
                   &VoiceCommandManager::pushToTalkKeyChanged);
    (void) connect(_pttHandler, &PttShortcutHandler::pttPressed, this, [this]() { (void) startRecording(); });
    (void) connect(_pttHandler, &PttShortcutHandler::pttReleased, this, [this]() {
        if (!_isRecognitionTestActive) {
            stopRecording();
        }
    });

    (void) connect(_sttService, &SttService::modelAvailableChanged, this,
                   &VoiceCommandManager::_onSttModelAvailableChanged);
    (void) connect(_sttService, &SttService::modelLoadedChanged, this, &VoiceCommandManager::modelLoadedChanged);
    (void) connect(_sttService, &SttService::modelInitialized, this, [this](bool success) {
        if (_pendingNluPrewarmAfterStt) {
            _pendingNluPrewarmAfterStt = false;
            if (success) {
                (void) _nluService->prewarm();
            }
        }
    });
    (void) connect(_sttService, &SttService::transcriptionFinished, this,
                   &VoiceCommandManager::_onTranscriptionFinished);

    (void) connect(_nluService, &NluService::modelLoadedChanged, this, &VoiceCommandManager::nluModelLoadedChanged);
    (void) connect(_nluService, &NluService::statusChanged, this, &VoiceCommandManager::nluStatusChanged);
    (void) connect(_nluService, &NluService::parsingFinished, this, &VoiceCommandManager::_onIntentParsingFinished);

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

    if (_audioCapture) {
        (void) connect(_audioCapture, &AudioCapture::recordingFinished, this,
                       &VoiceCommandManager::_onRecordingFinished);
        (void) connect(_audioCapture, &AudioCapture::recordingSafetyLimitReached, this,
                       &VoiceCommandManager::_onRecordingSafetyLimitReached);
        (void) connect(_audioCapture, &AudioCapture::captureStateChanged, this,
                       &VoiceCommandManager::_onCaptureStateChanged);
    }

    if (_deviceManager) {
        (void) connect(_deviceManager, &AudioDeviceManager::isMicrophoneActiveChanged, this,
                       &VoiceCommandManager::_onMicrophoneActiveChanged);
    }

    if (MultiVehicleManager::instance()) {
        (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged, this, [this]() {
            emit vehicleConnectedChanged(isVehicleConnected());
            emit readyChanged(isReady());
        });
    }
}

VoiceCommandManager::~VoiceCommandManager()
{
    if (_sttService) {
        _sttService->stopIdleTimer();
    }
    if (_nluService) {
        _nluService->stopIdleTimer();
    }
}

VoiceCommandManager* VoiceCommandManager::instance()
{
    return _voiceCommandManager();
}

void VoiceCommandManager::initFromSettings(VoiceCommandSettings* settings)
{
    if (!settings) {
        init();
        return;
    }

    init(settings->pushToTalkKey(), settings->sttSelectedModel(), settings->sttLanguage(), settings->sttUseGpu(),
         settings->sttIdleUnloadTimeout(), settings->nluSelectedModel(), settings->nluIdleUnloadTimeout(),
         settings->nluUseGpu(), settings->nluConfidenceThreshold());
}

void VoiceCommandManager::init(Fact* pushToTalkKeyFact, Fact* sttSelectedModelFact, Fact* sttLanguageFact,
                               Fact* sttUseGpuFact, Fact* sttIdleUnloadTimeoutFact, Fact* nluSelectedModelFact,
                               Fact* nluIdleUnloadTimeoutFact, Fact* nluUseGpuFact, Fact* nluConfidenceThresholdFact)
{
    _sttService->init(sttSelectedModelFact, sttLanguageFact, sttUseGpuFact, sttIdleUnloadTimeoutFact);
    _nluService->init(nluSelectedModelFact, nluIdleUnloadTimeoutFact, nluUseGpuFact, nluConfidenceThresholdFact);
    _pttHandler->init(pushToTalkKeyFact);

    emit microphoneActiveChanged(isMicrophoneActive());
    emit readyChanged(isReady());
}

SttModelManager* VoiceCommandManager::sttModelManager() const
{
    return _sttService ? _sttService->modelManager() : nullptr;
}

NluModelManager* VoiceCommandManager::nluModelManager() const
{
    return _nluService ? _nluService->modelManager() : nullptr;
}

QString VoiceCommandManager::activeNluBackend() const
{
    return _nluService ? _nluService->activeBackendName() : QStringLiteral("deterministic");
}

QString VoiceCommandManager::nluStatusWarning() const
{
    return _nluService ? _nluService->statusWarning() : QString();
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
    _pendingNluPrewarmAfterStt = false;
    _nluService->cancelInFlightParse();
    _executor->cancel();

    if (isRecording()) {
        stopRecording();
    }
    if (_isRecognitionTestActive) {
        _isRecognitionTestActive = false;
        emit recognitionTestActiveChanged(false);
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

bool VoiceCommandManager::hasNavigationGoal() const
{
    const auto& selected = _confirmationQueue->intents();
    return std::any_of(selected.cbegin(), selected.cend(), [](const MissionIntent& intent) {
        return intent.isCompositeGoal();
    });
}

void VoiceCommandManager::togglePendingIntent(int index)
{
    if (_sessionState != SessionState::Confirming || hasNavigationGoal()) {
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

    // Validate the entire navigation sequence before any synthesized arm or takeoff.
    if (hasNavigationGoal()) {
        auto* manager = MultiVehicleManager::instance();
        Vehicle* vehicle = manager ? manager->activeVehicle() : nullptr;
        QString reason;
        for (const auto& step : approved) {
            if (!vehicle || step.targetVehicleId != vehicle->id()) {
                reason = tr("Active vehicle changed or unavailable. Repeat the command.");
                break;
            }
            if (!step.isCompositeGoal()) {
                if (!makeVoiceCommand(step)) {
                    reason = tr("Unsupported step or invalid parameters in navigation sequence.");
                    break;
                }
                continue;
            }
            if (step.action == VoiceCommandAction::Orbit && &step != &approved.last()) {
                reason = tr("Continuous orbit must be the last step.");
                break;
            }
            QGeoCoordinate target;
            if (!NavigationCommand(step).resolveTarget(vehicle, target, &reason)) {
                break;
            }
        }
        if (!reason.isEmpty()) {
            rejectPendingCommand();
            emit voiceCommandWarning(reason);
            return;
        }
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
    return _sttService->isModelAvailable();
}

bool VoiceCommandManager::isReady() const
{
    return isMicrophoneActive() && isVehicleConnected() && isSttModelAvailable();
}

void VoiceCommandManager::setSttModelCheckEnabled(bool enabled)
{
    _sttService->setModelCheckEnabled(enabled);
}

bool VoiceCommandManager::isSttModelLoaded() const
{
    return _sttService->isModelLoaded();
}

bool VoiceCommandManager::isNluModelLoaded() const
{
    return _nluService->isModelLoaded();
}

void VoiceCommandManager::setSttEngine(SpeechToTextInterface* engine, bool takeOwnership)
{
    _sttService->setEngine(engine, takeOwnership);
}

SpeechToTextInterface* VoiceCommandManager::sttEngine() const
{
    return _sttService->engine();
}

void VoiceCommandManager::setIntentParser(IntentParserInterface* parser, bool takeOwnership)
{
    _nluService->setIntentParser(parser, takeOwnership);
}

IntentParserInterface* VoiceCommandManager::intentParser() const
{
    return _nluService->intentParser();
}

void VoiceCommandManager::setIdleUnloadTimeout(int timeoutMs)
{
    _sttService->setIdleUnloadTimeout(timeoutMs);
}

int VoiceCommandManager::idleUnloadTimeout() const
{
    return _sttService->idleUnloadTimeout();
}

void VoiceCommandManager::setKeepModelInMemory(bool keepInMemory)
{
    _sttService->setKeepModelInMemory(keepInMemory);
}

bool VoiceCommandManager::keepModelInMemory() const
{
    return _sttService->keepModelInMemory();
}

void VoiceCommandManager::setNluIdleUnloadTimeout(int timeoutMs)
{
    _nluService->setIdleUnloadTimeout(timeoutMs);
}

int VoiceCommandManager::nluIdleUnloadTimeout() const
{
    return _nluService->idleUnloadTimeout();
}

void VoiceCommandManager::setKeepNluModelInMemory(bool keepInMemory)
{
    _nluService->setKeepModelInMemory(keepInMemory);
}

bool VoiceCommandManager::keepNluModelInMemory() const
{
    return _nluService->keepModelInMemory();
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
        _sttService->stopIdleTimer();
        _nluService->stopIdleTimer();
        _setSessionState(SessionState::Listening);
        _startSequentialPrewarm();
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

void VoiceCommandManager::_startSequentialPrewarm()
{
    if (_sttService->prewarm()) {
        _pendingNluPrewarmAfterStt = true;
    } else {
        _pendingNluPrewarmAfterStt = false;
        (void) _nluService->prewarm();
    }
}

void VoiceCommandManager::_prewarmNluModel()
{
    (void) _nluService->prewarm();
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

    _pendingNluPrewarmAfterStt = false;
    _sttService->stopIdleTimer();
    _nluService->stopIdleTimer();

    _setSessionState(SessionState::Listening);
    _startSequentialPrewarm();

    return true;
}

void VoiceCommandManager::stopRecognitionTest()
{
    if (_isRecognitionTestActive && isRecording()) {
        (void) _audioCapture->stopRecording();
    }
}

void VoiceCommandManager::_finishRecognitionTest(const QString& transcript, const QString& error,
                                                 const QString& intentSummary)
{
    _recognitionTestTranscript = transcript;
    _recognitionTestError = error;
    _recognitionTestIntent = intentSummary;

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
            emit voiceCommandWarning(tr("Voice Command is too short to recognize"));
        }
        _sttService->scheduleIdleUnload();
        _nluService->scheduleIdleUnload();
        return;
    }

    if (!_isRecognitionTestActive) {
        emit voiceCommandRecorded(recordedPcmData, format);
    }

    _setSessionState(SessionState::Processing);
    _sttService->transcribe(recordedPcmData);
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
    emit sttModelAvailableChanged(available);
    emit readyChanged(isReady());
}

void VoiceCommandManager::_onCaptureStateChanged()
{
    emit isRecordingChanged(isRecording());
}

void VoiceCommandManager::_onModelInitialized(bool success)
{
    _sttService->handleModelInitialized(success);
}

void VoiceCommandManager::_onTranscriptionFinished(const SttResult& result)
{
    qCDebug(VoiceCommandManagerLog) << "STT inference finished. Success:" << result.success
                                    << "Time:" << result.inferenceTimeMs << "ms";

    _sttService->handleTranscriptionCompleted(result);

    if (_isRecognitionTestActive) {
        if (!result.success) {
            _finishRecognitionTest(QString(), result.errorMessage.isEmpty()
                                                  ? tr("Speech recognition failed.")
                                                  : tr("Speech recognition failed: %1").arg(result.errorMessage));
        } else if (result.text.trimmed().isEmpty()) {
            _finishRecognitionTest(QString(), tr("No speech recognized. Try speaking again."));
        } else {
            _recognitionTestTranscript = result.text.trimmed();
            _nluService->parse(_recognitionTestTranscript, _vehicleStateSnapshot());
        }
        return;
    }

    if (!result.success || result.text.trimmed().isEmpty()) {
        qCWarning(VoiceCommandManagerLog) << "STT transcription failed:" << result.errorMessage;
        emit voiceCommandWarning(tr("Voice Command is Failed"));
        _setSessionState(SessionState::Idle);
        return;
    }

    const QString transcript = result.text.trimmed();
    qCDebug(VoiceCommandManagerLog) << "Transcription output:" << transcript;

    emit voiceCommandTranscribed(transcript, result.confidence);
    _nluService->parse(transcript, _vehicleStateSnapshot());
}

void VoiceCommandManager::_onIntentParsingFinished(const IntentParseResult& parsed)
{
    qCDebug(VoiceCommandManagerLog) << "NLU intent parsing finished. Success:" << parsed.success
                                    << "Time:" << parsed.inferenceTimeMs << "ms";

    if (_isRecognitionTestActive) {
        QString intentSummary;
        if (parsed.success && !parsed.intents.isEmpty()) {
            QStringList summaries;
            for (const MissionIntent& intent : parsed.intents) {
                summaries.append(intent.displaySummary);
            }
            intentSummary = summaries.join(QStringLiteral(" → "));
        }
        _finishRecognitionTest(_recognitionTestTranscript, QString(), intentSummary);
        return;
    }

    if (!parsed.success || parsed.intents.isEmpty()) {
        qCWarning(VoiceCommandManagerLog) << "Voice intent mapping failed:" << parsed.errorMessage;
        emit voiceCommandWarning(tr("Voice Command is Failed"));
        _setSessionState(SessionState::Idle);
        return;
    }

    IntentParseResult expanded = parsed;
    expanded.intents = GoalExpander::expandIntents(parsed.intents, _vehicleStateSnapshot());
    for (auto& step : expanded.intents) {
        if (step.action == VoiceCommandAction::Orbit) {
            if (!step.parameters.contains(VoiceCommandParam::distance())) {
                step.parameters.insert(VoiceCommandParam::distance(), NavigationCommand::defaultRadiusM);
            }
            step.displaySummary.clear();
            step.displaySummary = GoalExpander::formatDisplaySummary(step);
            if (!step.parameters.contains(VoiceCommandParam::waypointNumber())) {
                step.displaySummary += tr(" around current position");
            }
        }
    }
    _confirmationQueue->setPending(expanded.intents, expanded.rawTranscript);
    _setSessionState(SessionState::Confirming);

    emit commandConfirmationRequested(expanded);
}
