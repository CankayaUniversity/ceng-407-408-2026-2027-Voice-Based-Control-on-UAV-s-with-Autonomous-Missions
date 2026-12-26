#include "TargetFollowerTest.h"

#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <algorithm>
#include <array>
#include <functional>
#include <limits>

#include "FollowVehicleInterface.h"
#include "ObjectSelection.h"
#include "TargetFollower.h"

using EndReason = TargetFollower::EndReason;
using Mode = FollowVehicleStatus::Mode;
using State = TargetFollower::State;

namespace {

constexpr int kVehicleId = 7;
constexpr int kTargetId = 3;
constexpr int kOtherId = 4;
const QStringList kLabels = {QStringLiteral("person"), QStringLiteral("airplane")};
const QRectF kStartBox(0.45, 0.4, 0.1, 0.2);
const QRectF kFarBoxOnTheRight(0.7, 0.45, 0.05, 0.1);
const QRectF kNearBox(0.4, 0.25, 0.2, 0.5);

/// Behaves like PX4: executes mode requests at once, but reports its mode only once per second.
class SimulatedVehicle : public FollowVehicleInterface
{
public:
    struct Command
    {
        enum class Type
        {
            Velocity,
            Offboard,
            Hold,
        };

        Type type = Type::Velocity;
        qint64 time = 0;
        double forward = 0.0;
        double down = 0.0;
        double yawRate = 0.0;

        bool isMovement() const { return forward != 0.0 || down != 0.0 || yawRate != 0.0; }
    };

    SimulatedVehicle()
    {
        reported.id = kVehicleId;
        reported.connected = true;
        reported.active = true;
        reported.supported = true;
        reported.flying = true;
        reported.mode = Mode::Hold;
        reported.altitude = 5.0;
        reported.position = QGeoCoordinate(47.0, 8.0);
        reported.connectionLossAction = 5;
    }

    FollowVehicleStatus status() const override
    {
        FollowVehicleStatus status = reported;
        status.heartbeatAgeMs = time - heartbeatTime;
        return status;
    }

    void lock() override { locked = true; }

    void release() override { locked = false; }

    void sendVelocity(double forward, double down, double yawRate) override
    {
        commands.append({Command::Type::Velocity, time, forward, down, yawRate});
    }

    void requestOffboard() override
    {
        commands.append({Command::Type::Offboard, time});
        if (acceptsOffboard) {
            mode = Mode::Offboard;
        }
    }

    void requestHold() override
    {
        commands.append({Command::Type::Hold, time});
        if (ignoredHoldRequests > 0) {
            --ignoredHoldRequests;
        } else {
            mode = Mode::Hold;
        }
    }

    void advance(qint64 newTime)
    {
        time = newTime;
        if (reported.connected && time - heartbeatTime >= heartbeatIntervalMs) {
            heartbeatTime = time;
            reported.mode = mode;
        }
    }

    qsizetype count(Command::Type type) const
    {
        return std::count_if(commands.cbegin(), commands.cend(),
                             [type](const Command& command) { return command.type == type; });
    }

    FollowVehicleStatus reported;  ///< Everything but the mode can be changed directly
    Mode mode = Mode::Hold;
    QList<Command> commands;
    qint64 time = 0;
    qint64 heartbeatTime = 0;
    qint64 heartbeatIntervalMs = 1000;
    int ignoredHoldRequests = 0;
    bool acceptsOffboard = true;
    bool locked = false;
};

using Command = SimulatedVehicle::Command;

/// Runs the follower with simulated time, video and vehicle.
class Flight
{
public:
    Flight()
    {
        follower = std::make_unique<TargetFollower>(&vehicle, &selection, nullptr, [this]() { return vehicle.time; });
        follower->setDetectionRunning(true);
        showBox();
        selection.toggle(kTargetId);
        run(200);
    }

    void run(int milliseconds)
    {
        for (const qint64 end = vehicle.time + milliseconds; vehicle.time < end;) {
            vehicle.advance(vehicle.time + 10);
            if (videoRunning && vehicle.time % 50 == 0) {
                showBox();
            }
            if (follower && vehicle.time % kFollowUpdateIntervalMs == 0) {
                follower->update();
            }
        }
    }

    /// Runs until the state is reached. Returns false after ten seconds.
    bool runUntil(State state)
    {
        for (int i = 0; i < 1000 && follower->state() != state; ++i) {
            run(10);
        }
        return follower->state() == state;
    }

    void showBox()
    {
        QList<TrackedObject> objects;
        if (targetKnown) {
            objects.append({kTargetId, classId, 0.9f, box, targetLost});
        }
        objects.append({kOtherId, 0, 0.9f, QRectF(0.1, 0.4, 0.1, 0.2), false});
        selection.setObjects(objects, kLabels);
    }

