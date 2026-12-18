#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>

#include "STT/SpeechToTextInterface.h"

/// \brief Background worker executing STT model loading, inference, and memory release
/// on a dedicated QThread (SttWorkerThread).
class SttWorker : public QObject
{
    Q_OBJECT

public:
    explicit SttWorker(QObject* parent = nullptr);
    ~SttWorker() override;

    void setEngine(SpeechToTextInterface* engine, bool takeOwnership);

    SpeechToTextInterface* engine() const { return _engine; }

public slots:
    void initializeModel(const SttConfig& config);
    void unloadModel();
    void transcribeAudio(const QByteArray& pcmData, const SttConfig& config);

signals:
    void modelInitialized(bool success);
    void modelUnloaded();
    void transcriptionFinished(const SttResult& result);

private:
    void _ensureEngineForConfig(const SttConfig& config);

    SpeechToTextInterface* _engine = nullptr;
    bool _ownsEngine = false;
    SttConfig _currentConfig;
};
