#include "NluParserInfrastructureTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>

#include "NLU/DeterministicMatcher.h"
#include "NLU/IntentParserFactory.h"
#include "NLU/IntentParserInterface.h"
#include "NLU/NluModelResolver.h"

namespace {

bool writeBytes(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    const bool ok = file.write(bytes) == bytes.size();
    file.close();
    return ok;
}

class MinimalCustomParser : public IntentParserInterface
{
public:
    IntentParseResult parse(const QString& transcript, const VehicleStateSnapshot& vehicleState) override
    {
        Q_UNUSED(vehicleState);
        return {false, transcript, {}, QStringLiteral("custom")};
    }
};

}  // namespace

void NluParserInfrastructureTest::_testNluConfigDefaultsAndThreadCount()
{
    NluConfig defaultConfig;
    const int autoThreads = defaultConfig.resolvedThreadCount();
    QVERIFY(autoThreads >= 2);
    QVERIFY(autoThreads <= 8);
    QCOMPARE(defaultConfig.language, QStringLiteral("en"));
    QCOMPARE(defaultConfig.useGpu, false);
    QCOMPARE(defaultConfig.confidenceThreshold, 0.5f);
    QVERIFY(defaultConfig.modelPath.isEmpty());

    NluConfig explicitConfig;
    explicitConfig.threadCount = 6;
    QCOMPARE(explicitConfig.resolvedThreadCount(), 6);
}

void NluParserInfrastructureTest::_testIntentParseResultMetricsAndLifecycle()
{
    IntentParseResult defaultResult;
    QCOMPARE(defaultResult.success, false);
    QCOMPARE(defaultResult.confidence, 1.0f);
    QCOMPARE(defaultResult.inferenceTimeMs, qint64(0));

    MinimalCustomParser customParser;
    QCOMPARE(customParser.initialize(NluConfig{}), true);
    QCOMPARE(customParser.isLoaded(), true);
    QCOMPARE(customParser.backendName(), QStringLiteral("custom"));
    QCOMPARE(customParser.engineType(), NluEngineType::Custom);
    customParser.unload();
    QCOMPARE(customParser.isLoaded(), true);

    DeterministicMatcher matcher;
    NluConfig cfg;
    cfg.language = QStringLiteral("tr");
    cfg.useGpu = true;
    cfg.confidenceThreshold = 0.75f;
    QVERIFY(matcher.initialize(cfg));
    QCOMPARE(matcher.isLoaded(), true);
    QCOMPARE(matcher.backendName(), QStringLiteral("deterministic"));
    QCOMPARE(matcher.engineType(), NluEngineType::Deterministic);
    QCOMPARE(matcher.config().language, QStringLiteral("tr"));
    QCOMPARE(matcher.config().useGpu, true);
    QCOMPARE(matcher.config().confidenceThreshold, 0.75f);

    const IntentParseResult ok = matcher.parse(QStringLiteral("arm"));
    QVERIFY(ok.success);
    QCOMPARE(ok.confidence, 1.0f);
    QVERIFY(ok.inferenceTimeMs >= 0);

    const IntentParseResult fail = matcher.parse(QStringLiteral("hello world"));
    QVERIFY(!fail.success);
    QCOMPARE(fail.confidence, 0.0f);
    QVERIFY(fail.inferenceTimeMs >= 0);

    const IntentParseResult empty = matcher.parse(QStringLiteral("   "));
    QVERIFY(!empty.success);
    QCOMPARE(empty.confidence, 0.0f);
    QVERIFY(empty.inferenceTimeMs >= 0);
}

