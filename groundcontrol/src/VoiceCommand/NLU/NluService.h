#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <functional>

#include "NLU/IntentParserInterface.h"

class NluWorker;

/// \brief Owns NLU worker thread, independent idle-unload timer, generation-guarded async parsing,
/// and parser injection seam.
class NluService : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(NluService)

public:
    NluService(std::function<bool()> isSessionBusy, std::function<int()> languageIndexProvider,
               QObject* parent = nullptr);
    ~NluService() override;

    const QThread* workerThread() const { return &_workerThread; }

    bool isModelLoaded() const { return _isModelLoaded; }

    void setIntentParser(IntentParserInterface* parser, bool takeOwnership = false);
    IntentParserInterface* intentParser() const;

    void setIdleUnloadTimeout(int timeoutMs);
    int idleUnloadTimeout() const { return _idleUnloadTimeoutMs; }

    void setKeepModelInMemory(bool keepInMemory);
    bool keepModelInMemory() const { return _keepModelInMemory; }

    NluConfig currentResolvedConfig() const;

    bool prewarm();
    void parse(const QString& transcript, const VehicleStateSnapshot& state);
    void cancelInFlightParse();
    void stopIdleTimer();
    void scheduleIdleUnload();

signals:
    void modelLoadedChanged(bool loaded);
    void modelInitialized(bool success);
    void parsingFinished(const IntentParseResult& result);

    void _requestInitializeModel(const NluConfig& config);
    void _requestUnloadModel();
    void _requestParseIntent(const QString& transcript, const VehicleStateSnapshot& state);

private slots:
    void _onModelInitialized(bool success);
    void _onModelUnloaded();
    void _onWorkerIntentParsingFinished(const IntentParseResult& parsed);
    void _onIdleTimeout();

private:
    QThread _workerThread;
    NluWorker* _worker = nullptr;
    std::function<bool()> _isSessionBusy;
    std::function<int()> _languageIndexProvider;
    QTimer* _idleUnloadTimer = nullptr;

    quint64 _parseGeneration = 0;
    quint64 _inFlightParseGeneration = 0;
    int _idleUnloadTimeoutMs = 300000;
    bool _keepModelInMemory = false;
    bool _isModelLoaded = false;
};
