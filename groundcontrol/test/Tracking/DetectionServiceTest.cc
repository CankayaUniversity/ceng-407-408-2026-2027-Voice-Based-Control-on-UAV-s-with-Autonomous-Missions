#include "DetectionServiceTest.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QLoggingCategory>
#include <QtCore/QMutex>
#include <QtCore/QSemaphore>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <algorithm>
#include <array>

#include "DetectionService.h"
#include "LogManager.h"
#include "TestVideoFrame.h"

using State = DetectionService::State;

namespace {

constexpr int kUnlimitedRate = 100000;
constexpr auto kServiceCategory = "Tracking.DetectionService";
constexpr auto kWorkerCategory = "Tracking.DetectionWorker";

/// A point at which a test can hold the worker thread.
class Gate
{
public:
    void close() { _closed = true; }

    void open()
    {
        _closed = false;
        _passes.release();
    }

    bool isHolding() const { return _holding; }

    /// Called on the worker thread. Gives up eventually so that a failing test cannot hang.
    void pass()
    {
        if (_closed) {
            _holding = true;
            (void) _passes.tryAcquire(1, TestTimeout::longMs());
            _holding = false;
        }
    }

private:
    std::atomic<bool> _closed = false;
    std::atomic<bool> _holding = false;
    QSemaphore _passes;
};

/// State shared between a test and the fake detectors, which live on the worker thread.
struct FakeEngine
{
    std::atomic<int> liveCount = 0;
    std::atomic<int> loadCount = 0;
    std::atomic<bool> failLoad = false;
    std::atomic<bool> failInference = false;
    std::atomic<int> gpuLoadCount = 0;
    std::atomic<bool> failGpuLoad = false;
    std::atomic<bool> failGpuInference = false;
    std::atomic<QThread*> thread = nullptr;
    Gate loadGate;
    Gate inferenceGate;

    void addInference(int frameNumber)
    {
        const QMutexLocker locker(&_mutex);
        _frameNumbers.append(frameNumber);
        _inferenceTimes.append(_clock.nsecsElapsed());
    }

    QList<int> frameNumbers() const
    {
        const QMutexLocker locker(&_mutex);
        return _frameNumbers;
    }

    int inferenceCount() const { return static_cast<int>(frameNumbers().size()); }

    /// Time between the first and the last inference.
    double inferenceSpanMs() const
    {
        const QMutexLocker locker(&_mutex);
        return static_cast<double>(_inferenceTimes.last() - _inferenceTimes.first()) / 1e6;
    }

    FakeEngine() { _clock.start(); }

private:
    mutable QMutex _mutex;
    QElapsedTimer _clock;
    QList<int> _frameNumbers;
    QList<qint64> _inferenceTimes;
};

/// Reports one object per frame whose confidence is the brightness of the frame.
class FakeDetector : public ObjectDetectorInterface
{
public:
    explicit FakeDetector(FakeEngine& engine) : _engine(engine) { ++_engine.liveCount; }

    ~FakeDetector() override { --_engine.liveCount; }

    bool load(const Config& config) override
    {
        ++_engine.loadCount;
        if (config.useGpu) {
            ++_engine.gpuLoadCount;
        }
        _engine.thread = QThread::currentThread();
        _engine.loadGate.pass();
        _loaded = !_engine.failLoad && !(config.useGpu && _engine.failGpuLoad);
        _usesGpu = _loaded && config.useGpu;
        return _loaded;
    }

    void unload() override { _loaded = false; }

    bool isLoaded() const override { return _loaded; }

    bool usesGpu() const override { return _usesGpu; }

    QSize inputSize() const override { return QSize(8, 8); }

    bool infer(std::span<const float> input, YoloOutputView& output) override
    {
        const float brightness = input[input.size() / 2];
        _engine.addInference(qRound(brightness * 255.0f));
        _engine.inferenceGate.pass();
        if (_engine.failInference || (_usesGpu && _engine.failGpuInference)) {
            return false;
        }
        _output = {4.0f, 4.0f, 4.0f, 4.0f, brightness};
        output = {_output, 5, 1};
        return true;
    }

