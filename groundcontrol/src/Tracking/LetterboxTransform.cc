#include "LetterboxTransform.h"

#include <algorithm>

LetterboxTransform::LetterboxTransform(const QSize& sourceSize, const QSize& modelSize)
    : _sourceSize(sourceSize), _modelSize(modelSize)
{
    if (sourceSize.isEmpty() || modelSize.isEmpty()) {
        return;
    }

    const double scale = std::min(static_cast<double>(modelSize.width()) / sourceSize.width(),
                                  static_cast<double>(modelSize.height()) / sourceSize.height());
    // Extreme aspect ratios must still cover at least one pixel.
    const int width = std::clamp(qRound(sourceSize.width() * scale), 1, modelSize.width());
    const int height = std::clamp(qRound(sourceSize.height() * scale), 1, modelSize.height());
    _contentRect = QRect((modelSize.width() - width) / 2, (modelSize.height() - height) / 2, width, height);
}

QRectF LetterboxTransform::toNormalizedSource(const QRectF& modelRect) const
{
    if (!isValid()) {
        return QRectF();
    }

    const QRectF content(_contentRect);
    const double left = std::clamp((modelRect.left() - content.left()) / content.width(), 0.0, 1.0);
    const double right = std::clamp((modelRect.right() - content.left()) / content.width(), 0.0, 1.0);
    const double top = std::clamp((modelRect.top() - content.top()) / content.height(), 0.0, 1.0);
    const double bottom = std::clamp((modelRect.bottom() - content.top()) / content.height(), 0.0, 1.0);
    if (right <= left || bottom <= top) {
        return QRectF();
    }
    return QRectF(QPointF(left, top), QPointF(right, bottom));
}
