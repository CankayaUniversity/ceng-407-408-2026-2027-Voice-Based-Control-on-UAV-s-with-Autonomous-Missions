#pragma once

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <memory>
#include <vector>

#include <onnxruntime_cxx_api.h>

#include "Gliner2PostProcessor.h"
#include "GlinerTokenizer.h"
#include "IntentParserInterface.h"

/// \brief Supported GLiNER span extraction architectures.
enum class GlinerExtractorType : uint8_t
{
    Span = 0,      ///< GLiNER2 fixed-width span grid (`span_rep.onnx` + `count_embed.onnx`)
    Boundary = 1,  ///< GLiNER2.5 sparse start/end boundary pairing (`boundary_marginals.onnx` + `boundary_scorer.onnx`)
};

/// \brief ONNX Runtime C++ inference engine for modular GLiNER2 / GLiNER2.5 UAV NLU models.
///
/// Loads `tokenizer.json` and modular ONNX sub-graphs described by `nlu_manifest.json`:
/// - GLiNER2 (`extractor = "span"`): `encoder.onnx`, `classifier.onnx`, `span_rep.onnx`, `count_embed.onnx`
/// - GLiNER2.5 (`extractor = "boundary"`): `encoder.onnx`, `classifier.onnx`, `boundary_marginals.onnx`, `boundary_scorer.onnx`
/// with graceful fallback for minimal single-graph or partial bundles used in unit tests.
class Gliner2OnnxEngine
{
public:
    static constexpr int kDefaultMaxWidth = 8;
    static constexpr int kMinMaxWidth = 1;
    static constexpr int kMaxAllowedWidth = 32;
    static constexpr int kDefaultBoundaryTopK = 16;
    static constexpr int kDefaultCandidateBudget = 128;
    static constexpr int kMaxCandidateBudget = 512;

    Gliner2OnnxEngine() = default;
    ~Gliner2OnnxEngine() = default;

    Gliner2OnnxEngine(const Gliner2OnnxEngine&) = delete;
    Gliner2OnnxEngine& operator=(const Gliner2OnnxEngine&) = delete;

    /// Loads tokenizer and ONNX Runtime sessions from `config.modelPath`.
    bool initialize(const NluConfig& config, QString* errorOut = nullptr);

    /// Releases all ONNX Runtime sessions and resets tokenizer state.
    void unload();

    bool isLoaded() const { return _loaded; }
    QString activeExecutionProvider() const { return _activeProvider; }
    GlinerExtractorType extractorType() const { return _extractorType; }
    int maxSpanWidth() const { return _maxWidth; }
    int hiddenSize() const { return _hiddenSize; }

    /// Runs GLiNER2 schema+text inference on a single clause and populates intent/span scores.
    bool inferClause(const QString& clause, const QStringList& intentLabels, const QStringList& entityLabels,
                     GlinerClauseOutput& out, QString* errorOut = nullptr) const;

private:
    struct ResolvedModelFiles
    {
        QString tokenizerPath;
        QString encoderPath;
        QString classifierPath;
        QString spanRepPath;
        QString countEmbedPath;
        QString boundaryMarginalsPath;
        QString boundaryScorerPath;
        GlinerExtractorType extractorType = GlinerExtractorType::Span;
        bool extractorExplicitInManifest = false;
        int maxWidth = kDefaultMaxWidth;
        int startTopK = kDefaultBoundaryTopK;
        int endTopK = kDefaultBoundaryTopK;
        int candidateBudget = kDefaultCandidateBudget;
        int hiddenSizeHint = 0;
    };

    static bool _resolveModelFiles(const QString& modelPath, ResolvedModelFiles& filesOut, QString* errorOut);
    static void _parseManifestIfPresent(const QString& modelDir, ResolvedModelFiles& filesOut);

    bool _runEncoder(const GlinerTokenizedInput& tokenized, std::vector<float>& hiddenStatesOut, int& seqLenOut,
                     int& hiddenSizeOut, QString* errorOut) const;
    bool _scoreIntents(const GlinerTokenizedInput& tokenized, const std::vector<float>& hiddenStates, int seqLen,
                       int hiddenSize, const QStringList& intentLabels, QList<GlinerIntentScore>& scoresOut,
                       QString* errorOut) const;
    bool _scoreSpans(const QString& clause, const GlinerTokenizedInput& tokenized,
                     const std::vector<float>& hiddenStates, int seqLen, int hiddenSize,
                     const QStringList& entityLabels, QList<GlinerSpanCandidate>& spansOut,
                     QString* errorOut) const;
    bool _runCountEmbed(const std::vector<float>& entityEmbeddings, int numEntities, int hiddenSize,
                        std::vector<float>& transformedOut, QString* errorOut) const;
    bool _runSpanRep(const std::vector<float>& wordEmbeddings, int numWords, int hiddenSize,
                     std::vector<float>& spanRepOut, QString* errorOut) const;
    bool _scoreBoundarySpans(const QString& clause, const GlinerTokenizedInput& tokenized,
                             const std::vector<float>& wordEmbeddings, const std::vector<float>& entityEmbeddings,
                             int numWords, int numEntities, int hiddenSize, const QStringList& entityLabels,
                             QList<GlinerSpanCandidate>& spansOut, QString* errorOut) const;
    bool _runBoundaryMarginals(const std::vector<float>& wordEmbeddings, const std::vector<float>& entityEmbeddings,
                               int numWords, int numEntities, int hiddenSize, std::vector<float>& startLogitsOut,
                               std::vector<float>& endLogitsOut, QString* errorOut) const;
    bool _runBoundaryScorer(const std::vector<float>& wordEmbeddings, const std::vector<float>& entityEmbeddings,
                            int numWords, int numEntities, int hiddenSize, int numCandidates,
                            const std::vector<int64_t>& candidateIndices, const std::vector<uint8_t>& candidateMask,
                            std::vector<float>& candidateLogitsOut, QString* errorOut) const;

    GlinerTokenizer _tokenizer;
    std::unique_ptr<Ort::Session> _encoderSession;
    std::unique_ptr<Ort::Session> _classifierSession;
    std::unique_ptr<Ort::Session> _spanRepSession;
    std::unique_ptr<Ort::Session> _countEmbedSession;
    std::unique_ptr<Ort::Session> _boundaryMarginalsSession;
    std::unique_ptr<Ort::Session> _boundaryScorerSession;

    QString _activeProvider;
    GlinerExtractorType _extractorType = GlinerExtractorType::Span;
    int _maxWidth = kDefaultMaxWidth;
    int _startTopK = kDefaultBoundaryTopK;
    int _endTopK = kDefaultBoundaryTopK;
    int _candidateBudget = kDefaultCandidateBudget;
    int _hiddenSize = 0;
    bool _loaded = false;
};