    QString errorString() const override { return QStringLiteral("Simulated engine failure"); }

private:
    FakeEngine& _engine;
    bool _loaded = false;
    bool _usesGpu = false;
    std::array<float, 5> _output = {};
};

/// Frame number and brightness are the same value, so a detection reveals its frame. Must be above the threshold (102).
QVideoFrame numberedFrame(int number)
{
    QVideoFrameFormat format(QSize(16, 16), QVideoFrameFormat::Format_Y8);
    format.setColorRange(QVideoFrameFormat::ColorRange_Full);
    return TestFrameSource{format, [number](int, int) { return QColor(number, number, number); }}.frame();
}

/// The engine outlives the service, and the worker is released before the service shuts down in case a test fails.
class Fixture
{
public:
    Fixture()
    {
        for (const auto& [name, content] :
             {std::pair(QStringLiteral("fake.onnx"), "model"), std::pair(QStringLiteral("fake.labels.txt"), "thing")}) {
            QFile file(modelDirectory.filePath(name));
            if (file.open(QIODevice::WriteOnly)) {
                file.write(content);
            }
        }
        config.modelDirectories = {modelDirectory.path()};
        config.maxDetectionsPerSecond = kUnlimitedRate;
        config.maxDetectionsPerSecondOnGpu = kUnlimitedRate;
        config.videoTimeoutMs = TestTimeout::longMs();
        // Report every detection unchanged, so that it reveals its frame.
        config.tracking.confirmationHits = 1;
        config.tracking.confidenceSmoothing = 1.0f;
        service = std::make_unique<DetectionService>([this]() { return std::make_unique<FakeDetector>(engine); });
        updates = std::make_unique<QSignalSpy>(service.get(), &DetectionService::objectsUpdated);
        states = std::make_unique<QSignalSpy>(service.get(), &DetectionService::stateChanged);
    }

    ~Fixture()
    {
        engine.loadGate.open();
        engine.inferenceGate.open();
    }

    bool startAndWait()
    {
        service->start(config);
        return QTest::qWaitFor([this]() { return service->state() == State::Running; }, TestTimeout::mediumMs());
    }

    /// Submits a frame and waits until the fake detector is held inside the inference.
    bool holdInference(int frameNumber)
    {
        engine.inferenceGate.close();
        service->submitFrame(numberedFrame(frameNumber));
        return QTest::qWaitFor([this]() { return engine.inferenceGate.isHolding(); }, TestTimeout::mediumMs());
    }

    /// Runs everything that is queued on the worker thread, then the replies it sent to this thread.
    void settle()
    {
        QObject context;
        bool workerDone = false;
        QObject workerContext;
        workerContext.moveToThread(engine.thread);
        QMetaObject::invokeMethod(
            &workerContext,
            [&]() {
                workerContext.moveToThread(context.thread());
                QMetaObject::invokeMethod(&context, [&workerDone]() { workerDone = true; }, Qt::QueuedConnection);
            },
            Qt::QueuedConnection);
        QTRY_VERIFY_WITH_TIMEOUT(workerDone, TestTimeout::longMs());
    }

    QList<TrackedObject> lastObjects() const
    {
        return updates->isEmpty() ? QList<TrackedObject>() : updates->last().first().value<QList<TrackedObject>>();
    }

    /// Frame numbers of all reported detections; 0 stands for "nothing detected".
    QList<int> reportedFrames() const
    {
        QList<int> numbers;
        for (const QList<QVariant>& arguments : *updates) {
            const auto objects = arguments.first().value<QList<TrackedObject>>();
            numbers.append(objects.isEmpty() ? 0 : qRound(objects.first().confidence * 255.0f));
        }
        return numbers;
    }

    QList<State> reportedStates() const
    {
        QList<State> result;
        for (const QList<QVariant>& arguments : *states) {
            result.append(arguments.first().value<State>());
        }
        return result;
    }

    QTemporaryDir modelDirectory;
    FakeEngine engine;
    DetectionConfig config;
    std::unique_ptr<DetectionService> service;
    std::unique_ptr<QSignalSpy> updates;
    std::unique_ptr<QSignalSpy> states;
};

qsizetype logCount(const char* category, const QString& text)
{
    const QList<LogEntry> messages = LogManager::capturedMessages(QString::fromLatin1(category));
    return std::count_if(messages.begin(), messages.end(),
                         [&text](const LogEntry& entry) { return entry.message.contains(text); });
}

/// Enables all messages of the worker. A category filter also works when QT_LOGGING_RULES disables debug messages,
/// unlike setFilterRules().
class DebugLogEnabler
{
    Q_DISABLE_COPY_MOVE(DebugLogEnabler)

public:
    DebugLogEnabler()
    {
        // The new filter is called while it is being installed, so the previous one has to be known before.
        _previousFilter = QLoggingCategory::installFilter(nullptr);
        (void) QLoggingCategory::installFilter([](QLoggingCategory* category) {
            _previousFilter(category);
            if (qstrcmp(category->categoryName(), kWorkerCategory) == 0) {
                category->setEnabled(QtDebugMsg, true);
                category->setEnabled(QtInfoMsg, true);
            }
        });
    }

    ~DebugLogEnabler() { (void) QLoggingCategory::installFilter(_previousFilter); }

private:
    static inline QLoggingCategory::CategoryFilter _previousFilter = nullptr;
};

const QRegularExpression kStoppedMessage(QStringLiteral("Object detection stopped:"));
const QRegularExpression kSwitchedToCpuMessage(QStringLiteral("switches to the CPU"));

}  // namespace

