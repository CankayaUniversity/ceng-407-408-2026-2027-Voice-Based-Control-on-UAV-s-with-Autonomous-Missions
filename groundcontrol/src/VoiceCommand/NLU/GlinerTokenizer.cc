#include "GlinerTokenizer.h"

#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonParseError>

#include <algorithm>
#include <cmath>
#include <limits>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(GlinerTokenizerLog, "VoiceCommand.GlinerTokenizer")

namespace {

constexpr QChar kSentencePieceMetaspace(0x2581);
constexpr QChar kTurkishCapitalDottedI(0x0130);
constexpr QChar kTurkishSmallDotlessI(0x0131);
constexpr QChar kBpePairSeparator(0x0000);
constexpr int kDefaultMaxWordChars = 100;
constexpr double kUnkScorePenalty = 10.0;
constexpr int64_t kMissingTokenId = -1;

struct ViterbiSegment
{
    int start = 0;
    int end = 0;
    int64_t id = 0;
    bool isUnk = false;
};

void setError(QString* errorOut, const QString& message)
{
    if (errorOut != nullptr) {
        *errorOut = message;
        qCDebug(GlinerTokenizerLog) << message;

        return;
    }

    qCWarning(GlinerTokenizerLog) << message;
}

bool isInternalNumberPunctuation(const QString& text, int index)
{
    const QChar ch = text.at(index);

    if (ch != QLatin1Char('.') && ch != QLatin1Char(',')) {
        return false;
    }

    return index > 0 && index + 1 < text.size() && text.at(index - 1).isDigit() && text.at(index + 1).isDigit();
}

bool isInternalHyphen(const QString& text, int index)
{
    if (text.at(index) != QLatin1Char('-')) {
        return false;
    }

    return index > 0 && index + 1 < text.size() && text.at(index - 1).isLetterOrNumber() &&
           text.at(index + 1).isLetterOrNumber();
}

bool isWordContinuation(const QString& text, int index)
{
    const QChar ch = text.at(index);

    return ch.isLetterOrNumber() || ch == QLatin1Char('_') || isInternalNumberPunctuation(text, index) ||
           isInternalHyphen(text, index);
}

QString toLowerTurkishSafe(const QString& input)
{
    QString result;
    result.reserve(input.size());

    for (const QChar ch : input) {
        if (ch == kTurkishCapitalDottedI) {
            result.append(QLatin1Char('i'));
        } else if (ch == kTurkishSmallDotlessI) {
            result.append(kTurkishSmallDotlessI);
        } else {
            result.append(ch.toLower());
        }
    }

    return result;
}

QString stripNonSpacingMarks(const QString& input)
{
    const QString decomposed = input.normalized(QString::NormalizationForm_D);
    QString result;
    result.reserve(decomposed.size());

    for (const QChar ch : decomposed) {
        if (ch.category() != QChar::Mark_NonSpacing) {
            result.append(ch);
        }
    }

    return result;
}

int charStepAt(const QString& text, int index)
{
    if (text.at(index).isHighSurrogate() && index + 1 < text.size() && text.at(index + 1).isLowSurrogate()) {
        return 2;
    }

    return 1;
}

int mapNormalizedOffsetToOriginal(int normalizedOffset, int normalizedLen, int originalStart, int originalEnd)
{
    const int originalLen = originalEnd - originalStart;

    if (normalizedLen <= 0 || originalLen <= 0) {
        return originalStart;
    }

    if (normalizedLen == originalLen) {
        return std::clamp(originalStart + normalizedOffset, originalStart, originalEnd);
    }

    const int clamped = std::clamp(normalizedOffset, 0, normalizedLen);

    return std::clamp(originalStart + clamped, originalStart, originalEnd);
}

QString bpePairKey(const QString& left, const QString& right)
{
    QString key;

    key.reserve(left.size() + right.size() + 1);
    key.append(left);
    key.append(kBpePairSeparator);
    key.append(right);

    return key;
}

bool parseMergeEntry(const QJsonValue& value, QString& leftOut, QString& rightOut)
{
    if (value.isString()) {
        const QString line = value.toString();
        const qsizetype spaceIdx = line.indexOf(QLatin1Char(' '));

        if (spaceIdx <= 0 || spaceIdx + 1 >= line.size()) {
            return false;
        }

        leftOut = line.left(spaceIdx);
        rightOut = line.mid(spaceIdx + 1);

        return true;
    }
    if (value.isArray()) {
        const QJsonArray pair = value.toArray();

        if (pair.size() != 2 || !pair.at(0).isString() || !pair.at(1).isString()) {
            return false;
        }

        leftOut = pair.at(0).toString();
        rightOut = pair.at(1).toString();

        return true;
    }
    return false;
}

int findBestBpePairIndex(const QStringList& symbols, const QHash<QString, int>& mergeRanks)
{
    int bestRank = std::numeric_limits<int>::max();
    int bestIdx = -1;

    for (int i = 0; i + 1 < symbols.size(); ++i) {
        const auto it = mergeRanks.constFind(bpePairKey(symbols.at(i), symbols.at(i + 1)));

        if (it != mergeRanks.constEnd() && it.value() < bestRank) {
            bestRank = it.value();
            bestIdx = i;
        }
    }

    return bestIdx;
}

QStringList mergeAllOccurrencesOfPair(const QStringList& symbols, const QString& left, const QString& right)
{
    QStringList merged;
    merged.reserve(symbols.size());
    int i = 0;
    
    while (i < symbols.size()) {
        if (i + 1 < symbols.size() && symbols.at(i) == left && symbols.at(i + 1) == right) {
            merged.append(left + right);
            i += 2;
        } else {
            merged.append(symbols.at(i));
            ++i;
        }
    }

    return merged;
}

std::vector<ViterbiSegment> collapseConsecutiveUnks(const std::vector<ViterbiSegment>& segments, int64_t unkId)
{
    std::vector<ViterbiSegment> collapsed;
    collapsed.reserve(segments.size());

    for (const ViterbiSegment& seg : segments) {
        if (seg.isUnk && !collapsed.empty() && collapsed.back().isUnk) {
            collapsed.back().end = seg.end;
        } else {
            ViterbiSegment copy = seg;

            if (copy.isUnk) {
                copy.id = unkId;
            }
            collapsed.push_back(copy);
        }
    }

    return collapsed;
}

template <typename VocabMap>
std::vector<ViterbiSegment> runUnigramViterbi(const QString& target, const VocabMap& vocab, int maxPieceLen,
                                              double minScore, int64_t unkId)
{
    const int len = static_cast<int>(target.size());
    const double negInf = -std::numeric_limits<double>::infinity();
    const double unkPenalty = minScore - kUnkScorePenalty;

    std::vector<double> bestScore(static_cast<size_t>(len + 1), negInf);
    std::vector<int> bestPrev(static_cast<size_t>(len + 1), -1);
    std::vector<int64_t> bestId(static_cast<size_t>(len + 1), unkId);
    std::vector<bool> bestIsUnk(static_cast<size_t>(len + 1), false);
    bestScore[0] = 0.0;

    for (int i = 0; i < len; ++i) {
        if (!std::isfinite(bestScore[static_cast<size_t>(i)])) {
            continue;
        }

        const int maxSpan = std::min(len - i, maxPieceLen);

        for (int span = 1; span <= maxSpan; ++span) {
            const auto it = vocab.constFind(target.mid(i, span));

            if (it == vocab.constEnd()) {
                continue;
            }

            const double candidate = bestScore[static_cast<size_t>(i)] + it->score;
            const size_t next = static_cast<size_t>(i + span);

            if (candidate > bestScore[next]) {
                bestScore[next] = candidate;
                bestPrev[next] = i;
                bestId[next] = it->id;
                bestIsUnk[next] = false;
            }
        }

        const int step = charStepAt(target, i);
        const size_t nextUnk = static_cast<size_t>(i + step);
        const double unkCandidate = bestScore[static_cast<size_t>(i)] + unkPenalty;

        if (unkCandidate > bestScore[nextUnk]) {
            bestScore[nextUnk] = unkCandidate;
            bestPrev[nextUnk] = i;
            bestId[nextUnk] = unkId;
            bestIsUnk[nextUnk] = true;
        }
    }

    std::vector<ViterbiSegment> reversed;

    for (int pos = len; pos > 0 && bestPrev[static_cast<size_t>(pos)] >= 0; pos = bestPrev[static_cast<size_t>(pos)]) {
        const size_t idx = static_cast<size_t>(pos);
        reversed.push_back(ViterbiSegment{bestPrev[idx], pos, bestId[idx], bestIsUnk[idx]});
    }

    std::reverse(reversed.begin(), reversed.end());

    return collapseConsecutiveUnks(reversed, unkId);
}

}  // namespace

