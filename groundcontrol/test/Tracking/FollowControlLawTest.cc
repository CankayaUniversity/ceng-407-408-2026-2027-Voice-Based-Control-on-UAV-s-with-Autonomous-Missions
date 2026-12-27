#include "FollowControlLawTest.h"

#include <QtCore/QtMath>
#include <QtTest/QTest>
#include <algorithm>
#include <cmath>
#include <limits>

#include "FollowControlLaw.h"
#include "FollowSimulation.h"

namespace {

constexpr int kFrameIntervalMs = 50;
constexpr int kUpdateIntervalMs = 100;
constexpr double kStartHeight = 0.12;
const FollowParameters kParameters;

/// Box of an object at the given angle, in the middle between the upper and the lower edge.
QRectF boxAt(double angleDeg, double height = kStartHeight)
{
    const double halfWidth = std::tan(qDegreesToRadians(kCameraHorizontalFovDeg) / 2.0);
    const double x = 0.5 + std::tan(qDegreesToRadians(angleDeg)) / (2.0 * halfWidth);
    return QRectF(x - 0.02, 0.5 - height / 2.0, 0.04, height);
}

double degrees(double radians)
{
    return qRadiansToDegrees(radians);
}

/// Shows boxes to a control law and collects its commands.
class Flight
{
public:
    /// Starts in front of an object with the given height.
    explicit Flight(double startHeight = kStartHeight)
    {
        show(boxAt(0.0, startHeight), 1000);
        captured = law.captureDistance(timeMs);
    }

    /// Shows the same box for some time and returns the last command.
    FollowCommand show(const QRectF& box, int durationMs = 10000)
    {
        for (const qint64 end = timeMs + durationMs; timeMs < end;) {
            timeMs += kFrameIntervalMs;
            (void) law.addMeasurement(box, timeMs);
            if (timeMs % kUpdateIntervalMs == 0) {
                commands.append(law.update(timeMs));
            }
        }
        return commands.last();
    }

    FollowControlLaw law;
    QList<FollowCommand> commands;
    qint64 timeMs = 0;
    bool captured = false;
};

/// Difference between the largest and the smallest value.
template <typename Value>
double range(const QList<FollowSimulation::Sample>& samples, Value value)
{
    const auto [min, max] = std::minmax_element(samples.cbegin(), samples.cend(),
                                                [&](const auto& a, const auto& b) { return value(a) < value(b); });
    return value(*max) - value(*min);
}

/// Counts how often the speed changes from increasing to decreasing or back. Changes below 0.2 m/s are ignored.
int countReversals(const QList<FollowSimulation::Sample>& samples)
{
    constexpr double kMinChange = 0.2;
    int count = 0;
    int direction = 0;
    double min = samples.first().speed;
    double max = min;
    for (const FollowSimulation::Sample& sample : samples) {
        const double speed = sample.speed;
        min = std::min(min, speed);
        max = std::max(max, speed);
        const int newDirection = speed > min + kMinChange ? 1 : (speed < max - kMinChange ? -1 : 0);
        if (newDirection != 0 && newDirection != direction) {
            count += direction != 0 ? 1 : 0;
            direction = newDirection;
        }
        if (direction > 0) {
            min = max;  // Only a decrease from the highest value matters now
        } else if (direction < 0) {
            max = min;
        }
    }
    return count;
}

void addDelayColumns()
{
    QTest::addColumn<int>("latencyMs");
    QTest::addColumn<int>("frameIntervalMs");
}

struct Delay
{
    const char* name;
    int latencyMs;
    int frameIntervalMs;
};

constexpr Delay kDelays[] = {{"gpu", 250, 50}, {"cpu", 450, 100}, {"slow", 600, 150}};

}  // namespace

void FollowControlLawTest::_testFollowableClasses()
{
    for (const char* const label : {"person", "bicycle", "car", "motorcycle", "bus", "truck", "sports ball"}) {
        QVERIFY2(isFollowableClass(QString::fromLatin1(label)), label);
    }
    for (const char* const label : {"airplane", "bird", "surfboard", "Person", "person ", "sports", ""}) {
        QVERIFY2(!isFollowableClass(QString::fromLatin1(label)), label);
    }
    QVERIFY(!isFollowableClass(QString()));
}