void DetectionServiceTest::_testDetectsObjects()
{
    Fixture fixture;
    QCOMPARE(fixture.service->state(), State::Stopped);
    QVERIFY(fixture.startAndWait());
    QCOMPARE(fixture.reportedStates(), QList({State::Loading, State::Running}));
    QCOMPARE(fixture.service->labels(), QStringList(QStringLiteral("thing")));
    QVERIFY(fixture.engine.thread != QThread::currentThread());

    fixture.service->submitFrame(numberedFrame(200));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.updates->size(), 1, TestTimeout::mediumMs());
    const QList<TrackedObject> objects = fixture.lastObjects();
    QCOMPARE(objects.size(), 1);
    QCOMPARE(objects.first().id, 1);
    QCOMPARE(objects.first().classId, 0);
    QCOMPARE(qRound(objects.first().confidence * 255.0f), 200);
    QCOMPARE(objects.first().rect, QRectF(0.25, 0.25, 0.5, 0.5));
    QVERIFY(!objects.first().lost);
}

void DetectionServiceTest::_testStartAndStop()
{
    Fixture fixture;
    fixture.service->submitFrame(numberedFrame(200));  // Ignored while stopped
    QVERIFY(fixture.startAndWait());
    fixture.service->start(fixture.config);            // Already running
    fixture.settle();
    QCOMPARE(fixture.engine.loadCount.load(), 1);
    QCOMPARE(fixture.engine.inferenceCount(), 0);

    fixture.service->submitFrame(numberedFrame(200));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.updates->size(), 1, TestTimeout::mediumMs());

    fixture.service->stop();
    QCOMPARE(fixture.service->state(), State::Stopped);
    QCOMPARE(fixture.reportedFrames(), QList({200, 0}));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.engine.liveCount.load(), 0, TestTimeout::mediumMs());  // Model released

    fixture.service->submitFrame(numberedFrame(201));
    fixture.settle();
    QCOMPARE(fixture.engine.inferenceCount(), 1);

    QVERIFY(fixture.startAndWait());
    fixture.service->submitFrame(numberedFrame(202));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.reportedFrames(), QList({200, 0, 202}), TestTimeout::mediumMs());
}

void DetectionServiceTest::_testRapidToggling()
{
    Fixture fixture;
    fixture.engine.loadGate.close();
    fixture.service->start(fixture.config);
    QTRY_VERIFY_WITH_TIMEOUT(fixture.engine.loadGate.isHolding(), TestTimeout::mediumMs());

    for (int i = 0; i < 10; ++i) {
        fixture.service->stop();
        fixture.service->start(fixture.config);
    }
    fixture.engine.loadGate.open();
    QTRY_COMPARE_WITH_TIMEOUT(fixture.service->state(), State::Running, TestTimeout::mediumMs());
    fixture.settle();

    // Only the first and the last request may load the model, and only the last one may report.
    QCOMPARE(fixture.engine.loadCount.load(), 2);
    QCOMPARE(fixture.engine.liveCount.load(), 1);
    QCOMPARE(fixture.reportedStates().count(State::Running), 1);
}

void DetectionServiceTest::_testSkipsFramesWhileBusy()
{
    Fixture fixture;
    QVERIFY(fixture.startAndWait());
    QVERIFY(fixture.holdInference(110));
    for (int number = 111; number <= 150; ++number) {
        fixture.service->submitFrame(numberedFrame(number));
    }
    fixture.engine.inferenceGate.open();

    QTRY_COMPARE_WITH_TIMEOUT(fixture.updates->size(), 2, TestTimeout::mediumMs());
    fixture.settle();
    QCOMPARE(fixture.engine.frameNumbers(), QList({110, 150}));
    QCOMPARE(fixture.reportedFrames(), QList({110, 150}));
}

void DetectionServiceTest::_testRateLimit_data()
{
    QTest::addColumn<int>("rate");
    QTest::newRow("default") << DetectionConfig().maxDetectionsPerSecond;
    QTest::newRow("custom") << 25;
}

void DetectionServiceTest::_testRateLimit()
{
    QFETCH(int, rate);
    QCOMPARE(DetectionConfig().maxDetectionsPerSecond, 10);

    Fixture fixture;
    fixture.config.maxDetectionsPerSecond = rate;
    QVERIFY(fixture.startAndWait());

    // Far more frames than allowed
    int submittedCount = 0;
    QTimer video;
    (void) connect(&video, &QTimer::timeout, this, [&]() {
        fixture.service->submitFrame(numberedFrame(110 + submittedCount % 100));
        ++submittedCount;
    });
    video.start(4);
    constexpr int kInferenceCount = 6;
    QTRY_VERIFY_WITH_TIMEOUT(fixture.engine.inferenceCount() >= kInferenceCount, TestTimeout::mediumMs());
    video.stop();

    // Half an interval of tolerance covers the time between the start of a detection and its inference.
    const double interval = 1000.0 / rate;
    const int intervalCount = fixture.engine.inferenceCount() - 1;
    QCOMPARE_GE(fixture.engine.inferenceSpanMs(), (intervalCount - 0.5) * interval);
}

