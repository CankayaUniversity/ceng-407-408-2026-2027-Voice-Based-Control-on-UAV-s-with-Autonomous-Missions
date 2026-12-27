#include "NonMaxSuppression.h"

#include <algorithm>

namespace NonMaxSuppression {

double intersectionOverUnion(const QRectF& a, const QRectF& b)
{
    if (a.isEmpty() || b.isEmpty()) {
        return 0.0;
    }

    const double width = std::min(a.right(), b.right()) - std::max(a.left(), b.left());
    const double height = std::min(a.bottom(), b.bottom()) - std::max(a.top(), b.top());
    if (width <= 0.0 || height <= 0.0) {
        return 0.0;
    }

    const double intersection = width * height;
    return intersection / (a.width() * a.height() + b.width() * b.height() - intersection);
}

void apply(QList<Detection>& detections, double iouThreshold, qsizetype maxDetections)
{
    // Stable so that equal scores keep the model's order and results do not flicker between frames.
    std::stable_sort(detections.begin(), detections.end(),
                     [](const Detection& a, const Detection& b) { return a.confidence > b.confidence; });

    // Survivors are compacted into the front of the list, so no second buffer is needed.
    qsizetype keptCount = 0;
    for (qsizetype i = 0; i < detections.size() && keptCount < maxDetections; ++i) {
        const Detection candidate = detections.at(i);
        const auto keptEnd = detections.cbegin() + keptCount;
        const bool suppressed = std::any_of(detections.cbegin(), keptEnd, [&](const Detection& kept) {
            return kept.classId == candidate.classId && intersectionOverUnion(kept.rect, candidate.rect) > iouThreshold;
        });
        if (!suppressed) {
            detections[keptCount++] = candidate;
        }
    }
    detections.resize(keptCount);
}

}  // namespace NonMaxSuppression
