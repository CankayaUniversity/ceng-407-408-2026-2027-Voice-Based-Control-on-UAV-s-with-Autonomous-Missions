#include "TrackingCommandMatcher.h"

#include <QtCore/QHash>
#include <QtCore/QRegularExpression>
#include <QtCore/QStringList>
#include <optional>

#include "Commands/TrackingCommands.h"
#include "SpokenNumbers.h"

namespace {

/// Spoken names of the classes in FollowParameters.h, and their names in the label file of the detection model.
const QHash<QString, QString>& englishClasses()
{
    static const QHash<QString, QString> classes{
        {QStringLiteral("person"), QStringLiteral("person")},
        {QStringLiteral("bicycle"), QStringLiteral("bicycle")},
        {QStringLiteral("bike"), QStringLiteral("bicycle")},
        {QStringLiteral("car"), QStringLiteral("car")},
        {QStringLiteral("motorcycle"), QStringLiteral("motorcycle")},
        {QStringLiteral("motorbike"), QStringLiteral("motorcycle")},
        {QStringLiteral("bus"), QStringLiteral("bus")},
        {QStringLiteral("truck"), QStringLiteral("truck")},
        {QStringLiteral("ball"), QStringLiteral("sports ball")},
        {QStringLiteral("sports ball"), QStringLiteral("sports ball")},
    };
    return classes;
}

/// The same in Turkish, as the object of a sentence.
const QHash<QString, QString>& turkishClasses()
{
    static const QHash<QString, QString> classes{
        {QStringLiteral("kişiyi"), QStringLiteral("person")},
        {QStringLiteral("insanı"), QStringLiteral("person")},
        {QStringLiteral("bisikleti"), QStringLiteral("bicycle")},
        {QStringLiteral("arabayı"), QStringLiteral("car")},
        {QStringLiteral("otomobili"), QStringLiteral("car")},
        {QStringLiteral("motosikleti"), QStringLiteral("motorcycle")},
        {QStringLiteral("otobüsü"), QStringLiteral("bus")},
        {QStringLiteral("kamyonu"), QStringLiteral("truck")},
        {QStringLiteral("topu"), QStringLiteral("sports ball")},
        {QStringLiteral("spor topunu"), QStringLiteral("sports ball")},
    };
    return classes;
}

QString alternatives(const QHash<QString, QString>& classes)
{
    return QStringList(classes.keys()).join(QLatin1Char('|'));
}

MissionIntent makeIntent(VoiceCommandAction action, int vehicleId)
{
    return {.action = action,
            .parameters = {},
            .targetVehicleId = vehicleId,
            .displaySummary = QString(voiceCommandActionMetadata(action).defaultDisplaySummary)};
}

/// number is empty if the operator has not said one. Returns nothing if it is not a number of an object.
std::optional<MissionIntent> makeStartTracking(const QString& label, const QString& number, int vehicleId)
{
    MissionIntent intent = makeIntent(VoiceCommandAction::StartTracking, vehicleId);
    intent.parameters.insert(VoiceCommandParam::targetClass(), label);
    if (number.isEmpty()) {
        intent.displaySummary = QStringLiteral("Track the %1").arg(label);
        return intent;
    }
    const std::optional<int> objectId = SpokenNumbers::parse(number);
    if (!objectId || *objectId == 0) {
        return std::nullopt;
    }
    intent.parameters.insert(VoiceCommandParam::targetObjectId(), *objectId);
    intent.displaySummary = QStringLiteral("Track %1 #%2").arg(label).arg(*objectId);
    return intent;
}

}  // namespace

bool TrackingCommandMatcher::matchClause(const QString& clause, int vehicleId, QList<MissionIntent>& intents)
{
    static const QRegularExpression startDetection(
        QStringLiteral(R"(^(?:start (?:the )?(?:object )?detection|(?:nesne )?tespiti(?:ni)? başlat)$)"));
    static const QRegularExpression stopDetection(
        QStringLiteral(R"(^(?:stop (?:the )?(?:object )?detection|(?:nesne )?tespiti(?:ni)? durdur)$)"));
    static const QRegularExpression stopTracking(
        QStringLiteral(R"(^(?:stop (?:tracking|following)(?: (?:the )?(?:%1))?|takibi durdur)$)")
            .arg(alternatives(englishClasses())));
    static const QRegularExpression startEnglish(
        QStringLiteral(R"(^(?:follow|track) (?:the )?(%1)(?: (?:number |#\s?)?([a-z0-9][a-z0-9 -]*))?$)")
            .arg(alternatives(englishClasses())));
    static const QRegularExpression startTurkish(
        QStringLiteral(R"(^(?:([\p{L}0-9][\p{L}0-9 ]*) numaralı )?(%1) takip et$)")
            .arg(alternatives(turkishClasses())));

    std::optional<MissionIntent> intent;
    if (startDetection.match(clause).hasMatch()) {
        intent = makeIntent(VoiceCommandAction::StartDetection, vehicleId);
    } else if (stopDetection.match(clause).hasMatch()) {
        intent = makeIntent(VoiceCommandAction::StopDetection, vehicleId);
    } else if (stopTracking.match(clause).hasMatch()) {
        intent = makeIntent(VoiceCommandAction::StopTracking, vehicleId);
    } else if (const auto english = startEnglish.match(clause); english.hasMatch()) {
        intent = makeStartTracking(englishClasses().value(english.captured(1)), english.captured(2), vehicleId);
    } else if (const auto turkish = startTurkish.match(clause); turkish.hasMatch()) {
        intent = makeStartTracking(turkishClasses().value(turkish.captured(2)), turkish.captured(1), vehicleId);
    }
    if (!intent) {
        return false;
    }
    intents.append(*intent);
    return true;
}
