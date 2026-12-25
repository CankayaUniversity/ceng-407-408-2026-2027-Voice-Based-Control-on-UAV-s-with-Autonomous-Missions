#include "YoloPostprocessorTest.h"

#include <QtTest/QTest>
#include <limits>
#include <vector>

#include "YoloPostprocessor.h"

namespace {

constexpr int kChannelCount = 84;
constexpr int kAnchorCount = 8400;
const LetterboxTransform kTransform(QSize(1920, 1080), QSize(640, 640));

/// Builds a raw [1, 84, 8400] tensor the way YOLO11 lays it out.
class FakeOutput
{
public:
    void setBox(int anchor, float centerX, float centerY, float width, float height)
    {
        _at(0, anchor) = centerX;
        _at(1, anchor) = centerY;
        _at(2, anchor) = width;
        _at(3, anchor) = height;
    }

    void setScore(int anchor, int classId, float score) { _at(4 + classId, anchor) = score; }

    YoloOutputView view() const { return {_values, kChannelCount, kAnchorCount}; }

private:
    float& _at(int channel, int anchor) { return _values[static_cast<size_t>(channel) * kAnchorCount + anchor]; }

    std::vector<float> _values = std::vector<float>(static_cast<size_t>(kChannelCount) * kAnchorCount, 0.0f);
};

}  // namespace

void YoloPostprocessorTest::_testDecodesBoxToVideoCoordinates()
{
    FakeOutput output;
    output.setBox(kAnchorCount - 1, 320, 320, 320, 180);
    output.setScore(kAnchorCount - 1, 79, 0.87f);

    YoloPostprocessor postprocessor;
    QList<Detection> detections;
    QVERIFY(postprocessor.process(output.view(), kTransform, detections));

    QCOMPARE(detections.size(), 1);
    QCOMPARE(detections.first().classId, 79);
    QCOMPARE(detections.first().confidence, 0.87f);
    QCOMPARE(detections.first().rect, QRectF(0.25, 0.25, 0.5, 0.5));
}

void YoloPostprocessorTest::_testPicksBestClass()
{
    FakeOutput output;
    output.setBox(0, 320, 320, 100, 100);
    output.setScore(0, 0, 0.50f);
    output.setScore(0, 2, 0.90f);
    output.setScore(0, 7, 0.60f);

    YoloPostprocessor postprocessor;
    QList<Detection> detections;
    QVERIFY(postprocessor.process(output.view(), kTransform, detections));

    QCOMPARE(detections.size(), 1);
    QCOMPARE(detections.first().classId, 2);
    QCOMPARE(detections.first().confidence, 0.90f);
}

void YoloPostprocessorTest::_testConfidenceThreshold()
{
    FakeOutput output;
    output.setBox(0, 100, 320, 50, 50);
    output.setScore(0, 0, 0.49f);
    output.setBox(1, 300, 320, 50, 50);
    output.setScore(1, 0, 0.50f);
    output.setBox(2, 500, 320, 50, 50);
    output.setScore(2, 0, 0.51f);

    YoloPostprocessor postprocessor({.confidenceThreshold = 0.50f});
    QList<Detection> detections;
    QVERIFY(postprocessor.process(output.view(), kTransform, detections));

    QCOMPARE(detections.size(), 2);
    QCOMPARE(detections.at(0).confidence, 0.51f);
    QCOMPARE(detections.at(1).confidence, 0.50f);
}

void YoloPostprocessorTest::_testClassAwareSuppression()
{
    FakeOutput output;
    output.setBox(0, 320, 320, 100, 100);
    output.setScore(0, 0, 0.90f);
    output.setBox(1, 322, 320, 100, 100);
    output.setScore(1, 0, 0.80f);
    output.setBox(2, 320, 320, 100, 100);
    output.setScore(2, 1, 0.70f);

    YoloPostprocessor postprocessor;
    QList<Detection> detections;
    QVERIFY(postprocessor.process(output.view(), kTransform, detections));

    QCOMPARE(detections.size(), 2);
    QCOMPARE(detections.at(0).classId, 0);
    QCOMPARE(detections.at(0).confidence, 0.90f);
    QCOMPARE(detections.at(1).classId, 1);
}

