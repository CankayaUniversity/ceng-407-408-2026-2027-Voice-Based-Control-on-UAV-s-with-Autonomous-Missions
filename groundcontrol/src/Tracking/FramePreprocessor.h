#pragma once

#include <QtCore/QRect>
#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtMultimedia/QVideoFrame>
#include <array>
#include <span>
#include <vector>

#include "LetterboxTransform.h"

struct PixelFormatLayout;

/// \brief Converts video frames into letterboxed model input.
///
/// The result is a planar RGB float tensor shaped [1, 3, height, width] with values in [0.0, 1.0]. Color conversion and
/// bilinear scaling happen in one pass straight from the mapped frame. The frame's viewport, rotation and mirroring are
/// applied, so the model sees the image exactly as it is displayed.
///
/// Buffers are reused between calls, so use one instance per thread.
class FramePreprocessor
{
public:
    enum class Error
    {
        None,
        InvalidFrame,       ///< The frame is null or empty
        UnsupportedFormat,  ///< The pixel format cannot be converted
        NotCpuReadable,     ///< The frame lives in GPU memory or could not be mapped
        InvalidLayout,      ///< The mapped planes are smaller than the frame size requires
    };

    explicit FramePreprocessor(const QSize& modelSize);

    /// Returns false and sets error() on failure; tensor() and transform() are then meaningless.
    bool process(const QVideoFrame& frame);

    Error error() const { return _error; }

    /// Human-readable description of error(), empty if there is none.
    QString errorString() const { return _errorString; }

    std::span<const float> tensor() const { return _tensor; }

    /// Mapping from model input back to the displayed frame.
    const LetterboxTransform& transform() const { return _transform; }

private:
    /// One bilinear sample position along an axis: two byte offsets and the weight of the second one.
    struct Tap
    {
        qsizetype offset0 = 0;
        qsizetype offset1 = 0;
        int weight1 = 0;
    };

    struct ComponentSampler
    {
        const uchar* data = nullptr;
        std::vector<Tap> columns;
        std::vector<Tap> rows;
    };

    bool _fail(Error error, const QString& errorString);
    bool _prepareSamplers(const QVideoFrame& frame, const PixelFormatLayout& layout, const QRect& viewport);
    void _fillPadding();
    void _convert(const std::array<std::array<float, 4>, 3>& colorMatrix);

    static void _buildTaps(std::vector<Tap>& taps, int tapCount, int sourceStart, int sourceLength,
                           int subsamplingShift, int sampleCount, qsizetype byteStep, bool reversed);

    QSize _modelSize;
    LetterboxTransform _transform;
    QRect _paddedContentRect;  ///< Content area that the current padding in _tensor surrounds
    std::vector<float> _tensor;
    std::array<ComponentSampler, 3> _samplers;
    Error _error = Error::None;
    QString _errorString;
};
