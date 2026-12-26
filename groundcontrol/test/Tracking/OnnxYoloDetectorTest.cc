#include "OnnxYoloDetectorTest.h"

#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtTest/QTest>
#include <numeric>
#include <vector>

#include "FramePreprocessor.h"
#include "OnnxYoloDetector.h"
#include "TestOnnxModel.h"
#include "TestVideoFrame.h"
#include "TrackingModelResolver.h"

using namespace TestOnnxModel;

namespace {

constexpr int kInt32Type = 6;  // onnx.TensorProto.INT32

class ModelFile
{
public:
    explicit ModelFile(const QByteArray& content)
    {
        QFile file(path());
        _written = file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
    }

    bool isWritten() const { return _written; }

    // The non-ASCII name covers path handling as well.
    QString path() const { return _directory.filePath(QString::fromUtf8("model \xC3\xBC.onnx")); }

private:
    QTemporaryDir _directory;
    bool _written = false;
};

}  // namespace

void OnnxYoloDetectorTest::_testLoadAndInfer()
{
    const ModelFile file(validModel());
    QVERIFY(file.isWritten());

    OnnxYoloDetector detector;
    QVERIFY2(detector.load({file.path(), 2, 1}), qPrintable(detector.errorString()));
    QVERIFY(detector.isLoaded());
    QCOMPARE(detector.inputSize(), QSize(8, 4));

    std::vector<float> input(3 * 4 * 8);
    std::iota(input.begin(), input.end(), 1.0f);
    YoloOutputView output;
    QVERIFY2(detector.infer(input, output), qPrintable(detector.errorString()));
    QVERIFY(output.isValid());
    QCOMPARE(output.channelCount, 6);
    QCOMPARE(output.anchorCount, 16);
    QVERIFY(std::equal(output.values.begin(), output.values.end(), input.begin(), input.end()));

    // The output buffer is reused, not reallocated.
    const float* const buffer = output.values.data();
    input[0] = 42.0f;
    QVERIFY(detector.infer(input, output));
    QCOMPARE(output.values.data(), buffer);
    QCOMPARE(output.values[0], 42.0f);
}

void OnnxYoloDetectorTest::_testNotLoaded()
{
    OnnxYoloDetector detector;
    YoloOutputView output;
    const std::vector<float> input(3 * 4 * 8);
    QVERIFY(!detector.isLoaded());
    QVERIFY(detector.inputSize().isEmpty());
    QVERIFY(!detector.infer(input, output));
    QVERIFY(!detector.errorString().isEmpty());

    const ModelFile file(validModel());
    QVERIFY(detector.load({file.path(), 2, 1}));
    detector.unload();
    QVERIFY(!detector.isLoaded());
    QVERIFY(!detector.infer(input, output));
}

void OnnxYoloDetectorTest::_testWrongInputSize()
{
    const ModelFile file(validModel());
    OnnxYoloDetector detector;
    QVERIFY(detector.load({file.path(), 2, 1}));

    YoloOutputView output;
    QVERIFY(!detector.infer(std::vector<float>(10), output));
    QVERIFY(!output.isValid());
    QVERIFY2(detector.errorString().contains(QStringLiteral("96")), qPrintable(detector.errorString()));

    // The model must survive a rejected call.
    QVERIFY(detector.infer(std::vector<float>(3 * 4 * 8), output));
}

void OnnxYoloDetectorTest::_testUnreadableModel_data()
{
    QTest::addColumn<QByteArray>("content");

    QTest::newRow("empty") << QByteArray();
    QTest::newRow("not-a-model") << QByteArray("<!DOCTYPE html><html>404 Not Found</html>");
    QTest::newRow("truncated") << validModel().chopped(40);
    QTest::newRow("zeros") << QByteArray(4096, '\0');
}

void OnnxYoloDetectorTest::_testUnreadableModel()
{
    QFETCH(QByteArray, content);

    const ModelFile file(content);
    QVERIFY(file.isWritten());
    OnnxYoloDetector detector;
    QVERIFY(!detector.load({file.path(), 2, 1}));
    QVERIFY(!detector.isLoaded());
    QVERIFY2(detector.errorString().contains(file.path()), qPrintable(detector.errorString()));
}

