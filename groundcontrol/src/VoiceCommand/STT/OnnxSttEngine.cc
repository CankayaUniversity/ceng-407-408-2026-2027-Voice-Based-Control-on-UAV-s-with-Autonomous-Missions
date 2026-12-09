#include "OnnxSttEngine.h"

#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonParseError>
#include <algorithm>
#include <cstring>
#include <optional>
#include <sherpa-onnx/c-api/cxx-api.h>

#include "QGCLoggingCategory.h"
#include "Runtime/OnnxRuntimeHelper.h"

QGC_LOGGING_CATEGORY(OnnxSttEngineLog, "VoiceCommand.OnnxSttEngine")

namespace {

QString resolveRelativeToBundle(const QDir& bundleDir, const QString& rawPath)
{
    const QString trimmed = rawPath.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }
    const QFileInfo info(trimmed);
    if (info.isAbsolute()) {
        return QDir::cleanPath(info.absoluteFilePath());
    }
    return QDir::cleanPath(bundleDir.filePath(trimmed));
}

bool ensureFileExists(const QString& path, const QString& label, QString* errorOut)
{
    if (path.isEmpty() || !QFileInfo::exists(path) || !QFileInfo(path).isFile()) {
        if (errorOut) {
            *errorOut =
                QStringLiteral("Missing %1 file: %2").arg(label, path.isEmpty() ? QStringLiteral("<empty>") : path);
        }
        return false;
    }
    return true;
}

OnnxSttArchitecture parseArchitectureString(const QString& rawArch)
{
    const QString arch = rawArch.trimmed().toLower();
    if (arch == QStringLiteral("whisper")) {
        return OnnxSttArchitecture::Whisper;
    }
    if (arch == QStringLiteral("sense_voice") || arch == QStringLiteral("sensevoice")) {
        return OnnxSttArchitecture::SenseVoice;
    }
    if (arch == QStringLiteral("moonshine")) {
        return OnnxSttArchitecture::Moonshine;
    }
    if (arch == QStringLiteral("nemo_transducer") || arch == QStringLiteral("parakeet") ||
        arch == QStringLiteral("parakeet_tdt")) {
        return OnnxSttArchitecture::NemoTransducer;
    }
    if (arch == QStringLiteral("nemo_ctc") || arch == QStringLiteral("parakeet_ctc")) {
        return OnnxSttArchitecture::NemoCtc;
    }
    if (arch == QStringLiteral("zipformer_transducer") || arch == QStringLiteral("transducer") ||
        arch == QStringLiteral("zipformer")) {
        return OnnxSttArchitecture::ZipformerTransducer;
    }
    if (arch == QStringLiteral("zipformer_ctc") || arch == QStringLiteral("ctc")) {
        return OnnxSttArchitecture::ZipformerCtc;
    }
    if (arch == QStringLiteral("paraformer")) {
        return OnnxSttArchitecture::Paraformer;
    }
    if (arch == QStringLiteral("canary")) {
        return OnnxSttArchitecture::Canary;
    }
    return OnnxSttArchitecture::Unknown;
}