void GlinerTokenizer::clear()
{
    _loaded = false;
    _modelType = ModelType::None;
    _normalizer = NormalizerConfig{};
    _addedTokens.clear();
    _specialTokens.clear();
    _specialTokensByLengthDesc.clear();
    _tokenToId.clear();
    _idToToken.clear();
    _unigramVocab.clear();
    _maxUnigramPieceLen = 1;
    _minUnigramScore = -kUnkScorePenalty;
    _prependMetaspace = true;
    _continuingSubwordPrefix = QStringLiteral("##");
    _maxInputCharsPerWord = kDefaultMaxWordChars;
    _bpeMergeRanks.clear();
    _bpeEndOfWordSuffix.clear();
    _unkId = 0;
    _clsId = kMissingTokenId;
    _sepId = kMissingTokenId;
}

bool GlinerTokenizer::loadFromFile(const QString& tokenizerJsonPath, QString* errorOut)
{
    clear();

    QFile file(tokenizerJsonPath);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(errorOut, QStringLiteral("Failed to open tokenizer.json at '%1': %2")
                               .arg(tokenizerJsonPath, file.errorString()));
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);

    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        setError(errorOut, QStringLiteral("Invalid JSON in '%1': %2").arg(tokenizerJsonPath, parseError.errorString()));
        return false;
    }

    return loadFromJson(doc.object(), errorOut);
}