void FollowControlLawTest::_testTurnDirection_data()
{
    QTest::addColumn<double>("angle");
    QTest::addColumn<int>("direction");
    QTest::newRow("right") << 15.0 << 1;
    QTest::newRow("left") << -15.0 << -1;
    QTest::newRow("center") << 0.0 << 0;
}

void FollowControlLawTest::_testTurnDirection()
{
    QFETCH(double, angle);
    QFETCH(int, direction);

    Flight flight;
    QVERIFY(flight.captured);
    const FollowCommand command = flight.show(boxAt(angle));
    QCOMPARE((command.yawRate > 0.0) - (command.yawRate < 0.0), direction);
    QCOMPARE(command.forwardSpeed, 0.0);
}

void FollowControlLawTest::_testTurnRateUsesFieldOfView()
{
    Flight flight;
    const double expected = kParameters.yawGain * (20.0 - kParameters.yawDeadbandDeg);
    QCOMPARE_LT(std::abs(degrees(flight.show(boxAt(20.0)).yawRate) - expected), 0.01);
    QCOMPARE_LT(std::abs(degrees(flight.show(boxAt(-20.0)).yawRate) + expected), 0.01);
}

void FollowControlLawTest::_testDistance_data()
{
    QTest::addColumn<double>("relativeDistance");
    QTest::addColumn<double>("expectedSpeed");
    const auto speed = [](double gain, double error) { return gain * (error - kParameters.distanceDeadband); };
    QTest::newRow("far") << 1.5 << speed(kParameters.distanceGain, 0.5);
    QTest::newRow("same") << 1.0 << 0.0;
    QTest::newRow("near") << 0.8 << -speed(kParameters.backwardGain, 0.25);  // The box is 25 % higher
    QTest::newRow("nearer") << 1.0 / 1.4 << -speed(kParameters.backwardGain, 0.4);
}

void FollowControlLawTest::_testDistance()
{
    QFETCH(double, relativeDistance);
    QFETCH(double, expectedSpeed);

    Flight flight;
    const FollowCommand command = flight.show(boxAt(0.0, kStartHeight / relativeDistance));
    QCOMPARE_LT(std::abs(command.forwardSpeed - expectedSpeed), 0.01);
    QCOMPARE(command.yawRate, 0.0);
}

void FollowControlLawTest::_testDeadband()
{
    for (const double angle : {-2.9, 2.9}) {
        for (const double relativeDistance : {0.93, 1.07}) {
            Flight flight;
            (void) flight.show(boxAt(angle, kStartHeight / relativeDistance));
            for (const FollowCommand& command : std::as_const(flight.commands)) {
                QCOMPARE(command.yawRate, 0.0);
                QCOMPARE(command.forwardSpeed, 0.0);
            }
        }
    }

    // The speed starts at zero outside of the deadband.
    Flight flight;
    const FollowCommand command = flight.show(boxAt(3.1, kStartHeight / 1.09));
    QVERIFY(command.yawRate > 0.0 && degrees(command.yawRate) < 0.2);
    QVERIFY(command.forwardSpeed > 0.0 && command.forwardSpeed < 0.1);
}

void FollowControlLawTest::_testSpeedLimits()
{
    Flight flight;
    QCOMPARE(flight.show(boxAt(0.0, kStartHeight / 5.0)).forwardSpeed, kParameters.maxForwardSpeed);
    QCOMPARE(flight.show(boxAt(0.0, kStartHeight * 5.0)).forwardSpeed, -kParameters.maxBackwardSpeed);
    QCOMPARE(degrees(flight.show(boxAt(47.0)).yawRate), kParameters.maxYawRateDeg);
    QCOMPARE(degrees(flight.show(boxAt(-47.0)).yawRate), -kParameters.maxYawRateDeg);
}

