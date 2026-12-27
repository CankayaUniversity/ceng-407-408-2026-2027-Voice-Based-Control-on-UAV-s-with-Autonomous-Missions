#pragma once

#include <QtCore/QList>

#include "TrackingTypes.h"

/// \brief Class-aware greedy non-maximum suppression.
namespace NonMaxSuppression {

/// Intersection over union in [0.0, 1.0]; 0 if either rect is empty.
double intersectionOverUnion(const QRectF& a, const QRectF& b);

/// Reduces detections in place to the most confident non-overlapping ones, ordered by descending confidence.
/// Boxes only suppress each other within the same class, and only when their overlap exceeds iouThreshold.
void apply(QList<Detection>& detections, double iouThreshold, qsizetype maxDetections);

}  // namespace NonMaxSuppression
