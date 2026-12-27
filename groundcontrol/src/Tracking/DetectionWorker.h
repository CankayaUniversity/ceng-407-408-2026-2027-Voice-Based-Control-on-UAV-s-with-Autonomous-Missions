#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtMultimedia/QVideoFrame>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

#include "DetectionTimingStats.h"
#include "FramePreprocessor.h"
#include "LatestFrameMailbox.h"
#include "ObjectDetectorInterface.h"
#include "ObjectTracker.h"
#include "TrackingParameters.h"
#include "TrackingTypes.h"
#include "YoloPostprocessor.h"

class QTimer;

/// Upper limits for the detection rate. On the CPU it keeps time free for the user interface, video decoding and speech
/// recognition. This is the only place to change them.
inline constexpr int kDefaultMaxDetectionsPerSecond = 10;
inline constexpr int kDefaultMaxDetectionsPerSecondOnGpu = 20;

/// \brief Reason why detection stopped by itself.
enum class DetectionError
{
    None,
    NoEngine,          ///< Built without an inference engine
    ModelNotFound,     ///< No model file in any searched directory
    InvalidModel,      ///< The model or its label file cannot be used
    FrameNotReadable,  ///< Video frames stay in GPU memory
    InvalidFrame,      ///< Video frames have an unsupported format or layout
    InferenceFailed,
};

/// \brief Parameters of one detection session.
struct DetectionConfig
{
    QStringList modelDirectories;  ///< Empty to use TrackingModelResolver::searchDirectories()
    int threadCount = 4;           ///< CPU threads used by one inference
    bool useGpu = false;           ///< Try the GPU first. The CPU takes over if the GPU does not work.
    int maxDetectionsPerSecond = kDefaultMaxDetectionsPerSecond;
    int maxDetectionsPerSecondOnGpu = kDefaultMaxDetectionsPerSecondOnGpu;
    int videoTimeoutMs = 1000;            ///< All objects are lost if no frame arrives for this long
    int timingSummaryIntervalMs = 10000;  ///< Time between two timing summaries in the log
    TrackingParameters tracking;
};

/// \brief Loads the model and runs the detection pipeline on a dedicated QThread (DetectionWorkerThread).
///
/// Work is tagged with a generation number. invalidate() starts a new generation, which makes everything that is still
/// queued or running obsolete. The receiver must ignore results of older generations.
class DetectionWorker : public QObject
{
    Q_OBJECT

public:
    using DetectorFactory = std::function<std::unique_ptr<ObjectDetectorInterface>()>;

    /// A null factory, or a factory returning null, means that this build has no inference engine.
    explicit DetectionWorker(DetectorFactory detectorFactory, QObject* parent = nullptr);
    ~DetectionWorker() override;

    /// Hands over the latest video frame. Thread-safe, never blocks on inference.
    void submitFrame(const QVideoFrame& frame);

    /// Starts a new generation, discards the waiting frame and returns the new generation number. Thread-safe.
    quint64 invalidate();

public slots:
    /// Loads the model and reports started() or failed(). Does nothing if the generation is already obsolete.
    void start(const DetectionConfig& config, quint64 generation);

    /// Releases the model and its memory.
    void stop();

signals:
    void started(quint64 generation, const QStringList& labels);
    /// A frame was analyzed. Contains all visible and lost objects, ordered by number.
    void objectsUpdated(quint64 generation, const QList<TrackedObject>& objects);

    /// The worker has stopped itself and stays stopped until the next start().
    void failed(quint64 generation, DetectionError error, const QString& errorString);

private:
    void _processLatestFrame();
    bool _loadModel();
    /// Runs the model on the preprocessed frame, on the CPU if the GPU fails.
    bool _infer(YoloOutputView& output);
    /// Replaces a failed GPU model by a CPU model, which is used until the next start().
    bool _switchToCpu();
    int _maxDetectionsPerSecond() const;
    void _fail(quint64 generation, DetectionError error, const QString& errorString);
    void _logTimingSummary();

    // Shared with other threads
    LatestFrameMailbox _mailbox;
    std::atomic<quint64> _generation = 0;

    // Worker thread only
    const DetectorFactory _detectorFactory;
    DetectionConfig _config;
    std::unique_ptr<ObjectDetectorInterface> _detector;  ///< Null while stopped
    ObjectDetectorInterface::Config _modelConfig;
    std::optional<FramePreprocessor> _preprocessor;
    YoloPostprocessor _postprocessor;
    ObjectTracker _tracker;
    QElapsedTimer _trackingClock;
    QTimer* const _rateLimitTimer;
    QElapsedTimer _lastDetectionStart;
    DetectionTimingStats _timingStats;
    QElapsedTimer _timingSummaryAge;
    quint64 _reportedDroppedCount = 0;
};
