#include "ObjectTrackerTest.h"

#include <QtTest/QTest>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>

#include "ObjectTracker.h"

namespace {

constexpr int kPerson = 0;
constexpr int kCar = 1;
constexpr int kTruck = 2;

/// Unequal times between two frames, between 6 and 10 frames per second.
constexpr int kIrregularIntervals[] = {100, 160, 120, 100, 165, 140, 105};

Detection detection(int classId, double centerX, double centerY = 0.5, float confidence = 0.8f, double width = 0.1,
                    double height = 0.1)
{
    return {classId, confidence, QRectF(centerX - width / 2, centerY - height / 2, width, height)};
}

QList<int> ids(const QList<TrackedObject>& objects)
{
    QList<int> result;
    for (const TrackedObject& object : objects) {
        result.append(object.id);
    }
    return result;
}

/// Feeds a tracker with frames and keeps the time.
class Video
{
public:
    const QList<TrackedObject>& show(const QList<Detection>& detections)
    {
        return show(detections, kIrregularIntervals[_frameCount % std::size(kIrregularIntervals)]);
    }

    const QList<TrackedObject>& show(const QList<Detection>& detections, int intervalMs)
    {
        _time += intervalMs;
        ++_frameCount;
        objects = tracker.update(detections, _time);
        return objects;
    }

    double seconds() const { return static_cast<double>(_time) / 1000.0; }

    qint64 time() const { return _time; }

    /// Null if there is no such object.
    const TrackedObject* find(int id) const
    {
        const auto object = std::find_if(objects.cbegin(), objects.cend(),
                                         [id](const TrackedObject& candidate) { return candidate.id == id; });
        return object != objects.cend() ? &*object : nullptr;
    }

    ObjectTracker tracker;
    QList<TrackedObject> objects;

private:
    qint64 _time = 0;
    size_t _frameCount = 0;
};

}  // namespace

void ObjectTrackerTest::_testNumbers()
{
    Video video;
    for (int i = 0; i < 10; ++i) {
        // The order of the detections follows their confidence and may change at any time.
        QList<Detection> detections = {detection(kCar, 0.2), detection(kPerson, 0.8)};
        if (i % 2 == 1) {
            detections.swapItemsAt(0, 1);
        }
        (void) video.show(detections);
        if (i < kConfirmationHits - 1) {
            QVERIFY(video.objects.isEmpty());
        }
    }
    QCOMPARE(ids(video.objects), QList({1, 2}));
    QCOMPARE(video.objects[0].classId, kCar);
    QCOMPARE(video.objects[0].rect, detection(kCar, 0.2).rect);
    QCOMPARE(video.objects[1].classId, kPerson);

    // A third object continues the common count.
    for (int i = 0; i < 5; ++i) {
        (void) video.show({detection(kCar, 0.5), detection(kCar, 0.2), detection(kPerson, 0.8)});
    }
    QCOMPARE(ids(video.objects), QList({1, 2, 3}));
    QCOMPARE(video.objects[2].classId, kCar);
}

void ObjectTrackerTest::_testFalseDetections()
{
    Video video;
    for (int i = 0; i < 40; ++i) {
        QList<Detection> detections = {detection(kCar, 0.2)};
        if (i % 4 == 0) {
            detections.append(detection(kPerson, 0.8, 0.5, 0.95f));
        }
        (void) video.show(detections);
        QVERIFY(video.objects.size() <= 1);
    }
    QCOMPARE(ids(video.objects), QList({1}));

    // False detections do not leave gaps in the numbers.
    for (int i = 0; i < 5; ++i) {
        (void) video.show({detection(kCar, 0.2), detection(kPerson, 0.6)});
    }
    QCOMPARE(ids(video.objects), QList({1, 2}));
}

void ObjectTrackerTest::_testConfirmationDelay_data()
{
    QTest::addColumn<int>("intervalMs");
    QTest::addColumn<int>("expectedFrames");
    QTest::newRow("10-fps") << 100 << 3;
    QTest::newRow("6-fps") << 167 << 3;
    QTest::newRow("4-fps") << 250 << 2;
    QTest::newRow("3-fps") << 333 << 2;
    QTest::newRow("2-fps") << 500 << 2;
    QTest::newRow("1-fps") << 1000 << 2;
}

