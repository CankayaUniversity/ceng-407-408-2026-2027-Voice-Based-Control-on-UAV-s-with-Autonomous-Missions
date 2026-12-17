#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>

#include "NLU/IntentParserInterface.h"
#include "STT/SpeechToTextInterface.h"

/// \brief Background worker executing STT and NLU model loading, inference, and memory release
/// on a dedicated QThread so QGC GUI thread remains 100% responsive.
class VoiceCommandWorker : public QObject
{
    Q_OBJECT

public:
    explicit VoiceCommandWorker(QObject* parent = nullptr);
    ~VoiceCommandWorker() override;

    void setEngine(SpeechToTextInterface* engine, bool takeOwnership);
    SpeechToTextInterface* engine() const { return _engine; }

    void setIntentParser(IntentParserInterface* parser, bool takeOwnership);
    IntentParserInterface* intentParser() const { return _intentParser; }

public slots:
    void initializeModel(const SttConfig& config);
    void unloadModel();
    void transcribeAudio(const QByteArray& pcmData, const SttConfig& config);

    void initializeNluModel(const NluConfig& config);
    void unloadNluModel();
    void parseIntent(const QString& transcript, const VehicleStateSnapshot& state);

signals:
    void modelInitialized(bool success);
    void modelUnloaded();
    void transcriptionFinished(const SttResult& result);

    void nluModelInitialized(bool success);
    void nluModelUnloaded();
    void intentParsingFinished(const IntentParseResult& result);

private:
    void _ensureIntentParserForConfig(const NluConfig& config);

    SpeechToTextInterface* _engine = nullptr;
    bool _ownsEngine = false;
    SttConfig _currentConfig;

    IntentParserInterface* _intentParser = nullptr;
    bool _ownsIntentParser = false;
    NluConfig _currentNluConfig;
};
