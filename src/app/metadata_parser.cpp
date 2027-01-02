#include "glancelot/metadata_parser.hpp"
#include "metadata_payload.hpp"
#include "metadata_text.hpp"
#include "metadata_raw_date.hpp"
#include "glancelot/io_scheduler.hpp"
#include "image_formats.hpp"
#include "shared_file_read.hpp"
#include <QCryptographicHash>
#include "fs_revision.hpp"
#include "opened_online.hpp"
#include <QFileInfo>
#include <QFile>
#include <QLocale>
#include <QDateTime>
#include <QSet>
#include <QStringConverter>
#include <QXmlStreamReader>
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <optional>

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
    qint64 length = 0;   // how long the block is in the file; `size` is how much of its beginning has been read
    QByteArrayView late; // another part of it, which starts at lateAt, not before `size`
    qint64 lateAt = 0;

    static bool fits(qint64 offset, qint64 len, qint64 size) {
        return offset >= 0 && len >= 0 && offset <= size && len <= size - offset;
    }
    bool canRead(qint64 offset, qint64 len) const { return fits(offset, len, size) || fits(offset - lateAt, len, late.size()); }
    bool inside(qint64 offset, qint64 len) const { return fits(offset, len, std::max(length, size)); }
    // Only after canRead.
    const uchar* at(qint64 offset) const { return offset < size ? data + offset : reinterpret_cast<const uchar*>(late.data()) + (offset - lateAt); }

    quint16 u16(qint64 offset) const {
        if (!canRead(offset, 2)) return 0;
        return isLittleEndian ? readU16LE(at(offset)) : readU16BE(at(offset));
    }

    quint32 u32(qint64 offset) const {
        if (!canRead(offset, 4)) return 0;
        return isLittleEndian ? readU32LE(at(offset)) : readU32BE(at(offset));
    }

    qint32 s32(qint64 offset) const {
        if (!canRead(offset, 4)) return 0;
        return isLittleEndian ? readS32LE(at(offset)) : readS32BE(at(offset));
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
        const QByteArrayView field(at(offset), static_cast<qsizetype>(std::min<qint64>(count, 4096)));
        const qsizetype end = field.indexOf('\0');
        if (end < 0 && count > field.size()) return detail::fileText(field, true).trimmed() + QChar(0x2026);
        return detail::fileText(end < 0 ? field : field.first(end)).trimmed();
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
    qint64 bytes = 0;          // of the blocks and texts that were looked at, each time again
    std::stop_token stop;      // the photo was passed
    QSet<qint64> blocks;       // the XMP, IPTC and other blocks of the current payload that were read, by their place
    MetadataRecord iptc;       // what IPTC says in the fields that XMP has too; settle() decides
    QSet<const void*> fromXmp; // the record's fields that XMP filled
    QByteArray iptcDigest;     // the checksum of the IPTC block when a program last wrote it together with the XMP
    QList<QByteArray> iptcSums; // the checksums of the block as it is, without and with the zeros behind it
    struct Gps { QString latitudeRef, longitudeRef; std::optional<double> latitude, longitude, altitude; bool belowSea = false; } gps;
    bool uncalibrated = false; // the current payload: EXIF names no colour space, and the interoperability index is Adobe RGB's
    bool adobeRgb = false;
    qsizetype colorSpaceRow = -1; // its row in the record
    QStringList languages;     // names of the interface language, best first; filled when first needed
};

// At the limit the file may have more.
bool itemsFull(MetadataRecord& record) {
    if (record.items.size() < detail::kMaxMetadataItems) return false;
    record.leftOut = true;
    return true;
}
// Counts what is looked at next against the one budget of the whole file. False: the budget is used up, or the photo was passed.
bool spend(MetadataRecord& record, ParseWork& work, qint64 bytes, int entries = 1) {
    if (work.stop.stop_requested()) return false;
    if (bytes > detail::kMaxMetadataWork - work.bytes || entries > detail::kMaxTiffEntries - work.entries) { record.leftOut = true; return false; }
    work.bytes += bytes;
    work.entries += entries;
    return true;
}
// The bytes of one block of a file: EXIF, XMP, IPTC, Photoshop's resources, a colour profile or a PNG text. Every function that reads a
// block takes this class, and only takeBlock makes one, so no block can be read that wasn't counted.
class CountedBlock {
public:
    const uchar* data() const { return data_; }
    qint64 size() const { return size_; }
    QByteArrayView view() const { return {data_, qsizetype(size_)}; }

private:
    CountedBlock(const uchar* data, qint64 size) : data_(data), size_(size) {}
    const uchar* data_;
    qint64 size_;
    friend std::optional<CountedBlock> takeBlock(MetadataRecord&, ParseWork&, const uchar*, qint64, qint64);
};
// The whole block counts, whoever reads how much of it. Nothing if that is over the budget, or if the photo was passed. Many entries
// can name the same block: with its `place` it is there for the first one only.
std::optional<CountedBlock> takeBlock(MetadataRecord& record, ParseWork& work, const uchar* data, qint64 size, qint64 place = -1) {
    if (place >= 0) {
        const auto before = work.blocks.size();
        work.blocks.insert(place);
        if (work.blocks.size() == before) return {};
    }
    if (!spend(record, work, size, 0)) return {};
    return CountedBlock(data, size);
}

// Cameras say Adobe RGB in two places: EXIF calls the colour space "not calibrated", and the interoperability directory has the
// index R03. The first alone can be any colour space.
bool hasAdobeRgbIndex(const TiffReader& tiff, qint64 directory) {
    if (directory <= 0 || !tiff.canRead(directory, 2)) return false;
    const int entries = (std::min)(int(tiff.u16(directory)), 16);
    for (int i = 0; i < entries; ++i) {
        const qint64 entry = directory + 2 + 12 * i;
        if (!tiff.canRead(entry, 12)) return false;
        if (tiff.u16(entry) == 0x0001) return tiff.u16(entry + 2) == 2 && tiff.u32(entry + 4) == 4 && tiff.string(entry + 8, 4) == QLatin1String("R03");
    }
    return false;
}
void nameAdobeRgb(MetadataRecord& record, const ParseWork& work) {
    if (!work.uncalibrated || !work.adobeRgb) return;
    if (record.colorSpace.isEmpty()) record.colorSpace = QStringLiteral("Adobe RGB"); // a profile says more
    record.items[work.colorSpaceRow].value = QStringLiteral("Adobe RGB");
}