void ObjectTrackerTest::_testConfirmationDelay()
{
    QFETCH(int, intervalMs);
    QFETCH(int, expectedFrames);

    Video video;
    (void) video.show({}, intervalMs);
    int frameCount = 0;
    while (video.objects.isEmpty() && frameCount < 10) {
        (void) video.show({detection(kCar, 0.3 + 0.01 * frameCount)}, intervalMs);
        ++frameCount;
    }
    QCOMPARE(frameCount, expectedFrames);
    // Time since the first detection: at most half a second, or one frame if frames are even slower.
    QCOMPARE_LE((frameCount - 1) * intervalMs, std::max(500, intervalMs));
}

void ObjectTrackerTest::_testFrameRateDrop()
{
    // The computer gets busy after 3 seconds and recovers after 13 seconds.
    Video video;
    qint64 personFirstSeen = -1;
    qint64 personConfirmed = -1;
    while (video.seconds() < 16.0) {
        const bool busy = video.seconds() >= 3.0 && video.seconds() < 13.0;
        const int interval = busy ? (video.time() % 2 == 0 ? 500 : 335) : 100;
        const double nextTime = video.seconds() + interval / 1000.0;
        QList<Detection> detections = {detection(kCar, 0.1 + 0.05 * nextTime)};
        if (nextTime > 8.0) {
            detections.append(detection(kPerson, 0.3, 0.9));
        }
        (void) video.show(detections, interval);
        if (detections.size() == 2 && personFirstSeen < 0) {
            personFirstSeen = video.time();
        }
        if (video.objects.size() == 2 && personConfirmed < 0) {
            personConfirmed = video.time();
        }
        if (video.seconds() > 0.5) {
            QVERIFY(video.find(1));
            QCOMPARE(video.find(1)->classId, kCar);
            QVERIFY(!video.find(1)->lost);
        }
    }
    QCOMPARE(ids(video.objects), QList({1, 2}));
    QVERIFY(personFirstSeen > 0 && personConfirmed > personFirstSeen);
    QCOMPARE_LE(personConfirmed - personFirstSeen, 500);
}

void ObjectTrackerTest::_testCrossingObjects_data()
{
    QTest::addColumn<int>("secondClass");
    QTest::addColumn<double>("distanceY");
    QTest::addColumn<double>("speed");

    QTest::newRow("same-class") << kCar << 0.0 << 0.15;
    QTest::newRow("same-class-slow") << kCar << 0.0 << 0.08;
    QTest::newRow("same-class-fast") << kCar << 0.0 << 0.4;
    QTest::newRow("same-class-offset") << kCar << 0.04 << 0.15;
    QTest::newRow("different-class") << kPerson << 0.0 << 0.15;
}

void ObjectTrackerTest::_testCrossingObjects()
{
    QFETCH(int, secondClass);
    QFETCH(double, distanceY);
    QFETCH(double, speed);

    Video video;
    size_t frame = 0;
    double time = 0.0;
    const double meetingTime = 0.35 / speed;
    while (time < 2 * meetingTime) {
        const int interval = kIrregularIntervals[frame++ % std::size(kIrregularIntervals)];
        time += interval / 1000.0;
        const double left = 0.15 + speed * time;
        const double right = 0.85 - speed * time;
        QList<Detection> detections = {detection(kCar, left)};
        // The second object is behind the first one while they overlap.
        if (std::abs(left - right) > 0.04 || distanceY > 0.03) {
            detections.append(detection(secondClass, right, 0.5 + distanceY, 0.7f));
        }
        (void) video.show(detections, interval);
        if (video.objects.size() == 2 && detections.size() == 2) {
            QCOMPARE(video.find(1)->rect, detections[0].rect);
            QCOMPARE(video.find(2)->rect, detections[1].rect);
        }
    }
    QCOMPARE(ids(video.objects), QList({1, 2}));
    QVERIFY(video.find(1)->rect.x() > 0.7);
    QVERIFY(video.find(2)->rect.x() < 0.2);
    QCOMPARE(video.find(2)->classId, secondClass);
}

void ObjectTrackerTest::_testPartlyHiddenObject_data()
{
    QTest::addColumn<double>("speed");
    QTest::newRow("slow") << 0.08;
    QTest::newRow("medium") << 0.12;
    QTest::newRow("fast") << 0.2;
}

