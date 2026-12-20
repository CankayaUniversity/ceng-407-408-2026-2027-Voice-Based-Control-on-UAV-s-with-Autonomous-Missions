#include "Gliner2PostProcessor.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "NLU/GoalExpander.h"
#include "NLU/SlotNormalizer.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(Gliner2PostProcessorLog, "VoiceCommand.Gliner2PostProcessor")

namespace {

struct IntentLabelEntry
{
    QLatin1StringView label;
    VoiceCommandAction action;
};

constexpr std::array<IntentLabelEntry, 12> kIntentLabelTable{{
    {QLatin1StringView("arm"), VoiceCommandAction::Arm},
    {QLatin1StringView("disarm"), VoiceCommandAction::Disarm},
    {QLatin1StringView("takeoff"), VoiceCommandAction::Takeoff},
    {QLatin1StringView("land"), VoiceCommandAction::Land},
    {QLatin1StringView("hold"), VoiceCommandAction::Hold},
    {QLatin1StringView("return to launch"), VoiceCommandAction::ReturnToLaunch},
    {QLatin1StringView("change altitude"), VoiceCommandAction::ChangeAltitude},
    {QLatin1StringView("change heading"), VoiceCommandAction::ChangeHeading},
    {QLatin1StringView("move"), VoiceCommandAction::Move},
    {QLatin1StringView("orbit"), VoiceCommandAction::Orbit},
    {QLatin1StringView("emergency stop"), VoiceCommandAction::EmergencyStop},
    {QLatin1StringView("go to waypoint"), VoiceCommandAction::GotoWaypoint},
}};

struct NormalizedSlots
{
    std::optional<double> altitude;
    bool sawAltitudeSpan = false;

    std::optional<double> distance;
    bool sawDistanceSpan = false;

    std::optional<QString> direction;
    bool sawDirectionSpan = false;

    std::optional<double> speed;
    bool sawSpeedSpan = false;

    std::optional<double> heading;
    bool sawHeadingSpan = false;

