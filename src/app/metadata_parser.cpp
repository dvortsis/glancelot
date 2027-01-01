#include "glancelot/metadata_parser.hpp"
#include "metadata_payload.hpp"
#include "metadata_raw_date.hpp"
#include "glancelot/io_scheduler.hpp"
#include "image_formats.hpp"
#include "shared_file_read.hpp"
#include <QFileInfo>
#include <QImageReader>
#include <QFile>
#include <QLocale>
#include <QDateTime>
#include <QSet>
#include <QStringConverter>
#include <QXmlStreamReader>
#include <cmath>
#include <cstring>

namespace glancelot {

namespace {

// Safe binary reading helpers with strict bounds checking.
inline quint16 readU16LE(const uchar* p) {
    return static_cast<quint16>(p[0] | (static_cast<quint16>(p[1]) << 8));
}

inline quint16 readU16BE(const uchar* p) {
    return static_cast<quint16>((static_cast<quint16>(p[0]) << 8) | p[1]);
}

inline quint32 readU32LE(const uchar* p) {
    return static_cast<quint32>(p[0] | (static_cast<quint32>(p[1]) << 8) |
                               (static_cast<quint32>(p[2]) << 16) | (static_cast<quint32>(p[3]) << 24));
}

inline quint32 readU32BE(const uchar* p) {
    return static_cast<quint32>((static_cast<quint32>(p[0]) << 24) | (static_cast<quint32>(p[1]) << 16) |
                               (static_cast<quint32>(p[2]) << 8) | p[3]);
}

inline qint32 readS32LE(const uchar* p) {
    return static_cast<qint32>(readU32LE(p));
}

inline qint32 readS32BE(const uchar* p) {
    return static_cast<qint32>(readU32BE(p));
}

// Every offset and length read from the file is a qint64 here, and canRead never adds
// them before comparing, so no value in the file can wrap a check (SAFETY-01).
struct TiffReader {
    const uchar* data = nullptr;
    qint64 size = 0;
    bool isLittleEndian = true;

    bool canRead(qint64 offset, qint64 len) const {
        return offset >= 0 && len >= 0 && offset <= size && len <= size - offset;
    }

    quint16 u16(qint64 offset) const {
        if (!canRead(offset, 2)) return 0;
        return isLittleEndian ? readU16LE(data + offset) : readU16BE(data + offset);
    }

    quint32 u32(qint64 offset) const {
        if (!canRead(offset, 4)) return 0;
        return isLittleEndian ? readU32LE(data + offset) : readU32BE(data + offset);
    }

    qint32 s32(qint64 offset) const {
        if (!canRead(offset, 4)) return 0;
        return isLittleEndian ? readS32LE(data + offset) : readS32BE(data + offset);
    }

    double rational(qint64 offset) const {
        if (!canRead(offset, 8)) return 0.0;
        const quint32 num = u32(offset);
        const quint32 den = u32(offset + 4);
        if (den == 0) return 0.0;
        return static_cast<double>(num) / static_cast<double>(den);
    }

    double srational(qint64 offset) const {
        if (!canRead(offset, 8)) return 0.0;
        const qint32 num = s32(offset);
        const qint32 den = s32(offset + 4);
        if (den == 0) return 0.0;
        return static_cast<double>(num) / static_cast<double>(den);
    }