void ObjectTrackerTest::_testPartlyHiddenObject()
{
    QFETCH(double, speed);
    constexpr double kWidth = 0.1;
    constexpr double kHeight = 0.5;

    // Two people cross. The box of the hidden one only covers its visible part, as real detectors report it.
    Video video;
    for (double time = 0.1; time < 0.6 / speed; time += 0.1) {
        const double front = 0.8 - speed * time;
        const double back = 0.2 + speed * time;
        QList<Detection> detections = {detection(kPerson, front, 0.52, 0.85f, kWidth, kHeight)};
        double left = back - kWidth / 2;
        double right = back + kWidth / 2;
        if (back <= front) {
            right = std::min(right, front - kWidth / 2);
        } else {
            left = std::max(left, front + kWidth / 2);
        }
        if (right - left > 0.03) {
            detections.append(detection(kPerson, (left + right) / 2, 0.48, 0.8f, right - left, kHeight));
        }
        (void) video.show(detections, 100);
    }
    QCOMPARE(ids(video.objects), QList({1, 2}));
    QVERIFY(video.find(1)->rect.center().x() < 0.3);
    QVERIFY(video.find(2)->rect.center().x() > 0.7);
}

void ObjectTrackerTest::_testShortLoss_data()
{
    QTest::addColumn<double>("speed");
    QTest::addColumn<int>("missingMs");
    for (const int missingMs : {300, 1000, 2000, 2800}) {
        QTest::addRow("standing-%d-ms", missingMs) << 0.0 << missingMs;
        QTest::addRow("moving-%d-ms", missingMs) << 0.1 << missingMs;
    }
}

void ObjectTrackerTest::_testShortLoss()
{
    QFETCH(double, speed);
    QFETCH(int, missingMs);

    Video video;
    const auto car = [&](double time) { return detection(kCar, 0.2 + speed * time); };
    while (video.seconds() < 1.5) {
        (void) video.show({car(video.seconds() + 0.1)}, 100);
    }
    QCOMPARE(ids(video.objects), QList({1}));

    const qint64 lastSeen = video.time();
    while (video.time() - lastSeen < missingMs - 100) {
        (void) video.show({}, 100);
        // The object stays in the list, and changes to lost only once.
        QCOMPARE(ids(video.objects), QList({1}));
        QCOMPARE(video.objects.first().lost, video.time() - lastSeen > kCoastingTimeMs);
    }
    for (int i = 0; i < 5; ++i) {
        (void) video.show({car(video.seconds() + 0.1)}, 100);
        QCOMPARE(ids(video.objects), QList({1}));
        QVERIFY(!video.objects.first().lost);
    }
}

void ObjectTrackerTest::_testLongLoss()
{
    Video video;
    for (int i = 0; i < 10; ++i) {
        (void) video.show({detection(kCar, 0.3)}, 100);
    }
    const qint64 lastSeen = video.time();
    while (!video.objects.isEmpty() && video.time() - lastSeen < 10000) {
        (void) video.show({}, 100);
    }
    QCOMPARE(video.time() - lastSeen, kLostTimeoutMs + 100);

    for (int i = 0; i < 5; ++i) {
        (void) video.show({detection(kCar, 0.3)}, 100);
    }
    QCOMPARE(ids(video.objects), QList({2}));

    // The same if there are no frames at all.
    (void) video.show({detection(kCar, 0.3)}, kLostTimeoutMs + 1);
    QVERIFY(video.objects.isEmpty());
}

void ObjectTrackerTest::_testLostObjectIsNotReplaced()
{
    Video video;
    for (int i = 0; i < 10; ++i) {
        (void) video.show({detection(kCar, 0.3), detection(kCar, 0.45)}, 100);
    }
    QCOMPARE(ids(video.objects), QList({1, 2}));

    // Car 1 disappears. Neither its neighbor, a new car elsewhere, nor a person at the same place may get its number.
    const Detection person = detection(kPerson, 0.3, 0.5, 0.8f, 0.04, 0.12);
    for (int i = 0; i < 20; ++i) {
        (void) video.show({detection(kCar, 0.45), detection(kCar, 0.8), person}, 100);
        QVERIFY(video.find(1));
        QCOMPARE(video.find(1)->lost, (i + 1) * 100 > kCoastingTimeMs);
        QCOMPARE(video.find(2)->rect, detection(kCar, 0.45).rect);
    }
    QCOMPARE(ids(video.objects), QList({1, 2, 3, 4}));
}