void NluParserInfrastructureTest::_testFactoryInferEngineType()
{
    QCOMPARE(IntentParserFactory::inferEngineTypeFromPath(QString()), NluEngineType::Deterministic);
    QCOMPARE(IntentParserFactory::inferEngineTypeFromPath(QStringLiteral("deterministic")),
             NluEngineType::Deterministic);
    QCOMPARE(IntentParserFactory::inferEngineTypeFromPath(QStringLiteral("DeterministicMatcher")),
             NluEngineType::Deterministic);

    QCOMPARE(IntentParserFactory::inferEngineTypeFromPath(QStringLiteral("/models/nlu/gliner2-base.onnx")),
             NluEngineType::OnnxGliner);
    QCOMPARE(IntentParserFactory::inferEngineTypeFromPath(QStringLiteral("/models/nlu/qwen2.5-1.5b.gguf")),
             NluEngineType::LlamaCpp);
    QCOMPARE(IntentParserFactory::inferEngineTypeFromPath(QStringLiteral("/models/nlu/unknown-file.bin")),
             NluEngineType::Custom);

    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir root(tempRoot.path());

    const QString onnxDir = root.filePath(QStringLiteral("gliner2-bundle"));
    const QString ct2Dir = root.filePath(QStringLiteral("mt5-uav-seq2seq"));
    const QString ggufDir = root.filePath(QStringLiteral("slm-bundle"));
    const QString manifestDir = root.filePath(QStringLiteral("custom-named-dir"));
    QVERIFY(QDir().mkpath(onnxDir));
    QVERIFY(QDir().mkpath(ct2Dir));
    QVERIFY(QDir().mkpath(ggufDir));
    QVERIFY(QDir().mkpath(manifestDir));

    QVERIFY(writeBytes(QDir(onnxDir).filePath(QStringLiteral("encoder.onnx")), "ONNX"));
    QVERIFY(writeBytes(QDir(ct2Dir).filePath(QStringLiteral("model.bin")), "CT2"));
    QVERIFY(writeBytes(QDir(ggufDir).filePath(QStringLiteral("model-q4.gguf")), "GGUF"));
    QVERIFY(
        writeBytes(QDir(manifestDir).filePath(QStringLiteral("nlu_manifest.json")), R"({"backend":"ctranslate2"})"));

    QCOMPARE(IntentParserFactory::inferEngineTypeFromPath(onnxDir), NluEngineType::OnnxGliner);
    QCOMPARE(IntentParserFactory::inferEngineTypeFromPath(ct2Dir), NluEngineType::CTranslate2);
    QCOMPARE(IntentParserFactory::inferEngineTypeFromPath(ggufDir), NluEngineType::LlamaCpp);
    QCOMPARE(IntentParserFactory::inferEngineTypeFromPath(manifestDir), NluEngineType::CTranslate2);
}

