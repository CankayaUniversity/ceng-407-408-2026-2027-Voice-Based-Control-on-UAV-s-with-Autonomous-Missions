#include "FramePreprocessor.h"

#include <QtCore/QScopeGuard>
#include <algorithm>

#include "PixelFormatLayout.h"

namespace {

/// Neutral gray used around the image when the model was trained.
constexpr float kPaddingValue = 114.0f / 255.0f;

/// Fixed-point one for bilinear weights. Two passes over 8-bit samples stay well inside 32 bits.
constexpr int kWeightOne = 256;

/// True if the displayed image has the frame's width and height exchanged.
bool swapsAxes(QtVideo::Rotation rotation)
{
    return rotation == QtVideo::Rotation::Clockwise90 || rotation == QtVideo::Rotation::Clockwise270;
}

/// Each output channel is row[0] * c0 + row[1] * c1 + row[2] * c2 + row[3], for components in [0, 255].
using ColorMatrix = std::array<std::array<float, 4>, 3>;

ColorMatrix identityMatrix(float scale, float offset)
{
    return {{{scale, 0.0f, 0.0f, offset}, {0.0f, scale, 0.0f, offset}, {0.0f, 0.0f, scale, offset}}};
}

ColorMatrix yuvMatrix(QVideoFrameFormat::ColorSpace colorSpace, bool fullRange, int frameHeight)
{
    if (colorSpace == QVideoFrameFormat::ColorSpace_Undefined) {
        // Same fallback as Qt's renderer: HD content is BT.709, SD content is BT.601.
        colorSpace = (frameHeight > 576) ? QVideoFrameFormat::ColorSpace_BT709 : QVideoFrameFormat::ColorSpace_BT601;
    }

    double kr = 0.299;
    double kb = 0.114;
    if (colorSpace == QVideoFrameFormat::ColorSpace_BT709) {
        kr = 0.2126;
        kb = 0.0722;
    } else if (colorSpace == QVideoFrameFormat::ColorSpace_BT2020) {
        kr = 0.2627;
        kb = 0.0593;
    }
    const double kg = 1.0 - kr - kb;

    const double lumaScale = 1.0 / (fullRange ? 255.0 : 219.0);
    const double lumaZero = fullRange ? 0.0 : 16.0;
    const double chromaScale = 1.0 / (fullRange ? 255.0 : 224.0);
    constexpr double kChromaZero = 128.0;

    const double redV = 2.0 * (1.0 - kr) * chromaScale;
    const double greenU = -2.0 * kb * (1.0 - kb) / kg * chromaScale;
    const double greenV = -2.0 * kr * (1.0 - kr) / kg * chromaScale;
    const double blueU = 2.0 * (1.0 - kb) * chromaScale;

    const auto row = [&](double u, double v) -> std::array<float, 4> {
        return {static_cast<float>(lumaScale), static_cast<float>(u), static_cast<float>(v),
                static_cast<float>(-lumaZero * lumaScale - kChromaZero * (u + v))};
    };
    return {{row(0.0, redV), row(greenU, greenV), row(blueU, 0.0)}};
}

ColorMatrix colorMatrixFor(PixelFormatLayout::ColorModel colorModel, const QVideoFrameFormat& format)
{
    const QVideoFrameFormat::ColorRange range = format.colorRange();
    switch (colorModel) {
        case PixelFormatLayout::ColorModel::Yuv:
            return yuvMatrix(format.colorSpace(), range == QVideoFrameFormat::ColorRange_Full, format.frameHeight());
        case PixelFormatLayout::ColorModel::Gray:
            if (range == QVideoFrameFormat::ColorRange_Video) {
                return identityMatrix(1.0f / 219.0f, -16.0f / 219.0f);
            }
            break;
        case PixelFormatLayout::ColorModel::Rgb:
            break;
    }
    return identityMatrix(1.0f / 255.0f, 0.0f);
}

}  // namespace

FramePreprocessor::FramePreprocessor(const QSize& modelSize) : _modelSize(modelSize.expandedTo(QSize(0, 0)))
{
    _tensor.resize(3 * static_cast<size_t>(_modelSize.width()) * static_cast<size_t>(_modelSize.height()));
}

