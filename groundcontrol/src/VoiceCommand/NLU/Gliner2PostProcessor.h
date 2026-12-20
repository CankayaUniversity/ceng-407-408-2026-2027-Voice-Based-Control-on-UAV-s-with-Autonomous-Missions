#pragma once

#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QStringView>
#include <optional>

#include "MissionIntent.h"
#include "VehicleStateSnapshot.h"

struct GlinerIntentScore
{
    QString label;
    float score = 0.0f;
};

struct GlinerSpanCandidate
{
    QString label;
    QString text;
    int charStart = 0;
    int charEnd = 0;
    float score = 0.0f;
};

struct GlinerClauseOutput
{
    QList<GlinerIntentScore> intentScores;
    QList<GlinerSpanCandidate> spans;
};

struct ClauseConversionResult
{
    bool success = false;
    MissionIntent intent;
    float confidence = 0.0f;
    QString errorMessage;
};

/// Regex-free post-processor converting GLiNER2 clause classification and span
/// extraction outputs into validated Phase 2 single-UAV MissionIntent objects.
class Gliner2PostProcessor
{
public:
    static constexpr float kDefaultSlotThreshold = 0.35f;
    static constexpr double kMinOrbitRadiusM = 1.0;
    static constexpr double kMaxOrbitRadiusM = 1000.0;

    Gliner2PostProcessor() = delete;

    static const QStringList& intentLabels();
    static const QStringList& entityLabels();
    static std::optional<VoiceCommandAction> mapIntentLabel(QStringView label);

    static QList<GlinerSpanCandidate> applySpanNms(const QList<GlinerSpanCandidate>& spans, float minScore);

    static ClauseConversionResult buildIntent(const GlinerClauseOutput& output,
                                              const VehicleStateSnapshot& vehicleState, float confidenceThreshold,
                                              float slotThreshold = kDefaultSlotThreshold);
};
