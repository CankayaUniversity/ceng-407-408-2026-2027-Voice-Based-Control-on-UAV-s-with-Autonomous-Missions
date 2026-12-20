#include "Gliner2IntentParserTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>
#include <QtTest/QTest>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "NLU/Gliner2IntentParser.h"
#include "NLU/Gliner2OnnxEngine.h"
#include "NLU/GoalExpander.h"

namespace {

constexpr int kOnnxFloat = 1;
constexpr int kOnnxInt64 = 7;
constexpr int kOnnxBool = 9;
constexpr int kAttrInt = 2;

using ByteVec = std::vector<uint8_t>;

void appendVarint(ByteVec& out, uint64_t value)
{
    while (value >= 0x80) {
        out.push_back(static_cast<uint8_t>((value & 0x7FU) | 0x80U));
        value >>= 7;
    }
    out.push_back(static_cast<uint8_t>(value));
}

void appendTag(ByteVec& out, int fieldNumber, int wireType)
{
    appendVarint(out, static_cast<uint64_t>((fieldNumber << 3) | wireType));
}

void appendVarintField(ByteVec& out, int fieldNumber, uint64_t value)
{
    appendTag(out, fieldNumber, 0);
    appendVarint(out, value);
}

void appendBytesField(ByteVec& out, int fieldNumber, const ByteVec& payload)
{
    appendTag(out, fieldNumber, 2);
    appendVarint(out, payload.size());
    out.insert(out.end(), payload.begin(), payload.end());
}

void appendStringField(ByteVec& out, int fieldNumber, const std::string& str)
{
    appendTag(out, fieldNumber, 2);
    appendVarint(out, str.size());
    out.insert(out.end(), str.begin(), str.end());
}

void appendFloatField(ByteVec& out, int fieldNumber, float value)
{
    appendTag(out, fieldNumber, 5);
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<uint8_t>((bits >> (i * 8)) & 0xFFU));
    }
}

ByteVec makeValueInfo(const std::string& name, int elemType, const std::vector<std::string>& dims)
{
    ByteVec shape;
    for (const std::string& dim : dims) {
        ByteVec d;
        bool isNumber = !dim.empty();
        for (char ch : dim) {
            if (ch < '0' || ch > '9') {
                isNumber = false;
                break;
            }
        }
        if (isNumber) {
            appendVarintField(d, 1, static_cast<uint64_t>(std::stoll(dim)));
        } else {
            appendStringField(d, 2, dim);
        }
        appendBytesField(shape, 1, d);
    }

    ByteVec tensorType;
    appendVarintField(tensorType, 1, static_cast<uint64_t>(elemType));
    appendBytesField(tensorType, 2, shape);

    ByteVec typeProto;
    appendBytesField(typeProto, 1, tensorType);

    ByteVec valueInfo;
    appendStringField(valueInfo, 1, name);
    appendBytesField(valueInfo, 2, typeProto);
    return valueInfo;
}

ByteVec makeIntAttribute(const std::string& name, int64_t value)
{
    ByteVec attr;
    appendStringField(attr, 1, name);
    appendVarintField(attr, 3, static_cast<uint64_t>(value));
    appendVarintField(attr, 20, kAttrInt);
    return attr;
}

ByteVec makeNode(const std::string& opType, const std::vector<std::string>& inputs,
                 const std::vector<std::string>& outputs, const std::vector<ByteVec>& attrs = {})
{
    ByteVec node;
    for (const std::string& in : inputs) {
        appendStringField(node, 1, in);
    }
    for (const std::string& out : outputs) {
        appendStringField(node, 2, out);
    }
    appendStringField(node, 4, opType);
    for (const ByteVec& attr : attrs) {
        appendBytesField(node, 5, attr);
    }
    return node;
}

ByteVec makeFloatTensor(const std::string& name, const std::vector<int64_t>& dims, const std::vector<float>& values)
{
    ByteVec tensor;
    for (int64_t d : dims) {
        appendVarintField(tensor, 1, static_cast<uint64_t>(d));
    }
    appendVarintField(tensor, 2, kOnnxFloat);
    for (float v : values) {
        appendFloatField(tensor, 4, v);
    }
    appendStringField(tensor, 8, name);
    return tensor;
}

ByteVec makeInt64Tensor(const std::string& name, const std::vector<int64_t>& dims, const std::vector<int64_t>& values)
{
    ByteVec tensor;
    for (int64_t d : dims) {
        appendVarintField(tensor, 1, static_cast<uint64_t>(d));
    }
    appendVarintField(tensor, 2, kOnnxInt64);
    for (int64_t v : values) {
        appendVarintField(tensor, 7, static_cast<uint64_t>(v));
    }
    appendStringField(tensor, 8, name);
    return tensor;
}

ByteVec wrapModel(const ByteVec& graph)
{
    ByteVec opset;
    appendVarintField(opset, 2, 13);

    ByteVec model;
    appendVarintField(model, 1, 7);
    appendBytesField(model, 7, graph);
    appendBytesField(model, 8, opset);
    return model;
}

