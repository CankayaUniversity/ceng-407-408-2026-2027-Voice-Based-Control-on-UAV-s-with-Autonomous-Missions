#include "YoloPostprocessor.h"

#include <algorithm>
#include <cmath>

#include "NonMaxSuppression.h"

namespace {

constexpr int kBoxChannelCount = 4;

}  // namespace

bool YoloOutputView::isValid() const
{
    return channelCount > kBoxChannelCount && anchorCount > 0 &&
           values.size() == static_cast<size_t>(channelCount) * static_cast<size_t>(anchorCount);
}

bool YoloPostprocessor::process(const YoloOutputView& output, const LetterboxTransform& transform,
                                QList<Detection>& detections)
{
    detections.clear();
    if (!output.isValid() || !transform.isValid()) {
        return false;
    }

    _findBestClasses(output);

    const size_t anchorCount = static_cast<size_t>(output.anchorCount);
    const float* const centerX = output.values.data();
    const float* const centerY = centerX + anchorCount;
    const float* const width = centerY + anchorCount;
    const float* const height = width + anchorCount;
    for (size_t i = 0; i < anchorCount; ++i) {
        if (_bestScores[i] < _config.confidenceThreshold) {
            continue;
        }
        if (!std::isfinite(centerX[i]) || !std::isfinite(centerY[i]) || !std::isfinite(width[i]) ||
            !std::isfinite(height[i]) || width[i] <= 0.0f || height[i] <= 0.0f) {
            continue;
        }

        Detection detection;
        detection.classId = _bestClasses[i];
        detection.confidence = _bestScores[i];
        detection.rect =
            QRectF(centerX[i] - width[i] / 2.0, centerY[i] - height[i] / 2.0, double(width[i]), double(height[i]));
        detections.append(detection);
    }

    // Suppress before clipping: clipping at the frame edge would distort the overlap ratios.
    NonMaxSuppression::apply(detections, _config.iouThreshold, _config.maxDetections);

    for (Detection& detection : detections) {
        detection.rect = transform.toNormalizedSource(detection.rect);
    }
    detections.removeIf([](const Detection& detection) { return detection.rect.isEmpty(); });
    return true;
}

void YoloPostprocessor::_findBestClasses(const YoloOutputView& output)
{
    const size_t anchorCount = static_cast<size_t>(output.anchorCount);
    _bestScores.assign(anchorCount, 0.0f);
    _bestClasses.assign(anchorCount, -1);

    // Walk one class row at a time to follow the tensor's memory layout. NaN scores never compare greater.
    const float* scores = output.values.data() + kBoxChannelCount * anchorCount;
    const int classCount = output.channelCount - kBoxChannelCount;
    for (int classId = 0; classId < classCount; ++classId, scores += anchorCount) {
        for (size_t i = 0; i < anchorCount; ++i) {
            if (scores[i] > _bestScores[i]) {
                _bestScores[i] = scores[i];
                _bestClasses[i] = classId;
            }
        }
    }
}
