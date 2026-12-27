#include "GoalExpander.h"

#include <QtCore/QVariant>
#include <array>
#include <cmath>
#include <optional>
#include <utility>

namespace {

std::optional<double> finitePositiveParam(const QVariantMap& parameters, const QString& key)
{
    if (!parameters.contains(key)) {
        return std::nullopt;
    }

    bool ok = false;
    const double value = parameters.value(key).toDouble(&ok);

    if (!ok || !std::isfinite(value) || value <= 0.0) {
        return std::nullopt;
    }

    return value;
}

std::optional<double> finiteNonNegativeParam(const QVariantMap& parameters, const QString& key)
{
    if (!parameters.contains(key)) {
        return std::nullopt;
    }

    bool ok = false;
    const double value = parameters.value(key).toDouble(&ok);

    if (!ok || !std::isfinite(value) || value < 0.0) {
        return std::nullopt;
    }

    return value;
}

QString formatNumber(double value)
{
    return QString::number(value, 'g', 6);
}

MissionIntent makeSynthesizedIntent(VoiceCommandAction action, const QString& summary, int targetVehicleId,
                                    const QVariantMap& parameters = {})
{
    return MissionIntent{
        .action = action,
        .parameters = parameters,
        .targetVehicleId = targetVehicleId,
        .displaySummary = summary,
        .generatedPrerequisite = true,
    };
}

MissionIntent copyWithResolvedSummary(const MissionIntent& intent)
{
    MissionIntent resolved = intent;

    if (resolved.displaySummary.trimmed().isEmpty()) {
        resolved.displaySummary = GoalExpander::formatDisplaySummary(resolved);
    }

    return resolved;
}

QString formatTakeoffSummary(const MissionIntent& intent)
{
    const std::optional<double> altitude = finitePositiveParam(intent.parameters, VoiceCommandParam::altitude());

    if (altitude.has_value()) {
        return QStringLiteral("Take off to %1 m").arg(formatNumber(*altitude));
    }

    return QStringLiteral("Take off");
}

QString formatMoveSummary(const MissionIntent& intent)
{
    const QString direction = intent.parameters.value(VoiceCommandParam::direction()).toString().trimmed();
    const std::optional<double> distance = finitePositiveParam(intent.parameters, VoiceCommandParam::distance());
    const std::optional<double> speed = finitePositiveParam(intent.parameters, VoiceCommandParam::speed());

    QString summary = QStringLiteral("Move");

    if (!direction.isEmpty()) {
        summary += QStringLiteral(" %1").arg(direction);
    }

    if (distance.has_value()) {
        summary += QStringLiteral(" %1 m").arg(formatNumber(*distance));
    }

    if (speed.has_value()) {
        summary += QStringLiteral(" at %1 m/s").arg(formatNumber(*speed));
    }

    return summary;
}

QString formatOrbitSummary(const MissionIntent& intent)
{
    const std::optional<double> altitude = finitePositiveParam(intent.parameters, VoiceCommandParam::altitude());
    const std::optional<double> radius = finitePositiveParam(intent.parameters, VoiceCommandParam::distance());
    const std::optional<double> speed = finitePositiveParam(intent.parameters, VoiceCommandParam::speed());

    QString summary = QStringLiteral("Orbit");
    if (intent.parameters.contains(VoiceCommandParam::waypointNumber())) {
        summary +=
            QStringLiteral(" waypoint %1").arg(intent.parameters.value(VoiceCommandParam::waypointNumber()).toInt());
    } else {
        summary += QStringLiteral(" around current position");
    }

    if (altitude.has_value()) {
        summary += QStringLiteral(" at %1 m").arg(formatNumber(*altitude));
    }

    summary +=
        QStringLiteral(" (radius %1 m)").arg(formatNumber(radius.value_or(VoiceCommandParam::defaultOrbitRadiusM)));

    if (speed.has_value()) {
        summary += QStringLiteral(" at %1 m/s").arg(formatNumber(*speed));
    }

    return summary;
}

QString formatGotoWaypointSummary(const MissionIntent& intent)
{
    const std::optional<double> altitude = finitePositiveParam(intent.parameters, VoiceCommandParam::altitude());
    const std::optional<double> speed = finitePositiveParam(intent.parameters, VoiceCommandParam::speed());

    QString summary = QStringLiteral("Go to waypoint");
    if (intent.parameters.contains(VoiceCommandParam::waypointNumber())) {
        summary += QStringLiteral(" %1").arg(intent.parameters.value(VoiceCommandParam::waypointNumber()).toInt());
    }

    if (altitude.has_value()) {
        summary += QStringLiteral(" at %1 m").arg(formatNumber(*altitude));
    }

    if (speed.has_value()) {
        summary += QStringLiteral(" at %1 m/s").arg(formatNumber(*speed));
    }

    return summary;
}

}  // namespace

