#include "NluWorker.h"

#include "NLU/GoalExpander.h"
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
    _fallbackActive = false;
}

bool NluWorker::_isInjectedOrCustomParser() const
{
    return _intentParser && (!_ownsIntentParser || _intentParser->engineType() == NluEngineType::Custom);
}

void NluWorker::_ensureIntentParserForConfig(const NluConfig& config)
{
    if (_isInjectedOrCustomParser() || _fallbackActive) {
        return;
    }

    const NluEngineType expectedType = IntentParserFactory::inferEngineTypeFromPath(config.modelPath);
    if (!_intentParser || _intentParser->engineType() != expectedType) {
        setIntentParser(IntentParserFactory::create(expectedType).release(), true);
    }
}

void NluWorker::updateConfig(const NluConfig& config)
{
    if (_currentConfig.modelPath != config.modelPath) {
        _fallbackActive = false;
    }
    _currentConfig = config;
}

void NluWorker::initializeModel(const NluConfig& config)
{
    _currentConfig = config;
    _fallbackActive = false;

    if (_isInjectedOrCustomParser()) {
        const bool ok = _intentParser->initialize(config);
        emit activeBackendChanged(_intentParser->backendName(), QString());
        emit modelInitialized(ok);
        return;
    }

    const NluEngineType expectedType = IntentParserFactory::inferEngineTypeFromPath(config.modelPath);
    _ensureIntentParserForConfig(config);

    if (_intentParser && _intentParser->initialize(config)) {
        emit activeBackendChanged(_intentParser->backendName(), QString());
        emit modelInitialized(true);
        return;
    }

    if (expectedType != NluEngineType::Deterministic) {
        setIntentParser(IntentParserFactory::create(NluEngineType::Deterministic).release(), true);
        if (_intentParser && _intentParser->initialize(config)) {
            _fallbackActive = true;
            emit activeBackendChanged(
                _intentParser->backendName(),
                QStringLiteral(
                    "Selected NLU model backend is unavailable; using built-in DeterministicMatcher fallback."));
            emit modelInitialized(true);
            return;
        }
    }

    emit activeBackendChanged(QStringLiteral("none"), QStringLiteral("Failed to initialize NLU parser."));
    emit modelInitialized(false);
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

    IntentParseResult res = _intentParser->parse(transcript, state);
    if (res.success && res.confidence < _currentConfig.confidenceThreshold) {
        res.success = false;
        res.intents.clear();
        res.errorMessage = QStringLiteral("Parsed intent confidence below threshold");
    }
    if (res.success) {
        const auto rawCount = res.intents.size();
        res.intents = GoalExpander::expandIntents(res.intents, state);
        res.hasGeneratedSteps = res.intents.size() > rawCount;
    }
    emit intentParsingFinished(res);
}
