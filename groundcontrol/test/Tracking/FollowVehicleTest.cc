#include "FollowVehicleTest.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QTimer>
#include <QtTest/QTest>

#include "DetectionController.h"
#include "Fact.h"
#include "FirmwarePlugin.h"
#include "FollowVehicle.h"
#include "MAVLinkLib.h"
#include "ObjectSelection.h"
#include "ParameterManager.h"
#include "TargetFollower.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"
#include "VoiceCommandManager.h"

using EndReason = TargetFollower::EndReason;
using Mode = FollowVehicleStatus::Mode;
using State = TargetFollower::State;

namespace {

constexpr int kTargetId = 1;
constexpr uint32_t kVelocityId = MAVLINK_MSG_ID_SET_POSITION_TARGET_LOCAL_NED;
constexpr uint32_t kModeId = MAVLINK_MSG_ID_SET_MODE;
const QRectF kStartBox(0.45, 0.4, 0.1, 0.2);
const QRectF kFarBoxOnTheRight(0.7, 0.45, 0.05, 0.1);

/// Lets the voice command manager execute a command as if it had been spoken and approved.
void approveVoiceCommand(const MissionIntent& intent)
{
    VoiceCommandManager* const manager = VoiceCommandManager::instance();
    IntentParseResult result;
    result.success = true;
    result.intents = {intent};
    QVERIFY(QMetaObject::invokeMethod(manager, "_onIntentParsingFinished", Qt::DirectConnection,
                                      Q_ARG(IntentParseResult, result)));
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Confirming);
    manager->approvePendingCommand();
}

}  // namespace

void FollowVehicleTest::init()
{
    setWaitForParameters(true);
    VehicleTest::init();
    if (!vehicle()) {
        return;
    }
    // The build does not contain the schemas for the metadata of the vehicle.
    ignoreLogMessage("ComponentInformation.CompInfoGeneral", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Metadata json schema validation failed:")));
    ignoreLogMessage("ComponentInformation.CompInfoParam", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Metadata json schema validation failed:")));
    // The computer has no pressure sensor.
    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("[Pp]ressure")));
    // MockLink does not know the command that PX4 uses for Hold requests by voice.
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Reposition .* command not supported")));
    _sent.clear();
    _selection = std::make_unique<ObjectSelection>();
    _followVehicle = std::make_unique<FollowVehicle>();
    _follower = std::make_unique<TargetFollower>(_followVehicle.get(), _selection.get());
    _follower->setDetectionRunning(true);

    _video = std::make_unique<QTimer>();
    const auto showBox = [this]() {
        const QRectF box = _follower->state() == State::Following ? kFarBoxOnTheRight : kStartBox;
        _selection->setObjects({{kTargetId, 0, 0.9f, box, false}}, {QStringLiteral("person")});
    };
    (void) connect(_video.get(), &QTimer::timeout, this, showBox);
    _video->start(50);
    showBox();
    _selection->toggle(kTargetId);
}

void FollowVehicleTest::cleanup()
{
    VoiceCommandManager::instance()->resetSession();
    _video.reset();
    _follower.reset();
    _followVehicle.reset();
    _selection.reset();
    VehicleTest::cleanup();
}

void FollowVehicleTest::_takeOff()
{
    vehicle()->sendMavCommand(vehicle()->defaultComponentId(), MAV_CMD_NAV_TAKEOFF, false, 0, 0, 0, 0, 0, 0, 5);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->flying() && vehicle()->armed(), TestTimeout::mediumMs());
    vehicle()->setFlightMode(vehicle()->pauseFlightMode());
    QTRY_COMPARE_WITH_TIMEOUT(_followVehicle->status().mode, Mode::Hold, TestTimeout::mediumMs());
    QTRY_VERIFY2_WITH_TIMEOUT(_follower->canStart(), qPrintable(_follower->startProblem()), TestTimeout::mediumMs());
}

