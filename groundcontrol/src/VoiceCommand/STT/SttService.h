#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <functional>

#include "STT/SpeechToTextInterface.h"

class Fact;
class SttModelManager;
class SttWorker;

/// \brief Owns STT worker thread, engine lifecycle, settings bindings, idle-unload timer,
/// and asynchronous transcription orchestration.
class SttService : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(SttService)

public:
    SttService(SttModelManager* modelManager, std::function<bool()> isSessionBusy, QObject* parent = nullptr);
    ~SttService() override;

    void init(Fact* selectedModelFact, Fact* languageFact, Fact* useGpuFact, Fact* idleUnloadTimeoutFact);

    SttModelManager* modelManager() const { return _modelManager; }

    const QThread* workerThread() const { return &_workerThread; }

    int languageSettingIndex() const;

    bool isModelAvailable() const;
    void setModelCheckEnabled(bool enabled);

    bool isModelLoaded() const { return _isModelLoaded; }

    void setEngine(SpeechToTextInterface* engine, bool takeOwnership = false);
    SpeechToTextInterface* engine() const;

    void setIdleUnloadTimeout(int timeoutMs);

    int idleUnloadTimeout() const { return _idleUnloadTimeoutMs; }

    void setKeepModelInMemory(bool keepInMemory);

    bool keepModelInMemory() const { return _keepModelInMemory; }

    SttConfig currentResolvedConfig() const;

    bool prewarm();
    void transcribe(const QByteArray& pcmData);
    void stopIdleTimer();
    void scheduleIdleUnload();
    void handleTranscriptionCompleted(const SttResult& result);

public slots:
    void handleModelInitialized(bool success);

signals:
    void modelAvailableChanged(bool available);
    void modelLoadedChanged(bool loaded);
    void modelInitialized(bool success);
    void transcriptionFinished(const SttResult& result);

    void _requestInitializeModel(const SttConfig& config);
    void _requestUnloadModel();
    void _requestTranscribeAudio(const QByteArray& pcmData, const SttConfig& config);

private slots:
    void _onSettingsChanged();
    void _onModelAvailableChanged(bool available);
    void _onModelUnloaded();
    void _onIdleTimeout();

private:
    QThread _workerThread;
    SttWorker* _worker = nullptr;
    SttModelManager* _modelManager = nullptr;
    std::function<bool()> _isSessionBusy;
    QTimer* _idleUnloadTimer = nullptr;

    QPointer<Fact> _languageFact;
    QPointer<Fact> _useGpuFact;
    QPointer<Fact> _idleUnloadTimeoutFact;

    int _idleUnloadTimeoutMs = 300000;
    bool _keepModelInMemory = false;
    bool _isModelLoaded = false;
    bool _modelCheckEnabled = true;
};
