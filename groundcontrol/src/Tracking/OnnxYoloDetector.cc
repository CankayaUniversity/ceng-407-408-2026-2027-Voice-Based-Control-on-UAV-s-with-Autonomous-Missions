#include "OnnxYoloDetector.h"

#include <QtCore/QFile>
#include <QtCore/QStringList>
#include <array>
#include <exception>
#include <limits>
#include <onnxruntime_session_options_config_keys.h>

#include "QGCLoggingCategory.h"
#include "Runtime/OnnxRuntimeHelper.h"

QGC_LOGGING_CATEGORY(OnnxYoloDetectorLog, "Tracking.OnnxYoloDetector")

namespace {

constexpr int64_t kColorChannelCount = 3;
constexpr int64_t kBoxChannelCount = 4;
constexpr int64_t kMaxDimension = 1 << 20;  // Keeps the element counts of a damaged model far from overflowing

QString shapeToString(const std::vector<int64_t>& shape)
{
    QStringList dimensions;
    for (const int64_t dimension : shape) {
        dimensions.append(dimension < 0 ? QStringLiteral("?") : QString::number(dimension));
    }
    return QStringLiteral("[%1]").arg(dimensions.join(QStringLiteral(", ")));
}

bool isUsableDimension(int64_t dimension)
{
    return dimension > 0 && dimension <= kMaxDimension;
}

}  // namespace

bool OnnxYoloDetector::load(const Config& config)
{
    unload();
    _errorString.clear();

    // Loading from memory keeps non-ASCII paths working on every platform.
    QFile file(config.modelPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return _fail(QStringLiteral("Cannot read model %1: %2").arg(config.modelPath, file.errorString()));
    }
    const QByteArray modelData = file.readAll();
    if (modelData.isEmpty()) {
        return _fail(QStringLiteral("Model %1 is empty").arg(config.modelPath));
    }

    try {
        if (!_environment) {
            _environment.emplace(ORT_LOGGING_LEVEL_WARNING, "QgcTracking");
        }
        QString provider;
        Ort::SessionOptions options =
            OnnxRuntimeHelper::createSessionOptions(config.threadCount, config.useGpu, &provider);
        if (config.useGpu && provider == QStringLiteral("CPUExecutionProvider")) {
            return _fail(QStringLiteral("ONNX Runtime cannot use a GPU"));
        }
        // By default idle threads keep spinning after a run. Detection pauses between frames, so that would burn CPU
        // time that video decoding and speech recognition need.
        options.AddConfigEntry(kOrtSessionOptionsConfigForceSpinningStop, "1");
        _session.emplace(*_environment, modelData.constData(), static_cast<size_t>(modelData.size()), options);

        if (!_readInputShape() || !_readOutputShape(config.classCount)) {
            return false;
        }

        // The first run allocates internal buffers. Doing it here keeps the first live frame fast and rejects models
        // that load but cannot run. On a GPU it also prepares the GPU code and finds missing GPU libraries.
        _output.resize(static_cast<size_t>(_channelCount) * static_cast<size_t>(_anchorCount));
        const std::vector<float> blankImage(static_cast<size_t>(kColorChannelCount) * _inputSize.width() *
                                            _inputSize.height());
        _run(blankImage);
        _usesGpu = config.useGpu;
    } catch (const std::exception& exception) {
        return _fail(
            QStringLiteral("Cannot load model %1: %2").arg(config.modelPath, QString::fromUtf8(exception.what())));
    }

    qCDebug(OnnxYoloDetectorLog) << "Loaded" << config.modelPath << "input" << _inputSize << "classes"
                                 << config.classCount << "anchors" << _anchorCount << "threads" << config.threadCount
                                 << "GPU" << _usesGpu;
    return true;
}

void OnnxYoloDetector::unload()
{
    _session.reset();
    _inputName.clear();
    _outputName.clear();
    _inputSize = QSize();
    _channelCount = 0;
    _anchorCount = 0;
    _usesGpu = false;
    _output = std::vector<float>();
}

bool OnnxYoloDetector::infer(std::span<const float> input, YoloOutputView& output)
{
    output = YoloOutputView();
    if (!_session) {
        _errorString = QStringLiteral("No model is loaded");
        return false;
    }
    const size_t expectedSize = static_cast<size_t>(kColorChannelCount) * _inputSize.width() * _inputSize.height();
    if (input.size() != expectedSize) {
        _errorString =
            QStringLiteral("Model input needs %1 values, but %2 were given").arg(expectedSize).arg(input.size());
        return false;
    }

    try {
        _run(input);
    } catch (const std::exception& exception) {
        // The model stays loaded: a single failed run does not make it unusable.
        _errorString = QStringLiteral("Inference failed: %1").arg(QString::fromUtf8(exception.what()));
        return false;
    }
    output = {_output, _channelCount, _anchorCount};
    return true;
}

