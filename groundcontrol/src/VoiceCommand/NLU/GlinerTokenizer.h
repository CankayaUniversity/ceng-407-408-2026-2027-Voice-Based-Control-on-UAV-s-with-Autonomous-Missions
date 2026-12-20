#pragma once

#include <QtCore/QHash>
#include <QtCore/QJsonObject>
#include <QtCore/QList>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <cstdint>
#include <vector>

/// \brief Single encoded subword token with UTF-16 character offsets into the original text.
struct GlinerTextToken
{
    int64_t id = 0;
    QString piece;
    int charStart = 0;  ///< Inclusive UTF-16 offset into original input text
    int charEnd = 0;    ///< Exclusive UTF-16 offset into original input text
};

/// \brief Complete tokenized GLiNER2 schema + text input ready for ONNX Runtime inference.
struct GlinerTokenizedInput
{
    /// \brief Word-level span mapping original UTF-16 character offsets to inclusive token indices.
    struct TextWord
    {
        QString text;
        int charStart = 0;       ///< Inclusive UTF-16 offset into original text
        int charEnd = 0;         ///< Exclusive UTF-16 offset into original text
        int firstTokenIdx = -1;  ///< Inclusive index of first subword token in inputIds
        int lastTokenIdx = -1;   ///< Inclusive index of last subword token in inputIds
    };

    std::vector<int64_t> inputIds;
    std::vector<int64_t> attentionMask;
    std::vector<int> intentLabelTokenIndices;  ///< Positions of each [L] token in inputIds
    std::vector<int> entityLabelTokenIndices;  ///< Positions of each [E] token in inputIds
    int textStartTokenIndex = -1;              ///< First token index immediately after [SEP_TEXT]
    QList<TextWord> words;
};

/// \brief Pure Qt6/C++ HuggingFace tokenizer.json loader and GLiNER2 prompt encoder.
///
/// Supports Unigram (SentencePiece Viterbi DP, primary for mDeBERTa-v3 / gliner2-multi-v1),
/// WordPiece (greedy longest-match), and BPE (merge-rank) models without external dependencies
/// or regular expressions.
class GlinerTokenizer
{
public:
    enum class ModelType
    {
        None,
        Unigram,
        WordPiece,
        Bpe
    };

    GlinerTokenizer() = default;

    /// Loads a HuggingFace tokenizer.json file from disk.
    bool loadFromFile(const QString& tokenizerJsonPath, QString* errorOut = nullptr);

    /// Loads tokenizer state from an already-parsed HuggingFace tokenizer.json root object.
    bool loadFromJson(const QJsonObject& root, QString* errorOut = nullptr);

    /// Resets all loaded vocabulary and normalizer state.
    void clear();

    bool isLoaded() const { return _loaded; }

    ModelType modelType() const { return _modelType; }

    int vocabSize() const { return static_cast<int>(_tokenToId.size()); }

    /// Returns the vocabulary ID for an exact token string, or -1 if absent.
    int64_t tokenId(const QString& token) const;

    /// Returns the token string for a vocabulary ID, or an empty string if absent.
    QString tokenForId(int64_t id) const;

    /// Encodes GLiNER2 schema prompt and transcript text into model-ready tensors and word spans.
    GlinerTokenizedInput encodeSchemaAndText(const QString& text, const QStringList& intentLabels,
                                             const QStringList& entityLabels) const;

    /// Encodes raw text without schema framing or [CLS]/[SEP] wrappers for parity testing.
    std::vector<int64_t> encodeTextOnly(const QString& text, QList<GlinerTextToken>* tokensOut = nullptr) const;

private:
    struct UnigramPiece
    {
        int64_t id = 0;
        double score = 0.0;
    };

    struct NormalizerConfig
    {
        QString::NormalizationForm unicodeForm = QString::NormalizationForm_C;
        bool applyUnicodeNormalization = false;
        bool lowercase = false;
        bool stripAccents = false;
    };

    struct RawWordSpan
    {
        QString text;
        int charStart = 0;
        int charEnd = 0;
    };

    bool _parseNormalizer(const QJsonValue& normalizerValue);
    bool _parseAddedTokens(const QJsonArray& addedTokensArray);
    bool _parseModel(const QJsonObject& modelObject, QString* errorOut);
    bool _parseUnigramModel(const QJsonObject& modelObject, QString* errorOut);
    bool _parseWordPieceModel(const QJsonObject& modelObject, QString* errorOut);
    bool _parseBpeModel(const QJsonObject& modelObject, QString* errorOut);
    void _resolveSpecialTokenIds();

    QString _normalizeText(const QString& input) const;
    QList<RawWordSpan> _splitWords(const QString& text) const;
    QString _matchSpecialTokenAt(const QString& text, int index) const;
    QList<GlinerTextToken> _encodeWord(const RawWordSpan& word) const;
    QList<GlinerTextToken> _encodeUnigramWord(const RawWordSpan& word, const QString& normalized) const;
    QList<GlinerTextToken> _encodeWordPieceWord(const RawWordSpan& word, const QString& normalized) const;
    QList<GlinerTextToken> _encodeBpeWord(const RawWordSpan& word, const QString& normalized) const;

    void _appendControlToken(std::vector<int64_t>& ids, const QString& token) const;
    void _appendEncodedText(std::vector<int64_t>& ids, const QString& text) const;
    void _appendSchemaBlock(std::vector<int64_t>& ids, const QString& blockName, const QString& labelMarker,
                            const QStringList& labels, std::vector<int>& markerIndicesOut) const;

    bool _loaded = false;
    ModelType _modelType = ModelType::None;
    NormalizerConfig _normalizer;

    QHash<QString, int64_t> _addedTokens;
    QSet<QString> _specialTokens;
    QStringList _specialTokensByLengthDesc;
    QHash<QString, int64_t> _tokenToId;
    QHash<int64_t, QString> _idToToken;

    // Unigram state
    QHash<QString, UnigramPiece> _unigramVocab;
    int _maxUnigramPieceLen = 1;
    double _minUnigramScore = -10.0;
    bool _prependMetaspace = true;

    // WordPiece state
    QString _continuingSubwordPrefix = QStringLiteral("##");
    int _maxInputCharsPerWord = 100;

    // BPE state
    QHash<QString, int> _bpeMergeRanks;
    QString _bpeEndOfWordSuffix;

    // Cached special IDs (-1 when not present in vocab)
    int64_t _unkId = 0;
    int64_t _clsId = -1;
    int64_t _sepId = -1;
};
