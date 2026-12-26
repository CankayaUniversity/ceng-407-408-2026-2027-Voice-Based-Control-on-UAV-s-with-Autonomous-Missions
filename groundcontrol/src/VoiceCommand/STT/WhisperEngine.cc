#include "WhisperEngine.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QSet>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <utility>
#include <vector>

#include "QGCLoggingCategory.h"
#include "WhisperHallucinationsData.h"
#include "whisper.h"

QGC_LOGGING_CATEGORY(WhisperEngineLog, "VoiceCommand.WhisperEngine")

namespace {

constexpr float kNoSpeechThreshold = 0.6f;

QString normalizeHallucinationText(const QString& text, bool turkish)
{
    QString normalized = text.normalized(QString::NormalizationForm_C);
    if (turkish) {
        // Qt case-folding is locale-independent: I/ı and İ/i need Turkish-specific handling.
        normalized.replace(QLatin1Char('I'), QChar(0x0131));
        normalized.replace(QChar(0x0130), QLatin1Char('i'));
    }
    normalized = normalized.toCaseFolded();

    QString words;
    words.reserve(normalized.size());
    for (const QChar character : normalized) {
        if (character.isMark()) {
            continue;
        }
        words.append(character.isLetterOrNumber() ? character : QLatin1Char(' '));
    }
    return words.simplified();
}

template <std::size_t N>
QSet<QString> suppressedPhrases(const std::array<WhisperHallucinations::Phrase, N>& phrases, bool turkish)
{
    QSet<QString> result;
    for (const auto& phrase : phrases) {
        result.insert(
            normalizeHallucinationText(QString::fromUtf8(reinterpret_cast<const char*>(phrase.text)), turkish));
    }
    return result;
}

bool isHallucinationPhraseNormalized(const QString& normalizedText, const QString& language)
{
    if (language != QLatin1String("en") && language != QLatin1String("tr")) {
        return false;
    }

    static const QSet<QString> english = suppressedPhrases(WhisperHallucinations::english, false);
    static const QSet<QString> turkish = suppressedPhrases(WhisperHallucinations::turkish, true);
    // Only vetted whole segments are dropped, never a matching substring in a command.
    return (language == QLatin1String("tr") ? turkish : english).contains(normalizedText);
}

void whisperQtLogCallback(enum ggml_log_level level, const char* text, void* userData)
{
    Q_UNUSED(userData);
    if (!text) {
        return;
    }

    const QString message = QString::fromUtf8(text).trimmed();
    if (message.isEmpty()) {
        return;
    }

    switch (level) {
        case GGML_LOG_LEVEL_ERROR:
            qCWarning(WhisperEngineLog) << "[whisper.cpp]" << message;
            break;
        case GGML_LOG_LEVEL_WARN:
            qCDebug(WhisperEngineLog) << "[whisper.cpp warn]" << message;
            break;
        default:
            break;
    }
}

void installWhisperLoggerOnce()
{
    static std::once_flag onceFlag;
    std::call_once(onceFlag, []() { whisper_log_set(whisperQtLogCallback, nullptr); });
}

}  // namespace

WhisperEngine::WhisperEngine()
{
    installWhisperLoggerOnce();
}

WhisperEngine::~WhisperEngine()
{
    unload();
}

bool WhisperEngine::initialize(const SttConfig& config)
{
    if (config.modelPath.trimmed().isEmpty()) {
        qCWarning(WhisperEngineLog) << "Cannot initialize WhisperEngine: modelPath is empty";
        return false;
    }

    const QFileInfo modelFile(config.modelPath);
    if (!modelFile.exists() || !modelFile.isFile()) {
        qCWarning(WhisperEngineLog) << "Cannot initialize WhisperEngine: model file does not exist:"
                                    << config.modelPath;
        return false;
    }

    const QString canonicalPath = modelFile.absoluteFilePath();

    if (_ctx != nullptr && _config.modelPath == canonicalPath && _config.useGpu == config.useGpu) {
        _config = config;
        _config.modelPath = canonicalPath;
        qCDebug(WhisperEngineLog) << "WhisperEngine context reused with updated config. Model:" << canonicalPath
                                  << "Language:" << _config.language << "Threads:" << _config.resolvedThreadCount();
        return true;
    }

    unload();

    const QByteArray pathUtf8 = canonicalPath.toUtf8();
    whisper_context_params cparams = whisper_context_default_params();
    cparams.use_gpu = config.useGpu;

    _ctx = whisper_init_from_file_with_params(pathUtf8.constData(), cparams);
    _activeUseGpu = config.useGpu;

    if (_ctx == nullptr && config.useGpu) {
        qCWarning(WhisperEngineLog) << "GPU initialization failed for model" << canonicalPath
                                    << "- falling back to CPU";
        cparams.use_gpu = false;
        _ctx = whisper_init_from_file_with_params(pathUtf8.constData(), cparams);
        _activeUseGpu = false;
    }

    if (_ctx == nullptr) {
        qCWarning(WhisperEngineLog) << "Failed to initialize whisper_context from model:" << canonicalPath;
        return false;
    }

    _config = config;
    _config.modelPath = canonicalPath;

    qCDebug(WhisperEngineLog) << "WhisperEngine initialized successfully. Model:" << canonicalPath
                              << "Language:" << _config.language << "Threads:" << _config.resolvedThreadCount()
                              << "GPU active:" << _activeUseGpu;
    return true;
}

void WhisperEngine::unload()
{
    if (_ctx != nullptr) {
        whisper_free(_ctx);
        _ctx = nullptr;
        _activeUseGpu = false;
        qCDebug(WhisperEngineLog) << "WhisperEngine model unloaded from memory";
    }
}

bool WhisperEngine::isLoaded() const
{
    return _ctx != nullptr;
}

