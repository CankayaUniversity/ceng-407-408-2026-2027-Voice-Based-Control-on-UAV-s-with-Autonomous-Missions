#include "TestVideoFrame.h"

#include <array>

namespace {

constexpr char kGarbage = '\xFF';

struct Yuv
{
    int y = 0;
    int u = 0;
    int v = 0;
};

Yuv toYuv(const QColor& color, const QVideoFrameFormat& format)
{
    double kr = 0.299;
    double kb = 0.114;
    if (format.colorSpace() == QVideoFrameFormat::ColorSpace_BT709) {
        kr = 0.2126;
        kb = 0.0722;
    } else if (format.colorSpace() == QVideoFrameFormat::ColorSpace_BT2020) {
        kr = 0.2627;
        kb = 0.0593;
    }
    const double luma = kr * color.redF() + (1.0 - kr - kb) * color.greenF() + kb * color.blueF();
    const double u = (color.blueF() - luma) / (2.0 * (1.0 - kb));
    const double v = (color.redF() - luma) / (2.0 * (1.0 - kr));
    if (format.colorRange() == QVideoFrameFormat::ColorRange_Full) {
        return {qRound(255.0 * luma), qBound(0, qRound(128.0 + 255.0 * u), 255),
                qBound(0, qRound(128.0 + 255.0 * v), 255)};
    }
    return {qRound(16.0 + 219.0 * luma), qRound(128.0 + 224.0 * u), qRound(128.0 + 224.0 * v)};
}

}  // namespace

QAbstractVideoBuffer::MapData TestVideoBuffer::map(QVideoFrame::MapMode)
{
    MapData mapData;
    mapData.planeCount = static_cast<int>(_planes.size());
    for (int i = 0; i < mapData.planeCount; ++i) {
        mapData.data[i] = reinterpret_cast<uchar*>(_planes[i].data.data());
        mapData.bytesPerLine[i] = _planes[i].bytesPerLine;
        mapData.dataSize[i] = static_cast<int>(_planes[i].data.size());
    }
    return mapData;
}