    bool start() { return follower->start(kTargetId, kVehicleId); }

    /// Follows an object that is far away on the right, so that the vehicle moves and turns.
    bool startMoving()
    {
        if (!start() || !runUntil(State::Following)) {
            return false;
        }
        box = kFarBoxOnTheRight;
        run(2000);
        return follower->state() == State::Following && lastCommand().forward > 0.5 && lastCommand().yawRate > 0.1;
    }

    const Command& lastCommand() const { return vehicle.commands.last(); }

    /// Checks that nothing at all is sent from now on, although there is a visible object that could be followed.
    bool staysSilent()
    {
        const qsizetype before = vehicle.commands.size();
        vehicle.reported.connected = true;
        vehicle.reported.active = true;
        vehicle.reported.flying = true;
        vehicle.reported.batteryLow = false;
        follower->setDetectionRunning(true);
        videoRunning = true;
        targetKnown = true;
        targetLost = false;
        showBox();
        if (selection.objectId() == 0) {
            selection.toggle(kTargetId);
        }
        run(10000);
        // Neither in Offboard mode, whoever requested it
        vehicle.mode = Mode::Offboard;
        run(10000);
        return vehicle.commands.size() == before && follower->state() == State::Idle && !vehicle.locked;
    }

    SimulatedVehicle vehicle;
    ObjectSelection selection;
    std::unique_ptr<TargetFollower> follower;
    QRectF box = kStartBox;
    int classId = 0;
    bool videoRunning = true;
    bool targetKnown = true;
    bool targetLost = false;
};

/// Checks that the vehicle stood still for the last commands, was switched to Hold once, and that nothing follows.
void verifyEndedWithHold(Flight& flight, EndReason reason, qsizetype commandsBefore)
{
    QVERIFY(flight.runUntil(State::Idle));
    QCOMPARE(flight.follower->endReason(), reason);
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 1);
    QCOMPARE(flight.vehicle.mode, Mode::Hold);
    QCOMPARE_GT(flight.vehicle.commands.size(), commandsBefore);
    for (qsizetype i = commandsBefore; i < flight.vehicle.commands.size(); ++i) {
        QVERIFY(!flight.vehicle.commands[i].isMovement());
    }
    QVERIFY(!flight.follower->statusText().isEmpty());
    QVERIFY(flight.staysSilent());
}

using Change = std::function<void(Flight&)>;

}  // namespace

Q_DECLARE_METATYPE(Change)

void TargetFollowerTest::_testStart()
{
    Flight flight;
    QVERIFY2(flight.follower->canStart(), qPrintable(flight.follower->startProblem()));
    QCOMPARE(flight.follower->vehicleId(), kVehicleId);
    QVERIFY(flight.vehicle.commands.isEmpty());

    const qint64 startTime = flight.vehicle.time;
    QVERIFY(flight.start());
    QVERIFY(!flight.start());
    QVERIFY(flight.follower->active());
    QVERIFY(!flight.follower->canStart());
    QVERIFY(flight.vehicle.locked);
    QVERIFY(flight.runUntil(State::Following));

    // PX4 needs velocity commands for one second before it accepts Offboard mode.
    QCOMPARE(flight.vehicle.count(Command::Type::Offboard), 1);
    qint64 lastTime = startTime;
    for (const Command& command : std::as_const(flight.vehicle.commands)) {
        QVERIFY(!command.isMovement());
        QCOMPARE_LE(command.time - lastTime, kFollowUpdateIntervalMs);
        lastTime = command.time;
        if (command.type == Command::Type::Offboard) {
            QCOMPARE_GE(command.time - startTime, kFollowPrepareMs);
        }
    }
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 0);
}

