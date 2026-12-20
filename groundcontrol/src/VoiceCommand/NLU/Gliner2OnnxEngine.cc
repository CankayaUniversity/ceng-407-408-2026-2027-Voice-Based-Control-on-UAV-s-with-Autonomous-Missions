#include "Gliner2OnnxEngine.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <string>

#include "QGCLoggingCategory.h"
#include "Runtime/OnnxRuntimeHelper.h"

QGC_LOGGING_CATEGORY(Gliner2OnnxEngineLog, "VoiceCommand.Gliner2OnnxEngine")

namespace {

constexpr float kSigmoidClampMin = -60.0f;
constexpr float kSigmoidClampMax = 60.0f;

Ort::Env& sharedOrtEnv()
{
    static Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "QgcGliner2OnnxEngine");
    return env;
}

std::basic_string<ORTCHAR_T> toOrtPath(const QString& path)
{
#ifdef _WIN32
    return QDir::toNativeSeparators(path).toStdWString();
#else
    return path.toStdString();
#endif
}

bool isNonEmptyFile(const QString& path)
{
    const QFileInfo info(path);

    return info.exists() && info.isFile() && info.size() > 0;
}

void setError(QString* errorOut, const QString& message)
{
    if (errorOut) {
        *errorOut = message;
    }
}

float stableSigmoid(float logit)
{
    if (!std::isfinite(logit)) {
        return 0.0f;
    }

    const float clamped = std::clamp(logit, kSigmoidClampMin, kSigmoidClampMax);

    return 1.0f / (1.0f + std::exp(-clamped));
}

float dotProduct(const float* a, const float* b, int length)
{
    float sum = 0.0f;

    for (int i = 0; i < length; ++i) {
        sum += a[i] * b[i];
    }

    return sum;
}

std::vector<std::string> sessionInputNames(const Ort::Session& session)
{
    Ort::AllocatorWithDefaultOptions allocator;
    const size_t count = session.GetInputCount();

    std::vector<std::string> names;
    names.reserve(count);
    
    for (size_t i = 0; i < count; ++i) {
        auto allocated = session.GetInputNameAllocated(i, allocator);
        names.emplace_back(allocated.get());
    }

    return names;
}

std::vector<std::string> sessionOutputNames(const Ort::Session& session)
{
    Ort::AllocatorWithDefaultOptions allocator;
    const size_t count = session.GetOutputCount();

    std::vector<std::string> names;
    names.reserve(count);

    for (size_t i = 0; i < count; ++i) {
        auto allocated = session.GetOutputNameAllocated(i, allocator);
        names.emplace_back(allocated.get());
    }

    return names;
}

bool gatherEmbeddings(const std::vector<float>& hiddenStates, int seqLen, int hiddenSize,
                      const std::vector<int>& tokenIndices, std::vector<float>& gatheredOut, QString* errorOut)
{
    gatheredOut.clear();
    gatheredOut.reserve(tokenIndices.size() * static_cast<size_t>(hiddenSize));

    for (int idx : tokenIndices) {
        if (idx < 0 || idx >= seqLen) {
            setError(errorOut, QStringLiteral("Token index %1 out of bounds for sequence length %2")
                                   .arg(idx)
                                   .arg(seqLen));

            return false;
        }
        const size_t offset = static_cast<size_t>(idx) * static_cast<size_t>(hiddenSize);

        gatheredOut.insert(gatheredOut.end(), hiddenStates.begin() + static_cast<std::ptrdiff_t>(offset),
                           hiddenStates.begin() + static_cast<std::ptrdiff_t>(offset + static_cast<size_t>(hiddenSize)));
    }

    return true;
}

void buildFallbackSpanRep(const std::vector<float>& wordEmbeddings, int numWords, int maxWidth, int hiddenSize,
                          std::vector<float>& spanRepOut)
{
    spanRepOut.assign(static_cast<size_t>(numWords) * static_cast<size_t>(maxWidth) * static_cast<size_t>(hiddenSize),
                      0.0f);

    for (int start = 0; start < numWords; ++start) {
        const float* startEmb = wordEmbeddings.data() + static_cast<size_t>(start) * static_cast<size_t>(hiddenSize);

        for (int width = 0; width < maxWidth; ++width) {
            const int end = start + width;

            if (end >= numWords) {
                break;
            }

            const float* endEmb = wordEmbeddings.data() + static_cast<size_t>(end) * static_cast<size_t>(hiddenSize);
            float* dst = spanRepOut.data() +
                         static_cast<size_t>(start * maxWidth + width) * static_cast<size_t>(hiddenSize);

            for (int d = 0; d < hiddenSize; ++d) {
                dst[d] = 0.5f * (startEmb[d] + endEmb[d]);
            }
        }
    }
}

struct BoundaryCandidatePair
{
    int start = 0;
    int end = 0;
    float priorLogit = 0.0f;
};

std::vector<int> selectTopIndices(const float* logits, int beginIdx, int endIdx, int topK)
{
    std::vector<std::pair<float, int>> scored;

    if (endIdx <= beginIdx) {
        return {};
    }

    scored.reserve(static_cast<size_t>(endIdx - beginIdx));

    for (int i = beginIdx; i < endIdx; ++i) {
        const float value = logits[i];
        
        if (std::isfinite(value)) {
            scored.emplace_back(value, i);
        }
    }

    std::stable_sort(scored.begin(), scored.end(),
                     [](const auto& lhs, const auto& rhs) { return lhs.first > rhs.first; });

    const int limit = std::min(topK, static_cast<int>(scored.size()));

    std::vector<int> indices;
    indices.reserve(static_cast<size_t>(limit));

    for (int i = 0; i < limit; ++i) {
        indices.push_back(scored[static_cast<size_t>(i)].second);
    }

    return indices;
}