// encoder.onnx: (input_ids[1,S], attention_mask[1,S]) -> hidden_states[1,S,2]
ByteVec buildSyntheticEncoderOnnx()
{
    ByteVec graph;
    appendBytesField(graph, 1, makeNode("Cast", {"input_ids"}, {"ids_f"}, {makeIntAttribute("to", kOnnxFloat)}));
    appendBytesField(graph, 1, makeNode("Cast", {"attention_mask"}, {"mask_f"}, {makeIntAttribute("to", kOnnxFloat)}));
    appendBytesField(graph, 1, makeNode("Mul", {"ids_f", "mask_f"}, {"masked"}));
    appendBytesField(graph, 1, makeNode("Unsqueeze", {"masked", "axes_2"}, {"unsq"}));
    appendBytesField(graph, 1, makeNode("Mul", {"unsq", "scale_2"}, {"hidden_states"}));
    appendStringField(graph, 2, "synthetic_encoder");
    appendBytesField(graph, 5, makeInt64Tensor("axes_2", {1}, {2}));
    appendBytesField(graph, 5, makeFloatTensor("scale_2", {2}, {0.01f, 0.02f}));
    appendBytesField(graph, 11, makeValueInfo("input_ids", kOnnxInt64, {"1", "seq_len"}));
    appendBytesField(graph, 11, makeValueInfo("attention_mask", kOnnxInt64, {"1", "seq_len"}));
    appendBytesField(graph, 12, makeValueInfo("hidden_states", kOnnxFloat, {"1", "seq_len", "2"}));
    return wrapModel(graph);
}

// classifier.onnx: label_embeddings[N,2] -> logits[N]
ByteVec buildSyntheticClassifierOnnx()
{
    ByteVec graph;
    appendBytesField(graph, 1, makeNode("MatMul", {"label_embeddings", "cls_w"}, {"logits"}));
    appendStringField(graph, 2, "synthetic_classifier");
    appendBytesField(graph, 5, makeFloatTensor("cls_w", {2}, {1.0f, 0.5f}));
    appendBytesField(graph, 11, makeValueInfo("label_embeddings", kOnnxFloat, {"num_labels", "2"}));
    appendBytesField(graph, 12, makeValueInfo("logits", kOnnxFloat, {"num_labels"}));
    return wrapModel(graph);
}

// count_embed.onnx: label_embeddings[E,2] -> transformed_labels[E,2]
ByteVec buildSyntheticCountEmbedOnnx()
{
    ByteVec graph;
    appendBytesField(graph, 1, makeNode("Identity", {"label_embeddings"}, {"transformed_labels"}));
    appendStringField(graph, 2, "synthetic_count_embed");
    appendBytesField(graph, 11, makeValueInfo("label_embeddings", kOnnxFloat, {"num_entities", "2"}));
    appendBytesField(graph, 12, makeValueInfo("transformed_labels", kOnnxFloat, {"num_entities", "2"}));
    return wrapModel(graph);
}

// span_rep.onnx: (token_embeddings[1,W,2], span_idx[1,S,2], span_mask[1,S]) -> span_rep[1,S,2]
ByteVec buildSyntheticSpanRepOnnx()
{
    ByteVec graph;
    appendBytesField(graph, 1, makeNode("Cast", {"span_mask"}, {"mask_f"}, {makeIntAttribute("to", kOnnxFloat)}));
    appendBytesField(graph, 1, makeNode("Unsqueeze", {"mask_f", "axes_2"}, {"mask_u"}));
    appendBytesField(graph, 1, makeNode("Mul", {"mask_u", "span_scale"}, {"span_rep"}));
    appendStringField(graph, 2, "synthetic_span_rep");
    appendBytesField(graph, 5, makeInt64Tensor("axes_2", {1}, {2}));
    appendBytesField(graph, 5, makeFloatTensor("span_scale", {2}, {0.5f, 0.25f}));
    appendBytesField(graph, 11, makeValueInfo("token_embeddings", kOnnxFloat, {"1", "num_words", "2"}));
    appendBytesField(graph, 11, makeValueInfo("span_idx", kOnnxInt64, {"1", "num_spans", "2"}));
    appendBytesField(graph, 11, makeValueInfo("span_mask", kOnnxBool, {"1", "num_spans"}));
    appendBytesField(graph, 12, makeValueInfo("span_rep", kOnnxFloat, {"1", "num_spans", "2"}));
    return wrapModel(graph);
}

// boundary_marginals.onnx: (token_states[1,W,2], text_mask[1,W], query_states[1,Q,2], query_mask[1,Q])
//   -> (start_logits[1,Q,W+1], end_logits[1,Q,W+1])
ByteVec buildSyntheticBoundaryMarginalsOnnx()
{
    ByteVec graph;
    appendBytesField(graph, 1, makeNode("Cast", {"text_mask"}, {"tm_f"}, {makeIntAttribute("to", kOnnxFloat)}));
    appendBytesField(graph, 1, makeNode("Cast", {"query_mask"}, {"qm_f"}, {makeIntAttribute("to", kOnnxFloat)}));
    appendBytesField(graph, 1, makeNode("Unsqueeze", {"tm_f", "axis_1"}, {"tm_u"}));
    appendBytesField(graph, 1, makeNode("Unsqueeze", {"qm_f", "axis_2"}, {"qm_u"}));
    appendBytesField(graph, 1, makeNode("Mul", {"qm_u", "tm_u"}, {"sim"}));
    appendBytesField(graph, 1, makeNode("Pad", {"sim", "pad_start"}, {"start_logits"}));
    appendBytesField(graph, 1, makeNode("Pad", {"sim", "pad_end"}, {"end_logits"}));
    appendStringField(graph, 2, "synthetic_boundary_marginals");
    appendBytesField(graph, 5, makeInt64Tensor("axis_1", {1}, {1}));
    appendBytesField(graph, 5, makeInt64Tensor("axis_2", {1}, {2}));
    appendBytesField(graph, 5, makeInt64Tensor("pad_start", {6}, {0, 0, 0, 0, 0, 1}));
    appendBytesField(graph, 5, makeInt64Tensor("pad_end", {6}, {0, 0, 1, 0, 0, 0}));
    appendBytesField(graph, 11, makeValueInfo("token_states", kOnnxFloat, {"1", "num_words", "2"}));
    appendBytesField(graph, 11, makeValueInfo("text_mask", kOnnxBool, {"1", "num_words"}));
    appendBytesField(graph, 11, makeValueInfo("query_states", kOnnxFloat, {"1", "num_entities", "2"}));
    appendBytesField(graph, 11, makeValueInfo("query_mask", kOnnxBool, {"1", "num_entities"}));
    appendBytesField(graph, 12, makeValueInfo("start_logits", kOnnxFloat, {"1", "num_entities", "num_boundaries"}));
    appendBytesField(graph, 12, makeValueInfo("end_logits", kOnnxFloat, {"1", "num_entities", "num_boundaries"}));
    return wrapModel(graph);
}

