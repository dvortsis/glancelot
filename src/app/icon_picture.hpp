#pragma once
// Which picture of an icon file (.ico, .cur) is shown: the largest one.
#include <QByteArray>
#include <QIODevice>
#include <QSize>
#include <QtEndian>
#include <algorithm>
#include <optional>

namespace glancelot::detail {

struct IconPicture {
    QByteArray format; // of the reader for the bytes
    QByteArray bytes;  // an icon file with this one picture, or a PNG file if the picture is too large for one
};

// The largest picture of an icon file, whole and checked; of two with the same size, the one with more colours. Nothing
// if that picture is damaged: a smaller one in its place would look like the photo, but blurred. The size counts that the
// picture itself states, because the one in the file's directory can be wrong and ends at 256.
inline std::optional<IconPicture> largestIconPicture(QIODevice& source) {
    constexpr qint64 kEntry = 16, kBitmapHeader = 40, kMost = qint64(64) << 20;
    const auto bytesAt = [&](qint64 at, qint64 count) {
        const QByteArray bytes = at >= 0 && count > 0 && count <= source.size() - at && source.seek(at) ? source.read(count) : QByteArray();
        return bytes.size() == count ? bytes : QByteArray();
    };
    const auto word = [](const QByteArray& bytes, qsizetype at) { return qFromLittleEndian<quint16>(bytes.constData() + at); };
    const auto dword = [](const QByteArray& bytes, qsizetype at) { return qFromLittleEndian<quint32>(bytes.constData() + at); };

    const QByteArray header = bytesAt(0, 6);
    const qint64 count = header.isEmpty() ? 0 : word(header, 4);
    const QByteArray directory = bytesAt(6, count * kEntry);
    if (directory.isEmpty()) return std::nullopt;

    struct Picture {
        qint64 at = 0, length = 0, area = 0;
        QSize size; // empty if the picture can't be read
        int depth = 0;
        bool png = false;
    } best;
    for (qint64 n = 0; n < count; ++n) {
        const QByteArray entry = directory.mid(n * kEntry, kEntry);
        const auto listed = [&](int at) { return uchar(entry[at]) ? int(uchar(entry[at])) : 256; };
        Picture picture{.at = dword(entry, 12), .length = dword(entry, 8), .area = qint64(listed(0)) * listed(1)};
        const QByteArray start = picture.at >= 6 + count * kEntry && picture.length >= kBitmapHeader && picture.length <= source.size() - picture.at
                                     ? bytesAt(picture.at, kBitmapHeader) : QByteArray();
        if (start.startsWith("\x89PNG\r\n\x1A\n") && start.mid(12, 4) == "IHDR") {
            picture.png = true;
            picture.size = QSize(int(qFromBigEndian<quint32>(start.constData() + 16) & 0x7FFFFFFF), int(qFromBigEndian<quint32>(start.constData() + 20) & 0x7FFFFFFF));
            const int samples = start[25] == 2 ? 3 : start[25] == 4 ? 2 : start[25] == 6 ? 4 : 1;
            picture.depth = uchar(start[24]) * samples;
        } else if (!start.isEmpty() && dword(start, 0) == kBitmapHeader && dword(start, 16) == 0) {
            // A bitmap without its file header. Its height counts the picture and the mask under it.
            const qint32 width = qint32(dword(start, 4)), height = qint32(dword(start, 8)) / 2;
            const int depth = word(start, 14);
            if (width > 0 && width <= 256 && height > 0 && height <= 256 && (depth == 1 || depth == 4 || depth == 8 || depth == 24 || depth == 32)) {
                picture.size = QSize(width, height);
                picture.depth = depth;
            }
        }
        if (!picture.size.isEmpty()) picture.area = qint64(picture.size.width()) * picture.size.height();
        if (picture.area > best.area || (picture.area == best.area && picture.depth > best.depth)) best = picture;
    }
    if (best.size.isEmpty() || best.length > kMost) return std::nullopt;

    QByteArray data;
    if (best.png) {
        data = bytesAt(best.at, best.length);
        if (best.size.width() > 256 || best.size.height() > 256) return IconPicture{"png", data};
    } else {
        QByteArray start = bytesAt(best.at, kBitmapHeader);
        const qint64 all = best.depth <= 8 ? 1 << best.depth : 0, colours = all && dword(start, 32) ? (std::min)(qint64(dword(start, 32)), all) : all;
        const qint64 row = (qint64(best.size.width()) * best.depth + 31) / 32 * 4, maskRow = (best.size.width() + 31) / 32 * 4;
        const qint64 pixels = row * best.size.height(), mask = maskRow * best.size.height(), place = kBitmapHeader + colours * 4;
        // A picture with an alpha channel often comes without the mask.
        if (place + pixels + (best.depth == 32 ? 0 : mask) > best.length) return std::nullopt;
        const QByteArray body = bytesAt(best.at + kBitmapHeader, (std::min)(colours * 4 + pixels + mask, best.length - kBitmapHeader));
        qToLittleEndian<quint32>(0, start.data() + 32); // every colour has its place, used or not
        data = start + body.first(colours * 4) + QByteArray((all - colours) * 4, '\0') + body.sliced(colours * 4);
        data.append(QByteArray(kBitmapHeader + all * 4 + pixels + mask - data.size(), '\0'));
        // Older files leave the alpha channel at 0, and only the mask says which pixels are clear.
        const auto alphaAt = [&](qint64 x, qint64 y) -> char& { return data.data()[kBitmapHeader + y * row + x * 4 + 3]; };
        const int width = best.size.width(), height = best.size.height();
        bool unused = best.depth == 32;
        for (int y = 0; unused && y < height; ++y) for (int x = 0; unused && x < width; ++x) unused = alphaAt(x, y) == 0;
        for (int y = 0; unused && y < height; ++y)
            for (int x = 0; x < width; ++x)
                if (!(data[kBitmapHeader + pixels + y * maskRow + x / 8] & 0x80 >> x % 8)) alphaAt(x, y) = char(0xFF);
    }
    QByteArray icon(6 + kEntry, '\0');
    icon[2] = icon[4] = icon[10] = 1; // an icon, one picture, one plane
    icon[6] = char(best.size.width()); // 256 is written as 0
    icon[7] = char(best.size.height());
    icon[12] = char(best.depth > 32 ? 32 : best.depth);
    qToLittleEndian(quint32(data.size()), icon.data() + 14);
    qToLittleEndian(quint32(icon.size()), icon.data() + 18);
    return IconPicture{"ico", icon + data};
}

} // namespace glancelot::detail