void YoloPostprocessorTest::_testDropsBoxesInPadding()
{
    FakeOutput output;
    output.setBox(0, 320, 60, 100, 100);
    output.setScore(0, 0, 0.90f);

    YoloPostprocessor postprocessor;
    QList<Detection> detections;
    QVERIFY(postprocessor.process(output.view(), kTransform, detections));
    QVERIFY(detections.isEmpty());
}

void YoloPostprocessorTest::_testIgnoresUnusableValues_data()
{
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    constexpr float infinity = std::numeric_limits<float>::infinity();

    QTest::addColumn<float>("centerX");
    QTest::addColumn<float>("width");
    QTest::addColumn<float>("score");

    QTest::newRow("nan-position") << nan << 100.0f << 0.9f;
    QTest::newRow("infinite-width") << 320.0f << infinity << 0.9f;
    QTest::newRow("zero-width") << 320.0f << 0.0f << 0.9f;
    QTest::newRow("negative-width") << 320.0f << -100.0f << 0.9f;
    QTest::newRow("nan-score") << 320.0f << 100.0f << nan;
}

void YoloPostprocessorTest::_testIgnoresUnusableValues()
{
    QFETCH(float, centerX);
    QFETCH(float, width);
    QFETCH(float, score);

    FakeOutput output;
    output.setBox(0, centerX, 320, width, 100);
    output.setScore(0, 0, score);
    output.setBox(1, 320, 320, 100, 100);
    output.setScore(1, 5, 0.8f);

    YoloPostprocessor postprocessor;
    QList<Detection> detections;
    QVERIFY(postprocessor.process(output.view(), kTransform, detections));

    // The valid neighbour must be unaffected.
    QCOMPARE(detections.size(), 1);
    QCOMPARE(detections.first().classId, 5);
}

void YoloPostprocessorTest::_testInvalidInput_data()
{
    QTest::addColumn<int>("valueCount");
    QTest::addColumn<int>("channelCount");
    QTest::addColumn<int>("anchorCount");
    QTest::addColumn<QSize>("sourceSize");

    const QSize sourceSize(1920, 1080);
    QTest::newRow("empty") << 0 << 0 << 0 << sourceSize;
    QTest::newRow("no-class-channels") << 40 << 4 << 10 << sourceSize;
    QTest::newRow("too-few-values") << 59 << 6 << 10 << sourceSize;
    QTest::newRow("too-many-values") << 61 << 6 << 10 << sourceSize;
    QTest::newRow("negative-shape") << 60 << -6 << -10 << sourceSize;
    QTest::newRow("empty-frame") << 60 << 6 << 10 << QSize();
}

void YoloPostprocessorTest::_testInvalidInput()
{
    QFETCH(int, valueCount);
    QFETCH(int, channelCount);
    QFETCH(int, anchorCount);
    QFETCH(QSize, sourceSize);

    const std::vector<float> values(static_cast<size_t>(valueCount), 0.9f);
    const LetterboxTransform transform(sourceSize, QSize(640, 640));

    YoloPostprocessor postprocessor;
    QList<Detection> detections = {Detection()};
    QVERIFY(!postprocessor.process({values, channelCount, anchorCount}, transform, detections));
    QVERIFY(detections.isEmpty());
}

void YoloPostprocessorTest::_testReuseClearsPreviousResults()
{
    FakeOutput output;
    output.setBox(0, 320, 320, 100, 100);
    output.setScore(0, 0, 0.90f);

    YoloPostprocessor postprocessor;
    QList<Detection> detections;
    QVERIFY(postprocessor.process(output.view(), kTransform, detections));
    QCOMPARE(detections.size(), 1);

    QVERIFY(postprocessor.process(FakeOutput().view(), kTransform, detections));
    QVERIFY(detections.isEmpty());
}

UT_REGISTER_TEST_LIGHTWEIGHT(YoloPostprocessorTest, TestLabel::Unit, TestLabel::Utilities)