// META-01-FULL: the list of raw tags. Each block has its own limit, so that the hundreds of settings that Camera Raw writes as XMP
// don't push out the others; what comes after it is only counted.
bool rawTagsFull(MetadataRecord& record, RawTag::Block block) {
    return record.rawTagCounts[std::size_t(block)]++ >= detail::kMaxRawTags;
}
// What can't be read either lies outside of its block, which is damage, or past the part of the file that was read.
void noteUnread(const TiffReader& tiff, qint64 offset, qint64 len, MetadataRecord& record) {
    (tiff.inside(offset, len) ? record.leftOut : record.damaged) = true;
}
constexpr quint16 kXmpTag = 0x02BC, kIptcTag = 0x83BB, kPhotoshopTag = 0x8649, kMakerNote = 0x927C, kUserComment = 0x9286;
// Text in two-byte characters: the fields that Windows adds, and a comment in Unicode.
QString wideText(const uchar* bytes, qint64 size, bool little) {
    QString text;
    for (qint64 i = 0; i + 1 < size && text.size() <= detail::kMaxDisplayText; i += 2) {
        const quint16 c = little ? readU16LE(bytes + i) : readU16BE(bytes + i);
        if (c == 0) break;
        text += QChar(c);
    }
    return text;
}
// A few numbers as the file has them, such as "1/250". Empty for a type that isn't known.
QString rawNumbers(const TiffReader& tiff, int type, int count, qint64 offset) {
    QStringList values;
    for (int i = 0; i < count; ++i) {
        switch (type) {
        case 1: values << QString::number(*tiff.at(offset + i)); break;
        case 6: values << QString::number(qint8(*tiff.at(offset + i))); break;
        case 3: values << QString::number(tiff.u16(offset + i * 2)); break;
        case 8: values << QString::number(qint16(tiff.u16(offset + i * 2))); break;
        case 4: case 13: values << QString::number(tiff.u32(offset + i * 4)); break;
        case 9: values << QString::number(tiff.s32(offset + i * 4)); break;
        case 5: values << QStringLiteral("%1/%2").arg(tiff.u32(offset + i * 8)).arg(tiff.u32(offset + i * 8 + 4)); break;
        case 10: values << QStringLiteral("%1/%2").arg(tiff.s32(offset + i * 8)).arg(tiff.s32(offset + i * 8 + 4)); break;
        case 11: values << QString::number(std::bit_cast<float>(tiff.u32(offset + i * 4))); break;
        case 12: {
            const quint64 first = tiff.u32(offset + i * 8), second = tiff.u32(offset + i * 8 + 4);
            values << QString::number(std::bit_cast<double>(tiff.isLittleEndian ? second << 32 | first : first << 32 | second));
            break;
        }
        }
    }
    return values.join(QStringLiteral(", "));
}
void listTiffTag(const TiffReader& tiff, const QString& directory, quint16 tag, quint16 type, quint32 count, qint64 offset, qint64 bytes, MetadataRecord& record) {
    const bool there = tiff.canRead(offset, bytes);
    // Nothing shows what is in a maker's own notes or in long lists of numbers, so it is no loss if they weren't read.
    if (!there && (!tiff.inside(offset, bytes) ? tag != kMakerNote : type == 2 || tag == kXmpTag || tag == kIptcTag)) noteUnread(tiff, offset, bytes, record);
    if (rawTagsFull(record, RawTag::Block::Exif)) return;
    RawTag raw{RawTag::Block::Exif, tag, directory, {}, tiff.inside(offset, bytes) ? bytes : -1};
    if (there && bytes > 0) {
        const uchar* data = tiff.at(offset);
        if (type == 2) raw.value = tiff.string(offset, count);
        else if (tag >= 0x9C9B && tag <= 0x9C9F) raw.value = wideText(data, bytes, true);
        else if (tag == kUserComment && bytes > 8 && std::memcmp(data, "UNICODE", 8) == 0) raw.value = wideText(data + 8, bytes - 8, tiff.isLittleEndian);
        else if (tag == kUserComment && bytes > 8) raw.value = tiff.string(offset + 8, bytes - 8);
        else if (type == 7) { // bytes of any kind: a version such as "0232", or a few codes
            const QByteArrayView few(data, qsizetype(std::min<qint64>(bytes, 17)));
            if (few.size() < 17) raw.value = std::all_of(few.begin(), few.end(), [](char c) { return c >= 0x20 && c < 0x7F; }) ? QString::fromLatin1(few) : QString::fromLatin1(few.toByteArray().toHex(' '));
        } else if (count <= 16) raw.value = rawNumbers(tiff, type, int(count), offset);
        raw.value = detail::displayText(raw.value);
    }
    record.rawTags.append(std::move(raw));
}

// IPTC: one dataset after the other, for the fields and for the list of raw tags. The fields are the same in every program, so each
// has its number. Dataset 1:90 names the coding of the text. Without it, and if it says UTF-8, the bytes decide, because not every
// program that says so writes it.
void readIptc(const CountedBlock& block, MetadataRecord& record, ParseWork& work) {
    const uchar* const data = block.data();
    const qint64 size = block.size();
    QByteArrayView coding;
    qint64 i = 0, end = 0;
    while (size - i >= 5) {
        if (data[i] != 0x1C) { // zeros fill up the rest
            if (data[i] != 0) record.damaged = true;
            ++i;
            continue;
        }
        if (!spend(record, work, 0)) return;
        const int number = data[i + 1] << 8 | data[i + 2];
        qint64 len = readU16BE(data + i + 3);
        i += 5;
        if (len & 0x8000) { // a long value: this is how many bytes its length has
            const qint64 digits = len & 0x7FFF;
            if (digits == 0 || digits > 4 || digits > size - i) { record.damaged = true; break; }
            len = 0;
            for (qint64 n = 0; n < digits; ++n) len = len << 8 | data[i++];
        }
        if (len > size - i) { record.damaged = true; break; }
        const QByteArrayView bytes(data + i, qsizetype(len));
        i += len;
        end = i;
        if (number == 0x015A) coding = bytes;
        const QString decoded = (coding.startsWith("\x1b.A") || coding.startsWith("\x1b-A") ? detail::westernText(bytes) : detail::fileText(bytes)).trimmed();
        const bool text = std::none_of(bytes.begin(), bytes.end(), [](char c) { return uchar(c) < 0x20 && c != '\n' && c != '\r' && c != '\t'; });
        if (!rawTagsFull(record, RawTag::Block::Iptc))
            record.rawTags.append(RawTag{RawTag::Block::Iptc, number, {}, text ? detail::displayText(decoded) : len == 2 ? QString::number(readU16BE(data + i - 2)) : QString(), len});

        MetadataRecord& iptc = work.iptc;
        const auto fill = [&](QString& field, const char* key = nullptr, const char* label = nullptr) {
            if (field.isEmpty()) field = decoded;
            if (key && !itemsFull(record)) record.items.append(MetadataItem{QStringLiteral("IPTC.Application2.") + QLatin1StringView(key), QLatin1StringView(label), decoded, decoded, QStringLiteral("IPTC")});
        };
        switch (number) {
        case 0x0205: fill(iptc.iptcTitle, "ObjectName", "Title"); break;
        case 0x0250: fill(iptc.iptcCreator, "Byline", "Creator / Author"); break;
        case 0x0274: fill(iptc.iptcCopyright, "CopyrightNotice", "Copyright"); break;
        case 0x0278: fill(iptc.iptcDescription, "Caption", "Description"); break;
        case 0x0219:
            if (!decoded.isEmpty() && !itemsFull(record)) iptc.iptcKeywords.append(decoded);
            if (!itemsFull(record)) record.items.append(MetadataItem{QStringLiteral("IPTC.Application2.Keywords"), QStringLiteral("Keyword"), decoded, decoded, QStringLiteral("IPTC")});
            break;
        case 0x025A: fill(iptc.city); break;
        case 0x025C: fill(iptc.sublocation); break;
        case 0x025F: fill(iptc.region); break;
        case 0x0265: fill(iptc.country); break;
        case 0x0269: fill(iptc.headline); break;
        case 0x026E: fill(iptc.credit); break;
        default: break;
        }
    }
    for (const QByteArrayView part : {block.view().first(qsizetype(end)), block.view()}) work.iptcSums.append(QCryptographicHash::hash(part, QCryptographicHash::Md5));
}
// Photoshop's list of resources. One is the IPTC block; another is the checksum that the block had when the XMP was written. In a TIFF
// file the IPTC block also has a tag of its own (`blockToo` is false there).
void readPhotoshop(const CountedBlock& block, MetadataRecord& record, ParseWork& work, bool blockToo) {
    const uchar* const data = block.data();
    const qint64 size = block.size();
    const auto starts = [&](qint64 at) { return size - at >= 12 && std::memcmp(data + at, "8BIM", 4) == 0; };
    qint64 at = 0;
    while (starts(at)) {
        if (!spend(record, work, 0)) return;
        const qint64 start = at + 6 + ((data[at + 6] + 2) & ~1) + 4; // behind the name, which has an even length, and the size
        if (start > size) { record.damaged = true; return; }
        const qint64 len = readU32BE(data + start - 4);
        if (len > size - start) { if (!record.leftOut) record.damaged = true; return; }
        const int number = readU16BE(data + at + 4);
        if (number == 0x0404 && blockToo) {
            if (const auto iptc = takeBlock(record, work, data + start, len)) readIptc(*iptc, record, work);
        } else if (number == 0x0425 && len == 16) work.iptcDigest = QByteArray(reinterpret_cast<const char*>(data + start), 16);
        at = start + len;
        if ((len & 1) && !starts(at)) ++at; // some programs leave the filling byte out
    }
    if (at < size && std::any_of(data + at, data + size, [](uchar c) { return c != 0; })) record.leftOut = true; // resources of another kind
}

