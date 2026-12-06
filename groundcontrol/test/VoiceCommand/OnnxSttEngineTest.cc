#include "OnnxSttEngineTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <vector>

#include "STT/OnnxSttEngine.h"
#include "STT/SttEngineFactory.h"
#include "STT/SttModelResolver.h"
#include "VoiceCommandWorker.h"

namespace {

bool writeDummyFile(const QString& path, const QByteArray& content = QByteArrayLiteral("DUMMY"))
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    const qint64 written = file.write(content);
    file.close();
    return written == content.size();
}

}  // namespace

void OnnxSttEngineTest::_testFactoryCreation()
{
    auto byType = SttEngineFactory::create(SttEngineType::Onnx);
    QVERIFY(byType != nullptr);
    QCOMPARE(byType->engineType(), SttEngineType::Onnx);
    QCOMPARE(byType->backendName(), QStringLiteral("sherpa-onnx"));
    QCOMPARE(byType->isLoaded(), false);

    auto byOnnxFile = SttEngineFactory::createForModelPath(QStringLiteral("/models/stt/sensevoice.onnx"));
    QVERIFY(byOnnxFile != nullptr);
    QCOMPARE(byOnnxFile->engineType(), SttEngineType::Onnx);

    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir dir(tempRoot.path());

    const QString tokensBundle = dir.filePath(QStringLiteral("tokens-bundle"));
    QVERIFY(QDir().mkpath(tokensBundle));
    QVERIFY(writeDummyFile(tokensBundle + QStringLiteral("/tokens.txt"), QByteArrayLiteral("a 0\n")));
    QCOMPARE(SttEngineFactory::inferEngineTypeFromPath(tokensBundle), SttEngineType::Onnx);

    const QString manifestBundle = dir.filePath(QStringLiteral("manifest-bundle"));
    QVERIFY(QDir().mkpath(manifestBundle));
    QVERIFY(writeDummyFile(manifestBundle + QStringLiteral("/manifest.json"), QByteArrayLiteral("{}")));
    QCOMPARE(SttEngineFactory::inferEngineTypeFromPath(manifestBundle), SttEngineType::Onnx);
}