GoalExpander::GoalExpander() : GoalExpander(Options{}) {}

GoalExpander::GoalExpander(const Options& options) : _options(options)
{
    _registerDefaultSingleUavRules();
}

void GoalExpander::_registerDefaultSingleUavRules()
{
    constexpr std::array<VoiceCommandAction, 10> kAtomicActions{{
        VoiceCommandAction::Arm,
        VoiceCommandAction::Disarm,
        VoiceCommandAction::Takeoff,
        VoiceCommandAction::Land,
        VoiceCommandAction::Hold,
        VoiceCommandAction::ReturnToLaunch,
        VoiceCommandAction::ChangeAltitude,
        VoiceCommandAction::ChangeHeading,
        VoiceCommandAction::Move,
        VoiceCommandAction::EmergencyStop,
    }};

    for (const VoiceCommandAction action : kAtomicActions) {
        _rules.emplace(action, &_expandAtomic);
    }

    _rules.emplace(VoiceCommandAction::Orbit, &_expandAirborneCompositeGoal);
    _rules.emplace(VoiceCommandAction::GotoWaypoint, &_expandAirborneCompositeGoal);
}

void GoalExpander::registerRule(VoiceCommandAction action, ExpansionRule rule)
{
    if (!rule) {
        return;
    }

    _rules.insert_or_assign(action, std::move(rule));
}

bool GoalExpander::hasRule(VoiceCommandAction action) const
{
    return _rules.contains(action);
}

const GoalExpander::Options& GoalExpander::options() const
{
    return _options;
}

QList<MissionIntent> GoalExpander::expand(const MissionIntent& intent, const VehicleStateSnapshot& vehicleState) const
{
    return expand(QList<MissionIntent>{intent}, vehicleState);
}

QList<MissionIntent> GoalExpander::expand(const QList<MissionIntent>& rawIntents,
                                          const VehicleStateSnapshot& vehicleState) const
{
    if (rawIntents.isEmpty()) {
        return {};
    }

    VehicleStateSnapshot projectedState = vehicleState;
    QList<MissionIntent> expanded;
    expanded.reserve(rawIntents.size() + 2);

    for (const MissionIntent& intent : rawIntents) {
        const auto ruleIt = _rules.find(intent.action);

        if (ruleIt != _rules.end()) {
            ruleIt->second(intent, projectedState, _options, expanded);
        } else {
            _expandAtomic(intent, projectedState, _options, expanded);
        }
    }

    // Track the generated steps that established each projected flight state.
    // Later goals share the same takeoff until landing or disarming ends that flight.
    qsizetype arm = -1;
    qsizetype takeoff = -1;
    for (qsizetype i = 0; i < expanded.size(); ++i) {
        auto& step = expanded[i];
        step.prerequisiteIndex = -1;
        switch (step.action) {
            case VoiceCommandAction::Arm:
                arm = step.generatedPrerequisite ? i : -1;
                break;
            case VoiceCommandAction::Takeoff:
                if (step.generatedPrerequisite) {
                    step.prerequisiteIndex = arm;
                    takeoff = i;
                }
                break;
            case VoiceCommandAction::Disarm:
            case VoiceCommandAction::EmergencyStop:
                arm = -1;
                [[fallthrough]];
            case VoiceCommandAction::Land:
            case VoiceCommandAction::ReturnToLaunch:
                takeoff = -1;
                break;
            case VoiceCommandAction::GotoWaypoint:
            case VoiceCommandAction::Orbit:
                step.prerequisiteIndex = takeoff;
                break;
            default:
                break;
        }
    }
    return expanded;
}

QList<MissionIntent> GoalExpander::expandIntents(const QList<MissionIntent>& rawIntents,
                                                 const VehicleStateSnapshot& vehicleState)
{
    return GoalExpander().expand(rawIntents, vehicleState);
}

QList<MissionIntent> GoalExpander::expandIntents(const QList<MissionIntent>& rawIntents,
                                                 const VehicleStateSnapshot& vehicleState, const Options& options)
{
    return GoalExpander(options).expand(rawIntents, vehicleState);
}