// boundary_scorer.onnx: (..., candidate_indices[1,Q,C,2], candidate_valid_mask[1,Q,C]) -> candidate_logits[1,Q,C]
ByteVec buildSyntheticBoundaryScorerOnnx()
{
    ByteVec graph;
    appendBytesField(graph, 1,
                     makeNode("Cast", {"candidate_valid_mask"}, {"mask_f"}, {makeIntAttribute("to", kOnnxFloat)}));
    appendBytesField(graph, 1, makeNode("Mul", {"mask_f", "score_scale"}, {"candidate_logits"}));
    appendStringField(graph, 2, "synthetic_boundary_scorer");
    appendBytesField(graph, 5, makeFloatTensor("score_scale", {1}, {2.0f}));
    appendBytesField(graph, 11, makeValueInfo("token_states", kOnnxFloat, {"1", "num_words", "2"}));
    appendBytesField(graph, 11, makeValueInfo("text_mask", kOnnxBool, {"1", "num_words"}));
    appendBytesField(graph, 11, makeValueInfo("query_states", kOnnxFloat, {"1", "num_entities", "2"}));
    appendBytesField(graph, 11, makeValueInfo("query_mask", kOnnxBool, {"1", "num_entities"}));
    appendBytesField(graph, 11,
                     makeValueInfo("candidate_indices", kOnnxInt64, {"1", "num_entities", "num_candidates", "2"}));
    appendBytesField(graph, 11,
                     makeValueInfo("candidate_valid_mask", kOnnxBool, {"1", "num_entities", "num_candidates"}));
    appendBytesField(graph, 12, makeValueInfo("candidate_logits", kOnnxFloat, {"1", "num_entities", "num_candidates"}));
    return wrapModel(graph);
}

bool writeFile(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    return file.write(bytes) == bytes.size();
}

bool writeBytes(const QString& path, const ByteVec& data)
{
    return writeFile(path, QByteArray(reinterpret_cast<const char*>(data.data()), static_cast<qsizetype>(data.size())));
}

QByteArray minimalTokenizerJson()
{
    return QByteArrayLiteral(R"({
  "version": "1.0",
  "added_tokens": [
    {"id": 0, "content": "[PAD]", "special": true},
    {"id": 1, "content": "[CLS]", "special": true},
    {"id": 2, "content": "[SEP]", "special": true},
    {"id": 3, "content": "[UNK]", "special": true},
    {"id": 4, "content": "[P]", "special": true},
    {"id": 5, "content": "[L]", "special": true},
    {"id": 6, "content": "[E]", "special": true},
    {"id": 7, "content": "[SEP_STRUCT]", "special": true},
    {"id": 8, "content": "[SEP_TEXT]", "special": true}
  ],
  "normalizer": {"type": "Lowercase"},
  "model": {
    "type": "WordPiece",
    "unk_token": "[UNK]",
    "continuing_subword_prefix": "##",
    "max_input_chars_per_word": 100,
    "vocab": {
      "[PAD]": 0, "[CLS]": 1, "[SEP]": 2, "[UNK]": 3,
      "[P]": 4, "[L]": 5, "[E]": 6, "[SEP_STRUCT]": 7, "[SEP_TEXT]": 8,
      "move": 9, "forward": 10, "20": 11, "meters": 12,
      "arm": 13, "take": 14, "off": 15, "intent": 16, "entities": 17
    }
  }
})");
}

QByteArray minimalManifestJson()
{
    return QByteArrayLiteral(R"({
  "backend": "gliner2",
  "extractor": "span",
  "model_id": "synthetic-test-gliner2",
  "schema_version": 1,
  "format": "modular",
  "max_width": 2,
  "hidden_size": 2,
  "files": {
    "encoder": "encoder.onnx",
    "classifier": "classifier.onnx",
    "span_rep": "span_rep.onnx",
    "count_embed": "count_embed.onnx",
    "tokenizer": "tokenizer.json"
  }
})");
}

QByteArray minimalBoundaryManifestJson()
{
    return QByteArrayLiteral(R"({
  "backend": "gliner2",
  "extractor": "boundary",
  "model_id": "synthetic-test-gliner2.5",
  "schema_version": 1,
  "format": "modular",
  "hidden_size": 2,
  "boundary": {
    "start_top_k": 12,
    "end_top_k": 12,
    "candidate_budget": 128
  },
  "files": {
    "encoder": "encoder.onnx",
    "classifier": "classifier.onnx",
    "boundary_marginals": "boundary_marginals.onnx",
    "boundary_scorer": "boundary_scorer.onnx",
    "tokenizer": "tokenizer.json"
  }
})");
}