bool validateResolvedSpec(const OnnxSttModelSpec& spec, QString* errorOut)
{
    if (!ensureFileExists(spec.tokensPath, QStringLiteral("tokens.txt"), errorOut)) {
        return false;
    }

    switch (spec.architecture) {
        case OnnxSttArchitecture::Whisper:
        case OnnxSttArchitecture::Canary:
            return ensureFileExists(spec.encoderPath, QStringLiteral("encoder"), errorOut) &&
                   ensureFileExists(spec.decoderPath, QStringLiteral("decoder"), errorOut);

        case OnnxSttArchitecture::SenseVoice:
        case OnnxSttArchitecture::NemoCtc:
        case OnnxSttArchitecture::ZipformerCtc:
        case OnnxSttArchitecture::Paraformer:
            return ensureFileExists(spec.modelPath, QStringLiteral("model"), errorOut);

        case OnnxSttArchitecture::NemoTransducer:
        case OnnxSttArchitecture::ZipformerTransducer:
            return ensureFileExists(spec.encoderPath, QStringLiteral("encoder"), errorOut) &&
                   ensureFileExists(spec.decoderPath, QStringLiteral("decoder"), errorOut) &&
                   ensureFileExists(spec.joinerPath, QStringLiteral("joiner"), errorOut);

        case OnnxSttArchitecture::Moonshine: {
            if (!ensureFileExists(spec.preprocessorPath, QStringLiteral("preprocessor"), errorOut) ||
                !ensureFileExists(spec.encoderPath, QStringLiteral("encoder"), errorOut)) {
                return false;
            }
            const bool hasMerged = !spec.mergedDecoderPath.isEmpty() && QFileInfo::exists(spec.mergedDecoderPath);
            const bool hasSplit = !spec.uncachedDecoderPath.isEmpty() && !spec.cachedDecoderPath.isEmpty() &&
                                  QFileInfo::exists(spec.uncachedDecoderPath) &&
                                  QFileInfo::exists(spec.cachedDecoderPath);
            if (!hasMerged && !hasSplit) {
                if (errorOut) {
                    *errorOut =
                        QStringLiteral("Moonshine bundle requires either merged_decoder or uncached+cached decoders");
                }
                return false;
            }
            return true;
        }

        case OnnxSttArchitecture::Unknown:
        default:
            if (errorOut) {
                *errorOut = QStringLiteral("Unknown or unsupported ONNX STT model architecture");
            }
            return false;
    }
}

bool parseManifestFile(const QDir& bundleDir, const QString& manifestPath, OnnxSttModelSpec& outSpec, QString* errorOut)
{
    QFile file(manifestPath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to open ONNX manifest: %1").arg(manifestPath);
        }
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) {
            *errorOut =
                QStringLiteral("Invalid JSON in ONNX manifest %1: %2").arg(manifestPath, parseError.errorString());
        }
        return false;
    }

    const QJsonObject obj = doc.object();
    OnnxSttModelSpec spec;
    spec.bundleDir = bundleDir.absolutePath();
    spec.architecture = parseArchitectureString(obj.value(QStringLiteral("architecture")).toString());
    if (spec.architecture == OnnxSttArchitecture::Unknown) {
        spec.architecture = parseArchitectureString(obj.value(QStringLiteral("model_type")).toString());
    }

    const QString tokensRaw = obj.value(QStringLiteral("tokens")).toString(QStringLiteral("tokens.txt"));
    spec.tokensPath = resolveRelativeToBundle(bundleDir, tokensRaw);
    spec.modelPath = resolveRelativeToBundle(bundleDir, obj.value(QStringLiteral("model")).toString());
    spec.encoderPath = resolveRelativeToBundle(bundleDir, obj.value(QStringLiteral("encoder")).toString());
    spec.decoderPath = resolveRelativeToBundle(bundleDir, obj.value(QStringLiteral("decoder")).toString());
    spec.joinerPath = resolveRelativeToBundle(bundleDir, obj.value(QStringLiteral("joiner")).toString());
    spec.preprocessorPath = resolveRelativeToBundle(bundleDir, obj.value(QStringLiteral("preprocessor")).toString());
    spec.uncachedDecoderPath =
        resolveRelativeToBundle(bundleDir, obj.value(QStringLiteral("uncached_decoder")).toString());
    spec.cachedDecoderPath = resolveRelativeToBundle(bundleDir, obj.value(QStringLiteral("cached_decoder")).toString());
    spec.mergedDecoderPath = resolveRelativeToBundle(bundleDir, obj.value(QStringLiteral("merged_decoder")).toString());

    spec.decodingMethod = obj.value(QStringLiteral("decoding_method")).toString(QStringLiteral("greedy_search"));
    spec.modelType = obj.value(QStringLiteral("model_type")).toString();
    spec.modelingUnit = obj.value(QStringLiteral("modeling_unit")).toString(QStringLiteral("cjkchar"));
    spec.bpeVocabPath = resolveRelativeToBundle(bundleDir, obj.value(QStringLiteral("bpe_vocab")).toString());
    spec.defaultLanguage = obj.value(QStringLiteral("language")).toString();
    spec.useItn = obj.value(QStringLiteral("use_itn")).toBool(false);
    spec.sampleRate = obj.value(QStringLiteral("sample_rate")).toInt(16000);
    spec.featureDim = obj.value(QStringLiteral("feature_dim")).toInt(80);

    if (spec.architecture == OnnxSttArchitecture::NemoTransducer && spec.modelType.isEmpty()) {
        spec.modelType = QStringLiteral("nemo_transducer");
    }

    if (!validateResolvedSpec(spec, errorOut)) {
        return false;
    }

    outSpec = spec;
    return true;
}

