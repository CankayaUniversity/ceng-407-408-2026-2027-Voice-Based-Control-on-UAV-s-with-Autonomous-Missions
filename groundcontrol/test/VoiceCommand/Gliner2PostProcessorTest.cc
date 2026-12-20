#include "Gliner2PostProcessorTest.h"

#include <cmath>
#include <limits>

#include "NLU/Gliner2PostProcessor.h"
#include "NLU/SlotNormalizer.h"

namespace {

VehicleStateSnapshot makeVehicleState(int vehicleId = 1)
{
    VehicleStateSnapshot state;
    state.isConnected = true;
    state.isArmed = true;
    state.isFlying = true;
    state.currentAltitudeM = 15.0;
    state.vehicleId = vehicleId;
    return state;
}

GlinerClauseOutput makeOutput(const QString& intentLabel, float score, const QList<GlinerSpanCandidate>& spans = {})
{
    return GlinerClauseOutput{
        .intentScores = {{.label = intentLabel, .score = score}},
        .spans = spans,
    };
}

}  // namespace

void Gliner2PostProcessorTest::_testParseNumberDigitsAndWords()
{
    // Numeric literals with . or , decimals, negative sign, surrounding unit words, and Unicode digits.
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("12.5")).value(), 12.5);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("12,5")).value(), 12.5);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("-5")).value(), -5.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("20 metre")).value(), 20.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("5 m/s")).value(), 5.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("90°")).value(), 90.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("15 meters")).value(), 15.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("2 buçuk")).value(), 2.5);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("\u0662\u0665")).value(), 25.0);  // Arabic-Indic ٢٥

    // English number words.
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("zero")).value(), 0.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("nineteen")).value(), 19.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("twenty five")).value(), 25.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("twenty-five")).value(), 25.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("one hundred twenty")).value(), 120.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("one hundred and twenty")).value(), 120.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("two thousand five hundred")).value(), 2500.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("two and a half")).value(), 2.5);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("twelve point five")).value(), 12.5);

    // Turkish number words.
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("sıfır")).value(), 0.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("SIFIR")).value(), 0.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("yirmi beş")).value(), 25.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("iki buçuk")).value(), 2.5);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("on iki virgül beş")).value(), 12.5);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("yüz elli")).value(), 150.0);
    QCOMPARE(SlotNormalizer::parseNumber(QStringLiteral("bin iki yüz")).value(), 1200.0);

    // Invalid inputs.
    QVERIFY(!SlotNormalizer::parseNumber(QStringLiteral("")).has_value());
    QVERIFY(!SlotNormalizer::parseNumber(QStringLiteral("hello world")).has_value());
    QVERIFY(!SlotNormalizer::parseNumber(QStringLiteral("1.2.3")).has_value());
}