std::vector<BoundaryCandidatePair> proposeBoundaryCandidatesForQuery(const float* startLogits, const float* endLogits,
                                                                     int numWords, int startTopK, int endTopK,
                                                                     int candidateBudget)
{
    // Boundary coordinates are half-open [start, end) with 0 <= start < end <= numWords (no max_width cap).
    const std::vector<int> starts = selectTopIndices(startLogits, 0, numWords, startTopK);
    const std::vector<int> ends = selectTopIndices(endLogits, 1, numWords + 1, endTopK);

    std::vector<BoundaryCandidatePair> pairs;
    pairs.reserve(starts.size() * ends.size());

    for (int s : starts) {
        for (int e : ends) {
            if (e > s) {
                pairs.push_back(BoundaryCandidatePair{
                    .start = s,
                    .end = e,
                    .priorLogit = startLogits[s] + endLogits[e],
                });
            }
        }
    }

    std::stable_sort(pairs.begin(), pairs.end(),
                     [](const BoundaryCandidatePair& lhs, const BoundaryCandidatePair& rhs) {
                         return lhs.priorLogit > rhs.priorLogit;
                     });

    if (static_cast<int>(pairs.size()) > candidateBudget) {
        pairs.resize(static_cast<size_t>(candidateBudget));
    }

    return pairs;
}

QString resolveOptionalDirFile(const QDir& dir, const QString& fileName)
{
    if (fileName.isEmpty()) {
        return {};
    }

    const QString candidate = dir.filePath(fileName);

    return isNonEmptyFile(candidate) ? candidate : QString();
}

}  // namespace

void Gliner2OnnxEngine::_parseManifestIfPresent(const QString& modelDir, ResolvedModelFiles& filesOut)
{
    const QDir dir(modelDir);
    for (const QString& manifestName : {QStringLiteral("nlu_manifest.json"), QStringLiteral("manifest.json")}) {
        const QString manifestPath = dir.filePath(manifestName);

        if (!isNonEmptyFile(manifestPath)) {
            continue;
        }

        QFile file(manifestPath);
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (!doc.isObject()) {
            continue;
        }

        const QJsonObject root = doc.object();
        const QString extractorStr =
            root.value(QStringLiteral("extractor")).toString(root.value(QStringLiteral("architecture")).toString())
                .trimmed()
                .toLower();

        if (extractorStr == QStringLiteral("boundary")) {
            filesOut.extractorType = GlinerExtractorType::Boundary;
            filesOut.extractorExplicitInManifest = true;
        } else if (extractorStr == QStringLiteral("span")) {
            filesOut.extractorType = GlinerExtractorType::Span;
            filesOut.extractorExplicitInManifest = true;
        }

        const int manifestWidth = root.value(QStringLiteral("max_width")).toInt(0);

        if (manifestWidth > 0) {
            filesOut.maxWidth = std::clamp(manifestWidth, kMinMaxWidth, kMaxAllowedWidth);
        }

        const int manifestHidden = root.value(QStringLiteral("hidden_size")).toInt(0);

        if (manifestHidden > 0) {
            filesOut.hiddenSizeHint = manifestHidden;
        }

        const QJsonObject boundaryObj = root.value(QStringLiteral("boundary")).toObject();

        if (!boundaryObj.isEmpty()) {
            const int startK = boundaryObj.value(QStringLiteral("start_top_k")).toInt(0);
            const int endK = boundaryObj.value(QStringLiteral("end_top_k")).toInt(0);
            const int budget = boundaryObj.value(QStringLiteral("candidate_budget")).toInt(0);

            if (startK > 0) {
                filesOut.startTopK = std::clamp(startK, 1, kMaxCandidateBudget);
            }

            if (endK > 0) {
                filesOut.endTopK = std::clamp(endK, 1, kMaxCandidateBudget);
            }

            if (budget > 0) {
                filesOut.candidateBudget = std::clamp(budget, 1, kMaxCandidateBudget);
            }
        }

        const QJsonObject filesObj = root.value(QStringLiteral("files")).toObject();

        auto pickFile = [&](const QString& key, QString& target) {
            const QString rel = filesObj.value(key).toString().trimmed();

            if (!rel.isEmpty()) {
                target = dir.filePath(rel);
            }
        };

        pickFile(QStringLiteral("tokenizer"), filesOut.tokenizerPath);
        pickFile(QStringLiteral("encoder"), filesOut.encoderPath);
        pickFile(QStringLiteral("classifier"), filesOut.classifierPath);
        pickFile(QStringLiteral("span_rep"), filesOut.spanRepPath);
        pickFile(QStringLiteral("count_embed"), filesOut.countEmbedPath);
        pickFile(QStringLiteral("boundary_marginals"), filesOut.boundaryMarginalsPath);
        pickFile(QStringLiteral("boundary_scorer"), filesOut.boundaryScorerPath);

        return;
    }
}

