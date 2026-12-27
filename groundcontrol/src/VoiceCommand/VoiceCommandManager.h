#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QLoggingCategory>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtMultimedia/QAudioFormat>
#include <QtQmlIntegration/QtQmlIntegration>
#include <optional>

#include "ConfirmationQueue.h"
#include "NLU/IntentParserInterface.h"
#include "NLU/NluModelManager.h"
#include "STT/SpeechToTextInterface.h"
#include "STT/SttModelManager.h"

class Fact;
class AudioCapture;
class AudioDeviceManager;
class NluService;
class PttShortcutHandler;
class SttService;
class VoiceCommandExecutor;
class VoiceCommandManagerTest;
class VoiceCommandQueueRunner;
class VoiceCommandSettings;

/// \brief VoiceCommandManager is the thin pipeline orchestrator and QML facade coordinating
/// PTT input, audio capture, STT, NLU, operator confirmation, and command execution.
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
    Q_PROPERTY(NluModelManager* nluModelManager READ nluModelManager CONSTANT)
    Q_PROPERTY(QString activeNluBackend READ activeNluBackend NOTIFY nluStatusChanged)
    Q_PROPERTY(QString nluStatusWarning READ nluStatusWarning NOTIFY nluStatusChanged)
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
    /// An active pending step lets the vehicle follow an object. The operator must see the warnings for that.
    Q_PROPERTY(bool pendingStartsTracking READ pendingStartsTracking NOTIFY pendingIntentsChanged)
    Q_PROPERTY(bool hasPendingConfirmation READ hasPendingConfirmation NOTIFY pendingIntentsChanged)
    Q_PROPERTY(QVariantList executionSteps READ executionStepsVariant NOTIFY executionStepsChanged)
    Q_PROPERTY(bool hasExecutionSteps READ hasExecutionSteps NOTIFY executionStepsChanged)
    Q_PROPERTY(bool isExecuting READ isExecuting NOTIFY sessionStateChanged)
    Q_PROPERTY(bool canClearExecutionSteps READ canClearExecutionSteps NOTIFY canClearExecutionStepsChanged)

    explicit VoiceCommandManager(AudioCapture* capture = nullptr, AudioDeviceManager* deviceManager = nullptr,
                                 SttModelManager* modelManager = nullptr, QObject* parent = nullptr,
                                 NluModelManager* nluModelManager = nullptr);
    ~VoiceCommandManager() override;

    static VoiceCommandManager* instance();

    void initFromSettings(VoiceCommandSettings* settings);
    void init(Fact* pushToTalkKeyFact = nullptr, Fact* sttSelectedModelFact = nullptr, Fact* sttLanguageFact = nullptr,
              Fact* sttUseGpuFact = nullptr, Fact* sttIdleUnloadTimeoutFact = nullptr,
              Fact* nluSelectedModelFact = nullptr, Fact* nluIdleUnloadTimeoutFact = nullptr,
              Fact* nluUseGpuFact = nullptr, Fact* nluConfidenceThresholdFact = nullptr);

    SttModelManager* sttModelManager() const;
    NluModelManager* nluModelManager() const;
    QString activeNluBackend() const;
    QString nluStatusWarning() const;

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
    int idleUnloadTimeout() const;

    void setKeepModelInMemory(bool keepInMemory);
    bool keepModelInMemory() const;

    /// Configurable idle timeout for unloading NLU models from memory (ms).
    void setNluIdleUnloadTimeout(int timeoutMs);
    int nluIdleUnloadTimeout() const;

    void setKeepNluModelInMemory(bool keepInMemory);
    bool keepNluModelInMemory() const;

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

    const QList<MissionIntent>& pendingIntents() const { return _confirmationQueue->intents(); }

    QVariantList pendingIntentsVariant() const;

    QVariantList pendingIntentEnabledVariant() const;

    int activePendingIntentCount() const;

    QString pendingTranscript() const { return _confirmationQueue->transcript(); }

    bool hasPendingConfirmation() const
    {
        return _sessionState == SessionState::Confirming && !_confirmationQueue->isEmpty();
    }

    bool pendingStartsTracking() const;

    /// Action of the step that is executed now or next, or nothing if no approved command is executing.
    std::optional<VoiceCommandAction> executingAction() const;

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
    bool hasExecutionSteps() const;

    /// True while a voice command sequence is actively executing.
    bool isExecuting() const;

    /// True when the execution step list is non-empty and no voice command is actively executing.
    bool canClearExecutionSteps() const;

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
    void nluStatusChanged();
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

    /// Emitted before an approved command sends anything to the vehicle: on approval of a sequence that contains such
    /// a step, and again before each of these steps. Not emitted for object detection and tracking.
    void vehicleCommandStarting();

    /// Emitted when the operator explicitly rejects the pending command sequence.
    void commandRejected();

    /// Emitted if recording hits the memory safety ceiling (60s).
    void recordingSafetyLimitReached(const QByteArray& pcmData, const QAudioFormat& format);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void _onRecordingFinished(const QByteArray& recordedPcmData, const QAudioFormat& format);
    void _onRecordingSafetyLimitReached(const QByteArray& recordedPcmData, const QAudioFormat& format);
    void _onMicrophoneActiveChanged(bool active);
    void _onSttModelAvailableChanged(bool available);
    void _onCaptureStateChanged();
    void _onModelInitialized(bool success);
    void _onTranscriptionFinished(const SttResult& result);
    void _onIntentParsingFinished(const IntentParseResult& result);

private:
    void _onStepStarted(int index);
    void _setSessionState(SessionState newState);
    VehicleStateSnapshot _vehicleStateSnapshot() const;
    void _startSequentialPrewarm();
    void _prewarmNluModel();
    void _finishRecognitionTest(const QString& transcript, const QString& error,
                                const QString& intentSummary = QString());

    AudioCapture* _audioCapture = nullptr;
    AudioDeviceManager* _deviceManager = nullptr;

    SessionState _sessionState = SessionState::Idle;
    PttShortcutHandler* _pttHandler = nullptr;
    SttService* _sttService = nullptr;
    NluService* _nluService = nullptr;
    ConfirmationQueue* _confirmationQueue = nullptr;
    VoiceCommandExecutor* _executor = nullptr;
    VoiceCommandQueueRunner* _queueRunner = nullptr;

    QList<MissionIntent> _executingIntents;
    int _executingIndex = 0;

    bool _pendingNluPrewarmAfterStt = false;
    bool _vehicleCheckEnabled = true;
    bool _isRecognitionTestActive = false;
    QString _recognitionTestTranscript;
    QString _recognitionTestError;
    QString _recognitionTestIntent;
};