bool GlinerTokenizer::loadFromJson(const QJsonObject& root, QString* errorOut)
{
    clear();

    if (!root.contains(QStringLiteral("model")) || !root.value(QStringLiteral("model")).isObject()) {
        setError(errorOut, QStringLiteral("tokenizer.json missing required 'model' object"));
        return false;
    }

    if (root.contains(QStringLiteral("normalizer"))) {
        _parseNormalizer(root.value(QStringLiteral("normalizer")));
    }

    if (!_parseModel(root.value(QStringLiteral("model")).toObject(), errorOut)) {
        clear();
        return false;
    }

    if (root.contains(QStringLiteral("added_tokens")) && root.value(QStringLiteral("added_tokens")).isArray()) {
        _parseAddedTokens(root.value(QStringLiteral("added_tokens")).toArray());
    }

    _resolveSpecialTokenIds();
    _loaded = true;
    qCDebug(GlinerTokenizerLog) << "Loaded tokenizer modelType=" << static_cast<int>(_modelType)
                                << "vocabSize=" << _tokenToId.size() << "addedTokens=" << _addedTokens.size();

    return true;
}

int64_t GlinerTokenizer::tokenId(const QString& token) const
{
    const auto addedIt = _addedTokens.constFind(token);

    if (addedIt != _addedTokens.constEnd()) {
        return addedIt.value();
    }

    const auto vocabIt = _tokenToId.constFind(token);

    return (vocabIt != _tokenToId.constEnd()) ? vocabIt.value() : kMissingTokenId;
}

QString GlinerTokenizer::tokenForId(int64_t id) const
{
    return _idToToken.value(id);
}

bool GlinerTokenizer::_parseNormalizer(const QJsonValue& normalizerValue)
{
    if (!normalizerValue.isObject()) {
        return true;
    }

    const QJsonObject obj = normalizerValue.toObject();
    const QString type = obj.value(QStringLiteral("type")).toString();

    if (type == QStringLiteral("Sequence")) {
        const QJsonArray list = obj.value(QStringLiteral("normalizers")).toArray();

        for (const QJsonValue& child : list) {
            _parseNormalizer(child);
        }

        return true;
    }

    if (type == QStringLiteral("NFC")) {
        _normalizer.unicodeForm = QString::NormalizationForm_C;
        _normalizer.applyUnicodeNormalization = true;
    } else if (type == QStringLiteral("NFKC")) {
        _normalizer.unicodeForm = QString::NormalizationForm_KC;
        _normalizer.applyUnicodeNormalization = true;
    } else if (type == QStringLiteral("NFD")) {
        _normalizer.unicodeForm = QString::NormalizationForm_D;
        _normalizer.applyUnicodeNormalization = true;
    } else if (type == QStringLiteral("NFKD")) {
        _normalizer.unicodeForm = QString::NormalizationForm_KD;
        _normalizer.applyUnicodeNormalization = true;
    } else if (type == QStringLiteral("Lowercase")) {
        _normalizer.lowercase = true;
    } else if (type == QStringLiteral("BertNormalizer")) {
        _normalizer.lowercase = obj.value(QStringLiteral("lowercase")).toBool(false);
        const QJsonValue stripVal = obj.value(QStringLiteral("strip_accents"));
        _normalizer.stripAccents = stripVal.isBool() ? stripVal.toBool() : _normalizer.lowercase;
    } else if (type == QStringLiteral("StripAccents")) {
        _normalizer.stripAccents = true;
    }

    return true;
}

