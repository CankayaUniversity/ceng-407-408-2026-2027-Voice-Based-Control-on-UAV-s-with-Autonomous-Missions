#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>

#include "NLU/IntentParserInterface.h"

/// \brief Background worker executing NLU model loading, intent parsing, and memory release
/// on a dedicated QThread (NluWorkerThread).
class NluWorker : public QObject
{
    Q_OBJECT

public:
    explicit NluWorker(QObject* parent = nullptr);
    ~NluWorker() override;

    void setIntentParser(IntentParserInterface* parser, bool takeOwnership);

    IntentParserInterface* intentParser() const { return _intentParser; }

public slots:
    void updateConfig(const NluConfig& config);
    void initializeModel(const NluConfig& config);
    void unloadModel();
    void parseIntent(const QString& transcript, const VehicleStateSnapshot& state);

signals:
    void modelInitialized(bool success);
    void modelUnloaded();
    void activeBackendChanged(const QString& backendName, const QString& fallbackWarning);
    void intentParsingFinished(const IntentParseResult& result);

private:
    void _ensureIntentParserForConfig(const NluConfig& config);
    bool _isInjectedOrCustomParser() const;

    IntentParserInterface* _intentParser = nullptr;
    bool _ownsIntentParser = false;
    bool _fallbackActive = false;
    NluConfig _currentConfig;
};
