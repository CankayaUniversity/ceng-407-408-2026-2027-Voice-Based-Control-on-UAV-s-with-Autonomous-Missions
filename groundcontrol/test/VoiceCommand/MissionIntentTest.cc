#include "MissionIntentTest.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>

#include "MissionIntent.h"

void MissionIntentTest::_testActionMetadataAndClassification()
{
    const QList<QPair<VoiceCommandAction, QString>> atomicActions{
        {VoiceCommandAction::Arm, QStringLiteral("Arm")},
        {VoiceCommandAction::Disarm, QStringLiteral("Disarm")},
        {VoiceCommandAction::Takeoff, QStringLiteral("Takeoff")},
        {VoiceCommandAction::Land, QStringLiteral("Land")},
        {VoiceCommandAction::Hold, QStringLiteral("Hold")},
        {VoiceCommandAction::ReturnToLaunch, QStringLiteral("ReturnToLaunch")},
        {VoiceCommandAction::ChangeAltitude, QStringLiteral("ChangeAltitude")},
        {VoiceCommandAction::ChangeHeading, QStringLiteral("ChangeHeading")},
        {VoiceCommandAction::Move, QStringLiteral("Move")},
        {VoiceCommandAction::EmergencyStop, QStringLiteral("EmergencyStop")},
        {VoiceCommandAction::StartDetection, QStringLiteral("StartDetection")},
        {VoiceCommandAction::StopDetection, QStringLiteral("StopDetection")},
        {VoiceCommandAction::StopTracking, QStringLiteral("StopTracking")},
    };

    for (const auto& [action, expectedName] : atomicActions) {
        QVERIFY2(isAtomicAction(action), qPrintable(expectedName));
        QVERIFY2(!isCompositeGoalAction(action), qPrintable(expectedName));
        QCOMPARE(voiceCommandActionKind(action), VoiceCommandActionKind::Atomic);
        QCOMPARE(voiceCommandActionName(action), expectedName);

        const VoiceCommandActionMetadata& meta = voiceCommandActionMetadata(action);
        QCOMPARE(meta.action, action);
        QCOMPARE(meta.kind, VoiceCommandActionKind::Atomic);
        QCOMPARE(QString(meta.name), expectedName);
        QVERIFY(!meta.defaultDisplaySummary.isEmpty());

        const std::optional<VoiceCommandAction> parsed = voiceCommandActionFromName(expectedName);
        QVERIFY(parsed.has_value());
        QCOMPARE(*parsed, action);

        MissionIntent intent;
        intent.action = action;
        QVERIFY(intent.isAtomic());
        QVERIFY(!intent.isCompositeGoal());
    }

    const QList<QPair<VoiceCommandAction, QString>> compositeGoals{
        {VoiceCommandAction::Orbit, QStringLiteral("Orbit")},
        {VoiceCommandAction::GotoWaypoint, QStringLiteral("GotoWaypoint")},
        {VoiceCommandAction::StartTracking, QStringLiteral("StartTracking")},
    };

    for (const auto& [action, expectedName] : compositeGoals) {
        QVERIFY2(!isAtomicAction(action), qPrintable(expectedName));
        QVERIFY2(isCompositeGoalAction(action), qPrintable(expectedName));
        QCOMPARE(voiceCommandActionKind(action), VoiceCommandActionKind::CompositeGoal);
        QCOMPARE(voiceCommandActionName(action), expectedName);

        const VoiceCommandActionMetadata& meta = voiceCommandActionMetadata(action);
        QCOMPARE(meta.action, action);
        QCOMPARE(meta.kind, VoiceCommandActionKind::CompositeGoal);
        QCOMPARE(QString(meta.name), expectedName);
        QVERIFY(!meta.defaultDisplaySummary.isEmpty());

        const std::optional<VoiceCommandAction> parsed = voiceCommandActionFromName(expectedName);
        QVERIFY(parsed.has_value());
        QCOMPARE(*parsed, action);

        MissionIntent intent;
        intent.action = action;
        QVERIFY(!intent.isAtomic());
        QVERIFY(intent.isCompositeGoal());
    }

    QVERIFY(!voiceCommandActionFromName(QStringLiteral("")).has_value());
    QVERIFY(!voiceCommandActionFromName(QStringLiteral("StartSurveillance")).has_value());
    QVERIFY(!voiceCommandActionFromName(QStringLiteral("ScanArea")).has_value());
    QVERIFY(!voiceCommandActionFromName(QStringLiteral("SetTargetClass")).has_value());
    QVERIFY(!voiceCommandActionFromName(QStringLiteral("Geofence")).has_value());
    QVERIFY(!voiceCommandActionFromName(QStringLiteral("arm")).has_value());
}