VehicleStateSnapshot makeVehicleState(bool armed, bool flying, int vehicleId = 1)
{
    VehicleStateSnapshot state;
    state.isConnected = true;
    state.vehicleId = vehicleId;
    state.isArmed = armed;
    state.isFlying = flying;
    state.currentAltitudeM = flying ? 15.0 : 0.0;
    return state;
}

GlinerClauseOutput makeClauseOutput(const QString& intentLabel, float intentScore,
                                    const QList<GlinerSpanCandidate>& spans = {})
{
    GlinerClauseOutput out;
    out.intentScores.append(GlinerIntentScore{.label = intentLabel, .score = intentScore});
    out.spans = spans;
    return out;
}

}  // namespace

void Gliner2IntentParserTest::_testSyntheticModularOnnxRoundTrip()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QDir dir(tempDir.path());

    QVERIFY(writeFile(dir.filePath(QStringLiteral("tokenizer.json")), minimalTokenizerJson()));
    QVERIFY(writeFile(dir.filePath(QStringLiteral("nlu_manifest.json")), minimalManifestJson()));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("encoder.onnx")), buildSyntheticEncoderOnnx()));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("classifier.onnx")), buildSyntheticClassifierOnnx()));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("span_rep.onnx")), buildSyntheticSpanRepOnnx()));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("count_embed.onnx")), buildSyntheticCountEmbedOnnx()));

    NluConfig cfg;
    cfg.modelPath = dir.absolutePath();
    cfg.threadCount = 2;
    cfg.useGpu = false;
    cfg.confidenceThreshold = 0.5f;

    Gliner2OnnxEngine engine;
    QString err;
    QVERIFY2(engine.initialize(cfg, &err), qPrintable(err));
    QVERIFY(engine.isLoaded());
    QCOMPARE(engine.activeExecutionProvider(), QStringLiteral("CPUExecutionProvider"));
    QCOMPARE(engine.maxSpanWidth(), 2);

    const QString clause = QStringLiteral("move forward 20 meters");
    const QStringList intents = Gliner2PostProcessor::intentLabels();
    const QStringList entities = Gliner2PostProcessor::entityLabels();

    GlinerClauseOutput output;
    QVERIFY2(engine.inferClause(clause, intents, entities, output, &err), qPrintable(err));
    QCOMPARE(output.intentScores.size(), intents.size());
    for (const GlinerIntentScore& score : output.intentScores) {
        QVERIFY(score.score > 0.0f && score.score < 1.0f);
    }

    // 4 words with max_width=2 -> 7 valid word spans * entityLabels.size()
    QCOMPARE(output.spans.size(), 7 * entities.size());
    for (const GlinerSpanCandidate& span : output.spans) {
        QVERIFY(span.charStart >= 0);
        QVERIFY(span.charEnd > span.charStart);
        QVERIFY(span.charEnd <= clause.size());
        QCOMPARE(span.text, clause.mid(span.charStart, span.charEnd - span.charStart));
        QVERIFY(span.score > 0.0f && span.score < 1.0f);
    }

    // Verify unload() and clean re-initialize()
    engine.unload();
    QVERIFY(!engine.isLoaded());
    QVERIFY(!engine.inferClause(clause, intents, entities, output, &err));
    QVERIFY(engine.initialize(cfg, &err));
    QVERIFY(engine.isLoaded());

    // Verify optional sub-graph fallback when count_embed.onnx and span_rep.onnx are absent
    QVERIFY(QFile::remove(dir.filePath(QStringLiteral("count_embed.onnx"))));
    QVERIFY(QFile::remove(dir.filePath(QStringLiteral("span_rep.onnx"))));
    QVERIFY2(engine.initialize(cfg, &err), qPrintable(err));
    GlinerClauseOutput fallbackOut;
    QVERIFY2(engine.inferClause(clause, intents, entities, fallbackOut, &err), qPrintable(err));
    QCOMPARE(fallbackOut.intentScores.size(), intents.size());
    QCOMPARE(fallbackOut.spans.size(), 7 * entities.size());
}

void Gliner2IntentParserTest::_testSyntheticBoundaryExtractorRoundTrip()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QDir dir(tempDir.path());

    QVERIFY(writeFile(dir.filePath(QStringLiteral("tokenizer.json")), minimalTokenizerJson()));
    QVERIFY(writeFile(dir.filePath(QStringLiteral("nlu_manifest.json")), minimalBoundaryManifestJson()));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("encoder.onnx")), buildSyntheticEncoderOnnx()));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("classifier.onnx")), buildSyntheticClassifierOnnx()));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("boundary_marginals.onnx")), buildSyntheticBoundaryMarginalsOnnx()));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("boundary_scorer.onnx")), buildSyntheticBoundaryScorerOnnx()));

    Gliner2OnnxEngine engine;
    NluConfig config;
    config.modelPath = dir.absolutePath();
    config.threadCount = 2;
    config.useGpu = false;

    QString error;
    QVERIFY2(engine.initialize(config, &error), qPrintable(error));
    QVERIFY(engine.isLoaded());
    QCOMPARE(engine.extractorType(), GlinerExtractorType::Boundary);
    QCOMPARE(engine.activeExecutionProvider(), QStringLiteral("CPUExecutionProvider"));

    // 10-word input proves GLiNER2.5 BoundaryExtractor extracts spans wider than GLiNER2's max_width=8.
    const QString longUtterance = QStringLiteral("move forward 20 meters move forward 20 meters move forward");
    GlinerClauseOutput out;
    QVERIFY2(engine.inferClause(longUtterance, Gliner2PostProcessor::intentLabels(),
                                Gliner2PostProcessor::entityLabels(), out, &error),
             qPrintable(error));
    QCOMPARE(out.intentScores.size(), Gliner2PostProcessor::intentLabels().size());
    QVERIFY(!out.spans.isEmpty());

    bool foundFull10WordSpan = false;
    for (const GlinerSpanCandidate& span : out.spans) {
        QVERIFY(span.score > 0.85f && span.score < 0.90f);  // sigmoid(2.0) ~= 0.8808
        if (span.charStart == 0 && span.charEnd == longUtterance.size()) {
            foundFull10WordSpan = true;
            QCOMPARE(span.text, longUtterance);
        }
    }
    QVERIFY2(foundFull10WordSpan, "BoundaryExtractor must support unconstrained spans longer than 8 words");

    // Verify auto-detection of BoundaryExtractor without a manifest file when boundary_*.onnx exist.
    QVERIFY(QFile::remove(dir.filePath(QStringLiteral("nlu_manifest.json"))));
    engine.unload();
    QVERIFY(!engine.isLoaded());
    QVERIFY2(engine.initialize(config, &error), qPrintable(error));
    QCOMPARE(engine.extractorType(), GlinerExtractorType::Boundary);

    engine.unload();
    QVERIFY(!engine.isLoaded());
}

