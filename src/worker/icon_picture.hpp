#pragma once
// Which picture of an icon file (.ico, .cur) is shown: the largest one.
#include <QByteArray>
#include <QIODevice>
#include <QSize>
#include <QtEndian>
#include <algorithm>
#include <limits>
#include <optional>

namespace glancelot::detail {

struct IconPicture {
    QByteArray format; // of the reader for the bytes
    QByteArray bytes;  // an icon file with this one picture, or a PNG file if the picture is too large for one
};

// What a picture in an icon file says about itself.
struct IconHeader {
    static constexpr qint64 kBytes = 40; // the header of a bitmap; that of a PNG file is shorter
    QSize size;
    int depth = 0;
    bool png = false;
    bool readable = false; // a kind of picture that is supported
    bool operator==(const IconHeader&) const = default;
    qint64 area() const { return qint64(size.width()) * size.height(); }
};

inline bool startsAsPng(const QByteArray& bytes) { return bytes.startsWith("\x89PNG\r\n\x1A\n"); }

// Whether a PNG file starts with a whole header. Its checksum covers the kind of the chunk and its 13 bytes, but not the
// length in front of them. The caller has made sure that there are IconHeader::kBytes bytes.
inline bool pngHeaderIsWhole(const QByteArray& bytes) {
    const auto big = [&](qsizetype at) { return qFromBigEndian<quint32>(bytes.constData() + at); };
    if (big(8) != 13 || bytes.mid(12, 4) != "IHDR") return false;
    quint32 sum = 0xFFFFFFFF;
    for (qsizetype at = 12; at < 29; ++at) {
        sum ^= uchar(bytes[at]);
        for (int bit = 0; bit < 8; ++bit) sum = (sum >> 1) ^ (sum & 1 ? 0xEDB88320u : 0u);
    }
    return ~sum == big(29);
}

// Nothing if the bytes don't say how large the picture is, or if the header of a PNG file is damaged: then its size can be
// anything. A bitmap has no checksum.
inline std::optional<IconHeader> iconHeader(const QByteArray& bytes) {
    if (bytes.size() < IconHeader::kBytes) return std::nullopt;
    const auto little = [&](qsizetype at) { return qFromLittleEndian<quint32>(bytes.constData() + at); };
    const auto big = [&](qsizetype at) { return qFromBigEndian<quint32>(bytes.constData() + at); };
    IconHeader header;
    if (startsAsPng(bytes)) {
        if (!pngHeaderIsWhole(bytes) || big(16) > 0x7FFFFFFF || big(20) > 0x7FFFFFFF) return std::nullopt;
        const int kind = uchar(bytes[25]), samples = kind == 2 ? 3 : kind == 4 ? 2 : kind == 6 ? 4 : 1;
        header = {QSize(int(big(16)), int(big(20))), uchar(bytes[24]) * samples, true, true};
    } else {
        // A bitmap without its file header. Its height counts the picture and the mask under it.
        const quint32 length = little(0);
        if (length < IconHeader::kBytes || length > 256) return std::nullopt;
        const int depth = qFromLittleEndian<quint16>(bytes.constData() + 14);
        header = {QSize(qint32(little(4)), qint32(little(8)) / 2), depth, false, false};
        header.readable = length == IconHeader::kBytes && little(16) == 0 && header.size.width() <= 256 && header.size.height() <= 256
                          && (depth == 1 || depth == 4 || depth == 8 || depth == 24 || depth == 32);
    }
    if (header.size.isEmpty()) return std::nullopt;
    return header;
}

// A PNG file without its EXIF data: the picture of an icon is never turned.
inline QByteArray withoutExif(const QByteArray& png) {
    QByteArray result = png.first(8);
    result.reserve(png.size());
    qsizetype at = 8;
    while (png.size() - at >= 12) {
        const qint64 chunk = 12 + qint64(qFromBigEndian<quint32>(png.constData() + at));
        if (chunk > png.size() - at) break;
        if (png.mid(at + 4, 4) != "eXIf") result.append(png.constData() + at, chunk);
        at += chunk;
    }
    if (png.mid(at + 4, 4) != "eXIf") result.append(png.constData() + at, png.size() - at); // the reader judges what is left
    return result;
}

// The largest picture of an icon file; of two with the same size, the one with more colours. What counts is what the
// pictures say, because the file's directory can be wrong and ends at 256. Nothing if that picture is damaged, for a
// smaller one in its place would look like the photo, but blurred; and nothing if a picture doesn't say its size, for it
// could be the largest. Only for a PNG with a damaged header does the directory count: it is passed over if it is listed as
// smaller than the largest picture that is whole. The file can change at any time, so the chosen picture is read once and
// only that copy counts.
inline std::optional<IconPicture> largestIconPicture(QIODevice& source) {
    constexpr qint64 kEntry = 16, kMostEntries = 1024, kMost = qint64(16) << 20; // 2048 by 2048 pixels, not compressed
    // All of these bytes or none.
    const auto bytesAt = [&](qint64 at, qint64 count) {
        const QByteArray bytes = at >= 0 && count > 0 && count <= source.size() - at && source.seek(at) ? source.read(count) : QByteArray();
        return bytes.size() == count ? bytes : QByteArray();
    };
    const QByteArray start = bytesAt(0, 6);
    const qint64 count = start.isEmpty() ? 0 : qFromLittleEndian<quint16>(start.constData() + 4);
    if (count == 0 || count > kMostEntries) return std::nullopt;
    const QByteArray directory = bytesAt(6, count * kEntry);
    if (directory.isEmpty()) return std::nullopt;

    // A side of 0 means 256 or more, so such a picture can have any size.
    const auto listedArea = [](const char* entry) {
        const qint64 width = uchar(entry[0]), height = uchar(entry[1]);
        return width && height ? width * height : (std::numeric_limits<qint64>::max)();
    };
    IconHeader best;
    qint64 place = 0, length = 0, damaged = 0; // the last is the largest size listed for a PNG with a damaged header
    for (qint64 n = 0; n < count; ++n) {
        const char* entry = directory.constData() + n * kEntry;
        const qint64 at = qFromLittleEndian<quint32>(entry + 12);
        const QByteArray bytes = at >= 6 + count * kEntry ? bytesAt(at, IconHeader::kBytes) : QByteArray();
        if (startsAsPng(bytes) && !pngHeaderIsWhole(bytes)) {
            damaged = (std::max)(damaged, listedArea(entry));
            continue;
        }
        const auto header = iconHeader(bytes);
        if (!header) return std::nullopt;
        if (header->area() < best.area() || (header->area() == best.area() && header->depth <= best.depth)) continue;
        best = *header;
        place = at;
        length = qFromLittleEndian<quint32>(entry + 8);
    }
    if (damaged >= best.area()) return std::nullopt; // it could be the largest, or none is whole
    if (!best.readable || length > kMost) return std::nullopt;
    const QByteArray picture = bytesAt(place, length);
    if (iconHeader(picture) != best) return std::nullopt; // cut off, or changed since

    QByteArray data;
    if (best.png) {
        data = withoutExif(picture);
        if (best.size.width() > 256 || best.size.height() > 256) return IconPicture{"png", data};
    } else {
        constexpr qint64 kHeader = IconHeader::kBytes;
        const qint64 width = best.size.width(), height = best.size.height();
        const qint64 all = best.depth <= 8 ? qint64(1) << best.depth : 0, used = qFromLittleEndian<quint32>(picture.constData() + 32);
        const qint64 colours = all && used ? (std::min)(used, all) : all;
        const qint64 row = (width * best.depth + 31) / 32 * 4, maskRow = (width + 31) / 32 * 4;
        const qint64 pixels = row * height, mask = maskRow * height, body = kHeader + colours * 4;
        // A picture with an alpha channel often comes without the mask.
        if (picture.size() < body + pixels + (best.depth == 32 ? 0 : mask)) return std::nullopt;
        data = picture.first(body) + QByteArray((all - colours) * 4, '\0') + picture.mid(body, pixels + mask);
        data.append(QByteArray(kHeader + all * 4 + pixels + mask - data.size(), '\0'));
        qToLittleEndian<quint32>(0, data.data() + 32); // every colour has its place, used or not
        // Older files leave the alpha channel at 0, and only the mask says which pixels are clear.
        char* const bytes = data.data();
        const auto alphaAt = [&](qint64 x, qint64 y) -> char& { return bytes[kHeader + y * row + x * 4 + 3]; };
        bool unused = best.depth == 32;
        for (qint64 y = 0; unused && y < height; ++y) for (qint64 x = 0; unused && x < width; ++x) unused = alphaAt(x, y) == 0;
        for (qint64 y = 0; unused && y < height; ++y)
            for (qint64 x = 0; x < width; ++x)
                if (!(bytes[kHeader + pixels + y * maskRow + x / 8] & 0x80 >> x % 8)) alphaAt(x, y) = char(0xFF);
    }
    QByteArray icon(6 + kEntry, '\0');
    icon[2] = icon[4] = icon[10] = 1; // an icon, one picture, one plane
    icon[6] = char(best.size.width()); // 256 is written as 0
    icon[7] = char(best.size.height());
    icon[12] = char((std::min)(best.depth, 32));
    qToLittleEndian(quint32(data.size()), icon.data() + 14);
    qToLittleEndian(quint32(icon.size()), icon.data() + 18);
    return IconPicture{"ico", icon + data};
}

} // namespace glancelot::detail
