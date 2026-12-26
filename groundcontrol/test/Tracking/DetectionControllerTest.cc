#include "DetectionControllerTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtMultimedia/QVideoSink>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <array>

#include "DetectionController.h"
#include "Fact.h"
#include "SettingsManager.h"
#include "TestVideoFrame.h"
#include "VideoSettings.h"

using State = DetectionController::State;

namespace {

/// Finds the same object in every frame.
class FixedDetector : public ObjectDetectorInterface
{
public:
    bool load(const Config& config) override { return config.classCount == 1; }

    void unload() override {}

    bool isLoaded() const override { return true; }

    bool usesGpu() const override { return false; }

    QSize inputSize() const override { return QSize(8, 8); }

    bool infer(std::span<const float>, YoloOutputView& output) override
    {
        output = {_output, 5, 1};
        return true;
    }

    QString errorString() const override { return QStringLiteral("Unexpected number of classes"); }

private:
    const std::array<float, 5> _output = {4.0f, 4.0f, 4.0f, 4.0f, 0.75f};
};

class Fixture
{
public:
    Fixture()
    {
        write(QStringLiteral("fake.onnx"), "model");
        write(QStringLiteral("fake.labels.txt"), "thing");
        config.modelDirectories = {QStringLiteral("/nonexistent"), directory.path()};
        config.maxDetectionsPerSecond = 100000;
        config.tracking.confirmationHits = 1;
    }

    void write(const QString& name, const QByteArray& content) const
    {
        QFile file(directory.filePath(name));
        if (file.open(QIODevice::WriteOnly)) {
            file.write(content);
        }
    }

    std::unique_ptr<DetectionController> createController() const
    {
        return std::make_unique<DetectionController>([]() { return std::make_unique<FixedDetector>(); }, config);
    }

    QTemporaryDir directory;
    DetectionConfig config;
};

QVideoFrame grayFrame()
{
    const QVideoFrameFormat format(QSize(16, 16), QVideoFrameFormat::Format_Y8);
    return TestFrameSource{format, [](int, int) { return QColor(Qt::gray); }}.frame();
}

}  // namespace

void DetectionControllerTest::_testDetectsObjectsInVideo()
{
    const Fixture fixture;
    const auto controller = fixture.createController();
    const QSignalSpy stateSpy(controller.get(), &DetectionController::stateChanged);
    QVideoSink sink;
    controller->setVideoSink(&sink);
    QCOMPARE(controller->state(), State::Off);
    sink.setVideoFrame(grayFrame());  // Must not start anything
    controller->stop();
    QCOMPARE(stateSpy.size(), 0);

    controller->start();
    QCOMPARE(controller->state(), State::Loading);
    QTRY_COMPARE_WITH_TIMEOUT(controller->state(), State::On, TestTimeout::mediumMs());
    sink.setVideoFrame(grayFrame());
    DetectionListModel* const model = controller->detections();
    QTRY_COMPARE_WITH_TIMEOUT(model->count(), 1, TestTimeout::mediumMs());
    QCOMPARE(model->data(model->index(0), DetectionListModel::LabelRole).toString(), QStringLiteral("thing"));
    QCOMPARE(model->data(model->index(0), DetectionListModel::BoundingBoxRole).toRectF(), QRectF(0.25, 0.25, 0.5, 0.5));

    controller->stop();
    QCOMPARE(controller->state(), State::Off);
    QCOMPARE(model->count(), 0);
    QCOMPARE(stateSpy.size(), 3);
}

