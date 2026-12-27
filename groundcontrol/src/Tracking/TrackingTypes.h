#pragma once

#include <QtCore/QRectF>

/// \brief One detected object.
struct Detection
{
    int classId = -1;         ///< Index into the model's label list
    float confidence = 0.0f;  ///< Class score in [0.0, 1.0]
    QRectF rect;              ///< Model input pixels while decoding, normalized [0.0, 1.0] video coordinates in results
};

/// \brief One object that is followed from frame to frame.
struct TrackedObject
{
    int id = 0;               ///< Positive, never used for another object while the application runs
    int classId = -1;         ///< Index into the model's label list
    float confidence = 0.0f;  ///< Smoothed class score in [0.0, 1.0]
    QRectF rect;              ///< Normalized [0.0, 1.0] video coordinates, predicted while the object is not detected
    bool lost = false;        ///< Not detected for a while, but still remembered
};
