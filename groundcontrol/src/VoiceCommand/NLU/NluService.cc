#include "NluService.h"

#include <QtCore/QMetaObject>

#include "NLU/NluModelResolver.h"
#include "NLU/NluWorker.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(NluServiceLog, "VoiceCommand.NluService")

NluService::NluService(std::function<bool()> isSessionBusy, std::function<int()> languageIndexProvider,
                       QObject* parent)
    : QObject(parent),
      _isSessionBusy(std::move(isSessionBusy)),
      _languageIndexProvider(std::move(languageIndexProvider)),
      _idleUnloadTimer(new QTimer(this))
{
    qRegisterMetaType<NluConfig>("NluConfig");
    qRegisterMetaType<VehicleStateSnapshot>("VehicleStateSnapshot");
    qRegisterMetaType<IntentParseResult>("IntentParseResult");

    _worker = new NluWorker();
    _worker->moveToThread(&_workerThread);
    (void) connect(&_workerThread, &QThread::finished, _worker, &QObject::deleteLater);

    (void) connect(this, &NluService::_requestInitializeModel, _worker, &NluWorker::initializeModel);
    (void) connect(this, &NluService::_requestUnloadModel, _worker, &NluWorker::unloadModel);
    (void) connect(this, &NluService::_requestParseIntent, _worker, &NluWorker::parseIntent);
    (void) connect(_worker, &NluWorker::modelInitialized, this, &NluService::_onModelInitialized);
    (void) connect(_worker, &NluWorker::modelUnloaded, this, &NluService::_onModelUnloaded);
    (void) connect(_worker, &NluWorker::intentParsingFinished, this, &NluService::_onWorkerIntentParsingFinished);

    _workerThread.setObjectName(QStringLiteral("NluWorkerThread"));
    _workerThread.start();

    _idleUnloadTimer->setSingleShot(true);
    (void) connect(_idleUnloadTimer, &QTimer::timeout, this, &NluService::_onIdleTimeout);
}

NluService::~NluService()
{
    if (_idleUnloadTimer) {
        _idleUnloadTimer->stop();
    }
    _workerThread.quit();
    _workerThread.wait();
}

void NluService::setIntentParser(IntentParserInterface* parser, bool takeOwnership)
{
    if (_worker) {
        if (_workerThread.isRunning()) {
            QMetaObject::invokeMethod(
                _worker, [worker = _worker, parser, takeOwnership]() { worker->setIntentParser(parser, takeOwnership); },
                Qt::BlockingQueuedConnection);
        } else {
            _worker->setIntentParser(parser, takeOwnership);
        }
    }

    const bool loaded = (parser && parser->isLoaded());
    if (_isModelLoaded != loaded) {
        _isModelLoaded = loaded;
        emit modelLoadedChanged(_isModelLoaded);
    }
}

IntentParserInterface* NluService::intentParser() const
{
    return _worker ? _worker->intentParser() : nullptr;
}

void NluService::setIdleUnloadTimeout(int timeoutMs)
{
    _idleUnloadTimeoutMs = timeoutMs;
}

void NluService::setKeepModelInMemory(bool keepInMemory)
{
    _keepModelInMemory = keepInMemory;

    if (_keepModelInMemory && _idleUnloadTimer) {
        _idleUnloadTimer->stop();
    } else if (_isModelLoaded && (!_isSessionBusy || !_isSessionBusy()) && _idleUnloadTimeoutMs > 0) {
        _idleUnloadTimer->start(_idleUnloadTimeoutMs);
    }
}

NluConfig NluService::currentResolvedConfig() const
{
    const int langIdx = _languageIndexProvider ? _languageIndexProvider() : 0;
    return NluModelResolver::resolveConfig(langIdx, QString(), false);
}

bool NluService::prewarm()
{
    if (_isModelLoaded) {
        return false;
    }

    const NluConfig config = currentResolvedConfig();
    qCDebug(NluServiceLog) << "Pre-warming NLU model:"
                           << (config.modelPath.isEmpty() ? QStringLiteral("deterministic") : config.modelPath);
    emit _requestInitializeModel(config);
    return true;
}

void NluService::parse(const QString& transcript, const VehicleStateSnapshot& state)
{
    _inFlightParseGeneration = ++_parseGeneration;
    emit _requestParseIntent(transcript, state);
}

void NluService::cancelInFlightParse()
{
    ++_parseGeneration;
    _inFlightParseGeneration = 0;
}

void NluService::stopIdleTimer()
{
    if (_idleUnloadTimer) {
        _idleUnloadTimer->stop();
    }
}

void NluService::scheduleIdleUnload()
{
    if (_isModelLoaded && !_keepModelInMemory && _idleUnloadTimeoutMs > 0) {
        _idleUnloadTimer->start(_idleUnloadTimeoutMs);
    }
}

void NluService::_onModelInitialized(bool success)
{
    if (_isModelLoaded != success) {
        _isModelLoaded = success;
        emit modelLoadedChanged(_isModelLoaded);
    }
    emit modelInitialized(success);
    if (success && (!_isSessionBusy || !_isSessionBusy())) {
        scheduleIdleUnload();
    }

    qCDebug(NluServiceLog) << "NLU model initialized in worker thread, loaded:" << _isModelLoaded;
}

void NluService::_onModelUnloaded()
{
    if (_isModelLoaded) {
        _isModelLoaded = false;
        emit modelLoadedChanged(false);
    }

    qCDebug(NluServiceLog) << "NLU model unloaded in worker thread";
}

void NluService::_onWorkerIntentParsingFinished(const IntentParseResult& parsed)
{
    if (!_keepModelInMemory && _idleUnloadTimeoutMs > 0) {
        _idleUnloadTimer->start(_idleUnloadTimeoutMs);
    }

    if (_inFlightParseGeneration == 0 || _inFlightParseGeneration != _parseGeneration) {
        return;
    }
    _inFlightParseGeneration = 0;

    emit parsingFinished(parsed);
}

void NluService::_onIdleTimeout()
{
    if ((!_isSessionBusy || !_isSessionBusy()) && !_keepModelInMemory) {
        qCDebug(NluServiceLog) << "NLU idle unload timeout reached; releasing NLU model from memory";
        emit _requestUnloadModel();
    } else if (!_keepModelInMemory && _idleUnloadTimeoutMs > 0) {
        _idleUnloadTimer->start(_idleUnloadTimeoutMs);
    }
}