void Gliner2PostProcessorTest::_testParseDistanceSpeedHeading()
{
    // Distance conversions to meters.
    QCOMPARE(SlotNormalizer::parseDistanceMeters(QStringLiteral("20 m")).value(), 20.0);
    QCOMPARE(SlotNormalizer::parseDistanceMeters(QStringLiteral("15 metre")).value(), 15.0);
    QCOMPARE(SlotNormalizer::parseDistanceMeters(QStringLiteral("15 metres")).value(), 15.0);
    QCOMPARE(SlotNormalizer::parseDistanceMeters(QStringLiteral("15 meter")).value(), 15.0);
    QCOMPARE(SlotNormalizer::parseDistanceMeters(QStringLiteral("15 meters")).value(), 15.0);
    QCOMPARE(SlotNormalizer::parseDistanceMeters(QStringLiteral("2 km")).value(), 2000.0);
    QCOMPARE(SlotNormalizer::parseDistanceMeters(QStringLiteral("1,5 kilometre")).value(), 1500.0);
    QCOMPARE(SlotNormalizer::parseDistanceMeters(QStringLiteral("2km")).value(), 2000.0);
    QCOMPARE(SlotNormalizer::parseDistanceMeters(QStringLiteral("250 cm")).value(), 2.5);
    QCOMPARE(SlotNormalizer::parseDistanceMeters(QStringLiteral("150 santimetre")).value(), 1.5);
    QVERIFY(std::abs(SlotNormalizer::parseDistanceMeters(QStringLiteral("10 ft")).value() - 3.048) < 1e-6);
    QVERIFY(std::abs(SlotNormalizer::parseDistanceMeters(QStringLiteral("10 feet")).value() - 3.048) < 1e-6);
    QVERIFY(std::abs(SlotNormalizer::parseDistanceMeters(QStringLiteral("1 foot")).value() - 0.3048) < 1e-6);
    QVERIFY(!SlotNormalizer::parseDistanceMeters(QStringLiteral("0 m")).has_value());
    QVERIFY(!SlotNormalizer::parseDistanceMeters(QStringLiteral("-10 m")).has_value());

    // Speed conversions to m/s.
    QCOMPARE(SlotNormalizer::parseSpeedMetersPerSec(QStringLiteral("5 m/s")).value(), 5.0);
    QCOMPARE(SlotNormalizer::parseSpeedMetersPerSec(QStringLiteral("5 mps")).value(), 5.0);
    QCOMPARE(SlotNormalizer::parseSpeedMetersPerSec(QStringLiteral("4 meters per second")).value(), 4.0);
    QCOMPARE(SlotNormalizer::parseSpeedMetersPerSec(QStringLiteral("6 metre/saniye")).value(), 6.0);
    QCOMPARE(SlotNormalizer::parseSpeedMetersPerSec(QStringLiteral("3 hızla")).value(), 3.0);
    QVERIFY(std::abs(SlotNormalizer::parseSpeedMetersPerSec(QStringLiteral("36 km/h")).value() - 10.0) < 1e-6);
    QVERIFY(std::abs(SlotNormalizer::parseSpeedMetersPerSec(QStringLiteral("36 kph")).value() - 10.0) < 1e-6);
    QVERIFY(std::abs(SlotNormalizer::parseSpeedMetersPerSec(QStringLiteral("36kmh")).value() - 10.0) < 1e-6);
    QVERIFY(!SlotNormalizer::parseSpeedMetersPerSec(QStringLiteral("0 m/s")).has_value());
    QVERIFY(!SlotNormalizer::parseSpeedMetersPerSec(QStringLiteral("-3 m/s")).has_value());

    // Heading degrees in [0, 360].
    QCOMPARE(SlotNormalizer::parseHeadingDegrees(QStringLiteral("0 deg")).value(), 0.0);
    QCOMPARE(SlotNormalizer::parseHeadingDegrees(QStringLiteral("90°")).value(), 90.0);
    QCOMPARE(SlotNormalizer::parseHeadingDegrees(QStringLiteral("180 degrees")).value(), 180.0);
    QCOMPARE(SlotNormalizer::parseHeadingDegrees(QStringLiteral("270 derece")).value(), 270.0);
    QCOMPARE(SlotNormalizer::parseHeadingDegrees(QStringLiteral("45 dereceye")).value(), 45.0);
    QCOMPARE(SlotNormalizer::parseHeadingDegrees(QStringLiteral("360 degree")).value(), 360.0);
    QVERIFY(!SlotNormalizer::parseHeadingDegrees(QStringLiteral("-1 deg")).has_value());
    QVERIFY(!SlotNormalizer::parseHeadingDegrees(QStringLiteral("361 deg")).has_value());
}

