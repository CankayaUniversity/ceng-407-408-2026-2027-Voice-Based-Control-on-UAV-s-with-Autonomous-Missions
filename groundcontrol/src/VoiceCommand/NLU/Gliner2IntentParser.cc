#include "Gliner2IntentParser.h"

#include <QtCore/QElapsedTimer>
#include <algorithm>
#include <utility>

#include "GoalExpander.h"
#include "QGCLoggingCategory.h"
#include "SlotNormalizer.h"

QGC_LOGGING_CATEGORY(Gliner2IntentParserLog, "VoiceCommand.Gliner2IntentParser")

namespace {

IntentParseResult makeFailureResult(const QString& rawTranscript, const QString& errorMessage, qint64 elapsedMs,
                                    float confidence = 0.0f)
{
    return IntentParseResult{
        .success = false,
        .rawTranscript = rawTranscript,
        .intents = {},
        .errorMessage = errorMessage,
        .confidence = confidence,
        .inferenceTimeMs = elapsedMs,
    };
}

}  // namespace

Gliner2IntentParser::Gliner2IntentParser(ClauseInferFn customInferFn) : _customInferFn(std::move(customInferFn)) {}

bool Gliner2IntentParser::initialize(const NluConfig& config)
{
    _config = config;
    if (_customInferFn) {
        _customLoaded = true;
        return true;
    }

    QString errorMessage;
    if (!_engine.initialize(config, &errorMessage)) {
        qCWarning(Gliner2IntentParserLog) << "Failed to initialize GLiNER2 ONNX engine:" << errorMessage;
        return false;
    }
    return true;
}

void Gliner2IntentParser::unload()
{
    _customLoaded = false;
    _engine.unload();
}

bool Gliner2IntentParser::isLoaded() const
{
    return _customInferFn ? _customLoaded : _engine.isLoaded();
}

NluConfig Gliner2IntentParser::config() const
{
    return _config;
}

QString Gliner2IntentParser::backendName() const
{
    return QStringLiteral("gliner2-onnx");
}

NluEngineType Gliner2IntentParser::engineType() const
{
    return NluEngineType::OnnxGliner;
}

QString Gliner2IntentParser::activeExecutionProvider() const
{
    if (_customInferFn) {
        return QStringLiteral("CustomMockProvider");
    }
    return _engine.activeExecutionProvider();
}

bool Gliner2IntentParser::_inferClause(const QString& clause, GlinerClauseOutput& out, QString* errorOut) const
{
    const QStringList& intents = Gliner2PostProcessor::intentLabels();
    const QStringList& entities = Gliner2PostProcessor::entityLabels();

    if (_customInferFn) {
        return _customInferFn(clause, intents, entities, out, errorOut);
    }

    return _engine.inferClause(clause, intents, entities, out, errorOut);
}

Gliner2IntentParser::SequenceEvalResult Gliner2IntentParser::_evaluateClauses(
    const QStringList& clauses, const VehicleStateSnapshot& vehicleState) const
{
    SequenceEvalResult seq;

    if (clauses.isEmpty()) {
        seq.errorMessage = QStringLiteral("No clauses to evaluate.");

        return seq;
    }

    float minConfidence = 1.0f;
    for (const QString& clause : clauses) {
        GlinerClauseOutput rawOutput;
        QString inferError;

        if (!_inferClause(clause, rawOutput, &inferError)) {
            seq.errorMessage = inferError.isEmpty() ? QStringLiteral("GLiNER2 inference failed.") : inferError;
            seq.minConfidence = 0.0f;

            return seq;
        }

        const ClauseConversionResult converted =
            Gliner2PostProcessor::buildIntent(rawOutput, vehicleState, _config.confidenceThreshold);

        if (!converted.success) {
            seq.errorMessage = converted.errorMessage;
            seq.minConfidence = converted.confidence;

            return seq;
        }

        minConfidence = std::min(minConfidence, converted.confidence);
        seq.rawIntents.append(converted.intent);
    }

    seq.success = !seq.rawIntents.isEmpty();
    seq.minConfidence = minConfidence;

    return seq;
}

IntentParseResult Gliner2IntentParser::parse(const QString& transcript, const VehicleStateSnapshot& vehicleState)
{
    QElapsedTimer timer;
    timer.start();

    if (!isLoaded()) {
        return makeFailureResult(transcript, QStringLiteral("GLiNER2 intent parser is not initialized."),
                                 timer.elapsed());
    }

    const QString trimmed = transcript.trimmed();

    if (trimmed.isEmpty()) {
        return makeFailureResult(transcript, QStringLiteral("Empty voice command transcript."), timer.elapsed());
    }

    const QStringList clauses = SlotNormalizer::splitClauses(trimmed);
    SequenceEvalResult evaluation = _evaluateClauses(clauses, vehicleState);

    if (!evaluation.success && clauses.size() > 1) {
        qCDebug(Gliner2IntentParserLog) << "Multi-clause evaluation failed (" << evaluation.errorMessage
                                        << "); retrying full transcript as a single clause.";
        const SequenceEvalResult singleFallback = _evaluateClauses({trimmed}, vehicleState);
        
        if (singleFallback.success) {
            evaluation = singleFallback;
        }
    }

    if (!evaluation.success) {
        return makeFailureResult(transcript, evaluation.errorMessage, timer.elapsed(), evaluation.minConfidence);
    }

    const QList<MissionIntent> expanded = GoalExpander::expandIntents(evaluation.rawIntents, vehicleState);
    if (expanded.isEmpty()) {
        return makeFailureResult(transcript, QStringLiteral("Goal expansion produced no executable intents."),
                                 timer.elapsed(), evaluation.minConfidence);
    }

    return IntentParseResult{
        .success = true,
        .rawTranscript = transcript,
        .intents = expanded,
        .errorMessage = {},
        .confidence = evaluation.minConfidence,
        .inferenceTimeMs = timer.elapsed(),
    };
}