void FollowVehicleTest::_recordMessages()
{
    (void) connect(mockLink(), &MockLink::writeBytesQueuedSignal, this, [this](const QByteArray& bytes) {
        mavlink_message_t buffer{};
        mavlink_status_t status{};
        mavlink_message_t message{};
        for (const char byte : bytes) {
            if (mavlink_frame_char_buffer(&buffer, &status, static_cast<uint8_t>(byte), &message, nullptr) !=
                MAVLINK_FRAMING_OK) {
                continue;
            }
            if (message.msgid == kVelocityId) {
                mavlink_set_position_target_local_ned_t target{};
                mavlink_msg_set_position_target_local_ned_decode(&message, &target);
                const bool isZero =
                    target.vx == 0.0f && target.vy == 0.0f && target.vz == 0.0f && target.yaw_rate == 0.0f;
                _sent.append({kVelocityId, target.coordinate_frame, 0, isZero});
            } else if (message.msgid == kModeId) {
                _sent.append({kModeId, 0, mavlink_msg_set_mode_get_custom_mode(&message), false});
            }
        }
    });
}

void FollowVehicleTest::_startFollowing()
{
    _takeOff();
    if (QTest::currentTestFailed()) {
        return;
    }
    _recordMessages();
    QVERIFY(_follower->start(kTargetId, vehicle()->id()));
    QTRY_COMPARE_WITH_TIMEOUT(_follower->state(), State::Following, TestTimeout::mediumMs());
    QCOMPARE(vehicle()->flightMode(), QStringLiteral("Offboard"));
    QTRY_VERIFY_WITH_TIMEOUT(!_sent.last().isZero, TestTimeout::mediumMs());
}

void FollowVehicleTest::_testStatus()
{
    FollowVehicleStatus status = _followVehicle->status();
    QCOMPARE(status.id, vehicle()->id());
    QVERIFY(status.connected);
    QVERIFY(status.active);
    QVERIFY(status.supported);
    QVERIFY(!status.flying);
    QVERIFY(!status.voiceCommandRunning);
    QCOMPARE(status.connectionLossAction, 0);
    QVERIFY(!_follower->startWarning().isEmpty());

    _takeOff();
    if (QTest::currentTestFailed()) {
        return;
    }
    status = _followVehicle->status();
    QVERIFY(status.flying);
    QVERIFY(!status.batteryLow);
    QVERIFY(status.position.isValid());
    QCOMPARE_LT(status.heartbeatAgeMs, 2000);
    QCOMPARE_LT(qAbs(status.altitude - 5.0), 0.01);

    vehicle()->setFlightMode(QStringLiteral("Position"));
    QTRY_COMPARE_WITH_TIMEOUT(_followVehicle->status().mode, Mode::Position, TestTimeout::mediumMs());
    vehicle()->setFlightMode(vehicle()->firmwarePlugin()->rtlFlightMode());
    QTRY_COMPARE_WITH_TIMEOUT(_followVehicle->status().mode, Mode::Other, TestTimeout::mediumMs());
    _followVehicle->requestOffboard();
    QTRY_COMPARE_WITH_TIMEOUT(_followVehicle->status().mode, Mode::Offboard, TestTimeout::mediumMs());

    // MockLink reports a low battery after some time. Reported here to save that time.
    mavlink_message_t message{};
    uint16_t voltages[10] = {};
    uint16_t extraVoltages[4] = {};
    (void) mavlink_msg_battery_status_pack_chan(
        static_cast<uint8_t>(vehicle()->id()), static_cast<uint8_t>(vehicle()->defaultComponentId()),
        mockLink()->outgoingMavlinkChannel(), &message, 1, MAV_BATTERY_FUNCTION_ALL, MAV_BATTERY_TYPE_LIPO, 2100,
        voltages, 600, 100, -1, 15, 100, MAV_BATTERY_CHARGE_STATE_LOW, extraVoltages, 0, 0);
    mockLink()->respondWithMavlinkMessage(message);
    QTRY_VERIFY_WITH_TIMEOUT(_followVehicle->status().batteryLow, TestTimeout::shortMs());
}

void FollowVehicleTest::_testVelocityMessage()
{
    mockLink()->clearReceivedMavlinkMessageCounts();
    _followVehicle->sendVelocity(1.5, -0.25, 0.5);
    mavlink_message_t message{};
    QTRY_VERIFY_WITH_TIMEOUT(mockLink()->lastReceivedMavlinkMessage(kVelocityId, message), TestTimeout::shortMs());
    mavlink_set_position_target_local_ned_t target{};
    mavlink_msg_set_position_target_local_ned_decode(&message, &target);
    QCOMPARE(target.target_system, vehicle()->id());
    QCOMPARE(target.target_component, vehicle()->defaultComponentId());
    QCOMPARE(target.coordinate_frame, static_cast<uint8_t>(MAV_FRAME_BODY_NED));
    QCOMPARE(target.type_mask, static_cast<uint16_t>(0x05C7));
    QCOMPARE(target.vx, 1.5f);
    QCOMPARE(target.vy, 0.0f);
    QCOMPARE(target.vz, -0.25f);
    QCOMPARE(target.yaw_rate, 0.5f);
}