QString pickMatchingOnnx(const QFileInfoList& onnxFiles, const QStringList& nameTokens,
                         const QStringList& excludeTokens = {})
{
    QStringList matches;
    for (const QFileInfo& info : onnxFiles) {
        const QString lower = info.fileName().toLower();
        bool excluded = false;
        for (const QString& ex : excludeTokens) {
            if (lower.contains(ex)) {
                excluded = true;
                break;
            }
        }
        if (excluded) {
            continue;
        }

        bool matched = nameTokens.isEmpty();
        for (const QString& tok : nameTokens) {
            if (lower.contains(tok)) {
                matched = true;
                break;
            }
        }
        if (matched) {
            matches.append(info.absoluteFilePath());
        }
    }

    if (matches.isEmpty()) {
        return {};
    }

    // Prefer int8 quantized artifacts deterministically when both fp32 and int8 exist
    std::sort(matches.begin(), matches.end(), [](const QString& a, const QString& b) {
        const bool aInt8 = a.toLower().contains(QStringLiteral(".int8.onnx"));
        const bool bInt8 = b.toLower().contains(QStringLiteral(".int8.onnx"));
        if (aInt8 != bInt8) {
            return aInt8;
        }
        return a < b;
    });
    return matches.first();
}

bool autoDetectBundle(const QDir& bundleDir, const QString& preferredSingleModel, OnnxSttModelSpec& outSpec,
                      QString* errorOut)
{
    OnnxSttModelSpec spec;
    spec.bundleDir = bundleDir.absolutePath();
    spec.tokensPath = bundleDir.filePath(QStringLiteral("tokens.txt"));
    if (!ensureFileExists(spec.tokensPath, QStringLiteral("tokens.txt"), errorOut)) {
        return false;
    }

    const QFileInfoList onnxFiles =
        bundleDir.entryInfoList(QStringList{QStringLiteral("*.onnx")}, QDir::Files | QDir::Readable, QDir::Name);
    if (onnxFiles.isEmpty()) {
        if (errorOut) {
            *errorOut =
                QStringLiteral("No .onnx model files found in bundle directory: %1").arg(bundleDir.absolutePath());
        }
        return false;
    }

    const QString bundleLower = bundleDir.dirName().toLower();
    const QString preprocess = pickMatchingOnnx(onnxFiles, {QStringLiteral("preprocess")});
    const QString encoder = pickMatchingOnnx(onnxFiles, {QStringLiteral("encode")});
    const QString decoder =
        pickMatchingOnnx(onnxFiles, {QStringLiteral("decode")},
                         {QStringLiteral("uncached"), QStringLiteral("cached"), QStringLiteral("merged")});
    const QString uncachedDecoder = pickMatchingOnnx(onnxFiles, {QStringLiteral("uncached")});
    const QString cachedDecoder = pickMatchingOnnx(onnxFiles, {QStringLiteral("cached")}, {QStringLiteral("uncached")});
    const QString mergedDecoder = pickMatchingOnnx(onnxFiles, {QStringLiteral("merged")});
    const QString joiner = pickMatchingOnnx(onnxFiles, {QStringLiteral("joiner")});

    if (!preprocess.isEmpty() && !encoder.isEmpty() &&
        (!mergedDecoder.isEmpty() || (!uncachedDecoder.isEmpty() && !cachedDecoder.isEmpty()))) {
        spec.architecture = OnnxSttArchitecture::Moonshine;
        spec.preprocessorPath = preprocess;
        spec.encoderPath = encoder;
        spec.uncachedDecoderPath = uncachedDecoder;
        spec.cachedDecoderPath = cachedDecoder;
        spec.mergedDecoderPath = mergedDecoder;
    } else if (!encoder.isEmpty() && !decoder.isEmpty() && !joiner.isEmpty()) {
        const bool isNemo = bundleLower.contains(QStringLiteral("nemo")) ||
                            bundleLower.contains(QStringLiteral("parakeet")) ||
                            encoder.toLower().contains(QStringLiteral("parakeet"));
        spec.architecture = isNemo ? OnnxSttArchitecture::NemoTransducer : OnnxSttArchitecture::ZipformerTransducer;
        spec.encoderPath = encoder;
        spec.decoderPath = decoder;
        spec.joinerPath = joiner;
        if (isNemo) {
            spec.modelType = QStringLiteral("nemo_transducer");
        }
    } else if (!encoder.isEmpty() && !decoder.isEmpty()) {
        const bool isCanary = bundleLower.contains(QStringLiteral("canary"));
        spec.architecture = isCanary ? OnnxSttArchitecture::Canary : OnnxSttArchitecture::Whisper;
        spec.encoderPath = encoder;
        spec.decoderPath = decoder;
    } else {
        const QString singleModel =
            !preferredSingleModel.isEmpty() ? preferredSingleModel : pickMatchingOnnx(onnxFiles, {});
        const QString combinedHint = bundleLower + QLatin1Char(' ') + QFileInfo(singleModel).fileName().toLower();
        spec.modelPath = singleModel;
        if (combinedHint.contains(QStringLiteral("sensevoice")) ||
            combinedHint.contains(QStringLiteral("sense-voice"))) {
            spec.architecture = OnnxSttArchitecture::SenseVoice;
            spec.useItn = true;
        } else if (combinedHint.contains(QStringLiteral("paraformer"))) {
            spec.architecture = OnnxSttArchitecture::Paraformer;
        } else if (combinedHint.contains(QStringLiteral("nemo")) || combinedHint.contains(QStringLiteral("parakeet"))) {
            spec.architecture = OnnxSttArchitecture::NemoCtc;
        } else {
            spec.architecture = OnnxSttArchitecture::ZipformerCtc;
        }
    }

    if (!validateResolvedSpec(spec, errorOut)) {
        return false;
    }

    outSpec = spec;
    return true;
}

