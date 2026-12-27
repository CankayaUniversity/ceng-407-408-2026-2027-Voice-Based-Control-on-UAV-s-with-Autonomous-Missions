#include "FollowRequestTest.h"

#include <QtTest/QTest>
#include <functional>
#include <memory>

#include "DetectionListModel.h"
#include "FollowRequest.h"
#include "FollowVehicleInterface.h"
#include "ObjectSelection.h"
#include "TargetFollower.h"

using Mode = FollowVehicleStatus::Mode;
using State = FollowRequest::State;

namespace {

constexpr int kVehicleId = 7;
const QStringList kLabels = {QStringLiteral("person"), QStringLiteral("car")};

/// Changes its mode at once.
class SimpleVehicle : public FollowVehicleInterface
{
public:
    SimpleVehicle()
    {
        reported.id = kVehicleId;
        reported.connected = true;
        reported.active = true;
        reported.supported = true;
        reported.flying = true;
        reported.mode = Mode::Hold;
        reported.heartbeatAgeMs = 0;
        reported.altitude = 5.0;
        reported.position = QGeoCoordinate(47.0, 8.0);
        reported.connectionLossAction = 5;
    }

    FollowVehicleStatus status() const override { return reported; }

    void lock() override {}

    void release() override {}

    void sendVelocity(double, double, double) override {}

    void requestOffboard() override
    {
        if (acceptsOffboard) {
            reported.mode = Mode::Offboard;
        }
    }

    void requestHold() override { reported.mode = Mode::Hold; }

    FollowVehicleStatus reported;
    bool acceptsOffboard = true;
};

TrackedObject object(int id, int classId = 0, bool lost = false)
{
    return {id, classId, 0.9f, QRectF(0.1 * (id % 8), 0.4, 0.1, 0.2), lost};
}

/// Runs a request with simulated time, video and vehicle.
class Fixture
{
public:
    Fixture()
    {
        follower = std::make_unique<TargetFollower>(&vehicle, &selection, nullptr, [this]() { return time; });
        follower->setDetectionRunning(true);
    }

    void request(int objectId = 0, int vehicleId = kVehicleId)
    {
        show();
        _request = std::make_unique<FollowRequest>(
            &detections, &selection, follower.get(),
            FollowRequest::Target{.label = QStringLiteral("person"), .objectId = objectId, .vehicleId = vehicleId},
            nullptr, [this]() { return time; });
    }

    void run(int milliseconds)
    {
        for (const qint64 end = time + milliseconds; time < end;) {
            time += 50;
            show();
            follower->update();
            _request->update();
        }
    }

    FollowRequest& get() const { return *_request; }

    qint64 time = 1000;
    SimpleVehicle vehicle;
    DetectionListModel detections;
    ObjectSelection selection;
    std::unique_ptr<TargetFollower> follower;
    QList<TrackedObject> objects;

private:
    void show()
    {
        detections.setObjects(objects, kLabels);
        selection.setObjects(objects, kLabels);
    }

    std::unique_ptr<FollowRequest> _request;
};

using Change = std::function<void(Fixture&)>;

}  // namespace

Q_DECLARE_METATYPE(Change)

void FollowRequestTest::_testOnlyObject()
{
    Fixture fixture;
    fixture.objects = {object(2), object(3, 1)};
    fixture.request();
    QCOMPARE(fixture.get().state(), State::Waiting);
    fixture.run(500);
    QCOMPARE(fixture.selection.objectId(), 0);
    fixture.run(700);
    QCOMPARE(fixture.get().state(), State::Starting);
    QCOMPARE(fixture.selection.objectId(), 2);
    fixture.run(2000);
    QCOMPARE(fixture.get().state(), State::Following);
    QCOMPARE(fixture.follower->state(), TargetFollower::State::Following);

    // The request is not needed any more.
    fixture.get().cancel();
    QCOMPARE(fixture.follower->state(), TargetFollower::State::Following);
}

void FollowRequestTest::_testNumber()
{
    Fixture fixture;
    fixture.objects = {object(2), object(3), object(4)};
    fixture.request(3);
    QCOMPARE(fixture.selection.objectId(), 3);
    fixture.run(2000);
    QCOMPARE(fixture.get().state(), State::Following);
    QCOMPARE(fixture.selection.objectId(), 3);
}

