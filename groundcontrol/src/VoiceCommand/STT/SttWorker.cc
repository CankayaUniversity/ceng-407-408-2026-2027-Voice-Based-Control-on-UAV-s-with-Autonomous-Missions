#include "SttWorker.h"

#include "STT/SttEngineFactory.h"

SttWorker::SttWorker(QObject* parent) : QObject(parent) {}

SttWorker::~SttWorker()
{
    if (_ownsEngine && _engine) {
        delete _engine;
        _engine = nullptr;
    }
}

void SttWorker::setEngine(SpeechToTextInterface* engine, bool takeOwnership)
{
    if (_ownsEngine && _engine && _engine != engine) {
        delete _engine;
    }
    _engine = engine;
    _ownsEngine = takeOwnership;
}

void SttWorker::_ensureEngineForConfig(const SttConfig& config)
{
    const SttEngineType expectedType = SttEngineFactory::inferEngineTypeFromPath(config.modelPath);
    if (!_engine ||
        (_ownsEngine && _engine->engineType() != SttEngineType::Custom && _engine->engineType() != expectedType)) {
        setEngine(SttEngineFactory::create(expectedType).release(), true);
    }
}

void SttWorker::initializeModel(const SttConfig& config)
{
    _ensureEngineForConfig(config);
    if (!_engine) {
        emit modelInitialized(false);
        return;
    }
    const bool ok = _engine->initialize(config);
    _currentConfig = config;
    emit modelInitialized(ok);
}

void SttWorker::unloadModel()
{
    if (_engine) {
        _engine->unload();
    }
    _currentConfig = SttConfig();
    emit modelUnloaded();
}

void SttWorker::transcribeAudio(const QByteArray& pcmData, const SttConfig& config)
{
    _ensureEngineForConfig(config);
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