void OnnxSttEngineTest::_testManifestResolution()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir root(tempRoot.path());

    // 1. Whisper manifest
    {
        const QString bundlePath = root.filePath(QStringLiteral("whisper-bundle"));
        QVERIFY(QDir().mkpath(bundlePath));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/tokens.txt")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/encoder.int8.onnx")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/decoder.int8.onnx")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/manifest.json"),
                               R"({"architecture":"whisper","encoder":"encoder.int8.onnx","decoder":"decoder.int8.onnx","tokens":"tokens.txt","language":"tr"})"));

        OnnxSttModelSpec spec;
        QString err;
        QVERIFY2(OnnxSttEngine::resolveModelSpec(bundlePath, spec, &err), qPrintable(err));
        QCOMPARE(spec.architecture, OnnxSttArchitecture::Whisper);
        QCOMPARE(spec.defaultLanguage, QStringLiteral("tr"));
        QVERIFY(spec.encoderPath.endsWith(QStringLiteral("encoder.int8.onnx")));
        QVERIFY(spec.decoderPath.endsWith(QStringLiteral("decoder.int8.onnx")));
    }

    // 2. SenseVoice manifest
    {
        const QString bundlePath = root.filePath(QStringLiteral("sensevoice-bundle"));
        QVERIFY(QDir().mkpath(bundlePath));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/tokens.txt")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/model.int8.onnx")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/manifest.json"),
                               R"({"architecture":"sense_voice","model":"model.int8.onnx","tokens":"tokens.txt","use_itn":true})"));

        OnnxSttModelSpec spec;
        QVERIFY(OnnxSttEngine::resolveModelSpec(bundlePath, spec));
        QCOMPARE(spec.architecture, OnnxSttArchitecture::SenseVoice);
        QCOMPARE(spec.useItn, true);
        QVERIFY(spec.modelPath.endsWith(QStringLiteral("model.int8.onnx")));
    }

    // 3. Moonshine manifest
    {
        const QString bundlePath = root.filePath(QStringLiteral("moonshine-bundle"));
        QVERIFY(QDir().mkpath(bundlePath));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/tokens.txt")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/preprocess.onnx")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/encode.int8.onnx")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/uncached_decode.int8.onnx")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/cached_decode.int8.onnx")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/manifest.json"),
                               R"({"architecture":"moonshine","preprocessor":"preprocess.onnx","encoder":"encode.int8.onnx","uncached_decoder":"uncached_decode.int8.onnx","cached_decoder":"cached_decode.int8.onnx"})"));

        OnnxSttModelSpec spec;
        QVERIFY(OnnxSttEngine::resolveModelSpec(bundlePath, spec));
        QCOMPARE(spec.architecture, OnnxSttArchitecture::Moonshine);
        QVERIFY(spec.preprocessorPath.endsWith(QStringLiteral("preprocess.onnx")));
        QVERIFY(spec.uncachedDecoderPath.endsWith(QStringLiteral("uncached_decode.int8.onnx")));
        QVERIFY(spec.cachedDecoderPath.endsWith(QStringLiteral("cached_decode.int8.onnx")));
    }

    // 4. Parakeet / NeMo Transducer manifest
    {
        const QString bundlePath = root.filePath(QStringLiteral("parakeet-bundle"));
        QVERIFY(QDir().mkpath(bundlePath));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/tokens.txt")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/encoder.int8.onnx")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/decoder.int8.onnx")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/joiner.int8.onnx")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/manifest.json"),
                               R"({"architecture":"nemo_transducer","encoder":"encoder.int8.onnx","decoder":"decoder.int8.onnx","joiner":"joiner.int8.onnx"})"));

        OnnxSttModelSpec spec;
        QVERIFY(OnnxSttEngine::resolveModelSpec(bundlePath, spec));
        QCOMPARE(spec.architecture, OnnxSttArchitecture::NemoTransducer);
        QCOMPARE(spec.modelType, QStringLiteral("nemo_transducer"));
        QVERIFY(spec.joinerPath.endsWith(QStringLiteral("joiner.int8.onnx")));
    }

    // 5. Zipformer CTC manifest
    {
        const QString bundlePath = root.filePath(QStringLiteral("zipformer-ctc-bundle"));
        QVERIFY(QDir().mkpath(bundlePath));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/tokens.txt")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/model.int8.onnx")));
        QVERIFY(writeDummyFile(bundlePath + QStringLiteral("/manifest.json"),
                               R"({"architecture":"zipformer_ctc","model":"model.int8.onnx","decoding_method":"modified_beam_search"})"));

        OnnxSttModelSpec spec;
        QVERIFY(OnnxSttEngine::resolveModelSpec(bundlePath, spec));
        QCOMPARE(spec.architecture, OnnxSttArchitecture::ZipformerCtc);
        QCOMPARE(spec.decodingMethod, QStringLiteral("modified_beam_search"));
    }

    // 6. Invalid JSON and missing model artifact must fail cleanly
    {
        const QString brokenPath = root.filePath(QStringLiteral("broken-manifest"));
        QVERIFY(QDir().mkpath(brokenPath));
        QVERIFY(writeDummyFile(brokenPath + QStringLiteral("/manifest.json"), QByteArrayLiteral("{bad json")));
        OnnxSttModelSpec spec;
        QString err;
        QVERIFY(!OnnxSttEngine::resolveModelSpec(brokenPath, spec, &err));
        QVERIFY(!err.isEmpty());
    }
    {
        const QString missingFilePath = root.filePath(QStringLiteral("missing-artifact"));
        QVERIFY(QDir().mkpath(missingFilePath));
        QVERIFY(writeDummyFile(missingFilePath + QStringLiteral("/tokens.txt")));
        QVERIFY(writeDummyFile(missingFilePath + QStringLiteral("/manifest.json"),
                               R"({"architecture":"sense_voice","model":"does-not-exist.onnx"})"));
        OnnxSttModelSpec spec;
        QString err;
        QVERIFY(!OnnxSttEngine::resolveModelSpec(missingFilePath, spec, &err));
        QVERIFY(err.contains(QStringLiteral("Missing")));
    }
}

