#include "SttEngineTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "STT/SpeechToTextInterface.h"
#include "STT/SttEngineFactory.h"
#include "STT/SttModelManager.h"
#include "STT/SttModelResolver.h"
#include "STT/WhisperEngine.h"
#include "STT/WhisperHallucinationsData.h"

void SttEngineTest::_testSttConfigResolvedThreadCount()
{
    SttConfig defaultConfig;
    const int autoThreads = defaultConfig.resolvedThreadCount();
    QVERIFY(autoThreads >= 2);
    QVERIFY(autoThreads <= 8);
    QVERIFY(defaultConfig.vocabularyHints.isEmpty());
    QCOMPARE(defaultConfig.useGpu, false);
    QCOMPARE(defaultConfig.language, QStringLiteral("en"));

    SttConfig explicitConfig;
    explicitConfig.threadCount = 6;
    QCOMPARE(explicitConfig.resolvedThreadCount(), 6);
}

void SttEngineTest::_testEngineFactoryInferType()
{
    QCOMPARE(SttEngineFactory::inferEngineTypeFromPath(QStringLiteral("")), SttEngineType::Whisper);
    QCOMPARE(SttEngineFactory::inferEngineTypeFromPath(QStringLiteral("/models/stt/ggml-base.en.bin")),
             SttEngineType::Whisper);
    QCOMPARE(SttEngineFactory::inferEngineTypeFromPath(QStringLiteral("C:/models/stt/ggml-tiny.bin")),
             SttEngineType::Whisper);
    QCOMPARE(SttEngineFactory::inferEngineTypeFromPath(QStringLiteral("/models/stt/sherpa-zipformer.onnx")),
             SttEngineType::Onnx);
    QCOMPARE(SttEngineFactory::inferEngineTypeFromPath(QStringLiteral("/models/stt/vosk-model-small-en-us-0.15")),
             SttEngineType::Vosk);
}

void SttEngineTest::_testEngineFactoryCreate()
{
    ignoreLogMessage("VoiceCommand.SttEngineFactory", QtWarningMsg,
                     QRegularExpression(QStringLiteral(
                         "Requested STT engine type .* (?:is not yet registered|requires building with)")));

    auto whisperEngine = SttEngineFactory::createForModelPath(QStringLiteral("/models/stt/ggml-base.en.bin"));
    QVERIFY(whisperEngine != nullptr);
    QCOMPARE(whisperEngine->engineType(), SttEngineType::Whisper);
    QCOMPARE(whisperEngine->backendName(), QStringLiteral("whisper.cpp"));
    QCOMPARE(whisperEngine->isLoaded(), false);

    auto onnxEngine = SttEngineFactory::createForModelPath(QStringLiteral("/models/stt/model.onnx"));
#ifdef QGC_ENABLE_STT_ONNX
    QVERIFY(onnxEngine != nullptr);
    QCOMPARE(onnxEngine->engineType(), SttEngineType::Onnx);
    QCOMPARE(onnxEngine->backendName(), QStringLiteral("sherpa-onnx"));
    QCOMPARE(onnxEngine->isLoaded(), false);
#else
    QVERIFY(onnxEngine == nullptr);
#endif

    // Unimplemented Vosk engine returns nullptr safely without crashing
    auto voskEngine = SttEngineFactory::createForModelPath(QStringLiteral("/models/stt/vosk-model-small-en-us-0.15"));
    QVERIFY(voskEngine == nullptr);
}

void SttEngineTest::_testCTranslate2Model_data()
{
    QTest::addColumn<QString>("tokenizer");
    QTest::newRow("tokenizer") << QStringLiteral("tokenizer.json");
    QTest::newRow("vocabulary-json") << QStringLiteral("vocabulary.json");
    QTest::newRow("vocabulary-text") << QStringLiteral("vocabulary.txt");
}