void FollowControlLawTest::_testAccelerationLimits()
{
    Flight flight;
    (void) flight.show(boxAt(47.0, kStartHeight));
    (void) flight.show(boxAt(-47.0, kStartHeight));
    (void) flight.show(boxAt(0.0, kStartHeight / 5.0));
    (void) flight.show(boxAt(0.0, kStartHeight * 5.0));
    (void) flight.show(boxAt(0.0, kStartHeight / 5.0));

    const double seconds = kUpdateIntervalMs / 1000.0;
    double maxIncrease = 0.0;
    double maxBackwardIncrease = 0.0;
    double maxDecrease = 0.0;
    double maxYawChange = 0.0;
    for (qsizetype i = 1; i < flight.commands.size(); ++i) {
        const double before = flight.commands[i - 1].forwardSpeed;
        const double after = flight.commands[i].forwardSpeed;
        const double change = std::abs(after - before) / seconds;
        double& maxChange = std::abs(after) <= std::abs(before) ? maxDecrease
                            : after < 0.0                       ? maxBackwardIncrease
                                                                : maxIncrease;
        maxChange = std::max(maxChange, change);
        maxYawChange =
            std::max(maxYawChange, std::abs(flight.commands[i].yawRate - flight.commands[i - 1].yawRate) / seconds);
    }
    // The limits are reached, but not exceeded.
    QCOMPARE_LT(std::abs(maxIncrease - kParameters.maxAcceleration), 1e-6);
    QCOMPARE_LT(std::abs(maxBackwardIncrease - kParameters.maxBackwardAcceleration), 1e-6);
    QCOMPARE_LT(std::abs(maxDecrease - kParameters.maxDeceleration), 1e-6);
    QCOMPARE_LT(std::abs(degrees(maxYawChange) - kParameters.maxYawAccelDeg), 1e-6);
}

void FollowControlLawTest::_testChangeOfDirection()
{
    Flight flight;
    (void) flight.show(boxAt(0.0, kStartHeight / 5.0));
    const qsizetype first = flight.commands.size();
    (void) flight.show(boxAt(0.0, kStartHeight * 5.0));

    // The vehicle stops before it flies backward.
    const auto begin = flight.commands.cbegin() + first;
    const auto stopped = std::find_if(begin, flight.commands.cend(),
                                      [](const FollowCommand& command) { return command.forwardSpeed <= 0.0; });
    QVERIFY(stopped != flight.commands.cend());
    QCOMPARE(stopped->forwardSpeed, 0.0);
}

void FollowControlLawTest::_testBoxAtEdge_data()
{
    QTest::addColumn<QRectF>("box");
    QTest::newRow("bottom") << QRectF(0.48, 0.95, 0.04, 0.05);
    QTest::newRow("top") << QRectF(0.48, 0.0, 0.04, 0.05);
}

void FollowControlLawTest::_testBoxAtEdge()
{
    QFETCH(QRectF, box);

    // Only the visible part is small, so the object must not look far away.
    Flight flight;
    (void) flight.show(box);
    for (const FollowCommand& command : std::as_const(flight.commands)) {
        QCOMPARE(command.forwardSpeed, 0.0);
    }

    // The vehicle still turns, and stops if it was already flying forward.
    QCOMPARE_GT(flight.show(box.translated(0.3, 0.0)).yawRate, 0.0);
    QCOMPARE_GT(flight.show(boxAt(0.0, kStartHeight / 2.0)).forwardSpeed, 1.0);
    QCOMPARE(flight.show(box).forwardSpeed, 0.0);
}

void FollowControlLawTest::_testGrowingBoxAtEdge()
{
    // The visible part is already too large: the object is certainly too near.
    Flight flight;
    QCOMPARE(flight.show(QRectF(0.4, 0.5, 0.2, 0.5)).forwardSpeed, -kParameters.maxBackwardSpeed);
}

void FollowControlLawTest::_testLeaningVehicle()
{
    // The nose goes up, so the same object moves down in the picture and is stretched. It is not nearer than before.
    constexpr double objectAngle = 7.0;
    const double halfHeight = std::tan(qDegreesToRadians(kCameraHorizontalFovDeg) / 2.0) / kCameraAspectRatio;
    const auto boxBelowCenter = [&](double angleDeg) {
        const double top = std::tan(qDegreesToRadians(angleDeg - objectAngle / 2.0)) / halfHeight;
        const double bottom = std::tan(qDegreesToRadians(angleDeg + objectAngle / 2.0)) / halfHeight;
        return QRectF(0.48, 0.5 + top / 2.0, 0.04, (bottom - top) / 2.0);
    };
    Flight flight;
    (void) flight.show(boxBelowCenter(20.0));
    QVERIFY(flight.law.captureDistance(flight.timeMs));
    QCOMPARE_GT(boxBelowCenter(32.0).height(), 1.2 * boxBelowCenter(20.0).height());
    QCOMPARE(flight.show(boxBelowCenter(32.0)).forwardSpeed, 0.0);
}

