#include "NluWorker.h"

#include "NLU/IntentParserFactory.h"

NluWorker::NluWorker(QObject* parent) : QObject(parent) {}

NluWorker::~NluWorker()
{
    if (_ownsIntentParser && _intentParser) {
        delete _intentParser;
        _intentParser = nullptr;
    }
}

void NluWorker::setIntentParser(IntentParserInterface* parser, bool takeOwnership)
{
    if (_ownsIntentParser && _intentParser && _intentParser != parser) {
        delete _intentParser;
    }
    _intentParser = parser;
    _ownsIntentParser = takeOwnership;
}

void NluWorker::_ensureIntentParserForConfig(const NluConfig& config)
{
    const NluEngineType expectedType = IntentParserFactory::inferEngineTypeFromPath(config.modelPath);
    if (!_intentParser || (_ownsIntentParser && _intentParser->engineType() != NluEngineType::Custom &&
                           _intentParser->engineType() != expectedType)) {
        setIntentParser(IntentParserFactory::create(expectedType).release(), true);
    }
}

void NluWorker::initializeModel(const NluConfig& config)
{
    _ensureIntentParserForConfig(config);
    _currentConfig = config;
    if (!_intentParser) {
        emit modelInitialized(false);
        return;
    }
    const bool ok = _intentParser->initialize(config);
    emit modelInitialized(ok);
}

void NluWorker::unloadModel()
{
    if (_intentParser) {
        _intentParser->unload();
    }
    emit modelUnloaded();
}

void NluWorker::parseIntent(const QString& transcript, const VehicleStateSnapshot& state)
{
    _ensureIntentParserForConfig(_currentConfig);
    if (!_intentParser) {
        IntentParseResult err;
        err.success = false;
        err.rawTranscript = transcript;
        err.confidence = 0.0f;
        err.errorMessage = QStringLiteral("No NLU parser available for model: ") + _currentConfig.modelPath;
        emit intentParsingFinished(err);
        return;
    }
    if (!_intentParser->isLoaded()) {
        if (!_intentParser->initialize(_currentConfig)) {
            emit modelInitialized(false);
            IntentParseResult err;
            err.success = false;
            err.rawTranscript = transcript;
            err.confidence = 0.0f;
            err.errorMessage = QStringLiteral("Failed to initialize NLU model: ") + _currentConfig.modelPath;
            emit intentParsingFinished(err);
            return;
        }
        emit modelInitialized(true);
    }
    const IntentParseResult res = _intentParser->parse(transcript, state);
    emit intentParsingFinished(res);
}