void FollowVehicleTest::_testStopSendsHold()
{
    _startFollowing();
    if (QTest::currentTestFailed()) {
        return;
    }
    _follower->stop();
    QTRY_COMPARE_WITH_TIMEOUT(_follower->state(), State::Idle, TestTimeout::mediumMs());
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->flightMode(), vehicle()->pauseFlightMode(), TestTimeout::mediumMs());

    const qsizetype sent = _sent.size();
    QVERIFY(!QTest::qWaitFor([&]() { return _sent.size() != sent; }, 1500));
}

void FollowVehicleTest::_testOperatorMode_data()
{
    QTest::addColumn<QString>("mode");
    QTest::newRow("return") << QStringLiteral("Return");
    QTest::newRow("land") << QStringLiteral("Land");
    QTest::newRow("position") << QStringLiteral("Position");
}

void FollowVehicleTest::_testOperatorMode()
{
    QFETCH(QString, mode);

    _startFollowing();
    if (QTest::currentTestFailed()) {
        return;
    }
    vehicle()->setFlightMode(mode);
    QTRY_COMPARE_WITH_TIMEOUT(_follower->state(), State::Idle, TestTimeout::mediumMs());
    QCOMPARE(_follower->endReason(), EndReason::ModeChanged);
    QCOMPARE(vehicle()->flightMode(), mode);

    // The last mode request is the one of the operator, and nothing follows.
    const qsizetype sent = _sent.size();
    QVERIFY(!QTest::qWaitFor([&]() { return _sent.size() != sent; }, 1500));
    QCOMPARE(vehicle()->flightMode(), mode);
    QCOMPARE(std::count_if(_sent.cbegin(), _sent.cend(), [](const auto& message) { return message.id == kModeId; }),
             2);  // Offboard and the operator's mode
}

void FollowVehicleTest::_testVoiceCommand_data()
{
    QTest::addColumn<VoiceCommandAction>("action");
    QTest::addColumn<QVariantMap>("parameters");
    QTest::addColumn<QString>("finalMode");
    QTest::newRow("land") << VoiceCommandAction::Land << QVariantMap() << QStringLiteral("Land");
    QTest::newRow("return") << VoiceCommandAction::ReturnToLaunch << QVariantMap() << QStringLiteral("Return");
    QTest::newRow("hold") << VoiceCommandAction::Hold << QVariantMap() << QStringLiteral("Hold");
    QTest::newRow("move") << VoiceCommandAction::Move
                          << QVariantMap{{VoiceCommandParam::direction(), QStringLiteral("north")},
                                         {VoiceCommandParam::distance(), 5.0}}
                          << QStringLiteral("Offboard");
}

void FollowVehicleTest::_testVoiceCommand()
{
    QFETCH(VoiceCommandAction, action);
    QFETCH(QVariantMap, parameters);
    QFETCH(QString, finalMode);

    _startFollowing();
    if (QTest::currentTestFailed()) {
        return;
    }
    MissionIntent intent;
    intent.action = action;
    intent.parameters = parameters;
    const qsizetype sentBefore = _sent.size();
    approveVoiceCommand(intent);
    if (QTest::currentTestFailed()) {
        return;
    }

    // Following has ended with Hold before the voice command sends anything.
    QCOMPARE(_follower->state(), State::Idle);
    QCOMPARE(_follower->endReason(), EndReason::VoiceCommand);
    QVERIFY(!_follower->canStart());
    QTRY_COMPARE_GE_WITH_TIMEOUT(_sent.size(), sentBefore + 2, TestTimeout::shortMs());
    qsizetype hold = sentBefore;
    while (hold < _sent.size() && _sent[hold].id != kModeId) {
        ++hold;
    }
    QCOMPARE_LT(hold, _sent.size());
    QVERIFY(_sent[hold - 1].isZero);
    uint8_t baseMode = 0;
    uint32_t holdMode = 0;
    QVERIFY(vehicle()->firmwarePlugin()->setFlightMode(vehicle()->pauseFlightMode(), &baseMode, &holdMode));
    QCOMPARE(_sent[hold].mode, holdMode);

    // The voice command decides the final state.
    const bool isMove = action == VoiceCommandAction::Move;
    if (isMove) {
        QTRY_COMPARE_WITH_TIMEOUT(vehicle()->flightMode(), QStringLiteral("Hold"), TestTimeout::mediumMs());
    }
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->flightMode(), finalMode, TestTimeout::mediumMs());
    QVERIFY(!QTest::qWaitFor([&]() { return vehicle()->flightMode() != finalMode; }, 1500));
    int modeRequests = 0;
    for (qsizetype i = hold + 1; i < _sent.size(); ++i) {
        if (_sent[i].id == kModeId) {
            ++modeRequests;
            QCOMPARE_NE(_sent[i].mode, holdMode);
        } else {
            // Only the move command sends velocities. It uses another frame than following.
            QVERIFY(isMove);
            QCOMPARE(_sent[i].frame, static_cast<uint8_t>(MAV_FRAME_LOCAL_NED));
        }
    }
    QCOMPARE(modeRequests, action == VoiceCommandAction::Hold ? 0 : 1);
}