void DetectionControllerTest::_testSelection()
{
    Fixture fixture;
    fixture.config.videoTimeoutMs = 50;
    fixture.config.tracking.lostTimeoutMs = 300;
    const auto controller = fixture.createController();
    ObjectSelection* const selection = controller->selection();
    QVideoSink sink;
    controller->setVideoSink(&sink);
    controller->start();
    QTRY_COMPARE_WITH_TIMEOUT(controller->state(), State::On, TestTimeout::mediumMs());
    sink.setVideoFrame(grayFrame());
    QTRY_COMPARE_WITH_TIMEOUT(controller->detections()->count(), 1, TestTimeout::mediumMs());

    // The video stops: the selection is lost first, and removed together with the object.
    selection->toggle(1);
    QCOMPARE(selection->objectId(), 1);
    QCOMPARE(selection->label(), QStringLiteral("thing"));
    QTRY_COMPARE_WITH_TIMEOUT(selection->state(), ObjectSelection::State::Lost, TestTimeout::mediumMs());
    QCOMPARE(controller->detections()->count(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(selection->state(), ObjectSelection::State::None, TestTimeout::mediumMs());
    QCOMPARE(controller->detections()->count(), 0);

    // Switching detection off removes the selection at once.
    sink.setVideoFrame(grayFrame());
    QTRY_COMPARE_WITH_TIMEOUT(controller->detections()->count(), 1, TestTimeout::mediumMs());
    DetectionListModel* const model = controller->detections();
    selection->toggle(model->data(model->index(0), DetectionListModel::ObjectIdRole).toInt());
    QVERIFY(selection->state() != ObjectSelection::State::None);
    controller->stop();
    QCOMPARE(selection->state(), ObjectSelection::State::None);
}

void DetectionControllerTest::_testVideoSinkIsReplaced()
{
    const Fixture fixture;
    const auto controller = fixture.createController();
    auto firstSink = std::make_unique<QVideoSink>();
    QVideoSink secondSink;
    controller->setVideoSink(firstSink.get());
    controller->setVideoSink(&secondSink);
    controller->start();
    QTRY_COMPARE_WITH_TIMEOUT(controller->state(), State::On, TestTimeout::mediumMs());

    const QSignalSpy countSpy(controller->detections(), &DetectionListModel::countChanged);
    firstSink->setVideoFrame(grayFrame());
    firstSink.reset();
    secondSink.setVideoFrame(grayFrame());
    QTRY_COMPARE_WITH_TIMEOUT(controller->detections()->count(), 1, TestTimeout::mediumMs());

    controller->setVideoSink(nullptr);
    QVERIFY(!controller->videoSink());
    QCOMPARE(controller->state(), State::On);
}

void DetectionControllerTest::_testErrorTexts_data()
{
    QTest::addColumn<QString>("problem");
    QTest::addColumn<QString>("expectedText");

    QTest::newRow("no-model") << QStringLiteral("no-model") << QStringLiteral("Detection model not found.");
    QTest::newRow("no-labels") << QStringLiteral("no-labels") << QStringLiteral("fake.labels.txt");
    QTest::newRow("wrong-model") << QStringLiteral("wrong-model") << QStringLiteral("Unexpected number of classes");
}

void DetectionControllerTest::_testErrorTexts()
{
    QFETCH(QString, problem);
    QFETCH(QString, expectedText);

    const Fixture fixture;
    if (problem == QStringLiteral("no-model")) {
        QVERIFY(QFile::remove(fixture.directory.filePath(QStringLiteral("fake.onnx"))));
    } else if (problem == QStringLiteral("no-labels")) {
        QVERIFY(QFile::remove(fixture.directory.filePath(QStringLiteral("fake.labels.txt"))));
    } else {
        fixture.write(QStringLiteral("fake.labels.txt"), "one\ntwo\n");
    }

    const auto controller = fixture.createController();
    expectLogMessage("Tracking.DetectionService", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Object detection stopped:")));
    controller->start();
    QTRY_COMPARE_WITH_TIMEOUT(controller->state(), State::Error, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QVERIFY2(controller->errorText().contains(expectedText), qPrintable(controller->errorText()));
    if (problem == QStringLiteral("no-model")) {
        // The user must be told a place where the model is really looked for.
        QVERIFY2(controller->errorText().contains(QDir::toNativeSeparators(fixture.directory.path())),
                 qPrintable(controller->errorText()));
    }

    // Fixing the problem and trying again is enough.
    fixture.write(QStringLiteral("fake.onnx"), "model");
    fixture.write(QStringLiteral("fake.labels.txt"), "thing");
    controller->start();
    QTRY_COMPARE_WITH_TIMEOUT(controller->state(), State::On, TestTimeout::mediumMs());
    QVERIFY(controller->errorText().isEmpty());
}

void DetectionControllerTest::_testUnreadableVideo_data()
{
    QTest::addColumn<bool>("cpuPathForced");
    QTest::addColumn<QString>("expectedText");

    QTest::newRow("setting-off") << false << QStringLiteral("Turn on \"Force CPU video path\"");
    QTest::newRow("setting-on") << true << QStringLiteral("Restart QGroundControl to apply");
}

void DetectionControllerTest::_testUnreadableVideo()
{
    QFETCH(bool, cpuPathForced);
    QFETCH(QString, expectedText);

    // Shown by the settings framework, because the setting needs a restart
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Restart application for changes to take effect")));
    Fact* const setting = SettingsManager::instance()->videoSettings()->forceCpuVideoPath();
    const QVariant previousValue = setting->rawValue();
    const auto restore = qScopeGuard([=]() { setting->setRawValue(previousValue); });
    setting->setRawValue(cpuPathForced);

    const Fixture fixture;
    const auto controller = fixture.createController();
    QVideoSink sink;
    controller->setVideoSink(&sink);
    controller->start();
    QTRY_COMPARE_WITH_TIMEOUT(controller->state(), State::On, TestTimeout::mediumMs());

    expectLogMessage("Tracking.DetectionService", QtWarningMsg,
                     QRegularExpression(QStringLiteral("not readable from CPU memory")));
    const QVideoFrameFormat format(QSize(16, 16), QVideoFrameFormat::Format_NV12);
    sink.setVideoFrame(QVideoFrame(std::make_unique<TestVideoBuffer>(format)));
    QTRY_COMPARE_WITH_TIMEOUT(controller->state(), State::Error, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QVERIFY2(controller->errorText().contains(expectedText), qPrintable(controller->errorText()));
    QCOMPARE(setting->rawValue().toBool(), cpuPathForced);  // Only the user may change it
}

UT_REGISTER_TEST(DetectionControllerTest, TestLabel::Unit, TestLabel::Utilities)