    std::optional<int> vehicleId;
};

bool isOodLabel(const QString& normalizedLabel)
{
    return normalizedLabel == QLatin1StringView("out of domain") || normalizedLabel == QLatin1StringView("none");
}

bool spansOverlap(const GlinerSpanCandidate& first, const GlinerSpanCandidate& second)
{
    return first.charStart < second.charEnd && second.charStart < first.charEnd;
}

ClauseConversionResult makeRejection(const QString& errorMessage, float confidence = 0.0f)
{
    qCDebug(Gliner2PostProcessorLog) << "Rejected GLiNER2 clause:" << errorMessage << "confidence=" << confidence;
    return ClauseConversionResult{
        .success = false,
        .intent = {},
        .confidence = confidence,
        .errorMessage = errorMessage,
    };
}

struct SelectedIntent
{
    std::optional<VoiceCommandAction> action;
    float score = 0.0f;
    std::optional<float> oodScore;
};

SelectedIntent selectBestIntent(const QList<GlinerIntentScore>& intentScores)
{
    SelectedIntent selected;

    for (const GlinerIntentScore& candidate : intentScores) {
        if (!std::isfinite(candidate.score)) {
            continue;
        }

        const QString normalized = candidate.label.trimmed().toLower();
        if (isOodLabel(normalized)) {
            if (!selected.oodScore.has_value() || candidate.score > *selected.oodScore) {
                selected.oodScore = candidate.score;
            }
            continue;
        }

        const std::optional<VoiceCommandAction> action = Gliner2PostProcessor::mapIntentLabel(normalized);
        if (action.has_value() && (!selected.action.has_value() || candidate.score > selected.score)) {
            selected.action = *action;
            selected.score = candidate.score;
        }
    }

    return selected;
}

NormalizedSlots extractNormalizedSlots(const QList<GlinerSpanCandidate>& keptSpans)
{
    NormalizedSlots extracted;

    for (const GlinerSpanCandidate& span : keptSpans) {
        const QString label = span.label.trimmed().toLower();

        if (label == QLatin1StringView("altitude")) {
            extracted.sawAltitudeSpan = true;

            if (!extracted.altitude.has_value()) {
                extracted.altitude = SlotNormalizer::parseDistanceMeters(span.text);
            }
        } else if (label == QLatin1StringView("distance")) {
            extracted.sawDistanceSpan = true;

            if (!extracted.distance.has_value()) {
                extracted.distance = SlotNormalizer::parseDistanceMeters(span.text);
            }
        } else if (label == QLatin1StringView("direction")) {
            extracted.sawDirectionSpan = true;

            if (!extracted.direction.has_value()) {
                extracted.direction = SlotNormalizer::parseDirection(span.text);
            }
        } else if (label == QLatin1StringView("speed")) {
            extracted.sawSpeedSpan = true;

            if (!extracted.speed.has_value()) {
                extracted.speed = SlotNormalizer::parseSpeedMetersPerSec(span.text);
            }
        } else if (label == QLatin1StringView("heading")) {
            extracted.sawHeadingSpan = true;

            if (!extracted.heading.has_value()) {
                extracted.heading = SlotNormalizer::parseHeadingDegrees(span.text);
            }
        } else if (label == QLatin1StringView("vehicle_id")) {
            if (!extracted.vehicleId.has_value()) {
                extracted.vehicleId = SlotNormalizer::parseVehicleId(span.text);
            }
        }
    }

    return extracted;
}

bool insertOptionalAltitude(const NormalizedSlots& extracted, QVariantMap& parameters, QString& errorMessage)
{
    if (!extracted.sawAltitudeSpan) {
        return true;
    }

    if (!extracted.altitude.has_value()) {
        errorMessage = QStringLiteral("Invalid altitude parameter");

        return false;
    }

    parameters.insert(VoiceCommandParam::altitude(), *extracted.altitude);
    return true;
}

bool insertOptionalSpeed(const NormalizedSlots& extracted, QVariantMap& parameters, QString& errorMessage)
{
    if (!extracted.sawSpeedSpan) {
        return true;
    }

    if (!extracted.speed.has_value()) {
        errorMessage = QStringLiteral("Invalid speed parameter");
        return false;
    }

    parameters.insert(VoiceCommandParam::speed(), *extracted.speed);

    return true;
}

bool populateMoveParameters(const NormalizedSlots& extracted, QVariantMap& parameters, QString& errorMessage)
{
    if (!extracted.direction.has_value()) {
        errorMessage = QStringLiteral("Move action requires a valid direction");

        return false;
    }
    if (!extracted.distance.has_value()) {
        errorMessage = QStringLiteral("Move action requires a positive distance");

        return false;
    }

    parameters.insert(VoiceCommandParam::direction(), *extracted.direction);
    parameters.insert(VoiceCommandParam::distance(), *extracted.distance);

    return insertOptionalSpeed(extracted, parameters, errorMessage);
}

bool populateOrbitParameters(const NormalizedSlots& extracted, QVariantMap& parameters, QString& errorMessage)
{
    if (extracted.sawDistanceSpan) {
        if (!extracted.distance.has_value() || *extracted.distance < Gliner2PostProcessor::kMinOrbitRadiusM ||
            *extracted.distance > Gliner2PostProcessor::kMaxOrbitRadiusM) {
            errorMessage = QStringLiteral("Orbit radius must be between 1 and 1000 meters");

            return false;
        }
        parameters.insert(VoiceCommandParam::distance(), *extracted.distance);
    }

    return insertOptionalAltitude(extracted, parameters, errorMessage) &&
           insertOptionalSpeed(extracted, parameters, errorMessage);
}

bool populateActionParameters(VoiceCommandAction action, const NormalizedSlots& extracted, QVariantMap& parameters,
                              QString& errorMessage)
{
    switch (action) {
        case VoiceCommandAction::Arm:
        case VoiceCommandAction::Disarm:
        case VoiceCommandAction::Land:
        case VoiceCommandAction::Hold:
        case VoiceCommandAction::ReturnToLaunch:
        case VoiceCommandAction::EmergencyStop:
            return true;

        case VoiceCommandAction::Takeoff:
            if (!extracted.sawAltitudeSpan && extracted.distance.has_value()) {
                parameters.insert(VoiceCommandParam::altitude(), *extracted.distance);

                return true;
            }

            return insertOptionalAltitude(extracted, parameters, errorMessage);

        case VoiceCommandAction::ChangeAltitude: {
            const std::optional<double> resolvedAltitude =
                extracted.sawAltitudeSpan ? extracted.altitude : extracted.distance;

            if (!resolvedAltitude.has_value()) {
                errorMessage = QStringLiteral("ChangeAltitude action requires a positive altitude");
                return false;
            }
            parameters.insert(VoiceCommandParam::altitude(), *resolvedAltitude);

            return true;
        }

        case VoiceCommandAction::ChangeHeading:
            if (!extracted.heading.has_value()) {
                errorMessage = QStringLiteral("ChangeHeading action requires a heading between 0 and 360 degrees");
                return false;
            }

            parameters.insert(VoiceCommandParam::heading(), *extracted.heading);

            return true;

        case VoiceCommandAction::Move:
            return populateMoveParameters(extracted, parameters, errorMessage);

        case VoiceCommandAction::Orbit:
            return populateOrbitParameters(extracted, parameters, errorMessage);

        case VoiceCommandAction::GotoWaypoint:
            return insertOptionalAltitude(extracted, parameters, errorMessage) &&
                   insertOptionalSpeed(extracted, parameters, errorMessage);
    }

    errorMessage = QStringLiteral("Unsupported action");

    return false;
}

}  // namespace