void DetectionServiceTest::_testStopDuringInference()
{
    Fixture fixture;
    QVERIFY(fixture.startAndWait());
    QVERIFY(fixture.holdInference(110));
    fixture.service->submitFrame(numberedFrame(111));

    // Must return while the inference is still held, so the user interface never waits.
    fixture.service->stop();
    QVERIFY(fixture.engine.inferenceGate.isHolding());
    QCOMPARE(fixture.service->state(), State::Stopped);

    fixture.engine.inferenceGate.open();
    QTRY_COMPARE_WITH_TIMEOUT(fixture.engine.liveCount.load(), 0, TestTimeout::mediumMs());
    fixture.settle();
    QCOMPARE(fixture.engine.frameNumbers(), QList({110}));
    QVERIFY(fixture.updates->isEmpty());
}

void DetectionServiceTest::_testLateResultIsDiscarded()
{
    Fixture fixture;
    QVERIFY(fixture.startAndWait());
    QVERIFY(fixture.holdInference(110));
    fixture.service->stop();
    fixture.service->start(fixture.config);
    fixture.engine.inferenceGate.open();

    QTRY_COMPARE_WITH_TIMEOUT(fixture.service->state(), State::Running, TestTimeout::mediumMs());
    fixture.service->submitFrame(numberedFrame(120));
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.updates->isEmpty(), TestTimeout::mediumMs());
    fixture.settle();
    QCOMPARE(fixture.engine.frameNumbers(), QList({110, 120}));
    QCOMPARE(fixture.reportedFrames(), QList({120}));
}

void DetectionServiceTest::_testVideoStops()
{
    Fixture fixture;
    fixture.config.videoTimeoutMs = 50;
    fixture.config.tracking.lostTimeoutMs = 50;
    QVERIFY(fixture.startAndWait());
    fixture.service->submitFrame(numberedFrame(110));

    // The last boxes must not stay on a frozen picture.
    QTRY_COMPARE_WITH_TIMEOUT(fixture.reportedFrames(), QList({110, 110, 0}), TestTimeout::mediumMs());
    QVERIFY(fixture.updates->at(1).first().value<QList<TrackedObject>>().first().lost);
    QCOMPARE(fixture.service->state(), State::Running);

    fixture.service->submitFrame(numberedFrame(120));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.reportedFrames(), QList({110, 110, 0, 120, 120, 0}), TestTimeout::mediumMs());
    QCOMPARE(fixture.engine.loadCount.load(), 1);
}

void DetectionServiceTest::_testVideoStopsDuringInference()
{
    Fixture fixture;
    fixture.config.videoTimeoutMs = 50;
    QVERIFY(fixture.startAndWait());
    QVERIFY(fixture.holdInference(110));
    auto* const videoTimer = fixture.service->findChild<QTimer*>();
    QVERIFY(videoTimer);
    QTRY_VERIFY_WITH_TIMEOUT(!videoTimer->isActive(), TestTimeout::mediumMs());

    fixture.engine.inferenceGate.open();
    fixture.settle();
    QVERIFY(fixture.updates->isEmpty());

    fixture.service->submitFrame(numberedFrame(120));
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.updates->isEmpty(), TestTimeout::mediumMs());
    QCOMPARE(fixture.reportedFrames().first(), 120);
}

void DetectionServiceTest::_testObjectsAreLostWithoutVideo()
{
    Fixture fixture;
    fixture.config.videoTimeoutMs = 50;
    fixture.config.tracking.lostTimeoutMs = 600;
    QVERIFY(fixture.startAndWait());
    QElapsedTimer timer;
    timer.start();
    fixture.service->submitFrame(numberedFrame(110));
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.lastObjects().isEmpty() && fixture.lastObjects().first().lost,
                             TestTimeout::mediumMs());
    QCOMPARE(fixture.lastObjects().first().id, 1);
    QTRY_VERIFY_WITH_TIMEOUT(fixture.lastObjects().isEmpty(), TestTimeout::mediumMs());
    // Timers may fire up to 5 % early.
    QCOMPARE_GE(timer.elapsed(), 570);
}

void DetectionServiceTest::_testShortVideoInterruption()
{
    Fixture fixture;
    fixture.config.videoTimeoutMs = 50;
    fixture.config.tracking.lostTimeoutMs = TestTimeout::longMs();
    QVERIFY(fixture.startAndWait());
    fixture.service->submitFrame(numberedFrame(110));
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.lastObjects().isEmpty() && fixture.lastObjects().first().lost,
                             TestTimeout::mediumMs());

    fixture.service->submitFrame(numberedFrame(120));
    QTRY_VERIFY_WITH_TIMEOUT(fixture.reportedFrames().contains(120), TestTimeout::mediumMs());
    QCOMPARE(fixture.lastObjects().first().id, 1);
}

