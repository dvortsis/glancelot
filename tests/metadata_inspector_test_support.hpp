#pragma once
// META-01-FULL: files with metadata, built in code for metadata_inspector_tests and metadata_inspector_ui_tests.
#include <QBuffer>
#include <QByteArray>
#include <QFile>
#include <QImage>
#include <QList>
#include <QtEndian>

namespace metadata_files {
inline QByteArray le16(int v) { QByteArray b(2, '\0'); qToLittleEndian(quint16(v), b.data()); return b; }
inline QByteArray le32(quint32 v) { QByteArray b(4, '\0'); qToLittleEndian(v, b.data()); return b; }
inline QByteArray be16(int v) { QByteArray b(2, '\0'); qToBigEndian(quint16(v), b.data()); return b; }
inline QByteArray be32(quint32 v) { QByteArray b(4, '\0'); qToBigEndian(v, b.data()); return b; }

struct Entry { int tag, type; quint32 count; QByteArray data; };
inline Entry text(int tag, const QByteArray& value) { return {tag, 2, quint32(value.size() + 1), value + '\0'}; }
inline Entry number(int tag, int value) { return {tag, 3, 1, le16(value)}; }
inline Entry longNumber(int tag, quint32 value) { return {tag, 4, 1, le32(value)}; }
inline Entry bytes(int tag, const QByteArray& value) { return {tag, 7, quint32(value.size()), value}; }
inline Entry ratio(int tag, const QList<quint32>& parts, int type = 5) {
    QByteArray data; for (const quint32 part : parts) data += le32(part);
    return {tag, type, quint32(parts.size() / 2), data};
}
// A directory with its longer values right behind it.
inline QByteArray directory(const QList<Entry>& entries, quint32 at, quint32 next = 0) {
    QByteArray head = le16(int(entries.size())), values;
    const quint32 valuesAt = at + 2 + 12 * quint32(entries.size()) + 4;
    for (const Entry& e : entries) {
        head += le16(e.tag) + le16(e.type) + le32(e.count);
        if (e.data.size() <= 4) head += e.data.leftJustified(4, '\0');
        else { head += le32(valuesAt + quint32(values.size())); values += e.data + QByteArray(e.data.size() % 2, '\0'); }
    }
    return head + le32(next) + values;
}
// The main directory with its Exif and GPS directories. `at`: how far behind the header the main directory lies.
inline QByteArray tiff(QList<Entry> main, const QList<Entry>& exif = {}, const QList<Entry>& gps = {}, quint32 at = 8) {
    const auto pointers = [&](quint32 exifAt, quint32 gpsAt) {
        QList<Entry> all = main;
        if (!exif.isEmpty()) all << longNumber(0x8769, exifAt);
        if (!gps.isEmpty()) all << longNumber(0x8825, gpsAt);
        return directory(all, at);
    };
    const quint32 exifAt = at + quint32(pointers(0, 0).size());
    const QByteArray exifBytes = exif.isEmpty() ? QByteArray() : directory(exif, exifAt);
    const quint32 gpsAt = exifAt + quint32(exifBytes.size());
    return "II" + le16(42) + le32(at) + QByteArray(qsizetype(at) - 8, '\0') + pointers(exifAt, gpsAt) + exifBytes + (gps.isEmpty() ? QByteArray() : directory(gps, gpsAt));
}
// A main directory, and behind it the one about the small picture.
inline QByteArray withSmallPicture(const QList<Entry>& main, const QList<Entry>& ofPicture) {
    const quint32 next = 8 + quint32(directory(main, 8).size());
    return "II" + le16(42) + le32(8) + directory(main, 8, next) + directory(ofPicture, next);
}
// Many entries with the same number. Each names the block behind them, from `step` bytes further on than the one before it.
inline QByteArray namedOften(int tag, const QByteArray& block, int times, int step) {
    const auto head = [&](quint32 at) {
        QList<Entry> tags{text(0x0110, "C1")};
        for (int i = 0; i < times; ++i) tags << Entry{tag, 1, quint32(block.size() - i * step), le32(at + quint32(i * step))};
        return tiff(tags);
    };
    return head(quint32(head(0).size())) + block;
}

inline QByteArray segment(int marker, const QByteArray& payload) { return QByteArray("\xFF") + char(marker) + be16(int(payload.size() + 2)) + payload; }
inline QByteArray exifSegment(const QByteArray& block) { return segment(0xE1, QByteArray("Exif\0\0", 6) + block); }
inline QByteArray xmpSegment(const QByteArray& xmp) { return segment(0xE1, QByteArray("http://ns.adobe.com/xap/1.0/\0", 29) + xmp); }
inline QByteArray dataset(int record, int number, const QByteArray& value) { return QByteArray("\x1C") + char(record) + char(number) + be16(int(value.size())) + value; }
inline QByteArray resource(int number, const QByteArray& data) { return "8BIM" + be16(number) + be16(0) + be32(quint32(data.size())) + data + QByteArray(data.size() % 2, '\0'); }
// With the checksum that the block had when the XMP was written, if there is one.
inline QByteArray iptcSegment(const QByteArray& iptc, const QByteArray& checksum = {}) {
    return segment(0xED, QByteArray("Photoshop 3.0\0", 14) + resource(0x0404, iptc) + (checksum.isEmpty() ? QByteArray() : resource(0x0425, checksum)));
}
inline QByteArray rdf(const QByteArray& inside, const QByteArray& attributes = {}) {
    return R"(<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"><rdf:Description xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:photoshop="http://ns.adobe.com/photoshop/1.0/" xmlns:my="http://example.invalid/my/" )"
        + attributes + ">" + inside + "</rdf:Description></rdf:RDF></x:xmpmeta>";
}
// A real picture with the given segments in front of it.
inline QByteArray jpeg(const QByteArray& segments, const QSize& size = {320, 200}, const QColor& colour = Qt::darkCyan) {
    QImage image(size, QImage::Format_RGB32); image.fill(colour);
    QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly); image.save(&buffer, "JPEG");
    return bytes.insert(2, segments);
}
inline QByteArray pngChunk(const QByteArray& type, const QByteArray& data) {
    quint32 crc = 0xffffffffu;
    for (const char c : type + data) { crc ^= uchar(c); for (int i = 0; i < 8; ++i) crc = crc & 1 ? (crc >> 1) ^ 0xedb88320u : crc >> 1; }
    return be32(quint32(data.size())) + type + data + be32(~crc);
}
inline QByteArray png(const QByteArray& chunks) {
    QImage image(320, 200, QImage::Format_RGB32); image.fill(Qt::darkGreen);
    QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly); image.save(&buffer, "PNG");
    return bytes.insert(33, chunks); // behind the header chunk
}
// A PNG file with the given chunks behind its picture data, which is this long and can't be decoded.
inline QByteArray pngBehind(const QList<int>& picture, const QByteArray& chunks) {
    QByteArray bytes = png({}).first(33);
    for (const int size : picture) bytes += pngChunk("IDAT", QByteArray(size, '\x55'));
    return bytes + chunks + pngChunk("IEND", {});
}
inline bool write(const QString& path, const QByteArray& bytes) { QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(); }