// XMP: every property with its path, as in "xmpMM:History[2]/stEvt:action". The caller has checked the text against the limits.
void listXmp(const QString& text, MetadataRecord& record, ParseWork& work) {
    constexpr QLatin1StringView rdf("http://www.w3.org/1999/02/22-rdf-syntax-ns#"), meta("adobe:ns:meta/"),
        photoshop("http://ns.adobe.com/photoshop/1.0/"), core("http://iptc.org/std/Iptc4xmpCore/1.0/xmlns/"), aux("http://ns.adobe.com/exif/1.0/aux/");
    struct Level { QString path, text; int items = 0; bool leaf = true; QString* field = nullptr; };
    QList<Level> levels;
    const auto add = [&](const QString& path, QStringView value, QString* field) {
        value = value.trimmed();
        if (value.isEmpty() || path.isEmpty()) return;
        if (field && field->isEmpty()) { *field = detail::displayText(value); work.fromXmp.insert(field); }
        if (!rawTagsFull(record, RawTag::Block::Xmp)) record.rawTags.append(RawTag{RawTag::Block::Xmp, -1, detail::displayLine(path), detail::displayText(value), 0});
    };
    // The fields that are simple text. Title, creator and the like are read by readXmpProperty.
    const auto fieldOf = [&](bool top, QStringView space, QStringView name) -> QString* {
        if (!top) return nullptr;
        if (space == photoshop) return name == u"City" ? &record.city : name == u"State" ? &record.region : name == u"Country" ? &record.country
            : name == u"Headline" ? &record.headline : name == u"Credit" ? &record.credit : nullptr;
        if (space == core && name == u"Location") return &record.sublocation;
        return space == aux && name == u"Lens" ? &record.lensModel : nullptr;
    };
    if (std::all_of(text.begin(), text.end(), [](QChar c) { return c.isSpace() || c.isNull(); })) return; // room for a later one
    QXmlStreamReader xml(text);
    bool begun = false;
    while (!xml.atEnd() && !work.stop.stop_requested()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::Characters) {
            if (!levels.isEmpty() && levels.last().leaf) levels.last().text += xml.text();
        } else if (token == QXmlStreamReader::EndElement) {
            if (levels.isEmpty()) continue;
            const Level level = levels.takeLast();
            if (level.leaf) add(level.path, level.text, level.field);
        } else if (token == QXmlStreamReader::StartElement) {
            begun = true;
            Level level;
            if (!levels.isEmpty()) { levels.last().leaf = false; level.path = levels.last().path; }
            const bool top = level.path.isEmpty(), inRdf = xml.namespaceUri() == rdf;
            if (inRdf && xml.name() == u"li") level.path += u'[' + QString::number(levels.isEmpty() ? 1 : ++levels.last().items) + u']';
            else if (!inRdf && xml.namespaceUri() != meta) {
                level.path += (top ? QString() : QStringLiteral("/")) + xml.qualifiedName().toString();
                level.field = fieldOf(top, xml.namespaceUri(), xml.name());
            }
            if (levels.size() >= 32 || level.path.size() > 256) { record.leftOut = true; xml.skipCurrentElement(); continue; }
            const QXmlStreamAttributes attributes = xml.attributes();
            for (const QXmlStreamAttribute& attribute : attributes) {
                if (attribute.namespaceUri() == rdf && attribute.name() == u"resource") add(level.path, attribute.value(), level.field);
                else if (!attribute.namespaceUri().isEmpty() && attribute.namespaceUri() != rdf && attribute.namespaceUri() != meta && !attribute.qualifiedName().startsWith(u"xml:"))
                    add((level.path.isEmpty() ? QString() : level.path + u'/') + attribute.qualifiedName().toString(), attribute.value(),
                        fieldOf(level.path.isEmpty(), attribute.namespaceUri(), attribute.name()));
            }
            levels.append(std::move(level));
        }
    }
    if (xml.hasError() && (!begun || !levels.isEmpty())) record.damaged = true; // what follows a complete packet doesn't matter
}

// The name of a colour profile, such as "Display P3".
QString iccName(QByteArrayView profile) {
    const auto* p = reinterpret_cast<const uchar*>(profile.data());
    const qint64 size = profile.size();
    for (qint64 i = 0, count = size < 132 ? 0 : std::min<quint32>(readU32BE(p + 128), 64); i < count; ++i) {
        const qint64 entry = 132 + i * 12;
        if (!TiffReader::fits(entry, 12, size)) return {};
        if (std::memcmp(p + entry, "desc", 4) != 0) continue;
        const qint64 at = readU32BE(p + entry + 4);
        if (!TiffReader::fits(at, 28, size)) return {};
        QString name;
        if (std::memcmp(p + at, "desc", 4) == 0) {
            const qint64 len = std::min<qint64>({readU32BE(p + at + 8), size - at - 12, 128});
            name = detail::fileText(QByteArrayView(p + at + 12, qsizetype(len)).first(qsizetype(qstrnlen(reinterpret_cast<const char*>(p + at + 12), size_t(len)))));
        } else if (std::memcmp(p + at, "mluc", 4) == 0) { // the first language
            const qint64 len = std::min<quint32>(readU32BE(p + at + 20), 256), text = at + readU32BE(p + at + 24);
            if (TiffReader::fits(text, len, size)) name = wideText(p + text, len, false);
        }
        return detail::displayLine(name);
    }
    return {};
}
void readIccProfile(const CountedBlock& profile, MetadataRecord& record) {
    record.hasIccProfile = true;
    if (record.iccProfileName.isEmpty()) record.iccProfileName = iccName(profile.view());
}

void parseXmpPayload(const CountedBlock& block, MetadataRecord& record, ParseWork& work);