    QString string(qint64 offset, qint64 count) const {
        if (count <= 0 || !canRead(offset, count)) return {};
        // Find NUL terminator or cap at count (max 4096)
        qsizetype len = static_cast<qsizetype>(std::min<qint64>(count, 4096));
        for (qsizetype i = 0; i < len; ++i) {
            if (data[offset + i] == '\0') {
                len = i;
                break;
            }
        }
        return QString::fromUtf8(reinterpret_cast<const char*>(data + offset), len).trimmed();
    }
};

void setRecordOrientation(MetadataRecord& record, int code) {
    record.orientationCode = code;
    switch (code) {
    case 1: record.orientationDescription = QStringLiteral("Normal (1)"); break;
    case 2: record.orientationDescription = QStringLiteral("Mirrored horizontal (2)"); break;
    case 3: record.orientationDescription = QStringLiteral("Rotated 180° (3)"); break;
    case 4: record.orientationDescription = QStringLiteral("Mirrored vertical (4)"); break;
    case 5: record.orientationDescription = QStringLiteral("Mirrored & 270° CW (5)"); break;
    case 6: record.orientationDescription = QStringLiteral("Rotated 90° CW (6)"); break;
    case 7: record.orientationDescription = QStringLiteral("Mirrored & 90° CW (7)"); break;
    case 8: record.orientationDescription = QStringLiteral("Rotated 270° CW (8)"); break;
    default: record.orientationDescription = QStringLiteral("Unknown"); break;
    }
    if (code == 5 || code == 6 || code == 7 || code == 8) {
        if (record.storedWidth > 0 && record.storedHeight > 0 &&
            record.displayWidth == record.storedWidth && record.displayHeight == record.storedHeight) {
            record.displayWidth = record.storedHeight;
            record.displayHeight = record.storedWidth;
        }
    }
}

// What one file has used of its caps, over all its metadata blocks.
struct ParseWork {
    QSet<qint64> visited; // directories of the current payload
    int directories = 0;
    int entries = 0;
    int xmpAttributes = 0;
    int xmpNamespaces = 0;
    qint64 xmpNamespaceLookups = 0;
    int xmpEntries = 0;        // list entries read, limited like the rows
    bool xmpKeywords = false;  // the record's keywords came from XMP
    QStringList languages;     // names of the interface language, best first; filled when first needed
};

bool itemsFull(const MetadataRecord& record) { return record.items.size() >= detail::kMaxMetadataItems; }

void parseTiffIFD(const TiffReader& tiff, qint64 ifdOffset, MetadataRecord& record,
                  ParseWork& work, int depth, const QString& parentCategory = QStringLiteral("Camera")) {
    if (depth > 16 || ifdOffset <= 0 || !tiff.canRead(ifdOffset, 2)) return;
    if (work.visited.contains(ifdOffset)) return; // Cycle protection
    if (work.directories >= detail::kMaxTiffDirectories) return;
    ++work.directories;
    work.visited.insert(ifdOffset);

    const quint16 numEntries = tiff.u16(ifdOffset);
    qint64 entryOffset = ifdOffset + 2;

    for (int i = 0; i < numEntries; ++i) {
        if (!tiff.canRead(entryOffset, 12)) break;
        if (work.entries >= detail::kMaxTiffEntries || itemsFull(record)) return;
        ++work.entries;

        const quint16 tag = tiff.u16(entryOffset);
        const quint16 type = tiff.u16(entryOffset + 2);
        const quint32 count = tiff.u32(entryOffset + 4);

        qint64 valueOffset = entryOffset + 8;
        // Determine type size
        int typeSize = 1;
        switch (type) {
        case 1: case 2: case 7: typeSize = 1; break; // BYTE, ASCII, UNDEFINED
        case 3: case 8: typeSize = 2; break;         // SHORT, SSHORT
        case 4: case 9: case 11: typeSize = 4; break;// LONG, SLONG, FLOAT
        case 5: case 10: case 12: typeSize = 8; break;// RATIONAL, SRATIONAL, DOUBLE
        default: typeSize = 1; break;
        }

        // 64-bit, so a count from the file cannot wrap the size: (2^32 - 1) * 8 fits.
        const qint64 totalBytes = static_cast<qint64>(count) * typeSize;
        if (totalBytes > 4) {
            valueOffset = tiff.u32(entryOffset + 8);
        }

        // A value that does not fit in the payload is skipped whole.
        if (tiff.canRead(valueOffset, totalBytes)) {
            // Process known tags
            switch (tag) {
            case 0x010F: // Make
                record.cameraMake = tiff.string(valueOffset, count);
                record.items.append(MetadataItem{QStringLiteral("Exif.Image.Make"), QStringLiteral("Camera Make"), record.cameraMake, record.cameraMake, QStringLiteral("Camera")});
                break;
            case 0x0110: // Model
                record.cameraModel = tiff.string(valueOffset, count);
                record.items.append(MetadataItem{QStringLiteral("Exif.Image.Model"), QStringLiteral("Camera Model"), record.cameraModel, record.cameraModel, QStringLiteral("Camera")});
                break;
            case 0x0112: { // Orientation
                const quint16 ori = tiff.u16(valueOffset);
                if (ori >= 1 && ori <= 8) {
                    setRecordOrientation(record, ori);
                    record.items.append(MetadataItem{QStringLiteral("Exif.Image.Orientation"), QStringLiteral("Orientation"), record.orientationDescription, QString::number(ori), QStringLiteral("Image")});
                }
                break;
            }
            case 0x0131: { // Software
                const QString sw = tiff.string(valueOffset, count);
                record.items.append(MetadataItem{QStringLiteral("Exif.Image.Software"), QStringLiteral("Software"), sw, sw, QStringLiteral("Summary")});
                break;
            }
            case 0x0132: { // DateTime
                const QString dt = tiff.string(valueOffset, count);
                if (record.dateTimeOriginal.isEmpty()) record.dateTimeOriginal = dt;
                record.items.append(MetadataItem{QStringLiteral("Exif.Image.DateTime"), QStringLiteral("Date / Time"), dt, dt, QStringLiteral("Summary")});
                break;
            }
            case 0x013B: { // Artist
                const QString artist = tiff.string(valueOffset, count);
                if (record.iptcCreator.isEmpty()) record.iptcCreator = artist;
                record.items.append(MetadataItem{QStringLiteral("Exif.Image.Artist"), QStringLiteral("Artist"), artist, artist, QStringLiteral("IPTC")});
                break;
            }
            case 0x8298: { // Copyright
                const QString copyright = tiff.string(valueOffset, count);
                if (record.iptcCopyright.isEmpty()) record.iptcCopyright = copyright;
                record.items.append(MetadataItem{QStringLiteral("Exif.Image.Copyright"), QStringLiteral("Copyright"), copyright, copyright, QStringLiteral("IPTC")});
                break;
            }
            case 0x8769: { // ExifIFD pointer
                const quint32 subOffset = tiff.u32(valueOffset);
                parseTiffIFD(tiff, subOffset, record, work, depth + 1, QStringLiteral("Camera"));
                break;
            }
            case 0x8825: { // GPSInfo IFD pointer
                const quint32 gpsOffset = tiff.u32(valueOffset);
                parseTiffIFD(tiff, gpsOffset, record, work, depth + 1, QStringLiteral("GPS"));
                break;
            }
            // --- Exif SubIFD Tags ---
            case 0x829A: { // ExposureTime
                const double val = tiff.rational(valueOffset);
                if (val > 0.0) {
                    if (val < 1.0) {
                        // Formatted as a double: 1/val from the file can exceed int (SAFETY-01).
                        record.exposureTime = QString::asprintf("1/%.0fs", std::round(1.0 / val));
                    } else {
                        record.exposureTime = QString::asprintf("%.1fs", val);
                    }
                    record.items.append(MetadataItem{QStringLiteral("Exif.Photo.ExposureTime"), QStringLiteral("Shutter Speed"), record.exposureTime, QString::number(val), QStringLiteral("Camera")});
                }
                break;
            }
            case 0x829D: { // FNumber
                const double val = tiff.rational(valueOffset);
                if (val > 0.0) {
                    record.fNumber = QString::asprintf("f/%.1f", val);
                    record.items.append(MetadataItem{QStringLiteral("Exif.Photo.FNumber"), QStringLiteral("Aperture"), record.fNumber, QString::number(val), QStringLiteral("Camera")});
                }
                break;
            }
            case 0x8822: { // ExposureProgram
                const quint16 prog = tiff.u16(valueOffset);
                const char* desc = "Unknown";
                switch (prog) {
                case 1: desc = "Manual"; break;
                case 2: desc = "Normal Program (Auto)"; break;
                case 3: desc = "Aperture Priority"; break;
                case 4: desc = "Shutter Priority"; break;
                case 5: desc = "Creative (Depth of Field)"; break;
                case 6: desc = "Action (High Shutter)"; break;
                case 7: desc = "Portrait Mode"; break;
                case 8: desc = "Landscape Mode"; break;
                }
                record.exposureProgram = QString::fromLatin1(desc);
                record.items.append(MetadataItem{QStringLiteral("Exif.Photo.ExposureProgram"), QStringLiteral("Exposure Program"), record.exposureProgram, QString::number(prog), QStringLiteral("Camera")});
                break;
            }
            case 0x8827: { // PhotographicSensitivity / ISO
                const quint16 iso = tiff.u16(valueOffset);
                record.isoRating = QString::number(iso);
                record.items.append(MetadataItem{QStringLiteral("Exif.Photo.ISOSpeedRatings"), QStringLiteral("ISO Speed"), record.isoRating, QString::number(iso), QStringLiteral("Camera")});
                break;
            }
            case 0x9003: { // DateTimeOriginal
                record.dateTimeOriginal = tiff.string(valueOffset, count);
                record.items.append(MetadataItem{QStringLiteral("Exif.Photo.DateTimeOriginal"), QStringLiteral("Date Captured"), record.dateTimeOriginal, record.dateTimeOriginal, QStringLiteral("Summary")});
                break;
            }
            case 0x9004: { // DateTimeDigitized
                record.dateTimeDigitized = tiff.string(valueOffset, count);
                record.items.append(MetadataItem{QStringLiteral("Exif.Photo.DateTimeDigitized"), QStringLiteral("Date Digitized"), record.dateTimeDigitized, record.dateTimeDigitized, QStringLiteral("Summary")});
                break;
            }
            case 0x9204: { // ExposureBiasValue
                const double val = tiff.srational(valueOffset);
                const QString formatted = QString::asprintf("%+.1f EV", val);
                record.items.append(MetadataItem{QStringLiteral("Exif.Photo.ExposureBiasValue"), QStringLiteral("Exposure Bias"), formatted, QString::number(val), QStringLiteral("Camera")});
                break;
            }
            case 0x9207: { // MeteringMode
                const quint16 mode = tiff.u16(valueOffset);
                const char* desc = "Unknown";
                switch (mode) {
                case 1: desc = "Average"; break;
                case 2: desc = "Center-Weighted Average"; break;
                case 3: desc = "Spot"; break;
                case 4: desc = "Multi-Spot"; break;
                case 5: desc = "Pattern / Multi-Segment"; break;
                case 6: desc = "Partial"; break;
                }
                record.meteringMode = QString::fromLatin1(desc);
                record.items.append(MetadataItem{QStringLiteral("Exif.Photo.MeteringMode"), QStringLiteral("Metering Mode"), record.meteringMode, QString::number(mode), QStringLiteral("Camera")});
                break;
            }
            case 0x9209: { // Flash
                const quint16 flash = tiff.u16(valueOffset);
                const bool fired = (flash & 0x01) != 0;
                record.flash = fired ? QStringLiteral("Flash fired") : QStringLiteral("Flash did not fire");
                record.items.append(MetadataItem{QStringLiteral("Exif.Photo.Flash"), QStringLiteral("Flash"), record.flash, QString::number(flash), QStringLiteral("Camera")});
                break;
            }
            case 0x920A: { // FocalLength
                const double val = tiff.rational(valueOffset);
                if (val > 0.0) {
                    record.focalLength = QString::asprintf("%.1f mm", val);
                    record.items.append(MetadataItem{QStringLiteral("Exif.Photo.FocalLength"), QStringLiteral("Focal Length"), record.focalLength, QString::number(val), QStringLiteral("Camera")});
                }
                break;
            }
            case 0xA001: { // ColorSpace
                const quint16 cs = tiff.u16(valueOffset);
                if (cs == 1) record.colorSpace = QStringLiteral("sRGB");
                else if (cs == 0xFFFF || cs == 2) record.colorSpace = QStringLiteral("Adobe RGB");
                record.items.append(MetadataItem{QStringLiteral("Exif.Photo.ColorSpace"), QStringLiteral("Color Space"), record.colorSpace, QString::number(cs), QStringLiteral("Image")});
                break;
            }
            case 0xA405: { // FocalLengthIn35mmFilm
                const quint16 fl35 = tiff.u16(valueOffset);
                if (fl35 > 0) {
                    record.focalLength35mm = QString::number(fl35) + QStringLiteral(" mm");
                    record.items.append(MetadataItem{QStringLiteral("Exif.Photo.FocalLengthIn35mmFilm"), QStringLiteral("35mm Equivalent"), record.focalLength35mm, QString::number(fl35), QStringLiteral("Camera")});
                }
                break;
            }
            case 0xA434: { // LensModel
                record.lensModel = tiff.string(valueOffset, count);
                record.items.append(MetadataItem{QStringLiteral("Exif.Photo.LensModel"), QStringLiteral("Lens Model"), record.lensModel, record.lensModel, QStringLiteral("Camera")});
                break;
            }
            // --- GPS Tags ---
            case 0x0001: { // GPSLatitudeRef
                const QString ref = tiff.string(valueOffset, count);
                if (!ref.isEmpty()) record.gpsLatitudeStr = ref;
                break;
            }
            case 0x0002: { // GPSLatitude (3 rationals: deg, min, sec)
                if (count >= 3 && tiff.canRead(valueOffset, 24)) {
                    const double deg = tiff.rational(valueOffset);
                    const double min = tiff.rational(valueOffset + 8);
                    const double sec = tiff.rational(valueOffset + 16);
                    double dec = deg + min / 60.0 + sec / 3600.0;
                    if (record.gpsLatitudeStr.startsWith(QLatin1Char('S'), Qt::CaseInsensitive)) dec = -dec;
                    record.latitude = dec;
                    record.hasGps = true;
                    // Whole degrees and minutes as doubles: a rational from the file can exceed int.
                    record.gpsLatitudeStr = QString::asprintf("%.0f° %.0f' %.1f\" %s",
                        std::trunc(deg), std::trunc(min), sec,
                        record.latitude >= 0.0 ? "N" : "S");
                    record.items.append(MetadataItem{QStringLiteral("Exif.GPSInfo.GPSLatitude"), QStringLiteral("Latitude"), record.gpsLatitudeStr, QString::number(dec), QStringLiteral("GPS")});
                }
                break;
            }
            case 0x0003: { // GPSLongitudeRef
                const QString ref = tiff.string(valueOffset, count);
                if (!ref.isEmpty()) record.gpsLongitudeStr = ref;
                break;
            }
            case 0x0004: { // GPSLongitude (3 rationals: deg, min, sec)
                if (count >= 3 && tiff.canRead(valueOffset, 24)) {
                    const double deg = tiff.rational(valueOffset);
                    const double min = tiff.rational(valueOffset + 8);
                    const double sec = tiff.rational(valueOffset + 16);
                    double dec = deg + min / 60.0 + sec / 3600.0;
                    if (record.gpsLongitudeStr.startsWith(QLatin1Char('W'), Qt::CaseInsensitive)) dec = -dec;
                    record.longitude = dec;
                    record.hasGps = true;
                    record.gpsLongitudeStr = QString::asprintf("%.0f° %.0f' %.1f\" %s",
                        std::trunc(deg), std::trunc(min), sec,
                        record.longitude >= 0.0 ? "E" : "W");
                    record.items.append(MetadataItem{QStringLiteral("Exif.GPSInfo.GPSLongitude"), QStringLiteral("Longitude"), record.gpsLongitudeStr, QString::number(dec), QStringLiteral("GPS")});
                }
                break;
            }
            case 0x0006: { // GPSAltitude
                const double alt = tiff.rational(valueOffset);
                record.altitude = alt;
                record.hasGps = true;
                record.gpsAltitudeStr = QString::asprintf("%.1f m", alt);
                record.items.append(MetadataItem{QStringLiteral("Exif.GPSInfo.GPSAltitude"), QStringLiteral("Altitude"), record.gpsAltitudeStr, QString::number(alt), QStringLiteral("GPS")});
                break;
            }
            default:
                break;
            }
        }

        entryOffset += 12;
    }

    // Follow next IFD pointer if present (e.g. IFD1 thumbnail)
    if (tiff.canRead(entryOffset, 4)) {
        const quint32 nextIfd = tiff.u32(entryOffset);
        if (nextIfd > 0 && nextIfd < tiff.size) {
            parseTiffIFD(tiff, nextIfd, record, work, depth + 1, parentCategory);
        }
    }
}

void parseTiffPayload(const uchar* data, qint64 size, MetadataRecord& record, ParseWork& work) {
    if (size < 8) return;
    TiffReader tiff;
    tiff.data = data;
    tiff.size = size;

    if (data[0] == 'I' && data[1] == 'I') {
        tiff.isLittleEndian = true;
    } else if (data[0] == 'M' && data[1] == 'M') {
        tiff.isLittleEndian = false;
    } else {
        return; // Not a valid TIFF header
    }

    const quint16 magic = tiff.u16(2);
    if (magic != 42 && magic != 0x002A) return;

    const quint32 firstIfd = tiff.u32(4);
    work.visited.clear();
    parseTiffIFD(tiff, firstIfd, record, work, 0);
}

// The size of the photo in a TIFF-based RAW file, or an invalid size if the header doesn't give it. The first directory
// often describes a small preview, so a directory marked as reduced doesn't count. In order: the crop a DNG asks for,
// the size in the Exif directory, the largest full image.
QSize rawSizeOf(const QByteArray& header) {
    TiffReader tiff;
    tiff.data = reinterpret_cast<const uchar*>(header.constData());
    tiff.size = header.size();
    if (header.startsWith(QByteArrayView("II*\0", 4))) tiff.isLittleEndian = true;
    else if (header.startsWith(QByteArrayView("MM\0*", 4))) tiff.isLittleEndian = false;
    else return {};

    struct Directory { qint64 offset; bool exif; };
    QList<Directory> pending{{tiff.u32(4), false}};
    QSet<qint64> visited;
    QSize crop, exif, largest;
    int entries = 0;
    while (!pending.isEmpty() && visited.size() < 32) {
        const Directory directory = pending.takeFirst();
        if (directory.offset <= 0 || !tiff.canRead(directory.offset, 2) || visited.contains(directory.offset)) continue;
        visited.insert(directory.offset);
        QSize image, defaultCrop, pixels;
        bool reduced = false;
        qint64 at = directory.offset + 2;
        for (int left = tiff.u16(directory.offset); left > 0 && tiff.canRead(at, 12) && entries < 4096; --left, ++entries, at += 12) {
            const quint16 type = tiff.u16(at + 2);
            const quint32 count = tiff.u32(at + 4);
            const auto number = [&](qint64 from, int index) -> double {
                if (type == 3) return tiff.u16(from + index * 2);
                if (type == 4) return tiff.u32(from + index * 4);
                return type == 5 ? tiff.rational(from + index * 8) : 0.0;
            };
            // Larger values are no image size, and would not fit an int.
            const auto side = [](double value) { return value >= 1.0 && value <= 1000000.0 ? int(value) : 0; };
            const int value = type == 5 ? 0 : side(number(at + 8, 0));
            switch (tiff.u16(at)) {
            case 0x00FE: reduced = (tiff.u32(at + 8) & 1) != 0; break; // NewSubfileType
            case 0x0100: image.setWidth(value); break;
            case 0x0101: image.setHeight(value); break;
            case 0xA002: pixels.setWidth(value); break;                // PixelXDimension
            case 0xA003: pixels.setHeight(value); break;
            case 0xC620: {                                             // DefaultCropSize
                const qint64 from = type == 3 ? at + 8 : tiff.u32(at + 8);
                if (count == 2 && tiff.canRead(from, type == 3 ? 4 : type == 4 ? 8 : 16)) defaultCrop = {side(number(from, 0)), side(number(from, 1))};
                break;
            }
            case 0x8769: pending.append({tiff.u32(at + 8), true}); break;
            case 0x014A: // SubIFDs: one offset is stored in the entry, more elsewhere
                for (quint32 i = 0; i < std::min<quint32>(count, 16); ++i)
                    pending.append({tiff.u32((count == 1 ? at + 8 : qint64(tiff.u32(at + 8))) + i * 4), false});
                break;
            }
        }
        if (directory.exif) {
            if (!pixels.isEmpty()) exif = pixels;
            continue;
        }
        pending.append({tiff.u32(at), false}); // the next directory in the chain
        if (reduced) continue;
        if (!defaultCrop.isEmpty()) crop = defaultCrop;
        if (qint64(image.width()) * image.height() > qint64(largest.width()) * largest.height()) largest = image;
    }
    return !crop.isEmpty() ? crop : !exif.isEmpty() ? exif : largest;
}

// One pass over the text the XML parser would get. It splits markup as the parser does, up to the parser's first
// error, so it never counts less than the parser would read. False: over a limit, or a DTD, which XMP doesn't allow.
bool xmpWithinLimits(QStringView xmp, ParseWork& work) {
    qsizetype i = 0;
    const auto skipPast = [&](QLatin1StringView open, QLatin1StringView close) {
        if (!xmp.sliced(i).startsWith(open)) return false;
        const qsizetype end = xmp.indexOf(close, i + open.size());
        i = end < 0 ? xmp.size() : end + close.size();
        return true;
    };
    while ((i = xmp.indexOf(u'<', i)) >= 0) {
        const QStringView rest = xmp.sliced(i);
        // The XML declaration holds quoted values, so it is read as a tag.
        const bool declaration = rest.startsWith(QLatin1StringView("<?xml")) && rest.size() > 5 && rest[5].isSpace();
        if (skipPast(QLatin1StringView("<!--"), QLatin1StringView("-->"))) continue;
        if (skipPast(QLatin1StringView("<![CDATA["), QLatin1StringView("]]>"))) continue;
        if (!declaration && skipPast(QLatin1StringView("<?"), QLatin1StringView("?>"))) continue;
        if (rest.startsWith(QLatin1StringView("<!"))) return false;
        int attributes = 0, namespaces = 0;
        qsizetype name = ++i;
        for (; i < xmp.size() && xmp[i] != u'>'; ++i) {
            const QChar c = xmp[i];
            if (c == u'"' || c == u'\'') {
                i = xmp.indexOf(c, i + 1);
                if (i < 0) return true; // the parser stops here too
                name = i + 1;
            } else if (c == u'=') {
                if (++attributes > detail::kMaxXmpElementAttributes || ++work.xmpAttributes > detail::kMaxXmpAttributes) return false;
                if (xmp.sliced(name).startsWith(QLatin1StringView("xmlns")) &&
                    (++namespaces > detail::kMaxXmpElementNamespaces || ++work.xmpNamespaces > detail::kMaxXmpNamespaces)) return false;
            } else if (!c.isSpace() && xmp[i - 1].isSpace()) {
                name = i;
            }
        }
        if (rest.size() > 1 && rest[1] == u'/') continue; // an end tag looks nothing up
        work.xmpNamespaceLookups += (1 + qint64(attributes)) * work.xmpNamespaces;
        if (work.xmpNamespaceLookups > detail::kMaxXmpNamespaceLookups) return false;
    }
    return true;
}

// The properties the pane shows. Keywords are the one list in the record, so their row has no text member.
struct XmpField {
    QLatin1StringView name;
    QLatin1StringView key;
    QLatin1StringView label;
    QString MetadataRecord::*text;
};
constexpr XmpField kXmpFields[] = {
    {QLatin1StringView("title"), QLatin1StringView("XMP.dc.title"), QLatin1StringView("Title"), &MetadataRecord::iptcTitle},
    {QLatin1StringView("creator"), QLatin1StringView("XMP.dc.creator"), QLatin1StringView("Creator"), &MetadataRecord::iptcCreator},
    {QLatin1StringView("description"), QLatin1StringView("XMP.dc.description"), QLatin1StringView("Description"), &MetadataRecord::iptcDescription},
    {QLatin1StringView("rights"), QLatin1StringView("XMP.dc.rights"), QLatin1StringView("Copyright"), &MetadataRecord::iptcCopyright},
    {QLatin1StringView("subject"), QLatin1StringView("XMP.dc.subject"), QLatin1StringView("Keywords"), nullptr},
};

// The field a Dublin Core name fills, or null: another name, or a field that already has a value.
const XmpField* openXmpField(QStringView nameSpace, QStringView name, const MetadataRecord& record) {
    if (!nameSpace.isEmpty() && !nameSpace.startsWith(QLatin1StringView("http://purl.org/dc/"))) return nullptr;
    for (const XmpField& field : kXmpFields) {
        if (name != field.name) continue;
        return (field.text ? (record.*field.text).isEmpty() : record.iptcKeywords.isEmpty()) ? &field : nullptr;
    }
    return nullptr;
}

// Several values share one row. A property without a value adds none.
void addXmpRow(const XmpField& field, const QStringList& values, MetadataRecord& record, ParseWork& work) {
    if (values.isEmpty() || itemsFull(record)) return;
    const QString text = values.join(QStringLiteral(", "));
    if (field.text) {
        record.*field.text = text;
    } else {
        record.iptcKeywords = values;
        work.xmpKeywords = true;
    }
    record.items.append(MetadataItem{field.key, field.label, text, text, QStringLiteral("IPTC")});
}

// How well a language alternative suits the reader, lower is better: the interface language, another region of that
// language, the default entry, any other. The interface language is chosen as app/main.cpp chooses the translation.
qsizetype xmpLanguageRank(QStringView language, ParseWork& work) {
    if (work.languages.isEmpty()) {
        const QString requested = qEnvironmentVariable("GLANCELOT_LANGUAGE");
        const QStringList all = (requested.isEmpty() ? QLocale() : QLocale(requested)).uiLanguages();
        // The names of the first language only: a second language of the system does not outrank the default entry.
        for (const QString& name : all)
            if (name.section(u'-', 0, 0) == all.first().section(u'-', 0, 0)) work.languages.append(name);
        if (work.languages.isEmpty()) work.languages.append(QStringLiteral("en"));
        // An entry for the language as a whole comes before one for another region.
        const QString whole = work.languages.first().section(u'-', 0, 0);
        if (!work.languages.contains(whole)) work.languages.append(whole);
    }
    const QString name = language.toString().replace(u'_', u'-');
    const qsizetype count = work.languages.size();
    for (qsizetype i = 0; i < count; ++i)
        if (name.compare(work.languages[i], Qt::CaseInsensitive) == 0) return i;
    if (name.section(u'-', 0, 0).compare(work.languages.first().section(u'-', 0, 0), Qt::CaseInsensitive) == 0) return count;
    return name.compare(QLatin1StringView("x-default"), Qt::CaseInsensitive) == 0 ? count + 1 : count + 2;
}

// The values of the property the reader is at: the best entry of an rdf:Alt, all entries of an rdf:Seq or rdf:Bag, or
// its plain text. Reads to the end of the property and skips elements it doesn't know. If the packet ends first, the
// complete entries count and a value that was cut off does not.
QStringList readXmpValues(QXmlStreamReader& xml, ParseWork& work) {
    QStringList list;
    QString text, best;
    qsizetype bestRank = 0;
    for (;;) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::EndElement) break;
        if (token == QXmlStreamReader::Invalid || token == QXmlStreamReader::EndDocument) {
            text.clear();
            break;
        }
        if (token == QXmlStreamReader::Characters) text += xml.text();
        if (token != QXmlStreamReader::StartElement) continue;
        const bool alternatives = xml.name() == QLatin1StringView("Alt");
        if (!alternatives && xml.name() != QLatin1StringView("Seq") && xml.name() != QLatin1StringView("Bag")) {
            xml.skipCurrentElement();
            continue;
        }
        while (xml.readNextStartElement()) {
            if (xml.name() != QLatin1StringView("li") || work.xmpEntries >= detail::kMaxMetadataItems) {
                xml.skipCurrentElement();
                continue;
            }
            const QString language = xml.attributes().value(QLatin1StringView("xml:lang")).toString();
            const QString value = xml.readElementText(QXmlStreamReader::SkipChildElements).trimmed();
            if (xml.hasError() || value.isEmpty()) continue;
            ++work.xmpEntries;
            if (!alternatives) {
                list.append(value);
            } else if (const qsizetype rank = xmpLanguageRank(language, work); best.isEmpty() || rank < bestRank) {
                best = value;
                bestRank = rank;
            }
        }
    }
    if (!best.isEmpty()) return {best};
    text = text.trimmed();
    if (list.isEmpty() && !text.isEmpty()) list.append(text);
    return list;
}

