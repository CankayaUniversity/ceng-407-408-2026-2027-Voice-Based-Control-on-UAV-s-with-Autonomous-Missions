#include "NonMaxSuppressionTest.h"

#include <QtTest/QTest>

#include "NonMaxSuppression.h"

namespace {

constexpr double kIouThreshold = 0.45;
constexpr qsizetype kMaxDetections = 100;

}  // namespace

void NonMaxSuppressionTest::_testIntersectionOverUnion_data()
{
    QTest::addColumn<QRectF>("a");
    QTest::addColumn<QRectF>("b");
    QTest::addColumn<double>("expected");

    QTest::newRow("identical") << QRectF(10, 10, 20, 20) << QRectF(10, 10, 20, 20) << 1.0;
    QTest::newRow("half-shifted") << QRectF(0, 0, 10, 10) << QRectF(5, 0, 10, 10) << 1.0 / 3.0;
    QTest::newRow("contained") << QRectF(0, 0, 10, 10) << QRectF(0, 0, 5, 5) << 0.25;
    QTest::newRow("touching-edges") << QRectF(0, 0, 10, 10) << QRectF(10, 0, 10, 10) << 0.0;
    QTest::newRow("disjoint") << QRectF(0, 0, 10, 10) << QRectF(50, 50, 10, 10) << 0.0;
    QTest::newRow("empty") << QRectF() << QRectF(0, 0, 10, 10) << 0.0;
}

void NonMaxSuppressionTest::_testIntersectionOverUnion()
{
    QFETCH(QRectF, a);
    QFETCH(QRectF, b);
    QFETCH(double, expected);

    QCOMPARE(NonMaxSuppression::intersectionOverUnion(a, b), expected);
    QCOMPARE(NonMaxSuppression::intersectionOverUnion(b, a), expected);
}

void NonMaxSuppressionTest::_testKeepsMostConfidentOfOverlapping()
{
    QList<Detection> detections = {
        {0, 0.6f, QRectF(2, 0, 100, 100)},
        {0, 0.9f, QRectF(0, 0, 100, 100)},
        {0, 0.7f, QRectF(300, 300, 50, 50)},
    };
    NonMaxSuppression::apply(detections, kIouThreshold, kMaxDetections);

    QCOMPARE(detections.size(), 2);
    QCOMPARE(detections.at(0).confidence, 0.9f);
    QCOMPARE(detections.at(1).confidence, 0.7f);
}

void NonMaxSuppressionTest::_testKeepsOverlappingDifferentClasses()
{
    QList<Detection> detections = {
        {0, 0.9f, QRectF(0, 0, 100, 100)},
        {1, 0.8f, QRectF(0, 0, 100, 100)},
    };
    NonMaxSuppression::apply(detections, kIouThreshold, kMaxDetections);

    QCOMPARE(detections.size(), 2);
}

void NonMaxSuppressionTest::_testSuppressedBoxDoesNotSuppressOthers()
{
    // B overlaps both A and C, but A and C barely overlap. Once A removes B, C must survive.
    QList<Detection> detections = {
        {0, 0.9f, QRectF(0, 0, 100, 100)},
        {0, 0.8f, QRectF(30, 0, 100, 100)},
        {0, 0.7f, QRectF(60, 0, 100, 100)},
    };
    NonMaxSuppression::apply(detections, kIouThreshold, kMaxDetections);

    QCOMPARE(detections.size(), 2);
    QCOMPARE(detections.at(0).confidence, 0.9f);
    QCOMPARE(detections.at(1).confidence, 0.7f);
}

void NonMaxSuppressionTest::_testOverlapAtThresholdIsKept()
{
    const QList<Detection> input = {
        {0, 0.9f, QRectF(0, 0, 10, 10)},
        {0, 0.8f, QRectF(0, 0, 10, 5)},
    };

    QList<Detection> atThreshold = input;
    NonMaxSuppression::apply(atThreshold, 0.5, kMaxDetections);
    QCOMPARE(atThreshold.size(), 2);

    QList<Detection> aboveThreshold = input;
    NonMaxSuppression::apply(aboveThreshold, 0.49, kMaxDetections);
    QCOMPARE(aboveThreshold.size(), 1);
}

void NonMaxSuppressionTest::_testMaxDetections()
{
    QList<Detection> detections;
    for (int i = 0; i < 10; ++i) {
        detections.append({0, 0.5f + 0.01f * i, QRectF(i * 100, 0, 50, 50)});
    }
    NonMaxSuppression::apply(detections, kIouThreshold, 3);

    QCOMPARE(detections.size(), 3);
    QCOMPARE(detections.at(0).rect.left(), 900.0);
    QCOMPARE(detections.at(1).rect.left(), 800.0);
    QCOMPARE(detections.at(2).rect.left(), 700.0);
}

void NonMaxSuppressionTest::_testEmptyInput()
{
    QList<Detection> detections;
    NonMaxSuppression::apply(detections, kIouThreshold, kMaxDetections);
    QVERIFY(detections.isEmpty());
}

UT_REGISTER_TEST_LIGHTWEIGHT(NonMaxSuppressionTest, TestLabel::Unit, TestLabel::Utilities)
