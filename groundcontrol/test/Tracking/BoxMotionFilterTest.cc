#include "BoxMotionFilterTest.h"

#include <QtTest/QTest>
#include <cmath>

#include "BoxMotionFilter.h"

namespace {

constexpr double kSpeedX = 0.2;
constexpr double kSpeedY = -0.1;

QRectF movingBox(double seconds)
{
    return QRectF(0.1 + kSpeedX * seconds, 0.6 + kSpeedY * seconds, 0.1, 0.2);
}

double centerDistance(const QRectF& a, const QRectF& b)
{
    return std::hypot(a.center().x() - b.center().x(), a.center().y() - b.center().y());
}

}  // namespace

void BoxMotionFilterTest::_testLearnsSpeedAtIrregularIntervals()
{
    double time = 0.0;
    BoxMotionFilter filter(movingBox(time));
    for (const double interval : {0.1, 0.17, 0.1, 0.4, 0.12, 0.25, 0.1}) {
        time += interval;
        filter.predict(interval);
        filter.correct(movingBox(time));
    }
    QCOMPARE_LT(centerDistance(filter.rect(), movingBox(time)), 0.01);

    // The same time in one or in many steps must give the same prediction.
    BoxMotionFilter smallSteps = filter;
    filter.predict(0.5);
    QCOMPARE_LT(centerDistance(filter.rect(), movingBox(time + 0.5)), 0.03);
    for (int i = 0; i < 10; ++i) {
        smallSteps.predict(0.05);
    }
    QCOMPARE_LT(centerDistance(filter.rect(), smallSteps.rect()), 1e-9);
}

void BoxMotionFilterTest::_testStandsStill()
{
    const QRectF box(0.4, 0.4, 0.2, 0.1);
    BoxMotionFilter filter(box);
    for (int i = 0; i < 20; ++i) {
        filter.predict(0.1);
        filter.correct(box);
    }
    filter.predict(3.0);
    QCOMPARE_LT(centerDistance(filter.rect(), box), 1e-6);
    QCOMPARE(filter.rect().size(), box.size());
}

void BoxMotionFilterTest::_testWaitsAtTheEdge()
{
    double time = 2.0;
    BoxMotionFilter filter(movingBox(time));
    for (int i = 0; i < 18; ++i) {
        time += 0.1;
        filter.predict(0.1);
        filter.correct(movingBox(time));
    }
    filter.predict(3.0);
    QCOMPARE(filter.rect().center().x(), 1.0);
}

UT_REGISTER_TEST_LIGHTWEIGHT(BoxMotionFilterTest, TestLabel::Unit, TestLabel::Utilities)