// Degrees from three fractions, each of which can have decimals. Nothing if the camera had no value ("0/0"), or for no place on earth.
std::optional<double> degreesAt(const TiffReader& tiff, qint64 offset, double most) {
    double sum = 0, part = 1;
    for (int i = 0; i < 3; ++i, part *= 60) {
        const quint32 above = tiff.u32(offset + i * 8), below = tiff.u32(offset + i * 8 + 4);
        if (below == 0 && (i == 0 || above != 0)) return {};
        if (below != 0) sum += double(above) / below / part;
    }
    return sum <= most ? std::optional(sum) : std::nullopt;
}
// Rounded once, so that 59.96 seconds are the next minute.
QString degreesText(double degrees) {
    const qint64 tenths = std::llround(degrees * 36000);
    return QString::asprintf("%lld° %lld' %.1f\"", static_cast<long long>(tenths / 36000), static_cast<long long>(tenths / 600 % 60), double(tenths % 600) / 10.0);
}

// `directory` is its name in the list of raw tags. The fields of the photo come from the main directory and its Exif and GPS directories.
// The directories behind the main one are about the small picture or another page, so they are only listed.
void parseTiffIFD(const TiffReader& tiff, qint64 ifdOffset, MetadataRecord& record,
                  ParseWork& work, int depth, const QString& directory = QStringLiteral("IFD0")) {
    if (depth > 16 || ifdOffset <= 0) return;
    if (!tiff.canRead(ifdOffset, 2)) { noteUnread(tiff, ifdOffset, 2, record); return; }
    if (work.visited.contains(ifdOffset)) return; // Cycle protection
    if (work.directories >= detail::kMaxTiffDirectories) { record.leftOut = true; return; }
    ++work.directories;
    work.visited.insert(ifdOffset);

    const bool gps = directory == QLatin1StringView("GPS"), ofPhoto = gps || directory == QLatin1StringView("IFD0") || directory == QLatin1StringView("Exif");
    const quint16 numEntries = tiff.u16(ifdOffset);
    qint64 entryOffset = ifdOffset + 2;

    for (int i = 0; i < numEntries; ++i) {
        if (!tiff.canRead(entryOffset, 12)) { noteUnread(tiff, entryOffset, 12, record); break; }
        if (itemsFull(record)) return;
        const quint16 tag = tiff.u16(entryOffset);
        const quint16 type = tiff.u16(entryOffset + 2);
        const quint32 count = tiff.u32(entryOffset + 4);

        qint64 valueOffset = entryOffset + 8;
        // Determine type size
        int typeSize = 1;
        switch (type) {
        case 1: case 2: case 7: typeSize = 1; break; // BYTE, ASCII, UNDEFINED
        case 3: case 8: typeSize = 2; break;         // SHORT, SSHORT
        case 4: case 9: case 11: case 13: typeSize = 4; break;// LONG, SLONG, FLOAT, IFD
        case 5: case 10: case 12: typeSize = 8; break;// RATIONAL, SRATIONAL, DOUBLE
        default: typeSize = 1; break;
        }

        // 64-bit, so a count from the file cannot wrap the size: (2^32 - 1) * 8 fits.
        const qint64 totalBytes = static_cast<qint64>(count) * typeSize;
        if (totalBytes > 4) {
            valueOffset = tiff.u32(entryOffset + 8);
        }

        // Of any value at most this much is read here. A whole block is read only through takeBlock.
        const qint64 read = tiff.canRead(valueOffset, totalBytes) ? std::min<qint64>(totalBytes, 2 * detail::kMaxDisplayText) : 0;
        if (!spend(record, work, 12 + read)) return;
        listTiffTag(tiff, directory, tag, type, count, valueOffset, totalBytes, record);

        // A value that does not fit in the payload is skipped whole.
        if (ofPhoto && gps == (tag < 0x0020) && tiff.canRead(valueOffset, totalBytes)) {
            const auto block = [&] { return takeBlock(record, work, tiff.at(valueOffset), totalBytes, valueOffset); };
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
            case 0x010E: // ImageDescription
                if (record.imageDescription.isEmpty()) record.imageDescription = tiff.string(valueOffset, count);
                break;
            case kXmpTag:
                if (const auto xmp = block()) parseXmpPayload(*xmp, record, work);
                break;
            case kIptcTag:
                if (const auto iptc = block()) readIptc(*iptc, record, work);
                break;
            case kPhotoshopTag:
                if (const auto photoshop = block()) readPhotoshop(*photoshop, record, work, false);
                break;
            case 0x8773: // the colour profile
                if (const auto profile = block()) readIccProfile(*profile, record);
                break;
            case 0x9011: // OffsetTimeOriginal
                record.dateOffset = tiff.string(valueOffset, count);
                break;
            case 0x0131: { // Software
                const QString sw = tiff.string(valueOffset, count);
                record.items.append(MetadataItem{QStringLiteral("Exif.Image.Software"), QStringLiteral("Software"), sw, sw, QStringLiteral("Summary")});
                break;
            }
            case 0x0132: { // DateTime: when the file was last changed
                const QString dt = tiff.string(valueOffset, count);
                record.dateTimeChanged = dt;
                record.items.append(MetadataItem{QStringLiteral("Exif.Image.DateTime"), QStringLiteral("Date Changed"), dt, dt, QStringLiteral("Summary")});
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
                parseTiffIFD(tiff, subOffset, record, work, depth + 1, QStringLiteral("Exif"));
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
                    record.exposureTime = detail::exposureText(val);
                    record.items.append(MetadataItem{QStringLiteral("Exif.Photo.ExposureTime"), QStringLiteral("Shutter Speed"), record.exposureTime, QString::number(val), QStringLiteral("Camera")});
                }
                break;
            }
            case 0x829D: { // FNumber
                const double val = tiff.rational(valueOffset);
                if (val > 0.0) {
                    record.fNumber = QStringLiteral("f/") + detail::decimal(val, val < 2.0 ? 2 : 1); // f/0.95, f/1.25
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
            case 0x8831: case 0x8832: case 0x8833: // the field above ends at 65535, higher values are here
                if (type == 4 && record.isoRating == QLatin1StringView("65535") && tiff.u32(valueOffset) > 65535) record.isoRating = QString::number(tiff.u32(valueOffset));
                break;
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
                if (tiff.u32(valueOffset + 4) == 0) break; // the camera had no value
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
                    record.focalLength = detail::decimal(val) + QStringLiteral(" mm");
                    record.items.append(MetadataItem{QStringLiteral("Exif.Photo.FocalLength"), QStringLiteral("Focal Length"), record.focalLength, QString::number(val), QStringLiteral("Camera")});
                }
                break;
            }
            case 0xA001: { // ColorSpace
                const quint16 cs = tiff.u16(valueOffset);
                const QString name = cs == 1 ? QStringLiteral("sRGB") : cs == 2 ? QStringLiteral("Adobe RGB") : QString();
                if (!name.isEmpty()) record.colorSpace = name;
                work.uncalibrated = cs == 0xFFFF;
                work.colorSpaceRow = record.items.size();
                record.items.append(MetadataItem{QStringLiteral("Exif.Photo.ColorSpace"), QStringLiteral("Color Space"),
                    !name.isEmpty() ? name : cs == 0xFFFF ? QStringLiteral("Not calibrated") : QStringLiteral("Unknown"), QString::number(cs), QStringLiteral("Image")});
                nameAdobeRgb(record, work);
                break;
            }
            case 0xA005: { // Interoperability IFD pointer
                if (!spend(record, work, 16 * 12, 0)) return;
                work.adobeRgb = hasAdobeRgbIndex(tiff, tiff.u32(valueOffset));
                nameAdobeRgb(record, work);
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
            case 0x0001: work.gps.latitudeRef = tiff.string(valueOffset, count).toUpper(); break;
            case 0x0002: if (type == 5 && count >= 3) work.gps.latitude = degreesAt(tiff, valueOffset, 90); break;
            case 0x0003: work.gps.longitudeRef = tiff.string(valueOffset, count).toUpper(); break;
            case 0x0004: if (type == 5 && count >= 3) work.gps.longitude = degreesAt(tiff, valueOffset, 180); break;
            case 0x0005: work.gps.belowSea = totalBytes > 0 && (*tiff.at(valueOffset) & 1) != 0; break; // 3 is the newer way to say it
            case 0x0006: if (type == 5 && count >= 1 && tiff.u32(valueOffset + 4) != 0) work.gps.altitude = tiff.rational(valueOffset); break;
            default:
                break;
            }
        }

        entryOffset += 12;
    }

    // Follow next IFD pointer if present (e.g. IFD1 thumbnail). The Exif and GPS directories have none; some cameras leave other bytes there.
    if (directory.startsWith(QLatin1StringView("IFD")) && tiff.canRead(entryOffset, 4)) {
        const quint32 nextIfd = tiff.u32(entryOffset);
        if (nextIfd > 0 && tiff.canRead(nextIfd, 2)) {
            parseTiffIFD(tiff, nextIfd, record, work, depth + 1, QStringLiteral("IFD%1").arg(directory.sliced(3).toInt() + 1));
        }
    }
}