void TargetFollowerTest::_testStartConditions_data()
{
    QTest::addColumn<Change>("change");
    QTest::addColumn<QString>("problem");

    const auto row = [](const char* name, const char* problem, const Change& change) {
        QTest::newRow(name) << change << QString::fromLatin1(problem);
    };
    row("detection-off", "Object detection is off", [](Flight& f) { f.follower->setDetectionRunning(false); });
    row("nothing-selected", "Select an object", [](Flight& f) { f.selection.clear(); });
    row("wrong-class", "Can only track: person, bicycle, car, motorcycle, bus, truck, sports ball",
        [](Flight& f) { f.classId = 1; });
    row("object-lost", "The object is lost", [](Flight& f) { f.targetLost = true; });
    row("video-stopped", "No current video", [](Flight& f) { f.videoRunning = false; });
    row("object-far", "The object is too far away", [](Flight& f) { f.box = QRectF(0.5, 0.5, 0.05, 0.07); });
    row("object-close", "The object is too close", [](Flight& f) { f.box = QRectF(0.3, 0.2, 0.3, 0.65); });
    row("object-cut-off", "The object is not completely visible",
        [](Flight& f) { f.box = QRectF(0.3, 0.8, 0.1, 0.2); });
    row("disconnected", "No connected vehicle", [](Flight& f) { f.vehicle.reported.connected = false; });
    row("not-supported", "Needs a PX4 multicopter", [](Flight& f) { f.vehicle.reported.supported = false; });
    row("voice-command", "A voice command is running",
        [](Flight& f) { f.vehicle.reported.voiceCommandRunning = true; });
    row("on-the-ground", "The vehicle is not flying", [](Flight& f) { f.vehicle.reported.flying = false; });
    row("battery-low", "The battery is low", [](Flight& f) { f.vehicle.reported.batteryLow = true; });
    row("other-mode", "Switch to Hold or Position mode", [](Flight& f) { f.vehicle.mode = Mode::Other; });
    row("offboard-mode", "Switch to Hold or Position mode", [](Flight& f) { f.vehicle.mode = Mode::Offboard; });
    row("too-low", "Climb to at least", [](Flight& f) { f.vehicle.reported.altitude = 2.9; });
    row("unknown-altitude", "Climb to at least",
        [](Flight& f) { f.vehicle.reported.altitude = std::numeric_limits<double>::quiet_NaN(); });
    row("unknown-position", "The vehicle position is unknown",
        [](Flight& f) { f.vehicle.reported.position = QGeoCoordinate(); });
}

void TargetFollowerTest::_testStartConditions()
{
    QFETCH(Change, change);
    QFETCH(QString, problem);

    // Everything else is fine, in both permitted modes.
    Flight flight;
    QVERIFY(flight.follower->canStart());
    flight.vehicle.mode = Mode::Position;
    flight.run(1500);
    QVERIFY(flight.follower->canStart());

    // The conditions are checked again at the moment of the start.
    change(flight);
    if (flight.vehicle.mode != Mode::Position) {
        flight.run(1000);
    } else if (!flight.videoRunning) {
        flight.run(500);
    } else {
        flight.showBox();
    }
    QVERIFY(!flight.start());
    QVERIFY(!flight.follower->canStart());
    QVERIFY2(flight.follower->startProblem().startsWith(problem), qPrintable(flight.follower->startProblem()));
    flight.run(2000);
    QCOMPARE(flight.follower->state(), State::Idle);
    QVERIFY(flight.vehicle.commands.isEmpty());
}

void TargetFollowerTest::_testStartChecksAgain()
{
    // The user interface still shows the result of the last check when the operator confirms.
    Flight flight;
    flight.vehicle.reported.batteryLow = true;
    QVERIFY(flight.follower->canStart());
    QVERIFY(!flight.start());
    QVERIFY(!flight.follower->canStart());
    QCOMPARE(flight.follower->state(), State::Idle);
    QVERIFY(flight.vehicle.commands.isEmpty());
}

void TargetFollowerTest::_testStartNeedsApprovedTarget()
{
    // The operator has agreed to one object and one vehicle.
    Flight flight;
    QVERIFY(flight.follower->canStart());
    QVERIFY(!flight.follower->start(kOtherId, kVehicleId));
    QVERIFY(!flight.follower->start(kTargetId, kVehicleId + 1));
    QCOMPARE(flight.follower->state(), State::Idle);
    QVERIFY(flight.vehicle.commands.isEmpty());
    QVERIFY(flight.follower->start(kTargetId, kVehicleId));
}

void TargetFollowerTest::_testObjectChangesBeforeOffboard()
{
    // The object comes too close while the vehicle still prepares, so the vehicle never leaves its mode.
    Flight flight;
    QVERIFY(flight.start());
    flight.run(500);
    flight.box = QRectF(0.3, 0.2, 0.3, 0.65);
    QVERIFY(flight.runUntil(State::Idle));
    QCOMPARE(flight.vehicle.count(Command::Type::Offboard), 0);
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 0);
    QVERIFY(flight.staysSilent());
}

void TargetFollowerTest::_testWarning_data()
{
    QTest::addColumn<int>("action");
    QTest::addColumn<bool>("warning");
    QTest::newRow("unknown") << -1 << true;
    QTest::newRow("position") << 0 << true;
    QTest::newRow("return") << 3 << false;
    QTest::newRow("land") << 4 << true;
    QTest::newRow("hold") << 5 << false;
}

void TargetFollowerTest::_testWarning()
{
    // This parameter decides what the vehicle does if this application crashes or the connection is lost.
    QFETCH(int, action);
    QFETCH(bool, warning);

    Flight flight;
    flight.vehicle.reported.connectionLossAction = action;
    flight.run(200);
    QCOMPARE(!flight.follower->startWarning().isEmpty(), warning);
    QVERIFY(flight.follower->canStart());
}