bool FramePreprocessor::process(const QVideoFrame& frame)
{
    _error = Error::None;
    _errorString.clear();

    const QVideoFrameFormat format = frame.surfaceFormat();
    const QRect viewport = format.viewport().intersected(QRect(QPoint(0, 0), format.frameSize()));
    if (!frame.isValid() || viewport.isEmpty()) {
        return _fail(Error::InvalidFrame, QStringLiteral("Video frame is empty"));
    }

    const std::optional<PixelFormatLayout> layout = PixelFormatLayout::forFormat(format.pixelFormat());
    if (!layout) {
        return _fail(Error::UnsupportedFormat, QStringLiteral("Unsupported video pixel format: %1")
                                                   .arg(QVideoFrameFormat::pixelFormatToString(format.pixelFormat())));
    }

    _transform =
        LetterboxTransform(swapsAxes(frame.rotation()) ? viewport.size().transposed() : viewport.size(), _modelSize);
    if (!_transform.isValid()) {
        return _fail(Error::InvalidLayout, QStringLiteral("Model input size is empty"));
    }

    QVideoFrame mappedFrame(frame);
    if (!mappedFrame.map(QVideoFrame::ReadOnly)) {
        return _fail(Error::NotCpuReadable, QStringLiteral("Video frame is not readable from CPU memory"));
    }
    const auto unmapGuard = qScopeGuard([&mappedFrame]() { mappedFrame.unmap(); });

    if (!_prepareSamplers(mappedFrame, *layout, viewport)) {
        return _fail(Error::InvalidLayout, QStringLiteral("Video frame data is too small for %1x%2 %3")
                                               .arg(format.frameWidth())
                                               .arg(format.frameHeight())
                                               .arg(QVideoFrameFormat::pixelFormatToString(format.pixelFormat())));
    }

    if (_paddedContentRect != _transform.contentRect()) {
        _fillPadding();
    }
    _convert(colorMatrixFor(layout->colorModel, format));
    return true;
}

bool FramePreprocessor::_fail(Error error, const QString& errorString)
{
    _error = error;
    _errorString = errorString;
    return false;
}

bool FramePreprocessor::_prepareSamplers(const QVideoFrame& frame, const PixelFormatLayout& layout,
                                         const QRect& viewport)
{
    const QtVideo::Rotation rotation = frame.rotation();
    const bool quarterTurn = swapsAxes(rotation);
    const bool columnsReversed =
        (rotation == QtVideo::Rotation::Clockwise90 || rotation == QtVideo::Rotation::Clockwise180) != frame.mirrored();
    const bool rowsReversed =
        rotation == QtVideo::Rotation::Clockwise180 || rotation == QtVideo::Rotation::Clockwise270;
    const QRect content = _transform.contentRect();

    for (size_t i = 0; i < _samplers.size(); ++i) {
        const PixelFormatLayout::Component& component = layout.components[i];
        if (component.plane >= frame.planeCount() || !frame.bits(component.plane)) {
            return false;
        }

        // Odd sizes round chroma up, but some producers round down; use what is really there and never read past it.
        const auto availableSamples = [](int frameLength, int shift, qsizetype stored) {
            const int minimum = std::max(frameLength >> shift, 1);
            const int expected = (frameLength + (1 << shift) - 1) >> shift;
            return (stored < minimum) ? 0 : static_cast<int>(std::min<qsizetype>(expected, stored));
        };
        const qsizetype stride = frame.bytesPerLine(component.plane);
        if (stride <= component.byteOffset) {
            return false;
        }
        const qsizetype storedColumns = (stride - component.byteOffset - 1) / component.byteStep + 1;
        const int columnCount = availableSamples(frame.width(), component.horizontalShift, storedColumns);
        // The last row may legitimately end right after its final sample.
        const qsizetype rowBytes = component.byteOffset + (columnCount - 1) * qsizetype(component.byteStep) + 1;
        const qsizetype mappedBytes = frame.mappedBytes(component.plane);
        const qsizetype storedRows = (mappedBytes < rowBytes) ? 0 : (mappedBytes - rowBytes) / stride + 1;
        const int rowCount = availableSamples(frame.height(), component.verticalShift, storedRows);
        if (columnCount == 0 || rowCount == 0) {
            return false;
        }

        // With a quarter turn, moving along an output row walks down a source column and vice versa.
        ComponentSampler& sampler = _samplers[i];
        sampler.data = frame.bits(component.plane) + component.byteOffset;
        std::vector<Tap>& horizontalTaps = quarterTurn ? sampler.rows : sampler.columns;
        std::vector<Tap>& verticalTaps = quarterTurn ? sampler.columns : sampler.rows;
        _buildTaps(horizontalTaps, quarterTurn ? content.height() : content.width(), viewport.x(), viewport.width(),
                   component.horizontalShift, columnCount, component.byteStep,
                   quarterTurn ? rowsReversed : columnsReversed);
        _buildTaps(verticalTaps, quarterTurn ? content.width() : content.height(), viewport.y(), viewport.height(),
                   component.verticalShift, rowCount, stride, quarterTurn ? columnsReversed : rowsReversed);
    }
    return true;
}

