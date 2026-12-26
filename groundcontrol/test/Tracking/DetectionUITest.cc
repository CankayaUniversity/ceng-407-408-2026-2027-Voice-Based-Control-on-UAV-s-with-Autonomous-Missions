#include "DetectionUITest.h"

#include <QtCore/QFile>
#include <QtMultimedia/QVideoSink>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "DetectionController.h"
#include "Fact.h"
#include "MockLink.h"
#include "QGCPalette.h"
#include "STT/SpeechToTextInterface.h"
#include "SettingsManager.h"
#include "TargetFollower.h"
#include "TestOnnxModel.h"
#include "TestVideoFrame.h"
#include "Vehicle.h"
#include "VideoSettings.h"
#include "VoiceCommandManager.h"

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

/// Finds the first item of a QML component, e.g. "PipView" for PipView.qml.
QQuickItem* findComponent(QQuickItem* root, const QByteArray& typeName)
{
    if (QByteArray(root->metaObject()->className()).startsWith(typeName + "_QMLTYPE")) {
        return root;
    }
    for (QQuickItem* const child : root->childItems()) {
        if (QQuickItem* const found = findComponent(child, typeName)) {
            return found;
        }
    }
    return nullptr;
}

TrackedObject object(int id, float confidence = 0.9f, bool lost = false)
{
    return {id, id % 2, confidence, QRectF(0.1 * (id % 8), 0.25, 0.2, 0.5), lost};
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

#ifdef QGC_ENABLE_TRACKING_GPU
    // Whether the GPU can be used depends on the computer.
    ignoreLogMessage("Tracking.DetectionWorker", QtWarningMsg,
                     QRegularExpression(QStringLiteral("switches to the CPU")));
    ignoreLogMessage("VoiceCommand.OnnxRuntimeHelper", QtWarningMsg, QRegularExpression(QStringLiteral(".*")));
#endif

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
    VoiceCommandManager::instance()->resetSession();
    disconnectMockLink(_mockLink);
    _videoTimer.stop();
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
    // The first use of the GPU can take several seconds.
    QTRY_COMPARE_WITH_TIMEOUT(_controller()->state(), DetectionController::State::Error, TestTimeout::longMs());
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
    controller->detections()->setObjects({{1, 0, 0.9f, QRectF(0.25, 0.5, 0.5, 0.25)}}, {QStringLiteral("thing")});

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

    controller->detections()->setObjects({}, {});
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
    controller->detections()->setObjects({{1, 0, 0.9f, QRectF(0, 0, 1, 1)}}, {QStringLiteral("thing")});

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

DetectionController* DetectionUITest::_controller() const
{
    return _engine->singletonInstance<DetectionController*>("QGC", "DetectionController");
}

void DetectionUITest::_startDetection()
{
    QFile model(_modelDirectory.filePath(QStringLiteral("broken.onnx")));
    QVERIFY(model.open(QIODevice::WriteOnly) && model.write(TestOnnxModel::validModel()) > 0);
    model.close();
    QFile labels(_modelDirectory.filePath(QStringLiteral("broken.labels.txt")));
    QVERIFY(labels.open(QIODevice::WriteOnly) && labels.write("person\ncar") > 0);
    labels.close();

    startUI();
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(_controller());
    QVERIFY(verifyVisibility(QStringLiteral("detectedPanel"), false, QStringLiteral("detection off")));
    QVERIFY(clickButton(QStringLiteral("detectionToggleButton")));
    QTRY_COMPARE_WITH_TIMEOUT(_controller()->state(), DetectionController::State::On, TestTimeout::longMs());
    QVERIFY(verifyVisibility(QStringLiteral("detectedPanel"), true, QStringLiteral("detection on")));
}

bool DetectionUITest::_waitForPanel() const
{
    const QQuickItem* const panel = findItem(_rootItem, QStringLiteral("detectedPanel"));
    return QTest::qWaitFor(
        [panel]() {
            const double height =
                std::min(panel->property("cardHeight").toDouble(), panel->property("maximumHeight").toDouble());
            return qAbs(panel->height() - height) < 0.5 &&
                   qAbs(panel->width() - panel->property("cardWidth").toDouble()) < 0.5;
        },
        TestTimeout::mediumMs());
}

void DetectionUITest::_showObjects(const QList<TrackedObject>& objects)
{
    const QStringList labels = {QStringLiteral("person"), QStringLiteral("car")};
    _controller()->detections()->setObjects(objects, labels);
    _controller()->selection()->setObjects(objects, labels);
}

void DetectionUITest::_testPanel()
{
    _startDetection();
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(verifyText(QStringLiteral("detectedCount"), QStringLiteral("0"), QStringLiteral("no objects")));
    QVERIFY(verifyVisibility(QStringLiteral("detectedEmptyText"), false, QStringLiteral("collapsed")));
    QVERIFY(clickButton(QStringLiteral("detectedPanelHeader")));
    QVERIFY(verifyVisibility(QStringLiteral("detectedEmptyText"), true, QStringLiteral("expanded")));

    _showObjects({object(1, 0.87f), object(2, 0.5f)});
    QVERIFY(verifyText(QStringLiteral("detectedCount"), QStringLiteral("2"), QStringLiteral("two objects")));
    QVERIFY(verifyVisibility(QStringLiteral("detectedEmptyText"), false, QStringLiteral("two objects")));
    QVERIFY(verifyText(QStringLiteral("detectedCardStatus1"), QStringLiteral("87%"), QStringLiteral("first card")));

    // New values must neither move nor resize the cards.
    const QQuickItem* const secondCard = findVisibleItem(_rootItem, QStringLiteral("detectedCard2"));
    const QQuickItem* const secondStatus = findVisibleItem(_rootItem, QStringLiteral("detectedCardStatus2"));
    QVERIFY(secondCard && secondStatus);
    const QQuickItem* const badge = secondStatus->parentItem()->parentItem();
    QVERIFY(_waitForPanel());
    const QRectF cardRect = sceneRect(secondCard);
    const double badgeWidth = badge->width();
    for (const float confidence : {0.05f, 1.0f, 0.63f}) {
        _showObjects({object(1, 1.0f - confidence), object(2, confidence)});
        QCOMPARE(findVisibleItem(_rootItem, QStringLiteral("detectedCard2")), secondCard);
        QCOMPARE(sceneRect(secondCard), cardRect);
        QCOMPARE(badge->width(), badgeWidth);
    }
    _showObjects({object(1), object(2, 0.63f, true)});
    QVERIFY(verifyText(QStringLiteral("detectedCardStatus2"), QStringLiteral("Lost"), QStringLiteral("lost object")));
    QVERIFY(verifyText(QStringLiteral("detectedCount"), QStringLiteral("1"), QStringLiteral("lost object")));
    QCOMPARE(sceneRect(secondCard), cardRect);
    QCOMPARE(badge->width(), badgeWidth);

    QVERIFY(clickButton(QStringLiteral("detectedPanelHeader")));
    QVERIFY(verifyVisibility(QStringLiteral("detectedCard1"), false, QStringLiteral("collapsed")));
    QVERIFY(clickButton(QStringLiteral("detectionToggleButton")));
    QVERIFY(verifyVisibility(QStringLiteral("detectedPanel"), false, QStringLiteral("detection off")));
}

void DetectionUITest::_testSelection_data()
{
    QTest::addColumn<QGCPalette::Theme>("theme");
    QTest::newRow("light") << QGCPalette::Light;
    QTest::newRow("dark") << QGCPalette::Dark;
}

void DetectionUITest::_testSelection()
{
    QFETCH(QGCPalette::Theme, theme);

    _startDetection();
    if (QTest::currentTestFailed()) {
        return;
    }
    const QGCPalette::Theme previousTheme = QGCPalette::globalTheme();
    const auto restoreTheme = qScopeGuard([=]() { QGCPalette::setGlobalTheme(previousTheme); });
    QGCPalette::setGlobalTheme(theme);
    const QGCPalette palette;

    QVERIFY(clickButton(QStringLiteral("detectedPanelHeader")));
    _showObjects({object(1), object(2)});
    const ObjectSelection* const selection = _controller()->selection();

    /// Color of the outline of the video box that belongs to an object.
    const auto outline = [&](int id) -> const QQuickItem* {
        QList<QQuickItem*> pending = {_rootItem};
        while (!pending.isEmpty()) {
            QQuickItem* const item = pending.takeLast();
            if (item->objectName() == QStringLiteral("detectionBox") && item->property("objectId").toInt() == id) {
                return findItem(item, QStringLiteral("detectionOutline"));
            }
            pending.append(item->childItems());
        }
        return nullptr;
    };
    const auto borderColor = [](const QQuickItem* item) {
        return item->property("border").value<QObject*>()->property("color").value<QColor>();
    };
    const auto borderWidth = [](const QQuickItem* item) {
        return item->property("border").value<QObject*>()->property("width").toDouble();
    };
    const auto isHighlighted = [&](int id) {
        const QQuickItem* const card = findVisibleItem(_rootItem, QStringLiteral("detectedCard%1").arg(id));
        const QQuickItem* const box = outline(id);
        const QColor accent = card->property("accentColor").value<QColor>();
        return box && accent == palette.colorBlue() && borderColor(box) == palette.colorBlue();
    };
    const auto isNeutral = [&](int id) {
        const QQuickItem* const card = findVisibleItem(_rootItem, QStringLiteral("detectedCard%1").arg(id));
        const QQuickItem* const box = outline(id);
        const QColor accent = card->property("accentColor").value<QColor>();
        return box && accent == palette.colorGrey() && borderColor(box) == palette.text();
    };

    QTRY_VERIFY_WITH_TIMEOUT(isNeutral(1) && isNeutral(2), TestTimeout::mediumMs());
    const QQuickItem* const labelText = findItem(outline(1)->parentItem(), QStringLiteral("detectionLabelText"));
    QVERIFY(labelText);
    QCOMPARE(labelText->property("text").toString(), QStringLiteral("car #1 90%"));

    QVERIFY(_waitForPanel());
    QVERIFY(clickButton(QStringLiteral("detectedCard1")));
    QCOMPARE(selection->objectId(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(isHighlighted(1) && isNeutral(2), TestTimeout::mediumMs());
    QCOMPARE_GT(borderWidth(outline(1)), borderWidth(outline(2)));

    QVERIFY(clickButton(QStringLiteral("detectedCard2")));
    QCOMPARE(selection->objectId(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(isNeutral(1) && isHighlighted(2), TestTimeout::mediumMs());

    // A lost object stays selected, but its box is hidden.
    _showObjects({object(1), object(2, 0.9f, true)});
    QCOMPARE(selection->state(), ObjectSelection::State::Lost);
    QVERIFY(verifyText(QStringLiteral("detectedCardStatus2"), QStringLiteral("Lost"), QStringLiteral("selected")));
    QCOMPARE(outline(2)->parentItem()->property("visible").toBool(), false);
    _showObjects({object(1)});
    QCOMPARE(selection->state(), ObjectSelection::State::None);
    QTRY_VERIFY_WITH_TIMEOUT(isNeutral(1), TestTimeout::mediumMs());

    QVERIFY(_waitForPanel());
    QVERIFY(clickButton(QStringLiteral("detectedCard1")));
    QCOMPARE(selection->objectId(), 1);
    QVERIFY(clickButton(QStringLiteral("detectedCard1")));
    QCOMPARE(selection->objectId(), 0);
}

void DetectionUITest::_testPanelLayout_data()
{
    QTest::addColumn<QSize>("windowSize");
    QTest::addColumn<double>("videoWidth");  // Relative to the window

    QTest::newRow("small") << QSize(1024, 640) << 0.2;
    QTest::newRow("medium") << QSize(1280, 720) << 0.2;
    QTest::newRow("medium-large-video") << QSize(1280, 720) << 0.5;
    QTest::newRow("large") << QSize(1920, 1080) << 0.2;
    QTest::newRow("large-large-video") << QSize(1920, 1080) << 0.6;
}

void DetectionUITest::_testPanelLayout()
{
    QFETCH(QSize, windowSize);
    QFETCH(double, videoWidth);

    _startDetection();
    if (QTest::currentTestFailed()) {
        return;
    }
    _window->resize(windowSize);
    QTRY_COMPARE_WITH_TIMEOUT(_window->size(), windowSize, TestTimeout::mediumMs());

    QQuickItem* const taskList = findComponent(_rootItem, "VoiceCommandExecutionPanel");
    QQuickItem* const pushToTalk = findComponent(_rootItem, "PushToTalkButton");
    QQuickItem* const video = findComponent(_rootItem, "PipView");
    const QQuickItem* const detectButton = findItem(_rootItem, QStringLiteral("detectionToggleButton"));
    QQuickItem* const panel = findVisibleItem(_rootItem, QStringLiteral("detectedPanel"));
    QVERIFY(taskList && pushToTalk && video && detectButton && panel);
    (void) pushToTalk->setProperty("visible", true);  // Hidden without a microphone
    (void) video->setProperty("_pipSize", videoWidth * windowSize.width());
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(video->width() - videoWidth * windowSize.width()) < 1.0, TestTimeout::mediumMs());

    // Checked at every step of the animations, not only at the end.
    QString problem;
    const auto check = [&]() {
        const QRectF rect = sceneRect(panel);
        for (const QQuickItem* const other :
             {static_cast<const QQuickItem*>(taskList), static_cast<const QQuickItem*>(pushToTalk),
              static_cast<const QQuickItem*>(video), detectButton}) {
            const QRectF overlap = rect.intersected(sceneRect(other));
            if (problem.isEmpty() && overlap.width() > 0.5 && overlap.height() > 0.5) {
                problem = QStringLiteral("%1 covers %2 pixels")
                              .arg(QLatin1String(other->metaObject()->className()))
                              .arg(overlap.height());
            }
        }
    };
    const QObject checkContext;  // Ends the checks before the user interface is destroyed
    for (QQuickItem* const item : {panel, taskList}) {
        (void) connect(item, &QQuickItem::heightChanged, &checkContext, check);
        (void) connect(item, &QQuickItem::widthChanged, &checkContext, check);
    }
    QList<TrackedObject> objects;
    for (int id = 1; id <= 30; ++id) {
        objects.append(object(id));
    }
    _showObjects(objects);
    QVERIFY(clickButton(QStringLiteral("detectedPanelHeader")));
    QVERIFY(_waitForPanel());
    check();
    QVERIFY2(problem.isEmpty(), qPrintable(problem));
    const double heightBefore = panel->height();

    (void) taskList->setProperty("expanded", true);
    QTRY_VERIFY_WITH_TIMEOUT(taskList->height() > 100 && panel->height() < heightBefore, TestTimeout::mediumMs());
    QVERIFY(_waitForPanel());
    (void) taskList->setProperty("expanded", false);
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(panel->height() - heightBefore) < 0.5, TestTimeout::mediumMs());
    check();
    QVERIFY2(problem.isEmpty(), qPrintable(problem));
}

void DetectionUITest::_testPanelMatchesTaskList_data()
{
    _testSelection_data();
}

void DetectionUITest::_testPanelMatchesTaskList()
{
    QFETCH(QGCPalette::Theme, theme);

    _startDetection();
    if (QTest::currentTestFailed()) {
        return;
    }
    const QGCPalette::Theme previousTheme = QGCPalette::globalTheme();
    const auto restoreTheme = qScopeGuard([=]() { QGCPalette::setGlobalTheme(previousTheme); });
    QGCPalette::setGlobalTheme(theme);

    // The background is the item that contains the mouse area of the header.
    const QQuickItem* const taskList = findComponent(_rootItem, "VoiceCommandExecutionPanel");
    const QQuickItem* const header = findItem(_rootItem, QStringLiteral("detectedPanelHeader"));
    QVERIFY(taskList && header);
    const QQuickItem* taskListCard = nullptr;
    for (const QQuickItem* const child : taskList->childItems()) {
        if (!child->childItems().isEmpty()) {
            taskListCard = child;
        }
    }
    QVERIFY(taskListCard);
    const QQuickItem* const panelCard = header->parentItem();
    const auto look = [](const QQuickItem* card) {
        const auto* const border = card->property("border").value<QObject*>();
        return QStringLiteral("%1 %2 %3 %4 %5 %6")
            .arg(card->property("color").value<QColor>().name(QColor::HexArgb),
                 border->property("color").value<QColor>().name(QColor::HexArgb))
            .arg(border->property("width").toDouble())
            .arg(card->property("radius").toDouble())
            .arg(card->width())
            .arg(card->height());
    };
    QTRY_COMPARE_WITH_TIMEOUT(look(panelCard), look(taskListCard), TestTimeout::mediumMs());
}

void DetectionUITest::_showVideo(const TrackedObject& object, const QStringList& labels)
{
    const auto show = [this, object, labels]() {
        _controller()->detections()->setObjects({object}, labels);
        _controller()->selection()->setObjects({object}, labels);
    };
    (void) _videoTimer.disconnect();
    (void) connect(&_videoTimer, &QTimer::timeout, this, show);
    _videoTimer.start(50);
    show();
}

void DetectionUITest::_prepareTracking()
{
    // The build does not contain the schemas for the metadata of the vehicle.
    ignoreLogMessage("ComponentInformation.CompInfoGeneral", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Metadata json schema validation failed:")));
    ignoreLogMessage("ComponentInformation.CompInfoParam", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Metadata json schema validation failed:")));
    // The computer has no pressure sensor.
    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("[Pp]ressure")));

    _startDetection();
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(clickButton(QStringLiteral("detectedPanelHeader")));
    _showVideo(object(2), {QStringLiteral("person")});
    QVERIFY(_waitForPanel());
    QVERIFY(clickButton(QStringLiteral("detectedCard2")));
    QVERIFY(verifyEnabled(QStringLiteral("trackButton"), false, QStringLiteral("no vehicle")));
    QVERIFY(verifyText(QStringLiteral("trackProblem"), QStringLiteral("No connected vehicle"), QStringLiteral("")));

    _mockLink = connectMockLinkAndWaitReady([]() { return MockLink::startPX4MockLink(); }, _vehicle);
    QVERIFY(_mockLink);
    QVERIFY(verifyText(QStringLiteral("trackProblem"), QStringLiteral("The vehicle is not flying"),
                       QStringLiteral("on the ground")));
    _vehicle->sendMavCommand(_vehicle->defaultComponentId(), MAV_CMD_NAV_TAKEOFF, false, 0, 0, 0, 0, 0, 0, 5);
    QTRY_VERIFY_WITH_TIMEOUT(_vehicle->flying() && _vehicle->armed(), TestTimeout::mediumMs());
    _vehicle->setFlightMode(_vehicle->pauseFlightMode());
    QVERIFY(verifyEnabled(QStringLiteral("trackButton"), true, QStringLiteral("flying")));
    QVERIFY(verifyText(QStringLiteral("trackProblem"), QString(), QStringLiteral("flying")));
}

void DetectionUITest::_startTracking()
{
    QVERIFY(_waitForPanel());
    QVERIFY(clickButton(QStringLiteral("trackButton")));
    QVERIFY(waitForDialog(QStringLiteral("Track person #2?")));
    QVERIFY(clickButton(QStringLiteral("followDialogStart")));
    QTRY_COMPARE_WITH_TIMEOUT(_controller()->follower()->state(), TargetFollower::State::Following,
                              TestTimeout::mediumMs());
}

void DetectionUITest::_testTrackNeedsFollowableClass()
{
    _startDetection();
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(clickButton(QStringLiteral("detectedPanelHeader")));
    _showVideo(object(2), {QStringLiteral("airplane")});
    QVERIFY(_waitForPanel());
    QVERIFY(verifyVisibility(QStringLiteral("trackButton"), false, QStringLiteral("not selected")));
    QVERIFY(clickButton(QStringLiteral("detectedCard2")));
    QVERIFY(verifyEnabled(QStringLiteral("trackButton"), false, QStringLiteral("airplane")));
    QVERIFY(verifyText(QStringLiteral("trackProblem"),
                       QStringLiteral("Can only track: person, bicycle, car, motorcycle, bus, truck, sports ball"),
                       QStringLiteral("airplane")));
}

void DetectionUITest::_testTracking()
{
    _prepareTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    const TargetFollower* const follower = _controller()->follower();
    QVERIFY(verifyVisibility(QStringLiteral("followStatusCard"), false, QStringLiteral("before")));

    // Nothing happens without the approval of the operator.
    QVERIFY(_waitForPanel());
    QVERIFY(clickButton(QStringLiteral("trackButton")));
    QVERIFY(waitForDialog(QStringLiteral("Track person #2?")));
    QVERIFY(verifyText(QStringLiteral("followDialogTarget"), QStringLiteral("person #2"), QStringLiteral("dialog")));
    QVERIFY(clickButton(QStringLiteral("followDialogCancel")));
    QVERIFY(verifyVisibility(QStringLiteral("followDialogStart"), false, QStringLiteral("canceled")));
    QCOMPARE(follower->state(), TargetFollower::State::Idle);
    QCOMPARE(_vehicle->flightMode(), _vehicle->pauseFlightMode());

    _startTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    QCOMPARE(_vehicle->flightMode(), QStringLiteral("Offboard"));
    QVERIFY(verifyText(QStringLiteral("followStatusText"), QStringLiteral("Following person #2"),
                       QStringLiteral("following")));
    QVERIFY(verifyEnabled(QStringLiteral("trackButton"), false, QStringLiteral("following")));

    // The operator is warned while the vehicle flies where the camera does not look.
    const auto progressText = [this]() {
        const QQuickItem* const label = findVisibleItem(_rootItem, QStringLiteral("followProgressText"), 0);
        return label ? label->property("text").toString() : QString();
    };
    QVERIFY(progressText().endsWith(QStringLiteral("from the start")));
    TrackedObject near = object(2);
    near.rect = QRectF(0.2, 0.15, 0.2, 0.75);
    _showVideo(near, {QStringLiteral("person")});
    QTRY_VERIFY_WITH_TIMEOUT(progressText().startsWith(QStringLiteral("Moving backward, ")), TestTimeout::mediumMs());
    QVERIFY(progressText().contains(QStringLiteral(" of 20")));
    _showVideo(object(2), {QStringLiteral("person")});
    QTRY_VERIFY_WITH_TIMEOUT(progressText().endsWith(QStringLiteral("from the start")), TestTimeout::mediumMs());

    // The card is in the middle and does not cover the panel, even in this small window.
    const QQuickItem* const card = findVisibleItem(_rootItem, QStringLiteral("followStatusCard"), 0);
    const QQuickItem* const panel = findVisibleItem(_rootItem, QStringLiteral("detectedPanel"), 0);
    QVERIFY(card && panel);
    const QRectF cardArea = card->mapRectToScene(card->boundingRect());
    QCOMPARE_LE(qAbs(cardArea.center().x() - _window->width() / 2.0), 1.0);
    QVERIFY(!cardArea.intersects(panel->mapRectToScene(panel->boundingRect())));

    // The button to stop is red and works on every page, and in a small window.
    const QGCPalette palette;
    QVERIFY(verifyProperty(QStringLiteral("stopTrackingButton"), "backgroundColor", palette.colorRed(),
                           QStringLiteral("following")));
    _window->resize(1024, 640);
    QVERIFY(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewPlan")));
    QVERIFY(verifyVisibility(QStringLiteral("detectedPanel"), false, QStringLiteral("Plan View")));
    QVERIFY(verifyVisibility(QStringLiteral("stopTrackingButton"), true, QStringLiteral("Plan View")));
    QVERIFY(clickButton(QStringLiteral("stopTrackingButton")));
    QTRY_COMPARE_WITH_TIMEOUT(_vehicle->flightMode(), _vehicle->pauseFlightMode(), TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(!follower->active(), TestTimeout::mediumMs());
    QVERIFY(
        verifyText(QStringLiteral("followStatusText"), QStringLiteral("Tracking stopped"), QStringLiteral("stopped")));
    QVERIFY(verifyVisibility(QStringLiteral("stopTrackingButton"), false, QStringLiteral("stopped")));
    QTRY_VERIFY_WITH_TIMEOUT(!findVisibleItem(_rootItem, QStringLiteral("followStatusCard"), 0), TestTimeout::longMs());
}

void DetectionUITest::_testTrackingDialogConditions()
{
    _prepareTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(_waitForPanel());
    QVERIFY(clickButton(QStringLiteral("trackButton")));
    QVERIFY(waitForDialog(QStringLiteral("Track person #2?")));

    const auto verifyProblem = [this](const QString& problem) {
        return verifyEnabled(QStringLiteral("followDialogStart"), problem.isEmpty(), problem) &&
               verifyText(QStringLiteral("followDialogProblem"), problem, QStringLiteral("dialog"));
    };
    QVERIFY(verifyProblem(QString()));
    QVERIFY(verifyVisibility(QStringLiteral("followDialogWarning"), true, QStringLiteral("COM_OBL_RC_ACT is 0")));
    QVERIFY(verifyVisibility(QStringLiteral("followDialogBackwardNote"), true, QStringLiteral("dialog")));

    _showVideo(object(2, 0.9f, true), {QStringLiteral("person")});
    QVERIFY(verifyProblem(QStringLiteral("The object is lost")));
    _showVideo(object(2), {QStringLiteral("person")});
    QVERIFY(verifyProblem(QString()));
    _videoTimer.stop();
    QVERIFY(verifyProblem(QStringLiteral("No current video")));
    _videoTimer.start();
    QVERIFY(verifyProblem(QString()));

    _vehicle->setFlightMode(QStringLiteral("Return"));
    QVERIFY(verifyProblem(QStringLiteral("Switch to Hold or Position mode")));
    _vehicle->setFlightMode(QStringLiteral("Position"));
    QVERIFY(verifyProblem(QString()));

    // Another object is not what the operator was asked about, even if it is selected.
    _showVideo(object(4), {QStringLiteral("person")});
    QVERIFY(verifyProblem(QStringLiteral("person #2 is no longer selected")));
    _controller()->selection()->toggle(4);
    QTRY_VERIFY_WITH_TIMEOUT(_controller()->follower()->canStart(), TestTimeout::shortMs());
    QVERIFY(verifyProblem(QStringLiteral("person #2 is no longer selected")));
    QCOMPARE(_controller()->follower()->state(), TargetFollower::State::Idle);
}

void DetectionUITest::_testStopWithOpenDialog()
{
    _prepareTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    _startTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(QMetaObject::invokeMethod(_window, "_showMessageDialog", Q_ARG(QVariant, QStringLiteral("Other dialog")),
                                      Q_ARG(QVariant, QStringLiteral("Text"))));
    QVERIFY(waitForDialog(QStringLiteral("Other dialog")));
    QVERIFY(clickButton(QStringLiteral("stopTrackingButton")));
    QTRY_VERIFY_WITH_TIMEOUT(!_controller()->follower()->active(), TestTimeout::mediumMs());
    QCOMPARE(_controller()->follower()->endReason(), TargetFollower::EndReason::StoppedByUser);
    QVERIFY(dialogVisible(QStringLiteral("Other dialog")));
    QVERIFY(acceptDialog());
}

void DetectionUITest::_testClosingEndsTracking()
{
    _prepareTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    _startTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    (void) _window->close();
    QVERIFY(waitForDialog(QStringLiteral("Active Vehicle Connections")));
    QCOMPARE(_controller()->follower()->endReason(), TargetFollower::EndReason::Closing);
    QTRY_COMPARE_WITH_TIMEOUT(_vehicle->flightMode(), _vehicle->pauseFlightMode(), TestTimeout::mediumMs());

    // Tracking does not continue if the operator decides not to close the application.
    QVERIFY(rejectDialog());
    QTRY_COMPARE_WITH_TIMEOUT(_controller()->follower()->state(), TargetFollower::State::Idle, TestTimeout::mediumMs());
}

void DetectionUITest::_say(const QString& sentence)
{
    VoiceCommandManager* const manager = VoiceCommandManager::instance();
    SttResult result;
    result.success = true;
    result.text = sentence;
    result.confidence = 1.0f;
    QVERIFY(
        QMetaObject::invokeMethod(manager, "_onTranscriptionFinished", Qt::DirectConnection, Q_ARG(SttResult, result)));
    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Confirming,
                              TestTimeout::mediumMs());
    QVERIFY(waitForDialog(QStringLiteral("Confirm Voice Command")));
}

void DetectionUITest::_clickDialogButton(const QString& text)
{
    QQuickItem* button = nullptr;
    const auto find = [&]() {
        QList<QQuickItem*> pending = {_rootItem};
        while (!pending.isEmpty()) {
            QQuickItem* const item = pending.takeLast();
            if (item->isVisible() && item->inherits("QQuickAbstractButton") && item->property("text") == text) {
                button = item;
                return true;
            }
            pending.append(item->childItems());
        }
        return false;
    };
    QTRY_VERIFY2_WITH_TIMEOUT(find(), qPrintable(text), TestTimeout::mediumMs());
    QVERIFY(button->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
}

void DetectionUITest::_testVoiceTracking()
{
    _prepareTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    _controller()->selection()->clear();

    // The usual dialog for voice commands shows the warnings, but only for this command.
    _say(QStringLiteral("land"));
    QVERIFY(verifyVisibility(QStringLiteral("followDialogBackwardNote"), false, QStringLiteral("land")));
    _clickDialogButton(QStringLiteral("Reject (Cancel)"));
    QTRY_VERIFY_WITH_TIMEOUT(!dialogVisible(QStringLiteral("Confirm Voice Command")), TestTimeout::mediumMs());
    _say(QStringLiteral("Follow the person."));
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(verifyVisibility(QStringLiteral("followDialogBackwardNote"), true, QStringLiteral("follow")));
    QVERIFY(verifyVisibility(QStringLiteral("followDialogWarning"), true, QStringLiteral("COM_OBL_RC_ACT is 0")));

    // Nothing happens before the approval.
    QCOMPARE(_controller()->selection()->objectId(), 0);
    _clickDialogButton(QStringLiteral("Approve (Execute)"));
    if (QTest::currentTestFailed()) {
        return;
    }
    const VoiceCommandManager* const manager = VoiceCommandManager::instance();
    QTRY_COMPARE_WITH_TIMEOUT(_controller()->follower()->state(), TargetFollower::State::Following,
                              TestTimeout::longMs());
    QVERIFY(!dialogVisible(QStringLiteral("Track person")));
    QCOMPARE(_controller()->selection()->objectId(), 2);
    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Idle, TestTimeout::shortMs());
    QCOMPARE(manager->executionStepsVariant().first().toMap().value(QStringLiteral("status")).toInt(),
             static_cast<int>(VoiceCommandManager::ExecutionStepStatus::StepCompleted));
    QCOMPARE(_controller()->follower()->state(), TargetFollower::State::Following);

    // A second object cannot be tracked at the same time.
    _say(QStringLiteral("follow the person"));
    _clickDialogButton(QStringLiteral("Approve (Execute)"));
    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Idle,
                              TestTimeout::mediumMs());
    QCOMPARE(_controller()->follower()->state(), TargetFollower::State::Following);
    QCOMPARE(manager->executionStepsVariant().first().toMap().value(QStringLiteral("failureReason")).toString(),
             QStringLiteral("Tracking is already active. Say \"stop tracking\" first."));
}

void DetectionUITest::_testVoiceTrackingEnds_data()
{
    QTest::addColumn<QString>("sentence");
    QTest::addColumn<TargetFollower::EndReason>("reason");
    QTest::addColumn<QString>("mode");

    using EndReason = TargetFollower::EndReason;
    QTest::newRow("stop-tracking") << QStringLiteral("takibi durdur") << EndReason::StoppedByUser
                                   << QStringLiteral("Hold");
    QTest::newRow("stop-detection") << QStringLiteral("stop detection") << EndReason::DetectionStopped
                                    << QStringLiteral("Hold");
    QTest::newRow("stop") << QStringLiteral("stop") << EndReason::VoiceCommand << QStringLiteral("Hold");
    QTest::newRow("land") << QStringLiteral("land") << EndReason::VoiceCommand << QStringLiteral("Land");
    QTest::newRow("return") << QStringLiteral("return to launch") << EndReason::VoiceCommand
                            << QStringLiteral("Return");
    QTest::newRow("stop-tracking-and-land")
        << QStringLiteral("stop tracking and land") << EndReason::VoiceCommand << QStringLiteral("Land");
}

void DetectionUITest::_testVoiceTrackingEnds()
{
    QFETCH(QString, sentence);
    QFETCH(TargetFollower::EndReason, reason);
    QFETCH(QString, mode);

    _prepareTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    // MockLink does not know the command that PX4 uses for Hold requests by voice.
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Reposition .* command not supported")));
    _startTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    _say(sentence);
    QVERIFY(_controller()->follower()->active());
    _clickDialogButton(QStringLiteral("Approve (Execute)"));
    if (QTest::currentTestFailed()) {
        return;
    }
    QTRY_VERIFY_WITH_TIMEOUT(!_controller()->follower()->active(), TestTimeout::mediumMs());
    QCOMPARE(_controller()->follower()->endReason(), reason);
    QTRY_COMPARE_WITH_TIMEOUT(_vehicle->flightMode(), mode, TestTimeout::mediumMs());
    VoiceCommandManager::instance()->resetSession();
}

void DetectionUITest::_testVoiceTrackingFails_data()
{
    QTest::addColumn<QString>("sentence");
    QTest::addColumn<int>("personCount");
    QTest::addColumn<QString>("error");

    QTest::newRow("several") << QStringLiteral("follow the person") << 2
                             << QStringLiteral(
                                    "There is more than one person (#2, #4). Say the number, for example "
                                    "\"follow person 4\".");
    QTest::newRow("none") << QStringLiteral("follow the car") << 1 << QStringLiteral("No car is visible");
    QTest::newRow("wrong-number") << QStringLiteral("5 numaralı kişiyi takip et") << 1
                                  << QStringLiteral("person #5 is not visible");
}

void DetectionUITest::_testVoiceTrackingFails()
{
    QFETCH(QString, sentence);
    QFETCH(int, personCount);
    QFETCH(QString, error);

    _prepareTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    _controller()->selection()->clear();
    if (personCount == 2) {
        _videoTimer.stop();
        _showObjects({object(2), object(4)});
    }
    _say(sentence);
    _clickDialogButton(QStringLiteral("Approve (Execute)"));
    if (QTest::currentTestFailed()) {
        return;
    }
    const VoiceCommandManager* const manager = VoiceCommandManager::instance();
    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Idle, 15000);
    QCOMPARE(manager->executionStepsVariant().first().toMap().value(QStringLiteral("failureReason")).toString(), error);
    QVERIFY(!_controller()->follower()->active());
    QCOMPARE(_controller()->selection()->objectId(), 0);
    QCOMPARE(_vehicle->flightMode(), _vehicle->pauseFlightMode());
}

void DetectionUITest::_testVoiceDetection()
{
    _prepareTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    const VoiceCommandManager* const manager = VoiceCommandManager::instance();
    const auto finish = [&]() {
        _clickDialogButton(QStringLiteral("Approve (Execute)"));
        QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Idle,
                                  TestTimeout::longMs());
    };
    const auto failure = [&]() {
        return manager->executionStepsVariant().first().toMap().value(QStringLiteral("failureReason")).toString();
    };
    _videoTimer.stop();
    _say(QStringLiteral("stop detection"));
    finish();
    QCOMPARE(failure(), QString());
    QCOMPARE(_controller()->state(), DetectionController::State::Off);

    _say(QStringLiteral("follow the person"));
    finish();
    QVERIFY2(failure().endsWith(QStringLiteral("Object detection is off. Say \"start detection\" first.")),
             qPrintable(failure()));

    // Completed only after the model is loaded
    _say(QStringLiteral("tespiti başlat"));
    finish();
    QCOMPARE(failure(), QString());
    QCOMPARE(_controller()->state(), DetectionController::State::On);

    // The reason is shown if the model cannot be loaded.
    _controller()->stop();
    QFile model(_modelDirectory.filePath(QStringLiteral("broken.onnx")));
    QVERIFY(model.open(QIODevice::WriteOnly) && model.write("not a model") > 0);
    model.close();
    expectLogMessage("Tracking.DetectionService", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Object detection stopped: Cannot load model")));
    _say(QStringLiteral("start detection"));
    finish();
    verifyExpectedLogMessage();
    QVERIFY2(failure().startsWith(QStringLiteral("The detection model cannot be used.")), qPrintable(failure()));
}

void DetectionUITest::_testVoiceSequence()
{
    _prepareTracking();
    if (QTest::currentTestFailed()) {
        return;
    }
    // Landing is part of the approved sequence, but tracking must start first and end before the vehicle lands.
    _controller()->selection()->clear();
    QStringList events;
    TargetFollower* const follower = _controller()->follower();
    const QObject context;
    (void) connect(follower, &TargetFollower::stateChanged, &context, [&]() {
        if (follower->state() == TargetFollower::State::Following || !follower->active()) {
            events.append(follower->active() ? QStringLiteral("following") : QStringLiteral("ended"));
        }
    });
    (void) connect(_vehicle, &Vehicle::flightModeChanged, &context, [&](const QString& mode) {
        if (mode == QStringLiteral("Land")) {
            events.append(mode);
        }
    });
    _say(QStringLiteral("start detection and follow person two and land"));
    _clickDialogButton(QStringLiteral("Approve (Execute)"));
    if (QTest::currentTestFailed()) {
        return;
    }
    QTRY_COMPARE_WITH_TIMEOUT(events.size(), 3, TestTimeout::longMs());
    QCOMPARE(events, QStringList({QStringLiteral("following"), QStringLiteral("ended"), QStringLiteral("Land")}));
    QCOMPARE(follower->endReason(), TargetFollower::EndReason::VoiceCommand);
    VoiceCommandManager::instance()->resetSession();
}
