#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtCore/QThread>

#include "DetectionWorker.h"
#include "TrackingTypes.h"

class QTimer;
class QVideoFrame;

/// \brief Owns the detection worker thread and the on/off state of object detection.
///
/// All functions must be called from the thread the service lives in, and none of them waits for the model or for a
/// running inference. The exception is the destructor, which lets a running inference finish. An error stops detection
/// until start() is called again; there are no automatic retries.
class DetectionService : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(DetectionService)

public:
    enum class State
    {
        Stopped,
        Loading,  ///< The model is being loaded
        Running,
        Error,    ///< Stopped by a problem, see errorString()
    };
    Q_ENUM(State)

    /// Uses the inference engine of this build.
    explicit DetectionService(QObject* parent = nullptr);
    explicit DetectionService(DetectionWorker::DetectorFactory detectorFactory, QObject* parent = nullptr);
    ~DetectionService() override;

    State state() const { return _state; }

    /// Kind of problem in the Error state, otherwise None.
    DetectionError error() const { return _error; }

    /// Description of the problem in the Error state, otherwise empty.
    QString errorString() const { return _errorString; }

    /// Class names of the loaded model, indexed by Detection::classId.
    QStringList labels() const { return _labels; }

    /// Does nothing if detection is already loading or running.
    void start(const DetectionConfig& config = DetectionConfig());

    /// Stops immediately and releases the model as soon as the worker is idle.
    void stop();

public slots:
    /// Offers a video frame. Frames are skipped while the worker is busy, and ignored unless the state is Running.
    void submitFrame(const QVideoFrame& frame);

signals:
    void stateChanged(DetectionService::State state);

    /// A frame was analyzed, the video stopped, or detection was switched off. Contains all visible and lost objects,
    /// ordered by number.
    void objectsUpdated(const QList<TrackedObject>& objects);

private slots:
    void _onStarted(quint64 generation, const QStringList& labels);
    void _onObjectsUpdated(quint64 generation, const QList<TrackedObject>& objects);
    void _onFailed(quint64 generation, DetectionError error, const QString& errorString);
    void _onVideoTimeout();

private:
    void _setState(State state);
    void _clearObjects();

    QThread _workerThread;
    DetectionWorker* _worker = nullptr;
    QTimer* _videoTimer = nullptr;

    State _state = State::Stopped;
    quint64 _generation = 0;       ///< Results of any other generation are obsolete
    quint64 _firstGeneration = 0;  ///< Generation in which the current session was started
    DetectionError _error = DetectionError::None;
    QString _errorString;
    QStringList _labels;
    QList<TrackedObject> _objects;
    int _videoTimeoutMs = 0;
    int _lostTimeoutMs = 0;
    bool _videoStopped = false;
};