// At a start element. False, and nothing read, if it is no property the pane still needs.
bool readXmpProperty(QXmlStreamReader& xml, MetadataRecord& record, ParseWork& work) {
    const XmpField* field = openXmpField(xml.namespaceUri(), xml.name(), record);
    if (!field) return false;
    addXmpRow(*field, readXmpValues(xml, work), record, work);
    return true;
}

// One rdf:Description: simple properties can be attributes, the others are child elements. Anything else is skipped
// whole, because it can hold the title of another image, such as one placed in this one.
void readXmpDescription(QXmlStreamReader& xml, MetadataRecord& record, ParseWork& work) {
    const QXmlStreamAttributes attributes = xml.attributes();
    for (const QXmlStreamAttribute& attribute : attributes) {
        const QString value = attribute.value().trimmed().toString();
        const XmpField* field = value.isEmpty() ? nullptr : openXmpField(attribute.namespaceUri(), attribute.name(), record);
        if (field) addXmpRow(*field, {value}, record, work);
    }
    while (!itemsFull(record) && xml.readNextStartElement())
        if (!readXmpProperty(xml, record, work)) xml.skipCurrentElement();
}

void parseXmpPayload(const QByteArray& xmpData, MetadataRecord& record, ParseWork& work) {
    if (xmpData.isEmpty()) return;
    // XMP is Unicode. Decoding it here makes the check and the parser read the same characters, whatever it declares.
    QStringDecoder decode(QStringConverter::encodingForData(xmpData, u'<').value_or(QStringConverter::Utf8));
    const QString text = decode(xmpData);
    if (!xmpWithinLimits(text, work)) return;
    QXmlStreamReader xml(text);

    while (!xml.atEnd() && !itemsFull(record)) {
        if (xml.readNext() != QXmlStreamReader::StartElement) continue;
        if (xml.name() == QLatin1StringView("Description")) readXmpDescription(xml, record, work);
        else readXmpProperty(xml, record, work);
    }
}