void ObjectTrackerTest::_testFastMovement_data()
{
    QTest::addColumn<double>("widthsPerFrame");
    QTest::newRow("overlapping") << 0.7;
    QTest::newRow("touching") << 1.0;
    QTest::newRow("separate") << 1.4;
}

void ObjectTrackerTest::_testFastMovement()
{
    QFETCH(double, widthsPerFrame);
    constexpr double kWidth = 0.05;

    Video video;
    int frameCount = 0;
    for (double x = 0.05; x < 0.95; x += widthsPerFrame * kWidth) {
        (void) video.show({detection(kCar, x, 0.5, 0.8f, kWidth, kWidth)}, 125);
        ++frameCount;
        QCOMPARE(ids(video.objects), frameCount < kConfirmationHits ? QList<int>() : QList({1}));
    }
    QCOMPARE_GT(frameCount, 10);
}

void ObjectTrackerTest::_testSuddenTurn()
{
    // Moves by more than its own width between two frames, and turns back without slowing down.
    constexpr double kWidth = 0.04;
    Video video;
    double x = 0.1;
    double step = 1.2 * kWidth;
    for (int i = 0; i < 60; ++i) {
        if (x + step > 0.9 || x + step < 0.1) {
            step = -step;
        }
        x += step;
        (void) video.show({detection(kPerson, x, 0.5, 0.8f, kWidth, 0.2)}, 100);
    }
    QCOMPARE(ids(video.objects), QList({1}));
}

void ObjectTrackerTest::_testSmoothTurn_data()
{
    QTest::addColumn<int>("intervalMs");
    QTest::addColumn<double>("amplitude");
    QTest::addColumn<double>("noise");
    QTest::newRow("10-fps") << 100 << 0.3 << 0.05;
    QTest::newRow("20-fps") << 50 << 0.38 << 0.1;
}

void ObjectTrackerTest::_testSmoothTurn()
{
    QFETCH(int, intervalMs);
    QFETCH(double, amplitude);
    QFETCH(double, noise);  // Detected boxes are never exact.

    // The camera swings quickly while small people stand next to each other. If the predicted speed changes too slowly,
    // the prediction overshoots at every turn and the neighbors take each other's number.
    struct Person
    {
        double offset;
        double width;
    };

    constexpr Person kPeople[] = {{-0.06, 0.038}, {-0.02, 0.031}, {0.09, 0.028}};
    constexpr double kSwingSeconds = 4.0;

    Video video;
    while (video.seconds() < 6 * kSwingSeconds) {
        const double time = video.seconds() + intervalMs / 1000.0;
        const double shift = 0.5 - amplitude * std::cos(2.0 * std::numbers::pi * time / kSwingSeconds);
        QList<Detection> detections;
        for (const Person& person : kPeople) {
            const double phase = 100.0 * person.offset;
            const double width = person.width * (1.0 + noise * std::sin(37.0 * time + phase));
            const double error = 0.3 * noise * person.width * std::sin(53.0 * time + phase);
            detections.append(detection(kPerson, shift + person.offset + error, 0.5, 0.8f, width, 0.2));
        }
        (void) video.show(detections, intervalMs);
        if (video.objects.isEmpty()) {
            continue;  // Not confirmed yet
        }
        QCOMPARE(ids(video.objects), QList({1, 2, 3}));
        for (qsizetype i = 0; i < detections.size(); ++i) {
            QCOMPARE(video.objects[i].rect, detections[i].rect);
        }
    }
    QCOMPARE(video.objects.size(), 3);
}