void Gliner2IntentParserTest::_testGpuFallbackAndErrorHandling()
{
    ignoreLogMessage("VoiceCommand.OnnxRuntimeHelper", QtWarningMsg,
                     QRegularExpression(QStringLiteral("GPU acceleration requested|Failed to enable")));
    ignoreLogMessage("VoiceCommand.Gliner2IntentParser", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Failed to initialize GLiNER2 ONNX engine")));

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QDir dir(tempDir.path());

    QVERIFY(writeFile(dir.filePath(QStringLiteral("tokenizer.json")), minimalTokenizerJson()));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("encoder.onnx")), buildSyntheticEncoderOnnx()));

    Gliner2IntentParser parser;
    QVERIFY(!parser.isLoaded());
    QCOMPARE(parser.backendName(), QStringLiteral("gliner2-onnx"));
    QCOMPARE(parser.engineType(), NluEngineType::OnnxGliner);

    // Unloaded parser rejects cleanly
    const IntentParseResult unloadedRes = parser.parse(QStringLiteral("arm"));
    QVERIFY(!unloadedRes.success);
    QCOMPARE(unloadedRes.confidence, 0.0f);

    // Missing path fails initialization cleanly
    NluConfig missingCfg;
    missingCfg.modelPath = dir.filePath(QStringLiteral("does-not-exist"));
    QVERIFY(!parser.initialize(missingCfg));
    QVERIFY(!parser.isLoaded());

    // GPU request falls back cleanly to CPU (or available GPU EP)
    NluConfig gpuCfg;
    gpuCfg.modelPath = dir.absolutePath();
    gpuCfg.useGpu = true;
    gpuCfg.threadCount = 2;
    QVERIFY(parser.initialize(gpuCfg));
    QVERIFY(parser.isLoaded());
    QVERIFY(!parser.activeExecutionProvider().isEmpty());

    // Empty/whitespace transcript rejected cleanly
    const IntentParseResult emptyRes = parser.parse(QStringLiteral("   "));
    QVERIFY(!emptyRes.success);
    QCOMPARE(emptyRes.confidence, 0.0f);
    QVERIFY(emptyRes.inferenceTimeMs >= 0);

    parser.unload();
    QVERIFY(!parser.isLoaded());
}

void Gliner2IntentParserTest::_testAtomicAndEmergencyStopCommands()
{
    Gliner2IntentParser parser(
        [](const QString& clause, const QStringList&, const QStringList&, GlinerClauseOutput& out, QString*) -> bool {
            const QString lower = clause.toLower();
            if (lower.contains(QStringLiteral("acil durdur")) || lower.contains(QStringLiteral("emergency stop"))) {
                out = makeClauseOutput(QStringLiteral("emergency stop"), 0.96f);
                return true;
            }
            if (lower.contains(QStringLiteral("motorları çalıştır")) || lower == QStringLiteral("arm")) {
                out = makeClauseOutput(QStringLiteral("arm"), 0.94f);
                return true;
            }
            if (lower.contains(QStringLiteral("eve dön")) || lower.contains(QStringLiteral("return to launch"))) {
                out = makeClauseOutput(QStringLiteral("return to launch"), 0.91f);
                return true;
            }
            return false;
        });

    NluConfig cfg;
    cfg.confidenceThreshold = 0.6f;
    QVERIFY(parser.initialize(cfg));

    const VehicleStateSnapshot flying = makeVehicleState(true, true, 7);

    const IntentParseResult estopTr = parser.parse(QStringLiteral("acil durdur"), flying);
    QVERIFY(estopTr.success);
    QCOMPARE(estopTr.intents.size(), 1);
    QCOMPARE(estopTr.intents.first().action, VoiceCommandAction::EmergencyStop);
    QCOMPARE(estopTr.intents.first().targetVehicleId, 7);
    QVERIFY(std::abs(estopTr.confidence - 0.96f) < 1e-5f);

    const IntentParseResult armTr =
        parser.parse(QStringLiteral("motorları çalıştır"), makeVehicleState(false, false, 3));
    QVERIFY(armTr.success);
    QCOMPARE(armTr.intents.size(), 1);
    QCOMPARE(armTr.intents.first().action, VoiceCommandAction::Arm);
    QCOMPARE(armTr.intents.first().targetVehicleId, 3);

    const IntentParseResult rtlEn = parser.parse(QStringLiteral("return to launch"), flying);
    QVERIFY(rtlEn.success);
    QCOMPARE(rtlEn.intents.size(), 1);
    QCOMPARE(rtlEn.intents.first().action, VoiceCommandAction::ReturnToLaunch);
}

