#pragma once

#include <QtCore/QMetaType>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <algorithm>
#include <cstdint>

#include "MissionIntent.h"
#include "VehicleStateSnapshot.h"

/// \brief Supported local NLU intent parser engine families.
/// Selected automatically by IntentParserFactory based on the model descriptor/path.
enum class NluEngineType : uint8_t
{
    Deterministic = 0,  ///< Built-in regex/rule baseline (DeterministicMatcher)
    OnnxGliner = 1,     ///< GLiNER2 / GLiNER2.5 via ONNX Runtime C++
    CTranslate2 = 2,    ///< Seq2Seq UAV DSL via CTranslate2 C++
    LlamaCpp = 3,       ///< Tool-Use / Extraction SLM via llama.cpp C++ (.gguf)
    Custom = 4          ///< Custom or mock test backend
};

/// \brief Configuration parameters for initializing and running an NLU intent parser.
struct NluConfig
{
    QString modelPath;  ///< Absolute filesystem path to the model file/directory (empty for built-in)
    QString language = QStringLiteral("en");  ///< Language code ("en", "tr", or "auto")
    int threadCount = 0;                      ///< CPU worker threads (0 = auto-clamped to [2, 8])
    bool useGpu = false;                      ///< Attempt GPU acceleration if supported (falls back to CPU)
    float confidenceThreshold = 0.5f;         ///< Minimum acceptance confidence in [0.0, 1.0]

    /// Resolves effective CPU thread count bounded to preserve QGC telemetry/video headroom.
    int resolvedThreadCount() const
    {
        if (threadCount > 0) {
            return threadCount;
        }
        const int ideal = QThread::idealThreadCount();
        return std::clamp(ideal > 0 ? (ideal / 2) : 4, 2, 8);
    }
};

/// \brief Abstract, thread-agnostic C++ interface for local NLU intent parsers.
class IntentParserInterface
{
public:
    IntentParserInterface() = default;
    virtual ~IntentParserInterface() = default;
    IntentParserInterface(const IntentParserInterface&) = delete;
    IntentParserInterface(IntentParserInterface&&) = delete;
    IntentParserInterface& operator=(const IntentParserInterface&) = delete;
    IntentParserInterface& operator=(IntentParserInterface&&) = delete;

    /// Loads or updates the NLU model in memory according to config.
    /// Default implementation is a no-op for zero-dependency/test parsers.
    virtual bool initialize(const NluConfig& config)
    {
        Q_UNUSED(config);
        return true;
    }

    /// Releases the loaded model and frees associated RAM/VRAM resources.
    virtual void unload() {}

    /// Returns true if a model context is currently ready for inference.
    virtual bool isLoaded() const { return true; }

    /// Returns the active configuration.
    virtual NluConfig config() const { return {}; }

    /// Parses a natural-language transcript into structured mission intents.
    virtual IntentParseResult parse(const QString& transcript, const VehicleStateSnapshot& vehicleState = {}) = 0;

    /// Human-readable backend identifier (e.g. "deterministic", "gliner2-onnx").
    virtual QString backendName() const { return QStringLiteral("custom"); }

    /// Engine family identifier.
    virtual NluEngineType engineType() const { return NluEngineType::Custom; }
};

Q_DECLARE_METATYPE(NluConfig)
