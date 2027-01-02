#pragma once
// RAW-DATES: the date taken in CR3, RAF, ORF and RW2 files, from a file's first bytes that the caller has read.
// It reads no file and depends on nothing in the app, so it can run in any process.
//
// Safe for any bytes: every offset and length from the file is 64-bit here and is compared, never added first, so nothing
// can wrap. Nothing is allocated by a length from the file. There is no recursion and no loop without a limit: at most
// kMaxBoxes boxes on each of three levels, kMaxEntries entries in each of at most four directories, and one pass over the
// headers of one JPEG.
#include <QByteArray>
#include <QByteArrayView>
#include <algorithm>
#include <cstring>
#include <optional>

namespace glancelot::detail {
struct RawDate {
    // DateTimeOriginal, SubSecTimeOriginal and OffsetTimeOriginal as the camera wrote them, or empty. Always from one block.
    QByteArray text, subsecond, offset;
    // The header leads out of the file or back to its own start. Then there is no text. What is only past the read limit, or
    // laid out in another way than we know, is no damage: then there is just no date.
    bool damaged{};
};

namespace raw_date {
inline constexpr int kMaxEntries = 1024; // programs write some dozens
inline constexpr int kMaxBoxes = 64;     // cameras write about ten
inline constexpr qint64 kMaxText = 32;   // a date has 20 bytes

// A part of the file. `length` is how long it is, `here` how much of it has been read.
struct Block {
    const uchar* data{};
    qint64 here{}, length{};
    bool little{};
    static bool fits(qint64 at, qint64 count, qint64 size) { return at >= 0 && count >= 0 && at <= size && count <= size - at; }
    bool has(qint64 at, qint64 count) const { return fits(at, count, here); }
    bool inside(qint64 at, qint64 count) const { return fits(at, count, length); }
    Block part(qint64 at, qint64 count) const {
        if (!inside(at, count)) return {};
        const qint64 start = std::min(at, here);
        return {data + start, std::min(count, here - start), count, little};
    }
    bool startsWith(QByteArrayView start) const { return !start.isEmpty() && has(0, start.size()) && std::memcmp(data, start.data(), std::size_t(start.size())) == 0; }
    quint32 number(qint64 at, int count, bool fromLittle) const {
        quint32 value = 0;
        if (has(at, count)) for (int i = 0; i < count; ++i) value |= quint32(data[at + i]) << 8 * (fromLittle ? i : count - 1 - i);
        return value;
    }
    quint16 u16(qint64 at) const { return quint16(number(at, 2, little)); }
    quint32 u32(qint64 at) const { return number(at, 4, little); }
};
// Whether these bytes can be read. What lies outside of its block is damage; what hasn't been read is unknown.
inline bool reach(const Block& block, qint64 at, qint64 count, RawDate& date) {
    if (block.has(at, count)) return true;
    date.damaged = date.damaged || !block.inside(at, count);
    return false;
}
// The text of a directory's entry, which stands in the entry itself if it fits there.
inline QByteArray entryText(const Block& tiff, qint64 entry, RawDate& date) {
    const qint64 count = tiff.u32(entry + 4), at = count <= 4 ? entry + 8 : qint64(tiff.u32(entry + 8));
    if (!reach(tiff, at, count, date)) return {};
    const QByteArrayView all(reinterpret_cast<const char*>(tiff.data + at), qsizetype(std::min(count, kMaxText)));
    const qsizetype end = all.indexOf('\0');
    return all.first(end < 0 ? all.size() : end).toByteArray();
}
// What a main directory leads to: the Exif directory and, in an RW2, the camera's JPEG.
struct Links { qint64 exif{}, jpeg{}, jpegSize{}; };
inline Links mainDirectory(const Block& tiff, qint64 at, RawDate& date) {
    Links links;
    if (at == 0 || !reach(tiff, at, 2, date)) return links;
    for (int i = 0, count = std::min<int>(tiff.u16(at), kMaxEntries); i < count; ++i) {
        const qint64 entry = at + 2 + qint64(i) * 12;
        if (!reach(tiff, entry, 12, date)) break;
        const int tag = tiff.u16(entry);
        if (tag == 0x8769) links.exif = tiff.u32(entry + 8);
        else if (tag == 0x002E) { links.jpegSize = tiff.u32(entry + 4); links.jpeg = tiff.u32(entry + 8); }
    }
    if (links.exif != 0 && links.exif == at) date.damaged = true; // back to itself
    return links;
}
inline RawDate exifDirectory(const Block& tiff, qint64 at) {
    RawDate date;
    if (at == 0 || !reach(tiff, at, 2, date)) return date;
    for (int i = 0, count = std::min<int>(tiff.u16(at), kMaxEntries); i < count; ++i) {
        const qint64 entry = at + 2 + qint64(i) * 12;
        if (!reach(tiff, entry, 12, date)) break;
        const int tag = tiff.u16(entry);
        if (tag == 0x9003) date.text = entryText(tiff, entry, date);
        else if (tag == 0x9011) date.offset = entryText(tiff, entry, date);
        else if (tag == 0x9291) date.subsecond = entryText(tiff, entry, date);
    }
    if (date.damaged) return {{}, {}, {}, true}; // as for the other formats: nothing from a broken block is trusted
    return date;
}
// A TIFF block whose byte order is known: its main directory leads to the Exif directory.
inline RawDate tiffDate(const Block& tiff) {
    RawDate date;
    if (!reach(tiff, 0, 8, date)) return date;
    const Links links = mainDirectory(tiff, tiff.u32(4), date);
    return date.damaged ? date : exifDirectory(tiff, links.exif);
}
// An ordinary TIFF block within a file. `exifFirst`: its first directory is the Exif directory itself.
inline RawDate embeddedDate(Block tiff, bool exifFirst) {
    if (tiff.startsWith(QByteArrayView("II*\0", 4))) tiff.little = true;
    else if (tiff.startsWith(QByteArrayView("MM\0*", 4))) tiff.little = false;
    else return {};
    if (!exifFirst) return tiffDate(tiff);
    RawDate date;
    return reach(tiff, 0, 8, date) ? exifDirectory(tiff, tiff.u32(4)) : date;
}
// The Exif block of a JPEG in the file. A JPEG that ends after the file does is one in a file that was cut short; its headers may
// be whole, and count then, as they do in a JPEG file.
inline RawDate jpegDate(const Block& file, qint64 start, qint64 size) {
    RawDate date;
    if (size == 0 || !reach(file, start, 2, date)) return date;
    const Block jpeg = file.part(start, std::min(size, file.length - start));
    if (!jpeg.startsWith(QByteArrayView("\xFF\xD8", 2))) return date;
    for (qint64 at = 2; reach(jpeg, at, 2, date);) { // goes forward by one byte at least
        if (jpeg.data[at] != 0xFF) return date;      // no JPEG as we know it
        const uchar marker = jpeg.data[at + 1];
        if (marker == 0xFF) { ++at; continue; }                                                       // padding
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8)) { at += 2; continue; }              // no length
        if (marker == 0xDA || marker == 0xD9) return date;                                            // the pixels, or the end
        if (!reach(jpeg, at + 2, 2, date)) return date;
        const qint64 length = jpeg.number(at + 2, 2, false);
        if (length < 2 || !jpeg.inside(at + 2, length)) { date.damaged = true; return date; }
        const Block payload = jpeg.part(at + 4, length - 2);
        if (marker == 0xE1 && payload.startsWith(QByteArrayView("Exif\0\0", 6))) return embeddedDate(payload.part(6, payload.length - 6), false);
        at += 2 + length;
    }
    return date;
}
// The content of the first box of this type, and for a uuid box of this id. Without a length if there is none.
inline Block findBox(const Block& parent, QByteArrayView type, QByteArrayView id, RawDate& date) {
    qint64 at = 0;
    for (int boxes = 0; boxes < kMaxBoxes && parent.inside(at, 8) && parent.has(at, 8); ++boxes) {
        quint64 size = parent.number(at, 4, false);
        qint64 header = 8;
        if (size == 1) { // the size is behind the type
            if (!reach(parent, at + 8, 8, date)) break;
            size = quint64(parent.number(at + 8, 4, false)) << 32 | parent.number(at + 12, 4, false);
            header = 16;
        } else if (size == 0) size = quint64(parent.length - at); // up to the end
        if (size < quint64(header) || size > quint64(parent.length - at)) { date.damaged = true; break; }
        const Block content = parent.part(at + header, qint64(size) - header);
        if (parent.part(at + 4, 4).startsWith(type) && (id.isEmpty() || content.startsWith(id))) return content.part(id.size(), content.length - id.size());
        at += qint64(size);
    }
    return {};
}
// ISO base media boxes, big-endian. Canon's uuid box in moov has the camera's directories, each as a TIFF block of its own.
inline Block canonBox(const Block& file, RawDate& date) {
    constexpr char canon[] = "\x85\xC0\xB6\x87\x82\x0F\x11\xE0\x81\x11\xF4\xCE\x46\x2B\x6A\x48";
    return findBox(findBox(file, "moov", {}, date), "uuid", QByteArrayView(canon, 16), date);
}
inline RawDate cr3Date(const Block& file) {
    RawDate date;
    const Block camera = canonBox(file, date);
    const Block exif = findBox(camera, "CMT2", {}, date);
    return date.damaged ? date : embeddedDate(exif, true);
}
// A big-endian header with the place of the camera's JPEG, whose Exif block has the date.
inline RawDate rafDate(const Block& file) {
    RawDate date;
    if (!reach(file, 84, 8, date)) return date;
    return jpegDate(file, file.number(84, 4, false), file.number(88, 4, false));
}
// TIFF with a number of its own. The Exif block of the camera's JPEG is said to be the fuller one, for example with the fraction of
// a second, so it comes first. The file's own Exif directory counts if that gives no date, or only the blanks or zeros of a clock
// that was never set.
inline RawDate rw2Date(const Block& file) {
    RawDate date;
    if (!reach(file, 0, 8, date)) return date;
    const Links links = mainDirectory(file, file.u32(4), date);
    if (date.damaged) return date;
    const RawDate inJpeg = jpegDate(file, links.jpeg, links.jpegSize);
    const auto set = [](const QByteArray& text) { return std::any_of(text.begin(), text.end(), [](char c) { return c >= '1' && c <= '9'; }); };
    if (set(inJpeg.text)) return inJpeg;
    RawDate own = exifDirectory(file, links.exif);
    if (!inJpeg.text.isEmpty() && !set(own.text)) return inJpeg;
    if (own.text.isEmpty()) own.damaged = own.damaged || inJpeg.damaged;
    return own;
}
} // namespace raw_date

// Nothing if the bytes are none of the four formats. `header`: the file's first bytes, all of them or up to a read limit.
inline std::optional<RawDate> rawDate(const QByteArray& header, qint64 fileSize) {
    raw_date::Block file{reinterpret_cast<const uchar*>(header.constData()), header.size(), std::max<qint64>(fileSize, header.size())};
    if (file.startsWith("FUJIFILMCCD-RAW ")) return raw_date::rafDate(file);
    if (file.part(4, 8).startsWith("ftypcrx ")) return raw_date::cr3Date(file);
    if (file.startsWith("MMOR")) return raw_date::tiffDate(file); // ORF, in three spellings
    file.little = true;
    if (file.startsWith("IIRO") || file.startsWith("IIRS")) return raw_date::tiffDate(file);
    if (file.startsWith(QByteArrayView("IIU\0", 4))) return raw_date::rw2Date(file);
    return std::nullopt;
}
} // namespace glancelot::detail