SttConfig WhisperEngine::config() const
{
    return _config;
}

bool WhisperEngine::convertPcm16ToFloat(const QByteArray& pcm16kMono, std::vector<float>& outSamples, QString* errorOut)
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

SttResult WhisperEngine::resultFromSegments(const std::vector<Segment>& segments, const QString& language)
{
    SttResult result;
    double tokenProbSum = 0.0;
    int tokenCount = 0;
    const QString lang = language.trimmed().toLower();
    const bool isTurkish = lang == QLatin1String("tr");

    for (const Segment& segment : segments) {
        const QString trimmed = segment.text.trimmed();
        const QString normalized = normalizeHallucinationText(trimmed, isTurkish);
        if (normalized.isEmpty() || !(segment.noSpeechProbability <= kNoSpeechThreshold) ||
            isHallucinationPhraseNormalized(normalized, lang)) {
            continue;
        }

        if (!result.text.isEmpty()) {
            result.text.append(QLatin1Char(' '));
        }
        result.text.append(trimmed);
        tokenProbSum += segment.tokenProbabilitySum;
        tokenCount += segment.tokenCount;
    }

    result.confidence = (tokenCount > 0) ? static_cast<float>(tokenProbSum / tokenCount) : 0.0f;
    result.success = !result.text.isEmpty();
    if (!result.success) {
        result.errorMessage = QStringLiteral("Speech-to-text produced an empty transcript");
    }
    return result;
}

SttResult WhisperEngine::transcribe(const QByteArray& pcm16kMono)
{
    SttResult result;

    if (_ctx == nullptr) {
        result.errorMessage = QStringLiteral("WhisperEngine is not initialized with a loaded model");
        qCWarning(WhisperEngineLog) << result.errorMessage;
        return result;
    }

    std::vector<float> pcmf32;
    if (!convertPcm16ToFloat(pcm16kMono, pcmf32, &result.errorMessage)) {
        qCWarning(WhisperEngineLog) << "Invalid PCM input:" << result.errorMessage;
        return result;
    }
    if (std::all_of(pcmf32.begin(), pcmf32.end(), [](float sample) { return sample == 0.0f; })) {
        result.errorMessage = QStringLiteral("Speech-to-text received digital silence");
        qCDebug(WhisperEngineLog) << result.errorMessage;
        return result;
    }

    whisper_full_params wparams = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    wparams.n_threads = _config.resolvedThreadCount();
    wparams.translate = false;
    wparams.no_context = true;
    wparams.no_timestamps = false;
    wparams.single_segment = false;
    wparams.print_special = false;
    wparams.print_progress = false;
    wparams.print_realtime = false;
    wparams.print_timestamps = false;
    wparams.suppress_blank = true;
    wparams.suppress_nst = true;
    wparams.temperature_inc = 0.0f;
    wparams.entropy_thold = 2.4f;
    wparams.no_speech_thold = kNoSpeechThreshold;
    wparams.greedy.best_of = 1;

    const QString langTrimmed = _config.language.trimmed().toLower();
    const QByteArray langUtf8 = (langTrimmed.isEmpty() ? QStringLiteral("en") : langTrimmed).toUtf8();
    wparams.language = langUtf8.constData();
    wparams.detect_language = false;

    QByteArray promptUtf8;
    if (!_config.vocabularyHints.isEmpty()) {
        promptUtf8 = _config.vocabularyHints.join(QStringLiteral(", ")).toUtf8();
        wparams.initial_prompt = promptUtf8.constData();
    } else {
        wparams.initial_prompt = nullptr;
    }

    QElapsedTimer timer;
    timer.start();

    const int rc = whisper_full(_ctx, wparams, pcmf32.data(), static_cast<int>(pcmf32.size()));
    const qint64 inferenceTimeMs = timer.elapsed();

    if (rc != 0) {
        result.inferenceTimeMs = inferenceTimeMs;
        result.errorMessage = QStringLiteral("whisper_full failed with error code %1").arg(rc);
        qCWarning(WhisperEngineLog) << result.errorMessage;
        return result;
    }

    const int segmentCount = whisper_full_n_segments(_ctx);
    const whisper_token eotToken = whisper_token_eot(_ctx);
    std::vector<Segment> segments;
    segments.reserve(segmentCount);

    for (int i = 0; i < segmentCount; ++i) {
        Segment segment;
        const char* segText = whisper_full_get_segment_text(_ctx, i);
        if (segText != nullptr) {
            segment.text = QString::fromUtf8(segText);
        }
        segment.noSpeechProbability = whisper_full_get_segment_no_speech_prob(_ctx, i);

        const int segTokens = whisper_full_n_tokens(_ctx, i);
        for (int t = 0; t < segTokens; ++t) {
            if (whisper_full_get_token_id(_ctx, i, t) >= eotToken) {
                continue;
            }
            segment.tokenProbabilitySum += static_cast<double>(whisper_full_get_token_p(_ctx, i, t));
            ++segment.tokenCount;
        }
        segments.push_back(std::move(segment));
    }

    result = resultFromSegments(segments, langTrimmed.isEmpty() ? QStringLiteral("en") : langTrimmed);
    result.inferenceTimeMs = inferenceTimeMs;

    if (!result.success) {
        qCDebug(WhisperEngineLog) << result.errorMessage << "(inferenceTimeMs:" << result.inferenceTimeMs << ")";
        return result;
    }

    qCDebug(WhisperEngineLog) << "Transcribed text:" << result.text << "Confidence:" << result.confidence
                              << "Time(ms):" << result.inferenceTimeMs;
    return result;
}

QString WhisperEngine::backendName() const
{
    return QStringLiteral("whisper.cpp");
}

SttEngineType WhisperEngine::engineType() const
{
    return SttEngineType::Whisper;
}
