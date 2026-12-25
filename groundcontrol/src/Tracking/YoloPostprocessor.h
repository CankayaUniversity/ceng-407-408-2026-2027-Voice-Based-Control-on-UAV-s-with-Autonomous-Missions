#pragma once

#include <QtCore/QList>
#include <span>
#include <vector>

#include "LetterboxTransform.h"
#include "TrackingParameters.h"
#include "TrackingTypes.h"

/// \brief Non-owning view of a raw YOLO output tensor shaped [1, 4 + classes, anchors].
///
/// Channels 0-3 hold the box as center x, center y, width, height in model input pixels; the rest are class scores.
struct YoloOutputView
{
    std::span<const float> values;
    int channelCount = 0;
    int anchorCount = 0;

    bool isValid() const;
};

/// \brief Turns raw YOLO output into detections in normalized video coordinates.
///
/// Keeps its scratch buffers between calls, so use one instance per thread.
class YoloPostprocessor
{
public:
    struct Config
    {
        float confidenceThreshold = kHighConfidence;
        double iouThreshold = 0.45;
        qsizetype maxDetections = 100;
    };

    YoloPostprocessor() = default;

    explicit YoloPostprocessor(const Config& config) : _config(config) {}

    /// Replaces the contents of detections, ordered by descending confidence.
    /// Returns false, leaving detections empty, if the output shape or transform is invalid.
    bool process(const YoloOutputView& output, const LetterboxTransform& transform, QList<Detection>& detections);

private:
    void _findBestClasses(const YoloOutputView& output);

    Config _config;
    std::vector<float> _bestScores;
    std::vector<int> _bestClasses;
};
