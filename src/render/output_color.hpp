#pragma once
#include <QByteArray>
#include <QByteArrayView>
#include <QColorSpace>
#include <QImage>
#include <QRgba64>
#include <QSize>
#include <cstdlib>
#include <optional>

// D4: the table that turns sRGB into the colours of a monitor. image.frag reads it; monitor_colour.hpp says which monitor.
namespace glancelot::output_color {
inline constexpr int cubeSize=33;
inline constexpr QSize atlasSize{cubeSize*cubeSize,cubeSize};
inline constexpr qint64 atlasBytes=qint64(cubeSize)*cubeSize*cubeSize*4;
inline constexpr qint64 minimumProfileBytes=128, maximumProfileBytes=4*1024*1024; // the header alone; far more than a display needs

// The colour that stands at a place of the table, of 65535. The places are close together in the dark and far apart in the light:
// a display with a plain gamma of 2.2 differs most from sRGB in the darkest tones, where even steps would be off by 5 of 255.
inline constexpr quint16 nodeValue(int index) { return quint16((qint64(index)*index*65535+512)/1024); }

// What the table can be made for: an RGB display with a curve that stays within 0 to 1.
inline bool withinLimits(const QColorSpace& destination) {
    if (!destination.isValidTarget() || destination.colorModel()!=QColorSpace::ColorModel::Rgb) return false;
    switch (destination.transferFunction()) {
    case QColorSpace::TransferFunction::St2084: case QColorSpace::TransferFunction::Hlg: return false; // not for the normal range
    case QColorSpace::TransferFunction::Gamma: return destination.gamma()>=0.25f && destination.gamma()<=8.f;
    default: return true;
    }
}

// Red runs inside a tile, blue from tile to tile, green downwards. A null image: the display shows sRGB, so nothing has to be changed.
// Nothing at all: it can't be made. The table always has the size and the format that the canvas and its shader expect.
inline std::optional<QImage> makeAtlas(const QColorSpace& destination) {
    if (!withinLimits(destination)) return std::nullopt;
    if (destination==QColorSpace(QColorSpace::SRgb)) return QImage();
    QImage input(atlasSize,QImage::Format_RGBA64);
    if (input.isNull()) return std::nullopt;
    input.setColorSpace(QColorSpace::SRgb);
    for (int g=0;g<cubeSize;++g) {
        auto* row=reinterpret_cast<QRgba64*>(input.scanLine(g));
        for (int b=0;b<cubeSize;++b) for (int r=0;r<cubeSize;++r) row[b*cubeSize+r]=QRgba64::fromRgba64(nodeValue(r),nodeValue(g),nodeValue(b),65535);
    }
    const QImage output=input.convertedToColorSpace(destination,QImage::Format_RGBA8888);
    if (output.size()!=atlasSize || output.format()!=QImage::Format_RGBA8888) return std::nullopt;
    // Many profiles describe sRGB in their own words. A table that changes nothing isn't worth a texture read.
    const auto as8=[](int index) { return (nodeValue(index)+128)/257; };
    for (int g=0;g<cubeSize;++g) {
        const uchar* at=output.constScanLine(g);
        for (int b=0;b<cubeSize;++b) for (int r=0;r<cubeSize;++r,at+=4)
            if (std::abs(at[0]-as8(r))>1 || std::abs(at[1]-as8(g))>1 || std::abs(at[2]-as8(b))>1) return output;
    }
    return QImage();
}

// The profile of a display, if it is one and within the limits.
inline std::optional<QColorSpace> monitorProfile(const QByteArray& icc) {
    if (icc.size()<minimumProfileBytes || icc.size()>maximumProfileBytes) return std::nullopt;
    const QByteArrayView header(icc);
    const auto kind=header.sliced(12,4), colours=header.sliced(16,4);
    if ((kind!="mntr" && kind!="spac") || colours!="RGB ") return std::nullopt;
    const QColorSpace profile=QColorSpace::fromIccProfile(icc);
    if (!withinLimits(profile)) return std::nullopt;
    return profile;
}
} // namespace glancelot::output_color