// False if it is no TIFF block. `rest`: what else is known of the file, if the block is the file itself. `directory`: what its first
// directory is. `ownMark`: a RAW format that has a mark of its own where TIFF has 42.
bool parseTiffPayload(const CountedBlock& block, MetadataRecord& record, ParseWork& work, const detail::FileRest& rest = {},
                      const QString& directory = QStringLiteral("IFD0"), bool ownMark = false) {
    const uchar* const data = block.data();
    const qint64 size = block.size();
    if (size < 8) return false;
    TiffReader tiff;
    tiff.data = data;
    tiff.size = size;
    tiff.length = std::max(size, rest.fileSize);
    tiff.late = rest.late;
    tiff.lateAt = rest.lateAt;

    if (data[0] == 'I' && data[1] == 'I') {
        tiff.isLittleEndian = true;
    } else if (data[0] == 'M' && data[1] == 'M') {
        tiff.isLittleEndian = false;
    } else {
        return false; // Not a valid TIFF header
    }

    const quint16 magic = tiff.u16(2);
    if (magic != 42 && !ownMark) return false;

    const quint32 firstIfd = tiff.u32(4);
    work.visited.clear();
    work.blocks.clear();
    work.uncalibrated = work.adobeRgb = false;
    work.colorSpaceRow = -1;
    parseTiffIFD(tiff, firstIfd, record, work, 0, directory);
    return true;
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
        work.fromXmp.insert(&(record.*field.text));
    } else {
        record.iptcKeywords = values;
        work.fromXmp.insert(&record.iptcKeywords);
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

void parseXmpPayload(const CountedBlock& block, MetadataRecord& record, ParseWork& work) {
    const QByteArrayView xmpData = block.view();
    // XMP is Unicode. Decoding it here makes the check and the parser read the same characters, whatever it declares.
    QStringDecoder decode(QStringConverter::encodingForData(xmpData, u'<').value_or(QStringConverter::Utf8));
    const QString text = decode(xmpData);
    if (!xmpWithinLimits(text, work)) { record.leftOut = true; return; }
    listXmp(text, record, work);
    QXmlStreamReader xml(text);

    while (!xml.atEnd() && !itemsFull(record) && !work.stop.stop_requested()) {
        if (xml.readNext() != QXmlStreamReader::StartElement) continue;
        if (xml.name() == QLatin1StringView("Description")) readXmpDescription(xml, record, work);
        else readXmpProperty(xml, record, work);
    }
}

// Behind the last block of the file. IPTC and XMP can have the same field with different values. XMP counts then, unless the checksum
// beside the IPTC block says that the block was changed later. That is the order of the Metadata Working Group. EXIF's own artist and
// copyright come before both if they stand first.
void settle(MetadataRecord& record, ParseWork& work) {
    const bool changed = !work.iptcDigest.isEmpty() && !work.iptcSums.isEmpty() && !work.iptcSums.contains(work.iptcDigest);
    const auto take = [&](auto& field, const auto& iptc) {
        if (!iptc.isEmpty() && (field.isEmpty() || (changed && work.fromXmp.contains(&field)))) field = iptc;
    };
    for (QString MetadataRecord::*field : {&MetadataRecord::iptcTitle, &MetadataRecord::iptcCreator, &MetadataRecord::iptcCopyright, &MetadataRecord::iptcDescription,
             &MetadataRecord::headline, &MetadataRecord::credit, &MetadataRecord::sublocation, &MetadataRecord::city, &MetadataRecord::region, &MetadataRecord::country})
        take(record.*field, work.iptc.*field);
    take(record.iptcKeywords, work.iptc.iptcKeywords);

    // Without N or S, E or W the numbers fit more than one place. They are shown, but they are no position.
    const ParseWork::Gps& gps = work.gps;
    const auto row = [&](const char* key, const char* label, const QString& value, const QString& rawValue) {
        if (!itemsFull(record)) record.items.append(MetadataItem{QStringLiteral("Exif.GPSInfo.") + QLatin1StringView(key), QLatin1StringView(label), value, rawValue, QStringLiteral("GPS")});
    };
    const auto angle = [&](const std::optional<double>& degrees, const QString& ref, char positive, char negative, double& number, QString& text, const char* key, const char* label) {
        if (!degrees) return false;
        text = degreesText(*degrees);
        const bool known = ref.startsWith(QLatin1Char(positive)) || ref.startsWith(QLatin1Char(negative));
        if (known) {
            number = ref.startsWith(QLatin1Char(negative)) ? -*degrees : *degrees;
            text += u' ' + ref.first(1);
        }
        row(key, label, known ? text : text + QStringLiteral(" (direction not given)"), known ? QString::number(number) : text);
        return known;
    };
    double latitude = 0, longitude = 0;
    const bool north = angle(gps.latitude, gps.latitudeRef, 'N', 'S', latitude, record.gpsLatitudeStr, "GPSLatitude", "Latitude");
    const bool east = angle(gps.longitude, gps.longitudeRef, 'E', 'W', longitude, record.gpsLongitudeStr, "GPSLongitude", "Longitude");
    record.hasGps = north && east;
    if (record.hasGps) { record.latitude = latitude; record.longitude = longitude; }
    if (gps.altitude) {
        record.altitude = gps.belowSea ? 0 - *gps.altitude : *gps.altitude;
        record.gpsAltitudeStr = QString::asprintf("%.1f m", record.altitude);
        row("GPSAltitude", "Altitude", record.gpsAltitudeStr, QString::number(record.altitude));
    }
}

} // namespace

static void parseBlocks(const QByteArray& headerBytes, MetadataRecord& record, const detail::FileRest& rest, ParseWork& work);

