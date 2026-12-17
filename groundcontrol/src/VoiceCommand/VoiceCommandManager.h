#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QLoggingCategory>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtMultimedia/QAudioFormat>
#include <QtQmlIntegration/QtQmlIntegration>

#include "NLU/DeterministicMatcher.h"
#include "NLU/IntentParserInterface.h"
#include "STT/SpeechToTextInterface.h"
#include "STT/SttModelManager.h"

class Fact;
class AudioCapture;
class AudioDeviceManager;
class VoiceCommandManagerTest;

class VoiceCommandWorker;
class VoiceCommandQueueRunner;

/// \brief VoiceCommandManager is the central coordinator for voice command capture,
/// PTT lifecycle, background STT worker orchestration, session state machine,
/// and readiness gating.
class VoiceCommandManager : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(VoiceCommandManager)
    QML_ELEMENT
    QML_UNCREATABLE("")

    friend class VoiceCommandManagerTest;

public:
    enum class SessionState : uint8_t
    {
        Idle = 0,
        Listening,
        Processing,
        Confirming,
        Executing
    };
    Q_ENUM(SessionState)

    enum class ExecutionStepStatus : uint8_t
    {
        StepPending = 0,
        StepExecuting,
        StepCompleted,
        StepFailed
    };
    Q_ENUM(ExecutionStepStatus)

    Q_PROPERTY(SessionState sessionState READ sessionState NOTIFY sessionStateChanged)
    Q_PROPERTY(QString sessionStateString READ sessionStateString NOTIFY sessionStateChanged)
    Q_PROPERTY(SttModelManager* sttModelManager READ sttModelManager CONSTANT)
    Q_PROPERTY(bool isRecording READ isRecording NOTIFY isRecordingChanged)
    Q_PROPERTY(QString pushToTalkKey READ pushToTalkKey WRITE setPushToTalkKey NOTIFY pushToTalkKeyChanged)
    Q_PROPERTY(bool isMicrophoneActive READ isMicrophoneActive NOTIFY microphoneActiveChanged)
    Q_PROPERTY(bool isVehicleConnected READ isVehicleConnected NOTIFY vehicleConnectedChanged)
    Q_PROPERTY(bool isSttModelAvailable READ isSttModelAvailable NOTIFY sttModelAvailableChanged)
    Q_PROPERTY(bool isReady READ isReady NOTIFY readyChanged)
    Q_PROPERTY(bool isSttModelLoaded READ isSttModelLoaded NOTIFY modelLoadedChanged)
    Q_PROPERTY(bool isNluModelLoaded READ isNluModelLoaded NOTIFY nluModelLoadedChanged)
    Q_PROPERTY(bool isRecognitionTestActive READ isRecognitionTestActive NOTIFY recognitionTestActiveChanged)
    Q_PROPERTY(QString recognitionTestTranscript READ recognitionTestTranscript NOTIFY recognitionTestResultChanged)
    Q_PROPERTY(QString recognitionTestError READ recognitionTestError NOTIFY recognitionTestResultChanged)
    Q_PROPERTY(QString recognitionTestIntent READ recognitionTestIntent NOTIFY recognitionTestResultChanged)
    Q_PROPERTY(QVariantList pendingIntents READ pendingIntentsVariant NOTIFY pendingIntentsChanged)
    Q_PROPERTY(QVariantList pendingIntentEnabled READ pendingIntentEnabledVariant NOTIFY pendingIntentsChanged)
    Q_PROPERTY(int activePendingIntentCount READ activePendingIntentCount NOTIFY pendingIntentsChanged)
    Q_PROPERTY(QString pendingTranscript READ pendingTranscript NOTIFY pendingIntentsChanged)
    Q_PROPERTY(bool hasPendingConfirmation READ hasPendingConfirmation NOTIFY pendingIntentsChanged)
    Q_PROPERTY(QVariantList executionSteps READ executionStepsVariant NOTIFY executionStepsChanged)
    Q_PROPERTY(bool hasExecutionSteps READ hasExecutionSteps NOTIFY executionStepsChanged)
    Q_PROPERTY(bool isExecuting READ isExecuting NOTIFY sessionStateChanged)
    Q_PROPERTY(bool canClearExecutionSteps READ canClearExecutionSteps NOTIFY canClearExecutionStepsChanged)

    explicit VoiceCommandManager(AudioCapture* capture = nullptr, AudioDeviceManager* deviceManager = nullptr,
                                 SttModelManager* modelManager = nullptr, QObject* parent = nullptr);
    ~VoiceCommandManager() override;

    static VoiceCommandManager* instance();

    void init(Fact* pushToTalkKeyFact = nullptr, Fact* sttSelectedModelFact = nullptr, Fact* sttLanguageFact = nullptr,
              Fact* sttUseGpuFact = nullptr, Fact* sttIdleUnloadTimeoutFact = nullptr);

    SttModelManager* sttModelManager() const { return _modelManager; }

    SessionState sessionState() const { return _sessionState; }

    QString sessionStateString() const;

    bool isRecording() const;
    QString pushToTalkKey() const;
    void setPushToTalkKey(const QString& key);

    bool isMicrophoneActive() const;
    bool isVehicleConnected() const;
    void setVehicleCheckEnabled(bool enabled);

    /// True if at least one valid STT model is available via SttModelManager (or bypassed in tests).
    bool isSttModelAvailable() const;

    /// True when microphone is active, vehicle is connected, and an STT model is available.
    bool isReady() const;

    void setSttModelCheckEnabled(bool enabled);

    /// True if STT model is currently loaded in memory.
    bool isSttModelLoaded() const;

    /// True if NLU model is currently loaded in memory.
    bool isNluModelLoaded() const;

    /// Dependency injection seam for STT engine testing with mock backends.
    void setSttEngine(SpeechToTextInterface* engine, bool takeOwnership = false);
    SpeechToTextInterface* sttEngine() const;

    /// Dependency injection seam for NLU parser testing (ownership optional, default non-owning).
    void setIntentParser(IntentParserInterface* parser, bool takeOwnership = false);
    IntentParserInterface* intentParser() const;

    /// Configurable idle timeout for unloading STT models from memory (ms).
    void setIdleUnloadTimeout(int timeoutMs);

    int idleUnloadTimeout() const { return _idleUnloadTimeoutMs; }

    void setKeepModelInMemory(bool keepInMemory);

    bool keepModelInMemory() const { return _keepModelInMemory; }

    /// Configurable idle timeout for unloading NLU models from memory (ms).
    void setNluIdleUnloadTimeout(int timeoutMs);

    int nluIdleUnloadTimeout() const { return _nluIdleUnloadTimeoutMs; }

    void setKeepNluModelInMemory(bool keepInMemory);

    bool keepNluModelInMemory() const { return _keepNluModelInMemory; }

    /// Starts audio recording for a voice command.
    Q_INVOKABLE bool startRecording();

    /// Stops audio recording and finishes the current voice command session.
    Q_INVOKABLE void stopRecording();

    /// Records and previews deterministic intent matching without requiring a vehicle or dispatching a command.
    Q_INVOKABLE bool startRecognitionTest();
    Q_INVOKABLE void stopRecognitionTest();

    bool isRecognitionTestActive() const { return _isRecognitionTestActive; }

    QString recognitionTestTranscript() const { return _recognitionTestTranscript; }

    QString recognitionTestError() const { return _recognitionTestError; }

    QString recognitionTestIntent() const { return _recognitionTestIntent; }

    const QList<MissionIntent>& pendingIntents() const { return _pendingIntents; }

    QVariantList pendingIntentsVariant() const;

    QVariantList pendingIntentEnabledVariant() const;

    int activePendingIntentCount() const;

    QString pendingTranscript() const { return _pendingTranscript; }

    bool hasPendingConfirmation() const
    {
        return _sessionState == SessionState::Confirming && !_pendingIntents.isEmpty();
    }

    /// Toggles whether the pending command step at index is included when approved.
    Q_INVOKABLE void togglePendingIntent(int index);

    /// Approves the active pending command steps, transitions to Executing, and forwards them to the execution
    /// pipeline.
    Q_INVOKABLE void approvePendingCommand();

    /// Rejects the pending command sequence, clears the pending buffer, and returns to Idle.
    Q_INVOKABLE void rejectPendingCommand();

    /// Returns the tracked execution step list (summary, vehicle id, status, failure reason) for UI display.
    QVariantList executionStepsVariant() const;

    /// True if at least one execution step is currently retained in the tracker list.
    bool hasExecutionSteps() const { return !_executionSteps.isEmpty(); }

    /// True while a voice command sequence is actively executing.
    bool isExecuting() const;

    /// True when the execution step list is non-empty and no voice command is actively executing.
    bool canClearExecutionSteps() const { return !isExecuting() && !_executionSteps.isEmpty(); }

    /// Clears all items from the execution tracker list if no voice command is actively executing.
    Q_INVOKABLE bool clearExecutionSteps();

    /// Resets session to Idle.
    Q_INVOKABLE void resetSession();

