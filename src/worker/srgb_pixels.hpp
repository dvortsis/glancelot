#pragma once
// The one form in which pixels leave the decoder process: sRGB, 8 bits each of red, green, blue and alpha.
#include "../app/hdr_color_range.hpp"
#include <QColorSpace>
#include <QImage>
#include <cstring>

namespace glancelot::detail {

// Whether the picture had a colour profile of its own. One without is taken for sRGB. If there is no memory for it, the
// picture is null then, or has another format.
inline bool toSrgb(QImage& image) {
    const bool tagged = image.colorSpace().isValid();
    if (!tagged) image.setColorSpace(QColorSpace::SRgb);
    keepHdrColorsInRange(image);
    image.convertToColorSpace(QColorSpace::SRgb, QImage::Format_RGBA8888);
    return tagged;
}

// The same, written to `out` without gaps between the rows. Nearly all pictures of animations only need their bytes in
// another order, so they go there directly. `plainClear`: a fully transparent pixel is written as 0 (withPlainClearPixels).
inline bool writeSrgb(QImage image, bool plainClear, uchar* out) {
    const int width = image.width(), height = image.height();
    const bool ordinary = image.format() == QImage::Format_RGB32 || image.format() == QImage::Format_ARGB32;
    if (ordinary && (!image.colorSpace().isValid() || image.colorSpace() == QColorSpace(QColorSpace::SRgb))) {
        const quint32 opaque = image.format() == QImage::Format_RGB32 ? 0xFF000000 : 0;
        for (int y = 0; y < height; ++y) {
            const auto* from = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            auto* to = reinterpret_cast<quint32*>(out + qsizetype(y) * width * 4);
            for (int x = 0; x < width; ++x) { // no branches, so that the compiler can do several pixels at a time
                const quint32 pixel = from[x] | opaque;
                const quint32 turned = (pixel & 0xFF00FF00) | (pixel >> 16 & 0xFF) | (pixel & 0xFF) << 16;
                to[x] = plainClear && pixel >> 24 == 0 ? 0 : turned;
            }
        }
        return true;
    }
    toSrgb(image);
    if (image.format() != QImage::Format_RGBA8888 || image.width() != width || image.height() != height) return false;
    for (int y = 0; y < height; ++y) std::memcpy(out + qsizetype(y) * width * 4, image.constScanLine(y), size_t(width) * 4);
    return true;
}

} // namespace glancelot::detail
