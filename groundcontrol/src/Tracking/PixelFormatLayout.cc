#include "PixelFormatLayout.h"

namespace {

using ColorModel = PixelFormatLayout::ColorModel;

PixelFormatLayout packedRgb(int redOffset, int greenOffset, int blueOffset)
{
    return {ColorModel::Rgb, {{{0, redOffset, 4}, {0, greenOffset, 4}, {0, blueOffset, 4}}}};
}

PixelFormatLayout planarYuv(int planeU, int planeV, int chromaVerticalShift)
{
    return {ColorModel::Yuv,
            {{{0, 0, 1}, {planeU, 0, 1, 1, chromaVerticalShift}, {planeV, 0, 1, 1, chromaVerticalShift}}}};
}

PixelFormatLayout semiPlanarYuv(int offsetU, int offsetV)
{
    return {ColorModel::Yuv, {{{0, 0, 1}, {1, offsetU, 2, 1, 1}, {1, offsetV, 2, 1, 1}}}};
}

PixelFormatLayout packedYuv422(int offsetY, int offsetU, int offsetV)
{
    return {ColorModel::Yuv, {{{0, offsetY, 2}, {0, offsetU, 4, 1, 0}, {0, offsetV, 4, 1, 0}}}};
}

PixelFormatLayout gray(int byteOffset, int byteStep)
{
    const PixelFormatLayout::Component luma{0, byteOffset, byteStep};
    return {ColorModel::Gray, {{luma, luma, luma}}};
}

}  // namespace

std::optional<PixelFormatLayout> PixelFormatLayout::forFormat(QVideoFrameFormat::PixelFormat format)
{
    switch (format) {
        case QVideoFrameFormat::Format_ARGB8888:
        case QVideoFrameFormat::Format_ARGB8888_Premultiplied:
        case QVideoFrameFormat::Format_XRGB8888:
            return packedRgb(1, 2, 3);
        case QVideoFrameFormat::Format_BGRA8888:
        case QVideoFrameFormat::Format_BGRA8888_Premultiplied:
        case QVideoFrameFormat::Format_BGRX8888:
            return packedRgb(2, 1, 0);
        case QVideoFrameFormat::Format_ABGR8888:
        case QVideoFrameFormat::Format_XBGR8888:
            return packedRgb(3, 2, 1);
        case QVideoFrameFormat::Format_RGBA8888:
        case QVideoFrameFormat::Format_RGBX8888:
            return packedRgb(0, 1, 2);
        case QVideoFrameFormat::Format_AYUV:
        case QVideoFrameFormat::Format_AYUV_Premultiplied:
            return PixelFormatLayout{ColorModel::Yuv, {{{0, 1, 4}, {0, 2, 4}, {0, 3, 4}}}};
        case QVideoFrameFormat::Format_YUV420P:
            return planarYuv(1, 2, 1);
        case QVideoFrameFormat::Format_YV12:
            return planarYuv(2, 1, 1);
        case QVideoFrameFormat::Format_YUV422P:
            return planarYuv(1, 2, 0);
        case QVideoFrameFormat::Format_NV12:
            return semiPlanarYuv(0, 1);
        case QVideoFrameFormat::Format_NV21:
            return semiPlanarYuv(1, 0);
        case QVideoFrameFormat::Format_YUYV:
            return packedYuv422(0, 1, 3);
        case QVideoFrameFormat::Format_UYVY:
            return packedYuv422(1, 0, 2);
        case QVideoFrameFormat::Format_P010:
        case QVideoFrameFormat::Format_P016:
            // Samples are MSB-aligned, so the high byte is the 8-bit equivalent.
            return PixelFormatLayout{ColorModel::Yuv, {{{0, 1, 2}, {1, 1, 4, 1, 1}, {1, 3, 4, 1, 1}}}};
        case QVideoFrameFormat::Format_Y8:
            return gray(0, 1);
        case QVideoFrameFormat::Format_Y16:
            return gray(1, 2);
        default:
            return std::nullopt;
    }
}
