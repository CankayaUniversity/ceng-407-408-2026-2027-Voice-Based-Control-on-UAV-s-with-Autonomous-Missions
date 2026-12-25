#include "LetterboxTransformTest.h"

#include <QtTest/QTest>

#include "LetterboxTransform.h"

namespace {

constexpr QSize kModelSize(640, 640);

}  // namespace

void LetterboxTransformTest::_testContentRect_data()
{
    QTest::addColumn<QSize>("sourceSize");
    QTest::addColumn<QRect>("expected");

    QTest::newRow("landscape-16-9") << QSize(1920, 1080) << QRect(0, 140, 640, 360);
    QTest::newRow("landscape-4-3") << QSize(640, 480) << QRect(0, 80, 640, 480);
    QTest::newRow("portrait") << QSize(1080, 1920) << QRect(140, 0, 360, 640);
    QTest::newRow("square") << QSize(640, 640) << QRect(0, 0, 640, 640);
    QTest::newRow("upscaled") << QSize(320, 180) << QRect(0, 140, 640, 360);
    QTest::newRow("odd-size") << QSize(333, 777) << QRect(183, 0, 274, 640);
    QTest::newRow("extreme-aspect") << QSize(4000, 1) << QRect(0, 319, 640, 1);
}

void LetterboxTransformTest::_testContentRect()
{
    QFETCH(QSize, sourceSize);
    QFETCH(QRect, expected);

    const LetterboxTransform transform(sourceSize, kModelSize);
    QVERIFY(transform.isValid());
    QCOMPARE(transform.sourceSize(), sourceSize);
    QCOMPARE(transform.modelSize(), kModelSize);
    QCOMPARE(transform.contentRect(), expected);
}

void LetterboxTransformTest::_testInvalidSizes_data()
{
    QTest::addColumn<QSize>("sourceSize");
    QTest::addColumn<QSize>("modelSize");

    QTest::newRow("default-source") << QSize() << kModelSize;
    QTest::newRow("zero-height-source") << QSize(1920, 0) << kModelSize;
    QTest::newRow("negative-source") << QSize(-1920, 1080) << kModelSize;
    QTest::newRow("empty-model") << QSize(1920, 1080) << QSize(0, 0);
}

void LetterboxTransformTest::_testInvalidSizes()
{
    QFETCH(QSize, sourceSize);
    QFETCH(QSize, modelSize);

    const LetterboxTransform transform(sourceSize, modelSize);
    QVERIFY(!transform.isValid());
    QVERIFY(transform.toNormalizedSource(QRectF(0, 0, 640, 640)).isEmpty());
}

void LetterboxTransformTest::_testNormalizedMapping_data()
{
    QTest::addColumn<QSize>("sourceSize");
    QTest::addColumn<QRectF>("modelRect");
    QTest::addColumn<QRectF>("expected");

    // Expected values are written as source pixels / source size.
    QTest::newRow("landscape-center") << QSize(1920, 1080) << QRectF(160, 230, 320, 180)
                                      << QRectF(480.0 / 1920, 270.0 / 1080, 960.0 / 1920, 540.0 / 1080);
    QTest::newRow("portrait-center") << QSize(1080, 1920) << QRectF(230, 160, 180, 320)
                                     << QRectF(270.0 / 1080, 480.0 / 1920, 540.0 / 1080, 960.0 / 1920);
    QTest::newRow("full-frame") << QSize(1920, 1080) << QRectF(0, 140, 640, 360) << QRectF(0, 0, 1, 1);
    QTest::newRow("clipped-to-frame") << QSize(1920, 1080) << QRectF(-64, 50, 192, 180) << QRectF(0, 0, 0.2, 0.25);
    QTest::newRow("padding-only") << QSize(1920, 1080) << QRectF(100, 10, 100, 100) << QRectF();
}

void LetterboxTransformTest::_testNormalizedMapping()
{
    QFETCH(QSize, sourceSize);
    QFETCH(QRectF, modelRect);
    QFETCH(QRectF, expected);

    QCOMPARE(LetterboxTransform(sourceSize, kModelSize).toNormalizedSource(modelRect), expected);
}

UT_REGISTER_TEST_LIGHTWEIGHT(LetterboxTransformTest, TestLabel::Unit, TestLabel::Utilities)
