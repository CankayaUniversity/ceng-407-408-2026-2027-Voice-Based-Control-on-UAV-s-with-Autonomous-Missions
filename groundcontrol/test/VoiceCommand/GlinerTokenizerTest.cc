#include "GlinerTokenizerTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>

#include "NLU/GlinerTokenizer.h"

namespace {

constexpr int64_t kIdPad = 0;
constexpr int64_t kIdCls = 1;
constexpr int64_t kIdSep = 2;
constexpr int64_t kIdUnk = 3;
constexpr int64_t kIdLParen = 4;
constexpr int64_t kIdRParen = 5;
constexpr int64_t kIdP = 100;
constexpr int64_t kIdL = 101;
constexpr int64_t kIdE = 102;
constexpr int64_t kIdSepStruct = 103;
constexpr int64_t kIdSepText = 104;

QJsonObject makeAddedToken(int64_t id, const QString& content, bool special)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), static_cast<qint64>(id));
    obj.insert(QStringLiteral("content"), content);
    obj.insert(QStringLiteral("special"), special);
    return obj;
}

QJsonArray makeUnigramPiece(const QString& piece, double score)
{
    QJsonArray arr;
    arr.append(piece);
    arr.append(score);
    return arr;
}

QJsonObject buildUnigramTokenizerJson(bool lowercaseNormalizer = false)
{
    const QString sp = QString(QChar(0x2581));

    QJsonArray vocab;
    vocab.append(makeUnigramPiece(QStringLiteral("[PAD]"), 0.0));              // 0
    vocab.append(makeUnigramPiece(QStringLiteral("[CLS]"), 0.0));              // 1
    vocab.append(makeUnigramPiece(QStringLiteral("[SEP]"), 0.0));              // 2
    vocab.append(makeUnigramPiece(QStringLiteral("[UNK]"), 0.0));              // 3
    vocab.append(makeUnigramPiece(QStringLiteral("("), -1.0));                 // 4
    vocab.append(makeUnigramPiece(QStringLiteral(")"), -1.0));                 // 5
    vocab.append(makeUnigramPiece(sp + QStringLiteral("intent"), -1.5));       // 6
    vocab.append(makeUnigramPiece(sp + QStringLiteral("entities"), -1.5));     // 7
    vocab.append(makeUnigramPiece(sp + QStringLiteral("takeoff"), -2.0));      // 8
    vocab.append(makeUnigramPiece(sp + QStringLiteral("land"), -2.0));         // 9
    vocab.append(makeUnigramPiece(sp + QStringLiteral("altitude"), -2.0));     // 10
    vocab.append(makeUnigramPiece(sp + QStringLiteral("direction"), -2.0));    // 11
    vocab.append(makeUnigramPiece(sp + QStringLiteral("İniş"), -1.8));         // 12
    vocab.append(makeUnigramPiece(sp + QStringLiteral("iniş"), -1.8));         // 13
    vocab.append(makeUnigramPiece(sp + QStringLiteral("in"), -4.5));           // 14
    vocab.append(makeUnigramPiece(QStringLiteral("iş"), -4.5));                // 15
    vocab.append(makeUnigramPiece(sp + QStringLiteral("yüksel"), -2.1));       // 16
    vocab.append(makeUnigramPiece(sp + QStringLiteral("yük"), -4.0));          // 17
    vocab.append(makeUnigramPiece(QStringLiteral("sel"), -4.0));               // 18
    vocab.append(makeUnigramPiece(sp + QStringLiteral("doğu"), -2.2));         // 19
    vocab.append(makeUnigramPiece(sp + QStringLiteral("çık"), -2.3));          // 20
    vocab.append(makeUnigramPiece(sp + QStringLiteral("dön"), -2.3));          // 21
    vocab.append(makeUnigramPiece(sp + QStringLiteral("50"), -1.5));           // 22
    vocab.append(makeUnigramPiece(sp + QStringLiteral("metre"), -1.6));        // 23
    vocab.append(makeUnigramPiece(sp + QStringLiteral("39.92"), -2.0));        // 24
    vocab.append(makeUnigramPiece(sp + QStringLiteral("."), -1.2));            // 25
    vocab.append(makeUnigramPiece(sp + QStringLiteral(","), -1.2));            // 26
    vocab.append(makeUnigramPiece(sp + QStringLiteral("yap"), -1.7));          // 27
    vocab.append(makeUnigramPiece(sp + QStringLiteral("göz"), -3.0));          // 28
    vocab.append(makeUnigramPiece(QStringLiteral("et"), -3.0));                // 29
    vocab.append(makeUnigramPiece(sp + QStringLiteral("ışık"), -2.0));         // 30

    QJsonObject model;
    model.insert(QStringLiteral("type"), QStringLiteral("Unigram"));
    model.insert(QStringLiteral("unk_id"), static_cast<qint64>(kIdUnk));
    model.insert(QStringLiteral("vocab"), vocab);

    QJsonArray addedTokens;
    addedTokens.append(makeAddedToken(kIdPad, QStringLiteral("[PAD]"), true));
    addedTokens.append(makeAddedToken(kIdCls, QStringLiteral("[CLS]"), true));
    addedTokens.append(makeAddedToken(kIdSep, QStringLiteral("[SEP]"), true));
    addedTokens.append(makeAddedToken(kIdUnk, QStringLiteral("[UNK]"), true));
    addedTokens.append(makeAddedToken(kIdP, QStringLiteral("[P]"), true));
    addedTokens.append(makeAddedToken(kIdL, QStringLiteral("[L]"), true));
    addedTokens.append(makeAddedToken(kIdE, QStringLiteral("[E]"), true));
    addedTokens.append(makeAddedToken(kIdSepStruct, QStringLiteral("[SEP_STRUCT]"), true));
    addedTokens.append(makeAddedToken(kIdSepText, QStringLiteral("[SEP_TEXT]"), true));

    QJsonArray normalizers;
    QJsonObject nfc;
    nfc.insert(QStringLiteral("type"), QStringLiteral("NFC"));
    normalizers.append(nfc);
    if (lowercaseNormalizer) {
        QJsonObject lower;
        lower.insert(QStringLiteral("type"), QStringLiteral("Lowercase"));
        normalizers.append(lower);
    }

    QJsonObject normalizer;
    normalizer.insert(QStringLiteral("type"), QStringLiteral("Sequence"));
    normalizer.insert(QStringLiteral("normalizers"), normalizers);

    QJsonObject root;
    root.insert(QStringLiteral("normalizer"), normalizer);
    root.insert(QStringLiteral("added_tokens"), addedTokens);
    root.insert(QStringLiteral("model"), model);
    return root;
}