void Gliner2PostProcessorTest::_testParseDirectionAndVehicleId()
{
    // All 8 canonical direction keys across EN/TR and Turkish-safe uppercase.
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("forward")).value(), QStringLiteral("forward"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("FWD")).value(), QStringLiteral("forward"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("straight ahead")).value(), QStringLiteral("forward"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("İLERİ")).value(), QStringLiteral("forward"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("ileriye")).value(), QStringLiteral("forward"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("öne")).value(), QStringLiteral("forward"));

    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("backward")).value(), QStringLiteral("backward"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("back")).value(), QStringLiteral("backward"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("reverse")).value(), QStringLiteral("backward"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("geri")).value(), QStringLiteral("backward"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("geriye")).value(), QStringLiteral("backward"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("arkaya")).value(), QStringLiteral("backward"));

    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("left")).value(), QStringLiteral("left"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("sol")).value(), QStringLiteral("left"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("sola")).value(), QStringLiteral("left"));

    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("RIGHT")).value(), QStringLiteral("right"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("sağ")).value(), QStringLiteral("right"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("SAĞA")).value(), QStringLiteral("right"));

    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("north")).value(), QStringLiteral("north"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("kuzey")).value(), QStringLiteral("north"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("kuzeye")).value(), QStringLiteral("north"));

    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("south")).value(), QStringLiteral("south"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("güney")).value(), QStringLiteral("south"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("güneye")).value(), QStringLiteral("south"));

    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("east")).value(), QStringLiteral("east"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("doğu")).value(), QStringLiteral("east"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("doğuya")).value(), QStringLiteral("east"));

    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("west")).value(), QStringLiteral("west"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("batı")).value(), QStringLiteral("west"));
    QCOMPARE(SlotNormalizer::parseDirection(QStringLiteral("BATIYA")).value(), QStringLiteral("west"));

    QVERIFY(!SlotNormalizer::parseDirection(QStringLiteral("upward")).has_value());

    // Vehicle ID extraction.
    QCOMPARE(SlotNormalizer::parseVehicleId(QStringLiteral("drone 2")).value(), 2);
    QCOMPARE(SlotNormalizer::parseVehicleId(QStringLiteral("vehicle 3")).value(), 3);
    QCOMPARE(SlotNormalizer::parseVehicleId(QStringLiteral("2 numaralı drone")).value(), 2);
    QCOMPARE(SlotNormalizer::parseVehicleId(QStringLiteral("iha 4")).value(), 4);
    QCOMPARE(SlotNormalizer::parseVehicleId(QStringLiteral("iki numaralı araç")).value(), 2);
    QVERIFY(!SlotNormalizer::parseVehicleId(QStringLiteral("drone 0")).has_value());
    QVERIFY(!SlotNormalizer::parseVehicleId(QStringLiteral("drone -1")).has_value());
    QVERIFY(!SlotNormalizer::parseVehicleId(QStringLiteral("drone 2.5")).has_value());
    QVERIFY(!SlotNormalizer::parseVehicleId(QStringLiteral("drone")).has_value());
}

void Gliner2PostProcessorTest::_testSplitClauses()
{
    QCOMPARE(SlotNormalizer::splitClauses(QStringLiteral("arm and then takeoff to 10 meters")),
             QStringList({QStringLiteral("arm"), QStringLiteral("takeoff to 10 meters")}));

    QCOMPARE(SlotNormalizer::splitClauses(QStringLiteral("take off to 12,5 meters, then move forward 20 m; land")),
             QStringList({QStringLiteral("take off to 12,5 meters"), QStringLiteral("move forward 20 m"),
                          QStringLiteral("land")}));

    // Must NOT split inside compound numbers.
    QCOMPARE(SlotNormalizer::splitClauses(QStringLiteral("climb to one hundred and twenty meters and land")),
             QStringList({QStringLiteral("climb to one hundred and twenty meters"), QStringLiteral("land")}));

    QCOMPARE(SlotNormalizer::splitClauses(QStringLiteral("move forward two and a half meters and hold")),
             QStringList({QStringLiteral("move forward two and a half meters"), QStringLiteral("hold")}));

    // Turkish connectors.
    QCOMPARE(SlotNormalizer::splitClauses(
                 QStringLiteral("motorları çalıştır ve sonra kalkış yap ardından 10,5 metre ileri git ve bekle")),
             QStringList({QStringLiteral("motorları çalıştır"), QStringLiteral("kalkış yap"),
                          QStringLiteral("10,5 metre ileri git"), QStringLiteral("bekle")}));

    QVERIFY(SlotNormalizer::splitClauses(QStringLiteral("   , ; and  ")).isEmpty());
}

