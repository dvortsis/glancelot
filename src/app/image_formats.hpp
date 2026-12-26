#pragma once
// The image formats Glancelot reads, for the decoder process and the viewer's own readers (metadata, animation frames).
#include "glancelot/raw_preview.hpp"
#include "gif_clear_pixels.hpp"
#include "icon_picture.hpp"
#include <QBuffer>
#include <QByteArray>
#include <QColorSpace>
#include <QImage>
#include <QImageIOHandler>
#include <QImageReader>
#include <QIODevice>
#include <QList>
#include <QString>
#include <QTransform>
#include <QtEndian>
#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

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

// A part of the source, empty if the source ends before it does.
inline QByteArray bytesAt(QIODevice& source, qint64 at, qint64 count) {
    if (at < 0 || count <= 0 || count > source.size() || at > source.size() - count || !source.seek(at)) return {};
    const QByteArray bytes = source.read(count);
    return bytes.size() == count ? bytes : QByteArray();
}

// A BMP file whose rows start at the top has a negative height, which Qt's reader gives as the picture's size. This is
// the same file with the height as a positive number: a picture upside down, which readImage puts right.
class TopRowFirstBmp final : public QIODevice {
public:
    static constexpr qint64 kHeight = 22; // its place in the file
    // The file's height, or nothing if it isn't one of these files or no positive number stands for it.
    static std::optional<qint32> height(const QByteArray& first) {
        if (first.size() < kHeight + 4 || qFromLittleEndian<quint32>(first.constData() + 14) < 40) return std::nullopt; // the older header has no sign
        const qint32 value = qFromLittleEndian<qint32>(first.constData() + kHeight);
        if (value >= 0 || value == std::numeric_limits<qint32>::min()) return std::nullopt;
        return -value;
    }
    // Lives as long as the source, and is read in place of it.
    TopRowFirstBmp(QIODevice& source, qint32 height) : QIODevice(&source), m_source(source) {
        qToLittleEndian(height, m_height);
        open(QIODevice::ReadOnly);
    }
    qint64 size() const override { return m_source.size(); }
    bool seek(qint64 position) override {
        m_position = position;
        return QIODevice::seek(position);
    }

protected:
    qint64 readData(char* data, qint64 most) override {
        const qint64 count = m_source.seek(m_position) ? m_source.read(data, most) : -1;
        for (qint64 at = (std::max)(m_position, kHeight); at < (std::min)(m_position + count, kHeight + 4); ++at) data[at - m_position] = m_height[at - kHeight];
        if (count > 0) m_position += count;
        return count;
    }
    qint64 writeData(const char*, qint64) override { return -1; }

private:
    QIODevice& m_source;
    qint64 m_position = 0;
    char m_height[4];
};

// Sets the reader up for the source, with the format its first bytes give, so that no other format's reader sees the
// file. The name plays no part. False: no supported format, so read nothing from it.
inline bool selectFormat(QImageReader& reader, QIODevice& source) {
    if (!source.isOpen()) return false;
    const QByteArray first = source.peek(32);
    const auto formats = formatsByFirstBytes(first);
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
        const auto rows = format == "bmp" ? TopRowFirstBmp::height(first) : std::nullopt;
        const auto front = format == "gif" ? FilledCanvasGif::front(source) : std::nullopt;
        if (front && front->refused) continue;
        QIODevice* device = &source;
        if (rows) device = new TopRowFirstBmp(source, *rows);
        else if (front) device = new FilledCanvasGif(source, *front);
        reader.setDevice(device); // also forgets the format tried before
        reader.setFormat(format);
        if (reader.canRead()) return true;
        source.seek(0);
    }
    reader.setDevice(nullptr);
    return false;
}