QJsonObject buildWordPieceTokenizerJson()
{
    QJsonObject vocab;
    vocab.insert(QStringLiteral("[PAD]"), 0);
    vocab.insert(QStringLiteral("[CLS]"), 1);
    vocab.insert(QStringLiteral("[SEP]"), 2);
    vocab.insert(QStringLiteral("[UNK]"), 3);
    vocab.insert(QStringLiteral("climb"), 4);
    vocab.insert(QStringLiteral("##ing"), 5);
    vocab.insert(QStringLiteral("to"), 6);
    vocab.insert(QStringLiteral("50"), 7);
    vocab.insert(QStringLiteral("m"), 8);

    QJsonObject model;
    model.insert(QStringLiteral("type"), QStringLiteral("WordPiece"));
    model.insert(QStringLiteral("unk_token"), QStringLiteral("[UNK]"));
    model.insert(QStringLiteral("continuing_subword_prefix"), QStringLiteral("##"));
    model.insert(QStringLiteral("max_input_chars_per_word"), 50);
    model.insert(QStringLiteral("vocab"), vocab);

    QJsonObject normalizer;
    normalizer.insert(QStringLiteral("type"), QStringLiteral("BertNormalizer"));
    normalizer.insert(QStringLiteral("lowercase"), true);
    normalizer.insert(QStringLiteral("strip_accents"), false);

    QJsonObject root;
    root.insert(QStringLiteral("normalizer"), normalizer);
    root.insert(QStringLiteral("model"), model);
    return root;
}