bool GlinerTokenizer::_parseAddedTokens(const QJsonArray& addedTokensArray)
{
    for (const QJsonValue& entryVal : addedTokensArray) {
        if (!entryVal.isObject()) {
            continue;
        }

        const QJsonObject entry = entryVal.toObject();
        const QString content = entry.value(QStringLiteral("content")).toString();
        
        if (content.isEmpty() || !entry.contains(QStringLiteral("id"))) {
            continue;
        }
        
        const int64_t id = static_cast<int64_t>(entry.value(QStringLiteral("id")).toInteger(kMissingTokenId));
        
        if (id < 0) {
            continue;
        }
        
        _addedTokens.insert(content, id);
        _tokenToId.insert(content, id);
        _idToToken.insert(id, content);
        
        if (entry.value(QStringLiteral("special")).toBool(false)) {
            _specialTokens.insert(content);
        }
    }
    _specialTokensByLengthDesc = QStringList(_specialTokens.cbegin(), _specialTokens.cend());
    std::sort(_specialTokensByLengthDesc.begin(), _specialTokensByLengthDesc.end(),
              [](const QString& a, const QString& b) { return a.size() > b.size(); });

    return true;
}

bool GlinerTokenizer::_parseModel(const QJsonObject& modelObject, QString* errorOut)
{
    const QString type = modelObject.value(QStringLiteral("type")).toString();

    if (type == QStringLiteral("Unigram")) {
        return _parseUnigramModel(modelObject, errorOut);
    }
    if (type == QStringLiteral("WordPiece")) {
        return _parseWordPieceModel(modelObject, errorOut);
    }
    if (type == QStringLiteral("BPE")) {
        return _parseBpeModel(modelObject, errorOut);
    }

    setError(errorOut, QStringLiteral("Unsupported tokenizer model type: '%1'").arg(type));

    return false;
}

bool GlinerTokenizer::_parseUnigramModel(const QJsonObject& modelObject, QString* errorOut)
{
    const QJsonValue vocabValue = modelObject.value(QStringLiteral("vocab"));

    if (!vocabValue.isArray()) {
        setError(errorOut, QStringLiteral("Unigram model requires 'vocab' array"));

        return false;
    }

    const QJsonArray vocabArray = vocabValue.toArray();
    if (vocabArray.isEmpty()) {
        setError(errorOut, QStringLiteral("Unigram model 'vocab' array is empty"));

        return false;
    }

    _modelType = ModelType::Unigram;
    _prependMetaspace = false;
    _maxUnigramPieceLen = 1;
    double minScore = 0.0;
    bool hasFiniteScore = false;

    for (int i = 0; i < vocabArray.size(); ++i) {
        const QJsonArray pair = vocabArray.at(i).toArray();

        if (pair.size() < 2 || !pair.at(0).isString()) {
            continue;
        }

        const QString piece = pair.at(0).toString();
        const double score = pair.at(1).toDouble(0.0);
        const int64_t id = static_cast<int64_t>(i);

        _tokenToId.insert(piece, id);
        _idToToken.insert(id, piece);

        if (!piece.isEmpty()) {
            _unigramVocab.insert(piece, UnigramPiece{id, score});
            _maxUnigramPieceLen = std::max(_maxUnigramPieceLen, static_cast<int>(piece.size()));

            if (piece.startsWith(kSentencePieceMetaspace)) {
                _prependMetaspace = true;
            }

            if (std::isfinite(score)) {
                minScore = hasFiniteScore ? std::min(minScore, score) : score;
                hasFiniteScore = true;
            }
        }
    }

    _minUnigramScore = hasFiniteScore ? minScore : -kUnkScorePenalty;
    _unkId = static_cast<int64_t>(modelObject.value(QStringLiteral("unk_id")).toInteger(0));

    return !_tokenToId.isEmpty();
}