void Gliner2IntentParserTest::_testParameterizedCommands()
{
    Gliner2IntentParser parser(
        [](const QString& clause, const QStringList&, const QStringList&, GlinerClauseOutput& out, QString*) -> bool {
            if (clause.contains(QStringLiteral("move forward"))) {
                out = makeClauseOutput(QStringLiteral("move"), 0.92f,
                                       {
                                           {QStringLiteral("direction"), QStringLiteral("forward"), 5, 12, 0.90f},
                                           {QStringLiteral("distance"), QStringLiteral("20 meters"), 13, 22, 0.88f},
                                           {QStringLiteral("speed"), QStringLiteral("5 m/s"), 26, 31, 0.85f},
                                       });
                return true;
            }
            if (clause.contains(QStringLiteral("irtifayı"))) {
                out = makeClauseOutput(QStringLiteral("change altitude"), 0.89f,
                                       {{QStringLiteral("altitude"), QStringLiteral("25 metre"), 9, 17, 0.91f}});
                return true;
            }
            if (clause.contains(QStringLiteral("heading"))) {
                out = makeClauseOutput(QStringLiteral("change heading"), 0.87f,
                                       {{QStringLiteral("heading"), QStringLiteral("90 degrees"), 15, 25, 0.90f}});
                return true;
            }
            if (clause.contains(QStringLiteral("orbit"))) {
                out = makeClauseOutput(QStringLiteral("orbit"), 0.90f,
                                       {{QStringLiteral("distance"), QStringLiteral("30 meters"), 15, 24, 0.86f}});
                return true;
            }
            if (clause.contains(QStringLiteral("waypoint"))) {
                out = makeClauseOutput(QStringLiteral("go to waypoint"), 0.86f);
                return true;
            }
            return false;
        });

    NluConfig cfg;
    cfg.confidenceThreshold = 0.5f;
    QVERIFY(parser.initialize(cfg));
    const VehicleStateSnapshot flying = makeVehicleState(true, true, 1);

    const IntentParseResult moveRes = parser.parse(QStringLiteral("move forward 20 meters at 5 m/s"), flying);
    QVERIFY(moveRes.success);
    QCOMPARE(moveRes.intents.size(), 1);
    QCOMPARE(moveRes.intents.first().action, VoiceCommandAction::Move);
    QCOMPARE(moveRes.intents.first().parameters.value(VoiceCommandParam::direction()).toString(),
             QStringLiteral("forward"));
    QCOMPARE(moveRes.intents.first().parameters.value(VoiceCommandParam::distance()).toDouble(), 20.0);
    QCOMPARE(moveRes.intents.first().parameters.value(VoiceCommandParam::speed()).toDouble(), 5.0);

    const IntentParseResult altRes = parser.parse(QStringLiteral("irtifayı 25 metre yap"), flying);
    QVERIFY(altRes.success);
    QCOMPARE(altRes.intents.size(), 1);
    QCOMPARE(altRes.intents.first().action, VoiceCommandAction::ChangeAltitude);
    QCOMPARE(altRes.intents.first().parameters.value(VoiceCommandParam::altitude()).toDouble(), 25.0);

    const IntentParseResult hdgRes = parser.parse(QStringLiteral("change heading 90 degrees"), flying);
    QVERIFY(hdgRes.success);
    QCOMPARE(hdgRes.intents.size(), 1);
    QCOMPARE(hdgRes.intents.first().action, VoiceCommandAction::ChangeHeading);
    QCOMPARE(hdgRes.intents.first().parameters.value(VoiceCommandParam::heading()).toDouble(), 90.0);

    const IntentParseResult orbitRes = parser.parse(QStringLiteral("orbit radius of 30 meters"), flying);
    QVERIFY(orbitRes.success);
    QCOMPARE(orbitRes.intents.size(), 1);
    QCOMPARE(orbitRes.intents.first().action, VoiceCommandAction::Orbit);
    QCOMPARE(orbitRes.intents.first().parameters.value(VoiceCommandParam::distance()).toDouble(), 30.0);

    const IntentParseResult wpRes = parser.parse(QStringLiteral("go to waypoint"), flying);
    QVERIFY(wpRes.success);
    QCOMPARE(wpRes.intents.size(), 1);
    QCOMPARE(wpRes.intents.first().action, VoiceCommandAction::GotoWaypoint);
}

void Gliner2IntentParserTest::_testMultiStepSequenceAndSingleClauseFallback()
{
    Gliner2IntentParser parser(
        [](const QString& clause, const QStringList&, const QStringList&, GlinerClauseOutput& out, QString*) -> bool {
            const QString lower = clause.toLower();
            if (lower == QStringLiteral("take off to 15 meters")) {
                out = makeClauseOutput(QStringLiteral("takeoff"), 0.95f,
                                       {{QStringLiteral("altitude"), QStringLiteral("15 meters"), 12, 21, 0.90f}});
                return true;
            }
            if (lower == QStringLiteral("move forward 20 meters")) {
                out = makeClauseOutput(QStringLiteral("move"), 0.78f,
                                       {
                                           {QStringLiteral("direction"), QStringLiteral("forward"), 5, 12, 0.91f},
                                           {QStringLiteral("distance"), QStringLiteral("20 meters"), 13, 22, 0.89f},
                                       });
                return true;
            }
            // Single-clause fallback test: only full string succeeds
            if (lower == QStringLiteral("return to launch and land home")) {
                out = makeClauseOutput(QStringLiteral("return to launch"), 0.82f);
                return true;
            }
            return false;
        });

    NluConfig cfg;
    cfg.confidenceThreshold = 0.5f;
    QVERIFY(parser.initialize(cfg));

    const VehicleStateSnapshot armedGround = makeVehicleState(true, false, 1);
    const IntentParseResult seq =
        parser.parse(QStringLiteral("take off to 15 meters and move forward 20 meters"), armedGround);
    QVERIFY(seq.success);
    QCOMPARE(seq.intents.size(), 2);
    QCOMPARE(seq.intents.at(0).action, VoiceCommandAction::Takeoff);
    QCOMPARE(seq.intents.at(1).action, VoiceCommandAction::Move);
    QVERIFY(std::abs(seq.confidence - 0.78f) < 1e-5f);

    // Fallback when split fails on sub-clause
    const IntentParseResult fallback =
        parser.parse(QStringLiteral("return to launch and land home"), makeVehicleState(true, true, 1));
    QVERIFY(fallback.success);
    QCOMPARE(fallback.intents.size(), 1);
    QCOMPARE(fallback.intents.first().action, VoiceCommandAction::ReturnToLaunch);
}