void parseIptcPayload(const uchar* data, qint64 size, MetadataRecord& record, const ParseWork& work) {
    qint64 i = 0;
    while (size - i >= 5 && !itemsFull(record)) {
        if (data[i] == 0x1C) { // IPTC tag marker
            const quint8 recordNum = data[i + 1];
            const quint8 datasetNum = data[i + 2];
            const quint16 dataLen = readU16BE(data + i + 3);
            i += 5;
            if (dataLen > size - i) break;

            if (recordNum == 2) { // Application Record
                const QString val = QString::fromUtf8(reinterpret_cast<const char*>(data + i), dataLen).trimmed();
                switch (datasetNum) {
                case 5: // Object Name / Title
                    if (record.iptcTitle.isEmpty()) record.iptcTitle = val;
                    record.items.append(MetadataItem{QStringLiteral("IPTC.Application2.ObjectName"), QStringLiteral("Title"), val, val, QStringLiteral("IPTC")});
                    break;
                case 25: // Keywords
                    if (!work.xmpKeywords && !val.isEmpty()) record.iptcKeywords.append(val); // the first source with a value keeps the field
                    record.items.append(MetadataItem{QStringLiteral("IPTC.Application2.Keywords"), QStringLiteral("Keyword"), val, val, QStringLiteral("IPTC")});
                    break;
                case 80: // By-line
                    if (record.iptcCreator.isEmpty()) record.iptcCreator = val;
                    record.items.append(MetadataItem{QStringLiteral("IPTC.Application2.Byline"), QStringLiteral("Creator / Author"), val, val, QStringLiteral("IPTC")});
                    break;
                case 116: // Copyright Notice
                    if (record.iptcCopyright.isEmpty()) record.iptcCopyright = val;
                    record.items.append(MetadataItem{QStringLiteral("IPTC.Application2.CopyrightNotice"), QStringLiteral("Copyright"), val, val, QStringLiteral("IPTC")});
                    break;
                case 120: // Caption / Abstract
                    if (record.iptcDescription.isEmpty()) record.iptcDescription = val;
                    record.items.append(MetadataItem{QStringLiteral("IPTC.Application2.Caption"), QStringLiteral("Description"), val, val, QStringLiteral("IPTC")});
                    break;
                }
            }
            i += dataLen;
        } else {
            ++i;
        }
    }
}

} // namespace