void FollowControlLawTest::_testCutOffWhileTooNear()
{
    // The feet leave the picture. The vehicle must not slow down, but get a little faster.
    Flight flight;
    const FollowCommand before = flight.show(boxAt(0.0, kStartHeight * 1.2));
    QCOMPARE_LT(before.forwardSpeed, 0.0);
    const QRectF cutOff(0.48, 0.95, 0.04, 0.05);
    const FollowCommand after = flight.show(cutOff, 2000);
    QCOMPARE_LT(after.forwardSpeed, before.forwardSpeed - 0.3);
    QCOMPARE_GT(after.forwardSpeed, before.forwardSpeed - 1.0);
    QCOMPARE(flight.show(cutOff, 60000).forwardSpeed, -kParameters.maxBackwardSpeed);
    // The whole object is visible again.
    QCOMPARE(flight.show(boxAt(0.0)).forwardSpeed, 0.0);
}

void FollowControlLawTest::_testWrongBox_data()
{
    QTest::addColumn<double>("factor");
    QTest::addColumn<int>("frames");
    QTest::addColumn<double>("maxSpeed");     // m/s
    QTest::addColumn<double>("maxDistance");  // Meters
    QTest::newRow("twice-as-high") << 2.0 << 1 << 0.1 << 0.05;
    QTest::newRow("whole-picture") << 0.9 / kStartHeight << 1 << 0.1 << 0.05;
    QTest::newRow("three-frames") << 0.9 / kStartHeight << 3 << 0.4 << 0.3;
}

void FollowControlLawTest::_testWrongBox()
{
    QFETCH(double, factor);
    QFETCH(int, frames);
    QFETCH(double, maxSpeed);
    QFETCH(double, maxDistance);

    // The object does not move, but the box is suddenly much larger for a moment.
    Flight flight;
    (void) flight.show(boxAt(0.0), 1000);
    const qsizetype first = flight.commands.size();
    (void) flight.show(boxAt(0.0, kStartHeight * factor), frames * kFrameIntervalMs);
    (void) flight.show(boxAt(0.0), 3000);

    double fastest = 0.0;
    double distance = 0.0;
    double before = 0.0;
    for (const FollowCommand& command : flight.commands.sliced(first)) {
        const double speed = -command.forwardSpeed;
        QCOMPARE_GE(speed, 0.0);  // Nor does it jump forward afterwards
        QCOMPARE_LE(speed - before, kParameters.maxBackwardAcceleration * kUpdateIntervalMs / 1000.0 + 1e-6);
        before = speed;
        fastest = std::max(fastest, speed);
        distance += speed * kUpdateIntervalMs / 1000.0;
    }
    QCOMPARE_LT(fastest, maxSpeed);
    QCOMPARE_LT(distance, maxDistance);
    QCOMPARE(flight.commands.last().forwardSpeed, 0.0);
}

void FollowControlLawTest::_testWideAngle()
{
    const auto speedAt = [](double angle, double relativeDistance) {
        Flight flight;
        return flight.show(boxAt(angle, kStartHeight / relativeDistance)).forwardSpeed;
    };
    const double fullSpeed = speedAt(0.0, 1.5);
    QCOMPARE_GT(fullSpeed, 1.0);
    for (const double side : {-1.0, 1.0}) {
        QCOMPARE(speedAt(side * 24.0, 1.5), fullSpeed);
        QCOMPARE_LT(std::abs(speedAt(side * 32.5, 1.5) - fullSpeed / 2.0), 0.01);
        QCOMPARE(speedAt(side * 41.0, 1.5), 0.0);
        // Flying backward is not reduced: the object is too near.
        QCOMPARE(speedAt(side * 41.0, 0.8), speedAt(0.0, 0.8));
    }
}