sherpa_onnx::cxx::OfflineRecognizerConfig buildRecognizerConfig(const OnnxSttModelSpec& spec, const SttConfig& sttCfg,
                                                                const QString& provider)
{
    sherpa_onnx::cxx::OfflineRecognizerConfig cfg;
    cfg.feat_config.sample_rate = spec.sampleRate;
    cfg.feat_config.feature_dim = spec.featureDim;

    auto& m = cfg.model_config;
    m.tokens = spec.tokensPath.toStdString();
    m.num_threads = sttCfg.resolvedThreadCount();
    m.debug = false;
    m.provider = provider.toStdString();
    if (!spec.modelType.isEmpty()) {
        m.model_type = spec.modelType.toStdString();
    }
    if (!spec.modelingUnit.isEmpty()) {
        m.modeling_unit = spec.modelingUnit.toStdString();
    }
    if (!spec.bpeVocabPath.isEmpty()) {
        m.bpe_vocab = spec.bpeVocabPath.toStdString();
    }

    cfg.decoding_method = spec.decodingMethod.toStdString();

    const QString langRaw = sttCfg.language.trimmed().toLower();
    const QString effectiveLang =
        (!langRaw.isEmpty() && langRaw != QStringLiteral("auto"))
            ? langRaw
            : (spec.defaultLanguage.isEmpty() ? QStringLiteral("auto") : spec.defaultLanguage);

    switch (spec.architecture) {
        case OnnxSttArchitecture::Whisper:
            m.whisper.encoder = spec.encoderPath.toStdString();
            m.whisper.decoder = spec.decoderPath.toStdString();
            if (effectiveLang != QStringLiteral("auto")) {
                m.whisper.language = effectiveLang.toStdString();
            }
            m.whisper.task = "transcribe";
            break;

        case OnnxSttArchitecture::SenseVoice:
            m.sense_voice.model = spec.modelPath.toStdString();
            m.sense_voice.language = effectiveLang.toStdString();
            m.sense_voice.use_itn = spec.useItn;
            break;

        case OnnxSttArchitecture::Moonshine:
            m.moonshine.preprocessor = spec.preprocessorPath.toStdString();
            m.moonshine.encoder = spec.encoderPath.toStdString();
            m.moonshine.uncached_decoder = spec.uncachedDecoderPath.toStdString();
            m.moonshine.cached_decoder = spec.cachedDecoderPath.toStdString();
            m.moonshine.merged_decoder = spec.mergedDecoderPath.toStdString();
            break;

        case OnnxSttArchitecture::NemoTransducer:
        case OnnxSttArchitecture::ZipformerTransducer:
            m.transducer.encoder = spec.encoderPath.toStdString();
            m.transducer.decoder = spec.decoderPath.toStdString();
            m.transducer.joiner = spec.joinerPath.toStdString();
            break;

        case OnnxSttArchitecture::NemoCtc:
            m.nemo_ctc.model = spec.modelPath.toStdString();
            break;

        case OnnxSttArchitecture::ZipformerCtc:
            m.zipformer_ctc.model = spec.modelPath.toStdString();
            break;

        case OnnxSttArchitecture::Paraformer:
            m.paraformer.model = spec.modelPath.toStdString();
            break;

        case OnnxSttArchitecture::Canary:
            m.canary.encoder = spec.encoderPath.toStdString();
            m.canary.decoder = spec.decoderPath.toStdString();
            m.canary.src_lang = (effectiveLang == QStringLiteral("auto")) ? "en" : effectiveLang.toStdString();
            m.canary.tgt_lang = m.canary.src_lang;
            break;

        case OnnxSttArchitecture::Unknown:
            break;
    }

    return cfg;
}

}  // namespace