void FramePreprocessor::_buildTaps(std::vector<Tap>& taps, int tapCount, int sourceStart, int sourceLength,
                                   int subsamplingShift, int sampleCount, qsizetype byteStep, bool reversed)
{
    taps.resize(static_cast<size_t>(tapCount));
    const double scale = static_cast<double>(sourceLength) / tapCount;
    for (int i = 0; i < tapCount; ++i) {
        // Pixel centers map to pixel centers, hence the half-pixel shifts.
        const int position = reversed ? (tapCount - 1 - i) : i;
        const double sourceCenter = sourceStart + (position + 0.5) * scale;
        const double sample =
            std::clamp(sourceCenter / (1 << subsamplingShift) - 0.5, 0.0, static_cast<double>(sampleCount - 1));
        const int first = static_cast<int>(sample);
        const int second = std::min(first + 1, sampleCount - 1);
        taps[static_cast<size_t>(i)] = {first * byteStep, second * byteStep, qRound((sample - first) * kWeightOne)};
    }
}

void FramePreprocessor::_fillPadding()
{
    std::fill(_tensor.begin(), _tensor.end(), kPaddingValue);
    _paddedContentRect = _transform.contentRect();
}

void FramePreprocessor::_convert(const ColorMatrix& colorMatrix)
{
    const QRect content = _transform.contentRect();
    const size_t stride = static_cast<size_t>(_modelSize.width());
    const size_t planeSize = stride * static_cast<size_t>(_modelSize.height());
    const size_t columnCount = static_cast<size_t>(content.width());
    constexpr float kSampleScale = 1.0f / (kWeightOne * kWeightOne);

    for (size_t row = 0; row < static_cast<size_t>(content.height()); ++row) {
        float* const red = _tensor.data() + (static_cast<size_t>(content.y()) + row) * stride + content.x();
        float* const green = red + planeSize;
        float* const blue = green + planeSize;

        std::array<const uchar*, 3> row0;
        std::array<const uchar*, 3> row1;
        std::array<int, 3> rowWeight1;
        for (size_t i = 0; i < _samplers.size(); ++i) {
            const Tap& tap = _samplers[i].rows[row];
            row0[i] = _samplers[i].data + tap.offset0;
            row1[i] = _samplers[i].data + tap.offset1;
            rowWeight1[i] = tap.weight1;
        }

        for (size_t column = 0; column < columnCount; ++column) {
            std::array<float, 3> value;
            for (size_t i = 0; i < value.size(); ++i) {
                const Tap& tap = _samplers[i].columns[column];
                const int weight0 = kWeightOne - tap.weight1;
                const int upper = row0[i][tap.offset0] * weight0 + row0[i][tap.offset1] * tap.weight1;
                const int lower = row1[i][tap.offset0] * weight0 + row1[i][tap.offset1] * tap.weight1;
                value[i] =
                    static_cast<float>(upper * (kWeightOne - rowWeight1[i]) + lower * rowWeight1[i]) * kSampleScale;
            }
            const auto channel = [&value](const std::array<float, 4>& m) {
                return std::clamp(m[0] * value[0] + m[1] * value[1] + m[2] * value[2] + m[3], 0.0f, 1.0f);
            };
            red[column] = channel(colorMatrix[0]);
            green[column] = channel(colorMatrix[1]);
            blue[column] = channel(colorMatrix[2]);
        }
    }
}