void FollowControlLawTest::_testNearObject()
{
    // The same relative error is a shorter distance if the object is near.
    const auto speedFor = [](double startHeight) {
        Flight flight(startHeight);
        return flight.show(boxAt(0.0, startHeight / 1.5)).forwardSpeed;
    };
    const double fullSpeed = speedFor(kParameters.fullGainBoxHeight);
    QCOMPARE_LT(std::abs(speedFor(kParameters.fullGainBoxHeight / 2.0) - fullSpeed), 0.01);
    QCOMPARE_LT(std::abs(speedFor(kParameters.fullGainBoxHeight * 2.0) - fullSpeed / 2.0), 0.01);
}

void FollowControlLawTest::_testIrregularFrames()
{
    // The object moves to the side and away. The smoothed result must depend on the time, not on the number of frames.
    const auto commandAfter = [](const QList<int>& intervals) {
        Flight flight;
        qint64 frameTime = flight.timeMs;
        qsizetype next = 0;
        for (const qint64 end = flight.timeMs + 1200; flight.timeMs < end;) {
            flight.timeMs += 10;
            if (flight.timeMs - frameTime >= intervals[next % intervals.size()]) {
                frameTime = flight.timeMs;
                ++next;
                (void) flight.law.addMeasurement(boxAt(15.0, kStartHeight / 1.4), frameTime);
            }
            if (flight.timeMs % kUpdateIntervalMs == 0) {
                flight.commands.append(flight.law.update(flight.timeMs));
            }
        }
        return flight.commands.last();
    };
    const FollowCommand regular = commandAfter({50});
    QCOMPARE_GT(regular.forwardSpeed, 0.5);
    for (const QList<int>& intervals : {QList<int>{30, 170, 40, 160}, QList<int>{200}, QList<int>{10, 10, 280}}) {
        const FollowCommand irregular = commandAfter(intervals);
        QCOMPARE_LT(std::abs(irregular.forwardSpeed - regular.forwardSpeed), 0.15);
        QCOMPARE_LT(std::abs(degrees(irregular.yawRate - regular.yawRate)), 1.5);
    }
}

void FollowControlLawTest::_testLateUpdate()
{
    // The user interface was busy for some seconds. The speed must not jump when it continues.
    Flight flight;
    flight.timeMs += 5000;
    QVERIFY(flight.law.addMeasurement(boxAt(47.0, kStartHeight), flight.timeMs));
    const FollowCommand command = flight.law.update(flight.timeMs);
    const double seconds = kParameters.maxUpdateIntervalMs / 1000.0;
    QCOMPARE_LE(degrees(command.yawRate), kParameters.maxYawAccelDeg * seconds + 1e-6);

    // Neither a repeated nor an older time changes the speed.
    QCOMPARE(flight.law.update(flight.timeMs).yawRate, command.yawRate);
    QCOMPARE(flight.law.update(flight.timeMs - 1000).yawRate, command.yawRate);
}

void FollowControlLawTest::_testInvalidMeasurement_data()
{
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    constexpr double infinity = std::numeric_limits<double>::infinity();
    QTest::addColumn<QRectF>("box");
    QTest::newRow("null") << QRectF();
    QTest::newRow("no-height") << QRectF(0.5, 0.5, 0.1, 0.0);
    QTest::newRow("no-width") << QRectF(0.5, 0.5, 0.0, 0.1);
    QTest::newRow("negative-size") << QRectF(0.5, 0.5, -0.1, -0.1);
    QTest::newRow("nan-position") << QRectF(nan, 0.5, 0.1, 0.1);
    QTest::newRow("nan-size") << QRectF(0.5, 0.5, 0.1, nan);
    QTest::newRow("infinite") << QRectF(0.5, 0.5, 0.1, infinity);
    QTest::newRow("outside") << QRectF(1.2, 0.5, 0.1, 0.1);
    QTest::newRow("pixels") << QRectF(100, 100, 50, 80);
}