bool GlinerTokenizer::_parseWordPieceModel(const QJsonObject& modelObject, QString* errorOut)
{
    const QJsonValue vocabValue = modelObject.value(QStringLiteral("vocab"));
    if (!vocabValue.isObject()) {
        setError(errorOut, QStringLiteral("WordPiece model requires 'vocab' object"));

        return false;
    }

    const QJsonObject vocabObj = vocabValue.toObject();
    if (vocabObj.isEmpty()) {
        setError(errorOut, QStringLiteral("WordPiece model 'vocab' object is empty"));

        return false;
    }

    _modelType = ModelType::WordPiece;
    _prependMetaspace = false;
    _continuingSubwordPrefix = modelObject.value(QStringLiteral("continuing_subword_prefix"))
                                   .toString(QStringLiteral("##"));
    _maxInputCharsPerWord = modelObject.value(QStringLiteral("max_input_chars_per_word")).toInt(kDefaultMaxWordChars);

    for (auto it = vocabObj.constBegin(); it != vocabObj.constEnd(); ++it) {
        const int64_t id = static_cast<int64_t>(it.value().toInteger(kMissingTokenId));

        if (id >= 0) {
            _tokenToId.insert(it.key(), id);
            _idToToken.insert(id, it.key());
        }
    }

    const QString unkToken = modelObject.value(QStringLiteral("unk_token")).toString(QStringLiteral("[UNK]"));
    _unkId = _tokenToId.value(unkToken, 0);

    return !_tokenToId.isEmpty();
}

bool GlinerTokenizer::_parseBpeModel(const QJsonObject& modelObject, QString* errorOut)
{
    const QJsonValue vocabValue = modelObject.value(QStringLiteral("vocab"));
    if (!vocabValue.isObject()) {
        setError(errorOut, QStringLiteral("BPE model requires 'vocab' object"));

        return false;
    }

    const QJsonObject vocabObj = vocabValue.toObject();
    if (vocabObj.isEmpty()) {
        setError(errorOut, QStringLiteral("BPE model 'vocab' object is empty"));

        return false;
    }

    _modelType = ModelType::Bpe;
    _prependMetaspace = false;
    _bpeEndOfWordSuffix = modelObject.value(QStringLiteral("end_of_word_suffix")).toString();

    for (auto it = vocabObj.constBegin(); it != vocabObj.constEnd(); ++it) {
        const int64_t id = static_cast<int64_t>(it.value().toInteger(kMissingTokenId));

        if (id >= 0) {
            _tokenToId.insert(it.key(), id);
            _idToToken.insert(id, it.key());
        }
    }

    const QJsonArray merges = modelObject.value(QStringLiteral("merges")).toArray();
    for (int rank = 0; rank < merges.size(); ++rank) {
        QString left;
        QString right;

        if (parseMergeEntry(merges.at(rank), left, right)) {
            _bpeMergeRanks.insert(bpePairKey(left, right), rank);
        }
    }

    const QString unkToken = modelObject.value(QStringLiteral("unk_token")).toString(QStringLiteral("[UNK]"));
    _unkId = _tokenToId.value(unkToken, 0);

    return !_tokenToId.isEmpty();
}

void GlinerTokenizer::_resolveSpecialTokenIds()
{
    _clsId = tokenId(QStringLiteral("[CLS]"));
    _sepId = tokenId(QStringLiteral("[SEP]"));

    if (!_idToToken.contains(_unkId)) {
        const int64_t bracketUnk = tokenId(QStringLiteral("[UNK]"));
        const int64_t angleUnk = tokenId(QStringLiteral("<unk>"));

        if (bracketUnk >= 0) {
            _unkId = bracketUnk;
        } else if (angleUnk >= 0) {
            _unkId = angleUnk;
        }
    }
}

QString GlinerTokenizer::_normalizeText(const QString& input) const
{
    QString text = input;

    if (_normalizer.applyUnicodeNormalization) {
        text = text.normalized(_normalizer.unicodeForm);
    }

    if (_normalizer.lowercase) {
        text = toLowerTurkishSafe(text);
    }

    if (_normalizer.stripAccents) {
        text = stripNonSpacingMarks(text);
    }

    return text;
}