void OnnxSttEngineTest::_testAutoDetectionAndModelResolver()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir root(tempRoot.path());

    // Whisper bundle without manifest
    const QString whisperDir = root.filePath(QStringLiteral("sherpa-onnx-whisper-tiny"));
    QVERIFY(QDir().mkpath(whisperDir));
    QVERIFY(writeDummyFile(whisperDir + QStringLiteral("/tokens.txt")));
    QVERIFY(writeDummyFile(whisperDir + QStringLiteral("/tiny-encoder.onnx")));
    QVERIFY(writeDummyFile(whisperDir + QStringLiteral("/tiny-encoder.int8.onnx")));
    QVERIFY(writeDummyFile(whisperDir + QStringLiteral("/tiny-decoder.int8.onnx")));
    OnnxSttModelSpec whisperSpec;
    QVERIFY(OnnxSttEngine::resolveModelSpec(whisperDir, whisperSpec));
    QCOMPARE(whisperSpec.architecture, OnnxSttArchitecture::Whisper);
    QVERIFY(whisperSpec.encoderPath.endsWith(QStringLiteral("tiny-encoder.int8.onnx")));

    // SenseVoice bundle without manifest
    const QString senseDir = root.filePath(QStringLiteral("sherpa-onnx-sense-voice-zh-en-tr"));
    QVERIFY(QDir().mkpath(senseDir));
    QVERIFY(writeDummyFile(senseDir + QStringLiteral("/tokens.txt")));
    QVERIFY(writeDummyFile(senseDir + QStringLiteral("/model.int8.onnx")));
    OnnxSttModelSpec senseSpec;
    QVERIFY(OnnxSttEngine::resolveModelSpec(senseDir, senseSpec));
    QCOMPARE(senseSpec.architecture, OnnxSttArchitecture::SenseVoice);
    QCOMPARE(senseSpec.useItn, true);

    // Moonshine bundle without manifest
    const QString moonDir = root.filePath(QStringLiteral("sherpa-onnx-moonshine-tiny-en"));
    QVERIFY(QDir().mkpath(moonDir));
    QVERIFY(writeDummyFile(moonDir + QStringLiteral("/tokens.txt")));
    QVERIFY(writeDummyFile(moonDir + QStringLiteral("/preprocess.onnx")));
    QVERIFY(writeDummyFile(moonDir + QStringLiteral("/encode.int8.onnx")));
    QVERIFY(writeDummyFile(moonDir + QStringLiteral("/uncached_decode.int8.onnx")));
    QVERIFY(writeDummyFile(moonDir + QStringLiteral("/cached_decode.int8.onnx")));
    OnnxSttModelSpec moonSpec;
    QVERIFY(OnnxSttEngine::resolveModelSpec(moonDir, moonSpec));
    QCOMPARE(moonSpec.architecture, OnnxSttArchitecture::Moonshine);

    // Parakeet transducer bundle without manifest
    const QString parakeetDir = root.filePath(QStringLiteral("sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-int8"));
    QVERIFY(QDir().mkpath(parakeetDir));
    QVERIFY(writeDummyFile(parakeetDir + QStringLiteral("/tokens.txt")));
    QVERIFY(writeDummyFile(parakeetDir + QStringLiteral("/encoder.int8.onnx")));
    QVERIFY(writeDummyFile(parakeetDir + QStringLiteral("/decoder.int8.onnx")));
    QVERIFY(writeDummyFile(parakeetDir + QStringLiteral("/joiner.int8.onnx")));
    OnnxSttModelSpec parakeetSpec;
    QVERIFY(OnnxSttEngine::resolveModelSpec(parakeetDir, parakeetSpec));
    QCOMPARE(parakeetSpec.architecture, OnnxSttArchitecture::NemoTransducer);
    QCOMPARE(parakeetSpec.modelType, QStringLiteral("nemo_transducer"));

    // Zipformer transducer bundle without manifest
    const QString zipDir = root.filePath(QStringLiteral("sherpa-onnx-zipformer-en"));
    QVERIFY(QDir().mkpath(zipDir));
    QVERIFY(writeDummyFile(zipDir + QStringLiteral("/tokens.txt")));
    QVERIFY(writeDummyFile(zipDir + QStringLiteral("/encoder-epoch-99.int8.onnx")));
    QVERIFY(writeDummyFile(zipDir + QStringLiteral("/decoder-epoch-99.int8.onnx")));
    QVERIFY(writeDummyFile(zipDir + QStringLiteral("/joiner-epoch-99.int8.onnx")));
    OnnxSttModelSpec zipSpec;
    QVERIFY(OnnxSttEngine::resolveModelSpec(zipDir, zipSpec));
    QCOMPARE(zipSpec.architecture, OnnxSttArchitecture::ZipformerTransducer);

    // Manifest-only bundle (e.g. non-standard tokens filename) discovered by SttModelResolver
    const QString manifestDir = root.filePath(QStringLiteral("custom-onnx-manifest-bundle"));
    QVERIFY(QDir().mkpath(manifestDir));
    QVERIFY(writeDummyFile(manifestDir + QStringLiteral("/manifest.json"), QByteArrayLiteral("{}")));

    const QList<SttModelDescriptor> discovered = SttModelResolver::discoverModels(QString(), root.absolutePath(), true);
    QCOMPARE(discovered.size(), 6);
    for (const SttModelDescriptor& desc : discovered) {
        QCOMPARE(desc.engineType, SttEngineType::Onnx);
    }
}

