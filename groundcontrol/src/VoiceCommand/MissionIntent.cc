#include "MissionIntent.h"

#include <QtCore/QJsonValue>
#include <array>
#include <cmath>
#include <limits>

namespace {

constexpr std::array<VoiceCommandActionMetadata, 16> kActionMetadataTable{{
    // Arm
    {.action = VoiceCommandAction::Arm,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("Arm"),
     .defaultDisplaySummary = QLatin1StringView("Arm")},

    // Disarm
    {.action = VoiceCommandAction::Disarm,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("Disarm"),
     .defaultDisplaySummary = QLatin1StringView("Disarm")},

    // Takeoff
    {.action = VoiceCommandAction::Takeoff,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("Takeoff"),
     .defaultDisplaySummary = QLatin1StringView("Take off")},

    // Land
    {.action = VoiceCommandAction::Land,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("Land"),
     .defaultDisplaySummary = QLatin1StringView("Land")},

    // Hold
    {.action = VoiceCommandAction::Hold,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("Hold"),
     .defaultDisplaySummary = QLatin1StringView("Hold position")},

    // Return To Launch (RTL)
    {.action = VoiceCommandAction::ReturnToLaunch,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("ReturnToLaunch"),
     .defaultDisplaySummary = QLatin1StringView("Return to launch")},

    // Change Altitude
    {.action = VoiceCommandAction::ChangeAltitude,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("ChangeAltitude"),
     .defaultDisplaySummary = QLatin1StringView("Change altitude")},

    // Change Heading
    {.action = VoiceCommandAction::ChangeHeading,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("ChangeHeading"),
     .defaultDisplaySummary = QLatin1StringView("Change heading")},

    // Move
    {.action = VoiceCommandAction::Move,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("Move"),
     .defaultDisplaySummary = QLatin1StringView("Move")},

    // Orbit
    {.action = VoiceCommandAction::Orbit,
     .kind = VoiceCommandActionKind::CompositeGoal,
     .name = QLatin1StringView("Orbit"),
     .defaultDisplaySummary = QLatin1StringView("Orbit")},

    // Emergency Stop
    {.action = VoiceCommandAction::EmergencyStop,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("EmergencyStop"),
     .defaultDisplaySummary = QLatin1StringView("Emergency stop")},

    // Go to waypoint
    {.action = VoiceCommandAction::GotoWaypoint,
     .kind = VoiceCommandActionKind::CompositeGoal,
     .name = QLatin1StringView("GotoWaypoint"),
     .defaultDisplaySummary = QLatin1StringView("Go to waypoint")},

    // Start object detection
    {.action = VoiceCommandAction::StartDetection,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("StartDetection"),
     .defaultDisplaySummary = QLatin1StringView("Start object detection")},

    // Stop object detection
    {.action = VoiceCommandAction::StopDetection,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("StopDetection"),
     .defaultDisplaySummary = QLatin1StringView("Stop object detection")},

    // Start tracking
    {.action = VoiceCommandAction::StartTracking,
     .kind = VoiceCommandActionKind::CompositeGoal,
     .name = QLatin1StringView("StartTracking"),
     .defaultDisplaySummary = QLatin1StringView("Track object")},

    // Stop tracking
    {.action = VoiceCommandAction::StopTracking,
     .kind = VoiceCommandActionKind::Atomic,
     .name = QLatin1StringView("StopTracking"),
     .defaultDisplaySummary = QLatin1StringView("Stop tracking")},
}};

std::optional<int> parseStrictInt(const QJsonValue& value)
{
    if (!value.isDouble()) {
        return std::nullopt;
    }

    const double raw = value.toDouble();
    if (!std::isfinite(raw) || std::trunc(raw) != raw) {
        return std::nullopt;
    }

    if (raw < static_cast<double>(std::numeric_limits<int>::min()) ||
        raw > static_cast<double>(std::numeric_limits<int>::max())) {
        return std::nullopt;
    }

    return static_cast<int>(raw);
}

}  // namespace