void SttEngineTest::_testCTranslate2Model()
{
    QFETCH(QString, tokenizer);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString modelId = QStringLiteral("faster-whisper-small");
    const QDir model(root.filePath(modelId));
    QVERIFY(QDir().mkpath(model.path()));
    const QString path = QDir::toNativeSeparators(model.absolutePath());
    const auto writeFile = [&model](const QString& name, const QByteArray& data) {
        QFile file(model.filePath(name));
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };

    SttModelDescriptor desc;
    QVERIFY(!SttEngineFactory::isCTranslate2ModelDirectory(path));
    QVERIFY(writeFile(QStringLiteral("model.bin"), "weights"));
    QVERIFY(writeFile(QStringLiteral("config.json"), "{}"));
    QVERIFY(!SttModelResolver::inspectModelFileOrDir(path, desc));
    QVERIFY(writeFile(tokenizer, {}));
    QVERIFY(!SttModelResolver::inspectModelFileOrDir(path, desc));
    QVERIFY(writeFile(tokenizer, "tokens"));

    QVERIFY(SttEngineFactory::isCTranslate2ModelDirectory(path));
    QCOMPARE(SttEngineFactory::inferEngineTypeFromPath(path), SttEngineType::CTranslate2);
    QVERIFY(SttModelResolver::inspectModelFileOrDir(path, desc));
    QCOMPARE(desc.engineType, SttEngineType::CTranslate2);

    const auto models = SttModelResolver::discoverModels(QString(), QDir::toNativeSeparators(root.path()), true);
    QCOMPARE(models.size(), 1);
    QCOMPARE(models.first().id, modelId);
    QCOMPARE(models.first().engineType, SttEngineType::CTranslate2);
    QCOMPARE(models.first().absoluteFilePath, model.absolutePath());

#if defined(QGC_ENABLE_STT_CT2) && QGC_ENABLE_STT_CT2
    auto engine = SttEngineFactory::createForModelPath(path);
    QVERIFY(engine != nullptr);
    QCOMPARE(engine->engineType(), SttEngineType::CTranslate2);
    QVERIFY(!engine->isLoaded());
#else
    expectLogMessage("VoiceCommand.SttEngineFactory", QtWarningMsg,
                     QRegularExpression(QStringLiteral("CTranslate2 requires building with QGC_ENABLE_STT_CT2=ON")));
    auto engine = SttEngineFactory::createForModelPath(path);
    verifyExpectedLogMessage();
    QVERIFY(engine == nullptr);
#endif

    QVERIFY(writeFile(QStringLiteral("config.json"), {}));
    QVERIFY(!SttModelResolver::inspectModelFileOrDir(path, desc));
    QVERIFY(writeFile(QStringLiteral("config.json"), "{}"));
    QVERIFY(writeFile(QStringLiteral("model.bin"), {}));
    QVERIFY(!SttModelResolver::inspectModelFileOrDir(path, desc));
    QVERIFY(SttModelResolver::discoverModels(QString(), root.path(), true).isEmpty());
}

void SttEngineTest::_testAutomaticModelSelection()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    SttModelManager manager;
    manager.setSearchOverride(root.path(), true);

    const auto writeModelFile = [](const QString& path) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write("data") == 4;
    };
    const QDir ct2(root.filePath(QStringLiteral("faster-whisper-small")));
    QVERIFY(QDir().mkpath(ct2.path()));
    QVERIFY(writeModelFile(ct2.filePath(QStringLiteral("model.bin"))));
    QVERIFY(writeModelFile(ct2.filePath(QStringLiteral("config.json"))));
    QVERIFY(writeModelFile(ct2.filePath(QStringLiteral("tokenizer.json"))));
    const QString ggml = root.filePath(QStringLiteral("ggml-base.bin"));
    QVERIFY(writeModelFile(ggml));

    manager.refreshModels();
    QCOMPARE(manager.availableModels().size(), 2);
    QVERIFY(manager.availableModels().first().startsWith(ct2.dirName()));
#if defined(QGC_ENABLE_STT_CT2) && QGC_ENABLE_STT_CT2
    const QString expected = ct2.absolutePath();
#else
    const QString expected = ggml;
#endif
    QCOMPARE(manager.currentResolvedConfig(1, false).modelPath, expected);
    QCOMPARE(SttModelResolver::resolveConfig(1, QString(), false, QString(), root.path(), true).modelPath, expected);
    manager.setSelectedModel(QStringLiteral("missing-model"));
    QCOMPARE(manager.selectedModel(), QFileInfo(expected).fileName());
    QVERIFY(manager.isModelAvailable());

    // An explicit choice stays visible even if its backend is disabled.
    manager.setSelectedModelIndex(0);
    QCOMPARE(manager.selectedModel(), ct2.dirName());
    QCOMPARE(manager.currentResolvedConfig(1, false).modelPath, ct2.absolutePath());
    manager.setSelectedModelIndex(1);
    QCOMPARE(manager.currentResolvedConfig(1, false).modelPath, ggml);

    // Removing the selected file must not turn a disabled backend into the default.
    QVERIFY(QFile::remove(ggml));
    manager.refreshModels();
    QCOMPARE(manager.availableModels().size(), 1);
#if defined(QGC_ENABLE_STT_CT2) && QGC_ENABLE_STT_CT2
    QCOMPARE(manager.selectedModel(), ct2.dirName());
    QVERIFY(manager.isModelAvailable());
#else
    QCOMPARE(manager.selectedModelIndex(), -1);
    QVERIFY(manager.selectedModel().isEmpty());
    QVERIFY(!manager.isModelAvailable());
    QVERIFY(manager.currentResolvedConfig(1, false).modelPath.isEmpty());
    QVERIFY(writeModelFile(ggml));
    manager.refreshModels();
    QCOMPARE(manager.currentResolvedConfig(1, false).modelPath, ggml);
#endif
}