bool OnnxYoloDetector::_fail(const QString& errorString)
{
    unload();
    _errorString = errorString;
    return false;
}

bool OnnxYoloDetector::_readInputShape()
{
    if (_session->GetInputCount() != 1) {
        return _fail(QStringLiteral("Model must have exactly one input, but has %1").arg(_session->GetInputCount()));
    }

    const Ort::TypeInfo typeInfo = _session->GetInputTypeInfo(0);
    if (typeInfo.GetONNXType() != ONNX_TYPE_TENSOR) {
        return _fail(QStringLiteral("Model input is not a tensor"));
    }
    const auto tensorInfo = typeInfo.GetTensorTypeAndShapeInfo();
    const std::vector<int64_t> shape = tensorInfo.GetShape();
    if (tensorInfo.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || shape.size() != 4 || shape[0] != 1 ||
        shape[1] != kColorChannelCount || !isUsableDimension(shape[2]) || !isUsableDimension(shape[3]) ||
        shape[2] * shape[3] > std::numeric_limits<int>::max()) {
        return _fail(QStringLiteral("Unsupported model input %1, expected a float tensor [1, 3, height, width]")
                         .arg(shapeToString(shape)));
    }

    const Ort::AllocatorWithDefaultOptions allocator;
    _inputName = _session->GetInputNameAllocated(0, allocator).get();
    _inputSize = QSize(static_cast<int>(shape[3]), static_cast<int>(shape[2]));
    return true;
}

bool OnnxYoloDetector::_readOutputShape(int classCount)
{
    if (_session->GetOutputCount() != 1) {
        return _fail(QStringLiteral("Model must have exactly one output, but has %1").arg(_session->GetOutputCount()));
    }

    const Ort::TypeInfo typeInfo = _session->GetOutputTypeInfo(0);
    if (typeInfo.GetONNXType() != ONNX_TYPE_TENSOR) {
        return _fail(QStringLiteral("Model output is not a tensor"));
    }
    const auto tensorInfo = typeInfo.GetTensorTypeAndShapeInfo();
    const std::vector<int64_t> shape = tensorInfo.GetShape();
    if (tensorInfo.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || shape.size() != 3 || shape[0] != 1 ||
        !isUsableDimension(shape[1]) || !isUsableDimension(shape[2]) || shape[1] <= kBoxChannelCount) {
        return _fail(QStringLiteral("Unsupported model output %1, expected a float tensor [1, 4 + classes, anchors]")
                         .arg(shapeToString(shape)));
    }
    if (shape[1] - kBoxChannelCount != classCount) {
        return _fail(QStringLiteral("Model output %1 has %2 classes, but the label file has %3")
                         .arg(shapeToString(shape))
                         .arg(shape[1] - kBoxChannelCount)
                         .arg(classCount));
    }

    const Ort::AllocatorWithDefaultOptions allocator;
    _outputName = _session->GetOutputNameAllocated(0, allocator).get();
    _channelCount = static_cast<int>(shape[1]);
    _anchorCount = static_cast<int>(shape[2]);
    return true;
}

void OnnxYoloDetector::_run(std::span<const float> input)
{
    const std::array<int64_t, 4> inputShape = {1, kColorChannelCount, _inputSize.height(), _inputSize.width()};
    const std::array<int64_t, 3> outputShape = {1, _channelCount, _anchorCount};
    const Ort::MemoryInfo memoryInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    // The API takes a mutable pointer for both directions, but never writes to an input tensor.
    const Ort::Value inputTensor = Ort::Value::CreateTensor<float>(memoryInfo, const_cast<float*>(input.data()),
                                                                   input.size(), inputShape.data(), inputShape.size());
    Ort::Value outputTensor = Ort::Value::CreateTensor<float>(memoryInfo, _output.data(), _output.size(),
                                                              outputShape.data(), outputShape.size());

    const char* const inputName = _inputName.c_str();
    const char* const outputName = _outputName.c_str();
    _session->Run(Ort::RunOptions{nullptr}, &inputName, &inputTensor, 1, &outputName, &outputTensor, 1);
}