void FollowRequestTest::_testObjectAppearsLate()
{
    for (const int number : {0, 2}) {
        Fixture fixture;
        fixture.request(number);
        fixture.run(6000);
        QCOMPARE(fixture.get().state(), State::Waiting);
        fixture.objects = {object(2)};
        fixture.run(3500);
        QCOMPARE(fixture.get().state(), State::Following);
        QCOMPARE(fixture.selection.objectId(), 2);
    }
}

void FollowRequestTest::_testSeveralObjects()
{
    Fixture fixture;
    fixture.objects = {object(2), object(5), object(6, 1)};
    fixture.request();
    QCOMPARE(fixture.get().state(), State::Failed);
    QVERIFY(fixture.get().errorText().contains(QStringLiteral("(#2, #5)")));
    QVERIFY(fixture.get().errorText().contains(QStringLiteral("Say the number")));
    fixture.run(3000);
    QCOMPARE(fixture.selection.objectId(), 0);
    QVERIFY(!fixture.follower->active());
}

void FollowRequestTest::_testSecondObjectAppearsWhileWaiting()
{
    Fixture fixture;
    fixture.objects = {object(2)};
    fixture.request();
    fixture.run(600);
    fixture.objects = {object(2), object(3)};
    fixture.run(100);
    QCOMPARE(fixture.get().state(), State::Failed);
    QCOMPARE(fixture.selection.objectId(), 0);
}

void FollowRequestTest::_testLostObjectIsNotIgnored()
{
    // The lost person could be the one that the operator means.
    Fixture fixture;
    fixture.objects = {object(2, 0, true), object(3)};
    fixture.request();
    fixture.run(2500);
    QCOMPARE(fixture.get().state(), State::Waiting);
    QCOMPARE(fixture.selection.objectId(), 0);
    fixture.objects = {object(3)};
    fixture.run(3000);
    QCOMPARE(fixture.get().state(), State::Following);
    QCOMPARE(fixture.selection.objectId(), 3);
}

void FollowRequestTest::_testSelectedObjectStaysSelected()
{
    Fixture fixture;
    fixture.objects = {object(2)};
    fixture.selection.setObjects(fixture.objects, kLabels);
    fixture.selection.toggle(2);
    fixture.request();
    fixture.run(3000);
    QCOMPARE(fixture.get().state(), State::Following);
    QCOMPARE(fixture.selection.objectId(), 2);
}

void FollowRequestTest::_testReplacesSelection()
{
    Fixture fixture;
    fixture.objects = {object(2), object(3, 1)};
    fixture.selection.setObjects(fixture.objects, kLabels);
    fixture.selection.toggle(3);
    fixture.request();
    fixture.run(3000);
    QCOMPARE(fixture.get().state(), State::Following);
    QCOMPARE(fixture.selection.objectId(), 2);
}

void FollowRequestTest::_testWaitsForVehicle()
{
    // PX4 changes from Takeoff to Hold mode shortly after the altitude is reached.
    Fixture fixture;
    fixture.vehicle.reported.mode = Mode::Other;
    fixture.objects = {object(2)};
    fixture.request();
    fixture.run(4000);
    QCOMPARE(fixture.get().state(), State::Waiting);
    fixture.vehicle.reported.mode = Mode::Hold;
    fixture.run(2000);
    QCOMPARE(fixture.get().state(), State::Following);
}