QList<TestVideoBuffer::Plane> TestFrameSource::encode() const
{
    const int width = format.frameWidth();
    const int height = format.frameHeight();
    const int chromaWidth = (width + 1) / 2;
    const int chromaHeight = (height + 1) / 2;

    QList<TestVideoBuffer::Plane> planes;
    const auto addPlane = [&](int rowBytes, int rowCount) {
        const int stride = rowBytes + rowPadding;
        planes.append({QByteArray(stride * (rowCount - 1) + rowBytes, kGarbage), stride});
    };
    const auto put = [&](int plane, int row, int byte, int value) {
        planes[plane].data[row * planes[plane].bytesPerLine + byte] = static_cast<char>(value);
    };
    const auto forEachPixel = [&](const auto& write) {
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                write(x, y, colorAt(x, y));
            }
        }
    };
    const auto packedRgb = [&](const std::array<int, 3>& offsets) {
        addPlane(width * 4, height);
        forEachPixel([&](int x, int y, const QColor& color) {
            put(0, y, x * 4 + offsets[0], color.red());
            put(0, y, x * 4 + offsets[1], color.green());
            put(0, y, x * 4 + offsets[2], color.blue());
        });
    };
    const auto planarYuv = [&](int planeU, int planeV, bool halfHeight) {
        addPlane(width, height);
        addPlane(chromaWidth, halfHeight ? chromaHeight : height);
        addPlane(chromaWidth, halfHeight ? chromaHeight : height);
        forEachPixel([&](int x, int y, const QColor& color) {
            const Yuv yuv = toYuv(color, format);
            const int chromaRow = halfHeight ? y / 2 : y;
            put(0, y, x, yuv.y);
            put(planeU, chromaRow, x / 2, yuv.u);
            put(planeV, chromaRow, x / 2, yuv.v);
        });
    };
    const auto semiPlanarYuv = [&](int offsetU, int offsetV) {
        addPlane(width, height);
        addPlane(chromaWidth * 2, chromaHeight);
        forEachPixel([&](int x, int y, const QColor& color) {
            const Yuv yuv = toYuv(color, format);
            put(0, y, x, yuv.y);
            put(1, y / 2, x / 2 * 2 + offsetU, yuv.u);
            put(1, y / 2, x / 2 * 2 + offsetV, yuv.v);
        });
    };
    const auto packedYuv422 = [&](int offsetY, int offsetU, int offsetV) {
        addPlane(chromaWidth * 4, height);
        forEachPixel([&](int x, int y, const QColor& color) {
            const Yuv yuv = toYuv(color, format);
            put(0, y, x * 2 + offsetY, yuv.y);
            put(0, y, x / 2 * 4 + offsetU, yuv.u);
            put(0, y, x / 2 * 4 + offsetV, yuv.v);
        });
    };

    switch (format.pixelFormat()) {
        case QVideoFrameFormat::Format_ARGB8888:
        case QVideoFrameFormat::Format_XRGB8888:
            packedRgb({1, 2, 3});
            break;
        case QVideoFrameFormat::Format_BGRA8888:
        case QVideoFrameFormat::Format_BGRX8888:
            packedRgb({2, 1, 0});
            break;
        case QVideoFrameFormat::Format_ABGR8888:
        case QVideoFrameFormat::Format_XBGR8888:
            packedRgb({3, 2, 1});
            break;
        case QVideoFrameFormat::Format_RGBA8888:
        case QVideoFrameFormat::Format_RGBX8888:
            packedRgb({0, 1, 2});
            break;
        case QVideoFrameFormat::Format_AYUV:
            addPlane(width * 4, height);
            forEachPixel([&](int x, int y, const QColor& color) {
                const Yuv yuv = toYuv(color, format);
                put(0, y, x * 4 + 1, yuv.y);
                put(0, y, x * 4 + 2, yuv.u);
                put(0, y, x * 4 + 3, yuv.v);
            });
            break;
        case QVideoFrameFormat::Format_YUV420P:
            planarYuv(1, 2, true);
            break;
        case QVideoFrameFormat::Format_YV12:
            planarYuv(2, 1, true);
            break;
        case QVideoFrameFormat::Format_YUV422P:
            planarYuv(1, 2, false);
            break;
        case QVideoFrameFormat::Format_NV12:
            semiPlanarYuv(0, 1);
            break;
        case QVideoFrameFormat::Format_NV21:
            semiPlanarYuv(1, 0);
            break;
        case QVideoFrameFormat::Format_YUYV:
            packedYuv422(0, 1, 3);
            break;
        case QVideoFrameFormat::Format_UYVY:
            packedYuv422(1, 0, 2);
            break;
        case QVideoFrameFormat::Format_P010:
        case QVideoFrameFormat::Format_P016:
            // 16-bit little-endian samples; the garbage low byte must not visibly change the result.
            addPlane(width * 2, height);
            addPlane(chromaWidth * 4, chromaHeight);
            forEachPixel([&](int x, int y, const QColor& color) {
                const Yuv yuv = toYuv(color, format);
                put(0, y, x * 2 + 1, yuv.y);
                put(1, y / 2, x / 2 * 4 + 1, yuv.u);
                put(1, y / 2, x / 2 * 4 + 3, yuv.v);
            });
            break;
        case QVideoFrameFormat::Format_Y8:
            addPlane(width, height);
            forEachPixel([&](int x, int y, const QColor& color) { put(0, y, x, toYuv(color, format).y); });
            break;
        case QVideoFrameFormat::Format_Y16:
            addPlane(width * 2, height);
            forEachPixel([&](int x, int y, const QColor& color) { put(0, y, x * 2 + 1, toYuv(color, format).y); });
            break;
        default:
            break;
    }
    return planes;
}