void ObjectTrackerTest::_testMovingCamera()
{
    // The whole picture swings from side to side while four people stand next to each other.
    Video video;
    for (int i = 0; i < 60; ++i) {
        const double shift = 0.15 * std::sin(1.5 * video.seconds());
        QList<Detection> people;
        for (int person = 0; person < 4; ++person) {
            people.append(detection(kPerson, 0.25 + 0.16 * person + shift, 0.5, 0.8f, 0.08, 0.3));
        }
        (void) video.show(people);
        if (video.objects.isEmpty()) {
            continue;
        }
        QCOMPARE(ids(video.objects), QList({1, 2, 3, 4}));
        for (int person = 0; person < 4; ++person) {
            QCOMPARE(video.objects[person].rect, people[person].rect);
        }
    }
    QCOMPARE(video.objects.size(), 4);
}

void ObjectTrackerTest::_testUncertainDetections()
{
    Video video;
    for (int i = 0; i < 20; ++i) {
        (void) video.show({detection(kCar, 0.3, 0.5, 0.35f)});
        QVERIFY(video.objects.isEmpty());  // Never the start of an object
    }
    for (int i = 0; i < 5; ++i) {
        (void) video.show({detection(kCar, 0.3)});
    }
    for (int i = 0; i < 20; ++i) {
        (void) video.show({detection(kCar, 0.3 + 0.005 * i, 0.5, 0.2f)});
        QCOMPARE(ids(video.objects), QList({1}));
        QVERIFY(!video.objects.first().lost);
    }
    for (int i = 0; i < 10; ++i) {
        (void) video.show({detection(kCar, 0.4, 0.5, kLowConfidence - 0.01f)});
    }
    QVERIFY(video.objects.first().lost);
}

void ObjectTrackerTest::_testClassChange()
{
    Video video;
    for (int i = 0; i < 30; ++i) {
        const double x = 0.2 + 0.01 * i;
        // Sometimes the model is wrong, and sometimes it reports both classes.
        QList<Detection> detections = {detection(i % 4 == 3 ? kTruck : kCar, x)};
        if (i % 5 == 0) {
            detections.append(detection(i % 4 == 3 ? kCar : kTruck, x + 0.002, 0.5, 0.5f));
        }
        (void) video.show(detections);
        if (!video.objects.isEmpty()) {
            QCOMPARE(ids(video.objects), QList({1}));
            QCOMPARE(video.objects.first().classId, kCar);
        }
    }
    QCOMPARE(video.objects.size(), 1);

    // A lasting change is accepted.
    for (int i = 0; i < 40; ++i) {
        (void) video.show({detection(kTruck, 0.5)});
    }
    QCOMPARE(ids(video.objects), QList({1}));
    QCOMPARE(video.objects.first().classId, kTruck);
}

void ObjectTrackerTest::_testDuplicateIsDiscarded()
{
    Video video;
    for (int i = 0; i < 5; ++i) {
        (void) video.show({detection(kCar, 0.3)}, 100);
    }
    // The car jumps and is seen as a truck for two frames. Then both classes are reported for the same object.
    for (int i = 0; i < 2; ++i) {
        (void) video.show({detection(kTruck, 0.36)}, 100);
    }
    for (int i = 0; i < 10; ++i) {
        (void) video.show({detection(kCar, 0.36), detection(kTruck, 0.362, 0.5, 0.6f)}, 100);
        QCOMPARE(ids(video.objects), QList({1}));
        QCOMPARE(video.objects.first().classId, kCar);
    }
}

void ObjectTrackerTest::_testConfidenceIsSmoothed()
{
    Video video;
    float previous = 0.0f;
    for (int i = 0; i < 30; ++i) {
        (void) video.show({detection(kCar, 0.3, 0.5, i % 2 == 0 ? 0.9f : 0.7f)});
        if (i > 10) {
            const float confidence = video.objects.first().confidence;
            QCOMPARE_LT(std::abs(confidence - 0.8f), 0.05f);
            QCOMPARE_LT(std::abs(confidence - previous), 0.05f);
        }
        previous = video.objects.isEmpty() ? 0.0f : video.objects.first().confidence;
    }
}

void ObjectTrackerTest::_testNumbersAreNeverReused()
{
    Video video;
    for (int session = 1; session <= 3; ++session) {
        for (int i = 0; i < 5; ++i) {
            (void) video.show({detection(kCar, 0.3)});
        }
        QCOMPARE(ids(video.objects), QList({session}));
        video.tracker.reset();
    }
}

UT_REGISTER_TEST_LIGHTWEIGHT(ObjectTrackerTest, TestLabel::Unit, TestLabel::Utilities)
