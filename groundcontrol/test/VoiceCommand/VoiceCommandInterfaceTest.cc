#include "VoiceCommandInterfaceTest.h"

#include <algorithm>
#include <cmath>

#include "Commands/Commands.h"
#include "Commands/VoiceCommandFactory.h"
#include "Commands/VoiceCommandInterface.h"
#include "Fact.h"
#include "FirmwarePlugin.h"
#include "FlyViewSettings.h"
#include "NLU/DeterministicMatcher.h"
#include "SettingsManager.h"
#include "Vehicle.h"

namespace {

class FutureCommand final : public VoiceCommandInterface
{
public:
    bool checkPreCondition(Vehicle* vehicle, QString* reason = nullptr) const override
    {
        Q_UNUSED(reason);
        return vehicle != nullptr;
    }

    bool execute(Vehicle* vehicle) override { return vehicle != nullptr; }

    bool checkPostCondition(Vehicle* vehicle) const override { return vehicle != nullptr; }
};

MissionIntent makeIntent(VoiceCommandAction action, QVariantMap parameters = {}, int targetVehicleId = -1)
{
    MissionIntent intent;
    intent.action = action;
    intent.parameters = std::move(parameters);
    intent.targetVehicleId = targetVehicleId;
    return intent;
}

class AckProbeCommand final : public Command
{
public:
    AckProbeCommand() : Command(MissionIntent{}) {}

    using Command::acknowledgedBy;
    using Command::dispatched;
    using Command::dispatchedTo;
    using Command::guidedChangeAckCommand;
    using Command::resetDispatch;
    using Command::watchForAck;

    bool checkPreCondition(Vehicle*, QString* = nullptr) const override { return false; }

    bool execute(Vehicle*) override { return false; }

    bool checkPostCondition(Vehicle*) const override { return false; }
};

}  // namespace

