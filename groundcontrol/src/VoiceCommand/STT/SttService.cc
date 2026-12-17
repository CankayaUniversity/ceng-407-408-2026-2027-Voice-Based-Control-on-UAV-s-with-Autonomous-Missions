#include "SttService.h"

#include <QtCore/QMetaObject>

#include "Fact.h"
#include "QGCLoggingCategory.h"
#include "STT/SttModelManager.h"
#include "STT/SttWorker.h"

QGC_LOGGING_CATEGORY(SttServiceLog, "VoiceCommand.SttService")

SttService::SttService(SttModelManager* modelManager, std::function<bool()> isSessionBusy, QObject* parent)
    : QObject(parent),
      _modelManager(modelManager ? modelManager : SttModelManager::instance()),
      _isSessionBusy(std::move(isSessionBusy)),
      _idleUnloadTimer(new QTimer(this))
{
    qRegisterMetaType<SttConfig>("SttConfig");
    qRegisterMetaType<SttResult>("SttResult");

    _worker = new SttWorker();
    _worker->moveToThread(&_workerThread);
    (void) connect(&_workerThread, &QThread::finished, _worker, &QObject::deleteLater);

    (void) connect(this, &SttService::_requestInitializeModel, _worker, &SttWorker::initializeModel);
    (void) connect(this, &SttService::_requestUnloadModel, _worker, &SttWorker::unloadModel);
    (void) connect(this, &SttService::_requestTranscribeAudio, _worker, &SttWorker::transcribeAudio);
    (void) connect(_worker, &SttWorker::modelInitialized, this, &SttService::handleModelInitialized);
    (void) connect(_worker, &SttWorker::modelUnloaded, this, &SttService::_onModelUnloaded);
    (void) connect(_worker, &SttWorker::transcriptionFinished, this, &SttService::transcriptionFinished);

    _workerThread.setObjectName(QStringLiteral("SttWorkerThread"));
    _workerThread.start();

    if (_modelManager) {
        (void) connect(_modelManager, &SttModelManager::isModelAvailableChanged, this,
                       &SttService::_onModelAvailableChanged);
        (void) connect(_modelManager, &SttModelManager::selectedModelChanged, this, &SttService::_onSettingsChanged);
    }

    _idleUnloadTimer->setSingleShot(true);
    (void) connect(_idleUnloadTimer, &QTimer::timeout, this, &SttService::_onIdleTimeout);
}

SttService::~SttService()
{
    if (_idleUnloadTimer) {
        _idleUnloadTimer->stop();
    }
    _workerThread.quit();
    _workerThread.wait();
}

void SttService::init(Fact* selectedModelFact, Fact* languageFact, Fact* useGpuFact, Fact* idleUnloadTimeoutFact)
{
    if (_languageFact) {
        disconnect(_languageFact, &Fact::rawValueChanged, this, &SttService::_onSettingsChanged);
    }
    if (_useGpuFact) {
        disconnect(_useGpuFact, &Fact::rawValueChanged, this, &SttService::_onSettingsChanged);
    }
    if (_idleUnloadTimeoutFact) {
        disconnect(_idleUnloadTimeoutFact, &Fact::rawValueChanged, this, &SttService::_onSettingsChanged);
    }

    _languageFact = languageFact;
    _useGpuFact = useGpuFact;
    _idleUnloadTimeoutFact = idleUnloadTimeoutFact;

    if (_languageFact) {
        (void) connect(_languageFact, &Fact::rawValueChanged, this, &SttService::_onSettingsChanged);
    }
    if (_useGpuFact) {
        (void) connect(_useGpuFact, &Fact::rawValueChanged, this, &SttService::_onSettingsChanged);
    }
    if (_idleUnloadTimeoutFact) {
        _idleUnloadTimeoutMs = _idleUnloadTimeoutFact->rawValue().toInt() * 1000;
        _keepModelInMemory = (_idleUnloadTimeoutMs == 0);
        (void) connect(_idleUnloadTimeoutFact, &Fact::rawValueChanged, this, &SttService::_onSettingsChanged);
    }

    if (_modelManager) {
        _modelManager->init(selectedModelFact);
    }
}

int SttService::languageSettingIndex() const
{
    return _languageFact ? _languageFact->rawValue().toInt() : 0;
}

bool SttService::isModelAvailable() const
{
    if (!_modelCheckEnabled) {
        return true;
    }

    return _modelManager ? _modelManager->isModelAvailable() : false;
}

void SttService::setModelCheckEnabled(bool enabled)
{
    if (_modelCheckEnabled != enabled) {
        _modelCheckEnabled = enabled;
        emit modelAvailableChanged(isModelAvailable());
    }
}