QString GlinerTokenizer::_matchSpecialTokenAt(const QString& text, int index) const
{
    if (_specialTokensByLengthDesc.isEmpty()) {
        return {};
    }

    const QStringView tail = QStringView(text).mid(index);
    for (const QString& special : _specialTokensByLengthDesc) {
        if (tail.startsWith(special)) {
            return special;
        }
    }

    return {};
}

QList<GlinerTokenizer::RawWordSpan> GlinerTokenizer::_splitWords(const QString& text) const
{
    QList<RawWordSpan> spans;
    const int length = static_cast<int>(text.size());
    int index = 0;

    while (index < length) {
        if (text.at(index).isSpace()) {
            ++index;
            continue;
        }

        const QString matchedSpecial = _matchSpecialTokenAt(text, index);
        if (!matchedSpecial.isEmpty()) {
            const int end = index + static_cast<int>(matchedSpecial.size());
            spans.append(RawWordSpan{matchedSpecial, index, end});
            index = end;
            continue;
        }

        const int start = index;
        if (text.at(index).isLetterOrNumber() || text.at(index) == QLatin1Char('_')) {
            ++index;

            while (index < length && isWordContinuation(text, index)) {
                ++index;
            }
        } else {
            index += charStepAt(text, index);
        }

        spans.append(RawWordSpan{text.mid(start, index - start), start, index});
    }

    return spans;
}

QList<GlinerTextToken> GlinerTokenizer::_encodeWord(const RawWordSpan& word) const
{
    const auto addedIt = _addedTokens.constFind(word.text);
    if (addedIt != _addedTokens.constEnd()) {
        return {GlinerTextToken{addedIt.value(), word.text, word.charStart, word.charEnd}};
    }

    const QString normalized = _normalizeText(word.text);
    if (normalized.isEmpty()) {
        return {};
    }

    switch (_modelType) {
        case ModelType::Unigram:
            return _encodeUnigramWord(word, normalized);
        case ModelType::WordPiece:
            return _encodeWordPieceWord(word, normalized);
        case ModelType::Bpe:
            return _encodeBpeWord(word, normalized);
        case ModelType::None:
            return {};
    }

    return {};
}

QList<GlinerTextToken> GlinerTokenizer::_encodeUnigramWord(const RawWordSpan& word, const QString& normalized) const
{
    const bool addedPrefix = _prependMetaspace && !normalized.startsWith(kSentencePieceMetaspace);
    const QString target = addedPrefix ? (QString(kSentencePieceMetaspace) + normalized) : normalized;
    const std::vector<ViterbiSegment> segments =
        runUnigramViterbi(target, _unigramVocab, _maxUnigramPieceLen, _minUnigramScore, _unkId);

    const int prefixOffset = addedPrefix ? 1 : 0;
    const int normalizedLen = static_cast<int>(normalized.size());
    QList<GlinerTextToken> tokens;
    tokens.reserve(static_cast<qsizetype>(segments.size()));

    for (const ViterbiSegment& seg : segments) {
        const int normStart = std::max(0, seg.start - prefixOffset);
        const int normEnd = std::max(0, seg.end - prefixOffset);
        const int origStart = mapNormalizedOffsetToOriginal(normStart, normalizedLen, word.charStart, word.charEnd);
        const int origEnd = mapNormalizedOffsetToOriginal(normEnd, normalizedLen, word.charStart, word.charEnd);
        const QString piece = seg.isUnk ? _idToToken.value(_unkId) : target.mid(seg.start, seg.end - seg.start);
        tokens.append(GlinerTextToken{seg.id, piece, origStart, origEnd});
    }
    return tokens;
}