void FollowControlLawTest::_testInvalidMeasurement()
{
    QFETCH(QRectF, box);

    Flight flight;
    const FollowCommand before = flight.show(boxAt(10.0, kStartHeight / 1.4));
    QVERIFY(!flight.law.addMeasurement(box, flight.timeMs + 10));
    const FollowCommand after = flight.show(boxAt(10.0, kStartHeight / 1.4), kUpdateIntervalMs);
    QCOMPARE_LT(std::abs(after.forwardSpeed - before.forwardSpeed), 1e-6);
    QCOMPARE_LT(std::abs(after.yawRate - before.yawRate), 1e-6);

    // Invalid boxes do not keep the vehicle moving.
    const FollowCommand stopped = flight.show(box, 3000);
    QCOMPARE(stopped.forwardSpeed, 0.0);
    QCOMPARE(stopped.yawRate, 0.0);
    QVERIFY(!FollowControlLaw().addMeasurement(box, 0));
}

void FollowControlLawTest::_testOldMeasurement()
{
    Flight flight;
    (void) flight.show(boxAt(20.0, kStartHeight / 5.0));
    QVERIFY(!flight.law.addMeasurement(boxAt(0.0), flight.timeMs));
    QVERIFY(!flight.law.addMeasurement(boxAt(0.0), flight.timeMs - 50));

    // No new boxes: slow down after the timeout, as fast as allowed, and stay there.
    const double speed = flight.commands.last().forwardSpeed;
    QCOMPARE(speed, kParameters.maxForwardSpeed);
    const qint64 lastBox = flight.timeMs;
    FollowCommand command;
    const auto wait = [&](int durationMs) {
        for (const qint64 end = flight.timeMs + durationMs; flight.timeMs < end;) {
            flight.timeMs += kUpdateIntervalMs;
            command = flight.law.update(flight.timeMs);
        }
    };
    wait(kParameters.measurementTimeoutMs - kUpdateIntervalMs);
    QVERIFY(flight.law.hasRecentMeasurement(flight.timeMs));
    QCOMPARE(command.forwardSpeed, speed);
    wait(kUpdateIntervalMs);
    QCOMPARE(flight.timeMs - lastBox, kParameters.measurementTimeoutMs);
    QVERIFY(!flight.law.hasRecentMeasurement(flight.timeMs));
    QCOMPARE_LT(command.forwardSpeed, speed);
    wait(1000);
    QCOMPARE(command.forwardSpeed, 0.0);
    QCOMPARE(command.yawRate, 0.0);

    // The object is back at another place: continue with the new position and the old distance.
    QCOMPARE(flight.show(boxAt(0.0)).forwardSpeed, 0.0);
    QCOMPARE_LT(flight.show(boxAt(-20.0)).yawRate, 0.0);
}

void FollowControlLawTest::_testCaptureDistance()
{
    // The vehicle does not move before the distance is known.
    FollowControlLaw law;
    QVERIFY(!law.captureDistance(0));
    QVERIFY(!law.hasRecentMeasurement(0));
    for (qint64 time = 0; time <= 1000; time += 100) {
        QVERIFY(law.addMeasurement(boxAt(30.0), time));
        const FollowCommand command = law.update(time);
        QCOMPARE(command.forwardSpeed, 0.0);
        QCOMPARE(command.yawRate, 0.0);
    }
    QVERIFY(!law.captureDistance(1000 + kParameters.measurementTimeoutMs));
    QVERIFY(law.captureDistance(1000));

    // The real height of a box at the edge is unknown.
    QVERIFY(law.addMeasurement(QRectF(0.4, 0.8, 0.1, 0.2), 1100));
    QVERIFY(!law.captureDistance(1100));
}

void FollowControlLawTest::_testReset()
{
    Flight flight;
    QCOMPARE_GT(flight.show(boxAt(20.0, kStartHeight / 2.0)).forwardSpeed, 1.0);
    flight.law.reset();
    QVERIFY(!flight.law.hasRecentMeasurement(flight.timeMs));
    const FollowCommand command = flight.show(boxAt(20.0, kStartHeight / 2.0));
    QCOMPARE(command.forwardSpeed, 0.0);
    QCOMPARE(command.yawRate, 0.0);
}