void MissionIntentTest::_testStandardParameterKeys()
{
    const QStringList& keys = VoiceCommandParam::supportedKeys();
    QCOMPARE(keys.size(), 5);
    QVERIFY(keys.contains(VoiceCommandParam::altitude()));
    QVERIFY(keys.contains(VoiceCommandParam::distance()));
    QVERIFY(keys.contains(VoiceCommandParam::direction()));
    QVERIFY(keys.contains(VoiceCommandParam::speed()));
    QVERIFY(keys.contains(VoiceCommandParam::heading()));

    QVERIFY(VoiceCommandParam::isSupportedKey(QStringLiteral("altitude")));
    QVERIFY(VoiceCommandParam::isSupportedKey(QStringLiteral("distance")));
    QVERIFY(VoiceCommandParam::isSupportedKey(QStringLiteral("direction")));
    QVERIFY(VoiceCommandParam::isSupportedKey(QStringLiteral("speed")));
    QVERIFY(VoiceCommandParam::isSupportedKey(QStringLiteral("heading")));

    QVERIFY(!VoiceCommandParam::isSupportedKey(QStringLiteral("targetVehicleId")));
    QVERIFY(!VoiceCommandParam::isSupportedKey(QStringLiteral("formation")));
    QVERIFY(!VoiceCommandParam::isSupportedKey(QStringLiteral("swarmMode")));
    QVERIFY(!VoiceCommandParam::isSupportedKey(QStringLiteral("targetClass")));
    QVERIFY(!VoiceCommandParam::isSupportedKey(QStringLiteral("")));
}

void MissionIntentTest::_testEqualityAndAggregateInit()
{
    const MissionIntent positional{
        VoiceCommandAction::Move,
        {{VoiceCommandParam::direction(), QStringLiteral("forward")}, {VoiceCommandParam::distance(), 15.0}},
        3,
        QStringLiteral("Move forward 15 m")};
    const MissionIntent designated{
        .action = VoiceCommandAction::Move,
        .parameters = {{VoiceCommandParam::direction(), QStringLiteral("forward")},
                       {VoiceCommandParam::distance(), 15.0}},
        .targetVehicleId = 3,
        .displaySummary = QStringLiteral("Move forward 15 m"),
    };
    QCOMPARE(positional, designated);

    MissionIntent differentAction = designated;
    differentAction.action = VoiceCommandAction::Orbit;
    QVERIFY(differentAction != designated);

    MissionIntent differentParams = designated;
    differentParams.parameters.insert(VoiceCommandParam::speed(), 4.0);
    QVERIFY(differentParams != designated);

    MissionIntent differentVehicle = designated;
    differentVehicle.targetVehicleId = 5;
    QVERIFY(differentVehicle != designated);

    MissionIntent differentSummary = designated;
    differentSummary.displaySummary = QStringLiteral("Other");
    QVERIFY(differentSummary != designated);

    const IntentParseResult r1{true, QStringLiteral("orbit"), {designated}, QString(), 0.92f, 12};
    const IntentParseResult r2{true, QStringLiteral("orbit"), {positional}, QString(), 0.92f, 12};
    QCOMPARE(r1, r2);
}