QList<GlinerTextToken> GlinerTokenizer::_encodeWordPieceWord(const RawWordSpan& word, const QString& normalized) const
{
    const int len = static_cast<int>(normalized.size());
    if (len > _maxInputCharsPerWord) {
        return {GlinerTextToken{_unkId, _idToToken.value(_unkId), word.charStart, word.charEnd}};
    }

    QList<GlinerTextToken> tokens;
    int start = 0;

    while (start < len) {
        int end = len;
        int64_t matchedId = kMissingTokenId;
        QString matchedPiece;

        while (end > start) {
            const QString candidate =
                (start > 0) ? (_continuingSubwordPrefix + normalized.mid(start, end - start)) : normalized.mid(start, end - start);
            const auto it = _tokenToId.constFind(candidate);

            if (it != _tokenToId.constEnd()) {
                matchedId = it.value();
                matchedPiece = candidate;
                break;
            }

            --end;
        }

        if (matchedId == kMissingTokenId) {
            return {GlinerTextToken{_unkId, _idToToken.value(_unkId), word.charStart, word.charEnd}};
        }

        const int origStart = mapNormalizedOffsetToOriginal(start, len, word.charStart, word.charEnd);
        const int origEnd = mapNormalizedOffsetToOriginal(end, len, word.charStart, word.charEnd);
        tokens.append(GlinerTextToken{matchedId, matchedPiece, origStart, origEnd});
        start = end;
    }

    return tokens;
}

QList<GlinerTextToken> GlinerTokenizer::_encodeBpeWord(const RawWordSpan& word, const QString& normalized) const
{
    QStringList symbols;
    const int len = static_cast<int>(normalized.size());
    
    for (int i = 0; i < len; i += charStepAt(normalized, i)) {
        symbols.append(normalized.mid(i, charStepAt(normalized, i)));
    }

    if (!symbols.isEmpty() && !_bpeEndOfWordSuffix.isEmpty()) {
        symbols.last().append(_bpeEndOfWordSuffix);
    }

    while (symbols.size() > 1) {
        const int bestIdx = findBestBpePairIndex(symbols, _bpeMergeRanks);

        if (bestIdx < 0) {
            break;
        }

        symbols = mergeAllOccurrencesOfPair(symbols, symbols.at(bestIdx), symbols.at(bestIdx + 1));
    }

    QList<GlinerTextToken> tokens;
    tokens.reserve(symbols.size());
    int cursor = 0;

    for (const QString& sym : symbols) {
        const auto it = _tokenToId.constFind(sym);
        const int64_t id = (it != _tokenToId.constEnd()) ? it.value() : _unkId;
        int rawSpanLen = static_cast<int>(sym.size());

        if (!_bpeEndOfWordSuffix.isEmpty() && sym.endsWith(_bpeEndOfWordSuffix)) {
            rawSpanLen -= static_cast<int>(_bpeEndOfWordSuffix.size());
        }

        const int origStart = mapNormalizedOffsetToOriginal(cursor, len, word.charStart, word.charEnd);
        cursor = std::min(len, cursor + std::max(0, rawSpanLen));
        const int origEnd = mapNormalizedOffsetToOriginal(cursor, len, word.charStart, word.charEnd);
        tokens.append(GlinerTextToken{id, sym, origStart, origEnd});
    }

    return tokens;
}

void GlinerTokenizer::_appendControlToken(std::vector<int64_t>& ids, const QString& token) const
{
    if (token == QStringLiteral("(") || token == QStringLiteral(")")) {
        const std::vector<int64_t> encoded = encodeTextOnly(token);
        const bool hasUnk = std::any_of(encoded.cbegin(), encoded.cend(),
                                        [this](int64_t id) { return id == _unkId; });

        if (!encoded.empty() && !hasUnk) {
            ids.insert(ids.end(), encoded.cbegin(), encoded.cend());
            return;
        }
    }

    const int64_t exactId = tokenId(token);
    if (exactId >= 0) {
        ids.push_back(exactId);
        return;
    }

    if (_prependMetaspace) {
        const int64_t prefixedId = tokenId(QString(kSentencePieceMetaspace) + token);

        if (prefixedId >= 0) {
            ids.push_back(prefixedId);
            return;
        }
    }

    if (_unkId >= 0) {
        ids.push_back(_unkId);
    }
}

void GlinerTokenizer::_appendEncodedText(std::vector<int64_t>& ids, const QString& text) const
{
    const QList<RawWordSpan> words = _splitWords(text);

    for (const RawWordSpan& word : words) {
        const QList<GlinerTextToken> encoded = _encodeWord(word);

        for (const GlinerTextToken& tok : encoded) {
            ids.push_back(tok.id);
        }
    }
}