void SttEngineTest::_testDynamicModelDiscovery()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir dir(tempRoot.path());

    // 1. Empty directory must discover 0 models (no hardcoded models!)
    QList<SttModelDescriptor> models = SttModelResolver::discoverModels(QString(), dir.absolutePath(), true);
    QVERIFY(models.isEmpty());

    // 2. Discover GGML, ONNX, Vosk and CTranslate2 models in the same directory.
    auto writeNonEmptyFile = [](const QString& path) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) {
            return false;
        }
        f.write("MODEL_DATA");
        f.close();
        return true;
    };

    QVERIFY(writeNonEmptyFile(dir.filePath(QStringLiteral("ggml-tiny.en.bin"))));
    QVERIFY(writeNonEmptyFile(dir.filePath(QStringLiteral("ggml-base.bin"))));
    QVERIFY(writeNonEmptyFile(dir.filePath(QStringLiteral("sherpa-zipformer.onnx"))));
    QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("vosk-model-small-en-us-0.15/am"))));
    QVERIFY(writeNonEmptyFile(dir.filePath(QStringLiteral("vosk-model-small-en-us-0.15/am/final.mdl"))));

    const QDir ct2Dir(dir.filePath(QStringLiteral("faster-whisper-base")));
    QVERIFY(QDir().mkpath(ct2Dir.path()));
    QVERIFY(writeNonEmptyFile(ct2Dir.filePath(QStringLiteral("model.bin"))));
    QVERIFY(writeNonEmptyFile(ct2Dir.filePath(QStringLiteral("config.json"))));
    QVERIFY(writeNonEmptyFile(ct2Dir.filePath(QStringLiteral("tokenizer.json"))));

    // Ignore an empty .bin file and an unrelated .txt file.
    QFile emptyBin(dir.filePath(QStringLiteral("empty-broken.bin")));
    QVERIFY(emptyBin.open(QIODevice::WriteOnly));
    emptyBin.close();
    QVERIFY(writeNonEmptyFile(dir.filePath(QStringLiteral("readme.txt"))));

    models = SttModelResolver::discoverModels(QString(), dir.absolutePath(), true);
    QCOMPARE(models.size(), 5);
    SttModelDescriptor resolved;
    QVERIFY(SttModelResolver::resolveModel(ct2Dir.dirName(), QStringLiteral("en"), resolved, QString(),
                                           dir.absolutePath(), true));
    QCOMPARE(resolved.absoluteFilePath, ct2Dir.absolutePath());
    QCOMPARE(resolved.engineType, SttEngineType::CTranslate2);

    SttModelDescriptor tinyEn;
    QVERIFY(SttModelResolver::inspectModelFileOrDir(dir.filePath(QStringLiteral("ggml-tiny.en.bin")), tinyEn));
    QCOMPARE(tinyEn.id, QStringLiteral("ggml-tiny.en.bin"));
    QCOMPARE(tinyEn.engineType, SttEngineType::Whisper);
    QVERIFY(tinyEn.supportedLanguages.contains(QStringLiteral("en")));
    QVERIFY(!tinyEn.supportedLanguages.contains(QStringLiteral("tr")));

    SttModelDescriptor baseMulti;
    QVERIFY(SttModelResolver::inspectModelFileOrDir(dir.filePath(QStringLiteral("ggml-base.bin")), baseMulti));
    QCOMPARE(baseMulti.id, QStringLiteral("ggml-base.bin"));
    QCOMPARE(baseMulti.engineType, SttEngineType::Whisper);
    QVERIFY(baseMulti.supportedLanguages.contains(QStringLiteral("en")));
    QVERIFY(baseMulti.supportedLanguages.contains(QStringLiteral("tr")));

    QCOMPARE(SttModelResolver::languageCodeFromSettingIndex(0), QStringLiteral("en"));
    QCOMPARE(SttModelResolver::languageCodeFromSettingIndex(1), QStringLiteral("tr"));
}

void SttEngineTest::_testModelResolverFiveStageCascade()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());

    const QDir rootDir(tempRoot.path());

    // Create simulated directories for Stage 1 (env), Stage 2 (appDir/models/stt),
    // and Stage 3 (parent source tree models/stt via upward traversal from fake build/Debug/ bin dir).
    const QString envSttDir = rootDir.filePath(QStringLiteral("env_models"));
    const QString releaseAppDir = rootDir.filePath(QStringLiteral("release_bundle"));
    const QString releaseSttDir = QDir(releaseAppDir).filePath(QStringLiteral("models/stt"));
    const QString debugSourceRoot = rootDir.filePath(QStringLiteral("workspace_root"));
    const QString debugSourceSttDir = QDir(debugSourceRoot).filePath(QStringLiteral("models/stt"));
    const QString debugBinaryDir = QDir(debugSourceRoot).filePath(QStringLiteral("build/Desktop_Debug/Debug"));

    QVERIFY(QDir().mkpath(envSttDir));
    QVERIFY(QDir().mkpath(releaseSttDir));
    QVERIFY(QDir().mkpath(debugSourceSttDir));
    QVERIFY(QDir().mkpath(debugBinaryDir));

    auto touchFile = [](const QString& path) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) {
            return false;
        }
        f.write("GGML");
        f.close();
        return true;
    };

    const QString debugModelFile = QDir(debugSourceSttDir).filePath(QStringLiteral("ggml-base.en.bin"));
    const QString releaseModelFile = QDir(releaseSttDir).filePath(QStringLiteral("ggml-base.en.bin"));
    const QString envModelFile = QDir(envSttDir).filePath(QStringLiteral("ggml-base.en.bin"));

    SttModelDescriptor desc;

    // 1. Only Stage 3 (upward traversal from Debug binary dir to workspace_root/models/stt) exists
    QVERIFY(touchFile(debugModelFile));
    QVERIFY(SttModelResolver::resolveModel(QStringLiteral("ggml-base.en.bin"), QStringLiteral("en"), desc,
                                           debugBinaryDir, QString(), true));
    QCOMPARE(desc.absoluteFilePath, QFileInfo(debugModelFile).absoluteFilePath());

    // 2. Stage 2 (executable-relative models/stt) takes priority over Stage 3
    QVERIFY(touchFile(releaseModelFile));
    QVERIFY(SttModelResolver::resolveModel(QStringLiteral("ggml-base.en.bin"), QStringLiteral("en"), desc,
                                           releaseAppDir, QString(), true));
    QCOMPARE(desc.absoluteFilePath, QFileInfo(releaseModelFile).absoluteFilePath());

    // 3. Stage 1 (QGC_STT_MODEL_DIR env override) takes priority over Stage 2 and Stage 3
    QVERIFY(touchFile(envModelFile));
    QVERIFY(SttModelResolver::resolveModel(QStringLiteral("ggml-base.en.bin"), QStringLiteral("en"), desc,
                                           releaseAppDir, envSttDir, true));
    QCOMPARE(desc.absoluteFilePath, QFileInfo(envModelFile).absoluteFilePath());
}