QSize detail::rawPhotoSize(const QByteArray& header) { return rawSizeOf(header); }

void detail::parseMetadataHeader(const QByteArray& headerBytes, MetadataRecord& record) {
    const uchar* raw = reinterpret_cast<const uchar*>(headerBytes.constData());
    const qint64 rawSize = headerBytes.size();
    ParseWork work;

    if (rawSize >= 4) {
        // Format Dispatch
        if (raw[0] == 0xFF && raw[1] == 0xD8) {
            // --- JPEG ---
            qint64 pos = 2;
            while (rawSize - pos >= 4) {
                if (raw[pos] != 0xFF) {
                    ++pos;
                    continue;
                }
                const quint8 marker = raw[pos + 1];
                if (marker == 0xDA || marker == 0xD9) { // SOS (Start of Scan) or EOI
                    break;
                }
                const quint16 segmentLen = readU16BE(raw + pos + 2);
                if (segmentLen < 2 || segmentLen > rawSize - pos - 2) {
                    break;
                }

                const uchar* payload = raw + pos + 4;
                const int payloadLen = segmentLen - 2;

                if (marker == 0xE1) { // APP1 (Exif or XMP)
                    if (payloadLen >= 6 && std::memcmp(payload, "Exif\0\0", 6) == 0) {
                        parseTiffPayload(payload + 6, payloadLen - 6, record, work);
                    } else if (payloadLen >= 29 && std::memcmp(payload, "http://ns.adobe.com/xap/1.0/\0", 29) == 0) {
                        const QByteArray xmp(reinterpret_cast<const char*>(payload + 29), payloadLen - 29);
                        parseXmpPayload(xmp, record, work);
                    }
                } else if (marker == 0xED) { // APP13 (Photoshop 3.0 / IPTC)
                    if (payloadLen >= 14 && std::memcmp(payload, "Photoshop 3.0\0", 14) == 0) {
                        parseIptcPayload(payload + 14, payloadLen - 14, record, work);
                    }
                } else if (marker == 0xE2) { // APP2 (ICC Profile)
                    if (payloadLen >= 12 && std::memcmp(payload, "ICC_PROFILE\0", 12) == 0) {
                        record.colorSpace = QStringLiteral("ICC Profile");
                    }
                }

                pos += 2 + segmentLen;
            }
        } else if (rawSize >= 8 && std::memcmp(raw, "\x89PNG\r\n\x1a\n", 8) == 0) {
            // --- PNG ---
            // 64-bit and subtraction-only checks: a chunk length from the file can neither wrap
            // the bounds check nor move pos backwards (SAFETY-01).
            qint64 pos = 8;
            while (rawSize - pos >= 8) {
                const quint32 chunkLen = readU32BE(raw + pos);
                const char* chunkType = reinterpret_cast<const char*>(raw + pos + 4);
                pos += 8;
                if (chunkLen > rawSize - pos) break;

                if (std::memcmp(chunkType, "eXIf", 4) == 0) {
                    parseTiffPayload(raw + pos, chunkLen, record, work);
                } else if (itemsFull(record)) {
                    break;
                } else if (std::memcmp(chunkType, "tEXt", 4) == 0 || std::memcmp(chunkType, "iTXt", 4) == 0) {
                    // Keyword / null / text
                    const char* textPtr = reinterpret_cast<const char*>(raw + pos);
                    const qsizetype textLen = static_cast<qsizetype>(chunkLen);
                    qsizetype keyLen = 0;
                    while (keyLen < textLen && textPtr[keyLen] != '\0') ++keyLen;
                    if (keyLen < textLen) {
                        const QString key = QString::fromUtf8(textPtr, keyLen);
                        const QString val = QString::fromUtf8(textPtr + keyLen + 1, textLen - keyLen - 1).trimmed();
                        if (key.compare(QStringLiteral("Title"), Qt::CaseInsensitive) == 0) record.iptcTitle = val;
                        else if (key.compare(QStringLiteral("Author"), Qt::CaseInsensitive) == 0) record.iptcCreator = val;
                        else if (key.compare(QStringLiteral("Description"), Qt::CaseInsensitive) == 0) record.iptcDescription = val;
                        else if (key.compare(QStringLiteral("Copyright"), Qt::CaseInsensitive) == 0) record.iptcCopyright = val;
                        record.items.append(MetadataItem{QStringLiteral("PNG.Text.") + key, key, val, val, QStringLiteral("IPTC")});
                    }
                }

                pos += static_cast<qint64>(chunkLen) + 4; // Skip CRC
            }
        } else if (rawSize >= 12 && std::memcmp(raw, "RIFF", 4) == 0 && std::memcmp(raw + 8, "WEBP", 4) == 0) {
            // --- WebP ---
            qint64 pos = 12;
            while (rawSize - pos >= 8) {
                const char* chunkType = reinterpret_cast<const char*>(raw + pos);
                const quint32 chunkLen = readU32LE(raw + pos + 4);
                pos += 8;
                if (chunkLen > rawSize - pos) break;

                if (std::memcmp(chunkType, "EXIF", 4) == 0) {
                    const uchar* exifData = raw + pos;
                    qint64 exifLen = chunkLen;
                    if (exifLen >= 6 && std::memcmp(exifData, "Exif\0\0", 6) == 0) {
                        exifData += 6;
                        exifLen -= 6;
                    }
                    parseTiffPayload(exifData, exifLen, record, work);
                } else if (std::memcmp(chunkType, "XMP ", 4) == 0) {
                    const QByteArray xmp(reinterpret_cast<const char*>(raw + pos), static_cast<qsizetype>(chunkLen));
                    parseXmpPayload(xmp, record, work);
                }

                pos += static_cast<qint64>(chunkLen) + (chunkLen % 2); // WebP chunks are padded to 2-byte boundary
            }
        } else if ((raw[0] == 'I' && raw[1] == 'I') || (raw[0] == 'M' && raw[1] == 'M')) {
            // --- TIFF ---
            parseTiffPayload(raw, rawSize, record, work);
        }
    }
}