void DetectionServiceTest::_testObjectsAtLowFrameRate()
{
    // Three detections per second must not delay a new object by a whole second.
    Fixture fixture;
    fixture.config.tracking = TrackingParameters();
    fixture.config.maxDetectionsPerSecond = 3;
    QVERIFY(fixture.startAndWait());
    QTimer video;
    (void) connect(&video, &QTimer::timeout, this, [&]() { fixture.service->submitFrame(numberedFrame(200)); });
    video.start(20);
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.lastObjects().isEmpty(), TestTimeout::mediumMs());
    QCOMPARE(fixture.updates->size(), 2);
}

void DetectionServiceTest::_testStartFailure_data()
{
    QTest::addColumn<QString>("problem");
    QTest::addColumn<DetectionError>("expectedError");
    QTest::addColumn<QString>("expectedText");

    QTest::newRow("no-model") << QStringLiteral("no-model") << DetectionError::ModelNotFound
                              << QStringLiteral("No object detection model");
    QTest::newRow("no-labels") << QStringLiteral("no-labels") << DetectionError::InvalidModel
                               << QStringLiteral("Cannot read label file");
    QTest::newRow("broken-model") << QStringLiteral("broken-model") << DetectionError::InvalidModel
                                  << QStringLiteral("Simulated engine failure");
    QTest::newRow("no-engine") << QStringLiteral("no-engine") << DetectionError::NoEngine
                               << QStringLiteral("does not support object detection");
}

void DetectionServiceTest::_testStartFailure()
{
    QFETCH(QString, problem);
    QFETCH(DetectionError, expectedError);
    QFETCH(QString, expectedText);

    Fixture fixture;
    const QTemporaryDir emptyDirectory;
    if (problem == QStringLiteral("no-model")) {
        fixture.config.modelDirectories = {emptyDirectory.path()};
    } else if (problem == QStringLiteral("no-labels")) {
        QVERIFY(QFile::remove(fixture.modelDirectory.filePath(QStringLiteral("fake.labels.txt"))));
    } else if (problem == QStringLiteral("broken-model")) {
        fixture.engine.failLoad = true;
    }
    DetectionService withoutEngine([]() { return nullptr; });
    DetectionService& service = (problem == QStringLiteral("no-engine")) ? withoutEngine : *fixture.service;

    expectLogMessage(kServiceCategory, QtWarningMsg, kStoppedMessage);
    service.start(fixture.config);
    QTRY_COMPARE_WITH_TIMEOUT(service.state(), State::Error, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(service.error(), expectedError);
    QVERIFY2(service.errorString().contains(expectedText), qPrintable(service.errorString()));
    QCOMPARE(fixture.engine.liveCount.load(), 0);

    service.stop();
    QCOMPARE(service.state(), State::Stopped);
    QCOMPARE(service.error(), DetectionError::None);
    QVERIFY(service.errorString().isEmpty());
}

void DetectionServiceTest::_testInferenceFailure()
{
    Fixture fixture;
    QVERIFY(fixture.startAndWait());
    fixture.service->submitFrame(numberedFrame(110));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.updates->size(), 1, TestTimeout::mediumMs());

    fixture.engine.failInference = true;
    expectLogMessage(kServiceCategory, QtWarningMsg, kStoppedMessage);
    // The video keeps running after the failure.
    for (int number = 120; number < 170; ++number) {
        fixture.service->submitFrame(numberedFrame(number));
        fixture.settle();
    }
    verifyExpectedLogMessage();
    QCOMPARE(fixture.service->state(), State::Error);
    QCOMPARE(fixture.service->error(), DetectionError::InferenceFailed);
    QCOMPARE(fixture.service->errorString(), QStringLiteral("Simulated engine failure"));
    QCOMPARE(fixture.engine.inferenceCount(), 2);
    QCOMPARE(fixture.engine.loadCount.load(), 1);
    QCOMPARE(fixture.engine.liveCount.load(), 0);
    QCOMPARE(fixture.reportedFrames(), QList({110, 0}));
    QCOMPARE(logCount(kServiceCategory, QStringLiteral("Object detection stopped")), 1);

    // Switching it on again is the only way to retry.
    fixture.engine.failInference = false;
    QVERIFY(fixture.startAndWait());
    QVERIFY(fixture.service->errorString().isEmpty());
    fixture.service->submitFrame(numberedFrame(180));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.reportedFrames(), QList({110, 0, 180}), TestTimeout::mediumMs());
}