namespace VoiceCommandParam {

const QStringList& supportedKeys()
{
    static const QStringList keys{altitude(), distance(), direction(), speed(), heading()};
    return keys;
}

bool isSupportedKey(QStringView key)
{
    for (const QString& supported : supportedKeys()) {
        if (key == supported) {
            return true;
        }
    }
    return false;
}

}  // namespace VoiceCommandParam

const VoiceCommandActionMetadata& voiceCommandActionMetadata(VoiceCommandAction action)
{
    for (const VoiceCommandActionMetadata& entry : kActionMetadataTable) {
        if (entry.action == action) {
            return entry;
        }
    }
    return kActionMetadataTable[4];  // Hold
}

VoiceCommandActionKind voiceCommandActionKind(VoiceCommandAction action)
{
    return voiceCommandActionMetadata(action).kind;
}

bool isAtomicAction(VoiceCommandAction action)
{
    return voiceCommandActionKind(action) == VoiceCommandActionKind::Atomic;
}

bool isCompositeGoalAction(VoiceCommandAction action)
{
    return voiceCommandActionKind(action) == VoiceCommandActionKind::CompositeGoal;
}

QString voiceCommandActionName(VoiceCommandAction action)
{
    return QString(voiceCommandActionMetadata(action).name);
}

std::optional<VoiceCommandAction> voiceCommandActionFromName(QStringView name)
{
    for (const VoiceCommandActionMetadata& entry : kActionMetadataTable) {
        if (name == entry.name) {
            return entry.action;
        }
    }
    return std::nullopt;
}

bool MissionIntent::isAtomic() const
{
    return isAtomicAction(action);
}

bool MissionIntent::isCompositeGoal() const
{
    return isCompositeGoalAction(action);
}

QJsonObject MissionIntent::toJson() const
{
    QJsonObject obj;

    obj.insert(QStringLiteral("action"), voiceCommandActionName(action));
    obj.insert(QStringLiteral("parameters"), QJsonObject::fromVariantMap(parameters));
    obj.insert(QStringLiteral("targetVehicleId"), targetVehicleId);
    obj.insert(QStringLiteral("displaySummary"), displaySummary);

    return obj;
}

std::optional<MissionIntent> MissionIntent::fromJson(const QJsonObject& obj)
{
    const QJsonValue actionVal = obj.value(QStringLiteral("action"));
    if (!actionVal.isString()) {
        return std::nullopt;
    }

    const std::optional<VoiceCommandAction> parsedAction = voiceCommandActionFromName(actionVal.toString());
    if (!parsedAction.has_value()) {
        return std::nullopt;
    }

    QVariantMap parsedParams;
    if (obj.contains(QStringLiteral("parameters"))) {
        const QJsonValue paramsVal = obj.value(QStringLiteral("parameters"));

        if (!paramsVal.isObject()) {
            return std::nullopt;
        }

        const QJsonObject paramsObj = paramsVal.toObject();
        if (paramsObj.contains(QStringLiteral("targetVehicleId"))) {
            return std::nullopt;
        }

        parsedParams = paramsObj.toVariantMap();
    }

    int parsedVehicleId = -1;
    if (obj.contains(QStringLiteral("targetVehicleId"))) {
        const std::optional<int> idOpt = parseStrictInt(obj.value(QStringLiteral("targetVehicleId")));

        if (!idOpt.has_value()) {
            return std::nullopt;
        }

        parsedVehicleId = *idOpt;
    }

    QString parsedSummary;
    if (obj.contains(QStringLiteral("displaySummary"))) {
        const QJsonValue summaryVal = obj.value(QStringLiteral("displaySummary"));

        if (!summaryVal.isString()) {
            return std::nullopt;
        }

        parsedSummary = summaryVal.toString();
    }

    return MissionIntent{
        .action = *parsedAction,
        .parameters = parsedParams,
        .targetVehicleId = parsedVehicleId,
        .displaySummary = parsedSummary,
    };
}