void FollowVehicleTest::_testVoiceCommandForDetection()
{
    if (!DetectionController::supported()) {
        QSKIP("This build rejects the command before it can be approved");
    }
    _startFollowing();
    if (QTest::currentTestFailed()) {
        return;
    }
    // The command fails, because there is no user interface with object detection in this test. It must not end
    // following in any case, neither when it is approved nor when it is executed.
    approveVoiceCommand({VoiceCommandAction::StartDetection, {}, -1, {}});
    if (QTest::currentTestFailed()) {
        return;
    }
    const VoiceCommandManager* const manager = VoiceCommandManager::instance();
    QCOMPARE(manager->sessionState(), VoiceCommandManager::SessionState::Executing);
    QVERIFY(_follower->active());
    QTRY_COMPARE_WITH_TIMEOUT(manager->sessionState(), VoiceCommandManager::SessionState::Idle, TestTimeout::shortMs());
    QCOMPARE(_follower->state(), State::Following);

    // Following can only be started by the command for it, not by a button while another command is running.
    _follower->stop();
    QTRY_VERIFY2_WITH_TIMEOUT(_follower->canStart(), qPrintable(_follower->startProblem()), TestTimeout::mediumMs());
    approveVoiceCommand({VoiceCommandAction::StartDetection, {}, -1, {}});
    QVERIFY(_followVehicle->status().voiceCommandRunning);
    VoiceCommandManager::instance()->resetSession();
    approveVoiceCommand({VoiceCommandAction::StartTracking, {}, -1, {}});
    QVERIFY(!_followVehicle->status().voiceCommandRunning);
}

void FollowVehicleTest::_testConnectionLost()
{
    _startFollowing();
    if (QTest::currentTestFailed()) {
        return;
    }
    simulateCommLoss(true);
    QTRY_COMPARE_WITH_TIMEOUT(_follower->state(), State::Idle, TestTimeout::longMs());
    QCOMPARE(_follower->endReason(), EndReason::ConnectionLost);
    QVERIFY(_sent.last().isZero);

    // The connection is back, and the vehicle is still in Offboard mode.
    const qsizetype sent = _sent.size();
    simulateCommLoss(false);
    QTRY_VERIFY_WITH_TIMEOUT(!vehicle()->vehicleLinkManager()->communicationLost(), TestTimeout::longMs());
    QVERIFY(!QTest::qWaitFor([&]() { return _sent.size() != sent; }, 1500));
    QCOMPARE(_follower->state(), State::Idle);
}

void FollowVehicleTest::_testVehicleRemoved()
{
    _startFollowing();
    if (QTest::currentTestFailed()) {
        return;
    }
    _disconnectMockLink();
    QTRY_COMPARE_WITH_TIMEOUT(_follower->state(), State::Idle, TestTimeout::mediumMs());
    QVERIFY(_follower->endedByProblem());
    QCOMPARE(_followVehicle->status().id, 0);
    QTRY_COMPARE_WITH_TIMEOUT(_follower->startProblem(), QStringLiteral("No connected vehicle"),
                              TestTimeout::shortMs());
}

UT_REGISTER_TEST(FollowVehicleTest, TestLabel::Integration, TestLabel::Vehicle)