void SttEngineTest::_testResolveConfigTurkishUpgrade()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());

    const QDir envDir(tempRoot.path());
    const QString enOnlyFile = envDir.filePath(QStringLiteral("ggml-base.en.bin"));
    const QString multiFile = envDir.filePath(QStringLiteral("ggml-base.bin"));
    const QString customUniversal = envDir.filePath(QStringLiteral("whisper-large-v3-turbo.bin"));

    auto writeDummy = [](const QString& path) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) {
            return false;
        }
        f.write("GGML");
        f.close();
        return true;
    };

    QVERIFY(writeDummy(enOnlyFile));
    QVERIFY(writeDummy(multiFile));
    QVERIFY(writeDummy(customUniversal));

    // 1. When no model is explicitly requested (empty), Turkish language selection
    // falls back to the first discovered model supporting Turkish ("ggml-base.bin").
    const SttConfig cfgFallback = SttModelResolver::resolveConfig(1 /* Turkish */, QString(), true /* useGpu */,
                                                                  QString(), envDir.absolutePath(), true);
    QCOMPARE(cfgFallback.language, QStringLiteral("tr"));
    QCOMPARE(cfgFallback.useGpu, true);
    QCOMPARE(cfgFallback.modelPath, QFileInfo(multiFile).absoluteFilePath());

    // 2. When the user explicitly selects a model by name/ID, that selection MUST be honored
    // even if language is Turkish and the model does not have explicit 'tr' in its name.
    const SttConfig cfgExplicitUniversal = SttModelResolver::resolveConfig(
        1 /* Turkish */, QStringLiteral("whisper-large-v3-turbo.bin"), false, QString(), envDir.absolutePath(), true);
    QCOMPARE(cfgExplicitUniversal.modelPath, QFileInfo(customUniversal).absoluteFilePath());

    // 3. Explicitly selecting an English-only model with Turkish language is still honored.
    const SttConfig cfgExplicitEn = SttModelResolver::resolveConfig(1 /* Turkish */, QStringLiteral("ggml-base.en.bin"),
                                                                    false, QString(), envDir.absolutePath(), true);
    QCOMPARE(cfgExplicitEn.modelPath, QFileInfo(enOnlyFile).absoluteFilePath());

    // 4. When a non-existent model name is requested with Turkish language,
    // it falls back to a model supporting Turkish rather than blindly taking the first model.
    const SttConfig cfgMissingFallback = SttModelResolver::resolveConfig(
        1 /* Turkish */, QStringLiteral("nonexistent-model.bin"), false, QString(), envDir.absolutePath(), true);
    QCOMPARE(cfgMissingFallback.modelPath, QFileInfo(multiFile).absoluteFilePath());
}