QJsonObject buildBpeTokenizerJson()
{
    QJsonObject vocab;
    vocab.insert(QStringLiteral("[UNK]"), 0);
    vocab.insert(QStringLiteral("a"), 1);
    vocab.insert(QStringLiteral("r"), 2);
    vocab.insert(QStringLiteral("m"), 3);
    vocab.insert(QStringLiteral("ar"), 4);
    vocab.insert(QStringLiteral("arm"), 5);

    QJsonArray merges;
    merges.append(QStringLiteral("a r"));
    merges.append(QStringLiteral("ar m"));

    QJsonObject model;
    model.insert(QStringLiteral("type"), QStringLiteral("BPE"));
    model.insert(QStringLiteral("unk_token"), QStringLiteral("[UNK]"));
    model.insert(QStringLiteral("vocab"), vocab);
    model.insert(QStringLiteral("merges"), merges);

    QJsonObject root;
    root.insert(QStringLiteral("model"), model);
    return root;
}

}  // namespace

void GlinerTokenizerTest::_testUnigramViterbiAndTurkishUtf8()
{
    GlinerTokenizer tokenizer;
    QString error;
    QVERIFY2(tokenizer.loadFromJson(buildUnigramTokenizerJson(false), &error), qPrintable(error));
    QVERIFY(tokenizer.isLoaded());
    QCOMPARE(tokenizer.modelType(), GlinerTokenizer::ModelType::Unigram);

    // Whole-word log-prob (-1.8 / -2.1) must beat split path (-4.5 + -4.5 = -9.0 / -4.0 + -4.0 = -8.0).
    // Covers Turkish UTF-8 characters: İ, ı, ş, ğ, ü, ö, ç.
    const QString text = QStringLiteral("İniş yüksel doğu çık dön ışık gözet");
    QList<GlinerTextToken> tokens;
    const std::vector<int64_t> ids = tokenizer.encodeTextOnly(text, &tokens);

    // "gözet" has no single-piece entry, so Viterbi splits it into "▁göz" (28) + "et" (29).
    const std::vector<int64_t> expected = {12, 16, 19, 20, 21, 30, 28, 29};
    QCOMPARE(ids, expected);
    QCOMPARE(tokens.size(), 8);
    QCOMPARE(tokens.at(0).piece, QString(QChar(0x2581)) + QStringLiteral("İniş"));
    QCOMPARE(tokens.at(6).piece, QString(QChar(0x2581)) + QStringLiteral("göz"));
    QCOMPARE(tokens.at(7).piece, QStringLiteral("et"));

    // Unknown characters collapse into a single [UNK] token.
    const std::vector<int64_t> unkIds = tokenizer.encodeTextOnly(QStringLiteral("zzz"));
    QCOMPARE(unkIds, std::vector<int64_t>({kIdUnk}));
}

void GlinerTokenizerTest::_testTurkishNormalizerDottedDotlessI()
{
    GlinerTokenizer tokenizer;
    QString error;
    QVERIFY2(tokenizer.loadFromJson(buildUnigramTokenizerJson(true), &error), qPrintable(error));

    // Turkish capital dotted 'İ' (U+0130) must lowercase cleanly to 'i' without stray U+0307,
    // while dotless 'ı' (U+0131) stays 'ı'.
    const std::vector<int64_t> ids = tokenizer.encodeTextOnly(QStringLiteral("İniş ışık"));
    QCOMPARE(ids, std::vector<int64_t>({13, 30}));
}

void GlinerTokenizerTest::_testExactCharacterOffsetTracking()
{
    GlinerTokenizer tokenizer;
    QVERIFY(tokenizer.loadFromJson(buildUnigramTokenizerJson(false)));

    const QString text = QStringLiteral("  İniş  yap, 50 metre 39.92.  ");
    QList<GlinerTextToken> tokens;
    tokenizer.encodeTextOnly(text, &tokens);

    QCOMPARE(tokens.size(), 7);
    const QStringList expectedSlices = {QStringLiteral("İniş"), QStringLiteral("yap"),  QStringLiteral(","),
                                        QStringLiteral("50"),   QStringLiteral("metre"), QStringLiteral("39.92"),
                                        QStringLiteral(".")};
    for (int i = 0; i < expectedSlices.size(); ++i) {
        const GlinerTextToken& tok = tokens.at(i);
        QCOMPARE(text.mid(tok.charStart, tok.charEnd - tok.charStart), expectedSlices.at(i));
    }

    // Multi-piece word "gözet" must track subword character spans accurately.
    const QString splitText = QStringLiteral("gözet");
    QList<GlinerTextToken> splitTokens;
    tokenizer.encodeTextOnly(splitText, &splitTokens);
    QCOMPARE(splitTokens.size(), 2);
    QCOMPARE(splitText.mid(splitTokens.at(0).charStart, splitTokens.at(0).charEnd - splitTokens.at(0).charStart),
             QStringLiteral("göz"));
    QCOMPARE(splitText.mid(splitTokens.at(1).charStart, splitTokens.at(1).charEnd - splitTokens.at(1).charStart),
             QStringLiteral("et"));
}

