#pragma once

#include <QtCore/QRect>
#include <QtCore/QRectF>
#include <QtCore/QSize>

/// \brief Aspect-ratio preserving mapping between a video frame and a fixed-size model input.
///
/// The frame is scaled to fit and centered inside the model input; the remaining area is padding.
/// contentRect() is the single source of truth for that placement, so resampling and box mapping cannot disagree.
class LetterboxTransform
{
public:
    LetterboxTransform() = default;
    LetterboxTransform(const QSize& sourceSize, const QSize& modelSize);

    /// False if either size was empty.
    bool isValid() const { return _contentRect.isValid(); }

    QSize sourceSize() const { return _sourceSize; }

    QSize modelSize() const { return _modelSize; }

    /// Area of the model input covered by the video frame, in model input pixels.
    QRect contentRect() const { return _contentRect; }

    /// Maps a rect in model input pixels to normalized [0.0, 1.0] video coordinates, clipped to the frame.
    /// Returns an empty rect if nothing of it lies inside the frame.
    QRectF toNormalizedSource(const QRectF& modelRect) const;

private:
    QSize _sourceSize;
    QSize _modelSize;
    QRect _contentRect;
};