void NluParserInfrastructureTest::_testFactoryCreate()
{
    ignoreLogMessage("VoiceCommand.IntentParserFactory", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Requested NLU engine type .*")));

    auto deterministic = IntentParserFactory::create(NluEngineType::Deterministic);
    QVERIFY(deterministic != nullptr);
    QCOMPARE(deterministic->engineType(), NluEngineType::Deterministic);
    QCOMPARE(deterministic->backendName(), QStringLiteral("deterministic"));

    const NluModelDescriptor builtInDesc = NluModelResolver::builtInDeterministicDescriptor();
    auto byDesc = IntentParserFactory::createForDescriptor(builtInDesc);
    QVERIFY(byDesc != nullptr);
    QCOMPARE(byDesc->engineType(), NluEngineType::Deterministic);

    auto byEmptyPath = IntentParserFactory::createForModelPath(QString());
    QVERIFY(byEmptyPath != nullptr);
    QCOMPARE(byEmptyPath->engineType(), NluEngineType::Deterministic);

#ifdef QGC_ENABLE_NLU_ONNX
    auto gliner = IntentParserFactory::create(NluEngineType::OnnxGliner);
    QVERIFY(gliner != nullptr);
    QCOMPARE(gliner->engineType(), NluEngineType::OnnxGliner);
    QCOMPARE(gliner->backendName(), QStringLiteral("gliner2-onnx"));
#else
    QVERIFY(IntentParserFactory::create(NluEngineType::OnnxGliner) == nullptr);
#endif
    QVERIFY(IntentParserFactory::create(NluEngineType::CTranslate2) == nullptr);
    QVERIFY(IntentParserFactory::create(NluEngineType::LlamaCpp) == nullptr);
    QVERIFY(IntentParserFactory::create(NluEngineType::Custom) == nullptr);
}

void NluParserInfrastructureTest::_testDynamicModelDiscovery()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir dir(tempRoot.path());

    const QList<NluModelDescriptor> builtInOnly =
        NluModelResolver::discoverModels(QString(), dir.absolutePath(), true, true);
    QCOMPARE(builtInOnly.size(), 1);
    QCOMPARE(builtInOnly.first().id, NluModelResolver::deterministicModelId());
    QCOMPARE(builtInOnly.first().isBuiltIn, true);

    QVERIFY(NluModelResolver::discoverModels(QString(), dir.absolutePath(), true, false).isEmpty());

    QVERIFY(writeBytes(dir.filePath(QStringLiteral("gliner2-en-base.onnx")), "ONNX"));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("qwen2.5-1.5b.gguf")), "GGUF"));
    QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("mt5-uav.tr.ct2"))));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("mt5-uav.tr.ct2/model.bin")), "CT2"));
    QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("gliner-dir"))));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("gliner-dir/model.onnx")), "ONNX"));
    QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("llama-dir"))));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("llama-dir/weights.gguf")), "GGUF"));

    // Invalid entries must be ignored
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("empty.onnx")), ""));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("notes.txt")), "TEXT"));
    QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("empty-dir"))));
    QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("zero-ct2-dir"))));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("zero-ct2-dir/model.bin")), ""));
    QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("unrelated-dir"))));
    QVERIFY(writeBytes(dir.filePath(QStringLiteral("unrelated-dir/readme.md")), "DOC"));

    const QList<NluModelDescriptor> diskModels =
        NluModelResolver::discoverModels(QString(), dir.absolutePath(), true, false);
    QCOMPARE(diskModels.size(), 5);

    NluModelDescriptor glinerEn;
    QVERIFY(NluModelResolver::inspectModelFileOrDir(dir.filePath(QStringLiteral("gliner2-en-base.onnx")), glinerEn));
    QCOMPARE(glinerEn.engineType, NluEngineType::OnnxGliner);
    QCOMPARE(glinerEn.supportedLanguages, QStringList({QStringLiteral("en")}));
    QCOMPARE(glinerEn.isBuiltIn, false);

    NluModelDescriptor ct2Tr;
    QVERIFY(NluModelResolver::inspectModelFileOrDir(dir.filePath(QStringLiteral("mt5-uav.tr.ct2")), ct2Tr));
    QCOMPARE(ct2Tr.engineType, NluEngineType::CTranslate2);
    QCOMPARE(ct2Tr.supportedLanguages, QStringList({QStringLiteral("tr")}));

    NluModelDescriptor ggufMulti;
    QVERIFY(NluModelResolver::inspectModelFileOrDir(dir.filePath(QStringLiteral("qwen2.5-1.5b.gguf")), ggufMulti));
    QCOMPARE(ggufMulti.engineType, NluEngineType::LlamaCpp);
    QVERIFY(ggufMulti.supportedLanguages.contains(QStringLiteral("en")));
    QVERIFY(ggufMulti.supportedLanguages.contains(QStringLiteral("tr")));
}

void NluParserInfrastructureTest::_testSearchCascadePrecedenceAndShadowing()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir root(tempRoot.path());

    const QString envDir = root.filePath(QStringLiteral("env_nlu"));
    const QString appDir = root.filePath(QStringLiteral("app_root"));
    const QString appNluDir = QDir(appDir).filePath(QStringLiteral("models/nlu"));
    const QString srcRoot = root.filePath(QStringLiteral("src_root"));
    const QString srcNluDir = QDir(srcRoot).filePath(QStringLiteral("models/nlu"));
    const QString nestedAppDir = QDir(srcRoot).filePath(QStringLiteral("build/Debug"));

    QVERIFY(QDir().mkpath(envDir));
    QVERIFY(QDir().mkpath(appNluDir));
    QVERIFY(QDir().mkpath(srcNluDir));
    QVERIFY(QDir().mkpath(nestedAppDir));

    const QStringList dirs = NluModelResolver::searchDirectories(appDir, envDir, true);
    QVERIFY(dirs.size() >= 2);
    QCOMPARE(dirs.at(0), QDir::cleanPath(envDir));
    QCOMPARE(dirs.at(1), QDir::cleanPath(appNluDir));

    const QStringList nestedDirs = NluModelResolver::searchDirectories(nestedAppDir, QString(), true);
    QVERIFY(nestedDirs.contains(QDir::cleanPath(srcNluDir)));

    const QString shadowedInEnv = QDir(envDir).filePath(QStringLiteral("shared.onnx"));
    const QString shadowedInApp = QDir(appNluDir).filePath(QStringLiteral("shared.onnx"));
    const QString appOnly = QDir(appNluDir).filePath(QStringLiteral("app-only.gguf"));
    QVERIFY(writeBytes(shadowedInEnv, "ENV"));
    QVERIFY(writeBytes(shadowedInApp, "APP"));
    QVERIFY(writeBytes(appOnly, "GGUF"));

    const QList<NluModelDescriptor> discovered = NluModelResolver::discoverModels(appDir, envDir, true, false);
    QCOMPARE(discovered.size(), 2);
    QCOMPARE(discovered.at(0).id, QStringLiteral("shared.onnx"));
    QCOMPARE(discovered.at(0).absoluteFilePath, QFileInfo(shadowedInEnv).absoluteFilePath());
    QCOMPARE(discovered.at(1).id, QStringLiteral("app-only.gguf"));
}