void TargetFollowerTest::_testStartCanceled_data()
{
    QTest::addColumn<Change>("change");
    QTest::addColumn<EndReason>("reason");
    const auto row = [](const char* name, EndReason reason, const Change& change) {
        QTest::newRow(name) << change << reason;
    };
    row("stopped", EndReason::StoppedByUser, [](Flight& f) { f.follower->stop(); });
    row("object-lost", EndReason::TargetNotFound, [](Flight& f) { f.targetLost = true; });
    row("video-stopped", EndReason::TargetNotFound, [](Flight& f) { f.videoRunning = false; });
    row("mode-changed", EndReason::ModeChanged, [](Flight& f) { f.vehicle.mode = Mode::Other; });
    row("voice-command", EndReason::VoiceCommand, [](Flight& f) { emit f.vehicle.voiceCommandStarting(); });
    row("detection-off", EndReason::DetectionStopped, [](Flight& f) { f.follower->setDetectionRunning(false); });
}

void TargetFollowerTest::_testStartCanceled()
{
    QFETCH(Change, change);
    QFETCH(EndReason, reason);

    // The mode has not been changed yet, so it must stay as it is.
    Flight flight;
    QVERIFY(flight.start());
    flight.run(500);
    change(flight);
    QVERIFY(flight.runUntil(State::Idle));
    QCOMPARE(flight.follower->endReason(), reason);
    QCOMPARE(flight.vehicle.count(Command::Type::Offboard), 0);
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 0);
    QVERIFY(flight.staysSilent());
}

void TargetFollowerTest::_testStoppedBeforeOffboardIsReported_data()
{
    QTest::addColumn<Change>("change");
    QTest::newRow("stopped") << Change([](Flight& f) { f.follower->stop(); });
    QTest::newRow("selection-removed") << Change([](Flight& f) { f.selection.clear(); });
    QTest::newRow("voice-command") << Change([](Flight& f) { emit f.vehicle.voiceCommandStarting(); });
    QTest::newRow("closing") << Change([](Flight& f) { f.follower->prepareToClose(); });
}

void TargetFollowerTest::_testStoppedBeforeOffboardIsReported()
{
    // The vehicle is in Offboard mode already, but the last report still says Hold.
    QFETCH(Change, change);

    Flight flight;
    QVERIFY(flight.start());
    while (flight.vehicle.count(Command::Type::Offboard) == 0 && flight.vehicle.time < 5000) {
        flight.run(10);
    }
    QCOMPARE(flight.follower->state(), State::Starting);
    QCOMPARE(flight.vehicle.reported.mode, Mode::Hold);
    QCOMPARE(flight.vehicle.mode, Mode::Offboard);
    change(flight);
    QVERIFY(flight.runUntil(State::Idle));
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 1);
    QCOMPARE(flight.vehicle.mode, Mode::Hold);
    QVERIFY(flight.staysSilent());
}

void TargetFollowerTest::_testOffboardRefused()
{
    Flight flight;
    flight.vehicle.acceptsOffboard = false;
    const qint64 startTime = flight.vehicle.time;
    QVERIFY(flight.start());
    QVERIFY(flight.runUntil(State::Stopping));
    QCOMPARE(flight.vehicle.time - startTime, kFollowStartTimeoutMs);
    QVERIFY(flight.runUntil(State::Idle));
    QCOMPARE(flight.follower->endReason(), EndReason::OffboardRefused);
    QVERIFY(flight.follower->endedByProblem());
    QCOMPARE(flight.vehicle.count(Command::Type::Offboard), 1);
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 0);
    QVERIFY(flight.staysSilent());
}

void TargetFollowerTest::_testFollows()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    QCOMPARE_LE(flight.lastCommand().forward, TargetFollower::maxSpeed());

    // Near and on the left
    flight.box = QRectF(0.1, 0.1, 0.2, 0.55);
    flight.run(4000);
    QCOMPARE(flight.follower->state(), State::Following);
    QCOMPARE_LT(flight.lastCommand().forward, 0.0);
    QCOMPARE_LT(flight.lastCommand().yawRate, 0.0);
    QCOMPARE(flight.vehicle.count(Command::Type::Offboard), 1);
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 0);
}

void TargetFollowerTest::_testKeepsAltitude()
{
    Flight flight;
    QVERIFY(flight.start());
    QVERIFY(flight.runUntil(State::Following));
    flight.vehicle.reported.altitude = 5.4;
    flight.run(100);
    QCOMPARE(flight.lastCommand().down, 0.2);
    flight.vehicle.reported.altitude = 4.6;
    flight.run(100);
    QCOMPARE(flight.lastCommand().down, -0.2);
    flight.vehicle.reported.altitude = 20.0;
    flight.run(100);
    QCOMPARE(flight.lastCommand().down, kFollowMaxVerticalSpeed);
}

