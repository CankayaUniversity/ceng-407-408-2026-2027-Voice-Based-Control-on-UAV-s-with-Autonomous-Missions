#include "DetectionService.h"

#include <QtCore/QMetaObject>
#include <QtCore/QTimer>
#include <QtMultimedia/QVideoFrame>
#include <algorithm>
#include <utility>

#include "QGCLoggingCategory.h"
#ifdef QGC_ENABLE_TRACKING_ONNX
#include "OnnxYoloDetector.h"
#endif

QGC_LOGGING_CATEGORY(DetectionServiceLog, "Tracking.DetectionService")

namespace {

std::unique_ptr<ObjectDetectorInterface> createDefaultDetector()
{
#ifdef QGC_ENABLE_TRACKING_ONNX
    return std::make_unique<OnnxYoloDetector>();
#else
    return nullptr;
#endif
}

}  // namespace

DetectionService::DetectionService(QObject* parent) : DetectionService(createDefaultDetector, parent) {}

DetectionService::DetectionService(DetectionWorker::DetectorFactory detectorFactory, QObject* parent)
    : QObject(parent), _worker(new DetectionWorker(std::move(detectorFactory))), _videoTimer(new QTimer(this))
{
    _worker->moveToThread(&_workerThread);
    (void) connect(&_workerThread, &QThread::finished, _worker, &QObject::deleteLater);
    (void) connect(_worker, &DetectionWorker::started, this, &DetectionService::_onStarted);
    (void) connect(_worker, &DetectionWorker::objectsUpdated, this, &DetectionService::_onObjectsUpdated);
    (void) connect(_worker, &DetectionWorker::failed, this, &DetectionService::_onFailed);

    _videoTimer->setSingleShot(true);
    (void) connect(_videoTimer, &QTimer::timeout, this, &DetectionService::_onVideoTimeout);

    _workerThread.setObjectName(QStringLiteral("DetectionWorkerThread"));
    _workerThread.start();
}

DetectionService::~DetectionService()
{
    (void) _worker->invalidate();
    _workerThread.quit();
    _workerThread.wait();
}

void DetectionService::start(const DetectionConfig& config)
{
    if (_state == State::Loading || _state == State::Running) {
        return;
    }
    _generation = _worker->invalidate();
    _firstGeneration = _generation;
    _error = DetectionError::None;
    _errorString.clear();
    _labels.clear();
    _videoTimeoutMs = config.videoTimeoutMs;
    _lostTimeoutMs = config.tracking.lostTimeoutMs;
    (void) QMetaObject::invokeMethod(
        _worker, [worker = _worker, config, generation = _generation]() { worker->start(config, generation); },
        Qt::QueuedConnection);
    _setState(State::Loading);
}

void DetectionService::stop()
{
    if (_state == State::Stopped) {
        return;
    }
    _generation = _worker->invalidate();
    _videoTimer->stop();
    _error = DetectionError::None;
    _errorString.clear();
    (void) QMetaObject::invokeMethod(_worker, &DetectionWorker::stop, Qt::QueuedConnection);
    _clearObjects();
    _setState(State::Stopped);
}

void DetectionService::submitFrame(const QVideoFrame& frame)
{
    if (_state != State::Running || !frame.isValid()) {
        return;
    }
    _videoStopped = false;
    _videoTimer->start(_videoTimeoutMs);
    _worker->submitFrame(frame);
}

void DetectionService::_onStarted(quint64 generation, const QStringList& labels)
{
    if (_state != State::Loading || generation != _generation) {
        return;
    }
    _labels = labels;
    _setState(State::Running);
}

void DetectionService::_onObjectsUpdated(quint64 generation, const QList<TrackedObject>& objects)
{
    if (_state != State::Running || generation != _generation) {
        return;
    }
    _objects = objects;
    emit objectsUpdated(_objects);
}

void DetectionService::_onFailed(quint64 generation, DetectionError error, const QString& errorString)
{
    // A video timeout makes results obsolete, but not a failure of the same session: the worker has stopped.
    const bool active = _state == State::Loading || _state == State::Running;
    if (!active || generation < _firstGeneration) {
        return;
    }
    qCWarning(DetectionServiceLog).noquote() << "Object detection stopped:" << errorString;
    _generation = _worker->invalidate();
    _videoTimer->stop();
    _error = error;
    _errorString = errorString;
    _clearObjects();
    _setState(State::Error);
}

void DetectionService::_onVideoTimeout()
{
    // Detection keeps running and continues with the next frame.
    _generation = _worker->invalidate();
    if (_videoStopped) {
        _clearObjects();
        return;
    }
    _videoStopped = true;
    if (_objects.isEmpty()) {
        return;
    }
    // The worker cannot do this without frames.
    for (TrackedObject& object : _objects) {
        object.lost = true;
    }
    emit objectsUpdated(_objects);
    _videoTimer->start(std::max(_lostTimeoutMs - _videoTimeoutMs, 0));
}

void DetectionService::_setState(State state)
{
    if (_state != state) {
        _state = state;
        emit stateChanged(_state);
    }
}

void DetectionService::_clearObjects()
{
    if (!_objects.isEmpty()) {
        _objects.clear();
        emit objectsUpdated(_objects);
    }
}