// The orientation in EXIF data, 1 if it has none. It is looked for as Qt does in a JPEG file: in each directory in turn.
inline int exifOrientation(QByteArrayView exif) {
    if (exif.startsWith(QByteArrayView("Exif\0\0", 6))) exif = exif.sliced(6);
    const bool big = exif.startsWith("MM");
    const auto number = [&](qint64 at, int bytes) -> quint32 {
        if (at + bytes > exif.size()) return 0;
        const char* data = exif.data() + at;
        if (bytes == 2) return big ? qFromBigEndian<quint16>(data) : qFromLittleEndian<quint16>(data);
        return big ? qFromBigEndian<quint32>(data) : qFromLittleEndian<quint32>(data);
    };
    if ((!big && !exif.startsWith("II")) || number(2, 2) != 42) return 1;
    qint64 behind = 8; // no directory starts in front of the end of the one before it
    for (qint64 at = number(4, 4); at >= behind && at + 2 <= exif.size(); at = number(behind - 4, 4)) {
        behind = at + 2 + qint64(number(at, 2)) * 12 + 4;
        for (qint64 entry = at + 2; entry < behind - 4 && entry + 12 <= exif.size(); entry += 12) {
            if (number(entry, 2) != 0x112) continue;
            const quint32 value = number(entry + 8, 2);
            return number(entry + 2, 2) == 3 && number(entry + 4, 4) == 1 && value >= 1 && value <= 8 ? int(value) : 1;
        }
    }
    return 1;
}

// How the reader's picture has to be turned. Use it in place of QImageReader::transformation, which doesn't know the
// orientation in a PNG file: the first eXIf chunk, in front of the pixels or behind them. Nothing else in the file counts.
inline QImageIOHandler::Transformations transformation(const QImageReader& reader) {
    if (reader.format() != "png" || !reader.device()) return reader.transformation();
    QIODevice& source = *reader.device();
    const qint64 position = source.pos();
    int orientation = 1;
    qint64 at = 8, start = 0;
    QByteArray block; // from start on: a read for each chunk would take longer
    for (int chunks = 0; chunks < 1 << 17; ++chunks) { // more than the largest picture needs in chunks of 8 KB
        if (at + 8 > start + block.size()) {
            start = at;
            block = bytesAt(source, at, (std::min)(source.size() - at, qint64(1) << 18));
        }
        const QByteArray head = block.mid(at - start, 8);
        if (head.size() < 8 || head.endsWith("IEND")) break;
        const qint64 length = qFromBigEndian<quint32>(head.constData());
        if (head.endsWith("eXIf")) {
            orientation = exifOrientation(bytesAt(source, at + 8, (std::min)(length, qint64(0xFFFF)))); // as much as a JPEG file can hold
            break;
        }
        at += 12 + length;
    }
    source.seek(position);
    constexpr QImageIOHandler::Transformation turns[] = {QImageIOHandler::TransformationNone, QImageIOHandler::TransformationMirror,
        QImageIOHandler::TransformationRotate180, QImageIOHandler::TransformationFlip, QImageIOHandler::TransformationFlipAndRotate90,
        QImageIOHandler::TransformationRotate90, QImageIOHandler::TransformationMirrorAndRotate90, QImageIOHandler::TransformationRotate270};
    return turns[orientation - 1];
}

// The picture mirrored and flipped, then turned clockwise.
inline QImage transformed(QImage image, QImageIOHandler::Transformations turns) {
    const bool mirror = turns.testFlag(QImageIOHandler::TransformationMirror), flip = turns.testFlag(QImageIOHandler::TransformationFlip);
    if (mirror || flip) image = std::move(image).mirrored(mirror, flip);
    return turns.testFlag(QImageIOHandler::TransformationRotate90) ? image.transformed(QTransform().rotate(90)) : image;
}

// An empty picture for the reader to read into, which it does if the size and format are right. No picture for one over the size limit: the reader refuses that itself.
inline QImage emptyPicture(const QImageReader& reader, QImage::Format format) {
    if (format == QImage::Format_Invalid) return {};
    const QSize size = reader.size();
    const qint64 limit = qint64(QImageReader::allocationLimit()) << 20;
    const int bytes = (std::max)(4, QImage::toPixelFormat(format).bitsPerPixel() / 8);
    if (!size.isValid() || (limit > 0 && qint64(size.width()) * size.height() * bytes > limit)) return {};
    QImage picture(size, format);
    picture.fill(0);
    return picture;
}