signals:
    void sessionStateChanged(VoiceCommandManager::SessionState sessionState);
    void isRecordingChanged(bool isRecording);
    void pushToTalkKeyChanged(const QString& key);
    void microphoneActiveChanged(bool active);
    void vehicleConnectedChanged(bool connected);
    void sttModelAvailableChanged(bool available);
    void readyChanged(bool ready);
    void modelLoadedChanged(bool loaded);
    void nluModelLoadedChanged(bool loaded);
    void recognitionTestActiveChanged(bool active);
    void recognitionTestResultChanged();
    void pendingIntentsChanged();
    void executionStepsChanged();
    void canClearExecutionStepsChanged();

    /// Emitted when a voice command action cannot proceed (e.g. "Voice Command is too short to recognize").
    void voiceCommandWarning(const QString& message);

    /// Emitted when a voice command sequence succeeds (e.g. "Voice command applied").
    void voiceCommandNotification(const QString& message);

    /// Emitted when a Push-to-Talk session is completed, providing the canonical audio buffer.
    void voiceCommandRecorded(const QByteArray& pcmData, const QAudioFormat& format);

    /// Emitted when speech recognition completes with non-empty text.
    void voiceCommandTranscribed(const QString& transcript, float confidence);

    /// A fully parsed command sequence ready for operator confirmation (never dispatched to the vehicle here).
    void commandConfirmationRequested(const IntentParseResult& result);

    /// Emitted when the operator explicitly approves the pending command sequence for execution.
    void commandApproved(const QList<MissionIntent>& intents);

    /// Emitted when the operator explicitly rejects the pending command sequence.
    void commandRejected();

    /// Emitted if recording hits the memory safety ceiling (60s).
    void recordingSafetyLimitReached(const QByteArray& pcmData, const QAudioFormat& format);

    // Internal worker communication signals
    void _requestInitializeModel(const SttConfig& config);
    void _requestUnloadModel();
    void _requestTranscribeAudio(const QByteArray& pcmData, const SttConfig& config);
    void _requestInitializeNluModel(const NluConfig& config);
    void _requestUnloadNluModel();
    void _requestParseIntent(const QString& transcript, const VehicleStateSnapshot& state);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void _onFactValueChanged();
    void _onSttFactValueChanged();
    void _onRecordingFinished(const QByteArray& recordedPcmData, const QAudioFormat& format);
    void _onRecordingSafetyLimitReached(const QByteArray& recordedPcmData, const QAudioFormat& format);
    void _onMicrophoneActiveChanged(bool active);
    void _onSttModelAvailableChanged(bool available);
    void _onCaptureStateChanged();

    void _onModelInitialized(bool success);
    void _onModelUnloaded();
    void _onTranscriptionFinished(const SttResult& result);
    void _onIdleTimeout();
    void _onNluModelInitialized(bool success);
    void _onNluModelUnloaded();
    void _onIntentParsingFinished(const IntentParseResult& result);
    void _onNluIdleTimeout();