// CR3, RAF, ORF and RW2: the same blocks as in other photos, in places of their own. metadata_raw_date.hpp finds them, and decides which
// date counts. What they say of the size and the orientation is about the small picture beside the photo, so it isn't used.
static void parseCameraRaw(const QByteArray& header, qint64 fileSize, const detail::RawDate& date, MetadataRecord& record, ParseWork& work) {
    using namespace detail::raw_date;
    const Block file{reinterpret_cast<const uchar*>(header.constData()), header.size(), std::max<qint64>(fileSize, header.size()), header.startsWith('I')};
    detail::RawDate found = date; // collects the damage
    const auto tiff = [&](const Block& block, const QString& directory, bool ownMark) {
        if (block.length == 0) return;
        const auto counted = takeBlock(record, work, block.data, block.here);
        if (!counted || parseTiffPayload(*counted, record, work, {block.length, {}, 0}, directory, ownMark)) return;
        (block.here < std::min<qint64>(block.length, 8) ? record.leftOut : record.damaged) = true;
    };
    const auto jpeg = [&](qint64 at, qint64 size) { // a whole photo, which is read like one
        const Block picture = file.part(at, std::min(size, file.length - at));
        if (picture.startsWith(QByteArrayView("\xFF\xD8", 2)))
            parseBlocks(QByteArray::fromRawData(reinterpret_cast<const char*>(picture.data), qsizetype(picture.here)), record, {picture.length, {}, 0}, work);
        else if (picture.here < std::min<qint64>(picture.length, 2)) record.unseen = true;
    };
    // Whether all of a box was read, or the search for it ended where the read does.
    const auto note = [&](const Block& box) {
        if (box.length == 0 && file.here < file.length) record.unseen = true;
        if (box.here < box.length) record.leftOut = true;
    };
    const auto xmp = [&](const Block& block) {
        if (block.length == 0 || block.here < block.length) return;
        if (const auto counted = takeBlock(record, work, block.data, block.length)) parseXmpPayload(*counted, record, work);
    };
    if (file.startsWith("FUJIFILMCCD-RAW ")) {
        jpeg(file.number(84, 4, false), file.number(88, 4, false));
    } else if (file.part(4, 8).startsWith("ftypcrx ")) {
        const Block camera = canonBox(file, found);
        note(camera);
        tiff(findBox(camera, "CMT1", {}, found), QStringLiteral("IFD0"), false);
        tiff(findBox(camera, "CMT2", {}, found), QStringLiteral("Exif"), false);
        tiff(findBox(camera, "CMT4", {}, found), QStringLiteral("GPS"), false);
        constexpr char id[] = "\xBE\x7A\xCF\xCB\x97\xA9\x42\xE8\x9C\x71\x99\x94\x91\xE3\xAF\xAC";
        const Block packet = findBox(file, "uuid", QByteArrayView(id, 16), found); // behind Canon's, in every file of the camera
        note(packet);
        xmp(packet);
    } else if (file.startsWith(QByteArrayView("IIU\0", 4))) {
        const Links links = mainDirectory(file, file.u32(4), found);
        jpeg(links.jpeg, links.jpegSize);
        const qint64 directory = file.u32(4);
        if (record.rawTagCounts[std::size_t(RawTag::Block::Exif)] == 0) tiff(file, QStringLiteral("IFD0"), true); // the JPEG's block is the fuller one
        else for (int i = 0, count = std::min<int>(file.u16(directory), kMaxEntries); i < count; ++i) { // but XMP is only here
            const qint64 entry = directory + 2 + qint64(i) * 12, at = file.u32(entry + 8), size = file.u32(entry + 4);
            if (file.u16(entry) != kXmpTag) continue;
            if (!file.inside(at, size)) record.damaged = true;
            else if (const Block packet = file.part(at, size); size > 0) { note(packet); xmp(packet); }
        }
    } else {
        tiff(file, QStringLiteral("IFD0"), true); // ORF
    }
    record.known = true;
    // The file may have its details where nobody looked, for example if its header leads to no picture.
    if (record.rawTags.isEmpty() && file.here < file.length) record.unseen = true;
    if (found.damaged) record.damaged = true;

    const QLatin1StringView dateKey("Exif.Photo.DateTimeOriginal");
    record.items.removeIf([&](const MetadataItem& item) { return item.key == dateKey || item.key == QLatin1StringView("Exif.Image.Orientation"); });
    setRecordOrientation(record, 1);
    record.dateTimeOriginal = QString::fromUtf8(date.text).trimmed();
    record.dateOffset = QString::fromUtf8(date.offset).trimmed();
    if (!record.dateTimeOriginal.isEmpty())
        record.items.append(MetadataItem{QString(dateKey), QStringLiteral("Date Captured"), record.dateTimeOriginal, record.dateTimeOriginal, QStringLiteral("Summary")});
}

QSize detail::rawPhotoSize(const QByteArray& header) { return rawSizeOf(header); }

