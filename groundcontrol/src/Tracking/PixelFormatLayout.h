#pragma once

#include <QtMultimedia/QVideoFrameFormat>
#include <array>
#include <optional>

/// \brief Describes where the color components of a video pixel format live in memory.
///
/// Every supported format is reduced to three 8-bit components with a plane, offset and step, so a single sampler can
/// read all of them. Formats with 16-bit little-endian samples are read through their most significant byte.
struct PixelFormatLayout
{
    enum class ColorModel
    {
        Rgb,   ///< Components are R, G, B
        Yuv,   ///< Components are Y, U, V
        Gray,  ///< All three components read the same luma sample
    };

    struct Component
    {
        int plane = 0;
        int byteOffset = 0;       ///< Offset of the first sample from the start of a row
        int byteStep = 1;         ///< Distance between horizontally adjacent samples
        int horizontalShift = 0;  ///< log2 of the horizontal subsampling factor
        int verticalShift = 0;    ///< log2 of the vertical subsampling factor
    };

    ColorModel colorModel = ColorModel::Rgb;
    std::array<Component, 3> components;

    /// Returns std::nullopt if the format is not supported.
    static std::optional<PixelFormatLayout> forFormat(QVideoFrameFormat::PixelFormat format);
};