void Gliner2PostProcessorTest::_testSchemaAndSpanNms()
{
    QCOMPARE(Gliner2PostProcessor::intentLabels().size(), 12);
    for (const QString& label : Gliner2PostProcessor::intentLabels()) {
        QVERIFY(Gliner2PostProcessor::mapIntentLabel(label).has_value());
    }
    QVERIFY(!Gliner2PostProcessor::mapIntentLabel(QStringLiteral("unknown action")).has_value());

    QCOMPARE(Gliner2PostProcessor::entityLabels(),
             QStringList({QStringLiteral("altitude"), QStringLiteral("distance"), QStringLiteral("direction"),
                          QStringLiteral("speed"), QStringLiteral("heading"), QStringLiteral("vehicle_id")}));

    // Span NMS: filter < minScore, ignore NaN, drop overlaps, keep adjacent [0,5) and [5,10).
    const QList<GlinerSpanCandidate> spans{
        {.label = QStringLiteral("distance"),
         .text = QStringLiteral("20 m"),
         .charStart = 0,
         .charEnd = 5,
         .score = 0.60f},
        {.label = QStringLiteral("altitude"),
         .text = QStringLiteral("20 m"),
         .charStart = 0,
         .charEnd = 5,
         .score = 0.90f},
        {.label = QStringLiteral("direction"),
         .text = QStringLiteral("left"),
         .charStart = 5,
         .charEnd = 9,
         .score = 0.75f},
        {.label = QStringLiteral("speed"),
         .text = QStringLiteral("5 m/s"),
         .charStart = 10,
         .charEnd = 15,
         .score = 0.20f},
        {.label = QStringLiteral("heading"),
         .text = QStringLiteral("90°"),
         .charStart = 16,
         .charEnd = 19,
         .score = std::numeric_limits<float>::quiet_NaN()},
    };

    const QList<GlinerSpanCandidate> kept = Gliner2PostProcessor::applySpanNms(spans, 0.35f);
    QCOMPARE(kept.size(), 2);
    QCOMPARE(kept.at(0).label, QStringLiteral("altitude"));
    QCOMPARE(kept.at(0).score, 0.90f);
    QCOMPARE(kept.at(1).label, QStringLiteral("direction"));
    QCOMPARE(kept.at(1).score, 0.75f);
}