// A photo with something in every section of the list.
inline QList<Entry> mainTags() {
    return {text(0x010F, "Example"), text(0x0110, "Example C1"), number(0x0112, 1), text(0x0131, "Maker 2.1")};
}
inline QList<Entry> exifTags(quint32 speed = 250) {
    return {ratio(0x829A, {1, speed}), ratio(0x829D, {28, 10}), number(0x8822, 3), number(0x8827, 400), bytes(0x9000, "0232"), text(0x9003, "2026:05:01 14:03:22"),
        text(0x9011, "+02:00"), ratio(0x9204, {quint32(-1), 3}, 10), number(0x9207, 5), number(0x9209, 1), ratio(0x920A, {350, 10}), bytes(0x927C, QByteArray(2000, '\x01')),
        number(0xA001, 1), number(0xA405, 52), text(0xA434, "35mm F1.8")};
}
inline QList<Entry> gpsTags() {
    return {text(1, "N"), ratio(2, {37, 1, 46, 1, 295, 10}), text(3, "W"), ratio(4, {122, 1, 25, 1, 98, 10}), {5, 1, 1, QByteArray(1, '\0')}, ratio(6, {125, 10})};
}
inline QByteArray iptcFields() {
    return dataset(2, 5, "Bridge at dawn") + dataset(2, 25, "bridge") + dataset(2, 25, "sea") + dataset(2, 80, "A. Author") + dataset(2, 90, "San Francisco")
        + dataset(2, 101, "USA") + dataset(2, 116, "(c) 2026 A. Author") + dataset(2, 120, "The bridge in the fog");
}
inline QByteArray fullPhoto(quint32 speed = 250) {
    return jpeg(exifSegment(tiff(mainTags(), exifTags(speed), gpsTags()))
        + xmpSegment(rdf("<my:Steps><rdf:Seq><rdf:li rdf:parseType=\"Resource\"><my:what>crop</my:what></rdf:li><rdf:li my:what=\"sharpen\"/></rdf:Seq></my:Steps>", "my:Rating=\"4\" photoshop:State=\"California\""))
        + iptcSegment(iptcFields()));
}
inline QByteArray manyTags(int count) { // private numbers, which have no name
    QList<Entry> tags = mainTags();
    for (int i = int(tags.size()); i < count; ++i) tags << longNumber(0xD000 + i, quint32(i));
    return jpeg(exifSegment(tiff(tags)));
}

// ---- RAW files: only their blocks, without a photo. Built from public descriptions; no camera wrote one of them.
inline QByteArray box(const QByteArray& type, const QByteArray& content) { return be32(quint32(content.size() + 8)) + type + content; }
inline QByteArray cr3(const QList<Entry>& main, const QList<Entry>& exif, const QList<Entry>& gps) {
    return box("ftyp", QByteArray("crx \0\0\0\1crx isom", 16)) + box("moov", box("uuid", QByteArray::fromHex("85c0b687820f11e08111f4ce462b6a48")
        + box("CNCV", "Example") + box("CMT1", tiff(main)) + box("CMT2", tiff(exif)) + box("CMT3", tiff({number(1, 7)})) + box("CMT4", tiff(gps))));
}
inline QByteArray raf(const QByteArray& picture, int at = 148) {
    return (QByteArray("FUJIFILMCCD-RAW 0201FF000000").leftJustified(84, '\0') + be32(quint32(at)) + be32(quint32(picture.size()))).leftJustified(at, '\0') + picture;
}
inline QByteArray orf(const QByteArray& block) { return "IIRO" + block.mid(4); }
// The low numbers of the main directory are about the sensor. In a GPS directory they would be a position.
inline QByteArray rw2(const QByteArray& picture, const QList<Entry>& exif, const QList<Entry>& more = {}) {
    const QList<Entry> main = QList<Entry>{bytes(1, "0340"), ratio(2, {60, 1, 1, 1, 1, 1}), number(3, 4000), ratio(4, {8, 1, 1, 1, 1, 1}), number(7, 5976)} + mainTags() + more;
    const auto withPicture = [&](quint32 at) { return tiff(main + QList<Entry>{{0x002E, 7, quint32(picture.size()), le32(at)}}, exif); };
    return "IIU" + withPicture(quint32(withPicture(0).size())).mid(3) + picture;
}
} // namespace metadata_files