void SttEngineTest::_testInspectModelFileOrDirBoundary()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir dir(tempRoot.path());

    auto writeDummy = [](const QString& path, const QByteArray& data = "DATA") {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) {
            return false;
        }
        f.write(data);
        f.close();
        return true;
    };

    SttModelDescriptor desc;

    // 1. Non-existent path returns false
    QVERIFY(!SttModelResolver::inspectModelFileOrDir(dir.filePath(QStringLiteral("nonexistent.bin")), desc));

    // 2. Empty 0-byte file returns false
    const QString emptyFile = dir.filePath(QStringLiteral("empty.bin"));
    QVERIFY(writeDummy(emptyFile, QByteArray()));
    QVERIFY(!SttModelResolver::inspectModelFileOrDir(emptyFile, desc));

    // 3. Uppercase file extensions (.BIN, .GGUF, .ONNX) must be accepted
    const QString upperBin = dir.filePath(QStringLiteral("MODEL_UPPER.BIN"));
    QVERIFY(writeDummy(upperBin));
    QVERIFY(SttModelResolver::inspectModelFileOrDir(upperBin, desc));
    QCOMPARE(desc.id, QStringLiteral("MODEL_UPPER.BIN"));
    QCOMPARE(desc.engineType, SttEngineType::Whisper);

    const QString upperGguf = dir.filePath(QStringLiteral("WHISPER_TINY.GGUF"));
    QVERIFY(writeDummy(upperGguf));
    QVERIFY(SttModelResolver::inspectModelFileOrDir(upperGguf, desc));
    QCOMPARE(desc.engineType, SttEngineType::Whisper);

    const QString upperOnnx = dir.filePath(QStringLiteral("ENCODER.ONNX"));
    QVERIFY(writeDummy(upperOnnx));
    QVERIFY(SttModelResolver::inspectModelFileOrDir(upperOnnx, desc));
    QCOMPARE(desc.engineType, SttEngineType::Onnx);

    // 4. Unsupported extensions return false
    const QString textFile = dir.filePath(QStringLiteral("model.txt"));
    QVERIFY(writeDummy(textFile));
    QVERIFY(!SttModelResolver::inspectModelFileOrDir(textFile, desc));

    // 5. Vosk directory with am/final.mdl
    const QString voskDir1 = dir.filePath(QStringLiteral("vosk-model-en"));
    QVERIFY(QDir().mkpath(QDir(voskDir1).filePath(QStringLiteral("am"))));
    QVERIFY(writeDummy(QDir(voskDir1).filePath(QStringLiteral("am/final.mdl"))));
    QVERIFY(SttModelResolver::inspectModelFileOrDir(voskDir1, desc));
    QCOMPARE(desc.engineType, SttEngineType::Vosk);

    const QString voskDir2 = dir.filePath(QStringLiteral("vosk-model-turkish"));
    QVERIFY(QDir().mkpath(voskDir2));
    QVERIFY(SttModelResolver::inspectModelFileOrDir(voskDir2, desc));
    QCOMPARE(desc.engineType, SttEngineType::Vosk);
    QVERIFY(desc.supportedLanguages.contains(QStringLiteral("tr")));

    // 6. ONNX bundle directory with tokens.txt
    const QString onnxBundleDir = dir.filePath(QStringLiteral("sherpa_bundle"));
    QVERIFY(QDir().mkpath(onnxBundleDir));
    QVERIFY(writeDummy(QDir(onnxBundleDir).filePath(QStringLiteral("tokens.txt"))));
    QVERIFY(SttModelResolver::inspectModelFileOrDir(onnxBundleDir, desc));
    QCOMPARE(desc.engineType, SttEngineType::Onnx);

    // 7. Empty arbitrary directory returns false
    const QString emptyDir = dir.filePath(QStringLiteral("random_dir"));
    QVERIFY(QDir().mkpath(emptyDir));
    QVERIFY(!SttModelResolver::inspectModelFileOrDir(emptyDir, desc));
}

void SttEngineTest::_testDiscoverModelsPrecedenceAndShadowing()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir root(tempRoot.path());

    const QString stage1EnvDir = root.filePath(QStringLiteral("stage1_env"));
    // Keep the fake app directory deep enough that the resolver's parent walk
    // cannot reach the real source-tree models/stt directory.
    const QString stage2AppDir = root.filePath(QStringLiteral("nested/build/debug/stage2_app"));
    const QString stage2ModelsDir = QDir(stage2AppDir).filePath(QStringLiteral("models/stt"));

    QVERIFY(QDir().mkpath(stage1EnvDir));
    QVERIFY(QDir().mkpath(stage2ModelsDir));

    auto writeDummy = [](const QString& path, const QByteArray& data) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) {
            return false;
        }
        f.write(data);
        f.close();
        return true;
    };

    // Create a duplicate model name in both Stage 1 (env) and Stage 2 (app):
    // Stage 1 has priority and must shadow Stage 2.
    const QString envDupe = QDir(stage1EnvDir).filePath(QStringLiteral("shadow-model.bin"));
    const QString appDupe = QDir(stage2ModelsDir).filePath(QStringLiteral("shadow-model.bin"));
    const QString appUnique = QDir(stage2ModelsDir).filePath(QStringLiteral("app-unique.bin"));

    QVERIFY(writeDummy(envDupe, "ENV_VERSION"));
    QVERIFY(writeDummy(appDupe, "APP_VERSION"));
    QVERIFY(writeDummy(appUnique, "APP_UNIQUE"));

    // Discover with env override and app dir override
    const QList<SttModelDescriptor> discovered =
        SttModelResolver::discoverModels(stage2AppDir, stage1EnvDir, true /* isolate */);

    // Should discover 2 models total: "shadow-model.bin" (from env) and "app-unique.bin" (from app)
    QCOMPARE(discovered.size(), 2);
    QCOMPARE(discovered[0].id, QStringLiteral("shadow-model.bin"));
    QCOMPARE(discovered[0].absoluteFilePath, QFileInfo(envDupe).absoluteFilePath());
    QCOMPARE(discovered[1].id, QStringLiteral("app-unique.bin"));
}