void FollowControlLawTest::_testClosedLoop_data()
{
    addDelayColumns();
    QTest::addColumn<double>("startDistance");
    QTest::addColumn<double>("startAngle");
    QTest::addColumn<double>("walkAhead");   // Speed in m/s
    QTest::addColumn<double>("walkRight");
    QTest::addColumn<double>("walkedTime");  // Seconds until the person stops

    constexpr double kNeverStops = 1000.0;
    for (const auto& [name, latencyMs, frameIntervalMs] : kDelays) {
        for (const double distance : {8.0, 12.0}) {
            const auto row = [&](const char* path) -> QTestData& {
                return QTest::addRow("%s-%s-%dm", path, name, static_cast<int>(distance))
                       << latencyMs << frameIntervalMs << distance;
            };
            row("standing-right") << 25.0 << 0.0 << 0.0 << 0.0;
            row("standing-left") << -25.0 << 0.0 << 0.0 << 0.0;
            row("away") << 0.0 << 1.0 << 0.0 << kNeverStops;
            row("crossing") << 0.0 << 0.0 << 1.0 << kNeverStops;
            row("away-then-stops") << 0.0 << 1.5 << 0.0 << 10.0;
            row("approaching-then-stops") << 0.0 << -0.5 << 0.0 << 4.0;
        }
    }
}

void FollowControlLawTest::_testClosedLoop()
{
    QFETCH(int, latencyMs);
    QFETCH(int, frameIntervalMs);
    QFETCH(double, startDistance);
    QFETCH(double, startAngle);
    QFETCH(double, walkAhead);
    QFETCH(double, walkRight);
    QFETCH(double, walkedTime);

    const double angle = qDegreesToRadians(startAngle);
    const auto path = [=](double seconds) -> FollowSimulation::Point {
        const double walked = std::clamp(seconds - 3.0, 0.0, walkedTime);
        return {startDistance * std::cos(angle) + walkAhead * walked,
                startDistance * std::sin(angle) + walkRight * walked};
    };
    FollowSimulation simulation({.path = path, .latencyMs = latencyMs, .frameIntervalMs = frameIntervalMs});
    const QList<FollowSimulation::Sample> samples = simulation.run(60.0);
    QVERIFY(std::all_of(samples.cbegin(), samples.cend(), [](const auto& sample) { return sample.visible; }));

    // At the end nothing changes any more. Small changes come from the steps of the walking person.
    const QList<FollowSimulation::Sample> end = samples.last(200);
    QCOMPARE_LT(range(end, [](const auto& sample) { return sample.command.forwardSpeed; }), 0.15);
    QCOMPARE_LT(range(end, [](const auto& sample) { return degrees(sample.command.yawRate); }), 1.0);
    QCOMPARE_LT(range(end, [](const auto& sample) { return sample.distance; }), 0.2);
    QCOMPARE_LT(range(end, [](const auto& sample) { return sample.angleDeg; }), 1.0);

    // The vehicle flies as fast as the person, at a distance that is reasonably close to the one at the start.
    const double speed = walkedTime > 60.0 ? std::hypot(walkAhead, walkRight) : 0.0;
    QCOMPARE_LT(std::abs(end.last().command.forwardSpeed - speed), 0.1);
    const double maxError = kParameters.distanceDeadband + speed / kParameters.distanceGain + 0.06;
    QCOMPARE_LT(std::abs(end.last().distance / startDistance - 1.0), maxError);
    QCOMPARE_LT(std::abs(end.last().angleDeg), kParameters.yawDeadbandDeg + 1.0);

    // It gets there without swinging: the speed rises and falls at most once, and the vehicle turns
    // only a little too far and not back again. Known limit: near the object, the leaning of the vehicle changes the
    // height of the box so much that the speed swings some times while following an object that goes away.
    QCOMPARE_LE(countReversals(samples), startDistance < 10.0 && walkAhead > 0.0 ? 5 : 1);
    if (startAngle != 0.0) {
        const double side = std::copysign(1.0, startAngle);
        bool passedCenter = false;
        for (const FollowSimulation::Sample& sample : samples) {
            QCOMPARE_GT(side * sample.angleDeg, -0.25 * std::abs(startAngle));
            passedCenter = passedCenter || side * sample.angleDeg < 0.0;
            QVERIFY(!passedCenter || side * sample.angleDeg < kParameters.yawDeadbandDeg);
        }
    }
}