private:
    void _setSessionState(SessionState newState);
    bool _matchesPttKey(int key, const QString& text) const;
    static bool _isTextInputFocused();
    SttConfig _currentResolvedConfig() const;
    NluConfig _currentResolvedNluConfig() const;
    VehicleStateSnapshot _vehicleStateSnapshot() const;
    void _prewarmModel();
    void _prewarmNluModel();
    void _scheduleNluIdleUnload();
    void _finishRecognitionTest(const QString& transcript, const QString& error);
    void _clearPendingConfirmation();

    AudioCapture* _audioCapture = nullptr;
    AudioDeviceManager* _deviceManager = nullptr;
    SttModelManager* _modelManager = nullptr;
    QPointer<Fact> _pushToTalkKeyFact;
    QPointer<Fact> _sttLanguageFact;
    QPointer<Fact> _sttUseGpuFact;
    QPointer<Fact> _sttIdleUnloadTimeoutFact;

    SessionState _sessionState = SessionState::Idle;
    QThread _workerThread;
    VoiceCommandWorker* _worker = nullptr;
    DeterministicMatcher _defaultIntentParser;
    QTimer* _idleUnloadTimer = nullptr;
    QTimer* _nluIdleUnloadTimer = nullptr;
    VoiceCommandQueueRunner* _queueRunner = nullptr;
    quint64 _approvalGeneration = 0;
    quint64 _parseGeneration = 0;
    quint64 _inFlightParseGeneration = 0;
    int _idleUnloadTimeoutMs = 300000;
    bool _keepModelInMemory = false;
    bool _isModelLoaded = false;
    int _nluIdleUnloadTimeoutMs = 300000;
    bool _keepNluModelInMemory = false;
    bool _isNluModelLoaded = false;

    QString _pushToTalkKey = QStringLiteral("P");
    bool _isKeyPressed = false;
    bool _isEventFilterInstalled = false;
    bool _vehicleCheckEnabled = true;
    bool _sttModelCheckEnabled = true;
    bool _isRecognitionTestActive = false;
    QString _recognitionTestTranscript;
    QString _recognitionTestError;
    QString _recognitionTestIntent;

    struct ExecutionStepItem
    {
        QString displaySummary;
        int targetVehicleId = -1;
        ExecutionStepStatus status = ExecutionStepStatus::StepPending;
        QString failureReason;
    };

    QList<MissionIntent> _pendingIntents;
    QList<bool> _pendingIntentEnabled;
    QString _pendingTranscript;
    QList<ExecutionStepItem> _executionSteps;
};
