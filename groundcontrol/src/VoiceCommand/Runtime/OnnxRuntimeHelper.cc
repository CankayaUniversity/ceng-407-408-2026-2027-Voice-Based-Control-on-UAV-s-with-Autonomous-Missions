#include "OnnxRuntimeHelper.h"

#include <QtCore/QThread>
#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(OnnxRuntimeHelperLog, "VoiceCommand.OnnxRuntimeHelper")

namespace OnnxRuntimeHelper {

QString runtimeVersion()
{
    return QString::fromStdString(Ort::GetVersionString());
}

QStringList availableExecutionProviders()
{
    QStringList providers;
    const std::vector<std::string> rawProviders = Ort::GetAvailableProviders();
    providers.reserve(static_cast<qsizetype>(rawProviders.size()));
    for (const std::string& ep : rawProviders) {
        providers.append(QString::fromStdString(ep));
    }
    return providers;
}

Ort::SessionOptions createSessionOptions(int threadCount, bool useGpu, QString* activeProviderOut)
{
    Ort::SessionOptions options;

    const int ideal = QThread::idealThreadCount();
    const int resolvedThreads = (threadCount > 0) ? threadCount : std::clamp(ideal > 0 ? (ideal / 2) : 4, 2, 8);
    options.SetIntraOpNumThreads(resolvedThreads);
    options.SetInterOpNumThreads(1);
    options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_EXTENDED);

    QString activeProvider = QStringLiteral("CPUExecutionProvider");

    if (useGpu) {
        const QStringList available = availableExecutionProviders();
        const QStringList preferredGpuProviders = {
            QStringLiteral("CUDAExecutionProvider"),
            QStringLiteral("DmlExecutionProvider"),
            QStringLiteral("ROCMExecutionProvider"),
            QStringLiteral("CoreMLExecutionProvider"),
        };

        bool gpuConfigured = false;
        for (const QString& candidate : preferredGpuProviders) {
            if (!available.contains(candidate)) {
                continue;
            }
            try {
                if (candidate == QStringLiteral("CUDAExecutionProvider")) {
                    OrtCUDAProviderOptions cudaOptions{};
                    options.AppendExecutionProvider_CUDA(cudaOptions);
                } else if (candidate == QStringLiteral("ROCMExecutionProvider")) {
                    OrtROCMProviderOptions rocmOptions{};
                    options.AppendExecutionProvider_ROCM(rocmOptions);
                } else {
                    const std::string providerName = candidate.toStdString();
                    options.AppendExecutionProvider(providerName, std::unordered_map<std::string, std::string>{});
                }
                activeProvider = candidate;
                gpuConfigured = true;
                break;
            } catch (const Ort::Exception& ex) {
                qCWarning(OnnxRuntimeHelperLog)
                    << "Failed to enable" << candidate << "execution provider, continuing fallback:" << ex.what();
            }
        }

        if (!gpuConfigured) {
            qCWarning(OnnxRuntimeHelperLog)
                << "GPU acceleration requested for ONNX Runtime, but no GPU execution provider succeeded. "
                   "Falling back to CPUExecutionProvider. Available providers:"
                << available;
        }
    }

    if (activeProviderOut) {
        *activeProviderOut = activeProvider;
    }
    return options;
}

}  // namespace OnnxRuntimeHelper
