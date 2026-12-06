#pragma once

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <onnxruntime_cxx_api.h>

namespace OnnxRuntimeHelper {

/// Returns the linked ONNX Runtime library version string.
QString runtimeVersion();

/// Returns all execution providers compiled into the linked ONNX Runtime library.
QStringList availableExecutionProviders();

/// Creates configured SessionOptions with CPU default and optional GPU EP fallback.
/// If activeProviderOut is non-null, it is populated with the selected provider name.
Ort::SessionOptions createSessionOptions(int threadCount = 0, bool useGpu = false,
                                         QString* activeProviderOut = nullptr);

}  // namespace OnnxRuntimeHelper