void TargetFollowerTest::_testTargetLost()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    const qsizetype before = flight.vehicle.commands.size();
    const qint64 lostTime = flight.vehicle.time;

    // The speed is zero at once. It is neither kept nor reduced slowly.
    flight.targetLost = true;
    flight.showBox();
    QCOMPARE(flight.follower->state(), State::TargetLost);
    QCOMPARE(flight.vehicle.commands.size(), before + 1);
    QVERIFY(!flight.lastCommand().isMovement());

    flight.run(kFollowLostTimeoutMs - 100);
    QCOMPARE(flight.follower->state(), State::TargetLost);
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 0);
    QVERIFY(flight.runUntil(State::Stopping));
    QCOMPARE(flight.vehicle.time - lostTime, kFollowLostTimeoutMs);
    verifyEndedWithHold(flight, EndReason::TargetNotFound, before);
}

void TargetFollowerTest::_testTargetReturns()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    const qsizetype before = flight.vehicle.commands.size();
    flight.targetLost = true;
    flight.run(2000);
    QCOMPARE(flight.follower->state(), State::TargetLost);
    flight.targetLost = false;
    flight.run(100);
    QCOMPARE(flight.follower->state(), State::Following);

    // It starts at standstill again, and still keeps the distance from the beginning.
    const double maxStep = FollowParameters().maxAcceleration * kFollowUpdateIntervalMs / 1000.0;
    double previous = 0.0;
    flight.run(1000);
    for (qsizetype i = before; i < flight.vehicle.commands.size(); ++i) {
        QCOMPARE_LE(flight.vehicle.commands[i].forward, previous + maxStep + 1e-9);
        previous = flight.vehicle.commands[i].forward;
    }
    QCOMPARE_GT(previous, 0.5);

    // The object is forgotten by the tracker before the time is over.
    flight.targetLost = true;
    flight.run(500);
    const qsizetype lost = flight.vehicle.commands.size();
    flight.targetKnown = false;
    flight.run(50);
    verifyEndedWithHold(flight, EndReason::TargetNotFound, lost);
}

void TargetFollowerTest::_testVideoStops()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    const qint64 lastBox = flight.vehicle.time;
    flight.videoRunning = false;
    QVERIFY(flight.runUntil(State::TargetLost));
    QCOMPARE_LE(flight.vehicle.time - lastBox, FollowParameters().measurementTimeoutMs);
    QVERIFY(!flight.lastCommand().isMovement());
    const qsizetype before = flight.vehicle.commands.size() - 1;

    // One second after the last picture, detection reports the object as lost.
    flight.run(500);
    flight.targetLost = true;
    flight.showBox();
    verifyEndedWithHold(flight, EndReason::VideoLost, before);
}

void TargetFollowerTest::_testSelectionChanged_data()
{
    QTest::addColumn<int>("newSelection");
    QTest::newRow("removed") << 0;
    QTest::newRow("other-object") << kOtherId;
}

void TargetFollowerTest::_testSelectionChanged()
{
    QFETCH(int, newSelection);

    Flight flight;
    QVERIFY(flight.startMoving());
    const qsizetype before = flight.vehicle.commands.size();
    flight.selection.toggle(newSelection == 0 ? kTargetId : newSelection);
    QCOMPARE(flight.selection.objectId(), newSelection);
    QCOMPARE(flight.follower->state(), State::Stopping);
    verifyEndedWithHold(flight, EndReason::SelectionChanged, before);
}

void TargetFollowerTest::_testStop_data()
{
    QTest::addColumn<bool>("targetLost");
    QTest::newRow("following") << false;
    QTest::newRow("target-lost") << true;
}

void TargetFollowerTest::_testStop()
{
    QFETCH(bool, targetLost);

    Flight flight;
    QVERIFY(flight.startMoving());
    flight.targetLost = targetLost;
    flight.run(500);
    const qsizetype before = flight.vehicle.commands.size();
    const qint64 stopTime = flight.vehicle.time;
    flight.follower->stop();
    QCOMPARE(flight.vehicle.commands.size(), before + 1);
    QVERIFY(!flight.lastCommand().isMovement());
    flight.follower->stop();
    QCOMPARE(flight.vehicle.commands.size(), before + 1);

    while (flight.vehicle.count(Command::Type::Hold) == 0 && flight.vehicle.time - stopTime < 5000) {
        flight.run(10);
    }
    QCOMPARE_LE(flight.vehicle.time - stopTime, 1100);
    verifyEndedWithHold(flight, EndReason::StoppedByUser, before);
    QVERIFY(!flight.follower->endedByProblem());
}