void Gliner2PostProcessorTest::_testBuildIntentAllActions()
{
    const VehicleStateSnapshot state = makeVehicleState(7);

    // Zero-param atomic actions.
    const QList<QPair<QString, VoiceCommandAction>> zeroParamActions{
        {QStringLiteral("arm"), VoiceCommandAction::Arm},
        {QStringLiteral("disarm"), VoiceCommandAction::Disarm},
        {QStringLiteral("land"), VoiceCommandAction::Land},
        {QStringLiteral("hold"), VoiceCommandAction::Hold},
        {QStringLiteral("return to launch"), VoiceCommandAction::ReturnToLaunch},
        {QStringLiteral("emergency stop"), VoiceCommandAction::EmergencyStop},
    };
    for (const auto& [label, expectedAction] : zeroParamActions) {
        const ClauseConversionResult res = Gliner2PostProcessor::buildIntent(makeOutput(label, 0.92f), state, 0.5f);
        QVERIFY(res.success);
        QCOMPARE(res.intent.action, expectedAction);
        QVERIFY(res.intent.parameters.isEmpty());
        QCOMPARE(res.intent.targetVehicleId, 7);
        QVERIFY(!res.intent.displaySummary.isEmpty());
    }

    // Takeoff (without and with altitude).
    {
        const ClauseConversionResult bare =
            Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("takeoff"), 0.90f), state, 0.5f);
        QVERIFY(bare.success);
        QCOMPARE(bare.intent.action, VoiceCommandAction::Takeoff);
        QVERIFY(bare.intent.parameters.isEmpty());
        QCOMPARE(bare.intent.displaySummary, QStringLiteral("Take off"));

        const ClauseConversionResult withAlt =
            Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("takeoff"), 0.91f,
                                                         {{.label = QStringLiteral("altitude"),
                                                           .text = QStringLiteral("15 metre"),
                                                           .charStart = 0,
                                                           .charEnd = 8,
                                                           .score = 0.85f}}),
                                              state, 0.5f);
        QVERIFY(withAlt.success);
        QCOMPARE(withAlt.intent.parameters.value(VoiceCommandParam::altitude()).toDouble(), 15.0);
        QCOMPARE(withAlt.intent.displaySummary, QStringLiteral("Take off to 15 m"));
    }

    // ChangeAltitude.
    {
        const ClauseConversionResult res =
            Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("change altitude"), 0.88f,
                                                         {{.label = QStringLiteral("altitude"),
                                                           .text = QStringLiteral("yirmi beş metre"),
                                                           .charStart = 0,
                                                           .charEnd = 15,
                                                           .score = 0.80f}}),
                                              state, 0.5f);
        QVERIFY(res.success);
        QCOMPARE(res.intent.action, VoiceCommandAction::ChangeAltitude);
        QCOMPARE(res.intent.parameters.value(VoiceCommandParam::altitude()).toDouble(), 25.0);
        QCOMPARE(res.intent.displaySummary, QStringLiteral("Change altitude to 25 m"));
    }

    // ChangeHeading.
    {
        const ClauseConversionResult res =
            Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("change heading"), 0.87f,
                                                         {{.label = QStringLiteral("heading"),
                                                           .text = QStringLiteral("90 derece"),
                                                           .charStart = 0,
                                                           .charEnd = 9,
                                                           .score = 0.81f}}),
                                              state, 0.5f);
        QVERIFY(res.success);
        QCOMPARE(res.intent.action, VoiceCommandAction::ChangeHeading);
        QCOMPARE(res.intent.parameters.value(VoiceCommandParam::heading()).toDouble(), 90.0);
        QCOMPARE(res.intent.displaySummary, QStringLiteral("Change heading to 90°"));
    }

    // Move with direction, distance, optional speed.
    {
        const ClauseConversionResult res =
            Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("move"), 0.93f,
                                                         {
                                                             {.label = QStringLiteral("direction"),
                                                              .text = QStringLiteral("kuzeye"),
                                                              .charStart = 0,
                                                              .charEnd = 6,
                                                              .score = 0.88f},
                                                             {.label = QStringLiteral("distance"),
                                                              .text = QStringLiteral("30 metre"),
                                                              .charStart = 7,
                                                              .charEnd = 15,
                                                              .score = 0.86f},
                                                             {.label = QStringLiteral("speed"),
                                                              .text = QStringLiteral("18 km/h"),
                                                              .charStart = 16,
                                                              .charEnd = 23,
                                                              .score = 0.78f},
                                                         }),
                                              state, 0.5f);
        QVERIFY(res.success);
        QCOMPARE(res.intent.action, VoiceCommandAction::Move);
        QCOMPARE(res.intent.parameters.value(VoiceCommandParam::direction()).toString(), QStringLiteral("north"));
        QCOMPARE(res.intent.parameters.value(VoiceCommandParam::distance()).toDouble(), 30.0);
        QCOMPARE(res.intent.parameters.value(VoiceCommandParam::speed()).toDouble(), 5.0);
        QCOMPARE(res.intent.displaySummary, QStringLiteral("Move north 30 m at 5 m/s"));
    }

    // Orbit with optional radius, altitude, speed.
    {
        const ClauseConversionResult res =
            Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("orbit"), 0.89f,
                                                         {
                                                             {.label = QStringLiteral("distance"),
                                                              .text = QStringLiteral("50 m"),
                                                              .charStart = 0,
                                                              .charEnd = 4,
                                                              .score = 0.82f},
                                                             {.label = QStringLiteral("altitude"),
                                                              .text = QStringLiteral("20 m"),
                                                              .charStart = 5,
                                                              .charEnd = 9,
                                                              .score = 0.80f},
                                                             {.label = QStringLiteral("speed"),
                                                              .text = QStringLiteral("4 m/s"),
                                                              .charStart = 10,
                                                              .charEnd = 15,
                                                              .score = 0.75f},
                                                         }),
                                              state, 0.5f);
        QVERIFY(res.success);
        QCOMPARE(res.intent.action, VoiceCommandAction::Orbit);
        QCOMPARE(res.intent.parameters.value(VoiceCommandParam::distance()).toDouble(), 50.0);
        QCOMPARE(res.intent.parameters.value(VoiceCommandParam::altitude()).toDouble(), 20.0);
        QCOMPARE(res.intent.parameters.value(VoiceCommandParam::speed()).toDouble(), 4.0);
        QCOMPARE(res.intent.displaySummary, QStringLiteral("Orbit at 20 m (radius 50 m) at 4 m/s"));
    }

    // GotoWaypoint with optional altitude and speed.
    {
        const ClauseConversionResult res =
            Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("go to waypoint"), 0.85f,
                                                         {
                                                             {.label = QStringLiteral("altitude"),
                                                              .text = QStringLiteral("40 m"),
                                                              .charStart = 0,
                                                              .charEnd = 4,
                                                              .score = 0.80f},
                                                             {.label = QStringLiteral("speed"),
                                                              .text = QStringLiteral("6 m/s"),
                                                              .charStart = 5,
                                                              .charEnd = 10,
                                                              .score = 0.77f},
                                                         }),
                                              state, 0.5f);
        QVERIFY(res.success);
        QCOMPARE(res.intent.action, VoiceCommandAction::GotoWaypoint);
        QCOMPARE(res.intent.parameters.value(VoiceCommandParam::altitude()).toDouble(), 40.0);
        QCOMPARE(res.intent.parameters.value(VoiceCommandParam::speed()).toDouble(), 6.0);
        QCOMPARE(res.intent.displaySummary, QStringLiteral("Go to waypoint at 40 m at 6 m/s"));
    }
}