void NluParserInfrastructureTest::_testResolveModelAndConfig()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir dir(tempRoot.path());

    const QString onnxPath = dir.filePath(QStringLiteral("gliner2-en-base.onnx"));
    const QString trCt2Path = dir.filePath(QStringLiteral("mt5-uav.tr.ct2"));
    QVERIFY(writeBytes(onnxPath, "ONNX"));
    QVERIFY(QDir().mkpath(trCt2Path));
    QVERIFY(writeBytes(QDir(trCt2Path).filePath(QStringLiteral("model.bin")), "CT2"));

    NluModelDescriptor desc;
    QVERIFY(NluModelResolver::resolveModel(QStringLiteral("gliner2-en-base.onnx"), QStringLiteral("en"), desc,
                                           QString(), dir.absolutePath(), true, true));
    QCOMPARE(desc.id, QStringLiteral("gliner2-en-base.onnx"));
    QCOMPARE(desc.engineType, NluEngineType::OnnxGliner);

    QVERIFY(NluModelResolver::resolveModel(QStringLiteral("mt5-uav.tr.ct2 (Seq2Seq / CTranslate2)"),
                                           QStringLiteral("en"), desc, QString(), dir.absolutePath(), true, true));
    QCOMPARE(desc.id, QStringLiteral("mt5-uav.tr.ct2"));

    QVERIFY(NluModelResolver::resolveModel(onnxPath, QStringLiteral("en"), desc, QString(), dir.absolutePath(), true,
                                           true));
    QCOMPARE(desc.id, QStringLiteral("gliner2-en-base.onnx"));

    // Empty or unknown selection falls back to built-in DeterministicMatcher
    QVERIFY(NluModelResolver::resolveModel(QString(), QStringLiteral("en"), desc, QString(), dir.absolutePath(), true,
                                           true));
    QCOMPARE(desc.isBuiltIn, true);
    QCOMPARE(desc.id, NluModelResolver::deterministicModelId());

    QVERIFY(NluModelResolver::resolveModel(QStringLiteral("nonexistent-model"), QStringLiteral("en"), desc, QString(),
                                           dir.absolutePath(), true, true));
    QCOMPARE(desc.isBuiltIn, true);

    // Without built-in, fallback matches requested language
    QVERIFY(NluModelResolver::resolveModel(QString(), QStringLiteral("tr"), desc, QString(), dir.absolutePath(), true,
                                           false));
    QCOMPARE(desc.id, QStringLiteral("mt5-uav.tr.ct2"));

    const NluConfig resolvedOnnx = NluModelResolver::resolveConfig(1, QStringLiteral("gliner2-en-base.onnx"), true,
                                                                   1.5f, QString(), dir.absolutePath(), true);
    QCOMPARE(resolvedOnnx.language, QStringLiteral("tr"));
    QCOMPARE(resolvedOnnx.useGpu, true);
    QCOMPARE(resolvedOnnx.confidenceThreshold, 1.0f);
    QCOMPARE(resolvedOnnx.modelPath, QFileInfo(onnxPath).absoluteFilePath());

    const NluConfig resolvedBuiltIn = NluModelResolver::resolveConfig(0, QStringLiteral("deterministic"), false, -0.2f,
                                                                      QString(), dir.absolutePath(), true);
    QCOMPARE(resolvedBuiltIn.language, QStringLiteral("en"));
    QCOMPARE(resolvedBuiltIn.useGpu, false);
    QCOMPARE(resolvedBuiltIn.confidenceThreshold, 0.0f);
    QVERIFY(resolvedBuiltIn.modelPath.isEmpty());
}

UT_REGISTER_TEST(NluParserInfrastructureTest, TestLabel::Unit, TestLabel::Utilities)