void TargetFollowerTest::_testHoldIsRepeated()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    flight.vehicle.ignoredHoldRequests = 1;
    flight.follower->stop();
    QVERIFY(flight.runUntil(State::Idle));
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 2);
    QCOMPARE(flight.vehicle.mode, Mode::Hold);
    QVERIFY(!flight.follower->endedByProblem());
    QVERIFY(flight.staysSilent());
}

void TargetFollowerTest::_testHoldNotConfirmed()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    flight.vehicle.ignoredHoldRequests = 100;
    flight.follower->stop();
    QVERIFY(flight.runUntil(State::Idle));
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), kFollowMaxHoldRequests);
    QVERIFY(flight.follower->endedByProblem());
    QVERIFY(flight.follower->statusText().contains(QStringLiteral("did not confirm Hold")));
    QVERIFY(flight.staysSilent());
}

void TargetFollowerTest::_testOperatorChangesMode_data()
{
    QTest::addColumn<Mode>("mode");
    QTest::addColumn<State>("state");
    const QList<std::pair<const char*, Mode>> modes = {
        {"return", Mode::Other}, {"position", Mode::Position}, {"hold", Mode::Hold}};
    const QList<std::pair<const char*, State>> states = {
        {"following", State::Following}, {"target-lost", State::TargetLost}, {"stopping", State::Stopping}};
    for (const auto& [modeName, mode] : modes) {
        for (const auto& [stateName, state] : states) {
            QTest::addRow("%s-while-%s", modeName, stateName) << mode << state;
        }
    }
}

void TargetFollowerTest::_testOperatorChangesMode()
{
    QFETCH(Mode, mode);
    QFETCH(State, state);

    Flight flight;
    QVERIFY(flight.startMoving());
    if (state == State::TargetLost) {
        flight.targetLost = true;
        flight.run(200);
    } else if (state == State::Stopping) {
        flight.follower->stop();
    }
    QCOMPARE(flight.follower->state(), state);

    // The new mode is reported up to one second later. No mode may be requested in the meantime.
    flight.vehicle.mode = mode;
    QVERIFY(flight.runUntil(State::Idle));
    QCOMPARE(flight.follower->endReason(),
             state == State::Stopping ? EndReason::StoppedByUser : EndReason::ModeChanged);
    QCOMPARE(flight.vehicle.mode, mode);
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 0);
    QCOMPARE(flight.vehicle.count(Command::Type::Offboard), 1);
    QCOMPARE_LT(flight.lastCommand().time, flight.vehicle.heartbeatTime);
    QVERIFY(flight.staysSilent());
}

void TargetFollowerTest::_testVoiceCommand_data()
{
    QTest::addColumn<Change>("prepare");
    QTest::addColumn<int>("holdRequests");
    QTest::newRow("following") << Change([](Flight&) {}) << 1;
    QTest::newRow("target-lost") << Change([](Flight& f) {
        f.targetLost = true;
        f.run(500);
    }) << 1;
    QTest::newRow("stopping") << Change([](Flight& f) { f.follower->stop(); }) << 1;
    QTest::newRow("hold-already-requested") << Change([](Flight& f) {
        f.follower->stop();
        while (f.vehicle.count(Command::Type::Hold) == 0) {
            f.run(10);
        }
    }) << 1;
    QTest::newRow("operator-has-changed-mode") << Change([](Flight& f) {
        f.vehicle.mode = Mode::Other;
        f.vehicle.reported.mode = Mode::Other;
    }) << 0;
}

void TargetFollowerTest::_testVoiceCommand()
{
    QFETCH(Change, prepare);
    QFETCH(int, holdRequests);

    Flight flight;
    QVERIFY(flight.startMoving());
    prepare(flight);

    // Everything is sent before the signal returns, because the voice command is sent right after it.
    emit flight.vehicle.voiceCommandStarting();
    QCOMPARE(flight.follower->state(), State::Idle);
    QCOMPARE(flight.follower->endReason(), EndReason::VoiceCommand);
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), holdRequests);
    QVERIFY(flight.staysSilent());
}

void TargetFollowerTest::_testDetectionStopped()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    const qsizetype before = flight.vehicle.commands.size();
    // The order in which the service reports it
    flight.videoRunning = false;
    flight.selection.setObjects({}, {});
    flight.follower->setDetectionRunning(false);
    verifyEndedWithHold(flight, EndReason::DetectionStopped, before);
}

void TargetFollowerTest::_testLowBattery()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    const qsizetype before = flight.vehicle.commands.size();
    flight.vehicle.reported.batteryLow = true;
    verifyEndedWithHold(flight, EndReason::LowBattery, before);
    QVERIFY(flight.follower->endedByProblem());
}