struct OnnxSttEngine::Impl
{
    std::optional<sherpa_onnx::cxx::OfflineRecognizer> recognizer;
    OnnxSttModelSpec spec;
    SttConfig config;
    QString activeProvider;
};

OnnxSttEngine::OnnxSttEngine() : _impl(std::make_unique<Impl>()) {}

OnnxSttEngine::~OnnxSttEngine()
{
    unload();
}

bool OnnxSttEngine::resolveModelSpec(const QString& modelPath, OnnxSttModelSpec& outSpec, QString* errorOut)
{
    const QString trimmed = modelPath.trimmed();
    if (trimmed.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("ONNX STT model path is empty");
        }
        return false;
    }

    const QFileInfo info(QDir::fromNativeSeparators(trimmed));
    if (!info.exists()) {
        if (errorOut) {
            *errorOut = QStringLiteral("ONNX STT model path does not exist: %1").arg(trimmed);
        }
        return false;
    }

    QDir bundleDir;
    QString preferredSingleModel;
    if (info.isDir()) {
        bundleDir = QDir(info.absoluteFilePath());
    } else if (info.isFile()) {
        bundleDir = info.dir();
        preferredSingleModel = info.absoluteFilePath();
    } else {
        if (errorOut) {
            *errorOut = QStringLiteral("Unsupported ONNX STT path type: %1").arg(trimmed);
        }
        return false;
    }

    const QString manifestPath = bundleDir.exists(QStringLiteral("manifest.json"))
                                     ? bundleDir.filePath(QStringLiteral("manifest.json"))
                                     : (bundleDir.exists(QStringLiteral("stt_manifest.json"))
                                            ? bundleDir.filePath(QStringLiteral("stt_manifest.json"))
                                            : QString());
    if (!manifestPath.isEmpty()) {
        return parseManifestFile(bundleDir, manifestPath, outSpec, errorOut);
    }

    return autoDetectBundle(bundleDir, preferredSingleModel, outSpec, errorOut);
}