void FollowRequestTest::_testFailure_data()
{
    QTest::addColumn<Change>("change");
    QTest::addColumn<int>("objectId");
    QTest::addColumn<int>("vehicleId");
    QTest::addColumn<QString>("error");

    const auto row = [](const char* name, const QString& error, Change change, int objectId = 0,
                        int vehicleId = kVehicleId) {
        QTest::newRow(name) << std::move(change) << objectId << vehicleId << error;
    };
    row("nothing", QStringLiteral("No person is visible"), [](Fixture& f) { f.objects = {}; });
    row("other-class", QStringLiteral("No person is visible"), [](Fixture& f) { f.objects = {object(2, 1)}; });
    row("lost", QStringLiteral("No person is visible"), [](Fixture& f) { f.objects = {object(2, 0, true)}; });
    row("unknown-number", QStringLiteral("person #9 is not visible"), [](Fixture&) {}, 9);
    row(
        "lost-number", QStringLiteral("person #2 is not visible"),
        [](Fixture& f) { f.objects = {object(2, 0, true), object(3)}; }, 2);
    row(
        "wrong-class", QStringLiteral("Object #3 is not a person, but a car"),
        [](Fixture& f) { f.objects = {object(2), object(3, 1)}; }, 3);
    row("mode", QStringLiteral("Switch to Hold or Position mode"),
        [](Fixture& f) { f.vehicle.reported.mode = Mode::Other; });
    row("battery", QStringLiteral("The battery is low"), [](Fixture& f) { f.vehicle.reported.batteryLow = true; });
    row("other-voice-command", QStringLiteral("A voice command is running"),
        [](Fixture& f) { f.vehicle.reported.voiceCommandRunning = true; });
    row("detection-off", QStringLiteral("Object detection is off"),
        [](Fixture& f) { f.follower->setDetectionRunning(false); });
    row("other-vehicle", QStringLiteral("The active vehicle has changed"), [](Fixture&) {}, 0, kVehicleId + 1);
    row("active", QStringLiteral("Tracking is already active. Say \"stop tracking\" first."), [](Fixture& f) {
        f.selection.setObjects(f.objects, kLabels);
        f.selection.toggle(2);
        QVERIFY(f.follower->start(2, kVehicleId));
    });
}

void FollowRequestTest::_testFailure()
{
    QFETCH(Change, change);
    QFETCH(int, objectId);
    QFETCH(int, vehicleId);
    QFETCH(QString, error);

    Fixture fixture;
    fixture.objects = {object(2)};
    change(fixture);
    const bool active = fixture.follower->active();
    fixture.request(objectId, vehicleId);
    fixture.run(FollowRequest::kTimeoutMs);
    QCOMPARE(fixture.get().state(), State::Failed);
    QCOMPARE(fixture.get().errorText(), error);
    QCOMPARE(fixture.follower->active(), active);
}

void FollowRequestTest::_testOffboardRefused()
{
    Fixture fixture;
    fixture.vehicle.acceptsOffboard = false;
    fixture.objects = {object(2)};
    fixture.request(2);
    fixture.run(FollowRequest::kTimeoutMs + 5000);
    QCOMPARE(fixture.get().state(), State::Failed);
    QCOMPARE(fixture.get().errorText(), QStringLiteral("Tracking ended: the vehicle did not accept Offboard mode"));
}

void FollowRequestTest::_testCancel_data()
{
    QTest::addColumn<int>("time");
    QTest::newRow("waiting") << 500;
    QTest::newRow("starting") << 1500;
}

void FollowRequestTest::_testCancel()
{
    QFETCH(int, time);

    Fixture fixture;
    fixture.objects = {object(2)};
    fixture.request();
    fixture.run(time);
    QCOMPARE(fixture.follower->active(), time > FollowRequest::kOnlyObjectMs);
    fixture.get().cancel();
    fixture.run(10000);
    QCOMPARE(fixture.get().state(), State::Failed);
    QVERIFY(!fixture.follower->active());
    QCOMPARE(fixture.vehicle.reported.mode, Mode::Hold);
}

void FollowRequestTest::_testSelectionChangedByOperator()
{
    for (const int newId : {0, 3}) {
        Fixture fixture;
        fixture.vehicle.reported.mode = Mode::Other;  // Keeps the request waiting
        fixture.objects = {object(2), object(3, 1)};
        fixture.request();
        fixture.run(1500);
        QCOMPARE(fixture.selection.objectId(), 2);
        fixture.selection.toggle(newId == 0 ? 2 : newId);
        fixture.vehicle.reported.mode = Mode::Hold;
        fixture.run(100);
        QCOMPARE(fixture.get().state(), State::Failed);
        QCOMPARE(fixture.get().errorText(), QStringLiteral("The selection has changed"));
        QCOMPARE(fixture.selection.objectId(), newId);
        QVERIFY(!fixture.follower->active());
    }
}

UT_REGISTER_TEST(FollowRequestTest, TestLabel::Unit, TestLabel::Utilities)