static void parseBlocks(const QByteArray& headerBytes, MetadataRecord& record, const detail::FileRest& rest, ParseWork& work) {
    using namespace detail;
    const uchar* raw = reinterpret_cast<const uchar*>(headerBytes.constData());
    const qint64 rawSize = headerBytes.size(), fileSize = std::max(rawSize, rest.fileSize);
    // A block that goes on past what was read is left out; one that goes on past the file is damaged.
    const auto cutShort = [&](qint64 start, qint64 length) { (TiffReader::fits(start, length, fileSize) ? record.leftOut : record.damaged) = true; };
    const auto take = [&](const uchar* data, qint64 size) { return takeBlock(record, work, data, size); };
    const auto embeddedTiff = [&](const uchar* data, qint64 size) {
        if (const auto tiff = take(data, size); tiff && !parseTiffPayload(*tiff, record, work)) record.damaged = true;
    };

    if (const auto date = rawDate(headerBytes, rest.fileSize)) {
        parseCameraRaw(headerBytes, rest.fileSize, *date, record, work);
    } else if (rawSize >= 4) {
        record.known = true;
        // Format Dispatch
        if (raw[0] == 0xFF && raw[1] == 0xD8) {
            // --- JPEG ---
            qint64 pos = 2;
            bool ended = false;
            QByteArray photoshop; // one long block can lie in several segments
            while (rawSize - pos >= 4) {
                if (raw[pos] != 0xFF) {
                    ++pos;
                    continue;
                }
                const quint8 marker = raw[pos + 1];
                if (marker == 0xFF) { // a filling byte: the marker comes later
                    ++pos;
                    continue;
                }
                if (marker == 0xDA || marker == 0xD9) { // SOS (Start of Scan) or EOI
                    ended = true;
                    break;
                }
                const quint16 segmentLen = readU16BE(raw + pos + 2);
                if (segmentLen < 2 || segmentLen > rawSize - pos - 2) {
                    cutShort(segmentLen < 2 ? fileSize : pos + 2, segmentLen < 2 ? 1 : segmentLen);
                    ended = true;
                    break;
                }

                const uchar* payload = raw + pos + 4;
                const int payloadLen = segmentLen - 2;

                if (marker == 0xE1) { // APP1 (Exif or XMP)
                    if (payloadLen >= 6 && std::memcmp(payload, "Exif\0\0", 6) == 0) {
                        embeddedTiff(payload + 6, payloadLen - 6);
                    } else if (payloadLen >= 35 && std::memcmp(payload, "http://ns.adobe.com/xmp/extension/\0", 35) == 0) {
                        record.leftOut = true; // the part of a long XMP packet that didn't fit into one segment
                    } else if (payloadLen >= 29 && std::memcmp(payload, "http://ns.adobe.com/xap/1.0/\0", 29) == 0) {
                        if (const auto xmp = take(payload + 29, payloadLen - 29)) parseXmpPayload(*xmp, record, work);
                    }
                } else if (marker == 0xED) { // APP13 (Photoshop 3.0 / IPTC)
                    if (payloadLen >= 14 && std::memcmp(payload, "Photoshop 3.0\0", 14) == 0) {
                        photoshop.append(reinterpret_cast<const char*>(payload + 14), payloadLen - 14);
                    }
                } else if (marker == 0xE2) { // APP2 (ICC Profile)
                    if (payloadLen >= 12 && std::memcmp(payload, "ICC_PROFILE\0", 12) == 0) {
                        record.colorSpace = QStringLiteral("ICC Profile");
                        if (payloadLen > 14 && payload[12] == 1) // the first part has the name
                            if (const auto profile = take(payload + 14, payloadLen - 14)) readIccProfile(*profile, record);
                    }
                }

                pos += 2 + segmentLen;
            }
            if (!ended && fileSize > rawSize) record.unseen = true; // the photo hasn't begun yet
            if (const auto resources = photoshop.isEmpty() ? std::nullopt : take(reinterpret_cast<const uchar*>(photoshop.constData()), photoshop.size())) {
                if (photoshop.startsWith("8BIM")) readPhotoshop(*resources, record, work, true);
                else readIptc(*resources, record, work); // some programs write the block alone
            }
        } else if (rawSize >= 8 && std::memcmp(raw, "\x89PNG\r\n\x1a\n", 8) == 0) {
            // --- PNG ---
            // 64-bit and subtraction-only checks: a chunk length from the file can neither wrap
            // the bounds check nor move pos backwards (SAFETY-01).
            qint64 pos = 8;
            bool ended = false;
            while (rawSize - pos >= 8) {
                const quint32 chunkLen = readU32BE(raw + pos);
                const char* chunkType = reinterpret_cast<const char*>(raw + pos + 4);
                pos += 8;
                if (chunkLen > rawSize - pos) {
                    for (const char* type : {"eXIf", "tEXt", "iTXt", "zTXt"}) if (std::memcmp(chunkType, type, 4) == 0) cutShort(pos, chunkLen);
                    break;
                }

                if (std::memcmp(chunkType, "IEND", 4) == 0) {
                    ended = true;
                    break;
                } else if (std::memcmp(chunkType, "zTXt", 4) == 0) {
                    record.leftOut = true; // compressed
                } else if (std::memcmp(chunkType, "eXIf", 4) == 0) {
                    embeddedTiff(raw + pos, chunkLen);
                } else if (std::memcmp(chunkType, "iCCP", 4) == 0) { // the name isn't compressed
                    if (const auto profile = take(raw + pos, std::min<quint32>(chunkLen, 80))) {
                        record.hasIccProfile = true;
                        record.iccProfileName = displayLine(fileText(profile->view().first(std::max<qsizetype>(0, profile->view().indexOf('\0')))));
                    }
                } else if (itemsFull(record)) {
                    break;
                } else if (std::memcmp(chunkType, "tEXt", 4) == 0 || std::memcmp(chunkType, "iTXt", 4) == 0) {
                    const auto chunk = spend(record, work, 0) ? take(raw + pos, chunkLen) : std::nullopt;
                    if (!chunk) break;
                    // Keyword / null / text
                    const char* textPtr = chunk->view().data();
                    const qsizetype textLen = chunk->view().size();
                    qsizetype keyLen = 0;
                    while (keyLen < textLen && textPtr[keyLen] != '\0') ++keyLen;
                    if (keyLen < textLen) {
                        const QString key = fileText(QByteArrayView(textPtr, keyLen));
                        QByteArrayView text(textPtr + keyLen + 1, textLen - keyLen - 1);
                        // iTXt: a flag and a method for compression, then the language and the translated keyword, which end with a zero.
                        if (std::memcmp(chunkType, "iTXt", 4) == 0 && text.size() >= 2 && uchar(text[0]) <= 1 && text[1] == '\0') {
                            const bool packed = text[0] == 1;
                            text = text.sliced(2);
                            for (int skip = 0; skip < 2; ++skip) text = text.sliced(text.indexOf('\0') + 1); // stays where it is without one
                            if (packed || key == QLatin1StringView("XML:com.adobe.xmp")) {
                                if (packed) record.leftOut = true;
                                else if (const auto xmp = take(reinterpret_cast<const uchar*>(text.data()), text.size())) parseXmpPayload(*xmp, record, work);
                                pos += static_cast<qint64>(chunkLen) + 4;
                                continue;
                            }
                        }
                        const QString val = fileText(text).trimmed();
                        if (key.compare(QStringLiteral("Title"), Qt::CaseInsensitive) == 0) record.iptcTitle = val;
                        else if (key.compare(QStringLiteral("Author"), Qt::CaseInsensitive) == 0) record.iptcCreator = val;
                        else if (key.compare(QStringLiteral("Description"), Qt::CaseInsensitive) == 0) record.iptcDescription = val;
                        else if (key.compare(QStringLiteral("Copyright"), Qt::CaseInsensitive) == 0) record.iptcCopyright = val;
                        record.items.append(MetadataItem{QStringLiteral("PNG.Text.") + key, key, val, val, QStringLiteral("IPTC")});
                        if (!rawTagsFull(record, RawTag::Block::Text)) record.rawTags.append(RawTag{RawTag::Block::Text, -1, displayLine(key), displayText(val), 0});
                    }
                }

                pos += static_cast<qint64>(chunkLen) + 4; // Skip CRC
            }
            // Details can lie behind the picture. Nobody misses them if EXIF or XMP was found in front of it. A text there says nothing of them.
            const bool found = record.rawTagCounts[std::size_t(RawTag::Block::Exif)] + record.rawTagCounts[std::size_t(RawTag::Block::Xmp)] > 0;
            if (!ended && fileSize > rawSize && !found) record.unseen = true;
        } else if (rawSize >= 12 && std::memcmp(raw, "RIFF", 4) == 0 && std::memcmp(raw + 8, "WEBP", 4) == 0) {
            // --- WebP ---
            qint64 pos = 12;
            while (rawSize - pos >= 8) {
                const char* chunkType = reinterpret_cast<const char*>(raw + pos);
                const quint32 chunkLen = readU32LE(raw + pos + 4);
                pos += 8;
                if (chunkLen > rawSize - pos) {
                    for (const char* type : {"EXIF", "XMP "}) if (std::memcmp(chunkType, type, 4) == 0) cutShort(pos, chunkLen);
                    break;
                }

                if (std::memcmp(chunkType, "EXIF", 4) == 0) {
                    const uchar* exifData = raw + pos;
                    qint64 exifLen = chunkLen;
                    if (exifLen >= 6 && std::memcmp(exifData, "Exif\0\0", 6) == 0) {
                        exifData += 6;
                        exifLen -= 6;
                    }
                    embeddedTiff(exifData, exifLen);
                } else if (std::memcmp(chunkType, "ICCP", 4) == 0) {
                    if (const auto profile = take(raw + pos, chunkLen)) readIccProfile(*profile, record);
                } else if (std::memcmp(chunkType, "XMP ", 4) == 0) {
                    if (const auto xmp = take(raw + pos, chunkLen)) parseXmpPayload(*xmp, record, work);
                }

                pos += static_cast<qint64>(chunkLen) + (chunkLen % 2); // WebP chunks are padded to 2-byte boundary
            }
            if (fileSize > rawSize && rawSize >= 16 && std::memcmp(raw + 12, "VP8X", 4) == 0) record.unseen = true; // only this kind can have details
        } else if ((raw[0] == 'I' && raw[1] == 'I') || (raw[0] == 'M' && raw[1] == 'M')) {
            // --- TIFF ---
            const auto tiff = take(raw, rawSize);
            record.known = tiff && parseTiffPayload(*tiff, record, work, rest);
        } else {
            record.known = false;
        }
    }
}