void GlinerTokenizer::_appendSchemaBlock(std::vector<int64_t>& ids, const QString& blockName,
                                         const QString& labelMarker, const QStringList& labels,
                                         std::vector<int>& markerIndicesOut) const
{
    _appendControlToken(ids, QStringLiteral("("));
    _appendControlToken(ids, QStringLiteral("[P]"));
    _appendEncodedText(ids, blockName);
    _appendControlToken(ids, QStringLiteral("("));

    for (const QString& label : labels) {
        markerIndicesOut.push_back(static_cast<int>(ids.size()));
        _appendControlToken(ids, labelMarker);
        _appendEncodedText(ids, label);
    }

    _appendControlToken(ids, QStringLiteral(")"));
    _appendControlToken(ids, QStringLiteral(")"));
}

std::vector<int64_t> GlinerTokenizer::encodeTextOnly(const QString& text, QList<GlinerTextToken>* tokensOut) const
{
    std::vector<int64_t> ids;

    if (tokensOut != nullptr) {
        tokensOut->clear();
    }

    if (!_loaded || text.isEmpty()) {
        return ids;
    }

    const QList<RawWordSpan> words = _splitWords(text);

    for (const RawWordSpan& word : words) {
        const QList<GlinerTextToken> wordTokens = _encodeWord(word);

        for (const GlinerTextToken& tok : wordTokens) {
            ids.push_back(tok.id);

            if (tokensOut != nullptr) {
                tokensOut->append(tok);
            }
        }
    }

    return ids;
}

GlinerTokenizedInput GlinerTokenizer::encodeSchemaAndText(const QString& text, const QStringList& intentLabels,
                                                          const QStringList& entityLabels) const
{
    GlinerTokenizedInput result;
    if (!_loaded) {
        return result;
    }

    // Match GLiNER2 SchemaTransformer ordering: entities block first, [SEP_STRUCT], then intent block,
    // without [CLS]/[SEP] wrapper tokens.
    if (!entityLabels.isEmpty()) {
        _appendSchemaBlock(result.inputIds, QStringLiteral("entities"), QStringLiteral("[E]"), entityLabels,
                           result.entityLabelTokenIndices);
    }

    if (!entityLabels.isEmpty() && !intentLabels.isEmpty()) {
        _appendControlToken(result.inputIds, QStringLiteral("[SEP_STRUCT]"));
    }

    if (!intentLabels.isEmpty()) {
        _appendSchemaBlock(result.inputIds, QStringLiteral("intent"), QStringLiteral("[L]"), intentLabels,
                           result.intentLabelTokenIndices);
    }

    _appendControlToken(result.inputIds, QStringLiteral("[SEP_TEXT]"));
    result.textStartTokenIndex = static_cast<int>(result.inputIds.size());

    const QList<RawWordSpan> words = _splitWords(text);
    result.words.reserve(words.size());

    for (const RawWordSpan& word : words) {
        const QList<GlinerTextToken> wordTokens = _encodeWord(word);

        if (wordTokens.isEmpty()) {
            continue;
        }

        const int firstIdx = static_cast<int>(result.inputIds.size());

        for (const GlinerTextToken& tok : wordTokens) {
            result.inputIds.push_back(tok.id);
        }

        const int lastIdx = static_cast<int>(result.inputIds.size()) - 1;
        result.words.append(GlinerTokenizedInput::TextWord{word.text, word.charStart, word.charEnd, firstIdx, lastIdx});
    }

    // GLiNER2 appends a terminal period token when input text lacks sentence-ending punctuation.
    if (!words.isEmpty()) {
        const QString& lastWord = words.last().text;
        const bool hasTerminalPunct =
            lastWord == QLatin1StringView(".") || lastWord == QLatin1StringView("!") || lastWord == QLatin1StringView("?");

        if (!hasTerminalPunct) {
            const std::vector<int64_t> dotTokens = encodeTextOnly(QStringLiteral("."));
            const bool hasUnk = std::any_of(dotTokens.cbegin(), dotTokens.cend(),
                                            [this](int64_t id) { return id == _unkId; });
                                            
            if (!dotTokens.empty() && !hasUnk) {
                result.inputIds.insert(result.inputIds.end(), dotTokens.cbegin(), dotTokens.cend());
            }
        }
    }

    result.attentionMask.assign(result.inputIds.size(), 1);
    return result;
}