const QStringList& Gliner2PostProcessor::intentLabels()
{
    static const QStringList kLabels{
        QStringLiteral("arm"),
        QStringLiteral("disarm"),
        QStringLiteral("takeoff"),
        QStringLiteral("land"),
        QStringLiteral("hold"),
        QStringLiteral("return to launch"),
        QStringLiteral("change altitude"),
        QStringLiteral("change heading"),
        QStringLiteral("move"),
        QStringLiteral("orbit"),
        QStringLiteral("emergency stop"),
        QStringLiteral("go to waypoint"),
    };
    return kLabels;
}

const QStringList& Gliner2PostProcessor::entityLabels()
{
    static const QStringList kLabels{
        QStringLiteral("altitude"), QStringLiteral("distance"), QStringLiteral("direction"),
        QStringLiteral("speed"),    QStringLiteral("heading"),  QStringLiteral("vehicle_id"),
    };

    return kLabels;
}

std::optional<VoiceCommandAction> Gliner2PostProcessor::mapIntentLabel(QStringView label)
{
    const QString normalized = label.trimmed().toString().toLower();
    for (const IntentLabelEntry& entry : kIntentLabelTable) {
        if (normalized == entry.label) {
            return entry.action;
        }
    }

    return std::nullopt;
}

QList<GlinerSpanCandidate> Gliner2PostProcessor::applySpanNms(const QList<GlinerSpanCandidate>& spans, float minScore)
{
    QList<GlinerSpanCandidate> filtered;
    filtered.reserve(spans.size());

    for (const GlinerSpanCandidate& span : spans) {
        if (std::isfinite(span.score) && span.score >= minScore) {
            filtered.append(span);
        }
    }

    std::stable_sort(filtered.begin(), filtered.end(),
                     [](const GlinerSpanCandidate& a, const GlinerSpanCandidate& b) { return a.score > b.score; });

    QList<GlinerSpanCandidate> kept;
    kept.reserve(filtered.size());

    for (const GlinerSpanCandidate& candidate : filtered) {
        const bool overlapsExisting =
            std::any_of(kept.cbegin(), kept.cend(),
                        [&candidate](const GlinerSpanCandidate& existing) { return spansOverlap(existing, candidate); });

        if (!overlapsExisting) {
            kept.append(candidate);
        }
    }

    return kept;
}

ClauseConversionResult Gliner2PostProcessor::buildIntent(const GlinerClauseOutput& output,
                                                         const VehicleStateSnapshot& vehicleState,
                                                         float confidenceThreshold, float slotThreshold)
{
    const SelectedIntent selected = selectBestIntent(output.intentScores);
    if (!selected.action.has_value()) {
        return makeRejection(QStringLiteral("No valid intent predicted"));
    }

    if (selected.oodScore.has_value() && *selected.oodScore > selected.score) {
        return makeRejection(QStringLiteral("Clause classified as out of domain"), selected.score);
    }

    if (selected.score < confidenceThreshold) {
        return makeRejection(QStringLiteral("Intent confidence below threshold"), selected.score);
    }

    const QList<GlinerSpanCandidate> keptSpans = applySpanNms(output.spans, slotThreshold);
    const NormalizedSlots extracted = extractNormalizedSlots(keptSpans);

    QVariantMap parameters;
    QString paramError;
    
    if (!populateActionParameters(*selected.action, extracted, parameters, paramError)) {
        return makeRejection(paramError, selected.score);
    }

    MissionIntent intent;
    intent.action = *selected.action;
    intent.parameters = parameters;
    intent.targetVehicleId = extracted.vehicleId.value_or(vehicleState.vehicleId);
    intent.displaySummary = GoalExpander::formatDisplaySummary(intent);

    return ClauseConversionResult{
        .success = true,
        .intent = intent,
        .confidence = selected.score,
        .errorMessage = {},
    };
}