void SttEngineTest::_testSttModelManager()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir root(tempRoot.path());

    const QString modelDir = root.filePath(QStringLiteral("stt_models"));
    QVERIFY(QDir().mkpath(modelDir));

    SttModelManager manager;
    manager.setSearchOverride(modelDir, true);

    QCOMPARE(manager.isModelAvailable(), false);
    QCOMPARE(manager.availableModels().size(), 0);
    QCOMPARE(manager.selectedModelIndex(), -1);

    auto writeDummy = [](const QString& path) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) {
            return false;
        }
        f.write("GGML");
        f.close();
        return true;
    };

    const QString modelA = QDir(modelDir).filePath(QStringLiteral("model-a.bin"));
    const QString modelB = QDir(modelDir).filePath(QStringLiteral("model-b.bin"));
    QVERIFY(writeDummy(modelA));
    QVERIFY(writeDummy(modelB));

    QSignalSpy availableSpy(&manager, &SttModelManager::isModelAvailableChanged);
    QSignalSpy modelsSpy(&manager, &SttModelManager::availableModelsChanged);

    manager.refreshModels();

    QCOMPARE(manager.isModelAvailable(), true);
    QCOMPARE(manager.availableModels().size(), 2);
    QCOMPARE(availableSpy.count(), 1);
    QCOMPARE(modelsSpy.count(), 1);

    // Default selected model should be the first discovered model
    QCOMPARE(manager.selectedModelIndex(), 0);
    QCOMPARE(manager.selectedModel(), QStringLiteral("model-a.bin"));

    // Changing selection by index
    manager.setSelectedModelIndex(1);
    QCOMPARE(manager.selectedModelIndex(), 1);
    QCOMPARE(manager.selectedModel(), QStringLiteral("model-b.bin"));

    // Invalid index should be ignored safely
    manager.setSelectedModelIndex(99);
    QCOMPARE(manager.selectedModelIndex(), 1);
    manager.setSelectedModelIndex(-1);
    QCOMPARE(manager.selectedModelIndex(), 1);

    // Changing selection by ID
    manager.setSelectedModel(QStringLiteral("model-a.bin"));
    QCOMPARE(manager.selectedModelIndex(), 0);
    QCOMPARE(manager.selectedModel(), QStringLiteral("model-a.bin"));

    // Resolving config through manager
    const SttConfig cfg = manager.currentResolvedConfig(0 /* English */, false /* useGpu */);
    QCOMPARE(cfg.modelPath, QFileInfo(modelA).absoluteFilePath());

    // Removing models and refreshing must reset selectedModel to empty and index to -1
    QVERIFY(QFile::remove(modelA));
    QVERIFY(QFile::remove(modelB));

    QSignalSpy modelChangedSpy(&manager, &SttModelManager::selectedModelChanged);
    manager.refreshModels();

    QCOMPARE(manager.isModelAvailable(), false);
    QCOMPARE(manager.availableModels().size(), 0);
    QCOMPARE(manager.selectedModelIndex(), -1);
    QVERIFY(manager.selectedModel().isEmpty());
    QCOMPARE(modelChangedSpy.count(), 1);
}

void SttEngineTest::_testPcm16ToFloatConversion()
{
    std::vector<float> samples;
    QString errorMsg;

    // 1. Empty buffer must fail
    QCOMPARE(WhisperEngine::convertPcm16ToFloat(QByteArray(), samples, &errorMsg), false);
    QVERIFY(!errorMsg.isEmpty());

    // 2. Odd-byte misaligned buffer must fail
    errorMsg.clear();
    QCOMPARE(WhisperEngine::convertPcm16ToFloat(QByteArray(3, '\0'), samples, &errorMsg), false);
    QVERIFY(!errorMsg.isEmpty());

    // 3. Valid 16-bit PCM samples: 0, +16384 (~0.5f), -32768 (-1.0f), +32767 (~1.0f)
    const int16_t rawValues[4] = {0, 16384, -32768, 32767};
    const QByteArray validPcm(reinterpret_cast<const char*>(rawValues), sizeof(rawValues));

    errorMsg.clear();
    QVERIFY(WhisperEngine::convertPcm16ToFloat(validPcm, samples, &errorMsg));
    QCOMPARE(samples.size(), size_t(4));
    QVERIFY(std::fabs(samples[0] - 0.0f) < 1e-6f);
    QVERIFY(std::fabs(samples[1] - 0.5f) < 1e-6f);
    QVERIFY(std::fabs(samples[2] - (-1.0f)) < 1e-6f);
    QVERIFY(samples[3] > 0.999f && samples[3] <= 1.0f);
}

void SttEngineTest::_testWhisperEngineLifecycleAndErrorHandling()
{
    ignoreLogMessage(
        "VoiceCommand.WhisperEngine", QtWarningMsg,
        QRegularExpression(QStringLiteral("WhisperEngine is not initialized|Cannot initialize WhisperEngine")));

    WhisperEngine engine;
    QCOMPARE(engine.isLoaded(), false);

    // Transcribing before initialization must fail gracefully
    const QByteArray dummyPcm(32000, '\0');  // 1 second of 16 kHz Mono Int16 silence
    const SttResult uninitResult = engine.transcribe(dummyPcm);
    QCOMPARE(uninitResult.success, false);
    QVERIFY(!uninitResult.errorMessage.isEmpty());

    // Initializing with empty model path must fail gracefully
    SttConfig emptyConfig;
    QCOMPARE(engine.initialize(emptyConfig), false);
    QCOMPARE(engine.isLoaded(), false);

    // Initializing with non-existent model file must fail gracefully
    SttConfig missingConfig;
    missingConfig.modelPath = QStringLiteral("/nonexistent/path/ggml-missing-model.bin");
    QCOMPARE(engine.initialize(missingConfig), false);
    QCOMPARE(engine.isLoaded(), false);

    // Calling unload() when not loaded must be a safe no-op
    engine.unload();
    QCOMPARE(engine.isLoaded(), false);
}