void FollowControlLawTest::_testClosedLoopApproachingPerson_data()
{
    addDelayColumns();
    QTest::addColumn<double>("startDistance");
    QTest::addColumn<double>("walkingSpeed");
    for (const auto& [name, latencyMs, frameIntervalMs] : kDelays) {
        for (const double distance : {12.0, 14.0}) {
            for (const double speed : {0.5, 1.0, 1.5, 2.5}) {
                if (latencyMs >= 600 && distance < 14.0 && speed > 2.0) {
                    continue;  // Known limit: the person is below the picture before the vehicle is fast enough.
                }
                QTest::addRow("%s-%dm-%.1fmps", name, static_cast<int>(distance), speed)
                    << latencyMs << frameIntervalMs << distance << speed;
            }
        }
    }
}

void FollowControlLawTest::_testClosedLoopApproachingPerson()
{
    QFETCH(int, latencyMs);
    QFETCH(int, frameIntervalMs);
    QFETCH(double, startDistance);
    QFETCH(double, walkingSpeed);

    // Comes towards the vehicle and stops suddenly.
    constexpr double walkedDistance = 18.0;
    const auto path = [=](double seconds) -> FollowSimulation::Point {
        return {startDistance - std::clamp(walkingSpeed * (seconds - 3.0), 0.0, walkedDistance), 0.0};
    };
    FollowSimulation simulation({.path = path, .latencyMs = latencyMs, .frameIntervalMs = frameIntervalMs});
    const QList<FollowSimulation::Sample> walking = simulation.run(3.0 + walkedDistance / walkingSpeed);
    const QList<FollowSimulation::Sample> standing = simulation.run(20.0);

    // The vehicle gets as fast as the person before the person is too near to be seen.
    for (const FollowSimulation::Sample& sample : walking + standing) {
        QVERIFY(sample.visible);
        QCOMPARE_GT(sample.distance, 4.5);
        QCOMPARE_GE(sample.command.forwardSpeed, -kParameters.maxBackwardSpeed);
        QCOMPARE_LE(sample.command.forwardSpeed, 0.2);  // No swinging back
    }
    QCOMPARE_LT(std::abs(walking.last().command.forwardSpeed + walkingSpeed), 0.55);
    // Faster, then slower. With a longer delay the vehicle gets too fast once before it has the speed of the person.
    QCOMPARE_LE(countReversals(walking + standing), latencyMs > 300 ? 3 : 1);
    QCOMPARE_LT(std::abs(standing.last().command.forwardSpeed), 0.05);
    QCOMPARE_LT(range(standing.last(50), [](const auto& sample) { return sample.distance; }), 0.2);
}

void FollowControlLawTest::_testClosedLoopTurningPerson_data()
{
    addDelayColumns();
    for (const auto& [name, latencyMs, frameIntervalMs] : kDelays) {
        QTest::newRow(name) << latencyMs << frameIntervalMs;
    }
}

void FollowControlLawTest::_testClosedLoopTurningPerson()
{
    QFETCH(int, latencyMs);
    QFETCH(int, frameIntervalMs);

    // Walks in a circle with 1 m/s.
    constexpr double startDistance = 10.0;
    constexpr double radius = 4.0;
    constexpr double lapTime = 2.0 * M_PI * radius;
    const auto path = [](double seconds) -> FollowSimulation::Point {
        const double angle = std::max(seconds - 3.0, 0.0) / radius;
        return {startDistance + radius * std::sin(angle), radius * (1.0 - std::cos(angle))};
    };
    FollowSimulation simulation({.path = path, .latencyMs = latencyMs, .frameIntervalMs = frameIntervalMs});
    (void) simulation.run(2.0 * lapTime);
    constexpr int laps = 3;
    const QList<FollowSimulation::Sample> samples = simulation.run(laps * lapTime);

    for (const FollowSimulation::Sample& sample : samples) {
        QVERIFY(sample.visible);
        QCOMPARE_LT(std::abs(sample.angleDeg), 15.0);
        QCOMPARE_GT(sample.distance, 0.6 * startDistance);
        QCOMPARE_LT(sample.distance, 1.5 * startDistance);
    }
    // The person comes nearer and goes away once per lap. More changes of the speed would be swinging.
    QCOMPARE_LE(countReversals(samples), 2 * laps + 1);
    QCOMPARE_GE(countReversals(samples), 2 * laps - 1);
}

UT_REGISTER_TEST_LIGHTWEIGHT(FollowControlLawTest, TestLabel::Unit, TestLabel::Utilities)