void detail::parseMetadataHeader(const QByteArray& headerBytes, MetadataRecord& record, const FileRest& rest, std::stop_token stop) {
    ParseWork work;
    work.stop = std::move(stop);
    parseBlocks(headerBytes, record, rest, work);
    settle(record, work);
}

namespace {
// A WebP file has its details behind the picture. They are fetched and put together as a small WebP file without the picture. Empty if it
// is of the kind that has none. `rest` says how long the file is only if not every chunk was looked at.
QByteArray webpDetails(QIODevice& file, const QByteArray& head, qint64 limit, detail::FileRest& rest, bool& leftOut, const std::stop_token& stop) {
    const qint64 size = file.size();
    if (head.size() < 30 || !head.startsWith("RIFF") || head.sliced(8, 8) != "WEBPVP8X") return {};
    QByteArray found = head.first(30);
    rest = {};
    qint64 at = 30;
    for (int chunks = 0; size - at >= 8; ++chunks) {
        const QByteArray header = chunks < detail::kMaxWebpChunks && !stop.stop_requested() && file.seek(at) ? file.read(8) : QByteArray();
        if (header.size() < 8) { rest.fileSize = size; break; } // also an animation with many pictures
        const qint64 length = readU32LE(reinterpret_cast<const uchar*>(header.constData()) + 4);
        if (header.startsWith("EXIF") || header.startsWith("XMP ") || header.startsWith("ICCP")) {
            if (length > limit - found.size()) leftOut = true;
            else found += header + file.read(length) + QByteArray(length & 1, '\0');
        }
        at += 8 + length + (length & 1);
    }
    return found;
}
// The same for a PNG file, which can have details behind its picture too.
QByteArray pngDetails(QIODevice& file, const QByteArray& head, qint64 limit, detail::FileRest& rest, bool& leftOut, const std::stop_token& stop) {
    const qint64 size = file.size();
    if (!head.startsWith(QByteArrayView("\x89PNG\r\n\x1a\n", 8))) return {};
    QByteArray found = head.first(8);
    rest = {};
    qint64 at = 8;
    for (int chunks = 0; size - at >= 12; ++chunks) {
        const QByteArray header = chunks < detail::kMaxPngChunks && !stop.stop_requested() && file.seek(at) ? file.read(8) : QByteArray();
        if (header.size() < 8) { rest.fileSize = size; break; }
        const qint64 length = readU32BE(reinterpret_cast<const uchar*>(header.constData()));
        const QByteArray type = header.sliced(4);
        if (type == "eXIf" || type == "tEXt" || type == "iTXt" || type == "zTXt" || type == "iCCP" || type == "IEND") {
            const qint64 taken = type == "iCCP" ? std::min<qint64>(length, 80) : length; // of a profile only the name is used
            char count[4];
            qToBigEndian(quint32(taken), count);
            if (taken > limit - found.size()) leftOut = true;
            else found += QByteArray(count, 4) + type + file.read(taken) + QByteArray(4, '\0');
            if (type == "IEND") break;
        }
        at += 12 + length;
    }
    return found;
}
// Many programs write a TIFF file's directory behind the picture. This is the part of the file around it.
QByteArray lateTiff(QIODevice& file, const QByteArray& head, qint64 limit, qint64& at) {
    const bool little = head.startsWith(QByteArrayView("II*\0", 4));
    if (head.size() < 8 || (!little && !head.startsWith(QByteArrayView("MM\0*", 4)))) return {};
    const auto* number = reinterpret_cast<const uchar*>(head.constData()) + 4;
    const qint64 directory = little ? readU32LE(number) : readU32BE(number);
    if (directory < head.size()) return {};
    at = std::max<qint64>(head.size(), directory - limit / 2); // some put the values before the directory, others behind it
    return file.seek(at) ? file.read(limit) : QByteArray();
}
} // namespace

QByteArray detail::readMetadataBytes(QIODevice& file, qint64 limit, FileRest& rest, bool& leftOut, std::stop_token stop) {
    QByteArray head = file.read(limit);
    rest = {file.size(), {}, 0};
    if (head.size() < limit || stop.stop_requested()) return head; // the whole file
    for (const auto details : {webpDetails, pngDetails})
        if (const QByteArray found = details(file, head, limit, rest, leftOut, stop); !found.isEmpty()) return found;
    rest.late = lateTiff(file, head, limit, rest.lateAt);
    return head;
}

MetadataRecord MetadataParser::parse(const QString& filePath, quint64 generation, qint64 maxReadBytes) {
    return detail::readMetadata(filePath, {}, generation, maxReadBytes);
}

MetadataRecord detail::readMetadata(const QString& filePath, const PictureFacts& facts, quint64 generation, qint64 maxReadBytes, std::stop_token stop) {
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
    if (stop.stop_requested()) { ++stoppedMetadataReads; return record; } // nobody will look at it
    record.fileName = info.fileName();
    record.fileSize = stamp.size;

    // The format, the size and the orientation come from the decoder process. A RAW file's come from its header, below.
    const bool raw = isRawFile(filePath);
    record.fileFormat = raw ? info.suffix().toUpper() : facts.format;
    if (!raw) {
        const QSize stored = facts.orientation > 4 ? facts.size.transposed() : facts.size;
        record.storedWidth = record.displayWidth = stored.width();
        record.storedHeight = record.displayHeight = stored.height();
    }
    setRecordOrientation(record, raw ? 1 : facts.orientation); // turns the display size

    // A short-lived shared-delete handle, so that this never blocks deleting or renaming the image away (EN-11). An
    // unreadable file keeps its name and size; the tags stay empty. So does one whose content is only online: this read would
    // download it.
    QFile source;
    const auto native = QFileInfo(filePath).filesystemFilePath();
    const bool online = isOnlineOnly(native);
    if (!online) OpenedOnline::forget(filePath); // its mark has gone
    // Without Qt's buffer, which would read most of the picture on the way over the headers of a PNG file.
    if (!online || OpenedOnline::has(filePath, fs_watch::contentVersion(native))) (void)openSharedRead(source, filePath, QIODevice::ReadOnly | QIODevice::Unbuffered);
    detail::FileRest rest;
    const QByteArray headerBytes = source.isOpen() ? detail::readMetadataBytes(source, maxReadBytes, rest, record.leftOut, stop) : QByteArray();
    record.unopened = headerBytes.isEmpty() && (!source.isOpen() || stamp.size > 0);
    source.close();

    detail::parseMetadataHeader(headerBytes, record, rest, std::move(stop));
    if (raw) {
        const QSize photo = rawSizeOf(headerBytes);
        record.storedWidth = record.displayWidth = photo.width();
        record.storedHeight = record.displayHeight = photo.height();
        setRecordOrientation(record, record.orientationCode); // turns the display size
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