bool Gliner2OnnxEngine::_resolveModelFiles(const QString& modelPath, ResolvedModelFiles& filesOut, QString* errorOut)
{
    const QString trimmed = modelPath.trimmed();

    if (trimmed.isEmpty()) {
        setError(errorOut, QStringLiteral("GLiNER2 model path is empty."));
        return false;
    }

    const QFileInfo info(QDir::fromNativeSeparators(trimmed));

    if (!info.exists()) {
        setError(errorOut, QStringLiteral("GLiNER2 model path does not exist: %1").arg(trimmed));
        return false;
    }

    if (info.isFile()) {
        const QDir parentDir = info.dir();

        filesOut.encoderPath = info.absoluteFilePath();
        filesOut.tokenizerPath = parentDir.filePath(QStringLiteral("tokenizer.json"));
        filesOut.classifierPath = resolveOptionalDirFile(parentDir, QStringLiteral("classifier.onnx"));
        filesOut.spanRepPath = resolveOptionalDirFile(parentDir, QStringLiteral("span_rep.onnx"));
        filesOut.countEmbedPath = resolveOptionalDirFile(parentDir, QStringLiteral("count_embed.onnx"));
        filesOut.boundaryMarginalsPath = resolveOptionalDirFile(parentDir, QStringLiteral("boundary_marginals.onnx"));
        filesOut.boundaryScorerPath = resolveOptionalDirFile(parentDir, QStringLiteral("boundary_scorer.onnx"));
    } else if (info.isDir()) {
        const QDir dir(info.absoluteFilePath());

        filesOut.tokenizerPath = dir.filePath(QStringLiteral("tokenizer.json"));
        filesOut.encoderPath = dir.filePath(QStringLiteral("encoder.onnx"));
        filesOut.classifierPath = dir.filePath(QStringLiteral("classifier.onnx"));
        filesOut.spanRepPath = dir.filePath(QStringLiteral("span_rep.onnx"));
        filesOut.countEmbedPath = dir.filePath(QStringLiteral("count_embed.onnx"));
        filesOut.boundaryMarginalsPath = dir.filePath(QStringLiteral("boundary_marginals.onnx"));
        filesOut.boundaryScorerPath = dir.filePath(QStringLiteral("boundary_scorer.onnx"));

        _parseManifestIfPresent(dir.absolutePath(), filesOut);

        if (!isNonEmptyFile(filesOut.encoderPath)) {
            const QString fallbackModel = dir.filePath(QStringLiteral("model.onnx"));

            if (isNonEmptyFile(fallbackModel)) {
                filesOut.encoderPath = fallbackModel;
            }
        }
    } else {
        setError(errorOut, QStringLiteral("GLiNER2 model path is neither a file nor directory: %1").arg(trimmed));

        return false;
    }

    if (!isNonEmptyFile(filesOut.tokenizerPath)) {
        setError(errorOut, QStringLiteral("Missing required tokenizer.json at: %1").arg(filesOut.tokenizerPath));

        return false;
    }
    if (!isNonEmptyFile(filesOut.encoderPath)) {
        setError(errorOut, QStringLiteral("Missing required encoder ONNX model at: %1").arg(filesOut.encoderPath));

        return false;
    }

    if (!isNonEmptyFile(filesOut.classifierPath)) {
        filesOut.classifierPath.clear();
    }
    if (!isNonEmptyFile(filesOut.spanRepPath)) {
        filesOut.spanRepPath.clear();
    }
    if (!isNonEmptyFile(filesOut.countEmbedPath)) {
        filesOut.countEmbedPath.clear();
    }
    if (!isNonEmptyFile(filesOut.boundaryMarginalsPath)) {
        filesOut.boundaryMarginalsPath.clear();
    }
    if (!isNonEmptyFile(filesOut.boundaryScorerPath)) {
        filesOut.boundaryScorerPath.clear();
    }

    if (!filesOut.extractorExplicitInManifest &&
        (!filesOut.boundaryMarginalsPath.isEmpty() || !filesOut.boundaryScorerPath.isEmpty())) {
        filesOut.extractorType = GlinerExtractorType::Boundary;
    }

    return true;
}

bool Gliner2OnnxEngine::initialize(const NluConfig& config, QString* errorOut)
{
    unload();

    ResolvedModelFiles files;
    if (!_resolveModelFiles(config.modelPath, files, errorOut)) {
        return false;
    }

    QString tokenizerError;
    if (!_tokenizer.loadFromFile(files.tokenizerPath, &tokenizerError)) {
        setError(errorOut, QStringLiteral("Failed to load GLiNER2 tokenizer: %1").arg(tokenizerError));
        unload();

        return false;
    }

    try {
        Ort::SessionOptions options =
            OnnxRuntimeHelper::createSessionOptions(config.resolvedThreadCount(), config.useGpu, &_activeProvider);
        Ort::Env& env = sharedOrtEnv();

        _encoderSession = std::make_unique<Ort::Session>(env, toOrtPath(files.encoderPath).c_str(), options);
        if (!files.classifierPath.isEmpty()) {
            _classifierSession = std::make_unique<Ort::Session>(env, toOrtPath(files.classifierPath).c_str(), options);
        }

        if (files.extractorType == GlinerExtractorType::Boundary) {
            if (!files.boundaryMarginalsPath.isEmpty()) {
                _boundaryMarginalsSession =
                    std::make_unique<Ort::Session>(env, toOrtPath(files.boundaryMarginalsPath).c_str(), options);
            }

            if (!files.boundaryScorerPath.isEmpty()) {
                _boundaryScorerSession =
                    std::make_unique<Ort::Session>(env, toOrtPath(files.boundaryScorerPath).c_str(), options);
            }
        } else {
            if (!files.spanRepPath.isEmpty()) {
                _spanRepSession = std::make_unique<Ort::Session>(env, toOrtPath(files.spanRepPath).c_str(), options);
            }

            if (!files.countEmbedPath.isEmpty()) {
                _countEmbedSession =
                    std::make_unique<Ort::Session>(env, toOrtPath(files.countEmbedPath).c_str(), options);
            }
        }
    } catch (const Ort::Exception& ex) {
        setError(errorOut, QStringLiteral("ONNX Runtime initialization error: %1").arg(QString::fromUtf8(ex.what())));
        qCWarning(Gliner2OnnxEngineLog) << "Failed to initialize GLiNER2 ONNX sessions:" << ex.what();
        unload();

        return false;
    } catch (const std::exception& ex) {
        setError(errorOut, QStringLiteral("GLiNER2 initialization error: %1").arg(QString::fromUtf8(ex.what())));
        unload();

        return false;
    }

    _extractorType = files.extractorType;
    _maxWidth = files.maxWidth;
    _startTopK = files.startTopK;
    _endTopK = files.endTopK;
    _candidateBudget = files.candidateBudget;
    _hiddenSize = files.hiddenSizeHint;
    _loaded = true;

    qCInfo(Gliner2OnnxEngineLog) << "Loaded GLiNER ONNX engine from" << config.modelPath
                                 << "extractor="
                                 << (_extractorType == GlinerExtractorType::Boundary ? "boundary" : "span")
                                 << "provider=" << _activeProvider << "maxWidth=" << _maxWidth
                                 << "classifier=" << (_classifierSession != nullptr)
                                 << "spanRep=" << (_spanRepSession != nullptr)
                                 << "countEmbed=" << (_countEmbedSession != nullptr)
                                 << "boundaryMarginals=" << (_boundaryMarginalsSession != nullptr)
                                 << "boundaryScorer=" << (_boundaryScorerSession != nullptr);
    return true;
}