QString GoalExpander::formatDisplaySummary(const MissionIntent& intent)
{
    if (!intent.displaySummary.trimmed().isEmpty()) {
        return intent.displaySummary;
    }

    switch (intent.action) {
        case VoiceCommandAction::Takeoff:
            return formatTakeoffSummary(intent);

        case VoiceCommandAction::ChangeAltitude: {
            const std::optional<double> altitude =
                finitePositiveParam(intent.parameters, VoiceCommandParam::altitude());

            return altitude.has_value() ? QStringLiteral("Change altitude to %1 m").arg(formatNumber(*altitude))
                                        : QString(voiceCommandActionMetadata(intent.action).defaultDisplaySummary);
        }

        case VoiceCommandAction::ChangeHeading: {
            const std::optional<double> heading =
                finiteNonNegativeParam(intent.parameters, VoiceCommandParam::heading());

            return heading.has_value() ? QStringLiteral("Change heading to %1°").arg(formatNumber(*heading))
                                       : QString(voiceCommandActionMetadata(intent.action).defaultDisplaySummary);
        }

        case VoiceCommandAction::Move:
            return formatMoveSummary(intent);

        case VoiceCommandAction::Orbit:
            return formatOrbitSummary(intent);

        case VoiceCommandAction::GotoWaypoint:
            return formatGotoWaypointSummary(intent);

        case VoiceCommandAction::Arm:
        case VoiceCommandAction::Disarm:
        case VoiceCommandAction::Land:
        case VoiceCommandAction::Hold:
        case VoiceCommandAction::ReturnToLaunch:
        case VoiceCommandAction::EmergencyStop:
            return QString(voiceCommandActionMetadata(intent.action).defaultDisplaySummary);
    }

    return QString(voiceCommandActionMetadata(intent.action).defaultDisplaySummary);
}

void GoalExpander::_expandAtomic(const MissionIntent& intent, VehicleStateSnapshot& projectedState,
                                 const Options& options, QList<MissionIntent>& outSequence)
{
    Q_UNUSED(options);

    const MissionIntent resolved = copyWithResolvedSummary(intent);
    outSequence.append(resolved);

    _applyProjectedStateEffect(resolved, projectedState);
}

void GoalExpander::_expandAirborneCompositeGoal(const MissionIntent& intent, VehicleStateSnapshot& projectedState,
                                                const Options& options, QList<MissionIntent>& outSequence)
{
    if (!projectedState.isFlying) {
        if (!projectedState.isArmed) {
            outSequence.append(
                makeSynthesizedIntent(VoiceCommandAction::Arm, QStringLiteral("Arm"), intent.targetVehicleId));

            projectedState.isArmed = true;
        }

        QVariantMap takeoffParams;
        QString takeoffSummary = QStringLiteral("Take off");

        if (std::isfinite(options.defaultTakeoffAltitudeM) && options.defaultTakeoffAltitudeM > 0.0) {
            takeoffParams.insert(VoiceCommandParam::altitude(), options.defaultTakeoffAltitudeM);
            takeoffSummary = QStringLiteral("Take off to %1 m").arg(formatNumber(options.defaultTakeoffAltitudeM));

            projectedState.currentAltitudeM = options.defaultTakeoffAltitudeM;
        }

        outSequence.append(
            makeSynthesizedIntent(VoiceCommandAction::Takeoff, takeoffSummary, intent.targetVehicleId, takeoffParams));

        projectedState.isFlying = true;
    }

    MissionIntent goal = intent;
    if (goal.action == VoiceCommandAction::Orbit && !goal.parameters.contains(VoiceCommandParam::distance())) {
        goal.parameters.insert(VoiceCommandParam::distance(), VoiceCommandParam::defaultOrbitRadiusM);
    }
    outSequence.append(copyWithResolvedSummary(goal));
}

void GoalExpander::_applyProjectedStateEffect(const MissionIntent& intent, VehicleStateSnapshot& projectedState)
{
    switch (intent.action) {
        case VoiceCommandAction::Arm:
            projectedState.isArmed = true;
            break;

        case VoiceCommandAction::Disarm:
        case VoiceCommandAction::EmergencyStop:
            projectedState.isArmed = false;
            projectedState.isFlying = false;
            break;

        case VoiceCommandAction::Takeoff:
            if (projectedState.isArmed) {
                projectedState.isFlying = true;

                if (const std::optional<double> alt =
                        finitePositiveParam(intent.parameters, VoiceCommandParam::altitude())) {
                    projectedState.currentAltitudeM = *alt;
                }
            }
            break;

        case VoiceCommandAction::Land:
        case VoiceCommandAction::ReturnToLaunch:
            projectedState.isFlying = false;
            break;

        case VoiceCommandAction::ChangeAltitude:
            if (projectedState.isFlying) {
                if (const std::optional<double> alt =
                        finitePositiveParam(intent.parameters, VoiceCommandParam::altitude())) {
                    projectedState.currentAltitudeM = *alt;
                }
            }
            break;

        case VoiceCommandAction::Hold:
        case VoiceCommandAction::ChangeHeading:
        case VoiceCommandAction::Move:
        case VoiceCommandAction::Orbit:
        case VoiceCommandAction::GotoWaypoint:
            break;
    }
}