void Gliner2IntentParserTest::_testOodAndLowConfidenceRejection()
{
    Gliner2IntentParser parser(
        [](const QString& clause, const QStringList&, const QStringList&, GlinerClauseOutput& out, QString*) -> bool {
            if (clause.contains(QStringLiteral("weather"))) {
                out.intentScores = {
                    {QStringLiteral("out of domain"), 0.92f},
                    {QStringLiteral("hold"), 0.30f},
                };
                return true;
            }
            out = makeClauseOutput(QStringLiteral("arm"), 0.42f);
            return true;
        });

    NluConfig cfg;
    cfg.confidenceThreshold = 0.6f;
    QVERIFY(parser.initialize(cfg));

    const IntentParseResult ood = parser.parse(QStringLiteral("what is the weather today"));
    QVERIFY(!ood.success);
    QVERIFY(ood.intents.isEmpty());

    const IntentParseResult lowConf = parser.parse(QStringLiteral("maybe arm"));
    QVERIFY(!lowConf.success);
    QVERIFY(lowConf.intents.isEmpty());
    QVERIFY(lowConf.confidence < cfg.confidenceThreshold);
}

void Gliner2IntentParserTest::_testGoalExpanderIntegrationAndIdempotency()
{
    Gliner2IntentParser parser(
        [](const QString&, const QStringList&, const QStringList&, GlinerClauseOutput& out, QString*) -> bool {
            out = makeClauseOutput(QStringLiteral("orbit"), 0.91f,
                                   {{QStringLiteral("distance"), QStringLiteral("30 meters"), 15, 24, 0.89f}});
            return true;
        });

    NluConfig cfg;
    cfg.confidenceThreshold = 0.5f;
    QVERIFY(parser.initialize(cfg));

    // Disarmed on ground -> GoalExpander expands composite Orbit goal into [Arm, Takeoff, Orbit]
    const VehicleStateSnapshot disarmed = makeVehicleState(false, false, 1);
    const IntentParseResult expandedRes = parser.parse(QStringLiteral("orbit area at 30 meters"), disarmed);
    QVERIFY(expandedRes.success);
    QCOMPARE(expandedRes.intents.size(), 3);
    QCOMPARE(expandedRes.intents.at(0).action, VoiceCommandAction::Arm);
    QCOMPARE(expandedRes.intents.at(1).action, VoiceCommandAction::Takeoff);
    QCOMPARE(expandedRes.intents.at(2).action, VoiceCommandAction::Orbit);

    // Idempotency: re-expanding already expanded sequence produces identical sequence
    const QList<MissionIntent> reExpanded = GoalExpander::expandIntents(expandedRes.intents, disarmed);
    QCOMPARE(reExpanded, expandedRes.intents);

    // Already flying -> passes Orbit through 1-to-1
    const VehicleStateSnapshot flying = makeVehicleState(true, true, 1);
    const IntentParseResult flyingRes = parser.parse(QStringLiteral("orbit area at 30 meters"), flying);
    QVERIFY(flyingRes.success);
    QCOMPARE(flyingRes.intents.size(), 1);
    QCOMPARE(flyingRes.intents.first().action, VoiceCommandAction::Orbit);
}