void Gliner2OnnxEngine::unload()
{
    _boundaryScorerSession.reset();
    _boundaryMarginalsSession.reset();
    _countEmbedSession.reset();
    _spanRepSession.reset();
    _classifierSession.reset();
    _encoderSession.reset();
    _tokenizer.clear();
    _activeProvider.clear();
    _extractorType = GlinerExtractorType::Span;
    _maxWidth = kDefaultMaxWidth;
    _startTopK = kDefaultBoundaryTopK;
    _endTopK = kDefaultBoundaryTopK;
    _candidateBudget = kDefaultCandidateBudget;
    _hiddenSize = 0;
    _loaded = false;
}

bool Gliner2OnnxEngine::inferClause(const QString& clause, const QStringList& intentLabels,
                                    const QStringList& entityLabels, GlinerClauseOutput& out,
                                    QString* errorOut) const
{
    out = {};

    if (!_loaded || !_encoderSession) {
        setError(errorOut, QStringLiteral("GLiNER2 ONNX engine is not loaded."));

        return false;
    }
    if (clause.trimmed().isEmpty()) {
        setError(errorOut, QStringLiteral("Input clause is empty."));

        return false;
    }

    const GlinerTokenizedInput tokenized = _tokenizer.encodeSchemaAndText(clause, intentLabels, entityLabels);
    if (tokenized.inputIds.empty() || tokenized.inputIds.size() != tokenized.attentionMask.size()) {
        setError(errorOut, QStringLiteral("Tokenizer produced empty or mismatched input tensors."));

        return false;
    }

    try {
        std::vector<float> hiddenStates;
        int seqLen = 0;
        int hiddenSize = 0;

        if (!_runEncoder(tokenized, hiddenStates, seqLen, hiddenSize, errorOut)) {
            return false;
        }

        if (!_scoreIntents(tokenized, hiddenStates, seqLen, hiddenSize, intentLabels, out.intentScores, errorOut)) {
            return false;
        }

        if (!_scoreSpans(clause, tokenized, hiddenStates, seqLen, hiddenSize, entityLabels, out.spans, errorOut)) {
            return false;
        }

        return true;
    } catch (const Ort::Exception& ex) {
        setError(errorOut, QStringLiteral("ONNX Runtime inference error: %1").arg(QString::fromUtf8(ex.what())));
        qCWarning(Gliner2OnnxEngineLog) << "GLiNER2 ONNX inference failed:" << ex.what();

        return false;
    } catch (const std::exception& ex) {
        setError(errorOut, QStringLiteral("GLiNER2 inference error: %1").arg(QString::fromUtf8(ex.what())));

        return false;
    }
}

bool Gliner2OnnxEngine::_runEncoder(const GlinerTokenizedInput& tokenized, std::vector<float>& hiddenStatesOut,
                                    int& seqLenOut, int& hiddenSizeOut, QString* errorOut) const
{
    const std::vector<std::string> inNames = sessionInputNames(*_encoderSession);
    const std::vector<std::string> outNames = sessionOutputNames(*_encoderSession);

    if (inNames.empty() || outNames.empty()) {
        setError(errorOut, QStringLiteral("Encoder ONNX session has missing input or output metadata."));

        return false;
    }

    Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    const int64_t seqLen = static_cast<int64_t>(tokenized.inputIds.size());
    const std::array<int64_t, 2> shape = {1, seqLen};

    std::vector<int64_t> inputIds = tokenized.inputIds;
    std::vector<int64_t> attentionMask = tokenized.attentionMask;

    std::vector<const char*> feedNames;
    std::vector<Ort::Value> feedTensors;
    feedNames.reserve(inNames.size());
    feedTensors.reserve(inNames.size());

    for (size_t i = 0; i < inNames.size(); ++i) {
        feedNames.push_back(inNames[i].c_str());

        if (inNames[i] == "attention_mask" || (i == 1 && inNames[i] != "input_ids")) {
            feedTensors.push_back(Ort::Value::CreateTensor<int64_t>(memInfo, attentionMask.data(),
                                                                    attentionMask.size(), shape.data(), shape.size()));
        } else {
            feedTensors.push_back(Ort::Value::CreateTensor<int64_t>(memInfo, inputIds.data(), inputIds.size(),
                                                                    shape.data(), shape.size()));
        }
    }

    const char* fetchNames[] = {outNames.front().c_str()};
    std::vector<Ort::Value> outputs = _encoderSession->Run(Ort::RunOptions{nullptr}, feedNames.data(),
                                                           feedTensors.data(), feedTensors.size(), fetchNames, 1);
    if (outputs.empty() || !outputs.front().IsTensor()) {
        setError(errorOut, QStringLiteral("Encoder ONNX output is not a valid tensor."));

        return false;
    }

    const auto shapeInfo = outputs.front().GetTensorTypeAndShapeInfo();
    const std::vector<int64_t> outShape = shapeInfo.GetShape();

    if (outShape.size() != 3 || outShape[0] != 1 || outShape[1] != seqLen || outShape[2] <= 0) {
        setError(errorOut, QStringLiteral("Unexpected encoder output shape (expected [1, %1, H]).").arg(seqLen));

        return false;
    }

    seqLenOut = static_cast<int>(outShape[1]);
    hiddenSizeOut = static_cast<int>(outShape[2]);
    const float* raw = outputs.front().GetTensorData<float>();
    hiddenStatesOut.assign(raw, raw + shapeInfo.GetElementCount());

    return true;
}