void OnnxSttEngineTest::_testProviderSelectionAndGpuFallback()
{
    const QStringList cpuOnly = {QStringLiteral("CPUExecutionProvider")};
    QCOMPARE(OnnxSttEngine::selectPreferredProvider(false, cpuOnly), QStringLiteral("cpu"));
    QCOMPARE(OnnxSttEngine::selectPreferredProvider(true, cpuOnly), QStringLiteral("cpu"));

    const QStringList withCuda = {QStringLiteral("CUDAExecutionProvider"), QStringLiteral("CPUExecutionProvider")};
    QCOMPARE(OnnxSttEngine::selectPreferredProvider(false, withCuda), QStringLiteral("cpu"));
    QCOMPARE(OnnxSttEngine::selectPreferredProvider(true, withCuda), QStringLiteral("cuda"));

    const QStringList withDml = {QStringLiteral("DmlExecutionProvider"), QStringLiteral("CPUExecutionProvider")};
    QCOMPARE(OnnxSttEngine::selectPreferredProvider(true, withDml), QStringLiteral("directml"));

    const QStringList withCoreMl = {QStringLiteral("CoreMLExecutionProvider"), QStringLiteral("CPUExecutionProvider")};
    QCOMPARE(OnnxSttEngine::selectPreferredProvider(true, withCoreMl), QStringLiteral("coreml"));
}

void OnnxSttEngineTest::_testLifecycleAndErrorHandling()
{
    ignoreLogMessage("VoiceCommand.OnnxSttEngine", QtWarningMsg,
                     QRegularExpression(QStringLiteral(
                         "Cannot initialize|Failed to resolve|Failed to create|OnnxSttEngine is not initialized|"
                         "Invalid PCM|GPU acceleration requested")));

    OnnxSttEngine engine;
    QCOMPARE(engine.isLoaded(), false);
    QCOMPARE(engine.backendName(), QStringLiteral("sherpa-onnx"));
    QCOMPARE(engine.engineType(), SttEngineType::Onnx);

    // Transcribe while unloaded fails gracefully
    const SttResult unloadedRes = engine.transcribe(QByteArray(32000, '\0'));
    QCOMPARE(unloadedRes.success, false);
    QVERIFY(!unloadedRes.errorMessage.isEmpty());

    // Empty / missing paths fail cleanly
    SttConfig cfg;
    QCOMPARE(engine.initialize(cfg), false);
    cfg.modelPath = QStringLiteral("/nonexistent/onnx-bundle");
    QCOMPARE(engine.initialize(cfg), false);

    // PCM16 conversion checks
    std::vector<float> samples;
    QString convErr;
    QVERIFY(!OnnxSttEngine::convertPcm16ToFloat(QByteArray(), samples, &convErr));
    QVERIFY(!convErr.isEmpty());
    QVERIFY(!OnnxSttEngine::convertPcm16ToFloat(QByteArray(3, '\0'), samples, &convErr));
    QVERIFY(!convErr.isEmpty());

    const QByteArray twoSamples("\x00\x40\x00\xC0", 4);  // +16384 (~0.5f), -16384 (~-0.5f)
    QVERIFY(OnnxSttEngine::convertPcm16ToFloat(twoSamples, samples, &convErr));
    QCOMPARE(samples.size(), size_t{2});
    QCOMPARE(samples[0], 0.5f);
    QCOMPARE(samples[1], -0.5f);

    // Corrupt ONNX bundle with useGpu=false and useGpu=true must fail cleanly without throwing
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QString badBundle = tempRoot.path() + QStringLiteral("/bad-sensevoice");
    QVERIFY(QDir().mkpath(badBundle));
    QVERIFY(writeDummyFile(badBundle + QStringLiteral("/tokens.txt"), QByteArrayLiteral("a 0\n")));
    QVERIFY(writeDummyFile(badBundle + QStringLiteral("/model.int8.onnx"), QByteArrayLiteral("NOT_A_VALID_ONNX")));

    cfg.modelPath = badBundle;
    cfg.useGpu = false;
    QCOMPARE(engine.initialize(cfg), false);
    QCOMPARE(engine.isLoaded(), false);

    cfg.useGpu = true;
    QCOMPARE(engine.initialize(cfg), false);
    QCOMPARE(engine.isLoaded(), false);

    // Idempotent unload
    engine.unload();
    QCOMPARE(engine.isLoaded(), false);
}