void OnnxYoloDetectorTest::_testUnsupportedModel_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QString>("expectedError");

    const QString input = QStringLiteral("Unsupported model input");
    const QString output = QStringLiteral("Unsupported model output");
    QTest::newRow("dynamic-input-size") << reshapeModel({1, 3, -1, -1}, {1, 6, 16}) << input;
    QTest::newRow("one-color-channel") << reshapeModel({1, 1, 4, 24}, {1, 6, 16}) << input;
    QTest::newRow("batch-of-two") << reshapeModel({2, 3, 4, 4}, {1, 6, 16}) << input;
    QTest::newRow("flat-input") << reshapeModel({1, 96}, {1, 6, 16}) << input;
    QTest::newRow("integer-input") << reshapeModel({1, 3, 4, 8}, {1, 6, 16}, kInt32Type) << input;
    QTest::newRow("flat-output") << reshapeModel({1, 3, 4, 8}, {6, 16}) << output;
    QTest::newRow("no-class-scores") << reshapeModel({1, 3, 4, 8}, {1, 4, 24}) << output;
}

void OnnxYoloDetectorTest::_testUnsupportedModel()
{
    QFETCH(QByteArray, content);
    QFETCH(QString, expectedError);

    const ModelFile file(content);
    OnnxYoloDetector detector;
    QVERIFY(!detector.load({file.path(), 2, 1}));
    QVERIFY(!detector.isLoaded());
    QVERIFY2(detector.errorString().startsWith(expectedError), qPrintable(detector.errorString()));
}

void OnnxYoloDetectorTest::_testClassCountMismatch()
{
    const ModelFile file(validModel());
    OnnxYoloDetector detector;
    QVERIFY(!detector.load({file.path(), 3, 1}));
    QVERIFY(!detector.isLoaded());
    QVERIFY2(detector.errorString().contains(QStringLiteral("has 2 classes, but the label file has 3")),
             qPrintable(detector.errorString()));
}

void OnnxYoloDetectorTest::_testFailedLoadReplacesModel()
{
    const ModelFile file(validModel());
    OnnxYoloDetector detector;
    QVERIFY(detector.load({file.path(), 2, 1}));

    QVERIFY(!detector.load({QStringLiteral("/nonexistent/model.onnx"), 2, 1}));
    QVERIFY(!detector.isLoaded());
    QVERIFY(detector.errorString().contains(QStringLiteral("/nonexistent/model.onnx")));

    QVERIFY(detector.load({file.path(), 2, 1}));
    QVERIFY(detector.isLoaded());
    QVERIFY(detector.errorString().isEmpty());
}

void OnnxYoloDetectorTest::_testGpu()
{
    const ModelFile file(validModel());
    OnnxYoloDetector detector;
    // Whether a GPU can be used depends on the build and on the computer.
    ignoreLogMessage("VoiceCommand.OnnxRuntimeHelper", QtWarningMsg, QRegularExpression(QStringLiteral(".*")));
    const bool loaded = detector.load({file.path(), 2, 1, true});
    QCOMPARE(detector.isLoaded(), loaded);
    QCOMPARE(detector.usesGpu(), loaded);
    QCOMPARE(detector.errorString().isEmpty(), loaded);

    QVERIFY2(detector.load({file.path(), 2, 1, false}), qPrintable(detector.errorString()));
    QVERIFY(!detector.usesGpu());
    YoloOutputView output;
    QVERIFY(detector.infer(std::vector<float>(3 * 4 * 8), output));
}

void OnnxYoloDetectorTest::_testRealModel()
{
    TrackingModel model;
    QString errorString;
    const bool resolved =
        TrackingModelResolver::resolve(TrackingModelResolver::searchDirectories(), model, errorString);
    if (!resolved && model.modelPath.isEmpty()) {
        QSKIP(qPrintable(errorString));
    }
    QVERIFY2(resolved, qPrintable(errorString));

    OnnxYoloDetector detector;
    const int classCount = static_cast<int>(model.labels.size());
    QVERIFY2(detector.load({model.modelPath, classCount}), qPrintable(detector.errorString()));

    // A featureless image passes through the whole pipeline and must not contain any object.
    QVideoFrameFormat format(QSize(1280, 720), QVideoFrameFormat::Format_NV12);
    const TestFrameSource source{format, [](int, int) { return QColor(Qt::gray); }};
    FramePreprocessor preprocessor(detector.inputSize());
    QVERIFY(preprocessor.process(source.frame()));

    YoloOutputView output;
    QVERIFY2(detector.infer(preprocessor.tensor(), output), qPrintable(detector.errorString()));
    QCOMPARE(output.channelCount, 4 + classCount);

    YoloPostprocessor postprocessor;
    QList<Detection> detections;
    QVERIFY(postprocessor.process(output, preprocessor.transform(), detections));
    QVERIFY(detections.isEmpty());
}

UT_REGISTER_TEST_LIGHTWEIGHT(OnnxYoloDetectorTest, TestLabel::Unit, TestLabel::Utilities)