bool Gliner2OnnxEngine::_scoreIntents(const GlinerTokenizedInput& tokenized, const std::vector<float>& hiddenStates,
                                      int seqLen, int hiddenSize, const QStringList& intentLabels,
                                      QList<GlinerIntentScore>& scoresOut, QString* errorOut) const
{
    if (intentLabels.isEmpty()) {
        return true;
    }
    if (tokenized.intentLabelTokenIndices.size() != static_cast<size_t>(intentLabels.size())) {
        setError(errorOut, QStringLiteral("Intent label marker count mismatch."));
        
        return false;
    }

    std::vector<float> labelEmbeddings;
    if (!gatherEmbeddings(hiddenStates, seqLen, hiddenSize, tokenized.intentLabelTokenIndices, labelEmbeddings,
                          errorOut)) {
        return false;
    }

    const int numLabels = static_cast<int>(intentLabels.size());
    std::vector<float> logits(static_cast<size_t>(numLabels), 0.0f);

    if (_classifierSession) {
        const std::vector<std::string> inNames = sessionInputNames(*_classifierSession);
        const std::vector<std::string> outNames = sessionOutputNames(*_classifierSession);

        if (inNames.empty() || outNames.empty()) {
            setError(errorOut, QStringLiteral("Classifier ONNX session has missing input or output metadata."));

            return false;
        }

        Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const std::array<int64_t, 2> shape = {numLabels, hiddenSize};
        Ort::Value inputTensor = Ort::Value::CreateTensor<float>(memInfo, labelEmbeddings.data(),
                                                                 labelEmbeddings.size(), shape.data(), shape.size());
        const char* feedNames[] = {inNames.front().c_str()};
        const char* fetchNames[] = {outNames.front().c_str()};
        std::vector<Ort::Value> outputs =
            _classifierSession->Run(Ort::RunOptions{nullptr}, feedNames, &inputTensor, 1, fetchNames, 1);

        if (outputs.empty() || !outputs.front().IsTensor()) {
            setError(errorOut, QStringLiteral("Classifier ONNX output is not a valid tensor."));

            return false;
        }
        const auto shapeInfo = outputs.front().GetTensorTypeAndShapeInfo();
        if (shapeInfo.GetElementCount() != static_cast<size_t>(numLabels)) {
            setError(errorOut, QStringLiteral("Classifier output count (%1) != intent label count (%2).")
                                   .arg(shapeInfo.GetElementCount())
                                   .arg(numLabels));

            return false;
        }
        const float* raw = outputs.front().GetTensorData<float>();
        logits.assign(raw, raw + numLabels);
    } else {
        for (int i = 0; i < numLabels; ++i) {
            const float* row = labelEmbeddings.data() + static_cast<size_t>(i) * static_cast<size_t>(hiddenSize);
            float sum = 0.0f;

            for (int d = 0; d < hiddenSize; ++d) {
                sum += row[d];
            }

            logits[static_cast<size_t>(i)] = sum / static_cast<float>(hiddenSize);
        }
    }

    scoresOut.reserve(numLabels);
    for (int i = 0; i < numLabels; ++i) {
        scoresOut.append(GlinerIntentScore{
            .label = intentLabels.at(i),
            .score = stableSigmoid(logits[static_cast<size_t>(i)]),
        });
    }
    return true;
}

bool Gliner2OnnxEngine::_runCountEmbed(const std::vector<float>& entityEmbeddings, int numEntities, int hiddenSize,
                                       std::vector<float>& transformedOut, QString* errorOut) const
{
    if (!_countEmbedSession) {
        transformedOut = entityEmbeddings;

        return true;
    }

    const std::vector<std::string> inNames = sessionInputNames(*_countEmbedSession);
    const std::vector<std::string> outNames = sessionOutputNames(*_countEmbedSession);

    if (inNames.empty() || outNames.empty()) {
        setError(errorOut, QStringLiteral("count_embed ONNX session has missing input or output metadata."));

        return false;
    }

    Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    std::vector<float> mutableInput = entityEmbeddings;
    const std::array<int64_t, 2> shape = {numEntities, hiddenSize};
    Ort::Value inputTensor = Ort::Value::CreateTensor<float>(memInfo, mutableInput.data(), mutableInput.size(),
                                                             shape.data(), shape.size());

    const char* feedNames[] = {inNames.front().c_str()};
    const char* fetchNames[] = {outNames.front().c_str()};
    std::vector<Ort::Value> outputs =
        _countEmbedSession->Run(Ort::RunOptions{nullptr}, feedNames, &inputTensor, 1, fetchNames, 1);

    if (outputs.empty() || !outputs.front().IsTensor()) {
        setError(errorOut, QStringLiteral("count_embed ONNX output is not a valid tensor."));

        return false;
    }

    const auto shapeInfo = outputs.front().GetTensorTypeAndShapeInfo();
    const size_t expected = static_cast<size_t>(numEntities) * static_cast<size_t>(hiddenSize);

    if (shapeInfo.GetElementCount() != expected) {
        setError(errorOut, QStringLiteral("count_embed output element count mismatch."));

        return false;
    }
    
    const float* raw = outputs.front().GetTensorData<float>();
    transformedOut.assign(raw, raw + expected);

    return true;
}