QString OnnxSttEngine::selectPreferredProvider(bool useGpu, const QStringList& availableOrtProviders)
{
    if (!useGpu) {
        return QStringLiteral("cpu");
    }
    if (availableOrtProviders.contains(QStringLiteral("CUDAExecutionProvider"))) {
        return QStringLiteral("cuda");
    }
    if (availableOrtProviders.contains(QStringLiteral("DmlExecutionProvider"))) {
        return QStringLiteral("directml");
    }
    if (availableOrtProviders.contains(QStringLiteral("CoreMLExecutionProvider"))) {
        return QStringLiteral("coreml");
    }
    return QStringLiteral("cpu");
}

bool OnnxSttEngine::convertPcm16ToFloat(const QByteArray& pcm16kMono, std::vector<float>& outSamples, QString* errorOut)
{
    if (pcm16kMono.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("PCM audio buffer is empty");
        }
        return false;
    }

    if ((pcm16kMono.size() % static_cast<qsizetype>(sizeof(int16_t))) != 0) {
        if (errorOut) {
            *errorOut = QStringLiteral("PCM audio buffer size is not aligned to 16-bit samples");
        }
        return false;
    }

    const auto sampleCount = static_cast<size_t>(pcm16kMono.size()) / sizeof(int16_t);
    const char* pcmPtr = pcm16kMono.constData();

    outSamples.resize(sampleCount);
    constexpr float kInvInt16Scale = 1.0f / 32768.0f;
    for (size_t i = 0; i < sampleCount; ++i) {
        int16_t sample = 0;
        std::memcpy(&sample, pcmPtr + (i * sizeof(int16_t)), sizeof(int16_t));
        outSamples[i] = static_cast<float>(sample) * kInvInt16Scale;
    }

    return true;
}

bool OnnxSttEngine::initialize(const SttConfig& config)
{
    if (config.modelPath.trimmed().isEmpty()) {
        qCWarning(OnnxSttEngineLog) << "Cannot initialize OnnxSttEngine: modelPath is empty";
        return false;
    }

    const QFileInfo info(QDir::fromNativeSeparators(config.modelPath.trimmed()));
    if (!info.exists()) {
        qCWarning(OnnxSttEngineLog) << "Cannot initialize OnnxSttEngine: model path does not exist:"
                                    << config.modelPath;
        return false;
    }

    const QString canonicalPath = info.absoluteFilePath();
    if (isLoaded() && _impl->config.modelPath == canonicalPath && _impl->config.useGpu == config.useGpu &&
        _impl->config.language == config.language &&
        _impl->config.resolvedThreadCount() == config.resolvedThreadCount()) {
        _impl->config = config;
        _impl->config.modelPath = canonicalPath;
        return true;
    }

    OnnxSttModelSpec spec;
    QString specError;
    if (!resolveModelSpec(canonicalPath, spec, &specError)) {
        qCWarning(OnnxSttEngineLog) << "Failed to resolve ONNX STT model spec:" << specError;
        return false;
    }

    unload();

    const QStringList availableProviders = OnnxRuntimeHelper::availableExecutionProviders();
    QString chosenProvider = selectPreferredProvider(config.useGpu, availableProviders);
    if (config.useGpu && chosenProvider == QStringLiteral("cpu")) {
        qCWarning(OnnxSttEngineLog)
            << "GPU acceleration requested for OnnxSttEngine, but no GPU ONNX Execution Provider is available. "
               "Falling back to CPU. Available providers:"
            << availableProviders;
    }

    sherpa_onnx::cxx::OfflineRecognizer recognizer =
        sherpa_onnx::cxx::OfflineRecognizer::Create(buildRecognizerConfig(spec, config, chosenProvider));

    if (!recognizer.Get() && chosenProvider != QStringLiteral("cpu")) {
        qCWarning(OnnxSttEngineLog) << "OnnxSttEngine initialization failed with provider" << chosenProvider
                                    << "- falling back to CPU";
        chosenProvider = QStringLiteral("cpu");
        recognizer = sherpa_onnx::cxx::OfflineRecognizer::Create(buildRecognizerConfig(spec, config, chosenProvider));
    }

    if (!recognizer.Get()) {
        qCWarning(OnnxSttEngineLog) << "Failed to create sherpa-onnx OfflineRecognizer for model:" << canonicalPath;
        return false;
    }

    _impl->recognizer.emplace(std::move(recognizer));
    _impl->spec = spec;
    _impl->config = config;
    _impl->config.modelPath = canonicalPath;
    _impl->activeProvider = chosenProvider;

    qCDebug(OnnxSttEngineLog) << "OnnxSttEngine initialized successfully. Model:" << canonicalPath
                              << "Architecture:" << static_cast<int>(_impl->spec.architecture)
                              << "Provider:" << _impl->activeProvider
                              << "Threads:" << _impl->config.resolvedThreadCount();
    return true;
}