// Whether the rows of a page of a TIFF file hold whole pixels, so that the reader gets their colours.
inline bool tiffRowsAreWhole(QIODevice& source, int page, bool floating) {
    const qint64 position = source.pos();
    const QByteArray header = bytesAt(source, 0, 16);
    const bool big = header.startsWith("MM"), wide = header.size() == 16 && header[big ? 3 : 2] == 43; // BigTIFF
    const auto number = [big](const QByteArray& bytes, qint64 at, int count) {
        quint64 value = 0;
        for (int i = 0; i < count && at + i < bytes.size(); ++i) value |= quint64(uchar(bytes[at + i])) << 8 * (big ? count - 1 - i : i);
        return value;
    };
    const int offset = wide ? 8 : 4, entry = wide ? 20 : 12, count = wide ? 8 : 2; // bytes
    qint64 place = qint64(number(header, offset, offset));
    bool whole = false;
    for (int n = 0; n <= page; ++n) {
        const quint64 entries = number(bytesAt(source, place, count), 0, count);
        if (entries == 0 || entries > 4096) break; // libtiff refuses more
        const QByteArray directory = bytesAt(source, place + count, qint64(entries) * entry + offset);
        if (n == page) {
            quint64 planes = 1, samples = 1, kind = 0;
            for (qsizetype at = 0; at + entry < directory.size(); at += entry) {
                const quint64 tag = number(directory, at, 2);
                const int bytes = number(directory, at + 2, 2) == 4 ? 4 : 2;
                if (tag == 262) kind = number(directory, at + 4 + offset, bytes); // 2: red, green and blue, 3: a palette, 5: ink
                if (tag == 277) samples = number(directory, at + 4 + offset, bytes);
                if (tag == 284) planes = number(directory, at + 4 + offset, bytes);
            }
            if (kind == 3 && samples >= 3) kind = 2; // a palette has one: libtiff takes these for red, green and blue
            whole = kind == 2 || kind == 5 ? planes != 2 && samples >= 3 : floating; // of grey, the reader takes the first sample, but not as 16-bit numbers
        }
        place = qint64(number(directory, qint64(entries) * entry, offset));
    }
    source.seek(position);
    return whole;
}

// Whether a JPEG file has the marker of Adobe's programs. The markers are found as libjpeg finds them: other bytes in
// front of one are passed over.
inline bool hasAdobeMarker(QIODevice& source) {
    qint64 at = 2, start = 0;
    QByteArray block; // from start on
    const auto next = [&]() -> int {
        if (at >= start + block.size()) {
            start = at;
            block = bytesAt(source, at, (std::min)(source.size() - at, qint64(512)));
        }
        return block.isEmpty() ? -1 : uchar(block[at++ - start]);
    };
    int others = 1 << 24; // bytes that belong to no segment
    for (int segments = 0; segments < 1 << 16; ++segments) {
        int marker = 0;
        while (marker == 0) { // FF 00 is no marker
            while ((marker = next()) != 0xFF)
                if (marker < 0 || --others < 0) return false;
            while ((marker = next()) == 0xFF) // any number of these may stand in front of one
                if (--others < 0) return false;
        }
        if (marker < 0 || marker == 0xD8 || marker == 0xD9 || marker == 0xDA) return false;
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue; // these have no length
        const QByteArray head = bytesAt(source, at, 7);
        if (head.isEmpty()) return false;
        const int length = qFromBigEndian<quint16>(head.constData());
        if (marker == 0xEE && length >= 14 && head.endsWith("Adobe")) return true;
        at += (std::max)(2, length);
        block.clear();
    }
    return false;
}

// A picture in cyan, magenta, yellow and black becomes one in sRGB: by its own profile, or else as if each ink took away
// all of its colour. Others stay as they are.
inline QImage inkToRgb(QImage image) {
    if (image.format() != QImage::Format_CMYK8888) return image;
    if (image.colorSpace().colorModel() == QColorSpace::ColorModel::Cmyk) {
        const QImage shown = image.convertedToColorSpace(QColorSpace::SRgb, QImage::Format_RGB32);
        if (!shown.isNull()) return shown;
    }
    image.setColorSpace({});
    image.convertTo(QImage::Format_RGB32);
    return image;
}