MetadataRecord MetadataParser::parse(const QString& filePath, quint64 generation, qint64 maxReadBytes) {
    MetadataRecord record;
    record.generation = generation;
    record.filePath = filePath;

    QFileInfo info(filePath);
    const detail::FileStamp stamp = detail::fileStamp(filePath);
    if (!stamp.file) {
        record.valid = false;
        return record;
    }

    record.valid = true;
    record.fileName = info.fileName();
    record.fileSize = stamp.size;

    // One short-lived shared-delete handle serves the reader and the header read,
    // so parsing never blocks deleting or renaming the image away (EN-11).
    // An unreadable file keeps its name and size, as before; format and headers stay empty.
    QFile source;
    (void)detail::openSharedRead(source, filePath);

    // Query basic metadata with QImageReader without decoding full pixels. A RAW file's come from its header, below.
    const bool raw = detail::isRawFile(filePath);
    QSize size;
    QImageIOHandler::Transformations transform = QImageIOHandler::TransformationNone;
    if (raw) {
        record.fileFormat = info.suffix().toUpper();
    } else {
        QImageReader reader;
        if (detail::selectFormat(reader, source)) {
            record.fileFormat = QString::fromLatin1(reader.format()).toUpper();
            size = reader.size();
            transform = detail::transformation(reader);
        }
    }
    record.storedWidth = size.width();
    record.storedHeight = size.height();

    if (transform.testFlag(QImageIOHandler::TransformationRotate90)) { // orientations 5 to 8
        record.displayWidth = size.height();
        record.displayHeight = size.width();
    } else {
        record.displayWidth = size.width();
        record.displayHeight = size.height();
    }

    switch (transform) {
    case QImageIOHandler::TransformationNone:
        record.orientationCode = 1;
        record.orientationDescription = QStringLiteral("Normal (1)");
        break;
    case QImageIOHandler::TransformationMirror:
        record.orientationCode = 2;
        record.orientationDescription = QStringLiteral("Mirrored horizontal (2)");
        break;
    case QImageIOHandler::TransformationRotate180:
        record.orientationCode = 3;
        record.orientationDescription = QStringLiteral("Rotated 180° (3)");
        break;
    case QImageIOHandler::TransformationFlip:
        record.orientationCode = 4;
        record.orientationDescription = QStringLiteral("Mirrored vertical (4)");
        break;
    case QImageIOHandler::TransformationFlipAndRotate90:
        record.orientationCode = 5;
        record.orientationDescription = QStringLiteral("Mirrored & 270° (5)");
        break;
    case QImageIOHandler::TransformationRotate90:
        record.orientationCode = 6;
        record.orientationDescription = QStringLiteral("Rotated 90° CW (6)");
        break;
    case QImageIOHandler::TransformationMirrorAndRotate90:
        record.orientationCode = 7;
        record.orientationDescription = QStringLiteral("Mirrored & 90° CW (7)");
        break;
    case QImageIOHandler::TransformationRotate270:
        record.orientationCode = 8;
        record.orientationDescription = QStringLiteral("Rotated 270° CW (8)");
        break;
    }

    record.bitDepth = 8;
    record.colorSpace = QStringLiteral("sRGB");

    // Bounded binary read of headers through IoScheduler priority
    QByteArray headerBytes;
    if (source.isOpen() && source.seek(0)) {
        headerBytes = source.read(maxReadBytes);
    }
    source.close();

    detail::parseMetadataHeader(headerBytes, record);
    if (raw) {
        const QSize photo = rawSizeOf(headerBytes);
        record.storedWidth = record.displayWidth = photo.width();
        record.storedHeight = record.displayHeight = photo.height();
        setRecordOrientation(record, record.orientationCode); // turns the display size
        // CR3, RAF, ORF and RW2, which the reader above doesn't know: the date taken, as it is written there.
        if (const auto date = detail::rawDate(headerBytes, record.fileSize); date && !date->text.trimmed().isEmpty()) {
            record.dateTimeOriginal = QString::fromUtf8(date->text).trimmed();
            record.items.append(MetadataItem{QStringLiteral("Exif.Photo.DateTimeOriginal"), QStringLiteral("Date Captured"), record.dateTimeOriginal, record.dateTimeOriginal, QStringLiteral("Summary")});
        }
    }

    // Append primary summary tags if not already present
    record.items.prepend(MetadataItem{
        QStringLiteral("File.Size"),
        QStringLiteral("File Size"),
        QString::asprintf("%.1f KB (%lld bytes)", record.fileSize / 1024.0, record.fileSize),
        QString::number(record.fileSize),
        QStringLiteral("Summary")
    });

    if (record.displayWidth > 0 && record.displayHeight > 0) {
        const double mp = (record.displayWidth * static_cast<double>(record.displayHeight)) / 1000000.0;
        record.items.prepend(MetadataItem{
            QStringLiteral("Image.Dimensions"),
            QStringLiteral("Dimensions"),
            QString::asprintf("%d × %d (%.1f MP)", record.displayWidth, record.displayHeight, mp),
            QString::asprintf("%dx%d", record.storedWidth, record.storedHeight),
            QStringLiteral("Image")
        });
    }

    record.items.prepend(MetadataItem{
        QStringLiteral("File.Name"),
        QStringLiteral("File Name"),
        record.fileName,
        record.fileName,
        QStringLiteral("Summary")
    });

    record.hasMetadata = record.items.size() > 2 || record.hasGps || !record.cameraModel.isEmpty();
    return record;
}

} // namespace glancelot
