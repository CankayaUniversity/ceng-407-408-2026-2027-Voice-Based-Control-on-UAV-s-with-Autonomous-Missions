#pragma once

#include <QtCore/QJsonObject>
#include <QtCore/QLatin1StringView>
#include <QtCore/QList>
#include <QtCore/QMetaType>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QStringView>
#include <QtCore/QVariantMap>
#include <cstdint>
#include <optional>

enum class VoiceCommandAction : std::uint8_t
{
    Arm,
    Disarm,
    Takeoff,
    Land,
    Hold,
    ReturnToLaunch,
    ChangeAltitude,
    ChangeHeading,
    Move,
    Orbit,
    EmergencyStop,
    GotoWaypoint
};

enum class VoiceCommandActionKind : std::uint8_t
{
    Atomic,
    CompositeGoal
};

struct VoiceCommandActionMetadata
{
    VoiceCommandAction action = VoiceCommandAction::Hold;
    VoiceCommandActionKind kind = VoiceCommandActionKind::Atomic;
    QLatin1StringView name;
    QLatin1StringView defaultDisplaySummary;
};

namespace VoiceCommandParam {

inline constexpr double defaultOrbitRadiusM = 10.0;

/// PX4 accepts radii from one meter. The upper bound depends on the connected vehicle.
bool isValidOrbitRadius(double meters);

inline QString waypointNumber()
{
    return QStringLiteral("waypointNumber");
}

inline QString altitude()
{
    return QStringLiteral("altitude");
}

inline QString heading()
{
    return QStringLiteral("heading");
}

inline QString direction()
{
    return QStringLiteral("direction");
}

inline QString distance()
{
    return QStringLiteral("distance");
}

inline QString speed()
{
    return QStringLiteral("speed");
}

/// Returns the standardized Phase 2 single-UAV parameter keys (`targetVehicleId` excluded).
const QStringList& supportedKeys();

/// Returns true when key is one of the standardized Phase 2 single-UAV parameter keys.
bool isSupportedKey(QStringView key);

}  // namespace VoiceCommandParam

/// Returns canonical metadata for a Phase 2 single-UAV VoiceCommandAction.
const VoiceCommandActionMetadata& voiceCommandActionMetadata(VoiceCommandAction action);

/// Returns whether action is Atomic (1-to-1 pass-through) or CompositeGoal (HTN expandable).
VoiceCommandActionKind voiceCommandActionKind(VoiceCommandAction action);

/// Returns true if action passes through GoalExpander 1-to-1 without auto-expansion.
bool isAtomicAction(VoiceCommandAction action);

/// Returns true if action is a composite/goal intent expanded by GoalExpander.
bool isCompositeGoalAction(VoiceCommandAction action);

/// Returns the canonical PascalCase enum name for action.
QString voiceCommandActionName(VoiceCommandAction action);

/// Parses a canonical PascalCase action name, returning std::nullopt if unsupported.
std::optional<VoiceCommandAction> voiceCommandActionFromName(QStringView name);

struct MissionIntent
{
    Q_GADGET
    Q_PROPERTY(VoiceCommandAction action MEMBER action)
    Q_PROPERTY(QVariantMap parameters MEMBER parameters)
    Q_PROPERTY(int targetVehicleId MEMBER targetVehicleId)
    Q_PROPERTY(QString displaySummary MEMBER displaySummary)
    Q_PROPERTY(bool generatedPrerequisite MEMBER generatedPrerequisite)

public:
    VoiceCommandAction action = VoiceCommandAction::Hold;
    QVariantMap parameters;
    int targetVehicleId = -1;
    QString displaySummary;

    // Local confirmation metadata, never serialized as command parameters.
    bool generatedPrerequisite = false;
    qsizetype prerequisiteIndex = -1;  ///< Earlier generated step needed by this step, if any.

    bool operator==(const MissionIntent&) const = default;

    bool isAtomic() const;
    bool isCompositeGoal() const;
    QJsonObject toJson() const;
    static std::optional<MissionIntent> fromJson(const QJsonObject& obj);
};
Q_DECLARE_METATYPE(MissionIntent)

struct IntentParseResult
{
    Q_GADGET
    Q_PROPERTY(bool success MEMBER success)
    Q_PROPERTY(QString rawTranscript MEMBER rawTranscript)
    Q_PROPERTY(QList<MissionIntent> intents MEMBER intents)
    Q_PROPERTY(QString errorMessage MEMBER errorMessage)
    Q_PROPERTY(float confidence MEMBER confidence)
    Q_PROPERTY(qint64 inferenceTimeMs MEMBER inferenceTimeMs)

public:
    bool success = false;
    QString rawTranscript;
    QList<MissionIntent> intents;
    QString errorMessage;
    float confidence = 1.0f;
    qint64 inferenceTimeMs = 0;

    bool operator==(const IntentParseResult&) const = default;
};
Q_DECLARE_METATYPE(IntentParseResult)