void GlinerTokenizerTest::_testSpecialControlTokenPreservation()
{
    GlinerTokenizer tokenizer;
    QVERIFY(tokenizer.loadFromJson(buildUnigramTokenizerJson(false)));

    QCOMPARE(tokenizer.tokenId(QStringLiteral("[P]")), kIdP);
    QCOMPARE(tokenizer.tokenId(QStringLiteral("[L]")), kIdL);
    QCOMPARE(tokenizer.tokenId(QStringLiteral("[E]")), kIdE);
    QCOMPARE(tokenizer.tokenId(QStringLiteral("[SEP_STRUCT]")), kIdSepStruct);
    QCOMPARE(tokenizer.tokenId(QStringLiteral("[SEP_TEXT]")), kIdSepText);
    QCOMPARE(tokenizer.tokenId(QStringLiteral("[CLS]")), kIdCls);
    QCOMPARE(tokenizer.tokenId(QStringLiteral("[SEP]")), kIdSep);
    QCOMPARE(tokenizer.tokenId(QStringLiteral("(")), kIdLParen);
    QCOMPARE(tokenizer.tokenId(QStringLiteral(")")), kIdRParen);

    // Special control tokens embedded in text must map directly to their added_tokens IDs.
    const std::vector<int64_t> ids = tokenizer.encodeTextOnly(QStringLiteral("[P] [L] [E] [SEP_STRUCT] [SEP_TEXT]"));
    QCOMPARE(ids, std::vector<int64_t>({kIdP, kIdL, kIdE, kIdSepStruct, kIdSepText}));
}

void GlinerTokenizerTest::_testSchemaPromptIndexAlignment()
{
    GlinerTokenizer tokenizer;
    QVERIFY(tokenizer.loadFromJson(buildUnigramTokenizerJson(false)));

    const QString text = QStringLiteral("50 metre yüksel, gözet");
    const QStringList intents = {QStringLiteral("takeoff"), QStringLiteral("land")};
    const QStringList entities = {QStringLiteral("altitude"), QStringLiteral("direction")};

    const GlinerTokenizedInput encoded = tokenizer.encodeSchemaAndText(text, intents, entities);

    QCOMPARE(encoded.attentionMask.size(), encoded.inputIds.size());
    for (int64_t mask : encoded.attentionMask) {
        QCOMPARE(mask, int64_t(1));
    }

    // GLiNER2 SchemaTransformer feeds schema+text without [CLS]/[SEP] wrapper tokens,
    // starting with '(' '[P]' 'entities' ... '[SEP_STRUCT]' '(' '[P]' 'intent' ... '[SEP_TEXT]'.
    QCOMPARE(encoded.inputIds.front(), kIdLParen);
    QCOMPARE(encoded.inputIds.at(1), kIdP);
    QVERIFY(encoded.entityLabelTokenIndices.front() < encoded.intentLabelTokenIndices.front());

    // Every [L] index must point to [L], and every [E] index must point to [E]
    QCOMPARE(encoded.intentLabelTokenIndices.size(), size_t(2));
    for (int idx : encoded.intentLabelTokenIndices) {
        QCOMPARE(encoded.inputIds.at(static_cast<size_t>(idx)), kIdL);
    }
    QCOMPARE(encoded.entityLabelTokenIndices.size(), size_t(2));
    for (int idx : encoded.entityLabelTokenIndices) {
        QCOMPARE(encoded.inputIds.at(static_cast<size_t>(idx)), kIdE);
    }

    // Token immediately preceding textStartTokenIndex must be [SEP_TEXT]
    QVERIFY(encoded.textStartTokenIndex > 0);
    QCOMPARE(encoded.inputIds.at(static_cast<size_t>(encoded.textStartTokenIndex - 1)), kIdSepText);

    // Verify exact word spans and token index ranges
    QCOMPARE(encoded.words.size(), 5);
    for (const GlinerTokenizedInput::TextWord& word : encoded.words) {
        QCOMPARE(text.mid(word.charStart, word.charEnd - word.charStart), word.text);
        QVERIFY(word.firstTokenIdx >= encoded.textStartTokenIndex);
        QVERIFY(word.lastTokenIdx >= word.firstTokenIdx);
    }

    // "50" -> 1 token, "gözet" -> 2 subword tokens ("▁göz", "et")
    QCOMPARE(encoded.words.at(0).text, QStringLiteral("50"));
    QCOMPARE(encoded.words.at(0).firstTokenIdx, encoded.textStartTokenIndex);
    QCOMPARE(encoded.words.at(0).lastTokenIdx, encoded.textStartTokenIndex);

    const GlinerTokenizedInput::TextWord& gozetWord = encoded.words.last();
    QCOMPARE(gozetWord.text, QStringLiteral("gözet"));
    QCOMPARE(gozetWord.lastTokenIdx - gozetWord.firstTokenIdx, 1);
    QCOMPARE(encoded.inputIds.at(static_cast<size_t>(gozetWord.firstTokenIdx)), int64_t(28));
    QCOMPARE(encoded.inputIds.at(static_cast<size_t>(gozetWord.lastTokenIdx)), int64_t(29));
}