void SttEngineTest::_testWhisperNoSpeechFiltering_data()
{
    QTest::addColumn<float>("noSpeechProbability");
    QTest::addColumn<bool>("accepted");

    QTest::newRow("speech") << 0.1f << true;
    QTest::newRow("below-threshold") << 0.59f << true;
    QTest::newRow("at-threshold") << 0.6f << true;
    QTest::newRow("above-threshold") << 0.61f << false;
    QTest::newRow("certain-silence") << 1.0f << false;
    QTest::newRow("invalid-probability") << std::numeric_limits<float>::quiet_NaN() << false;
    QTest::newRow("infinite-probability") << std::numeric_limits<float>::infinity() << false;
}

void SttEngineTest::_testWhisperNoSpeechFiltering()
{
    QFETCH(float, noSpeechProbability);
    QFETCH(bool, accepted);

    const SttResult result =
        WhisperEngine::resultFromSegments({{QStringLiteral("Arm the drone"), noSpeechProbability, 0.9, 1}});
    QCOMPARE(result.success, accepted);
    QCOMPARE(result.text, accepted ? QStringLiteral("Arm the drone") : QString());
    QCOMPARE(result.confidence, accepted ? 0.9f : 0.0f);
    QCOMPARE(result.errorMessage.isEmpty(), accepted);
}

void SttEngineTest::_testWhisperHallucinationFiltering_data()
{
    QTest::addColumn<QString>("language");
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("accepted");

    QTest::newRow("thanks") << QStringLiteral("en") << QStringLiteral(" Thanks for watching! ") << false;
    QTest::newRow("thank-you") << QStringLiteral("en") << QStringLiteral("THANK YOU FOR WATCHING.") << false;
    QTest::newRow("like-subscribe") << QStringLiteral("en") << QStringLiteral("Like and subscribe!") << false;
    QTest::newRow("subtitles") << QStringLiteral("en") << QStringLiteral("Subtitles by the Amara.org community.")
                               << false;
    QTest::newRow("caption-credit") << QStringLiteral("en")
                                    << QStringLiteral("Captioned by Cotter Captioning Services.") << false;
    QTest::newRow("turkish-outro") << QStringLiteral("tr") << QStringLiteral("Bir sonraki videoda görüşürüz!") << false;
    QTest::newRow("turkish-case") << QStringLiteral(" TR ")
                                  << QStringLiteral("ABONE OLMAYI VE VİDEOYU BEĞENMEYİ UNUTMAYIN!") << false;
    QTest::newRow("turkish-caption") << QStringLiteral("tr") << QStringLiteral("Çeviri ve altyazı M K.") << false;
    QTest::newRow("combining-mark") << QStringLiteral("en") << QStringLiteral("Thanks\u034F for watching!") << false;
    QTest::newRow("punctuation-only") << QStringLiteral("en") << QStringLiteral("...?!") << false;
    QTest::newRow("mark-only") << QStringLiteral("auto") << QStringLiteral("\u034F") << false;
    QTest::newRow("ordinary-english-you") << QStringLiteral("en") << QStringLiteral("you") << true;
    QTest::newRow("ordinary-english-the") << QStringLiteral("en") << QStringLiteral("the") << true;
    QTest::newRow("ordinary-english-bye") << QStringLiteral("en") << QStringLiteral("bye") << true;
    QTest::newRow("ordinary-turkish-abone-ol") << QStringLiteral("tr") << QStringLiteral("Abone ol.") << true;
    QTest::newRow("ordinary-turkish-afiyet-olsun") << QStringLiteral("tr") << QStringLiteral("Afiyet olsun!") << true;
    QTest::newRow("old-heuristic-not-in-dataset")
        << QStringLiteral("en") << QStringLiteral("Please subscribe.") << true;
    QTest::newRow("real-command") << QStringLiteral("en") << QStringLiteral("Arm, then return to launch") << true;
    QTest::newRow("out-of-domain") << QStringLiteral("en") << QStringLiteral("Thanks for helping me today") << true;
    QTest::newRow("phrase-inside-command")
        << QStringLiteral("en") << QStringLiteral("Arm, then say thanks for watching") << true;
    QTest::newRow("turkish-phrase-inside-command")
        << QStringLiteral("tr") << QStringLiteral("İnişe geç, sonra bir sonraki videoda görüşürüz") << true;
    QTest::newRow("english-in-turkish-mode") << QStringLiteral("tr") << QStringLiteral("Thanks for watching!") << true;
    QTest::newRow("turkish-in-english-mode")
        << QStringLiteral("en") << QStringLiteral("Bir sonraki videoda görüşürüz!") << true;
    QTest::newRow("unsupported-language") << QStringLiteral("auto") << QStringLiteral("Thanks for watching!") << true;
}