void OnnxSttEngineTest::_testWorkerSwitchingBetweenWhisperAndOnnx()
{
    ignoreLogMessage("VoiceCommand.WhisperEngine", QtWarningMsg,
                     QRegularExpression(QStringLiteral(
                         "Cannot initialize|Failed to initialize|whisper_model_load|whisper_init_with_params")));
    ignoreLogMessage("VoiceCommand.OnnxSttEngine", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Cannot initialize|Failed to resolve|Failed to create")));

    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());

    const QString fakeWhisper = tempRoot.path() + QStringLiteral("/ggml-tiny.bin");
    QVERIFY(writeDummyFile(fakeWhisper, QByteArrayLiteral("NOT_GGML")));

    const QString fakeOnnx = tempRoot.path() + QStringLiteral("/sensevoice-bundle");
    QVERIFY(QDir().mkpath(fakeOnnx));
    QVERIFY(writeDummyFile(fakeOnnx + QStringLiteral("/tokens.txt"), QByteArrayLiteral("a 0\n")));
    QVERIFY(writeDummyFile(fakeOnnx + QStringLiteral("/model.int8.onnx"), QByteArrayLiteral("NOT_ONNX")));

    VoiceCommandWorker worker;
    QSignalSpy initSpy(&worker, &VoiceCommandWorker::modelInitialized);
    QSignalSpy unloadSpy(&worker, &VoiceCommandWorker::modelUnloaded);

    SttConfig whisperCfg;
    whisperCfg.modelPath = fakeWhisper;
    worker.initializeModel(whisperCfg);
    QCOMPARE(initSpy.count(), 1);
    QCOMPARE(initSpy.at(0).at(0).toBool(), false);

    // Switching to an ONNX bundle must swap the owned engine inside VoiceCommandWorker
    SttConfig onnxCfg;
    onnxCfg.modelPath = fakeOnnx;
    worker.initializeModel(onnxCfg);
    QCOMPARE(initSpy.count(), 2);
    QCOMPARE(initSpy.at(1).at(0).toBool(), false);

    worker.unloadModel();
    QCOMPARE(unloadSpy.count(), 1);
}

void OnnxSttEngineTest::_testRealTranscriptionIfModelAvailable()
{
    const QString modelPath = qEnvironmentVariable("QGC_TEST_ONNX_STT_MODEL").trimmed();
    if (modelPath.isEmpty() || !QFileInfo::exists(modelPath)) {
        QSKIP("Skipping real ONNX STT inference test (set QGC_TEST_ONNX_STT_MODEL to run)");
    }

    OnnxSttEngine engine;
    SttConfig cfg;
    cfg.modelPath = modelPath;
    cfg.language = QStringLiteral("auto");
    cfg.threadCount = 2;

    QVERIFY(engine.initialize(cfg));
    QVERIFY(engine.isLoaded());

    const QByteArray silencePcm(32000, '\0');
    const SttResult res = engine.transcribe(silencePcm);
    QVERIFY(res.inferenceTimeMs >= 0);

    engine.unload();
    QCOMPARE(engine.isLoaded(), false);
}

UT_REGISTER_TEST(OnnxSttEngineTest, TestLabel::Unit, TestLabel::Utilities)
