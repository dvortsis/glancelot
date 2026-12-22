#pragma once
// Keeps HDR colour values in range before a colour conversion.
#include <QColorSpace>
#include <QImage>

namespace glancelot::detail {

// PQ (SMPTE ST 2084) and HLG define a colour value from 0 to 1 only. A floating-point image can hold others, so such an
// image becomes a 16-bit one, which limits each value to that range. Every other image is left as it is.
// Call this before converting to another colour space, for a photo as for each frame of an animation.
inline void keepHdrColorsInRange(QImage& image) {
    const auto transfer = image.colorSpace().transferFunction();
    if (transfer != QColorSpace::TransferFunction::St2084 && transfer != QColorSpace::TransferFunction::Hlg) return;
    if (image.pixelFormat().typeInterpretation() == QPixelFormat::FloatingPoint) image.convertTo(QImage::Format_RGBA64);
}

} // namespace glancelot::detail