void Gliner2IntentParserTest::_testOptionalRealModelSmoke()
{
    QString modelDir = qEnvironmentVariable("QGC_GLINER2_TEST_MODEL_DIR").trimmed();
    if (modelDir.isEmpty()) {
#ifdef QGC_NLU_SOURCE_MODEL_DIR
        const QString defaultCandidate =
            QDir(QStringLiteral(QGC_NLU_SOURCE_MODEL_DIR)).filePath(QStringLiteral("gliner2-multi-v1"));
        if (QFileInfo::exists(QDir(defaultCandidate).filePath(QStringLiteral("encoder.onnx")))) {
            modelDir = defaultCandidate;
        }
#endif
    }

    if (modelDir.isEmpty() || !QFileInfo::exists(QDir(modelDir).filePath(QStringLiteral("encoder.onnx")))) {
        QSKIP("Real GLiNER2 ONNX model bundle not present; set QGC_GLINER2_TEST_MODEL_DIR to run real-model smoke.");
    }

    Gliner2IntentParser parser;
    NluConfig cfg;
    cfg.modelPath = modelDir;
    cfg.confidenceThreshold = 0.5f;
    QVERIFY(parser.initialize(cfg));

    const VehicleStateSnapshot flying = makeVehicleState(true, true, 1);
    const VehicleStateSnapshot armedGround = makeVehicleState(true, false, 1);
    const bool printBench = qEnvironmentVariableIsSet("QGC_GLINER2_PRINT_BENCH");

    auto runBench = [&](const QString& utterance, const VehicleStateSnapshot& state) -> IntentParseResult {
        const IntentParseResult res = parser.parse(utterance, state);
        if (printBench) {
            QStringList summary;
            for (const MissionIntent& intent : res.intents) {
                summary.append(intent.displaySummary);
            }
            std::fprintf(stdout, "BENCH | %-52s | ok=%d | conf=%.4f | ms=%3lld | %s\n", qUtf8Printable(utterance),
                         res.success ? 1 : 0, static_cast<double>(res.confidence),
                         static_cast<long long>(res.inferenceTimeMs),
                         qUtf8Printable(res.success ? summary.join(QStringLiteral(" -> ")) : res.errorMessage));
            std::fflush(stdout);
        }
        return res;
    };

    // Atomic & EmergencyStop (EN + TR)
    const IntentParseResult armRes = runBench(QStringLiteral("arm"), makeVehicleState(false, false, 1));
    QVERIFY(armRes.success);
    QCOMPARE(armRes.intents.first().action, VoiceCommandAction::Arm);

    const IntentParseResult landRes = runBench(QStringLiteral("land"), flying);
    QVERIFY(landRes.success);
    QCOMPARE(landRes.intents.first().action, VoiceCommandAction::Land);

    const IntentParseResult rtlRes = runBench(QStringLiteral("return to launch"), flying);
    QVERIFY(rtlRes.success);
    QCOMPARE(rtlRes.intents.first().action, VoiceCommandAction::ReturnToLaunch);

    const IntentParseResult estopEn = runBench(QStringLiteral("emergency stop"), flying);
    QVERIFY(estopEn.success);
    QCOMPARE(estopEn.intents.first().action, VoiceCommandAction::EmergencyStop);

    const IntentParseResult estopTr = runBench(QStringLiteral("acil durdur"), flying);
    QVERIFY(estopTr.success);
    QCOMPARE(estopTr.intents.first().action, VoiceCommandAction::EmergencyStop);

    // Parameterized commands (EN + TR)
    const IntentParseResult moveRes = runBench(QStringLiteral("move forward 20 meters at 5 m/s"), flying);
    QVERIFY(moveRes.success);
    QCOMPARE(moveRes.intents.first().action, VoiceCommandAction::Move);
    QCOMPARE(moveRes.intents.first().parameters.value(VoiceCommandParam::direction()).toString(),
             QStringLiteral("forward"));
    QCOMPARE(moveRes.intents.first().parameters.value(VoiceCommandParam::distance()).toDouble(), 20.0);
    QCOMPARE(moveRes.intents.first().parameters.value(VoiceCommandParam::speed()).toDouble(), 5.0);

    const IntentParseResult altEn = runBench(QStringLiteral("change altitude to 25 meters"), flying);
    QVERIFY(altEn.success);
    QCOMPARE(altEn.intents.first().action, VoiceCommandAction::ChangeAltitude);
    QCOMPARE(altEn.intents.first().parameters.value(VoiceCommandParam::altitude()).toDouble(), 25.0);

    const IntentParseResult altTr = runBench(QStringLiteral("irtifayı 25 metre yap"), flying);
    QVERIFY(altTr.success);
    QCOMPARE(altTr.intents.first().action, VoiceCommandAction::ChangeAltitude);
    QCOMPARE(altTr.intents.first().parameters.value(VoiceCommandParam::altitude()).toDouble(), 25.0);

    const IntentParseResult hdgEn = runBench(QStringLiteral("change heading to 90 degrees"), flying);
    QVERIFY(hdgEn.success);
    QCOMPARE(hdgEn.intents.first().action, VoiceCommandAction::ChangeHeading);
    QCOMPARE(hdgEn.intents.first().parameters.value(VoiceCommandParam::heading()).toDouble(), 90.0);

    const IntentParseResult orbitEn = runBench(QStringLiteral("orbit at 30 meters radius"), flying);
    QVERIFY(orbitEn.success);
    QCOMPARE(orbitEn.intents.first().action, VoiceCommandAction::Orbit);
    QCOMPARE(orbitEn.intents.first().parameters.value(VoiceCommandParam::distance()).toDouble(), 30.0);

    const IntentParseResult wpEn = runBench(QStringLiteral("go to waypoint 3"), flying);
    QVERIFY(wpEn.success);
    QCOMPARE(wpEn.intents.first().action, VoiceCommandAction::GotoWaypoint);

    // Multi-step sequence
    const IntentParseResult multiStep =
        runBench(QStringLiteral("take off to 15 meters and move forward 20 meters"), armedGround);
    QVERIFY(multiStep.success);
    QCOMPARE(multiStep.intents.size(), 2);
    QCOMPARE(multiStep.intents.at(0).action, VoiceCommandAction::Takeoff);
    QCOMPARE(multiStep.intents.at(1).action, VoiceCommandAction::Move);

    // Out-of-domain rejection (EN + TR)
    const IntentParseResult oodEn = runBench(QStringLiteral("what is the weather today"), flying);
    QVERIFY(!oodEn.success);
    QVERIFY(oodEn.intents.isEmpty());

    const IntentParseResult oodTr = runBench(QStringLiteral("bugün hava nasıl"), flying);
    QVERIFY(!oodTr.success);
    QVERIFY(oodTr.intents.isEmpty());
}

UT_REGISTER_TEST(Gliner2IntentParserTest, TestLabel::Unit, TestLabel::Utilities)
