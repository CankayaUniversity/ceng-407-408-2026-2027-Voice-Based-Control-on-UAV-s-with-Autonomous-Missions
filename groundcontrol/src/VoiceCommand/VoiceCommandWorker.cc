#include "VoiceCommandWorker.h"

#include "NLU/IntentParserFactory.h"
#include "STT/SttEngineFactory.h"

VoiceCommandWorker::VoiceCommandWorker(QObject* parent) : QObject(parent) {}

VoiceCommandWorker::~VoiceCommandWorker()
{
    if (_ownsEngine && _engine) {
        delete _engine;
        _engine = nullptr;
    }
    if (_ownsIntentParser && _intentParser) {
        delete _intentParser;
        _intentParser = nullptr;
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

void VoiceCommandWorker::setIntentParser(IntentParserInterface* parser, bool takeOwnership)
{
    if (_ownsIntentParser && _intentParser && _intentParser != parser) {
        delete _intentParser;
    }
    _intentParser = parser;
    _ownsIntentParser = takeOwnership;
}

void VoiceCommandWorker::_ensureIntentParserForConfig(const NluConfig& config)
{
    const NluEngineType expectedType = IntentParserFactory::inferEngineTypeFromPath(config.modelPath);
    if (!_intentParser || (_ownsIntentParser && _intentParser->engineType() != NluEngineType::Custom &&
                           _intentParser->engineType() != expectedType)) {
        setIntentParser(IntentParserFactory::create(expectedType).release(), true);
    }
}

void VoiceCommandWorker::initializeNluModel(const NluConfig& config)
{
    _ensureIntentParserForConfig(config);
    _currentNluConfig = config;
    if (!_intentParser) {
        emit nluModelInitialized(false);
        return;
    }
    const bool ok = _intentParser->initialize(config);
    emit nluModelInitialized(ok);
}

void VoiceCommandWorker::unloadNluModel()
{
    if (_intentParser) {
        _intentParser->unload();
    }
    emit nluModelUnloaded();
}

void VoiceCommandWorker::parseIntent(const QString& transcript, const VehicleStateSnapshot& state)
{
    _ensureIntentParserForConfig(_currentNluConfig);
    if (!_intentParser) {
        IntentParseResult err;
        err.success = false;
        err.rawTranscript = transcript;
        err.confidence = 0.0f;
        err.errorMessage = QStringLiteral("No NLU parser available for model: ") + _currentNluConfig.modelPath;
        emit intentParsingFinished(err);
        return;
    }
    if (!_intentParser->isLoaded()) {
        if (!_intentParser->initialize(_currentNluConfig)) {
            emit nluModelInitialized(false);
            IntentParseResult err;
            err.success = false;
            err.rawTranscript = transcript;
            err.confidence = 0.0f;
            err.errorMessage = QStringLiteral("Failed to initialize NLU model: ") + _currentNluConfig.modelPath;
            emit intentParsingFinished(err);
            return;
        }
        emit nluModelInitialized(true);
    }
    const IntentParseResult res = _intentParser->parse(transcript, state);
    emit intentParsingFinished(res);
}
