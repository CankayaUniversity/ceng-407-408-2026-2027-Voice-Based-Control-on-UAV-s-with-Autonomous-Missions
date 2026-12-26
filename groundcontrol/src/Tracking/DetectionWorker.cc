#include "DetectionWorker.h"

#include <QtCore/QMetaObject>
#include <QtCore/QTimer>
#include <algorithm>
#include <utility>

#include "QGCLoggingCategory.h"
#include "TrackingModelResolver.h"

QGC_LOGGING_CATEGORY(DetectionWorkerLog, "Tracking.DetectionWorker")

DetectionWorker::DetectionWorker(DetectorFactory detectorFactory, QObject* parent)
    : QObject(parent), _detectorFactory(std::move(detectorFactory)), _rateLimitTimer(new QTimer(this))
{
    _rateLimitTimer->setSingleShot(true);
    _rateLimitTimer->setTimerType(Qt::PreciseTimer);
    (void) connect(_rateLimitTimer, &QTimer::timeout, this, &DetectionWorker::_processLatestFrame);
    _trackingClock.start();
}

DetectionWorker::~DetectionWorker() = default;

void DetectionWorker::submitFrame(const QVideoFrame& frame)
{
    if (_mailbox.put(frame)) {
        (void) QMetaObject::invokeMethod(this, &DetectionWorker::_processLatestFrame, Qt::QueuedConnection);
    }
}

quint64 DetectionWorker::invalidate()
{
    const quint64 generation = ++_generation;
    _mailbox.clear();
    return generation;
}

void DetectionWorker::start(const DetectionConfig& config, quint64 generation)
{
    stop();
    if (generation != _generation) {
        return;  // Switched off again while this request was queued
    }
    _config = config;

    TrackingModel model;
    QString errorString;
    const QStringList directories =
        config.modelDirectories.isEmpty() ? TrackingModelResolver::searchDirectories() : config.modelDirectories;

    _detector = _detectorFactory ? _detectorFactory() : nullptr;
    if (!_detector) {
        _fail(generation, DetectionError::NoEngine, QStringLiteral("This build does not support object detection"));
        return;
    }
    if (!TrackingModelResolver::resolve(directories, model, errorString)) {
        _fail(generation, model.modelPath.isEmpty() ? DetectionError::ModelNotFound : DetectionError::InvalidModel,
              errorString);
        return;
    }
    _modelConfig = {model.modelPath, static_cast<int>(model.labels.size()), config.threadCount, config.useGpu};
    if (!_loadModel()) {
        _fail(generation, DetectionError::InvalidModel, _detector->errorString());
        return;
    }

    _preprocessor.emplace(_detector->inputSize());
    // Uncertain detections are only used to find known objects again.
    _postprocessor = YoloPostprocessor({.confidenceThreshold = config.tracking.lowConfidence});
    _tracker.reset(config.tracking);
    _timingSummaryAge.start();
    _reportedDroppedCount = _mailbox.droppedCount();
    emit started(generation, model.labels);
}

void DetectionWorker::stop()
{
    _rateLimitTimer->stop();
    _detector.reset();
    _preprocessor.reset();
    _timingStats.reset();
    _lastDetectionStart.invalidate();
}

void DetectionWorker::_processLatestFrame()
{
    if (!_detector) {
        _mailbox.clear();
        return;
    }
    if (_rateLimitTimer->isActive()) {
        return;
    }
    if (_lastDetectionStart.isValid()) {
        const qint64 minimumInterval = Q_INT64_C(1000000000) / std::max(_maxDetectionsPerSecond(), 1);
        const qint64 remaining = minimumInterval - _lastDetectionStart.nsecsElapsed();
        if (remaining > 0) {
            // The frame stays in the mailbox, so the detection uses whichever frame is the latest by then.
            _rateLimitTimer->start(static_cast<int>(remaining / 1000000) + 1);
            return;
        }
    }

    // Read before taking the frame: an old frame can then never be reported as belonging to a newer generation.
    const quint64 generation = _generation;
    QVideoFrame frame = _mailbox.take();
    if (!frame.isValid()) {
        return;
    }

    const qint64 frameTime = _trackingClock.elapsed();
    QElapsedTimer stageTimer;
    stageTimer.start();
    _lastDetectionStart.start();
    if (!_preprocessor->process(frame)) {
        const bool readable = _preprocessor->error() != FramePreprocessor::Error::NotCpuReadable;
        _fail(generation, readable ? DetectionError::InvalidFrame : DetectionError::FrameNotReadable,
              _preprocessor->errorString());
        return;
    }
    frame = QVideoFrame();  // Give the buffer back to the video decoder before the slow part
    const qint64 preprocessTime = stageTimer.nsecsElapsed();

    stageTimer.start();
    YoloOutputView output;
    if (!_infer(output)) {
        _fail(generation, DetectionError::InferenceFailed, _detector->errorString());
        return;
    }
    const qint64 inferenceTime = stageTimer.nsecsElapsed();

    stageTimer.start();
    QList<Detection> detections;
    if (!_postprocessor.process(output, _preprocessor->transform(), detections)) {
        _fail(generation, DetectionError::InferenceFailed, QStringLiteral("Model returned an invalid result"));
        return;
    }
    const QList<TrackedObject> objects = _tracker.update(detections, frameTime);
    _timingStats.add(preprocessTime, inferenceTime, stageTimer.nsecsElapsed());

    emit objectsUpdated(generation, objects);
    _logTimingSummary();
}

bool DetectionWorker::_loadModel()
{
    if (!_detector->load(_modelConfig)) {
        return _modelConfig.useGpu && _switchToCpu();
    }
    qCInfo(DetectionWorkerLog).noquote() << "Object detection runs on the" << (_detector->usesGpu() ? "GPU" : "CPU")
                                         << "with up to" << _maxDetectionsPerSecond() << "detections per second";
    return true;
}

bool DetectionWorker::_infer(YoloOutputView& output)
{
    if (_detector->infer(_preprocessor->tensor(), output)) {
        return true;
    }
    return _detector->usesGpu() && _switchToCpu() && _detector->infer(_preprocessor->tensor(), output);
}

bool DetectionWorker::_switchToCpu()
{
    qCWarning(DetectionWorkerLog).noquote()
        << "Object detection cannot use the GPU and switches to the CPU:" << _detector->errorString();
    _modelConfig.useGpu = false;
    _timingStats.reset();  // Do not mix the times of both processors
    return _loadModel();
}

int DetectionWorker::_maxDetectionsPerSecond() const
{
    return _detector->usesGpu() ? _config.maxDetectionsPerSecondOnGpu : _config.maxDetectionsPerSecond;
}

void DetectionWorker::_fail(quint64 generation, DetectionError error, const QString& errorString)
{
    // The message may belong to the detector that stop() destroys.
    const QString message = errorString;
    stop();
    emit failed(generation, error, message);
}

void DetectionWorker::_logTimingSummary()
{
    if (_timingSummaryAge.elapsed() < _config.timingSummaryIntervalMs) {
        return;
    }
    const quint64 droppedCount = _mailbox.droppedCount();
    qCDebug(DetectionWorkerLog).noquote() << "Detection timing:" << _timingStats.summary() << "- skipped"
                                          << (droppedCount - _reportedDroppedCount) << "frames";
    _reportedDroppedCount = droppedCount;
    _timingStats.reset();
    _timingSummaryAge.start();
}