void TargetFollowerTest::_testCriticalBattery()
{
    // PX4 returns by itself, which must not be interrupted.
    Flight flight;
    QVERIFY(flight.startMoving());
    flight.vehicle.reported.batteryLow = true;
    flight.vehicle.mode = Mode::Other;
    QVERIFY(flight.runUntil(State::Idle));
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 0);
    QCOMPARE(flight.vehicle.mode, Mode::Other);
    QVERIFY(flight.staysSilent());
}

void TargetFollowerTest::_testTimeLimit()
{
    Flight flight;
    const qint64 startTime = flight.vehicle.time;
    QVERIFY(flight.start());
    flight.run(kFollowMaxDurationMs - 100);
    QCOMPARE(flight.follower->state(), State::Following);
    QCOMPARE(flight.follower->elapsedSeconds(), TargetFollower::maxDurationSeconds() - 1);
    const qsizetype before = flight.vehicle.commands.size();
    QVERIFY(flight.runUntil(State::Stopping));
    QCOMPARE(flight.vehicle.time - startTime, kFollowMaxDurationMs);
    verifyEndedWithHold(flight, EndReason::TimeLimit, before);
}

void TargetFollowerTest::_testDistanceLimit()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    const QGeoCoordinate start = flight.vehicle.reported.position;
    flight.vehicle.reported.position = start.atDistanceAndAzimuth(kFollowMaxDistance - 1.0, 30.0);
    flight.run(500);
    QCOMPARE(flight.follower->state(), State::Following);
    QCOMPARE(flight.follower->distanceMeters(), 99);
    const qsizetype before = flight.vehicle.commands.size();
    flight.vehicle.reported.position = start.atDistanceAndAzimuth(kFollowMaxDistance + 1.0, 30.0);
    verifyEndedWithHold(flight, EndReason::DistanceLimit, before);
}

void TargetFollowerTest::_testMovingBackward()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    QVERIFY(!flight.follower->movingBackward());
    QSignalSpy spy(flight.follower.get(), &TargetFollower::movingBackwardChanged);
    flight.box = kNearBox;
    flight.run(4000);
    QCOMPARE_LT(flight.lastCommand().forward, -kFollowBackwardNotice);
    QVERIFY(flight.follower->movingBackward());
    QCOMPARE_GT(flight.follower->backwardMeters(), 1);
    QCOMPARE(spy.size(), 1);

    flight.box = kStartBox;
    flight.run(4000);
    QCOMPARE(flight.lastCommand().forward, 0.0);
    QVERIFY(!flight.follower->movingBackward());
    QCOMPARE(flight.follower->backwardMeters(), 0);

    // The warning also goes away when following ends while the vehicle flies backward.
    const std::array<Change, 4> ends = {
        [](Flight& f) { f.follower->stop(); },
        [](Flight& f) { emit f.vehicle.voiceCommandStarting(); },
        [](Flight& f) { f.vehicle.mode = Mode::Position; },
        [](Flight& f) { f.vehicle.reported.connected = false; },
    };
    for (const Change& end : ends) {
        Flight other;
        QVERIFY(other.start());
        QVERIFY(other.runUntil(State::Following));
        other.box = kNearBox;
        other.run(2000);
        QVERIFY(other.follower->movingBackward());
        end(other);
        QVERIFY(other.runUntil(State::Idle));
        QVERIFY(!other.follower->movingBackward());
    }
}

void TargetFollowerTest::_testBackwardLimit()
{
    Flight flight;
    QVERIFY(flight.start());
    QVERIFY(flight.runUntil(State::Following));
    flight.box = kNearBox;
    QVERIFY(flight.runUntil(State::Stopping));

    // Each command is valid until the next one.
    double distance = 0.0;
    for (qsizetype i = 1; i < flight.vehicle.commands.size(); ++i) {
        const Command& command = flight.vehicle.commands[i - 1];
        distance -= command.forward * static_cast<double>(flight.vehicle.commands[i].time - command.time) / 1000.0;
    }
    QCOMPARE_GE(distance, kFollowMaxBackwardDistance);
    QCOMPARE_LT(distance, kFollowMaxBackwardDistance + 0.5);
    QVERIFY(!flight.follower->movingBackward());
    const qsizetype before = flight.vehicle.commands.size() - 1;
    verifyEndedWithHold(flight, EndReason::BackwardLimit, before);
}

void TargetFollowerTest::_testBackwardLimitAfterPause_data()
{
    // The object stops for this long after the vehicle has flown backward for more than half of the limit.
    QTest::addColumn<int>("pauseMs");
    QTest::addColumn<bool>("startsAgain");
    QTest::newRow("short") << 1500 << false;
    QTest::newRow("long") << 5000 << true;
}