bool Gliner2OnnxEngine::_runSpanRep(const std::vector<float>& wordEmbeddings, int numWords, int hiddenSize,
                                    std::vector<float>& spanRepOut, QString* errorOut) const
{
    if (!_spanRepSession) {
        buildFallbackSpanRep(wordEmbeddings, numWords, _maxWidth, hiddenSize, spanRepOut);

        return true;
    }

    const std::vector<std::string> inNames = sessionInputNames(*_spanRepSession);
    const std::vector<std::string> outNames = sessionOutputNames(*_spanRepSession);

    if (inNames.size() < 3 || outNames.empty()) {
        setError(errorOut, QStringLiteral("span_rep ONNX session requires 3 inputs and at least 1 output."));

        return false;
    }

    const int numSpans = numWords * _maxWidth;
    std::vector<int64_t> spanIdx(static_cast<size_t>(numSpans) * 2, 0);
    auto spanMask = std::make_unique<bool[]>(static_cast<size_t>(numSpans));

    for (int start = 0; start < numWords; ++start) {
        for (int width = 0; width < _maxWidth; ++width) {
            const int flat = start * _maxWidth + width;
            const int end = start + width;
            const bool valid = end < numWords;

            spanIdx[static_cast<size_t>(flat) * 2] = start;
            spanIdx[static_cast<size_t>(flat) * 2 + 1] = valid ? end : 0;
            spanMask[static_cast<size_t>(flat)] = valid;
        }
    }

    Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    std::vector<float> mutableWords = wordEmbeddings;
    const std::array<int64_t, 3> wordsShape = {1, numWords, hiddenSize};
    const std::array<int64_t, 3> idxShape = {1, numSpans, 2};
    const std::array<int64_t, 2> maskShape = {1, numSpans};

    std::vector<const char*> feedNames = {inNames[0].c_str(), inNames[1].c_str(), inNames[2].c_str()};
    std::vector<Ort::Value> feedTensors;

    feedTensors.reserve(3);
    feedTensors.push_back(Ort::Value::CreateTensor<float>(memInfo, mutableWords.data(), mutableWords.size(),
                                                          wordsShape.data(), wordsShape.size()));
    feedTensors.push_back(Ort::Value::CreateTensor<int64_t>(memInfo, spanIdx.data(), spanIdx.size(), idxShape.data(),
                                                            idxShape.size()));
    feedTensors.push_back(Ort::Value::CreateTensor<bool>(memInfo, spanMask.get(), static_cast<size_t>(numSpans),
                                                         maskShape.data(), maskShape.size()));

    const char* fetchNames[] = {outNames.front().c_str()};
    std::vector<Ort::Value> outputs = _spanRepSession->Run(Ort::RunOptions{nullptr}, feedNames.data(),
                                                           feedTensors.data(), feedTensors.size(), fetchNames, 1);

    if (outputs.empty() || !outputs.front().IsTensor()) {
        setError(errorOut, QStringLiteral("span_rep ONNX output is not a valid tensor."));

        return false;
    }
    const auto shapeInfo = outputs.front().GetTensorTypeAndShapeInfo();
    const size_t expected =
        static_cast<size_t>(numWords) * static_cast<size_t>(_maxWidth) * static_cast<size_t>(hiddenSize);
    if (shapeInfo.GetElementCount() != expected) {
        setError(errorOut, QStringLiteral("span_rep output element count mismatch."));

        return false;
    }

    const float* raw = outputs.front().GetTensorData<float>();
    spanRepOut.assign(raw, raw + expected);

    return true;
}

bool Gliner2OnnxEngine::_runBoundaryMarginals(const std::vector<float>& wordEmbeddings,
                                              const std::vector<float>& entityEmbeddings, int numWords, int numEntities,
                                              int hiddenSize, std::vector<float>& startLogitsOut,
                                              std::vector<float>& endLogitsOut, QString* errorOut) const
{
    const int numBoundaries = numWords + 1;
    const size_t expected = static_cast<size_t>(numEntities) * static_cast<size_t>(numBoundaries);

    if (!_boundaryMarginalsSession) {
        startLogitsOut.assign(expected, 0.0f);
        endLogitsOut.assign(expected, 0.0f);

        for (int q = 0; q < numEntities; ++q) {
            const float* qEmb = entityEmbeddings.data() + static_cast<size_t>(q) * static_cast<size_t>(hiddenSize);

            for (int w = 0; w < numWords; ++w) {
                const float* wEmb = wordEmbeddings.data() + static_cast<size_t>(w) * static_cast<size_t>(hiddenSize);
                const float score = dotProduct(wEmb, qEmb, hiddenSize);
                startLogitsOut[static_cast<size_t>(q * numBoundaries + w)] = score;
                endLogitsOut[static_cast<size_t>(q * numBoundaries + w + 1)] = score;
            }
        }

        return true;
    }

    const std::vector<std::string> inNames = sessionInputNames(*_boundaryMarginalsSession);
    const std::vector<std::string> outNames = sessionOutputNames(*_boundaryMarginalsSession);

    if (inNames.size() < 4 || outNames.size() < 2) {
        setError(errorOut, QStringLiteral("boundary_marginals ONNX session requires 4 inputs and 2 outputs."));

        return false;
    }

    Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    std::vector<float> mutableWords = wordEmbeddings;
    std::vector<float> mutableQueries = entityEmbeddings;
    auto textMask = std::make_unique<bool[]>(static_cast<size_t>(numWords));
    auto queryMask = std::make_unique<bool[]>(static_cast<size_t>(numEntities));
    std::fill_n(textMask.get(), static_cast<size_t>(numWords), true);
    std::fill_n(queryMask.get(), static_cast<size_t>(numEntities), true);

    const std::array<int64_t, 3> wordsShape = {1, numWords, hiddenSize};
    const std::array<int64_t, 2> textMaskShape = {1, numWords};
    const std::array<int64_t, 3> queryShape = {1, numEntities, hiddenSize};
    const std::array<int64_t, 2> queryMaskShape = {1, numEntities};

    std::vector<const char*> feedNames = {inNames[0].c_str(), inNames[1].c_str(), inNames[2].c_str(),
                                          inNames[3].c_str()};
    std::vector<Ort::Value> feedTensors;
    feedTensors.reserve(4);
    feedTensors.push_back(Ort::Value::CreateTensor<float>(memInfo, mutableWords.data(), mutableWords.size(),
                                                          wordsShape.data(), wordsShape.size()));
    feedTensors.push_back(Ort::Value::CreateTensor<bool>(memInfo, textMask.get(), static_cast<size_t>(numWords),
                                                         textMaskShape.data(), textMaskShape.size()));
    feedTensors.push_back(Ort::Value::CreateTensor<float>(memInfo, mutableQueries.data(), mutableQueries.size(),
                                                          queryShape.data(), queryShape.size()));
    feedTensors.push_back(Ort::Value::CreateTensor<bool>(memInfo, queryMask.get(), static_cast<size_t>(numEntities),
                                                         queryMaskShape.data(), queryMaskShape.size()));

    const char* fetchNames[] = {outNames[0].c_str(), outNames[1].c_str()};
    std::vector<Ort::Value> outputs = _boundaryMarginalsSession->Run(
        Ort::RunOptions{nullptr}, feedNames.data(), feedTensors.data(), feedTensors.size(), fetchNames, 2);

    if (outputs.size() < 2 || !outputs[0].IsTensor() || !outputs[1].IsTensor()) {
        setError(errorOut, QStringLiteral("boundary_marginals ONNX outputs are invalid."));
        
        return false;
    }

    if (outputs[0].GetTensorTypeAndShapeInfo().GetElementCount() != expected ||
        outputs[1].GetTensorTypeAndShapeInfo().GetElementCount() != expected) {
        setError(errorOut, QStringLiteral("boundary_marginals output element count mismatch."));

        return false;
    }

    const float* startRaw = outputs[0].GetTensorData<float>();
    const float* endRaw = outputs[1].GetTensorData<float>();

    startLogitsOut.assign(startRaw, startRaw + expected);
    endLogitsOut.assign(endRaw, endRaw + expected);

    return true;
}