void GlinerTokenizerTest::_testWordPieceFallback()
{
    GlinerTokenizer tokenizer;
    QString error;
    QVERIFY2(tokenizer.loadFromJson(buildWordPieceTokenizerJson(), &error), qPrintable(error));
    QCOMPARE(tokenizer.modelType(), GlinerTokenizer::ModelType::WordPiece);

    QList<GlinerTextToken> tokens;
    const std::vector<int64_t> ids = tokenizer.encodeTextOnly(QStringLiteral("Climbing to 50 m unknownword"), &tokens);
    QCOMPARE(ids, std::vector<int64_t>({4, 5, 6, 7, 8, 3}));
    QCOMPARE(tokens.size(), 6);
    QCOMPARE(tokens.at(0).piece, QStringLiteral("climb"));
    QCOMPARE(tokens.at(1).piece, QStringLiteral("##ing"));
    QCOMPARE(tokens.at(5).id, int64_t(3));
}

void GlinerTokenizerTest::_testBpeFallback()
{
    GlinerTokenizer tokenizer;
    QString error;
    QVERIFY2(tokenizer.loadFromJson(buildBpeTokenizerJson(), &error), qPrintable(error));
    QCOMPARE(tokenizer.modelType(), GlinerTokenizer::ModelType::Bpe);

    const std::vector<int64_t> ids = tokenizer.encodeTextOnly(QStringLiteral("arm"));
    QCOMPARE(ids, std::vector<int64_t>({5}));
}

void GlinerTokenizerTest::_testInvalidAndMissingJsonErrorHandling()
{
    GlinerTokenizer tokenizer;
    QString error;

    // Missing file
    QVERIFY(!tokenizer.loadFromFile(QStringLiteral("/nonexistent/path/tokenizer.json"), &error));
    QVERIFY(!tokenizer.isLoaded());
    QVERIFY(!error.isEmpty());

    // Malformed JSON on disk
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString badFilePath = QDir(tempDir.path()).filePath(QStringLiteral("bad_tokenizer.json"));
    QFile badFile(badFilePath);
    QVERIFY(badFile.open(QIODevice::WriteOnly));
    badFile.write("{ not valid json");
    badFile.close();

    error.clear();
    QVERIFY(!tokenizer.loadFromFile(badFilePath, &error));
    QVERIFY(!tokenizer.isLoaded());
    QVERIFY(!error.isEmpty());

    // Missing 'model' object
    error.clear();
    QVERIFY(!tokenizer.loadFromJson(QJsonObject{}, &error));
    QVERIFY(!tokenizer.isLoaded());
    QVERIFY(!error.isEmpty());

    // Unsupported model type
    QJsonObject unsupportedRoot;
    QJsonObject unsupportedModel;
    unsupportedModel.insert(QStringLiteral("type"), QStringLiteral("CharLevel"));
    unsupportedRoot.insert(QStringLiteral("model"), unsupportedModel);
    error.clear();
    QVERIFY(!tokenizer.loadFromJson(unsupportedRoot, &error));
    QVERIFY(!tokenizer.isLoaded());
    QVERIFY(!error.isEmpty());

    // Valid file load followed by clear()
    const QString validFilePath = QDir(tempDir.path()).filePath(QStringLiteral("valid_tokenizer.json"));
    QFile validFile(validFilePath);
    QVERIFY(validFile.open(QIODevice::WriteOnly));
    validFile.write(QJsonDocument(buildUnigramTokenizerJson(false)).toJson(QJsonDocument::Compact));
    validFile.close();

    QVERIFY(tokenizer.loadFromFile(validFilePath, &error));
    QVERIFY(tokenizer.isLoaded());
    tokenizer.clear();
    QVERIFY(!tokenizer.isLoaded());
    QVERIFY(tokenizer.encodeTextOnly(QStringLiteral("İniş")).empty());
}

