#include "DetectionUITest.h"

#include <QtCore/QFile>
#include <QtMultimedia/QVideoSink>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "DetectionController.h"
#include "Fact.h"
#include "SettingsManager.h"
#include "TestVideoFrame.h"
#include "VideoSettings.h"

UT_REGISTER_TEST(DetectionUITest, TestLabel::Integration)

namespace {

constexpr auto kModelDirectoryVariable = "QGC_TRACKING_MODEL_DIR";

QRectF sceneRect(const QQuickItem* item)
{
    return item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
}

/// Repeater delegates are only reachable through the visual tree, and the video is hidden while nothing is decoded.
QQuickItem* findItem(QQuickItem* root, const QString& objectName)
{
    if (root->objectName() == objectName) {
        return root;
    }
    for (QQuickItem* const child : root->childItems()) {
        if (QQuickItem* const found = findItem(child, objectName)) {
            return found;
        }
    }
    return nullptr;
}

/// Largest distance between corresponding edges.
double edgeDistance(const QRectF& a, const QRectF& b)
{
    return std::max({std::abs(a.left() - b.left()), std::abs(a.top() - b.top()), std::abs(a.right() - b.right()),
                     std::abs(a.bottom() - b.bottom())});
}

}  // namespace

void DetectionUITest::init()
{
    QmlUITestBase::init();

    // A damaged model with the highest priority makes the result independent of the models on this computer.
    for (const QString& name : {QStringLiteral("broken.onnx"), QStringLiteral("broken.labels.txt")}) {
        QFile file(_modelDirectory.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write("not a model") > 0);
    }
    _previousModelDirectory = qgetenv(kModelDirectoryVariable);
    qputenv(kModelDirectoryVariable, _modelDirectory.path().toLocal8Bit());

    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    videoSettings->videoSource()->setRawValue(VideoSettings::videoSourceUDPH264);
    videoSettings->streamEnabled()->setRawValue(true);
}

void DetectionUITest::cleanup()
{
    QmlUITestBase::cleanup();
    if (_previousModelDirectory.isNull()) {
        qunsetenv(kModelDirectoryVariable);
    } else {
        qputenv(kModelDirectoryVariable, _previousModelDirectory);
    }
}

