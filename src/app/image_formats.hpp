#pragma once
// The image formats Glancelot reads, for the decoder process and the viewer's own readers (metadata, animation frames).
#include "glancelot/raw_preview.hpp"
#include "icon_picture.hpp"
#include <QBuffer>
#include <QByteArray>
#include <QImage>
#include <QImageReader>
#include <QIODevice>
#include <QList>
#include <QString>
#include <QtEndian>
#include <optional>

namespace glancelot::detail {

// The formats a file's first bytes allow, in the order to try them; empty if it is in no supported format. A signature
// gives one format. TGA, WBMP and ICO have none, so their headers only narrow the choice and the reader confirms it.
inline QList<QByteArray> formatsByFirstBytes(const QByteArray& first) {
    const auto starts = [&](const char* bytes, qsizetype size) { return first.startsWith(QByteArrayView(bytes, size)); };
    if (starts("\xFF\xD8", 2)) return {"jpeg"};
    if (starts("\x89PNG\r\n\x1A\n", 8)) return {"png"};
    if (starts("GIF87a", 6) || starts("GIF89a", 6)) return {"gif"};
    if (starts("RIFF", 4) && first.mid(8, 4) == "WEBP") return {"webp"};
    if (starts("II*\0", 4) || starts("MM\0*", 4) || starts("II+\0", 4) || starts("MM\0+", 4)) return {"tiff"}; // + is BigTIFF
    if (starts("BM", 2)) return {"bmp"};

    QList<QByteArray> formats;
    const auto byte = [&](qsizetype i) { return i < first.size() ? uchar(first[i]) : uchar(0); };
    // Icon or cursor: zero, the kind, and at least one picture, all 16-bit little-endian.
    if (first.size() >= 6 && byte(0) == 0 && byte(1) == 0 && (byte(2) == 1 || byte(2) == 2) && byte(3) == 0 && (byte(4) || byte(5))) formats << "ico";
    // Uncompressed true colour, the one kind of TGA the reader supports, with its bits per pixel.
    if (first.size() >= 18 && byte(2) == 2 && (byte(16) == 16 || byte(16) == 24 || byte(16) == 32)) formats << "tga";
    // Type 0 and a fixed header of 0, then the width. After a width of one byte comes the height, which is 0 in an icon.
    if (first.size() >= 4 && byte(0) == 0 && byte(1) == 0 && byte(2) != 0 && (byte(2) >= 0x80 || byte(3) != 0)) formats << "wbmp";
    return formats;
}

// How to show an uncompressed true-colour TGA file: true with its alpha channel, false opaque, nothing if the reader
// would not show it right. The reader itself looks for the version 2 footer.
inline std::optional<bool> tgaHasAlpha(QIODevice& source) {
    const qint64 position = source.pos();
    const auto bytesAt = [&](qint64 at, qint64 count) { return at >= 0 && at + count <= source.size() && source.seek(at) ? source.read(count) : QByteArray(); };
    const QByteArray header = bytesAt(0, 18), footer = bytesAt(source.size() - 26, 4);
    const auto byte = [&](qsizetype i) { return uchar(header[i]); };
    std::optional<bool> alpha;
    // No image ID and no colour map, for the reader starts in the wrong place after them. Left to right, not interleaved.
    if (header.size() == 18 && footer.size() == 4 && byte(0) == 0 && byte(1) == 0 && (byte(17) & 0xD0) == 0) {
        const qint64 pixels = qint64(qFromLittleEndian<quint16>(header.constData() + 12)) * qFromLittleEndian<quint16>(header.constData() + 14);
        const int depth = byte(16), alphaBits = byte(17) & 0x0F;
        const qint64 end = 18 + pixels * (depth / 8);
        if (pixels > 0 && end + 26 <= source.size()) {
            if (alphaBits == 0 || depth == 24) alpha = false;
            else if (alphaBits == (depth == 32 ? 8 : 1)) {
                // The extension area, if there is one, says what the alpha channel holds: 1 and 2 nothing of use, 3 alpha.
                const qint64 extension = qFromLittleEndian<quint32>(footer.constData());
                const QByteArray kind = extension >= end ? bytesAt(extension + 494, 1) : QByteArray();
                if (extension == 0 || kind == "\3") alpha = true;
                else if (kind == "\1" || kind == "\2") alpha = false;
            }
        }
    }
    source.seek(position);
    return alpha;
}

// Sets the reader up for the source, with the format its first bytes give, so that no other format's reader sees the
// file. The name plays no part. False: no supported format, so read nothing from it.
inline bool selectFormat(QImageReader& reader, QIODevice& source) {
    if (!source.isOpen()) return false;
    const auto formats = formatsByFirstBytes(source.peek(32));
    reader.setAutoDetectImageFormat(false);
    for (const QByteArray& format : formats) {
        if (format == "ico") { // the reader gets the largest picture only
            if (const auto picture = largestIconPicture(source)) {
                auto* buffer = new QBuffer(&source); // lives as long as the source
                buffer->setData(picture->bytes);
                buffer->open(QIODevice::ReadOnly);
                reader.setDevice(buffer);
                reader.setFormat(picture->format);
                if (reader.canRead()) return true;
            }
            source.seek(0);
            continue;
        }
        if (format == "tga" && !tgaHasAlpha(source)) continue;
        reader.setDevice(&source); // also forgets the format tried before
        reader.setFormat(format);
        if (reader.canRead()) return true;
        source.seek(0);
    }
    reader.setDevice(nullptr);
    return false;
}

// Reads the first picture; the reader goes on behind it. The canvas of an animated WebP file is transparent where no
// frame covers it. The reader does that only for files that say they have alpha. So if the first frame doesn't cover the
// canvas, what was read is dropped, and the file is read again from a copy in memory that says so. The copy must outlive
// the reader's use of it. If that fails, there is no picture, and the reader has no device any more.
inline QImage readFirstPicture(QImageReader& reader, QBuffer& copy) {
    if (reader.format() != "webp" || !reader.supportsAnimation()) return reader.read();
    const QSize size = reader.size();
    QImage first = reader.read();
    if (!first.isNull() && reader.currentImageRect() == QRect(QPoint(), size)) return first;
    first = {};
    QIODevice& source = *reader.device();
    copy.setData(source.seek(0) ? source.readAll() : QByteArray());
    QByteArray& bytes = copy.buffer(); // RIFF, size, WEBP, VP8X, size, flags
    constexpr char animated = 0x02, alpha = 0x10;
    const bool animation = bytes.size() > 20 && bytes.mid(12, 4) == "VP8X" && (bytes[20] & animated);
    if (animation) bytes[20] = char(bytes[20] | alpha);
    if (animation && copy.open(QIODevice::ReadOnly)) {
        reader.setDevice(&copy);
        reader.setFormat("webp");
        if (reader.size() == size) return reader.read();
    }
    reader.setDevice(nullptr);
    return {};
}

// Reads the picture of a reader that selectFormat set up. Use it in place of QImageReader::read, except where only
// JPEG (RAW previews) or files with several pictures (the animation bar) are read: this changes TGA, BMP and animated
// WebP files only.
inline QImage readImage(QImageReader& reader) {
    const QByteArray format = reader.format();
    if (format == "webp") {
        QBuffer copy;
        QIODevice* source = reader.device();
        const QImage first = readFirstPicture(reader, copy);
        if (reader.device() != source) reader.setDevice(source); // the copy ends here
        return first;
    }
    if (format != "tga" && format != "bmp") return reader.read();
    // Scale at the end, when the pixels are right.
    const QSize scaled = reader.scaledSize();
    reader.setScaledSize({});
    QIODevice& source = *reader.device();
    QImage image;
    if (format == "tga") {
        const bool alpha = tgaHasAlpha(source).value_or(false);
        source.seek(16);
        const bool fiveBits = source.peek(1) == "\x10";
        source.seek(18);
        image = reader.read().convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < image.height(); ++y) {
            auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                // The reader leaves the colours of a 16-bit file at 0 to 31.
                if (fiveBits) line[x] = (line[x] & 0xFF000000) | (line[x] & 0x1F1F1F) << 3 | (line[x] >> 2 & 0x070707);
                if (!alpha) line[x] |= 0xFF000000;
            }
        }
    } else {
        // The reader keeps an image of the right size and format, so each decode starts from an empty picture. One over
        // the size limit is left to the reader, which refuses it.
        const auto empty = [&](QImage::Format pixels) {
            const QSize size = reader.size();
            const qint64 limit = qint64(QImageReader::allocationLimit()) << 20;
            if (!size.isValid() || pixels == QImage::Format_Invalid || (limit > 0 && qint64(size.width()) * size.height() * 4 > limit)) return QImage();
            QImage picture(size, pixels);
            picture.fill(0);
            return picture;
        };
        const QImage::Format announced = reader.imageFormat();
        image = empty(announced);
        if (!reader.read(&image)) return {};
        if (image.format() != announced) { // some files with alpha: again, with the format they turned out to have
            source.seek(0);
            reader.setDevice(&source);
            reader.setFormat(format);
            image = empty(image.format());
            if (!reader.read(&image)) return {};
        }
    }
    return image.isNull() || !scaled.isValid() ? image : image.scaled(scaled, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

// Camera RAW files are known by name. They are shown through their embedded preview and never opened with QImageReader.
inline bool isRawFile(const QString& path) { return RawPreviewExtractor::isRawExtension(path); }

} // namespace glancelot::detail