void SttService::setEngine(SpeechToTextInterface* engine, bool takeOwnership)
{
    if (_worker) {
        if (_workerThread.isRunning()) {
            QMetaObject::invokeMethod(
                _worker, [worker = _worker, engine, takeOwnership]() { worker->setEngine(engine, takeOwnership); },
                Qt::BlockingQueuedConnection);
        } else {
            _worker->setEngine(engine, takeOwnership);
        }
    }

    _isModelLoaded = (engine && engine->isLoaded());
    emit modelLoadedChanged(_isModelLoaded);
}

SpeechToTextInterface* SttService::engine() const
{
    return _worker ? _worker->engine() : nullptr;
}

void SttService::setIdleUnloadTimeout(int timeoutMs)
{
    _idleUnloadTimeoutMs = timeoutMs;
}

void SttService::setKeepModelInMemory(bool keepInMemory)
{
    _keepModelInMemory = keepInMemory;

    if (_keepModelInMemory && _idleUnloadTimer) {
        _idleUnloadTimer->stop();
    } else if (_isModelLoaded && (!_isSessionBusy || !_isSessionBusy()) && _idleUnloadTimeoutMs > 0) {
        _idleUnloadTimer->start(_idleUnloadTimeoutMs);
    }
}

SttConfig SttService::currentResolvedConfig() const
{
    if (!_modelManager) {
        return SttConfig();
    }
    const bool useGpu = _useGpuFact ? _useGpuFact->rawValue().toBool() : false;
    return _modelManager->currentResolvedConfig(languageSettingIndex(), useGpu);
}

bool SttService::prewarm()
{
    if (_isModelLoaded || !_modelManager || !_modelManager->isModelAvailable()) {
        return false;
    }

    const SttConfig config = currentResolvedConfig();
    qCDebug(SttServiceLog) << "Pre-warming STT model:" << config.modelPath;
    emit _requestInitializeModel(config);
    return true;
}

void SttService::transcribe(const QByteArray& pcmData)
{
    emit _requestTranscribeAudio(pcmData, currentResolvedConfig());
}

void SttService::stopIdleTimer()
{
    if (_idleUnloadTimer) {
        _idleUnloadTimer->stop();
    }
}

void SttService::scheduleIdleUnload()
{
    if (_isModelLoaded && !_keepModelInMemory && _idleUnloadTimeoutMs > 0) {
        _idleUnloadTimer->start(_idleUnloadTimeoutMs);
    }
}

void SttService::handleTranscriptionCompleted(const SttResult& result)
{
    if (!_keepModelInMemory && _idleUnloadTimeoutMs > 0) {
        _idleUnloadTimer->start(_idleUnloadTimeoutMs);
    }
    if (result.success && !result.text.trimmed().isEmpty()) {
        _isModelLoaded = true;
    }
}

void SttService::handleModelInitialized(bool success)
{
    if (_isModelLoaded != success) {
        _isModelLoaded = success;
        emit modelLoadedChanged(_isModelLoaded);
    }
    emit modelInitialized(success);
    if (success && (!_isSessionBusy || !_isSessionBusy())) {
        scheduleIdleUnload();
    }

    qCDebug(SttServiceLog) << "STT model initialized in worker thread, loaded:" << _isModelLoaded;
}

void SttService::_onSettingsChanged()
{
    if (_idleUnloadTimeoutFact) {
        _idleUnloadTimeoutMs = _idleUnloadTimeoutFact->rawValue().toInt() * 1000;
        setKeepModelInMemory(_idleUnloadTimeoutMs == 0);
    }

    if (_isModelLoaded && _modelManager && _modelManager->isModelAvailable()) {
        const SttConfig cfg = currentResolvedConfig();
        qCDebug(SttServiceLog) << "STT settings updated, re-initializing loaded model:" << "Model:" << cfg.modelPath
                               << "Language:" << cfg.language << "Use GPU:" << cfg.useGpu;
        emit _requestInitializeModel(cfg);
    }
}

void SttService::_onModelAvailableChanged(bool available)
{
    Q_UNUSED(available);
    emit modelAvailableChanged(isModelAvailable());
}

void SttService::_onModelUnloaded()
{
    if (_isModelLoaded) {
        _isModelLoaded = false;
        emit modelLoadedChanged(false);
    }

    qCDebug(SttServiceLog) << "STT model unloaded in worker thread";
}

void SttService::_onIdleTimeout()
{
    if ((!_isSessionBusy || !_isSessionBusy()) && !_keepModelInMemory) {
        qCDebug(SttServiceLog) << "Idle unload timeout reached; releasing STT model from memory";
        emit _requestUnloadModel();
    } else if (!_keepModelInMemory && _idleUnloadTimeoutMs > 0) {
        _idleUnloadTimer->start(_idleUnloadTimeoutMs);
    }
}