void DetectionUITest::_testButton()
{
    startUI();
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(verifyText(QStringLiteral("detectionStatus"), QStringLiteral("Off"), QStringLiteral("before the click")));

    expectLogMessage("Tracking.DetectionService", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Object detection stopped: Cannot load model")));
    QVERIFY(clickButton(QStringLiteral("detectionToggleButton")));
    QVERIFY(verifyText(QStringLiteral("detectionStatus"), QStringLiteral("Error"), QStringLiteral("damaged model")));
    verifyExpectedLogMessage();
    const QQuickItem* const errorLabel = findVisibleItem(_rootItem, QStringLiteral("detectionError"));
    QVERIFY(errorLabel);
    const QString errorText = errorLabel->property("text").toString();
    QVERIFY2(errorText.startsWith(QStringLiteral("The detection model cannot be used.")), qPrintable(errorText));

    // The card is still opening; its bottom part cannot be clicked before that is finished.
    const QQuickItem* const card = findItem(_rootItem, QStringLiteral("detectionToggleButton"))->parentItem();
    const QQuickItem* const dismissButton = findItem(_rootItem, QStringLiteral("detectionDismissButton"));
    QVERIFY(dismissButton);
    QTRY_VERIFY_WITH_TIMEOUT(
        sceneRect(card).contains(sceneRect(dismissButton)) && sceneRect(card).contains(sceneRect(errorLabel)),
        TestTimeout::mediumMs());
    QVERIFY(clickButton(QStringLiteral("detectionDismissButton")));
    QVERIFY(verifyText(QStringLiteral("detectionStatus"), QStringLiteral("Off"), QStringLiteral("after dismissing")));
    QVERIFY(verifyVisibility(QStringLiteral("detectionError"), false, QStringLiteral("after dismissing")));
}

void DetectionUITest::_testButtonNeedsVideo()
{
    startUI();
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(verifyVisibility(QStringLiteral("detectionToggleButton"), true, QStringLiteral("video enabled")));
    SettingsManager::instance()->videoSettings()->streamEnabled()->setRawValue(false);
    QVERIFY(verifyVisibility(QStringLiteral("detectionToggleButton"), false, QStringLiteral("video disabled")));
}

void DetectionUITest::_testBoxesFollowVideo_data()
{
    QTest::addColumn<QSize>("videoSize");
    QTest::addColumn<int>("videoFit");
    QTest::addColumn<QtVideo::Rotation>("rotation");

    const QStringList fitNames = {QStringLiteral("fit-width"), QStringLiteral("fit-height"), QStringLiteral("fill"),
                                  QStringLiteral("no-crop")};
    for (int fit = 0; fit < fitNames.size(); ++fit) {
        for (const QSize size : {QSize(1280, 720), QSize(640, 480), QSize(2560, 720), QSize(480, 640)}) {
            QTest::addRow("%s-%dx%d", qPrintable(fitNames[fit]), size.width(), size.height())
                << size << fit << QtVideo::Rotation::None;
        }
    }
    QTest::newRow("rotated") << QSize(1280, 720) << 3 << QtVideo::Rotation::Clockwise90;
}

void DetectionUITest::_testBoxesFollowVideo()
{
    QFETCH(QSize, videoSize);
    QFETCH(int, videoFit);
    QFETCH(QtVideo::Rotation, rotation);

    Fact* const fitSetting = SettingsManager::instance()->videoSettings()->videoFit();
    const QVariant previousFit = fitSetting->rawValue();
    const auto restore = qScopeGuard([=]() { fitSetting->setRawValue(previousFit); });
    fitSetting->setRawValue(videoFit);
    startUI();
    if (QTest::currentTestFailed()) {
        return;
    }

    auto* const controller = _engine->singletonInstance<DetectionController*>("QGC", "DetectionController");
    QVERIFY(controller);
    QVERIFY(controller->videoSink());
    const QQuickItem* const videoOutput = findItem(_rootItem, QStringLiteral("videoContent"));
    QVERIFY(videoOutput);
    QCOMPARE(videoOutput->property("videoSink").value<QVideoSink*>(), controller->videoSink());

    const QVideoFrameFormat format(videoSize, QVideoFrameFormat::Format_Y8);
    QVideoFrame frame = TestFrameSource{format, [](int, int) { return QColor(Qt::gray); }}.frame();
    frame.setRotation(rotation);
    controller->videoSink()->setVideoFrame(frame);
    controller->detections()->setDetections({{0, 0.9f, QRectF(0.25, 0.5, 0.5, 0.25)}}, {QStringLiteral("thing")});

    // Where the picture must be, derived from its size instead of from what the video item reports.
    const auto expectedRect = [&]() {
        const QRectF area = sceneRect(videoOutput);
        const QSizeF shownSize = (rotation == QtVideo::Rotation::Clockwise90) ? videoSize.transposed() : videoSize;
        const auto mode = (videoFit == 2) ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio;
        QRectF picture(QPointF(), shownSize.scaled(area.size(), mode));
        picture.moveCenter(area.center());
        return QRectF(picture.x() + 0.25 * picture.width(), picture.y() + 0.5 * picture.height(), 0.5 * picture.width(),
                      0.25 * picture.height());
    };
    QQuickItem* box = nullptr;
    const auto findBox = [&]() {
        box = findItem(_rootItem, QStringLiteral("detectionBox"));
        return box != nullptr;
    };
    QTRY_VERIFY_WITH_TIMEOUT(findBox(), TestTimeout::mediumMs());
    QTRY_COMPARE_LT_WITH_TIMEOUT(edgeDistance(sceneRect(box), expectedRect()), 1.0, TestTimeout::mediumMs());

    // Resizing the window must move the box together with the picture.
    const double widthBefore = expectedRect().width();
    _window->resize(_window->width() * 3 / 4, _window->height() * 9 / 10);
    QTRY_VERIFY_WITH_TIMEOUT(!qFuzzyCompare(expectedRect().width(), widthBefore), TestTimeout::mediumMs());
    QTRY_COMPARE_LT_WITH_TIMEOUT(edgeDistance(sceneRect(box), expectedRect()), 1.0, TestTimeout::mediumMs());

    controller->detections()->setDetections({}, {});
    QTRY_VERIFY_WITH_TIMEOUT(!findBox(), TestTimeout::mediumMs());
}

void DetectionUITest::_testBoxesFollowLargeVideo()
{
    startUI();
    if (QTest::currentTestFailed()) {
        return;
    }
    auto* const controller = _engine->singletonInstance<DetectionController*>("QGC", "DetectionController");
    QVERIFY(controller && controller->videoSink());
    const QVideoFrameFormat format(QSize(640, 480), QVideoFrameFormat::Format_Y8);
    controller->videoSink()->setVideoFrame(TestFrameSource{format, [](int, int) { return QColor(Qt::gray); }}.frame());
    controller->detections()->setDetections({{0, 0.9f, QRectF(0, 0, 1, 1)}}, {QStringLiteral("thing")});

    QQuickItem* const videoOutput = findItem(_rootItem, QStringLiteral("videoContent"));
    QVERIFY(videoOutput);
    const QQuickItem* box = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((box = findItem(_rootItem, QStringLiteral("detectionBox"))) != nullptr,
                             TestTimeout::mediumMs());
    // The detection covers the whole picture, which is centered and has an aspect ratio of 4:3.
    const auto boxFitsPicture = [&]() {
        const QRectF area = sceneRect(videoOutput);
        QRectF picture(QPointF(), QSizeF(4, 3).scaled(area.size(), Qt::KeepAspectRatio));
        picture.moveCenter(area.center());
        return edgeDistance(sceneRect(box), picture) < 1.0;
    };
    QTRY_VERIFY_WITH_TIMEOUT(boxFitsPicture(), TestTimeout::mediumMs());
    const double smallWidth = box->width();

    // Exchange the map and the small video window.
    QQuickItem* videoView = videoOutput;
    while (videoView && !videoView->property("pipView").isValid()) {
        videoView = videoView->parentItem();
    }
    QVERIFY(videoView);
    auto* const pipView = videoView->property("pipView").value<QQuickItem*>();
    QVERIFY(QMetaObject::invokeMethod(pipView, "_swapPip"));
    const auto restoreView = qScopeGuard([=]() { (void) QMetaObject::invokeMethod(pipView, "_swapPip"); });
    QTRY_VERIFY_WITH_TIMEOUT(box->width() > 2 * smallWidth && boxFitsPicture(), TestTimeout::mediumMs());
    QVERIFY(verifyVisibility(QStringLiteral("detectionToggleButton"), true, QStringLiteral("large video")));
}