void MissionIntentTest::_testJsonSerializationRoundTrip()
{
    const QList<MissionIntent> cases{
        {
            .action = VoiceCommandAction::Move,
            .parameters = {{VoiceCommandParam::direction(), QStringLiteral("north")},
                           {VoiceCommandParam::distance(), 25.0},
                           {VoiceCommandParam::speed(), 5.0}},
            .targetVehicleId = 2,
            .displaySummary = QStringLiteral("Move north 25 m at 5 m/s"),
        },
        {
            .action = VoiceCommandAction::Orbit,
            .parameters = {{VoiceCommandParam::altitude(), 20.0},
                           {VoiceCommandParam::distance(), 15.0},
                           {VoiceCommandParam::speed(), 3.0}},
            .targetVehicleId = -1,
            .displaySummary = QStringLiteral("Orbit at 20 m"),
        },
        {
            .action = VoiceCommandAction::GotoWaypoint,
            .parameters = {{VoiceCommandParam::altitude(), 30.0}, {VoiceCommandParam::heading(), 180.0}},
            .targetVehicleId = 7,
            .displaySummary = QStringLiteral("Go to waypoint"),
        },
        {
            .action = VoiceCommandAction::EmergencyStop,
            .parameters = {},
            .targetVehicleId = 1,
            .displaySummary = QStringLiteral("Emergency stop"),
        },
    };

    for (const MissionIntent& original : cases) {
        const QJsonObject json = original.toJson();
        QCOMPARE(json.value(QStringLiteral("action")).toString(), voiceCommandActionName(original.action));
        QCOMPARE(json.value(QStringLiteral("targetVehicleId")).toInt(), original.targetVehicleId);
        QVERIFY(!json.value(QStringLiteral("parameters")).toObject().contains(QStringLiteral("targetVehicleId")));

        const std::optional<MissionIntent> restored = MissionIntent::fromJson(json);
        QVERIFY(restored.has_value());
        QCOMPARE(*restored, original);
    }

    const QJsonObject minimal{{QStringLiteral("action"), QStringLiteral("EmergencyStop")}};
    const std::optional<MissionIntent> minimalParsed = MissionIntent::fromJson(minimal);
    QVERIFY(minimalParsed.has_value());
    QCOMPARE(minimalParsed->action, VoiceCommandAction::EmergencyStop);
    QVERIFY(minimalParsed->parameters.isEmpty());
    QCOMPARE(minimalParsed->targetVehicleId, -1);
    QCOMPARE(minimalParsed->displaySummary, QString());
}

void MissionIntentTest::_testJsonDeserializationRejection()
{
    QVERIFY(!MissionIntent::fromJson(QJsonObject{}).has_value());
    QVERIFY(!MissionIntent::fromJson(QJsonObject{{QStringLiteral("action"), 123}}).has_value());
    QVERIFY(!MissionIntent::fromJson(QJsonObject{{QStringLiteral("action"), QStringLiteral("StartSurveillance")}})
                 .has_value());

    QVERIFY(!MissionIntent::fromJson(QJsonObject{
                                         {QStringLiteral("action"), QStringLiteral("Hold")},
                                         {QStringLiteral("parameters"), QJsonArray{1, 2}},
                                     })
                 .has_value());

    QVERIFY(!MissionIntent::fromJson(
                 QJsonObject{
                     {QStringLiteral("action"), QStringLiteral("Orbit")},
                     {QStringLiteral("parameters"), QJsonObject{{QStringLiteral("targetVehicleId"), 2}}},
                 })
                 .has_value());

    QVERIFY(!MissionIntent::fromJson(QJsonObject{
                                         {QStringLiteral("action"), QStringLiteral("GotoWaypoint")},
                                         {QStringLiteral("targetVehicleId"), QStringLiteral("2")},
                                     })
                 .has_value());

    QVERIFY(!MissionIntent::fromJson(QJsonObject{
                                         {QStringLiteral("action"), QStringLiteral("GotoWaypoint")},
                                         {QStringLiteral("targetVehicleId"), true},
                                     })
                 .has_value());

    QVERIFY(!MissionIntent::fromJson(QJsonObject{
                                         {QStringLiteral("action"), QStringLiteral("GotoWaypoint")},
                                         {QStringLiteral("targetVehicleId"), 1.5},
                                     })
                 .has_value());

    QVERIFY(!MissionIntent::fromJson(QJsonObject{
                                         {QStringLiteral("action"), QStringLiteral("Arm")},
                                         {QStringLiteral("displaySummary"), 42},
                                     })
                 .has_value());
}

UT_REGISTER_TEST(MissionIntentTest, TestLabel::Unit, TestLabel::Utilities)