void GlinerTokenizerTest::_testOptionalRealTokenizerParity()
{
    const QString modelDir = qEnvironmentVariable("QGC_GLINER2_TEST_MODEL_DIR").trimmed();
    if (modelDir.isEmpty()) {
        QSKIP("Set QGC_GLINER2_TEST_MODEL_DIR to run HuggingFace tokenizer parity verification.");
    }

    const QDir dir(modelDir);
    const QString tokenizerPath = dir.filePath(QStringLiteral("tokenizer.json"));
    const QString parityPath = dir.filePath(QStringLiteral("tokenizer_parity.json"));
    if (!QFileInfo::exists(tokenizerPath) || !QFileInfo::exists(parityPath)) {
        QSKIP("Real tokenizer.json or tokenizer_parity.json not present in QGC_GLINER2_TEST_MODEL_DIR.");
    }

    GlinerTokenizer tokenizer;
    QString error;
    QVERIFY2(tokenizer.loadFromFile(tokenizerPath, &error), qPrintable(error));

    QFile parityFile(parityPath);
    QVERIFY(parityFile.open(QIODevice::ReadOnly));
    const QJsonDocument doc = QJsonDocument::fromJson(parityFile.readAll());
    QVERIFY(doc.isObject());
    const QJsonObject root = doc.object();

    // Verify special token IDs match HuggingFace exactly
    const QJsonObject specialTokens = root.value(QStringLiteral("special_tokens")).toObject();
    const QJsonObject specialTokenIds = root.value(QStringLiteral("special_token_ids")).toObject();
    for (auto it = specialTokens.constBegin(); it != specialTokens.constEnd(); ++it) {
        const QString token = it.value().toString();
        const int64_t expectedId = static_cast<int64_t>(specialTokenIds.value(it.key()).toInteger(-1));
        QCOMPARE(tokenizer.tokenId(token), expectedId);
    }

    // Verify exact token ID parity on every TR/EN UAV sample (stripping HF [CLS]/[SEP])
    const int64_t clsId = tokenizer.tokenId(QStringLiteral("[CLS]"));
    const int64_t sepId = tokenizer.tokenId(QStringLiteral("[SEP]"));
    const QJsonArray samples = root.value(QStringLiteral("samples")).toArray();
    QVERIFY(!samples.isEmpty());

    for (const QJsonValue& sampleVal : samples) {
        const QJsonObject sample = sampleVal.toObject();
        const QString text = sample.value(QStringLiteral("text")).toString();
        const QJsonArray hfIdsArr = sample.value(QStringLiteral("input_ids")).toArray();

        std::vector<int64_t> expectedIds;
        expectedIds.reserve(static_cast<size_t>(hfIdsArr.size()));
        for (const QJsonValue& idVal : hfIdsArr) {
            const int64_t id = static_cast<int64_t>(idVal.toInteger(-1));
            if (id == clsId || id == sepId) {
                continue;
            }
            expectedIds.push_back(id);
        }

        const std::vector<int64_t> actualIds = tokenizer.encodeTextOnly(text);
        QVERIFY2(actualIds == expectedIds,
                 qPrintable(QStringLiteral("Token ID mismatch for '%1' (actual len=%2, expected len=%3)")
                                .arg(text)
                                .arg(actualIds.size())
                                .arg(expectedIds.size())));
    }
}

UT_REGISTER_TEST(GlinerTokenizerTest, TestLabel::Unit, TestLabel::Utilities)
