#pragma once

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <functional>

#include "Gliner2OnnxEngine.h"
#include "Gliner2PostProcessor.h"
#include "IntentParserInterface.h"

/// \brief GLiNER2 ONNX intent parser implementing IntentParserInterface.
///
/// Orchestrates regex-free clause splitting (SlotNormalizer), ONNX Runtime inference
/// (Gliner2OnnxEngine), post-processing/OOD gating (Gliner2PostProcessor), and
/// neuro-symbolic HTN goal expansion (GoalExpander).
class Gliner2IntentParser final : public IntentParserInterface
{
public:
    using ClauseInferFn =
        std::function<bool(const QString& clause, const QStringList& intentLabels, const QStringList& entityLabels,
                           GlinerClauseOutput& out, QString* errorOut)>;

    Gliner2IntentParser() = default;
    explicit Gliner2IntentParser(ClauseInferFn customInferFn);

    bool initialize(const NluConfig& config) override;
    void unload() override;
    bool isLoaded() const override;
    NluConfig config() const override;

    IntentParseResult parse(const QString& transcript, const VehicleStateSnapshot& vehicleState = {}) override;

    QString backendName() const override;
    NluEngineType engineType() const override;

    QString activeExecutionProvider() const;

private:
    struct SequenceEvalResult
    {
        bool success = false;
        QList<MissionIntent> rawIntents;
        float minConfidence = 0.0f;
        QString errorMessage;
    };

    bool _inferClause(const QString& clause, GlinerClauseOutput& out, QString* errorOut) const;
    SequenceEvalResult _evaluateClauses(const QStringList& clauses, const VehicleStateSnapshot& vehicleState) const;

    Gliner2OnnxEngine _engine;
    ClauseInferFn _customInferFn;
    NluConfig _config;
    bool _customLoaded = false;
};
