#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtMultimedia/QVideoSink>
#include <QtQmlIntegration/QtQmlIntegration>
#include <memory>

#include "DetectionListModel.h"
#include "DetectionService.h"
#include "FollowVehicle.h"
#include "ObjectSelection.h"
#include "TargetFollower.h"

/// \brief Connects object detection to the live video and to the user interface.
///
/// The worker thread is created when detection is switched on for the first time.
class DetectionController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_DISABLE_COPY_MOVE(DetectionController)

    /// False if this build has no detection engine. The user interface must then not show anything.
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    /// Explains the Error state to the user, otherwise empty.
    Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)
    Q_PROPERTY(DetectionListModel* detections READ detections CONSTANT)
    Q_PROPERTY(ObjectSelection* selection READ selection CONSTANT)
    /// Lets the vehicle follow the selected object. Null if this build has no detection engine.
    Q_PROPERTY(TargetFollower* follower READ follower CONSTANT)
    /// Video that is analyzed.
    Q_PROPERTY(QVideoSink* videoSink READ videoSink WRITE setVideoSink NOTIFY videoSinkChanged)

public:
    enum class State
    {
        Off,
        Loading,
        On,
        Error,
    };
    Q_ENUM(State)

    explicit DetectionController(QObject* parent = nullptr);

    /// For tests: uses the given engine and parameters, and does not create a follower.
    DetectionController(DetectionWorker::DetectorFactory detectorFactory, const DetectionConfig& config,
                        QObject* parent = nullptr);

    /// The object that the user interface uses. Null before the user interface has created it.
    static DetectionController* instance();

    static bool supported();

    /// Tells the user that supported() is false.
    static QString unsupportedText();

    State state() const;

    QString errorText() const { return _errorText; }

    DetectionListModel* detections() { return &_detections; }

    ObjectSelection* selection() { return &_selection; }

    TargetFollower* follower() { return _follower.get(); }

    QVideoSink* videoSink() const { return _videoSink; }

    void setVideoSink(QVideoSink* videoSink);

    /// Switches detection on. Also used to try again after an error.
    Q_INVOKABLE void start();

    /// Switches detection off, or dismisses an error.
    Q_INVOKABLE void stop();

signals:
    void stateChanged();
    void videoSinkChanged();

private:
    void _createService();
    void _onServiceStateChanged();
    QString _describeError() const;

    const DetectionWorker::DetectorFactory _detectorFactory;  ///< Null to use the engine of this build
    const DetectionConfig _config;
    DetectionListModel _detections;
    ObjectSelection _selection;
    std::unique_ptr<FollowVehicle> _followVehicle;
    std::unique_ptr<TargetFollower> _follower;
    DetectionService* _service = nullptr;
    QPointer<QVideoSink> _videoSink;
    QString _errorText;
};