void VoiceCommandInterfaceTest::init()
{
    VehicleTest::init();
    ignoreLogMessage("ComponentInformation.CompInfoGeneral", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Metadata json schema validation failed:")));
    ignoreLogMessage("ComponentInformation.CompInfoParam", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Metadata json schema validation failed:")));
    ignoreLogMessage(
        "Utilities.QGCSensors", QtWarningMsg,
        QRegularExpression(QStringLiteral("Failed to connect to pressure backend|Error Initializing Pressure Sensor")));
}

void VoiceCommandInterfaceTest::_testFactory()
{
    DeterministicMatcher parser;
    for (const QString& text :
         {QStringLiteral("arm"), QStringLiteral("disarm"), QStringLiteral("take off"), QStringLiteral("land"),
          QStringLiteral("hold"), QStringLiteral("rtl"), QStringLiteral("change altitude to 10 meters"),
          QStringLiteral("turn to 90 degrees"), QStringLiteral("move forward 5 meters"),
          QStringLiteral("go to waypoint 2"), QStringLiteral("orbit"), QStringLiteral("orbit waypoint 2")}) {
        const auto parsed = parser.parse(text);
        QVERIFY2(parsed.success, qPrintable(text));
        QCOMPARE(parsed.intents.size(), 1);
        QVERIFY2(makeVoiceCommand(parsed.intents.first()) != nullptr, qPrintable(text));
    }

    QVERIFY(!makeVoiceCommand(makeIntent(VoiceCommandAction::GotoWaypoint)));
    QVERIFY(
        !makeVoiceCommand(makeIntent(VoiceCommandAction::GotoWaypoint, {{VoiceCommandParam::waypointNumber(), 1.5}})));
    QVERIFY(!makeVoiceCommand(makeIntent(VoiceCommandAction::Orbit, {{VoiceCommandParam::distance(), 0.5}})));
    QVERIFY(makeVoiceCommand(makeIntent(VoiceCommandAction::Orbit, {{VoiceCommandParam::distance(), 1.0}})));
    QVERIFY(!makeVoiceCommand(makeIntent(VoiceCommandAction::Orbit, {{VoiceCommandParam::speed(), 5}})));

    MissionIntent invalid;
    invalid.action = VoiceCommandAction::Move;
    invalid.parameters = {{QStringLiteral("direction"), QStringLiteral("forward")},
                          {QStringLiteral("distance"), -10.0}};
    QVERIFY(!makeVoiceCommand(invalid));
    invalid.parameters[QStringLiteral("distance")] = 5.0;
    invalid.parameters[QStringLiteral("speed")] = 0.0;
    QVERIFY(!makeVoiceCommand(invalid));
    invalid.parameters[QStringLiteral("speed")] = 1.0;
    invalid.parameters[QStringLiteral("direction")] = QStringLiteral("up");
    QVERIFY(!makeVoiceCommand(invalid));
    invalid.action = VoiceCommandAction::ChangeHeading;
    invalid.parameters = {{QStringLiteral("heading"), 361.0}};
    QVERIFY(!makeVoiceCommand(invalid));
    invalid.action = VoiceCommandAction::ChangeAltitude;
    invalid.parameters = {};
    QVERIFY(!makeVoiceCommand(invalid));
    invalid.parameters = {{QStringLiteral("altitude"), 5000.0}};
    QVERIFY(!makeVoiceCommand(invalid));

    const double maxAltitude =
        SettingsManager::instance()->flyViewSettings()->guidedMaximumAltitude()->rawValue().toDouble();
    invalid.action = VoiceCommandAction::Takeoff;
    invalid.parameters = {{QStringLiteral("altitude"), maxAltitude}};
    QVERIFY(makeVoiceCommand(invalid) != nullptr);
    invalid.parameters = {{QStringLiteral("altitude"), maxAltitude + 1.0}};
    QVERIFY(!makeVoiceCommand(invalid));

    invalid.action = VoiceCommandAction::Move;
    const double maxDistance =
        SettingsManager::instance()->flyViewSettings()->maxGoToLocationDistance()->rawValue().toDouble();
    invalid.parameters = {{QStringLiteral("direction"), QStringLiteral("forward")},
                          {QStringLiteral("distance"), maxDistance}};
    QVERIFY(makeVoiceCommand(invalid) != nullptr);
    invalid.parameters[QStringLiteral("distance")] = maxDistance + 1.0;
    QVERIFY(!makeVoiceCommand(invalid));
    const double vehicleLimit = vehicle()->maximumHorizontalSpeedMultirotorMetersSecond();
    const double maxSpeed = std::isfinite(vehicleLimit) && vehicleLimit > 0.0 ? vehicleLimit : 5.0;
    invalid.parameters[QStringLiteral("distance")] = 5.0;
    invalid.parameters[QStringLiteral("speed")] = maxSpeed + 1.0;
    QVERIFY(!makeVoiceCommand(invalid));
}

void VoiceCommandInterfaceTest::_testNavigationVehicleSelection()
{
    // A missing waypoint or telemetry may fail later checks. Both forms must reach the same check.
    for (const auto action : {VoiceCommandAction::GotoWaypoint, VoiceCommandAction::Orbit}) {
        const QVariantMap params{{VoiceCommandParam::waypointNumber(), 2}};
        auto implicit = makeVoiceCommand(makeIntent(action, params));
        auto explicitTarget = makeVoiceCommand(makeIntent(action, params, vehicle()->id()));
        auto other = makeVoiceCommand(makeIntent(action, params, vehicle()->id() + 1));
        QVERIFY(implicit && explicitTarget && other);
        QString implicitReason;
        QString explicitReason;
        QCOMPARE(implicit->checkSequencePreCondition(vehicle(), true, &implicitReason),
                 explicitTarget->checkSequencePreCondition(vehicle(), true, &explicitReason));
        QCOMPARE(implicitReason, explicitReason);
        QString reason;
        QVERIFY(!other->checkSequencePreCondition(vehicle(), true, &reason));
        QCOMPARE(reason, QStringLiteral("Target vehicle does not match active vehicle"));
        QVERIFY(!implicit->checkSequencePreCondition(nullptr, true, &reason));
        QCOMPARE(reason, QStringLiteral("Vehicle is not available"));
    }
}

void VoiceCommandInterfaceTest::_testFutureActionRegistration()
{
    const VoiceCommandAction futureAction = static_cast<VoiceCommandAction>(250);
    const MissionIntent futureIntent = makeIntent(futureAction);
    expectLogMessage("VoiceCommand.Factory", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Unsupported voice command action: 250")));
    QVERIFY(!VoiceCommandFactory::create(futureIntent));
    verifyExpectedLogMessage();

    QVERIFY(!VoiceCommandFactory::registerBuilder(futureAction, {}));
    QVERIFY(VoiceCommandFactory::registerBuilder(
        futureAction, [](const MissionIntent&) { return std::make_unique<FutureCommand>(); }));
    QVERIFY(!VoiceCommandFactory::registerBuilder(
        futureAction, [](const MissionIntent&) { return std::make_unique<FutureCommand>(); }));
    auto command = VoiceCommandFactory::create(futureIntent);
    QVERIFY(command);
    QVERIFY(command->checkPreCondition(vehicle()));
    QVERIFY(command->execute(vehicle()));
    QVERIFY(command->checkPostCondition(vehicle()));
}

void VoiceCommandInterfaceTest::_testArmDisarmTransition()
{
    const MissionIntent armIntent = makeIntent(VoiceCommandAction::Arm, {}, vehicle()->id());
    auto arm = makeVoiceCommand(armIntent);
    QVERIFY(!arm->checkPreCondition(nullptr));
    QVERIFY(!arm->checkPostCondition(vehicle()));
    QVERIFY(arm->checkPreCondition(vehicle()));
    QVERIFY(arm->execute(vehicle()));
    QVERIFY(!arm->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(arm->checkPostCondition(vehicle()), 5000);
    QVERIFY(!arm->checkPreCondition(vehicle()));

    auto disarm = makeVoiceCommand(makeIntent(VoiceCommandAction::Disarm, {}, vehicle()->id()));
    QVERIFY(disarm->checkPreCondition(vehicle()));
    QVERIFY(!disarm->checkPostCondition(vehicle()));
    QVERIFY(disarm->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(disarm->checkPostCondition(vehicle()), 5000);
}

void VoiceCommandInterfaceTest::_testJustInTimePreconditions()
{
    auto wrongVehicle = makeVoiceCommand(makeIntent(VoiceCommandAction::Arm, {}, vehicle()->id() + 1));
    QVERIFY(!wrongVehicle->checkPreCondition(vehicle()));
    QVERIFY(!wrongVehicle->execute(vehicle()));

    auto takeoff = makeVoiceCommand(makeIntent(VoiceCommandAction::Takeoff));
    QVERIFY(!takeoff->checkPreCondition(vehicle()));
    QVERIFY(!takeoff->execute(vehicle()));
    QVERIFY(!takeoff->checkPostCondition(vehicle()));

    auto arm = makeVoiceCommand(makeIntent(VoiceCommandAction::Arm));
    QVERIFY(arm->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(arm->checkPostCondition(vehicle()), 5000);
    vehicle()->altitudeAMSL()->setRawValue(100.0);
    QVERIFY(takeoff->checkPreCondition(vehicle()));
    QVERIFY(!takeoff->checkPostCondition(vehicle()));

    auto move =
        makeVoiceCommand(makeIntent(VoiceCommandAction::Move, {{QStringLiteral("direction"), QStringLiteral("forward")},
                                                               {QStringLiteral("distance"), 5.0}}));
    QVERIFY(!move->checkPreCondition(vehicle()));
    QVERIFY(!move->execute(vehicle()));
}

void VoiceCommandInterfaceTest::_testGuidedChangeAckSelection()
{
    QCOMPARE(AckProbeCommand::guidedChangeAckCommand(nullptr), MAV_CMD_ENUM_END);
    QCOMPARE(AckProbeCommand::guidedChangeAckCommand(vehicle()), MAV_CMD_DO_REPOSITION);

    Vehicle apmVehicle(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_TYPE_QUADROTOR);
    QCOMPARE(AckProbeCommand::guidedChangeAckCommand(&apmVehicle), MAV_CMD_ENUM_END);
}

void VoiceCommandInterfaceTest::_testDispatchRollback()
{
    AckProbeCommand command;
    auto* target = vehicle();
    command.dispatched(target);
    command.watchForAck(target, MAV_CMD_DO_REPOSITION);
    QVERIFY(command.dispatchedTo(target));
    QVERIFY(!command.acknowledgedBy(target));

    command.resetDispatch();
    QVERIFY(!command.dispatchedTo(target));
    command.dispatched(target);
    QVERIFY(command.acknowledgedBy(target));
    emit target->mavCommandResult(target->id(), target->defaultComponentId(), MAV_CMD_DO_REPOSITION, MAV_RESULT_DENIED,
                                  Vehicle::MavCmdResultCommandResultOnly);
    QVERIFY(!command.isFailed(target));
}

void VoiceCommandInterfaceTest::_testAltitude()
{
    auto arm = makeVoiceCommand(makeIntent(VoiceCommandAction::Arm));
    QVERIFY(arm->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(arm->checkPostCondition(vehicle()), 5000);
    vehicle()->_setFlying(true);
    vehicle()->altitudeRelative()->setRawValue(5.0);
    QGeoCoordinate home(47.0, 8.0, 95.0);
    vehicle()->_setHomePosition(home);
    auto altitude =
        makeVoiceCommand(makeIntent(VoiceCommandAction::ChangeAltitude, {{QStringLiteral("altitude"), 10.0}}));
    QVERIFY(altitude->checkPreCondition(vehicle()));
    QVERIFY(altitude->execute(vehicle()));
    QVERIFY(!altitude->checkPostCondition(vehicle()));
    vehicle()->altitudeRelative()->setRawValue(qQNaN());
    QVERIFY(!altitude->checkPostCondition(vehicle()));
    vehicle()->altitudeRelative()->setRawValue(10.0);
    QVERIFY(!altitude->checkPostCondition(vehicle()));  // Telemetry alone cannot substitute for a PX4 ACK.
    Vehicle* currentVehicle = vehicle();
    emit currentVehicle->mavCommandResult(currentVehicle->id(), currentVehicle->defaultComponentId(),
                                          MAV_CMD_NAV_TAKEOFF, MAV_RESULT_ACCEPTED,
                                          Vehicle::MavCmdResultCommandResultOnly);
    QVERIFY(!altitude->checkPostCondition(vehicle()));
    emit currentVehicle->mavCommandResult(currentVehicle->id(), currentVehicle->defaultComponentId(),
                                          MAV_CMD_DO_REPOSITION, MAV_RESULT_ACCEPTED,
                                          Vehicle::MavCmdResultCommandResultOnly);
    QVERIFY(altitude->checkPostCondition(vehicle()));
    QVERIFY(altitude->isCompleted(vehicle()));
}

void VoiceCommandInterfaceTest::_testRejectedAltitudeAck()
{
    auto arm = makeVoiceCommand(makeIntent(VoiceCommandAction::Arm));
    QVERIFY(arm->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(arm->checkPostCondition(vehicle()), 5000);
    vehicle()->_setFlying(true);
    vehicle()->altitudeRelative()->setRawValue(5.0);
    QGeoCoordinate home(47.0, 8.0, 95.0);
    vehicle()->_setHomePosition(home);
    auto altitude =
        makeVoiceCommand(makeIntent(VoiceCommandAction::ChangeAltitude, {{QStringLiteral("altitude"), 10.0}}));
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Reposition .* command not supported")));
    QVERIFY(altitude->execute(vehicle()));
    vehicle()->altitudeRelative()->setRawValue(10.0);
    QTRY_VERIFY_WITH_TIMEOUT(altitude->isFailed(vehicle()), 3000);
    QVERIFY(!altitude->checkPostCondition(vehicle()));
}

void VoiceCommandInterfaceTest::_testHeadingAndMove()
{
    auto arm = makeVoiceCommand(makeIntent(VoiceCommandAction::Arm));
    QVERIFY(arm->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(arm->checkPostCondition(vehicle()), 5000);
    // Have MockLink report a sustained airborne state rather than only setting
    // Vehicle's flag (its next EXTENDED_SYS_STATE would otherwise reset it).
    vehicle()->sendMavCommand(vehicle()->defaultComponentId(), MAV_CMD_NAV_TAKEOFF, false, 0, 0, 0, 0, 0, 0, 5);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->flying(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->coordinate().isValid(), 10000);
    auto heading = makeVoiceCommand(makeIntent(VoiceCommandAction::ChangeHeading, {{QStringLiteral("heading"), 90.0}}));
    const QVariant originalHeading = vehicle()->heading()->rawValue();
    vehicle()->heading()->setRawValue(qQNaN());
    QVERIFY(!heading->checkPreCondition(vehicle()));
    vehicle()->heading()->setRawValue(originalHeading);
    QVERIFY(heading->checkPreCondition(vehicle()));
    // MockLink acknowledges DO_REPOSITION as unsupported; the reported heading
    // telemetry below tests the contract independently of its command support.
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Reposition .* command not supported")));
    QVERIFY(heading->execute(vehicle()));
    vehicle()->heading()->setRawValue(90.0);
    QVERIFY(!heading->checkPostCondition(vehicle()));
    Vehicle* currentVehicle = vehicle();
    emit currentVehicle->mavCommandResult(currentVehicle->id(), currentVehicle->defaultComponentId(),
                                          MAV_CMD_DO_REPOSITION, MAV_RESULT_ACCEPTED,
                                          Vehicle::MavCmdResultCommandResultOnly);
    QVERIFY(heading->checkPostCondition(vehicle()));

    auto move =
        makeVoiceCommand(makeIntent(VoiceCommandAction::Move, {{QStringLiteral("direction"), QStringLiteral("north")},
                                                               {QStringLiteral("distance"), 5.0},
                                                               {QStringLiteral("speed"), 2.0}}));
    QVERIFY(move->checkPreCondition(vehicle()));
    mockLink()->clearReceivedMavlinkMessageCounts();
    QVERIFY(move->execute(vehicle()));
    QVERIFY(!move->execute(vehicle()));
    QVERIFY(!move->checkPostCondition(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_SET_POSITION_TARGET_LOCAL_NED) >= 3,
                             1000);
    mavlink_message_t message{};
    QVERIFY(mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_SET_POSITION_TARGET_LOCAL_NED, message));
    mavlink_set_position_target_local_ned_t setpoint{};
    mavlink_msg_set_position_target_local_ned_decode(&message, &setpoint);
    QCOMPARE(setpoint.target_system, vehicle()->id());
    QCOMPARE(setpoint.coordinate_frame, static_cast<uint8_t>(MAV_FRAME_LOCAL_NED));
    QCOMPARE(setpoint.type_mask, static_cast<uint16_t>(0x0DC7));
    QVERIFY(std::abs(setpoint.vx - 2.0f) < 0.01f);
    QVERIFY(std::abs(setpoint.vy) < 0.01f);
    move.reset();

    auto defaultMove =
        makeVoiceCommand(makeIntent(VoiceCommandAction::Move, {{QStringLiteral("direction"), QStringLiteral("north")},
                                                               {QStringLiteral("distance"), 5.0}}));
    QVERIFY(defaultMove->checkPreCondition(vehicle()));
    mockLink()->clearReceivedMavlinkMessageCounts();
    QVERIFY(defaultMove->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(
        mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_SET_POSITION_TARGET_LOCAL_NED, message), 1000);
    mavlink_msg_set_position_target_local_ned_decode(&message, &setpoint);
    const double cruise = vehicle()->defaultCruiseSpeed();
    const double vehicleLimit = vehicle()->maximumHorizontalSpeedMultirotorMetersSecond();
    const double expectedSpeed = std::min(std::isfinite(cruise) && cruise > 0.0 ? cruise : 1.0,
                                          std::isfinite(vehicleLimit) && vehicleLimit > 0.0 ? vehicleLimit : 5.0);
    QVERIFY(std::abs(setpoint.vx - expectedSpeed) < 0.01);
    const double overVehicleLimit = (std::isfinite(vehicleLimit) && vehicleLimit > 0.0 ? vehicleLimit : 5.0) + 1.0;
    auto tooFastForVehicle =
        makeVoiceCommand(makeIntent(VoiceCommandAction::Move, {{QStringLiteral("direction"), QStringLiteral("north")},
                                                               {QStringLiteral("distance"), 5.0},
                                                               {QStringLiteral("speed"), overVehicleLimit}}));
    QVERIFY(!tooFastForVehicle);
    mockLink()->setArmed(false);
    QTRY_VERIFY_WITH_TIMEOUT(!vehicle()->armed(), 3000);
    QTRY_VERIFY_WITH_TIMEOUT(defaultMove->isFailed(vehicle()), 1000);
    QVERIFY(!defaultMove->isCompleted(vehicle()));
}

void VoiceCommandInterfaceTest::_testRejectedHeadingAck()
{
    auto arm = makeVoiceCommand(makeIntent(VoiceCommandAction::Arm));
    QVERIFY(arm->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(arm->checkPostCondition(vehicle()), 5000);
    vehicle()->sendMavCommand(vehicle()->defaultComponentId(), MAV_CMD_NAV_TAKEOFF, false, 0, 0, 0, 0, 0, 0, 5);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->flying(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->coordinate().isValid(), 10000);
    auto heading = makeVoiceCommand(makeIntent(VoiceCommandAction::ChangeHeading, {{QStringLiteral("heading"), 90.0}}));
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Reposition .* command not supported")));
    QVERIFY(heading->execute(vehicle()));
    vehicle()->heading()->setRawValue(90.0);
    QTRY_VERIFY_WITH_TIMEOUT(heading->isFailed(vehicle()), 3000);
    QVERIFY(!heading->checkPostCondition(vehicle()));
}

void VoiceCommandInterfaceTest::_testTakeoffAckBeforeClimb()
{
    auto arm = makeVoiceCommand(makeIntent(VoiceCommandAction::Arm));
    QVERIFY(arm->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(arm->checkPostCondition(vehicle()), 5000);
    vehicle()->altitudeAMSL()->setRawValue(100.0);
    auto takeoff = makeVoiceCommand(makeIntent(VoiceCommandAction::Takeoff));
    QVERIFY(takeoff->execute(vehicle()));
    QVERIFY(!takeoff->isCompleted(vehicle()));
    Vehicle* currentVehicle = vehicle();
    emit currentVehicle->mavCommandResult(currentVehicle->id(), currentVehicle->defaultComponentId(),
                                          MAV_CMD_NAV_TAKEOFF, MAV_RESULT_ACCEPTED,
                                          Vehicle::MavCmdResultCommandResultOnly);
    QVERIFY(takeoff->checkPostCondition(vehicle()));
    QVERIFY(!takeoff->isCompleted(vehicle()));  // The ACK initiates takeoff; altitude is still pending.
}

void VoiceCommandInterfaceTest::_testFlightModeActions()
{
    auto arm = makeVoiceCommand(makeIntent(VoiceCommandAction::Arm));
    QVERIFY(arm->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(arm->checkPostCondition(vehicle()), 5000);
    vehicle()->altitudeAMSL()->setRawValue(100.0);
    auto takeoff = makeVoiceCommand(makeIntent(VoiceCommandAction::Takeoff, {{VoiceCommandParam::altitude(), 10.0}}));
    QVERIFY(takeoff->execute(vehicle()));
    QVERIFY(!takeoff->checkPostCondition(vehicle()));
    vehicle()->_setFlying(true);
    QVERIFY(takeoff->checkPostCondition(vehicle()));
    vehicle()->altitudeRelative()->setRawValue(10.0);
    QVERIFY(!takeoff->isCompleted(vehicle()));  // Relative altitude alone is not the AMSL takeoff target.
    vehicle()->altitudeAMSL()->setRawValue(109.4);
    QVERIFY(!takeoff->isCompleted(vehicle()));
    vehicle()->altitudeAMSL()->setRawValue(109.6);
    QVERIFY(takeoff->isCompleted(vehicle()));

    auto rtl = makeVoiceCommand(makeIntent(VoiceCommandAction::ReturnToLaunch));
    QVERIFY(rtl->checkPreCondition(vehicle()));
    QVERIFY(rtl->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(rtl->checkPostCondition(vehicle()), 5000);

    auto land = makeVoiceCommand(makeIntent(VoiceCommandAction::Land));
    QVERIFY(land->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(land->checkPostCondition(vehicle()), 5000);

    // MockLink does not implement PX4's reposition command used by pauseVehicle().
    // Simulate the resulting flight-mode telemetry to exercise the post-condition.
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Reposition .* command not supported")));
    auto hold = makeVoiceCommand(makeIntent(VoiceCommandAction::Hold));
    QVERIFY(hold->execute(vehicle()));
    QVERIFY(!hold->checkPostCondition(vehicle()));
    vehicle()->setFlightMode(vehicle()->firmwarePlugin()->pauseFlightMode());
    QTRY_VERIFY_WITH_TIMEOUT(hold->checkPostCondition(vehicle()), 5000);
}

void VoiceCommandInterfaceTest::_testPreConditionReasons()
{
    QString reason;

    auto arm = makeVoiceCommand(makeIntent(VoiceCommandAction::Arm));
    QVERIFY(!arm->checkPreCondition(nullptr, &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is not available"));

    auto wrongVehicle = makeVoiceCommand(makeIntent(VoiceCommandAction::Arm, {}, vehicle()->id() + 1));
    reason.clear();
    QVERIFY(!wrongVehicle->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Target vehicle does not match active vehicle"));

    auto disarm = makeVoiceCommand(makeIntent(VoiceCommandAction::Disarm));
    reason.clear();
    QVERIFY(!disarm->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is already disarmed"));

    auto takeoff = makeVoiceCommand(makeIntent(VoiceCommandAction::Takeoff));
    reason.clear();
    QVERIFY(!takeoff->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is not armed"));

    auto land = makeVoiceCommand(makeIntent(VoiceCommandAction::Land));
    reason.clear();
    QVERIFY(!land->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is not armed"));

    auto hold = makeVoiceCommand(makeIntent(VoiceCommandAction::Hold));
    reason.clear();
    QVERIFY(!hold->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is not armed"));

    auto rtl = makeVoiceCommand(makeIntent(VoiceCommandAction::ReturnToLaunch));
    reason.clear();
    QVERIFY(!rtl->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is not armed"));

    auto altitude =
        makeVoiceCommand(makeIntent(VoiceCommandAction::ChangeAltitude, {{QStringLiteral("altitude"), 10.0}}));
    reason.clear();
    QVERIFY(!altitude->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is not armed"));

    auto heading = makeVoiceCommand(makeIntent(VoiceCommandAction::ChangeHeading, {{QStringLiteral("heading"), 90.0}}));
    reason.clear();
    QVERIFY(!heading->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is not armed"));

    auto move =
        makeVoiceCommand(makeIntent(VoiceCommandAction::Move, {{QStringLiteral("direction"), QStringLiteral("forward")},
                                                               {QStringLiteral("distance"), 5.0}}));
    reason.clear();
    QVERIFY(!move->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is not armed"));

    QVERIFY(arm->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(arm->checkPostCondition(vehicle()), 5000);

    reason.clear();
    QVERIFY(!arm->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is already armed"));

    reason.clear();
    QVERIFY(!land->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is not flying"));

    reason.clear();
    QVERIFY(!hold->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is not flying"));

    reason.clear();
    QVERIFY(!rtl->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is not flying"));

    reason.clear();
    QVERIFY(!move->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle is not flying"));

    vehicle()->altitudeAMSL()->setRawValue(qQNaN());
    reason.clear();
    QVERIFY(!takeoff->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle altitude telemetry is unavailable"));

    vehicle()->_setFlying(true);
    reason.clear();
    QVERIFY(!disarm->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Cannot disarm while vehicle is flying"));

    vehicle()->altitudeRelative()->setRawValue(qQNaN());
    reason.clear();
    QVERIFY(!altitude->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle relative altitude telemetry is unavailable"));

    vehicle()->heading()->setRawValue(qQNaN());
    reason.clear();
    QVERIFY(!heading->checkPreCondition(vehicle(), &reason));
    QCOMPARE(reason, QStringLiteral("Vehicle heading telemetry is unavailable"));
}

void VoiceCommandInterfaceTest::_testCancellationContract()
{
    auto arm = makeVoiceCommand(makeIntent(VoiceCommandAction::Arm));
    QVERIFY(arm->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(arm->checkPostCondition(vehicle()), 5000);
    arm->cancel(vehicle());

    vehicle()->altitudeAMSL()->setRawValue(100.0);
    auto takeoff = makeVoiceCommand(makeIntent(VoiceCommandAction::Takeoff, {{VoiceCommandParam::altitude(), 10.0}}));
    QVERIFY(takeoff->execute(vehicle()));
    vehicle()->_setFlying(true);
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Reposition .* command not supported")));
    mockLink()->clearReceivedMavlinkMessageCounts();
    takeoff->cancel(vehicle());
    QTRY_VERIFY_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_COMMAND_INT) +
                                     mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_COMMAND_LONG) >
                                 0,
                             1000);
    QTRY_VERIFY_WITH_TIMEOUT(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_REPOSITION),
                             3000);

    vehicle()->altitudeRelative()->setRawValue(5.0);
    QGeoCoordinate home(47.0, 8.0, 95.0);
    vehicle()->_setHomePosition(home);
    auto altitude =
        makeVoiceCommand(makeIntent(VoiceCommandAction::ChangeAltitude, {{QStringLiteral("altitude"), 15.0}}));
    QVERIFY(altitude->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_REPOSITION),
                             3000);
    mockLink()->clearReceivedMavlinkMessageCounts();
    altitude->cancel(vehicle());
    QTRY_VERIFY_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_COMMAND_INT) +
                                     mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_COMMAND_LONG) >
                                 0,
                             1000);
    QTRY_VERIFY_WITH_TIMEOUT(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_REPOSITION),
                             3000);

    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->coordinate().isValid(), 10000);
    auto heading = makeVoiceCommand(makeIntent(VoiceCommandAction::ChangeHeading, {{QStringLiteral("heading"), 90.0}}));
    QVERIFY(heading->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_REPOSITION),
                             3000);
    mockLink()->clearReceivedMavlinkMessageCounts();
    heading->cancel(vehicle());
    QTRY_VERIFY_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_COMMAND_INT) +
                                     mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_COMMAND_LONG) >
                                 0,
                             1000);
    QTRY_VERIFY_WITH_TIMEOUT(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_REPOSITION),
                             3000);

    // Safety maneuvers (Land / RTL) must not issue pauseVehicle() when cancelled.
    auto land = makeVoiceCommand(makeIntent(VoiceCommandAction::Land));
    QVERIFY(land->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(land->checkPostCondition(vehicle()), 5000);
    mockLink()->clearReceivedMavlinkMessageCounts();
    land->cancel(vehicle());
    QCOMPARE(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_COMMAND_INT), 0);
    QCOMPARE(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_COMMAND_LONG), 0);

    auto rtl = makeVoiceCommand(makeIntent(VoiceCommandAction::ReturnToLaunch));
    QVERIFY(rtl->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(rtl->checkPostCondition(vehicle()), 5000);
    mockLink()->clearReceivedMavlinkMessageCounts();
    rtl->cancel(vehicle());
    QCOMPARE(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_COMMAND_INT), 0);
    QCOMPARE(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_COMMAND_LONG), 0);

    auto move =
        makeVoiceCommand(makeIntent(VoiceCommandAction::Move, {{QStringLiteral("direction"), QStringLiteral("north")},
                                                               {QStringLiteral("distance"), 5.0},
                                                               {QStringLiteral("speed"), 2.0}}));
    QVERIFY(move->execute(vehicle()));
    QTRY_VERIFY_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_SET_POSITION_TARGET_LOCAL_NED) >= 1,
                             1000);
    move->cancel(vehicle());
    mockLink()->clearReceivedMavlinkMessageCounts();
    QVERIFY(!move->isCompleted(vehicle()));
    QCOMPARE(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_SET_POSITION_TARGET_LOCAL_NED), 0);
    move.reset();
}

UT_REGISTER_TEST(VoiceCommandInterfaceTest, TestLabel::Unit, TestLabel::Vehicle)
