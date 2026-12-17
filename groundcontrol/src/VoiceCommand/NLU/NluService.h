#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <functional>

#include "NLU/IntentParserInterface.h"

class Fact;
class NluModelManager;
class NluWorker;

/// \brief Owns NLU worker thread, model manager, settings bindings, independent idle-unload timer,
/// generation-guarded async parsing, and parser injection seam.
class NluService : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(NluService)

public:
    NluService(NluModelManager* modelManager, std::function<bool()> isSessionBusy,
               std::function<int()> languageIndexProvider, QObject* parent = nullptr);
    ~NluService() override;

    void init(Fact* selectedModelFact, Fact* idleUnloadTimeoutFact, Fact* useGpuFact, Fact* confidenceThresholdFact);

    NluModelManager* modelManager() const { return _modelManager; }

    const QThread* workerThread() const { return &_workerThread; }

    bool isModelLoaded() const { return _isModelLoaded; }

    QString activeBackendName() const { return _activeBackendName; }

    QString statusWarning() const { return _statusWarning; }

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
    void statusChanged();
    void parsingFinished(const IntentParseResult& result);

    void _requestUpdateConfig(const NluConfig& config);
    void _requestInitializeModel(const NluConfig& config);
    void _requestUnloadModel();
    void _requestParseIntent(const QString& transcript, const VehicleStateSnapshot& state);

private slots:
    void _onSelectedModelChanged();
    void _onSettingsChanged();
    void _onModelInitialized(bool success);
    void _onModelUnloaded();
    void _onActiveBackendChanged(const QString& backendName, const QString& fallbackWarning);
    void _onWorkerIntentParsingFinished(const IntentParseResult& parsed);
    void _onIdleTimeout();

private:
    QThread _workerThread;
    NluWorker* _worker = nullptr;
    NluModelManager* _modelManager = nullptr;
    std::function<bool()> _isSessionBusy;
    std::function<int()> _languageIndexProvider;
    QTimer* _idleUnloadTimer = nullptr;

    QPointer<Fact> _idleUnloadTimeoutFact;
    QPointer<Fact> _useGpuFact;
    QPointer<Fact> _confidenceThresholdFact;

    quint64 _parseGeneration = 0;
    quint64 _inFlightParseGeneration = 0;
    int _idleUnloadTimeoutMs = 300000;
    bool _keepModelInMemory = false;
    bool _isModelLoaded = false;
    QString _activeBackendName = QStringLiteral("deterministic");
    QString _statusWarning;
};