void DetectionServiceTest::_testGpuLoadFailure()
{
    Fixture fixture;
    fixture.config.useGpu = true;
    fixture.engine.failGpuLoad = true;
    fixture.engine.loadGate.close();
    expectLogMessage(kWorkerCategory, QtWarningMsg, kSwitchedToCpuMessage);

    // The GPU is tried on the worker thread while the state is Loading.
    fixture.service->start(fixture.config);
    QTRY_VERIFY_WITH_TIMEOUT(fixture.engine.loadGate.isHolding(), TestTimeout::mediumMs());
    QCOMPARE(fixture.service->state(), State::Loading);
    QVERIFY(fixture.engine.thread.load() != QThread::currentThread());
    fixture.engine.loadGate.open();
    QTRY_COMPARE_WITH_TIMEOUT(fixture.service->state(), State::Running, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(fixture.states->size(), 2);
    QCOMPARE(fixture.engine.loadCount.load(), 2);
    QCOMPARE(fixture.engine.gpuLoadCount.load(), 1);

    fixture.service->submitFrame(numberedFrame(110));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.updates->size(), 1, TestTimeout::mediumMs());
    QCOMPARE(fixture.reportedFrames(), QList({110}));

    // Switching it on again tries the GPU again.
    fixture.service->stop();
    fixture.engine.failGpuLoad = false;
    QVERIFY(fixture.startAndWait());
    QCOMPARE(fixture.engine.gpuLoadCount.load(), 2);
    QCOMPARE(fixture.engine.loadCount.load(), 3);
}

void DetectionServiceTest::_testGpuInferenceFailure()
{
    Fixture fixture;
    fixture.config.useGpu = true;
    QVERIFY(fixture.startAndWait());
    fixture.service->submitFrame(numberedFrame(110));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.updates->size(), 1, TestTimeout::mediumMs());
    const int objectId = fixture.lastObjects().first().id;

    fixture.engine.failGpuInference = true;
    expectLogMessage(kWorkerCategory, QtWarningMsg, kSwitchedToCpuMessage);
    for (int number = 120; number < 125; ++number) {
        fixture.service->submitFrame(numberedFrame(number));
        fixture.settle();
    }
    verifyExpectedLogMessage();

    // The frame that failed is analyzed again, nothing is lost, and the switch happens only once.
    QCOMPARE(fixture.engine.frameNumbers(), QList({110, 120, 120, 121, 122, 123, 124}));
    QCOMPARE(fixture.reportedFrames(), QList({110, 120, 121, 122, 123, 124}));
    QCOMPARE(fixture.lastObjects().first().id, objectId);
    QCOMPARE(fixture.service->state(), State::Running);
    QCOMPARE(fixture.states->size(), 2);
    QCOMPARE(fixture.engine.loadCount.load(), 2);
    QCOMPARE(fixture.engine.gpuLoadCount.load(), 1);
}

void DetectionServiceTest::_testGpuAndCpuFailure_data()
{
    QTest::addColumn<bool>("failLoad");
    QTest::addColumn<DetectionError>("error");
    QTest::addColumn<int>("inferenceCount");

    QTest::newRow("load") << true << DetectionError::InvalidModel << 0;
    QTest::newRow("inference") << false << DetectionError::InferenceFailed << 2;
}

void DetectionServiceTest::_testGpuAndCpuFailure()
{
    QFETCH(bool, failLoad);
    QFETCH(DetectionError, error);
    QFETCH(int, inferenceCount);

    Fixture fixture;
    fixture.config.useGpu = true;
    fixture.engine.failLoad = failLoad;
    fixture.engine.failInference = !failLoad;
    ignoreLogMessage(kWorkerCategory, QtWarningMsg, kSwitchedToCpuMessage);  // Counted below instead
    ignoreLogMessage(kServiceCategory, QtWarningMsg, kStoppedMessage);
    fixture.service->start(fixture.config);
    if (!failLoad) {
        QTRY_COMPARE_WITH_TIMEOUT(fixture.service->state(), State::Running, TestTimeout::mediumMs());
    }
    for (int number = 110; number < 120; ++number) {
        fixture.service->submitFrame(numberedFrame(number));
        QTRY_VERIFY_WITH_TIMEOUT(fixture.engine.thread.load(), TestTimeout::mediumMs());
        fixture.settle();
    }
    QTRY_COMPARE_WITH_TIMEOUT(fixture.service->state(), State::Error, TestTimeout::mediumMs());
    QCOMPARE(fixture.service->error(), error);
    QCOMPARE(fixture.engine.loadCount.load(), 2);
    QCOMPARE(fixture.engine.gpuLoadCount.load(), 1);
    QCOMPARE(fixture.engine.inferenceCount(), inferenceCount);
    QCOMPARE(logCount(kWorkerCategory, QStringLiteral("switches to the CPU")), 1);
    QCOMPARE(logCount(kServiceCategory, QStringLiteral("Object detection stopped")), 1);
}

