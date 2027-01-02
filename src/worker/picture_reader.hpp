#pragma once
// How the decoder process reads the image formats of image_formats.hpp: what Qt's readers leave out or get wrong is put
// right here.
#include "../app/image_formats.hpp"
#include "../app/picture_facts.hpp"
#include "gif_clear_pixels.hpp"
#include "icon_picture.hpp"
#include <QBuffer>
#include <QByteArray>
#include <QColorSpace>
#include <QImage>
#include <QImageIOHandler>
#include <QImageReader>
#include <QIODevice>
#include <QTransform>
#include <QtEndian>
#include <algorithm>
#include <iterator>
#include <limits>
#include <optional>
#include <utility>

namespace glancelot::detail {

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

// The source with some of its bytes replaced. It lives as long as the source at most, and is read in place of it.
class PatchedSource : public QIODevice {
public:
    PatchedSource(QIODevice& source, qint64 at, QByteArray bytes) : QIODevice(&source), m_source(source), m_at(at), m_bytes(std::move(bytes)) { open(QIODevice::ReadOnly); }
    qint64 size() const override { return m_source.size(); }
    bool seek(qint64 position) override {
        m_position = position;
        return QIODevice::seek(position);
    }

protected:
    qint64 readData(char* data, qint64 most) override {
        const qint64 count = m_source.seek(m_position) ? m_source.read(data, most) : -1;
        for (qint64 at = (std::max)(m_position, m_at); at < (std::min)(m_position + count, m_at + m_bytes.size()); ++at) data[at - m_position] = m_bytes[at - m_at];
        if (count > 0) m_position += count;
        return count;
    }
    qint64 writeData(const char*, qint64) override { return -1; }

private:
    QIODevice& m_source;
    const qint64 m_at;
    const QByteArray m_bytes;
    qint64 m_position = 0;
};

// A BMP file whose rows start at the top has a negative height, which Qt's reader gives as the picture's size. This is
// the same file with the height as a positive number: a picture upside down, which readImage puts right.
class TopRowFirstBmp final : public PatchedSource {
public:
    static constexpr qint64 kHeight = 22; // its place in the file
    // The file's height, or nothing if it isn't one of these files or no positive number stands for it.
    static std::optional<qint32> height(const QByteArray& first) {
        if (first.size() < kHeight + 4 || qFromLittleEndian<quint32>(first.constData() + 14) < 40) return std::nullopt; // the older header has no sign
        const qint32 value = qFromLittleEndian<qint32>(first.constData() + kHeight);
        if (value >= 0 || value == std::numeric_limits<qint32>::min()) return std::nullopt;
        return -value;
    }
    TopRowFirstBmp(QIODevice& source, qint32 height) : PatchedSource(source, kHeight, littleEndian(height)) {}

private:
    static QByteArray littleEndian(qint32 value) {
        QByteArray out(4, '\0');
        qToLittleEndian(value, out.data());
        return out;
    }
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

// The numbers of 2 and 4 bytes in EXIF data. One that isn't all in there is 0.
struct ExifNumbers {
    QByteArrayView exif;
    bool big = false;
    explicit ExifNumbers(QByteArrayView bytes) : exif(bytes.startsWith(QByteArrayView("Exif\0\0", 6)) ? bytes.sliced(6) : bytes), big(exif.startsWith("MM")) {}
    bool valid() const { return (big || exif.startsWith("II")) && (*this)(2, 2) == 42; }
    quint32 operator()(qint64 at, int bytes) const {
        if (at < 0 || at + bytes > exif.size()) return 0;
        const char* data = exif.data() + at;
        if (bytes == 2) return big ? qFromBigEndian<quint16>(data) : qFromLittleEndian<quint16>(data);
        return big ? qFromBigEndian<quint32>(data) : qFromLittleEndian<quint32>(data);
    }
};

// The orientation in EXIF data, 1 if it has none. It is looked for as Qt does in a JPEG file: in each directory in turn.
inline int exifOrientation(QByteArrayView bytes) {
    const ExifNumbers number(bytes);
    const QByteArrayView exif = number.exif;
    if (!number.valid()) return 1;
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

// Whether EXIF data says Adobe RGB (1998), as cameras do: the colour space isn't a known one (65535), and the index of the
// interoperability directory is R03. The first alone can be any colour space. Each directory is looked through once.
inline bool exifSaysAdobeRgb(QByteArrayView bytes) {
    const ExifNumbers number(bytes);
    if (!number.valid()) return false;
    const auto find = [&](qint64 directory, quint32 tag) -> qint64 { // the place of its entry, 0 if there is none
        if (directory < 8) return 0;
        const int entries = int(number(directory, 2));
        for (qint64 entry = directory + 2, end = entry + qint64(entries) * 12; entry < end && entry + 12 <= number.exif.size(); entry += 12)
            if (number(entry, 2) == tag) return entry;
        return 0;
    };
    const auto below = [&](qint64 directory, quint32 tag) -> qint64 { // the directory that an entry leads to
        const qint64 entry = find(directory, tag);
        return entry > 0 && number(entry + 2, 2) == 4 && number(entry + 4, 4) == 1 ? number(entry + 8, 4) : 0;
    };
    const qint64 details = below(number(4, 4), 0x8769), space = find(details, 0xA001);
    if (space == 0 || number(space + 2, 2) != 3 || number(space + 8, 2) != 0xFFFF) return false;
    const qint64 index = find(below(details, 0xA005), 1);
    return index > 0 && number(index + 2, 2) == 2 && number(index + 4, 4) == 4 && number.exif.sliced(index + 8, 4) == QByteArrayView("R03\0", 4);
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
    if (!size.isValid() || (limit > 0 && qint64(size.width()) * size.height() > limit / bytes)) return {};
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

// Goes through the segments in front of the pixels of a JPEG file. The markers are found as libjpeg finds them: other bytes in front of
// one are passed over. `found` gets the marker, the place of what is in the segment and its length, and ends this with true.
template <typename Found>
bool findJpegSegment(QIODevice& source, Found found) {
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
        const QByteArray head = bytesAt(source, at, 2);
        if (head.isEmpty()) return false;
        const int length = (std::max)(2, int(qFromBigEndian<quint16>(head.constData())));
        if (found(marker, at + 2, length - 2)) return true;
        at += length;
        block.clear();
    }
    return false;
}

// Whether a JPEG file has the marker of Adobe's programs.
inline bool hasAdobeMarker(QIODevice& source) {
    return findJpegSegment(source, [&](int marker, qint64 at, int length) { return marker == 0xEE && length >= 12 && bytesAt(source, at, 5) == "Adobe"; });
}

// Whether a JPEG file is in Adobe RGB (1998) by its EXIF data, the first in the file. Not one with a profile: that says more, also if
// it can't be read.
inline bool jpegSaysAdobeRgb(QIODevice& source) {
    const QByteArray exif("Exif\0\0", 6), icc("ICC_PROFILE\0", 12);
    bool looked = false, adobe = false, profile = false;
    findJpegSegment(source, [&](int marker, qint64 at, int length) {
        if (marker == 0xE2 && length >= icc.size() && bytesAt(source, at, icc.size()) == icc) profile = true;
        if (marker == 0xE1 && !looked && length >= exif.size() && bytesAt(source, at, exif.size()) == exif) {
            looked = true;
            adobe = exifSaysAdobeRgb(bytesAt(source, at, length));
        }
        return profile || (looked && !adobe);
    });
    return adobe && !profile;
}

// What there is to say about the colours of a picture without a profile, if they aren't simply taken for sRGB.
enum class ColourNote { None, PlainInk, AdobeRgb };

// A picture in cyan, magenta, yellow and black becomes one in sRGB: by its own profile, or else as if each ink took away
// all of its colour, which `note` then says. Others stay as they are.
inline QImage inkToRgb(QImage image, ColourNote* note = nullptr) {
    if (image.format() != QImage::Format_CMYK8888) return image;
    if (image.colorSpace().colorModel() == QColorSpace::ColorModel::Cmyk) {
        const QImage shown = image.convertedToColorSpace(QColorSpace::SRgb, QImage::Format_RGB32);
        if (!shown.isNull()) return shown;
    }
    if (note) *note = ColourNote::PlainInk;
    image.setColorSpace({});
    image.convertTo(QImage::Format_RGB32);
    return image;
}

// Reads the picture that the reader has come to, in a format whose pixels the reader gets right or nearly so.
inline QImage readPage(QImageReader& reader, ColourNote* note = nullptr) {
    const QByteArray format = reader.format();
    if (format == "tiff") {
        const QImage::Format pixels = reader.imageFormat();
        const bool direct = pixels == QImage::Format_CMYK8888 || (pixels != QImage::Format_Invalid && QImage::toPixelFormat(pixels).bitsPerPixel() >= 64);
        if (direct && !tiffRowsAreWhole(*reader.device(), (std::max)(0, reader.currentImageNumber()), QImage::toPixelFormat(pixels).typeInterpretation() == QPixelFormat::FloatingPoint)) return {};
        QImage image = emptyPicture(reader, pixels);
        return reader.read(&image) ? inkToRgb(std::move(image), note) : QImage();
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
    if (format == "jpeg" && !image.isNull() && image.format() != QImage::Format_CMYK8888 && !image.colorSpace().isValid() && jpegSaysAdobeRgb(*reader.device())) {
        image.setColorSpace(QColorSpace::AdobeRgb);
        if (note) *note = ColourNote::AdobeRgb;
    }
    return inkToRgb(std::move(image), note);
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
// QImageReader::read, except for files with several pictures (readFirstPicture, readPage).
inline QImage readImage(QImageReader& reader, ColourNote* note = nullptr) {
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
    if (format != "tga" && format != "bmp") return readPage(reader, note);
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

// What the viewer is told about the file of a reader that selectFormat set up. turned is its transformation.
inline PictureFacts factsOf(const QImageReader& reader, QImageIOHandler::Transformations turned) {
    using Io = QImageIOHandler;
    constexpr Io::Transformation turns[] = {Io::TransformationNone, Io::TransformationMirror, Io::TransformationRotate180, Io::TransformationFlip,
        Io::TransformationFlipAndRotate90, Io::TransformationRotate90, Io::TransformationMirrorAndRotate90, Io::TransformationRotate270};
    const QSize stored = reader.size();
    return {QString::fromLatin1(reader.format()).toUpper(), turned.testFlag(Io::TransformationRotate90) ? stored.transposed() : stored,
            int(std::find(std::begin(turns), std::end(turns), Io::Transformation(turned.toInt())) - std::begin(turns)) + 1};
}
inline PictureFacts factsOf(const QImageReader& reader) { return factsOf(reader, transformation(reader)); }

} // namespace glancelot::detail
