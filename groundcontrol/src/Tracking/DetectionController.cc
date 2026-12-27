#include "DetectionController.h"

#include <QtCore/QDir>
#include <QtMultimedia/QVideoFrame>
#include <utility>

#include "Fact.h"
#include "SettingsManager.h"
#include "TrackingModelResolver.h"
#include "VideoManager.h"
#include "VideoSettings.h"

namespace {

DetectionConfig defaultConfig()
{
    DetectionConfig config;
#ifdef QGC_ENABLE_TRACKING_GPU
    config.useGpu = true;
#endif
    return config;
}

QPointer<DetectionController>& currentInstance()
{
    static QPointer<DetectionController> instance;
    return instance;
}

}  // namespace

DetectionController::DetectionController(QObject* parent) : DetectionController(nullptr, defaultConfig(), parent)
{
    currentInstance() = this;

    // Do not keep the model in memory while the video is disabled in the settings.
    const auto stopWithoutVideo = [this]() {
        if (!VideoManager::instance()->hasVideo()) {
            stop();
        }
    };
    (void) connect(VideoManager::instance(), &VideoManager::hasVideoChanged, this, stopWithoutVideo);
    (void) connect(SettingsManager::instance()->videoSettings()->streamEnabled(), &Fact::rawValueChanged, this,
                   stopWithoutVideo);

    if (supported()) {
        _followVehicle = std::make_unique<FollowVehicle>();
        _follower = std::make_unique<TargetFollower>(_followVehicle.get(), &_selection);
    }
}

DetectionController::DetectionController(DetectionWorker::DetectorFactory detectorFactory,
                                         const DetectionConfig& config, QObject* parent)
    : QObject(parent), _detectorFactory(std::move(detectorFactory)), _config(config)
{}

DetectionController* DetectionController::instance()
{
    return currentInstance();
}

QString DetectionController::unsupportedText()
{
    return tr("This version of QGroundControl does not include object detection.");
}

bool DetectionController::supported()
{
#ifdef QGC_ENABLE_TRACKING_ONNX
    return true;
#else
    return false;
#endif
}

DetectionController::State DetectionController::state() const
{
    if (_service) {
        switch (_service->state()) {
            case DetectionService::State::Stopped:
                return State::Off;
            case DetectionService::State::Loading:
                return State::Loading;
            case DetectionService::State::Running:
                return State::On;
            case DetectionService::State::Error:
                return State::Error;
        }
    }
    return State::Off;
}

void DetectionController::setVideoSink(QVideoSink* videoSink)
{
    if (_videoSink == videoSink) {
        return;
    }
    if (_videoSink) {
        disconnect(_videoSink, nullptr, this, nullptr);
    }
    _videoSink = videoSink;
    if (_videoSink) {
        (void) connect(_videoSink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame& frame) {
            if (_service) {
                _service->submitFrame(frame);
            }
        });
    }
    emit videoSinkChanged();
}

void DetectionController::start()
{
    _createService();
    _service->start(_config);
}

void DetectionController::stop()
{
    if (_service) {
        _service->stop();
    }
}

void DetectionController::_createService()
{
    if (_service) {
        return;
    }
    _service = _detectorFactory ? new DetectionService(_detectorFactory, this) : new DetectionService(this);
    (void) connect(_service, &DetectionService::stateChanged, this, &DetectionController::_onServiceStateChanged);
    (void) connect(_service, &DetectionService::objectsUpdated, this, [this](const QList<TrackedObject>& objects) {
        _detections.setObjects(objects, _service->labels());
        _selection.setObjects(objects, _service->labels());
    });
}

void DetectionController::_onServiceStateChanged()
{
    _errorText = _describeError();
    if (_follower) {
        _follower->setDetectionRunning(state() == State::On);
    }
    emit stateChanged();
}

QString DetectionController::_describeError() const
{
    switch (_service->error()) {
        case DetectionError::None:
            return QString();
        case DetectionError::NoEngine:
            return unsupportedText();
        case DetectionError::ModelNotFound: {
            const QStringList directories = _config.modelDirectories.isEmpty()
                                                ? TrackingModelResolver::searchDirectories()
                                                : _config.modelDirectories;
            return tr("Detection model not found. Copy the .onnx file and its .labels.txt file to %1, then try again.")
                .arg(QDir::toNativeSeparators(directories.last()));
        }
        case DetectionError::InvalidModel:
            return tr("The detection model cannot be used. %1").arg(_service->errorString());
        case DetectionError::FrameNotReadable:
            if (SettingsManager::instance()->videoSettings()->forceCpuVideoPath()->rawValue().toBool()) {
                return tr(
                    "The video is still in GPU memory. Restart QGroundControl to apply the \"Force CPU video "
                    "path\" setting.");
            }
            return tr(
                "Detection cannot read the video from GPU memory. Turn on \"Force CPU video path\" in "
                "Application Settings > Video, then restart QGroundControl.");
        case DetectionError::InvalidFrame:
            return tr("Detection cannot read this video. %1").arg(_service->errorString());
        case DetectionError::InferenceFailed:
            return tr("Detection stopped because of an error. %1").arg(_service->errorString());
    }
    return _service->errorString();
}
