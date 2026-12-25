#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtGui/QColor>
#include <QtMultimedia/QAbstractVideoBuffer>
#include <QtMultimedia/QVideoFrame>
#include <functional>
#include <memory>

/// \brief CPU video buffer with full control over the plane memory, for building frames a decoder might deliver.
class TestVideoBuffer : public QAbstractVideoBuffer
{
public:
    struct Plane
    {
        QByteArray data;
        int bytesPerLine = 0;
    };

    /// Without planes the buffer behaves like a GPU-only frame: valid, but not mappable.
    explicit TestVideoBuffer(const QVideoFrameFormat& format, const QList<Plane>& planes = {})
        : _format(format), _planes(planes)
    {}

    MapData map(QVideoFrame::MapMode mode) override;

    QVideoFrameFormat format() const override { return _format; }

private:
    QVideoFrameFormat _format;
    QList<Plane> _planes;
};

/// \brief Encodes a synthetic image into the plane layout of a video pixel format.
struct TestFrameSource
{
    QVideoFrameFormat format;
    std::function<QColor(int x, int y)> colorAt;
    int rowPadding = 0;  ///< Extra garbage bytes at the end of each row

    /// Planes end exactly at the last sample, so any read past them is out of bounds.
    QList<TestVideoBuffer::Plane> encode() const;

    QVideoFrame frame() const { return QVideoFrame(std::make_unique<TestVideoBuffer>(format, encode())); }
};