void OnnxSttEngine::unload()
{
    if (isLoaded()) {
        _impl->recognizer.reset();
        _impl->spec = OnnxSttModelSpec{};
        _impl->activeProvider.clear();
        qCDebug(OnnxSttEngineLog) << "OnnxSttEngine model unloaded from memory";
    }
}

bool OnnxSttEngine::isLoaded() const
{
    return _impl && _impl->recognizer.has_value() && (_impl->recognizer->Get() != nullptr);
}

SttConfig OnnxSttEngine::config() const
{
    return _impl->config;
}

QString OnnxSttEngine::activeProvider() const
{
    return _impl->activeProvider;
}

OnnxSttArchitecture OnnxSttEngine::activeArchitecture() const
{
    return _impl->spec.architecture;
}

SttResult OnnxSttEngine::transcribe(const QByteArray& pcm16kMono)
{
    SttResult result;

    if (!isLoaded()) {
        result.errorMessage = QStringLiteral("OnnxSttEngine is not initialized with a loaded model");
        qCWarning(OnnxSttEngineLog) << result.errorMessage;
        return result;
    }

    std::vector<float> pcmf32;
    if (!convertPcm16ToFloat(pcm16kMono, pcmf32, &result.errorMessage)) {
        qCWarning(OnnxSttEngineLog) << "Invalid PCM input:" << result.errorMessage;
        return result;
    }

    const bool useInlineHotwords = !_impl->config.vocabularyHints.isEmpty() &&
                                   _impl->spec.decodingMethod == QStringLiteral("modified_beam_search");
    sherpa_onnx::cxx::OfflineStream stream =
        useInlineHotwords
            ? _impl->recognizer->CreateStream(_impl->config.vocabularyHints.join(QLatin1Char('\n')).toStdString())
            : _impl->recognizer->CreateStream();

    if (!stream.Get()) {
        result.errorMessage = QStringLiteral("Failed to create sherpa-onnx offline decoding stream");
        qCWarning(OnnxSttEngineLog) << result.errorMessage;
        return result;
    }

    QElapsedTimer timer;
    timer.start();

    stream.AcceptWaveform(16000, pcmf32.data(), static_cast<int32_t>(pcmf32.size()));
    _impl->recognizer->Decode(&stream);
    const sherpa_onnx::cxx::OfflineRecognizerResult recResult = _impl->recognizer->GetResult(&stream);

    result.inferenceTimeMs = timer.elapsed();
    result.text = QString::fromStdString(recResult.text).trimmed();

    if (result.text.isEmpty()) {
        result.success = false;
        result.confidence = 0.0f;
        result.errorMessage = QStringLiteral("Speech-to-text produced an empty transcript");
        qCDebug(OnnxSttEngineLog) << result.errorMessage << "(inferenceTimeMs:" << result.inferenceTimeMs << ")";
        return result;
    }

    result.success = true;
    result.confidence = 1.0f;
    qCDebug(OnnxSttEngineLog) << "Transcribed text:" << result.text << "Time(ms):" << result.inferenceTimeMs;
    return result;
}

QString OnnxSttEngine::backendName() const
{
    return QStringLiteral("sherpa-onnx");
}

SttEngineType OnnxSttEngine::engineType() const
{
    return SttEngineType::Onnx;
}