void Gliner2PostProcessorTest::_testOodAndConfidenceRejection()
{
    const VehicleStateSnapshot state = makeVehicleState(1);

    // Empty predictions.
    QVERIFY(!Gliner2PostProcessor::buildIntent(GlinerClauseOutput{}, state, 0.5f).success);

    // Below confidence threshold.
    const ClauseConversionResult lowConf =
        Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("land"), 0.49f), state, 0.50f);
    QVERIFY(!lowConf.success);
    QCOMPARE(lowConf.confidence, 0.49f);
    QVERIFY(!lowConf.errorMessage.isEmpty());

    // Explicit "out of domain" label beating best valid intent.
    const GlinerClauseOutput oodBeatsValid{
        .intentScores =
            {
                {.label = QStringLiteral("land"), .score = 0.72f},
                {.label = QStringLiteral("out of domain"), .score = 0.85f},
            },
        .spans = {},
    };
    QVERIFY(!Gliner2PostProcessor::buildIntent(oodBeatsValid, state, 0.50f).success);

    // Explicit "none" label beating best valid intent.
    const GlinerClauseOutput noneBeatsValid{
        .intentScores =
            {
                {.label = QStringLiteral("hold"), .score = 0.65f},
                {.label = QStringLiteral("none"), .score = 0.80f},
            },
        .spans = {},
    };
    QVERIFY(!Gliner2PostProcessor::buildIntent(noneBeatsValid, state, 0.50f).success);

    // Valid intent beating OOD label succeeds.
    const GlinerClauseOutput validBeatsOod{
        .intentScores =
            {
                {.label = QStringLiteral("hold"), .score = 0.88f},
                {.label = QStringLiteral("out of domain"), .score = 0.20f},
            },
        .spans = {},
    };
    const ClauseConversionResult accepted = Gliner2PostProcessor::buildIntent(validBeatsOod, state, 0.50f);
    QVERIFY(accepted.success);
    QCOMPARE(accepted.intent.action, VoiceCommandAction::Hold);
}