bool Gliner2OnnxEngine::_runBoundaryScorer(const std::vector<float>& wordEmbeddings,
                                           const std::vector<float>& entityEmbeddings, int numWords, int numEntities,
                                           int hiddenSize, int numCandidates,
                                           const std::vector<int64_t>& candidateIndices,
                                           const std::vector<uint8_t>& candidateMask,
                                           std::vector<float>& candidateLogitsOut, QString* errorOut) const
{
    const std::vector<std::string> inNames = sessionInputNames(*_boundaryScorerSession);
    const std::vector<std::string> outNames = sessionOutputNames(*_boundaryScorerSession);
    
    if (inNames.size() < 6 || outNames.empty()) {
        setError(errorOut, QStringLiteral("boundary_scorer ONNX session requires 6 inputs and at least 1 output."));
        return false;
    }

    Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    std::vector<float> mutableWords = wordEmbeddings;
    std::vector<float> mutableQueries = entityEmbeddings;
    std::vector<int64_t> mutableIndices = candidateIndices;
    auto textMask = std::make_unique<bool[]>(static_cast<size_t>(numWords));
    auto queryMask = std::make_unique<bool[]>(static_cast<size_t>(numEntities));
    const size_t totalCandidates = static_cast<size_t>(numEntities) * static_cast<size_t>(numCandidates);
    auto candMaskBuf = std::make_unique<bool[]>(totalCandidates);

    std::fill_n(textMask.get(), static_cast<size_t>(numWords), true);
    std::fill_n(queryMask.get(), static_cast<size_t>(numEntities), true);

    for (size_t i = 0; i < totalCandidates; ++i) {
        candMaskBuf[i] = candidateMask[i] != 0;
    }

    const std::array<int64_t, 3> wordsShape = {1, numWords, hiddenSize};
    const std::array<int64_t, 2> textMaskShape = {1, numWords};
    const std::array<int64_t, 3> queryShape = {1, numEntities, hiddenSize};
    const std::array<int64_t, 2> queryMaskShape = {1, numEntities};
    const std::array<int64_t, 4> candIdxShape = {1, numEntities, numCandidates, 2};
    const std::array<int64_t, 3> candMaskShape = {1, numEntities, numCandidates};

    std::vector<const char*> feedNames = {inNames[0].c_str(), inNames[1].c_str(), inNames[2].c_str(),
                                          inNames[3].c_str(), inNames[4].c_str(), inNames[5].c_str()};
    std::vector<Ort::Value> feedTensors;
    feedTensors.reserve(6);
    feedTensors.push_back(Ort::Value::CreateTensor<float>(memInfo, mutableWords.data(), mutableWords.size(),
                                                          wordsShape.data(), wordsShape.size()));
    feedTensors.push_back(Ort::Value::CreateTensor<bool>(memInfo, textMask.get(), static_cast<size_t>(numWords),
                                                         textMaskShape.data(), textMaskShape.size()));
    feedTensors.push_back(Ort::Value::CreateTensor<float>(memInfo, mutableQueries.data(), mutableQueries.size(),
                                                          queryShape.data(), queryShape.size()));
    feedTensors.push_back(Ort::Value::CreateTensor<bool>(memInfo, queryMask.get(), static_cast<size_t>(numEntities),
                                                         queryMaskShape.data(), queryMaskShape.size()));
    feedTensors.push_back(Ort::Value::CreateTensor<int64_t>(memInfo, mutableIndices.data(), mutableIndices.size(),
                                                            candIdxShape.data(), candIdxShape.size()));
    feedTensors.push_back(Ort::Value::CreateTensor<bool>(memInfo, candMaskBuf.get(), totalCandidates,
                                                         candMaskShape.data(), candMaskShape.size()));

    const char* fetchNames[] = {outNames.front().c_str()};
    std::vector<Ort::Value> outputs = _boundaryScorerSession->Run(
        Ort::RunOptions{nullptr}, feedNames.data(), feedTensors.data(), feedTensors.size(), fetchNames, 1);

    if (outputs.empty() || !outputs.front().IsTensor()) {
        setError(errorOut, QStringLiteral("boundary_scorer ONNX output is not a valid tensor."));
        return false;
    }

    const auto shapeInfo = outputs.front().GetTensorTypeAndShapeInfo();

    if (shapeInfo.GetElementCount() != totalCandidates) {
        setError(errorOut, QStringLiteral("boundary_scorer output element count mismatch."));
        return false;
    }

    const float* raw = outputs.front().GetTensorData<float>();
    candidateLogitsOut.assign(raw, raw + totalCandidates);

    return true;
}