void DetectionServiceTest::_testGpuRateLimit()
{
    QCOMPARE(DetectionConfig().maxDetectionsPerSecondOnGpu, 20);
    constexpr double kGpuInterval = 40.0;
    constexpr double kCpuInterval = 200.0;

    Fixture fixture;
    fixture.config.useGpu = true;
    fixture.config.maxDetectionsPerSecond = qRound(1000.0 / kCpuInterval);
    fixture.config.maxDetectionsPerSecondOnGpu = qRound(1000.0 / kGpuInterval);
    QVERIFY(fixture.startAndWait());

    int submittedCount = 0;
    QTimer video;
    (void) connect(&video, &QTimer::timeout, this, [&]() {
        fixture.service->submitFrame(numberedFrame(110 + submittedCount % 100));
        ++submittedCount;
    });
    video.start(4);
    QTRY_COMPARE_GE_WITH_TIMEOUT(fixture.engine.inferenceCount(), 6, TestTimeout::mediumMs());
    const double gpuSpan = fixture.engine.inferenceSpanMs();
    const int gpuIntervalCount = fixture.engine.inferenceCount() - 1;
    // Half an interval of tolerance covers the time between the start of a detection and its inference.
    QCOMPARE_GE(gpuSpan, (gpuIntervalCount - 0.5) * kGpuInterval);
    QCOMPARE_LT(gpuSpan, gpuIntervalCount * kCpuInterval);

    // The lower limit applies as soon as the CPU takes over.
    ignoreLogMessage(kWorkerCategory, QtWarningMsg, kSwitchedToCpuMessage);
    fixture.engine.failGpuInference = true;
    QTRY_COMPARE_WITH_TIMEOUT(fixture.engine.loadCount.load(), 2, TestTimeout::mediumMs());
    fixture.settle();
    const int firstCpuInference = fixture.engine.inferenceCount();
    QElapsedTimer cpuTime;
    cpuTime.start();
    QTRY_COMPARE_GE_WITH_TIMEOUT(fixture.engine.inferenceCount(), firstCpuInference + 4, TestTimeout::mediumMs());
    QCOMPARE_GE(cpuTime.elapsed(), qRound(3 * kCpuInterval));
}

void DetectionServiceTest::_testLogsProcessor_data()
{
    QTest::addColumn<bool>("useGpu");
    QTest::addColumn<bool>("failGpuLoad");
    QTest::addColumn<QString>("message");

    const QString cpu = QStringLiteral("runs on the CPU with up to 10 detections per second");
    QTest::newRow("cpu") << false << false << cpu;
    QTest::newRow("gpu") << true << false << QStringLiteral("runs on the GPU with up to 20 detections per second");
    QTest::newRow("cpu-instead-of-gpu") << true << true << cpu;
}

void DetectionServiceTest::_testLogsProcessor()
{
    QFETCH(bool, useGpu);
    QFETCH(bool, failGpuLoad);
    QFETCH(QString, message);

    const DebugLogEnabler debugLog;
    Fixture fixture;
    fixture.config.useGpu = useGpu;
    fixture.config.maxDetectionsPerSecond = DetectionConfig().maxDetectionsPerSecond;
    fixture.config.maxDetectionsPerSecondOnGpu = DetectionConfig().maxDetectionsPerSecondOnGpu;
    fixture.engine.failGpuLoad = failGpuLoad;
    ignoreLogMessage(kWorkerCategory, QtWarningMsg, kSwitchedToCpuMessage);  // Counted below instead
    ignoreLogMessage(kWorkerCategory, QtInfoMsg, QRegularExpression(QStringLiteral("runs on the")));
    QVERIFY(fixture.startAndWait());
    QCOMPARE(logCount(kWorkerCategory, QStringLiteral("runs on the")), 1);
    QCOMPARE(logCount(kWorkerCategory, message), 1);
    QCOMPARE(logCount(kWorkerCategory, QStringLiteral("switches to the CPU")), failGpuLoad ? 1 : 0);
}