// Reads the picture that the reader has come to, in a format whose pixels the reader gets right or nearly so.
inline QImage readPage(QImageReader& reader) {
    const QByteArray format = reader.format();
    if (format == "tiff") {
        const QImage::Format pixels = reader.imageFormat();
        const bool direct = pixels == QImage::Format_CMYK8888 || (pixels != QImage::Format_Invalid && QImage::toPixelFormat(pixels).bitsPerPixel() >= 64);
        if (direct && !tiffRowsAreWhole(*reader.device(), (std::max)(0, reader.currentImageNumber()), QImage::toPixelFormat(pixels).typeInterpretation() == QPixelFormat::FloatingPoint)) return {};
        QImage image = emptyPicture(reader, pixels);
        return reader.read(&image) ? inkToRgb(std::move(image)) : QImage();
    }
    if (format == "gif") passFrontFrame(reader);
    QImage image = reader.read();
    // Adobe's programs store ink upside down, and Qt's reader takes every file for one of theirs.
    if (format == "jpeg" && image.format() == QImage::Format_CMYK8888 && !hasAdobeMarker(*reader.device())) {
        for (int y = 0; y < image.height(); ++y) {
            uchar* line = image.scanLine(y);
            std::transform(line, line + qsizetype(image.width()) * 4, line, [](uchar value) { return uchar(255 - value); });
        }
    }
    return inkToRgb(std::move(image));
}

// Reads the first picture; the reader goes on behind it. The canvas of an animated WebP file is transparent where no
// frame covers it. The reader does that only for files that say they have alpha. So if the first frame doesn't cover the
// canvas, what was read is dropped, and the file is read again from a copy in memory that says so. The copy must outlive
// the reader's use of it. If that fails, there is no picture, and the reader has no device any more.
inline QImage readFirstPicture(QImageReader& reader, QBuffer& copy) {
    if (reader.format() != "webp" || !reader.supportsAnimation()) return readPage(reader);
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

// Reads the picture of a reader that selectFormat set up: the right way up, and never in CMYK. Use it in place of
// QImageReader::read, except for RAW previews, which are JPEG, and files with several pictures (readFirstPicture, readPage).
inline QImage readImage(QImageReader& reader) {
    const QByteArray format = reader.format();
    if (format == "webp") {
        QBuffer copy;
        QIODevice* source = reader.device();
        const QImage first = readFirstPicture(reader, copy);
        if (reader.device() != source) reader.setDevice(source); // the copy ends here
        return first;
    }
    if (format == "png") {
        const auto turns = reader.autoTransform() ? transformation(reader) : QImageIOHandler::TransformationNone;
        return transformed(reader.read(), turns);
    }
    if (format != "tga" && format != "bmp") return readPage(reader);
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
        const QImage::Format announced = reader.imageFormat();
        image = emptyPicture(reader, announced);
        if (!reader.read(&image)) return {};
        if (image.format() != announced) { // some files with alpha: again, with the format they turned out to have
            source.seek(0);
            reader.setDevice(&source);
            reader.setFormat(format);
            image = emptyPicture(reader, image.format());
            if (!reader.read(&image)) return {};
        }
        if (dynamic_cast<TopRowFirstBmp*>(&source)) image = transformed(std::move(image), QImageIOHandler::TransformationFlip);
    }
    if (image.isNull() || !scaled.isValid()) return image;
    // One with a palette is made one in colour first.
    if (image.pixelFormat().colorModel() == QPixelFormat::Indexed) image.convertTo(image.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    return image.scaled(scaled, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

// Camera RAW files are known by name. They are shown through their embedded preview and never opened with QImageReader.
inline bool isRawFile(const QString& path) { return RawPreviewExtractor::isRawExtension(path); }

} // namespace glancelot::detail