void SttEngineTest::_testWhisperHallucinationFiltering()
{
    QFETCH(QString, language);
    QFETCH(QString, text);
    QFETCH(bool, accepted);

    const SttResult result = WhisperEngine::resultFromSegments({{text, 0.1f, 0.8, 1}}, language);
    QCOMPARE(result.success, accepted);
    QCOMPARE(result.text, accepted ? text.trimmed() : QString());
}

void SttEngineTest::_testWhisperHallucinationDataset()
{
    QCOMPARE(WhisperHallucinations::english.size(), size_t(11));
    QCOMPARE(WhisperHallucinations::turkish.size(), size_t(6));

    const auto hasPhrase = [](const auto& entries, const QString& text, int count) {
        return std::any_of(entries.begin(), entries.end(), [&](const auto& phrase) {
            return QString::fromUtf8(reinterpret_cast<const char*>(phrase.text)) == text && phrase.count == count;
        });
    };

    QVERIFY(hasPhrase(WhisperHallucinations::english, QStringLiteral("thanks for watching"), 3));
    QVERIFY(hasPhrase(WhisperHallucinations::turkish, QStringLiteral("bir sonraki videoda görüşürüz"), 1));
    QVERIFY(!hasPhrase(WhisperHallucinations::english, QStringLiteral("you"), 3));
    QVERIFY(!hasPhrase(WhisperHallucinations::turkish, QStringLiteral("abone ol"), 2));
}

void SttEngineTest::_testWhisperSegmentConfidenceAndJoin()
{
    const SttResult result =
        WhisperEngine::resultFromSegments({{QStringLiteral("  "), 0.1f, 0.2, 1},
                                           {QStringLiteral("  Arm "), 0.1f, 1.2, 2},
                                           {QStringLiteral(" Thanks for watching!"), 0.1f, 0.99, 1},
                                           {QStringLiteral("Land"), 0.9f, 0.99, 1},
                                           {QStringLiteral(" ... "), 0.1f, 0.9, 1},
                                           {QStringLiteral(" and return to launch  "), 0.1f, 1.8, 2}});
    QVERIFY(result.success);
    QCOMPARE(result.text, QStringLiteral("Arm and return to launch"));
    QCOMPARE(result.confidence, 0.75f);

    const SttResult rejected = WhisperEngine::resultFromSegments(
        {{QStringLiteral("Thanks for watching."), 0.1f, 0.9, 1}, {QStringLiteral("Land"), 0.9f, 0.9, 1}});
    QVERIFY(!rejected.success);
    QVERIFY(rejected.text.isEmpty());
    QCOMPARE(rejected.confidence, 0.0f);
    QVERIFY(!rejected.errorMessage.isEmpty());

    const SttResult turkish = WhisperEngine::resultFromSegments(
        {{QStringLiteral("Bir sonraki videoda görüşürüz!"), 0.1f, 0.9, 1}, {QStringLiteral("İnişe geç"), 0.1f, 1.6, 2}},
        QStringLiteral("tr"));
    QCOMPARE(turkish.text, QStringLiteral("İnişe geç"));
    QCOMPARE(turkish.confidence, 0.8f);
}

void SttEngineTest::_testWhisperTranscriptionIfModelAvailable()
{
    const QString envModelDir = qEnvironmentVariable("QGC_STT_MODEL_DIR");
    QStringList candidatePaths;
    if (!envModelDir.isEmpty()) {
        candidatePaths << QDir(envModelDir).filePath(QStringLiteral("ggml-small.bin"))
                       << QDir(envModelDir).filePath(QStringLiteral("ggml-tiny.en.bin"))
                       << QDir(envModelDir).filePath(QStringLiteral("ggml-base.en.bin"));
    }

    QString foundModelPath;
    for (const QString& path : candidatePaths) {
        if (QFileInfo::exists(path)) {
            foundModelPath = path;
            break;
        }
    }

    if (foundModelPath.isEmpty()) {
        // No local model binary configured in environment; lifecycle tests already covered engine contract.
        return;
    }

    WhisperEngine engine;
    SttConfig cfg;
    cfg.modelPath = foundModelPath;
    cfg.language = QStringLiteral("en");
    cfg.useGpu = false;

    QVERIFY(engine.initialize(cfg));
    QVERIFY(engine.isLoaded());

    // Verify context reuse and unconditional config update (e.g. thread count / language)
    SttConfig updatedCfg = cfg;
    updatedCfg.language = QStringLiteral("tr");
    updatedCfg.threadCount = 4;
    QVERIFY(engine.initialize(updatedCfg));
    QVERIFY(engine.isLoaded());
    QCOMPARE(engine.config().language, QStringLiteral("tr"));
    QCOMPARE(engine.config().threadCount, 4);

    // 1 second of 16kHz Int16 silence
    const QByteArray silencePcm(32000, '\0');
    const SttResult res = engine.transcribe(silencePcm);
    QVERIFY(!res.success);
    QVERIFY(res.text.isEmpty());
    QVERIFY(res.errorMessage.contains(QStringLiteral("digital silence")));

    engine.unload();
    QCOMPARE(engine.isLoaded(), false);
}

UT_REGISTER_TEST(SttEngineTest, TestLabel::Unit, TestLabel::Utilities)
