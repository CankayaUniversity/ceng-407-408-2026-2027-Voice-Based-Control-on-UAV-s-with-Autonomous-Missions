#pragma once

#include <QtCore/QRectF>

/// \brief One detected object.
struct Detection
{
    int classId = -1;         ///< Index into the model's label list
    float confidence = 0.0f;  ///< Class score in [0.0, 1.0]
    QRectF rect;              ///< Model input pixels while decoding, normalized [0.0, 1.0] video coordinates in results
};
