#pragma once

#include <onnxruntime_cxx_api.h>
#include <optional>
#include <string>
#include <vector>

#include "ObjectDetectorInterface.h"

/// \brief Runs YOLO models with a fixed input size and a raw [1, 4 + classes, anchors] output on ONNX Runtime.
class OnnxYoloDetector final : public ObjectDetectorInterface
{
public:
    OnnxYoloDetector() = default;
    ~OnnxYoloDetector() override = default;

    bool load(const Config& config) override;
    void unload() override;

    bool isLoaded() const override { return _session.has_value(); }

    bool usesGpu() const override { return _usesGpu; }

    QSize inputSize() const override { return _inputSize; }

    bool infer(std::span<const float> input, YoloOutputView& output) override;

    QString errorString() const override { return _errorString; }

private:
    bool _fail(const QString& errorString);
    bool _readInputShape();
    bool _readOutputShape(int classCount);
    void _run(std::span<const float> input);

    std::optional<Ort::Env> _environment;
    std::optional<Ort::Session> _session;
    std::string _inputName;
    std::string _outputName;
    QSize _inputSize;
    int _channelCount = 0;
    int _anchorCount = 0;
    bool _usesGpu = false;
    std::vector<float> _output;
    QString _errorString;
};