bool Gliner2OnnxEngine::_scoreBoundarySpans(const QString& clause, const GlinerTokenizedInput& tokenized,
                                            const std::vector<float>& wordEmbeddings,
                                            const std::vector<float>& entityEmbeddings, int numWords, int numEntities,
                                            int hiddenSize, const QStringList& entityLabels,
                                            QList<GlinerSpanCandidate>& spansOut, QString* errorOut) const
{
    std::vector<float> startLogits;
    std::vector<float> endLogits;

    if (!_runBoundaryMarginals(wordEmbeddings, entityEmbeddings, numWords, numEntities, hiddenSize, startLogits,
                               endLogits, errorOut)) {
        return false;
    }

    const int numBoundaries = numWords + 1;
    std::vector<std::vector<BoundaryCandidatePair>> perQueryCandidates(static_cast<size_t>(numEntities));
    int maxCandidates = 0;

    for (int q = 0; q < numEntities; ++q) {
        const float* sRow = startLogits.data() + static_cast<size_t>(q * numBoundaries);
        const float* eRow = endLogits.data() + static_cast<size_t>(q * numBoundaries);

        perQueryCandidates[static_cast<size_t>(q)] =
            proposeBoundaryCandidatesForQuery(sRow, eRow, numWords, _startTopK, _endTopK, _candidateBudget);
        maxCandidates = std::max(maxCandidates, static_cast<int>(perQueryCandidates[static_cast<size_t>(q)].size()));
    }

    if (maxCandidates == 0) {
        return true;
    }

    const size_t totalCandidates = static_cast<size_t>(numEntities) * static_cast<size_t>(maxCandidates);
    std::vector<int64_t> candidateIndices(totalCandidates * 2, 0);
    std::vector<uint8_t> candidateMask(totalCandidates, 0);
    std::vector<float> candidateLogits(totalCandidates, 0.0f);

    for (int q = 0; q < numEntities; ++q) {
        const auto& cands = perQueryCandidates[static_cast<size_t>(q)];

        for (size_t c = 0; c < cands.size(); ++c) {
            const size_t flat = static_cast<size_t>(q) * static_cast<size_t>(maxCandidates) + c;

            candidateIndices[flat * 2] = cands[c].start;
            candidateIndices[flat * 2 + 1] = cands[c].end;
            candidateMask[flat] = 1;
            candidateLogits[flat] = cands[c].priorLogit;
        }
    }

    if (_boundaryScorerSession) {
        if (!_runBoundaryScorer(wordEmbeddings, entityEmbeddings, numWords, numEntities, hiddenSize, maxCandidates,
                                candidateIndices, candidateMask, candidateLogits, errorOut)) {
            return false;
        }
    }

    for (int q = 0; q < numEntities; ++q) {
        for (int c = 0; c < maxCandidates; ++c) {
            const size_t flat = static_cast<size_t>(q * maxCandidates + c);
            
            if (candidateMask[flat] == 0) {
                continue;
            }

            const int startWord = static_cast<int>(candidateIndices[flat * 2]);
            const int endWordExclusive = static_cast<int>(candidateIndices[flat * 2 + 1]);

            if (startWord < 0 || endWordExclusive <= startWord || endWordExclusive > numWords) {
                continue;
            }

            const int charStart = tokenized.words.at(startWord).charStart;
            const int charEnd = tokenized.words.at(endWordExclusive - 1).charEnd;

            if (charStart < 0 || charEnd <= charStart || charEnd > clause.size()) {
                continue;
            }

            spansOut.append(GlinerSpanCandidate{
                .label = entityLabels.at(q),
                .text = clause.mid(charStart, charEnd - charStart),
                .charStart = charStart,
                .charEnd = charEnd,
                .score = stableSigmoid(candidateLogits[flat]),
            });
        }
    }

    return true;
}

bool Gliner2OnnxEngine::_scoreSpans(const QString& clause, const GlinerTokenizedInput& tokenized,
                                    const std::vector<float>& hiddenStates, int seqLen, int hiddenSize,
                                    const QStringList& entityLabels, QList<GlinerSpanCandidate>& spansOut,
                                    QString* errorOut) const
{
    if (entityLabels.isEmpty() || tokenized.words.isEmpty()) {
        return true;
    }

    if (tokenized.entityLabelTokenIndices.size() != static_cast<size_t>(entityLabels.size())) {
        setError(errorOut, QStringLiteral("Entity label marker count mismatch."));

        return false;
    }

    const int numWords = static_cast<int>(tokenized.words.size());
    const int numEntities = static_cast<int>(entityLabels.size());

    std::vector<int> wordTokenIndices;
    wordTokenIndices.reserve(static_cast<size_t>(numWords));

    for (const GlinerTokenizedInput::TextWord& word : tokenized.words) {
        wordTokenIndices.push_back(word.firstTokenIdx);
    }

    std::vector<float> wordEmbeddings;

    if (!gatherEmbeddings(hiddenStates, seqLen, hiddenSize, wordTokenIndices, wordEmbeddings, errorOut)) {
        return false;
    }

    std::vector<float> rawEntityEmbeddings;

    if (!gatherEmbeddings(hiddenStates, seqLen, hiddenSize, tokenized.entityLabelTokenIndices, rawEntityEmbeddings,
                          errorOut)) {
        return false;
    }

    if (_extractorType == GlinerExtractorType::Boundary) {
        return _scoreBoundarySpans(clause, tokenized, wordEmbeddings, rawEntityEmbeddings, numWords, numEntities,
                                   hiddenSize, entityLabels, spansOut, errorOut);
    }

    std::vector<float> entityEmbeddings;
    if (!_runCountEmbed(rawEntityEmbeddings, numEntities, hiddenSize, entityEmbeddings, errorOut)) {
        return false;
    }

    std::vector<float> spanRep;
    if (!_runSpanRep(wordEmbeddings, numWords, hiddenSize, spanRep, errorOut)) {
        return false;
    }

    for (int start = 0; start < numWords; ++start) {
        for (int width = 0; width < _maxWidth; ++width) {
            const int end = start + width;

            if (end >= numWords) {
                break;
            }

            const int charStart = tokenized.words.at(start).charStart;
            const int charEnd = tokenized.words.at(end).charEnd;

            if (charStart < 0 || charEnd <= charStart || charEnd > clause.size()) {
                continue;
            }

            const QString spanText = clause.mid(charStart, charEnd - charStart);
            const float* spanVec =
                spanRep.data() + static_cast<size_t>(start * _maxWidth + width) * static_cast<size_t>(hiddenSize);

            for (int e = 0; e < numEntities; ++e) {
                const float* entityVec =
                    entityEmbeddings.data() + static_cast<size_t>(e) * static_cast<size_t>(hiddenSize);

                const float prob = stableSigmoid(dotProduct(spanVec, entityVec, hiddenSize));
                
                spansOut.append(GlinerSpanCandidate{
                    .label = entityLabels.at(e),
                    .text = spanText,
                    .charStart = charStart,
                    .charEnd = charEnd,
                    .score = prob,
                });
            }
        }
    }

    return true;
}
