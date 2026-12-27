#include "TrackingCommandMatcherTest.h"

#include <QtCore/QSet>
#include <QtTest/QTest>

#include "Commands/TrackingCommands.h"
#include "FollowParameters.h"
#include "NLU/DeterministicMatcher.h"

using Action = VoiceCommandAction;

void TrackingCommandMatcherTest::_testSimpleCommands_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<VoiceCommandAction>("action");

    const auto row = [](const char* text, Action action) { QTest::newRow(text) << QString::fromUtf8(text) << action; };
    row("start detection", Action::StartDetection);
    row("Start detection.", Action::StartDetection);
    row("START OBJECT DETECTION", Action::StartDetection);
    row("tespiti başlat", Action::StartDetection);
    row("TESPİTİ BAŞLAT", Action::StartDetection);
    row("stop detection", Action::StopDetection);
    row("tespiti durdur", Action::StopDetection);
    row("Tespiti durdur.", Action::StopDetection);
    row("stop tracking", Action::StopTracking);
    row("Stop following.", Action::StopTracking);
    row("stop following the person", Action::StopTracking);
    row("takibi durdur", Action::StopTracking);
    row("TAKİBİ DURDUR!", Action::StopTracking);
    // These must keep their meaning.
    row("stop", Action::Hold);
    row("Stop.", Action::Hold);
    row("hold", Action::Hold);
    row("hold position", Action::Hold);
    row("bekle", Action::Hold);
    row("motorları durdur", Action::Disarm);
}

void TrackingCommandMatcherTest::_testSimpleCommands()
{
    QFETCH(QString, text);
    QFETCH(VoiceCommandAction, action);

    VehicleStateSnapshot vehicle;
    vehicle.vehicleId = 42;
    const IntentParseResult result = DeterministicMatcher().parse(text, vehicle);
    QVERIFY(result.success);
    QCOMPARE(result.intents.size(), 1);
    QCOMPARE(result.intents.first().action, action);
    QCOMPARE(result.intents.first().targetVehicleId, 42);
    QVERIFY(result.intents.first().parameters.isEmpty());
    QVERIFY(!result.intents.first().displaySummary.isEmpty());
}

void TrackingCommandMatcherTest::_testStartTracking_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("label");
    QTest::addColumn<int>("objectId");  // 0 without a number

    const auto row = [](const char* text, const char* label, int objectId = 0) {
        QTest::newRow(text) << QString::fromUtf8(text) << QString::fromLatin1(label) << objectId;
    };
    row("follow the person", "person");
    row("Follow the person.", "person");
    row("track the person", "person");
    row("follow person 3", "person", 3);
    row("Follow person three.", "person", 3);
    row("follow the person number twenty-one", "person", 21);
    row("follow person #3", "person", 3);
    row("track car 1250", "car", 1250);
    row("follow the bike", "bicycle");
    row("follow the motorbike", "motorcycle");
    row("follow the sports ball 2", "sports ball", 2);
    row("kişiyi takip et", "person");
    row("Kişiyi takip et.", "person");
    row("KİŞİYİ TAKİP ET", "person");
    row("3 numaralı kişiyi takip et", "person", 3);
    row("Üç numaralı kişiyi takip et.", "person", 3);
    row("İKİ NUMARALI ARABAYI TAKİP ET", "car", 2);
    row("yirmi üç numaralı kamyonu takip et", "truck", 23);
    row("bisikleti takip et", "bicycle");
    row("motosikleti takip et", "motorcycle");
    row("otobüsü takip et", "bus");
    row("topu takip et", "sports ball");
}

void TrackingCommandMatcherTest::_testStartTracking()
{
    QFETCH(QString, text);
    QFETCH(QString, label);
    QFETCH(int, objectId);

    const IntentParseResult result = DeterministicMatcher().parse(text);
    QVERIFY(result.success);
    QCOMPARE(result.intents.size(), 1);
    const MissionIntent& intent = result.intents.first();
    QCOMPARE(intent.action, Action::StartTracking);
    QCOMPARE(intent.parameters.value(VoiceCommandParam::targetClass()).toString(), label);
    QCOMPARE(intent.parameters.contains(VoiceCommandParam::targetObjectId()), objectId != 0);
    QCOMPARE(intent.parameters.value(VoiceCommandParam::targetObjectId()).toInt(), objectId);
    QVERIFY(intent.displaySummary.contains(label));
    QVERIFY(StartTrackingCommand(intent).hasValidParameters());
}

