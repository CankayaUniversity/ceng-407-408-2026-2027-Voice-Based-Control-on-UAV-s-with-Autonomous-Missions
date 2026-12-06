#include "VoiceCommandWorker.h"

#include "STT/SttEngineFactory.h"

VoiceCommandWorker::VoiceCommandWorker(QObject* parent) : QObject(parent) {}

VoiceCommandWorker::~VoiceCommandWorker()
{
    if (_ownsEngine && _engine) {
        delete _engine;
        _engine = nullptr;
    }
}

void VoiceCommandWorker::setEngine(SpeechToTextInterface* engine, bool takeOwnership)
{
    if (_ownsEngine && _engine && _engine != engine) {
        delete _engine;
    }
    _engine = engine;
    _ownsEngine = takeOwnership;
}

void VoiceCommandWorker::initializeModel(const SttConfig& config)
{
    const SttEngineType expectedType = SttEngineFactory::inferEngineTypeFromPath(config.modelPath);
    if (!_engine ||
        (_ownsEngine && _engine->engineType() != SttEngineType::Custom && _engine->engineType() != expectedType)) {
        setEngine(SttEngineFactory::create(expectedType).release(), true);
    }
    if (!_engine) {
        emit modelInitialized(false);
        return;
    }
    const bool ok = _engine->initialize(config);
    _currentConfig = config;
    emit modelInitialized(ok);
}

void VoiceCommandWorker::unloadModel()
{
    if (_engine) {
        _engine->unload();
    }
    _currentConfig = SttConfig();
    emit modelUnloaded();
}

void VoiceCommandWorker::transcribeAudio(const QByteArray& pcmData, const SttConfig& config)
{
    const SttEngineType expectedType = SttEngineFactory::inferEngineTypeFromPath(config.modelPath);
    if (!_engine ||
        (_ownsEngine && _engine->engineType() != SttEngineType::Custom && _engine->engineType() != expectedType)) {
        setEngine(SttEngineFactory::create(expectedType).release(), true);
    }
    if (!_engine) {
        SttResult err;
        err.success = false;
        err.errorMessage = QStringLiteral("No STT engine available for model: ") + config.modelPath;
        emit transcriptionFinished(err);
        return;
    }
    if (!_engine->isLoaded() || _currentConfig.modelPath != config.modelPath ||
        _currentConfig.useGpu != config.useGpu || _currentConfig.language != config.language) {
        if (!_engine->initialize(config)) {
            SttResult err;
            err.success = false;
            err.errorMessage = QStringLiteral("Failed to initialize STT model: ") + config.modelPath;
            emit transcriptionFinished(err);
            return;
        }
        _currentConfig = config;
    }
    const SttResult res = _engine->transcribe(pcmData);
    emit transcriptionFinished(res);
}