void Gliner2PostProcessorTest::_testInvalidAndMissingParamsRejection()
{
    const VehicleStateSnapshot state = makeVehicleState(1);

    // ChangeAltitude missing altitude / non-positive altitude.
    QVERIFY(
        !Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("change altitude"), 0.90f), state, 0.5f).success);
    QVERIFY(!Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("change altitude"), 0.90f,
                                                          {{.label = QStringLiteral("altitude"),
                                                            .text = QStringLiteral("-5 m"),
                                                            .charStart = 0,
                                                            .charEnd = 4,
                                                            .score = 0.80f}}),
                                               state, 0.5f)
                 .success);

    // ChangeHeading missing heading / out of range.
    QVERIFY(
        !Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("change heading"), 0.90f), state, 0.5f).success);
    QVERIFY(!Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("change heading"), 0.90f,
                                                          {{.label = QStringLiteral("heading"),
                                                            .text = QStringLiteral("400 deg"),
                                                            .charStart = 0,
                                                            .charEnd = 7,
                                                            .score = 0.80f}}),
                                               state, 0.5f)
                 .success);

    // Move missing direction or distance.
    QVERIFY(!Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("move"), 0.90f,
                                                          {{.label = QStringLiteral("distance"),
                                                            .text = QStringLiteral("10 m"),
                                                            .charStart = 0,
                                                            .charEnd = 4,
                                                            .score = 0.80f}}),
                                               state, 0.5f)
                 .success);
    QVERIFY(!Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("move"), 0.90f,
                                                          {{.label = QStringLiteral("direction"),
                                                            .text = QStringLiteral("left"),
                                                            .charStart = 0,
                                                            .charEnd = 4,
                                                            .score = 0.80f}}),
                                               state, 0.5f)
                 .success);

    // Orbit radius out of [1.0, 1000.0].
    QVERIFY(!Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("orbit"), 0.90f,
                                                          {{.label = QStringLiteral("distance"),
                                                            .text = QStringLiteral("0.5 m"),
                                                            .charStart = 0,
                                                            .charEnd = 5,
                                                            .score = 0.80f}}),
                                               state, 0.5f)
                 .success);
    QVERIFY(!Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("orbit"), 0.90f,
                                                          {{.label = QStringLiteral("distance"),
                                                            .text = QStringLiteral("2 km"),
                                                            .charStart = 0,
                                                            .charEnd = 4,
                                                            .score = 0.80f}}),
                                               state, 0.5f)
                 .success);

    // Takeoff with invalid altitude span rejected.
    QVERIFY(!Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("takeoff"), 0.90f,
                                                          {{.label = QStringLiteral("altitude"),
                                                            .text = QStringLiteral("-10 m"),
                                                            .charStart = 0,
                                                            .charEnd = 5,
                                                            .score = 0.80f}}),
                                               state, 0.5f)
                 .success);
}

void Gliner2PostProcessorTest::_testTargetVehicleIdIsolation()
{
    const VehicleStateSnapshot state = makeVehicleState(3);

    // Extracted vehicle_id sets top-level targetVehicleId, NEVER inside parameters (ADR-0019).
    const ClauseConversionResult extracted =
        Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("hold"), 0.92f,
                                                     {{.label = QStringLiteral("vehicle_id"),
                                                       .text = QStringLiteral("iki numaralı araç"),
                                                       .charStart = 0,
                                                       .charEnd = 17,
                                                       .score = 0.85f}}),
                                          state, 0.5f);
    QVERIFY(extracted.success);
    QCOMPARE(extracted.intent.targetVehicleId, 2);
    QVERIFY(!extracted.intent.parameters.contains(QStringLiteral("targetVehicleId")));
    QVERIFY(!extracted.intent.parameters.contains(QStringLiteral("vehicle_id")));

    // Absent vehicle_id falls back to vehicleState.vehicleId.
    const ClauseConversionResult fallback =
        Gliner2PostProcessor::buildIntent(makeOutput(QStringLiteral("land"), 0.91f), state, 0.5f);
    QVERIFY(fallback.success);
    QCOMPARE(fallback.intent.targetVehicleId, 3);
    QVERIFY(!fallback.intent.parameters.contains(QStringLiteral("targetVehicleId")));
    QVERIFY(!fallback.intent.parameters.contains(QStringLiteral("vehicle_id")));
}

UT_REGISTER_TEST(Gliner2PostProcessorTest, TestLabel::Unit, TestLabel::Utilities)
