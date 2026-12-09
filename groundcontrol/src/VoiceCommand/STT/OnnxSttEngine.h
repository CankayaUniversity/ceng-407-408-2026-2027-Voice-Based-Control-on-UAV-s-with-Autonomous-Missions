#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QLoggingCategory>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <cstdint>
#include <memory>
#include <vector>

#include "SpeechToTextInterface.h"

Q_DECLARE_LOGGING_CATEGORY(OnnxSttEngineLog)

/// \brief Supported ONNX offline ASR model families handled via Sherpa-ONNX.
enum class OnnxSttArchitecture : uint8_t
{
    Unknown = 0,
    Whisper = 1,
    SenseVoice = 2,
    Moonshine = 3,
    NemoTransducer = 4,
    NemoCtc = 5,
    ZipformerTransducer = 6,
    ZipformerCtc = 7,
    Paraformer = 8,
    Canary = 9,
};

/// \brief Resolved model files and decoding metadata for an ONNX STT bundle.
struct OnnxSttModelSpec
{
    OnnxSttArchitecture architecture = OnnxSttArchitecture::Unknown;
    QString bundleDir;
    QString tokensPath;
    QString modelPath;            ///< Single-file ASR models (SenseVoice, NemoCtc, ZipformerCtc, Paraformer)
    QString encoderPath;          ///< Multi-file encoder (Whisper, Moonshine, Transducer, Canary)
    QString decoderPath;          ///< Multi-file decoder (Whisper, Transducer, Canary)
    QString joinerPath;           ///< Transducer joiner (NemoTransducer, ZipformerTransducer)
    QString preprocessorPath;     ///< Moonshine preprocessor
    QString uncachedDecoderPath;  ///< Moonshine uncached decoder
    QString cachedDecoderPath;    ///< Moonshine cached decoder
    QString mergedDecoderPath;    ///< Moonshine v2 merged decoder
    QString decodingMethod = QStringLiteral("greedy_search");
    QString modelType;
    QString modelingUnit = QStringLiteral("cjkchar");
    QString bpeVocabPath;
    QString defaultLanguage;
    bool useItn = false;
    int sampleRate = 16000;
    int featureDim = 80;
};

/// \brief Concrete Speech-to-Text backend powered by Sherpa-ONNX C++ API
/// sharing QGC::OnnxRuntime (ADR-0016, ADR-0017).
class OnnxSttEngine final : public SpeechToTextInterface
{
public:
    OnnxSttEngine();
    ~OnnxSttEngine() override;

    OnnxSttEngine(const OnnxSttEngine&) = delete;
    OnnxSttEngine& operator=(const OnnxSttEngine&) = delete;

    bool initialize(const SttConfig& config) override;
    void unload() override;
    bool isLoaded() const override;
    SttConfig config() const override;
    SttResult transcribe(const QByteArray& pcm16kMono) override;
    QString backendName() const override;
    SttEngineType engineType() const override;

    QString activeProvider() const;
    OnnxSttArchitecture activeArchitecture() const;

    /// Resolves a model file or bundle directory into an OnnxSttModelSpec.
    /// Priority 1: manifest.json / stt_manifest.json inside bundle dir.
    /// Priority 2: zero-config filename inspection + tokens.txt.
    static bool resolveModelSpec(const QString& modelPath, OnnxSttModelSpec& outSpec, QString* errorOut = nullptr);

    /// Selects preferred Sherpa-ONNX provider string ("cpu", "cuda", "directml", "coreml")
    /// from compiled ORT execution providers, falling back to "cpu".
    static QString selectPreferredProvider(bool useGpu, const QStringList& availableOrtProviders);

    /// Converts canonical 16 kHz Mono Int16 PCM bytes to normalized [-1.0f, 1.0f] float samples.
    static bool convertPcm16ToFloat(const QByteArray& pcm16kMono, std::vector<float>& outSamples,
                                    QString* errorOut = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};