void TrackingCommandMatcherTest::_testAllClasses()
{
    const QStringList turkish = {QStringLiteral("kişiyi"),      QStringLiteral("bisikleti"), QStringLiteral("arabayı"),
                                 QStringLiteral("motosikleti"), QStringLiteral("otobüsü"),   QStringLiteral("kamyonu"),
                                 QStringLiteral("topu")};
    QSet<QString> turkishLabels;
    for (const QString& name : turkish) {
        const IntentParseResult result = DeterministicMatcher().parse(name + QStringLiteral(" takip et"));
        QVERIFY2(result.success, qPrintable(name));
        turkishLabels.insert(result.intents.first().parameters.value(VoiceCommandParam::targetClass()).toString());
    }
    QCOMPARE(turkishLabels.size(), static_cast<qsizetype>(kFollowableClasses.size()));
    for (const std::string_view name : kFollowableClasses) {
        const QString label = QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size()));
        const IntentParseResult result = DeterministicMatcher().parse(QStringLiteral("follow the ") + label);
        QVERIFY2(result.success, qPrintable(label));
        QCOMPARE(result.intents.first().parameters.value(VoiceCommandParam::targetClass()).toString(), label);
        QVERIFY2(turkishLabels.contains(label), qPrintable(label));
    }
}

void TrackingCommandMatcherTest::_testRejected_data()
{
    QTest::addColumn<QString>("text");

    for (const char* const text : {"follow",
                                   "follow me",
                                   "follow the dog",
                                   "follow the airplane",
                                   "follow person 0",
                                   "follow person zero",
                                   "follow person -3",
                                   "follow person to",
                                   "follow person three four",
                                   "follow the person please",
                                   "don't follow the person",
                                   "OK follow the person",
                                   "OK, follow the person.",
                                   "Follow the person. OK.",
                                   "follow the person and dance",
                                   "start",
                                   "start tracking",
                                   "stop the person",
                                   "detection",
                                   "sıfır numaralı kişiyi takip et",
                                   "numaralı kişiyi takip et",
                                   "takip et",
                                   "köpeği takip et",
                                   "tespiti"}) {
        QTest::newRow(text) << QString::fromUtf8(text);
    }
}

void TrackingCommandMatcherTest::_testRejected()
{
    QFETCH(QString, text);

    const IntentParseResult result = DeterministicMatcher().parse(text);
    QVERIFY(!result.success);
    QVERIFY(result.intents.isEmpty());
}

void TrackingCommandMatcherTest::_testSequence_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("accepted");

    // Different ways in which speech recognition can write the same command
    const auto row = [](const char* text, bool accepted) {
        QTest::newRow(text) << QString::fromUtf8(text) << accepted;
    };
    row("arm and take off to 5 meters and start detection and follow the person", true);
    row("Arm and take off to five meters, and start detection, and follow the person.", true);
    row("Arm and takeoff to five meters and start detection and follow the person.", true);
    row("Arm, and Takeoff to 5 meters, and then start detection, then follow the person.", true);
    row("ARM AND TAKE OFF TO FIVE METERS AND START DETECTION AND FOLLOW THE PERSON", true);
    row("  Arm and take off to 5m and start detection and follow the person!", true);
    row("Motorları çalıştır ve kalkış yap beş metre ve tespiti başlat ve kişiyi takip et.", true);
    row("MOTORLARI ÇALIŞTIR VE KALKIŞ YAP BEŞ METRE VE TESPİTİ BAŞLAT VE KİŞİYİ TAKİP ET", true);
    // Nothing is executed if any part is unknown.
    row("OK, arm and take off to five meters, and start detection, and follow the person.", false);
    row("OK arm and take off to five meters and start detection and follow the person", false);
    row("Arm and take off to five meters, and start detection, and follow the person. OK.", false);
    row("Arm and take off to five meters, and start detection, and follow the person, okay?", false);
    row("Arm and take off to five six meters and start detection and follow the person", false);
    row("Arm and take off to five meters and start detection and follow the", false);
}

void TrackingCommandMatcherTest::_testSequence()
{
    QFETCH(QString, text);
    QFETCH(bool, accepted);

    const IntentParseResult result = DeterministicMatcher().parse(text);
    QCOMPARE(result.success, accepted);
    if (!accepted) {
        QVERIFY(result.intents.isEmpty());
        return;
    }
    QList<VoiceCommandAction> actions;
    for (const MissionIntent& intent : result.intents) {
        actions.append(intent.action);
    }
    QCOMPARE(actions,
             QList<VoiceCommandAction>({Action::Arm, Action::Takeoff, Action::StartDetection, Action::StartTracking}));
    QCOMPARE(result.intents[1].parameters.value(VoiceCommandParam::altitude()).toDouble(), 5.0);
}

UT_REGISTER_TEST(TrackingCommandMatcherTest, TestLabel::Unit, TestLabel::Utilities)