void TargetFollowerTest::_testBackwardLimitAfterPause()
{
    QFETCH(int, pauseMs);
    QFETCH(bool, startsAgain);

    Flight flight;
    QVERIFY(flight.start());
    QVERIFY(flight.runUntil(State::Following));
    const auto flyBackward = [&flight]() {
        flight.box = kNearBox;
        for (int i = 0; i < 100 && flight.follower->active() && flight.follower->backwardMeters() < 12; ++i) {
            flight.run(100);
        }
    };
    flyBackward();
    QCOMPARE(flight.follower->backwardMeters(), 12);
    flight.box = kStartBox;
    flight.run(pauseMs);
    QCOMPARE(flight.follower->state(), State::Following);
    QCOMPARE(flight.follower->backwardMeters() == 0, startsAgain);

    flight.box = kNearBox;
    flight.run(5000);
    QCOMPARE(flight.follower->active(), startsAgain);
    if (!startsAgain) {
        QCOMPARE(flight.follower->endReason(), EndReason::BackwardLimit);
    }
}

void TargetFollowerTest::_testVehicleChanged()
{
    // The old vehicle stays locked, so it gets the Hold request.
    Flight flight;
    QVERIFY(flight.startMoving());
    const qsizetype before = flight.vehicle.commands.size();
    flight.vehicle.reported.active = false;
    flight.run(100);
    QCOMPARE(flight.follower->state(), State::Stopping);
    QVERIFY(flight.vehicle.locked);
    verifyEndedWithHold(flight, EndReason::VehicleChanged, before);
}

void TargetFollowerTest::_testLanded()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    const qsizetype before = flight.vehicle.commands.size();
    flight.vehicle.reported.flying = false;
    verifyEndedWithHold(flight, EndReason::Landed, before);
}

void TargetFollowerTest::_testOldTelemetry()
{
    // The vehicle stands still before the connection is regarded as lost.
    Flight flight;
    QVERIFY(flight.startMoving());
    flight.vehicle.heartbeatIntervalMs = 1000000;
    flight.run(kFollowTelemetryTimeoutMs + 100);
    QCOMPARE(flight.follower->state(), State::Following);
    QVERIFY(!flight.lastCommand().isMovement());
    flight.vehicle.heartbeatIntervalMs = 1000;
    flight.run(500);
    QVERIFY(flight.lastCommand().isMovement());
}

void TargetFollowerTest::_testConnectionLost()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    const qsizetype before = flight.vehicle.commands.size();
    flight.vehicle.reported.connected = false;
    flight.run(100);
    QCOMPARE(flight.follower->state(), State::Idle);
    QCOMPARE(flight.follower->endReason(), EndReason::ConnectionLost);
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 0);
    for (qsizetype i = before; i < flight.vehicle.commands.size(); ++i) {
        QVERIFY(!flight.vehicle.commands[i].isMovement());
    }
    // It does not continue when the connection is back.
    QVERIFY(flight.staysSilent());
}

void TargetFollowerTest::_testClosing_data()
{
    QTest::addColumn<bool>("stopping");
    QTest::newRow("following") << false;
    QTest::newRow("stopping") << true;
}

void TargetFollowerTest::_testClosing()
{
    QFETCH(bool, stopping);

    Flight flight;
    QVERIFY(flight.startMoving());
    const qsizetype before = flight.vehicle.commands.size();
    if (stopping) {
        flight.follower->stop();
    }
    // Hold is requested at once, because the connection may be closed next.
    flight.follower->prepareToClose();
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 1);
    verifyEndedWithHold(flight, stopping ? EndReason::StoppedByUser : EndReason::Closing, before);
    flight.follower->prepareToClose();
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 1);
}

void TargetFollowerTest::_testDestroyed()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    flight.follower.reset();
    QCOMPARE(flight.vehicle.count(Command::Type::Hold), 1);
    QCOMPARE(flight.vehicle.mode, Mode::Hold);
}

void TargetFollowerTest::_testCanBeStartedAgain()
{
    Flight flight;
    QVERIFY(flight.startMoving());
    flight.follower->stop();
    QVERIFY(flight.runUntil(State::Idle));
    flight.run(1000);

    // The distance at the second start is the one to be kept now.
    QVERIFY2(flight.start(), qPrintable(flight.follower->startProblem()));
    QVERIFY(flight.runUntil(State::Following));
    QCOMPARE(flight.follower->endReason(), EndReason::None);
    flight.run(1000);
    QCOMPARE(flight.lastCommand().forward, 0.0);
    QCOMPARE_GT(flight.lastCommand().yawRate, 0.0);
    QCOMPARE(flight.vehicle.count(Command::Type::Offboard), 2);
}

UT_REGISTER_TEST_LIGHTWEIGHT(TargetFollowerTest, TestLabel::Unit, TestLabel::Utilities)