void DetectionServiceTest::_testFailureAfterVideoStopped()
{
    // The video timeout makes the running inference obsolete, but its failure must still be noticed.
    Fixture fixture;
    fixture.config.videoTimeoutMs = 50;
    QVERIFY(fixture.startAndWait());
    fixture.engine.failInference = true;
    QVERIFY(fixture.holdInference(110));
    auto* const videoTimer = fixture.service->findChild<QTimer*>();
    QVERIFY(videoTimer);
    QTRY_VERIFY_WITH_TIMEOUT(!videoTimer->isActive(), TestTimeout::mediumMs());

    expectLogMessage(kServiceCategory, QtWarningMsg, kStoppedMessage);
    fixture.engine.inferenceGate.open();
    QTRY_COMPARE_WITH_TIMEOUT(fixture.service->state(), State::Error, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
}

void DetectionServiceTest::_testUnreadableFrame()
{
    Fixture fixture;
    QVERIFY(fixture.startAndWait());
    const QVideoFrameFormat format(QSize(16, 16), QVideoFrameFormat::Format_NV12);

    expectLogMessage(kServiceCategory, QtWarningMsg, kStoppedMessage);
    fixture.service->submitFrame(QVideoFrame(std::make_unique<TestVideoBuffer>(format)));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.service->state(), State::Error, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(fixture.service->error(), DetectionError::FrameNotReadable);
    QVERIFY2(fixture.service->errorString().contains(QStringLiteral("not readable from CPU memory")),
             qPrintable(fixture.service->errorString()));
    QCOMPARE(fixture.engine.inferenceCount(), 0);
}

void DetectionServiceTest::_testShutdown_data()
{
    QTest::addColumn<QString>("moment");
    for (const char* moment : {"stopped", "loading", "running", "inference", "rate-limited"}) {
        QTest::newRow(moment) << QString::fromLatin1(moment);
    }
}

void DetectionServiceTest::_testShutdown()
{
    QFETCH(QString, moment);

    Fixture fixture;
    if (moment == QStringLiteral("rate-limited")) {
        fixture.config.maxDetectionsPerSecond = 1;
    }
    Gate* heldGate = nullptr;
    if (moment == QStringLiteral("loading")) {
        fixture.engine.loadGate.close();
        fixture.service->start(fixture.config);
        QTRY_VERIFY_WITH_TIMEOUT(fixture.engine.loadGate.isHolding(), TestTimeout::mediumMs());
        heldGate = &fixture.engine.loadGate;
    } else if (moment != QStringLiteral("stopped")) {
        QVERIFY(fixture.startAndWait());
    }
    if (moment == QStringLiteral("inference")) {
        QVERIFY(fixture.holdInference(110));
        heldGate = &fixture.engine.inferenceGate;
        fixture.service->submitFrame(numberedFrame(111));
    } else if (moment == QStringLiteral("rate-limited")) {
        fixture.service->submitFrame(numberedFrame(110));
        QTRY_COMPARE_WITH_TIMEOUT(fixture.updates->size(), 1, TestTimeout::mediumMs());
        fixture.service->submitFrame(numberedFrame(111));
        fixture.settle();
    }
    const qsizetype updateCount = fixture.updates->size();
    const int inferenceCount = fixture.engine.inferenceCount();

    // The destructor waits for the worker, so somebody else has to release it.
    const std::unique_ptr<QThread> releaser(QThread::create([heldGate]() {
        if (heldGate) {
            QThread::msleep(50);
            heldGate->open();
        }
    }));
    releaser->start();
    QElapsedTimer timer;
    timer.start();
    fixture.service.reset();
    const qint64 shutdownTime = timer.elapsed();
    QVERIFY(releaser->wait(TestTimeout::longMs()));

    QCOMPARE_LT(shutdownTime, TestTimeout::shortMs());
    QCOMPARE(fixture.engine.liveCount.load(), 0);
    QCOMPARE(fixture.engine.inferenceCount(), inferenceCount);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.updates->size(), updateCount);
}

void DetectionServiceTest::_testTimingStats()
{
    DetectionTimingStats stats;
    QCOMPARE(stats.frameCount(), 0);
    QVERIFY(!stats.summary().isEmpty());

    stats.add(1000000, 40000000, 200000);
    stats.add(3000000, 60000000, 400000);
    QCOMPARE(stats.summary(), QStringLiteral("2 frames, preprocess avg 2.0 max 3.0 ms, inference avg 50.0 max 60.0 ms, "
                                             "postprocess avg 0.3 max 0.4 ms"));
    stats.reset();
    QCOMPARE(stats.frameCount(), 0);
}

void DetectionServiceTest::_testTimingSummaryIsPeriodic()
{
    const DebugLogEnabler debugLog;
    Fixture fixture;
    fixture.config.timingSummaryIntervalMs = 100;
    QElapsedTimer timer;
    timer.start();
    QVERIFY(fixture.startAndWait());
    const QString text = QStringLiteral("Detection timing:");
    ignoreLogMessage(kWorkerCategory, QtDebugMsg, QRegularExpression(text));  // Counted below instead
    ignoreLogMessage(kWorkerCategory, QtInfoMsg, QRegularExpression(QStringLiteral("runs on the CPU")));
    while (logCount(kWorkerCategory, text) < 2 && timer.elapsed() < TestTimeout::mediumMs()) {
        fixture.service->submitFrame(numberedFrame(110));
        fixture.settle();
    }
    const qint64 elapsed = timer.elapsed();
    const qsizetype summaryCount = logCount(kWorkerCategory, text);
    QCOMPARE_GE(summaryCount, 2);
    QCOMPARE_LE(summaryCount, elapsed / fixture.config.timingSummaryIntervalMs);
    QCOMPARE_GT(fixture.engine.inferenceCount(), summaryCount);
}

UT_REGISTER_TEST_LIGHTWEIGHT(DetectionServiceTest, TestLabel::Unit, TestLabel::Utilities)
