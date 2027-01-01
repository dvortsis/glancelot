// SAFETY-01: the metadata parser must stay in bounds for any input bytes. Every payload here
// is built in code: offsets and lengths that, on the old int arithmetic, wrapped a bounds check
// (offset + len overflow, count * typeSize wrap, chunk lengths that wrap a 32-bit position).
// Each case parses without a crash or hang and yields empty or partial fields.
#include <QTest>
#include <QTemporaryDir>
#include <QFile>
#include "glancelot/metadata_model.hpp"
#include "glancelot/metadata_parser.hpp"
#include "metadata_payload.hpp"
#include <algorithm>
#include <QStringConverter>
#include <utility>

using glancelot::MetadataRecord;

namespace {

// Little-endian TIFF ("II") payload writer.
struct TiffBytes {
    QByteArray bytes;
    TiffBytes& u8(quint8 v) { bytes.append(char(v)); return *this; }
    TiffBytes& u16(quint16 v) { return u8(v & 0xFF).u8(v >> 8); }
    TiffBytes& u32(quint32 v) { return u16(v & 0xFFFF).u16(v >> 16); }
    TiffBytes& raw(const QByteArray& v) { bytes.append(v); return *this; }
    TiffBytes& header(quint32 firstIfd) { raw("II"); u16(42); return u32(firstIfd); }
    // One 12-byte IFD entry; value is the inline value or the value offset.
    TiffBytes& entry(quint16 tag, quint16 type, quint32 count, quint32 value) { return u16(tag).u16(type).u32(count).u32(value); }
    TiffBytes& entryInline(quint16 tag, quint16 type, quint32 count, const QByteArray& value4) {
        u16(tag).u16(type).u32(count);
        QByteArray v = value4.left(4);
        v.append(QByteArray(4 - v.size(), '\0'));
        return raw(v);
    }
};

constexpr quint16 kAscii = 2, kShort = 3, kLong = 4, kRational = 5;
constexpr quint16 kMake = 0x010F, kModel = 0x0110, kExifPointer = 0x8769, kFNumber = 0x829D, kIso = 0x8827;

QByteArray be32(quint32 v) {
    QByteArray b(4, '\0');
    b[0] = char(v >> 24); b[1] = char(v >> 16); b[2] = char(v >> 8); b[3] = char(v);
    return b;
}
QByteArray le32(quint32 v) {
    QByteArray b(4, '\0');
    b[0] = char(v); b[1] = char(v >> 8); b[2] = char(v >> 16); b[3] = char(v >> 24);
    return b;
}

MetadataRecord parseHeader(const QByteArray& bytes) {
    MetadataRecord record;
    glancelot::detail::parseMetadataHeader(bytes, record);
    return record;
}

bool hasItem(const MetadataRecord& record, const QString& key) {
    for (const auto& item : record.items)
        if (item.key == key) return true;
    return false;
}

// A TIFF payload with one IFD at 8 holding a valid inline Model "Cam" and one hostile entry.
QByteArray tiffWithHostileEntry(quint16 tag, quint16 type, quint32 count, quint32 value) {
    TiffBytes t;
    t.header(8).u16(2);
    t.entryInline(kModel, kAscii, 4, QByteArray("Cam\0", 4));
    t.entry(tag, type, count, value);
    t.u32(0); // no next IFD
    t.raw(QByteArray(64, 'x'));
    return t.bytes;
}

} // namespace

class MetadataSafetyTests : public QObject {
    Q_OBJECT
private slots:
    void firstIfdOffsetNearIntMax_data();
    void firstIfdOffsetNearIntMax();
    void subIfdPointerNearIntMax_data();
    void subIfdPointerNearIntMax();
    void asciiValueOffsetNearIntMax_data();
    void asciiValueOffsetNearIntMax();
    void countTimesTypeSizeWrapIsRejected_data();
    void countTimesTypeSizeWrapIsRejected();
    void truncatedIfdKeepsCompleteEntries();
    void pngChunkLengthWrapEnds();
    void webpChunkLengthWrapEnds_data();
    void webpChunkLengthWrapEnds();
    void outOfRangeRationalsFormatWithoutIntConversion();
    void parseFileWithHostileExifIsSafe();
    void directoryCap_data();
    void directoryCap();
    void entryCap_data();
    void entryCap();
    void entryCapCountsTheWholeFile();
    void directoryCapCountsTheWholeFile();
    void itemCap_data();
    void itemCap();
    void xmpLimits_data();
    void xmpLimits();
    void xmpMarkupIsCountedAsTheParserReadsIt_data();
    void xmpMarkupIsCountedAsTheParserReadsIt();
    void xmpLimitsCountTheWholeFile();
    void xmpNamespacesCountTheWholeFile();
    void xmpListEntries_data();
    void xmpListEntries();
    void xmpIsReadAsTheDecodedText();
    void xmpNamespaceLookups_data();
    void xmpNamespaceLookups();
    void xmpSkippedKeepsOtherMetadata();
    void largeRealisticXmpIsRead();
};

void MetadataSafetyTests::firstIfdOffsetNearIntMax_data() {
    QTest::addColumn<quint32>("offset");
    QTest::newRow("INT_MAX") << quint32(0x7FFFFFFF);
    QTest::newRow("INT_MAX-1") << quint32(0x7FFFFFFE);
}

void MetadataSafetyTests::firstIfdOffsetNearIntMax() {
    QFETCH(quint32, offset);
    TiffBytes t;
    t.header(offset).raw(QByteArray(32, 'x'));
    const auto record = parseHeader(t.bytes);
    QVERIFY(record.items.isEmpty());
    QVERIFY(record.cameraMake.isEmpty());
}

void MetadataSafetyTests::subIfdPointerNearIntMax_data() {
    QTest::addColumn<quint32>("offset");
    QTest::newRow("INT_MAX") << quint32(0x7FFFFFFF);
    QTest::newRow("INT_MAX-1") << quint32(0x7FFFFFFE);
}

void MetadataSafetyTests::subIfdPointerNearIntMax() {
    QFETCH(quint32, offset);
    // ExifIFD pointer (LONG, inline value) pointing near INT_MAX: the sub-IFD is skipped,
    // the Model in the same IFD is kept.
    const auto record = parseHeader(tiffWithHostileEntry(kExifPointer, kLong, 1, offset));
    QCOMPARE(record.cameraModel, QStringLiteral("Cam"));
    QCOMPARE(record.items.size(), 1);
}

void MetadataSafetyTests::asciiValueOffsetNearIntMax_data() {
    QTest::addColumn<quint32>("valueOffset");
    QTest::addColumn<quint32>("count");
    QTest::newRow("0x7FFFFF00 x 0x200") << quint32(0x7FFFFF00) << quint32(0x200);
    QTest::newRow("0x7FFFFF00 x 0x100000") << quint32(0x7FFFFF00) << quint32(0x100000);
    QTest::newRow("0x7FFFFFF0 x 0x20") << quint32(0x7FFFFFF0) << quint32(0x20);
    QTest::newRow("0x7FFFFFFF x 8") << quint32(0x7FFFFFFF) << quint32(8);
}

void MetadataSafetyTests::asciiValueOffsetNearIntMax() {
    QFETCH(quint32, valueOffset);
    QFETCH(quint32, count);
    const auto record = parseHeader(tiffWithHostileEntry(kMake, kAscii, count, valueOffset));
    QVERIFY(record.cameraMake.isEmpty());
    QVERIFY(!hasItem(record, QStringLiteral("Exif.Image.Make")));
    QCOMPARE(record.cameraModel, QStringLiteral("Cam"));
}

void MetadataSafetyTests::countTimesTypeSizeWrapIsRejected_data() {
    // count * typeSize wraps 32 bits to a small size; the real size is far beyond the payload.
    QTest::addColumn<quint16>("tag");
    QTest::addColumn<quint16>("type");
    QTest::addColumn<quint32>("count");
    QTest::addColumn<QString>("itemKey");
    QTest::newRow("RATIONAL 0x20000001 -> 8") << kFNumber << kRational << quint32(0x20000001) << QStringLiteral("Exif.Photo.FNumber");
    QTest::newRow("RATIONAL 0x20000002 -> 16") << kFNumber << kRational << quint32(0x20000002) << QStringLiteral("Exif.Photo.FNumber");
    QTest::newRow("SHORT 0x80000001 -> 2") << kIso << kShort << quint32(0x80000001) << QStringLiteral("Exif.Photo.ISOSpeedRatings");
    QTest::newRow("LONG 0x40000001 -> 4") << kMake << kLong << quint32(0x40000001) << QStringLiteral("Exif.Image.Make");
}

void MetadataSafetyTests::countTimesTypeSizeWrapIsRejected() {
    QFETCH(quint16, tag);
    QFETCH(quint16, type);
    QFETCH(quint32, count);
    QFETCH(QString, itemKey);
    // IFD at 8 with 2 entries (8 + 2 + 24 + 4 = 38); a valid rational 28/10 sits at 38, so a
    // wrapped size would read a plausible value from there.
    TiffBytes t;
    t.header(8).u16(2);
    t.entryInline(kModel, kAscii, 4, QByteArray("Cam\0", 4));
    t.entry(tag, type, count, 38);
    t.u32(0);
    t.u32(28).u32(10);
    t.raw(QByteArray(32, '\0'));
    const auto record = parseHeader(t.bytes);
    QVERIFY2(!hasItem(record, itemKey), qPrintable(itemKey));
    QVERIFY(record.fNumber.isEmpty());
    QVERIFY(record.isoRating.isEmpty());
    QVERIFY(record.cameraMake.isEmpty());
    QCOMPARE(record.cameraModel, QStringLiteral("Cam"));
}

void MetadataSafetyTests::truncatedIfdKeepsCompleteEntries() {
    // The IFD claims 40 entries; the payload holds two complete entries, a third whose
    // out-of-line value runs past the end, then half of a fourth entry.
    TiffBytes t;
    t.header(8).u16(40);
    t.entryInline(kModel, kAscii, 4, QByteArray("Cam\0", 4));
    t.entryInline(kIso, kShort, 1, QByteArray("\x64\x00", 2));
    const int valueAt = 8 + 2 + 3 * 12 + 2; // last 4 bytes of the payload
    t.entry(kMake, kAscii, 64, quint32(valueAt));
    t.u16(0x0131).u16(kAscii).raw("Ab");
    QCOMPARE(t.bytes.size(), valueAt + 4);
    const auto record = parseHeader(t.bytes);
    QCOMPARE(record.cameraModel, QStringLiteral("Cam"));
    QCOMPARE(record.isoRating, QStringLiteral("100"));
    QVERIFY(record.cameraMake.isEmpty());
    QCOMPARE(record.items.size(), 2);
}

void MetadataSafetyTests::pngChunkLengthWrapEnds() {
    // A valid tEXt chunk, then a chunk whose length wraps a 32-bit position back to its own
    // header. Parsing keeps the text and stops at the bad chunk instead of looping.
    QByteArray png("\x89PNG\r\n\x1a\n", 8);
    const QByteArray text("Title\0Hello", 11);
    png += be32(quint32(text.size())) + "tEXt" + text + be32(0);
    png += be32(0xFFFFFFF4u) + "zzZz"; // header + 8 + len + 4 wraps back to this header (mod 2^32)
    png += QByteArray(16, '\0');
    const auto record = parseHeader(png);
    QCOMPARE(record.iptcTitle, QStringLiteral("Hello"));
    QCOMPARE(record.items.size(), 1);
}

void MetadataSafetyTests::webpChunkLengthWrapEnds_data() {
    QTest::addColumn<QByteArray>("chunkType");
    QTest::newRow("XMP copies the wrapped length") << QByteArray("XMP ");
    QTest::newRow("unknown chunk loops") << QByteArray("JUNK");
    QTest::newRow("EXIF") << QByteArray("EXIF");
}

void MetadataSafetyTests::webpChunkLengthWrapEnds() {
    QFETCH(QByteArray, chunkType);
    // The chunk at 12 has length 2^32 - 8: on 32-bit positions it passes the bounds check and
    // moves the position back to its own header.
    QByteArray webp = QByteArray("RIFF") + le32(0) + "WEBP";
    webp += chunkType + le32(0xFFFFFFF8u);
    webp += QByteArray(16, '\0');
    const auto record = parseHeader(webp);
    QVERIFY(record.items.isEmpty());
}

void MetadataSafetyTests::outOfRangeRationalsFormatWithoutIntConversion() {
    // Found by tests/fuzz/metadata_fuzz.cpp: rationals beyond INT_MAX were converted to int for
    // display (undefined behaviour). ExposureTime 1/(2^32 - 1) in IFD0, and a GPS latitude of
    // (2^32 - 1) degrees and minutes in the GPS IFD.
    TiffBytes t;
    t.header(8).u16(2);
    t.entry(0x829A, kRational, 1, 38);     // ExposureTime -> 38
    t.entry(0x8825, kLong, 1, 46);         // GPS IFD -> 46
    t.u32(0);
    t.u32(1).u32(0xFFFFFFFFu);             // 38: 1 / (2^32 - 1)
    t.u16(2);                              // 46: GPS IFD
    t.entryInline(0x0001, kAscii, 2, QByteArray("N\0", 2));
    t.entry(0x0002, kRational, 3, 76);     // GPSLatitude -> 76
    t.u32(0);
    t.u32(0xFFFFFFFFu).u32(1).u32(0xFFFFFFFFu).u32(1).u32(0).u32(1);
    QCOMPARE(t.bytes.size(), 100);
    const auto record = parseHeader(t.bytes);
    QCOMPARE(record.exposureTime, QStringLiteral("1/4294967295 s"));
    QVERIFY(record.hasGps);
    QCOMPARE(record.gpsLatitudeStr, QString::fromUtf8("4294967295\u00B0 4294967295' 0.0\" N"));
}

void MetadataSafetyTests::parseFileWithHostileExifIsSafe() {
    // End to end through MetadataParser::parse: a JPEG whose APP1 Exif payload has its first
    // IFD at INT_MAX and an ASCII value offset near INT_MAX.
    TiffBytes t;
    t.header(8).u16(2);
    t.entry(kMake, kAscii, 0x200, 0x7FFFFF00);
    t.entry(kExifPointer, kLong, 1, 0x7FFFFFFF);
    t.u32(0x7FFFFFFF); // next IFD pointer, too
    QByteArray app1 = QByteArray("Exif\0\0", 6) + t.bytes;
    QByteArray jpeg("\xFF\xD8", 2);
    jpeg += QByteArray("\xFF\xE1", 2);
    jpeg += char((app1.size() + 2) >> 8);
    jpeg += char((app1.size() + 2) & 0xFF);
    jpeg += app1;
    jpeg += QByteArray("\xFF\xD9", 2);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("hostile.jpg"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(jpeg), qint64(jpeg.size()));
    file.close();

    const auto record = glancelot::MetadataParser::parse(path, 7);
    QVERIFY(record.valid);
    QCOMPARE(record.generation, quint64(7));
    QVERIFY(record.cameraMake.isEmpty());
    QVERIFY(!hasItem(record, QStringLiteral("Exif.Image.Make")));
}

// SAFETY-02 parser caps, at, below and above each limit. The data stays small for one file, and every case counts
// what was read, never how long it took.
using glancelot::detail::kMaxMetadataItems;
using glancelot::detail::kMaxTiffDirectories;
using glancelot::detail::kMaxTiffEntries;

void MetadataSafetyTests::directoryCap_data() {
    QTest::addColumn<int>("directories");
    QTest::newRow("below") << kMaxTiffDirectories - 1;
    QTest::newRow("at") << kMaxTiffDirectories;
    QTest::newRow("above") << kMaxTiffDirectories + 1;
}

// A main directory that points to all the others; each of those holds one ISO value.
static QByteArray tiffWithDirectories(int directories) {
    const int others = directories - 1;
    const quint32 first = quint32(8 + 2 + others * 12 + 4);
    constexpr quint32 otherSize = 2 + 12 + 4;
    TiffBytes t;
    t.header(8).u16(quint16(others));
    for (int i = 0; i < others; ++i) t.entry(kExifPointer, kLong, 1, first + quint32(i) * otherSize);
    t.u32(0);
    for (int i = 0; i < others; ++i) t.u16(1).entry(kIso, kShort, 1, 100).u32(0);
    return t.bytes;
}

void MetadataSafetyTests::directoryCap() {
    QFETCH(int, directories);
    QCOMPARE(parseHeader(tiffWithDirectories(directories)).items.size(), std::min(directories, kMaxTiffDirectories) - 1);
}

void MetadataSafetyTests::directoryCapCountsTheWholeFile() {
    const auto pngWithTwoBlocks = [](int each) {
        const QByteArray block = tiffWithDirectories(each);
        const QByteArray chunk = be32(quint32(block.size())) + "eXIf" + block + be32(0);
        return QByteArray("\x89PNG\r\n\x1a\n", 8) + chunk + chunk;
    };
    // Each block has one main directory without a value of its own.
    QCOMPARE(parseHeader(pngWithTwoBlocks(kMaxTiffDirectories / 2)).items.size(), kMaxTiffDirectories - 2);
    QCOMPARE(parseHeader(pngWithTwoBlocks(kMaxTiffDirectories / 2 + 1)).items.size(), kMaxTiffDirectories - 2);
}

// A TIFF payload with one directory of `entries` entries; only the last one, the model, is a known tag.
static QByteArray tiffWithModelLast(int entries) {
    TiffBytes t;
    t.header(8).u16(quint16(entries));
    for (int i = 1; i < entries; ++i) t.entry(0xC000, kShort, 1, 0);
    t.entryInline(kModel, kAscii, 4, QByteArray("Cam\0", 4));
    t.u32(0);
    return t.bytes;
}

void MetadataSafetyTests::entryCap_data() {
    QTest::addColumn<int>("entries");
    QTest::addColumn<bool>("lastRead");
    QTest::newRow("below") << kMaxTiffEntries - 1 << true;
    QTest::newRow("at") << kMaxTiffEntries << true;
    QTest::newRow("above") << kMaxTiffEntries + 1 << false;
}

void MetadataSafetyTests::entryCap() {
    QFETCH(int, entries);
    QFETCH(bool, lastRead);
    QCOMPARE(parseHeader(tiffWithModelLast(entries)).cameraModel, lastRead ? QStringLiteral("Cam") : QString());
}

void MetadataSafetyTests::entryCapCountsTheWholeFile() {
    const auto pngWithTwoBlocks = [](int each) {
        const QByteArray block = tiffWithModelLast(each);
        const QByteArray chunk = be32(quint32(block.size())) + "eXIf" + block + be32(0);
        return QByteArray("\x89PNG\r\n\x1a\n", 8) + chunk + chunk;
    };
    QCOMPARE(parseHeader(pngWithTwoBlocks(kMaxTiffEntries / 2)).items.size(), 2);
    QCOMPARE(parseHeader(pngWithTwoBlocks(kMaxTiffEntries / 2 + 1)).items.size(), 1); // what was read first is kept
}

void MetadataSafetyTests::itemCap_data() {
    QTest::addColumn<QString>("source");
    QTest::addColumn<int>("items");
    for (const char* source : {"tiff", "png text", "iptc", "xmp elements", "xmp attributes"})
        for (const int items : {kMaxMetadataItems - 1, kMaxMetadataItems, kMaxMetadataItems + 1})
            QTest::addRow("%s %d", source, items) << QString::fromLatin1(source) << items;
}

void MetadataSafetyTests::itemCap() {
    QFETCH(QString, source);
    QFETCH(int, items);
    QByteArray bytes;
    if (source == QLatin1String("tiff")) {
        TiffBytes t;
        t.header(8).u16(quint16(items));
        for (int i = 0; i < items; ++i) t.entry(kIso, kShort, 1, 100);
        bytes = t.u32(0).bytes;
    } else if (source == QLatin1String("iptc")) { // several segments: one JPEG segment holds at most 64 KiB
        bytes = QByteArray("\xFF\xD8", 2);
        for (int left = items; left > 0; left -= 1000) {
            QByteArray block("Photoshop 3.0\0", 14);
            for (int i = 0; i < std::min(left, 1000); ++i) block += QByteArray("\x1C\x02\x19\x00\x01k", 6);
            bytes += QByteArray("\xFF\xED", 2) + be32(quint32(block.size() + 2)).right(2) + block;
        }
    } else {
        bytes = QByteArray("\x89PNG\r\n\x1a\n", 8);
        const QByteArray text = be32(3) + "tEXt" + QByteArray("k\0v", 3) + be32(0);
        if (source == QLatin1String("png text")) bytes += text.repeated(items);
        else { // a WebP file with all rows but two from EXIF, then two from XMP
            TiffBytes t;
            t.header(8).u16(quint16(items - 2));
            for (int i = 0; i < items - 2; ++i) t.entry(kIso, kShort, 1, 100);
            t.u32(0);
            const QByteArray xmp = source == QLatin1String("xmp elements") ? "<x><title>a</title><creator>b</creator></x>" : "<x><Description title=\"a\" creator=\"b\"/></x>";
            const QByteArray chunks = "EXIF" + le32(quint32(t.bytes.size())) + t.bytes + "XMP " + le32(quint32(xmp.size())) + xmp + QByteArray(xmp.size() % 2, '\0');
            bytes = "RIFF" + le32(quint32(chunks.size() + 4)) + "WEBP" + chunks;
        }
    }
    QCOMPARE(parseHeader(bytes).items.size(), std::min(items, kMaxMetadataItems));
}

// XMP limits. A packet within them gives its title; one over a limit is skipped whole.
using glancelot::detail::kMaxXmpAttributes;
using glancelot::detail::kMaxXmpElementAttributes;
using glancelot::detail::kMaxXmpElementNamespaces;
using glancelot::detail::kMaxXmpNamespaces;

static QByteArray webpChunk(const char* type, const QByteArray& data) {
    return type + le32(quint32(data.size())) + data + QByteArray(data.size() % 2, '\0');
}
static QByteArray webp(const QByteArray& chunks) { return "RIFF" + le32(quint32(chunks.size() + 4)) + "WEBP" + chunks; }
static QByteArray attributes(int count, const char* pattern = " a%1=\"\"") {
    QString all;
    for (int i = 0; i < count; ++i) all += QString::fromLatin1(pattern).arg(i);
    return all.toUtf8();
}
static bool titleIsRead(const QByteArray& xmp) { return parseHeader(webp(webpChunk("XMP ", xmp))).iptcTitle == QLatin1String("Kept"); }
static const QByteArray kTitle = "<title>Kept</title></x>";

void MetadataSafetyTests::xmpLimits_data() {
    QTest::addColumn<QByteArray>("xmp");
    QTest::addColumn<bool>("read");
    const char* const declaration = " xmlns:n%1=\"u\"";
    const auto elements = [](int total, int each, const char* pattern) {
        QByteArray all;
        for (int left = total; left > 0; left -= each) all += "<e" + attributes(std::min(left, each), pattern) + "/>";
        return all;
    };
    for (const int step : {-1, 0, 1}) {
        const char* const where = step < 0 ? "below" : step == 0 ? "at" : "above";
        QTest::addRow("attributes on one element, %s", where) << "<x" + attributes(kMaxXmpElementAttributes + step) + ">" + kTitle << (step <= 0);
        QTest::addRow("attributes in all, %s", where) << "<x>" + elements(kMaxXmpAttributes + step, 500, " a%1=\"\"") + kTitle << (step <= 0);
        QTest::addRow("namespaces on one element, %s", where) << "<x" + attributes(kMaxXmpElementNamespaces + step, declaration) + ">" + kTitle << (step <= 0);
        QTest::addRow("namespaces in all, %s", where) << "<x>" + elements(kMaxXmpNamespaces + step, 100, declaration) + kTitle << (step <= 0);
    }
}

void MetadataSafetyTests::xmpLimits() {
    QFETCH(QByteArray, xmp);
    QFETCH(bool, read);
    QCOMPARE(titleIsRead(xmp), read);
}

void MetadataSafetyTests::xmpMarkupIsCountedAsTheParserReadsIt_data() {
    QTest::addColumn<QByteArray>("xmp");
    QTest::addColumn<bool>("read");
    // Each prefix is well-formed markup that could make a careless count lose its place before the element that follows.
    const QByteArray most = "<e" + attributes(kMaxXmpElementAttributes) + "/>";
    const QByteArray tooMany = "<e" + attributes(kMaxXmpElementAttributes + 1) + "/>";
    const QList<std::pair<const char*, QByteArray>> prefixes{
        {"comment with quotes and tags", "<!-- \" ' <a b=\"> -->"}, {"comment that looks closed", "<!--> <e ' -->"},
        {"CDATA with a comment start", "<![CDATA[ <!-- \" ]] > ]]>"}, {"instruction with quotes", "<?p \" ' <!-- ?>"},
        {"value with markup", "<v a=\"> --> ' /> ]]> ?>\" b='\" >'/>"}, {"quotes in text", "\" ' > = &quot; &#60;!--"},
        {"entity in a value", "<v a=\"&quot; &gt; &lt;!--\"/>"}, {"end tag with a space", "<v></v >"},
        {"spaces round the equals sign", "<v a = \"x\" b\n=\t'y'/>"}};
    for (const auto& [name, prefix] : prefixes) {
        QTest::addRow("%s, at the limit", name) << "<x>" + prefix + most + kTitle << true;
        QTest::addRow("%s, over the limit", name) << "<x>" + prefix + tooMany + kTitle << false;
    }
    const QByteArray equals(kMaxXmpAttributes + 1, '=');
    QTest::newRow("equals signs that are no attributes")
        << "<x a=\"" + equals + "\"><!--" + equals + "--><![CDATA[" + equals + "]]><?p " + equals + "?>" + equals + kTitle << true;
    QTest::newRow("XML declaration, at the limit") << "<?xml version=\"1.0\" encoding='UTF-8'?><x>" + most + kTitle << true;
    QTest::newRow("XML declaration, over the limit") << "<?xml version=\"1.0\" encoding='UTF-8'?><x>" + tooMany + kTitle << false;
    // The value before them ends no tag, so the attributes after it still count.
    const char* const start = "<x><e t='\" >'";
    QTest::newRow("tag end in a value, at the limit") << start + attributes(kMaxXmpElementAttributes - 1) + "/>" + kTitle << true;
    QTest::newRow("tag end in a value, over the limit") << start + attributes(kMaxXmpElementAttributes) + "/>" + kTitle << false;
    QTest::newRow("no space between attributes") << "<x a=\"\"b=\"\">" + kTitle << false; // not well-formed: the parser stops here
    const auto utf16 = [](const QByteArray& xmp) {
        QStringEncoder encode(QStringConverter::Utf16LE, QStringConverter::Flag::WriteBom);
        const QByteArray bytes = encode(QString::fromUtf8(xmp));
        return bytes;
    };
    QTest::newRow("UTF-16, at the limit") << utf16("<x>" + most + kTitle) << true;
    QTest::newRow("UTF-16, over the limit") << utf16("<x>" + tooMany + kTitle) << false;
    QTest::newRow("document type") << QByteArray("<!DOCTYPE x [<!ENTITY t \"Kept\">]><x><title>&t;</title></x>") << false;
}

void MetadataSafetyTests::xmpMarkupIsCountedAsTheParserReadsIt() {
    QFETCH(QByteArray, xmp);
    QFETCH(bool, read);
    QCOMPARE(titleIsRead(xmp), read);
}

void MetadataSafetyTests::xmpLimitsCountTheWholeFile() {
    QByteArray half = "<x>";
    for (int left = kMaxXmpAttributes / 2; left > 0; left -= 512) half += "<e" + attributes(512) + "/>";
    const auto both = [&](const QByteArray& second) {
        return parseHeader(webp(webpChunk("XMP ", half + "</x>") + webpChunk("XMP ", second))).iptcTitle;
    };
    QCOMPARE(both(half + kTitle), QStringLiteral("Kept"));
    QCOMPARE(both(half + "<e a=\"\"/>" + kTitle), QString());
}

void MetadataSafetyTests::xmpNamespacesCountTheWholeFile() {
    const auto declarations = [](int count) {
        QByteArray all = "<x>";
        for (int left = count; left > 0; left -= 100) all += "<e" + attributes(std::min(left, 100), " xmlns:n%1=\"u\"") + "/>";
        return all;
    };
    const auto both = [&](int second) {
        return parseHeader(webp(webpChunk("XMP ", declarations(kMaxXmpNamespaces / 2) + "</x>") + webpChunk("XMP ", declarations(second) + kTitle))).iptcTitle;
    };
    QCOMPARE(both(kMaxXmpNamespaces / 2), QStringLiteral("Kept"));
    QCOMPARE(both(kMaxXmpNamespaces / 2 + 1), QString());

    // A declaration right after a quoted value counts too, although the parser stops at it.
    const auto afterUnspaced = [&](int second) {
        const QByteArray first = "<x a=\"\"" + attributes(100, "xmlns:n%1=\"u\"") + "/>";
        return parseHeader(webp(webpChunk("XMP ", first) + webpChunk("XMP ", declarations(second) + kTitle))).iptcTitle;
    };
    QCOMPARE(afterUnspaced(kMaxXmpNamespaces - 100), QStringLiteral("Kept"));
    QCOMPARE(afterUnspaced(kMaxXmpNamespaces - 100 + 1), QString());
}

void MetadataSafetyTests::xmpListEntries_data() {
    QTest::addColumn<int>("entries");
    QTest::newRow("below") << kMaxMetadataItems - 1;
    QTest::newRow("at") << kMaxMetadataItems;
    QTest::newRow("above") << kMaxMetadataItems + 1;
}

// What follows a long list is still read.
void MetadataSafetyTests::xmpListEntries() {
    QFETCH(int, entries);
    const auto record = parseHeader(webp(webpChunk("XMP ", "<x><subject><Bag>" + QByteArray("<li>k</li>").repeated(entries) + "</Bag></subject>" + kTitle)));
    QCOMPARE(record.iptcKeywords.size(), std::min(entries, kMaxMetadataItems));
    QCOMPARE(record.iptcTitle, QStringLiteral("Kept"));
    QCOMPARE(record.items.size(), 2);
}

// The bytes are UTF-8, whatever the declaration says.
void MetadataSafetyTests::xmpIsReadAsTheDecodedText() {
    const QByteArray xmp = "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><x><title>Caf\xC3\xA9</title></x>";
    QCOMPARE(parseHeader(webp(webpChunk("XMP ", xmp))).iptcTitle, QString::fromUtf8("Caf\xC3\xA9"));
}

void MetadataSafetyTests::xmpNamespaceLookups_data() {
    QTest::addColumn<QByteArray>("xmp");
    QTest::addColumn<bool>("read");
    const char* const declaration = " xmlns:n%1=\"u\"";
    // 128 declarations on the root, so every name after them counts 128. The root itself is 129 names.
    constexpr int each = kMaxXmpElementNamespaces;
    constexpr int names = glancelot::detail::kMaxXmpNamespaceLookups / each - (1 + each) - 1; // and the title
    for (const int step : {-1, 0, 1})
        QTest::newRow(step < 0 ? "below" : step == 0 ? "at" : "above")
            << "<x" + attributes(each, declaration) + ">" + QByteArray("<e/>").repeated(names + step) << (step <= 0);
    // Attribute names count too: all the declarations, then elements with 100 attributes each.
    const QByteArray all = "<x>" + ("<e" + attributes(each, declaration) + "/>").repeated(kMaxXmpNamespaces / each);
    const QByteArray element = "<e" + attributes(100) + "/>";
    QTest::newRow("few attributes") << all + element.repeated(30) << true;
    QTest::newRow("many attributes") << all + element.repeated(40) << false;
}

void MetadataSafetyTests::xmpNamespaceLookups() {
    QFETCH(QByteArray, xmp);
    QFETCH(bool, read);
    QCOMPARE(titleIsRead(xmp + kTitle), read);
}

void MetadataSafetyTests::xmpSkippedKeepsOtherMetadata() {
    TiffBytes exif;
    exif.header(8).u16(1).entryInline(kModel, kAscii, 4, QByteArray("Cam\0", 4)).u32(0);
    const auto record = parseHeader(webp(webpChunk("XMP ", "<x" + attributes(kMaxXmpElementAttributes + 1) + ">" + kTitle) + webpChunk("EXIF", exif.bytes)));
    QCOMPARE(record.cameraModel, QStringLiteral("Cam"));
    QCOMPARE(record.items.size(), 1);
}

// As large as the 256 KiB the parser reads allows: develop settings as attributes, many schemas and a long history.
void MetadataSafetyTests::largeRealisticXmpIsRead() {
    QByteArray xmp = "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n"
                     "<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n<rdf:Description rdf:about=\"\""
                     " xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:xmpMM=\"http://ns.adobe.com/xap/1.0/mm/\""
                     " xmlns:stEvt=\"http://ns.adobe.com/xap/1.0/sType/ResourceEvent#\" xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\"";
    xmp += attributes(40, " xmlns:schema%1=\"http://example.com/schema/%1/\"") + attributes(600, "\n crs:Setting%1=\"+%1\"") + ">\n<xmpMM:History><rdf:Seq>\n";
    int events = 0;
    for (; xmp.size() < 250 * 1024; ++events)
        xmp += "<rdf:li stEvt:action=\"saved\" stEvt:instanceID=\"xmp.iid:" + QByteArray::number(events) + "\" stEvt:when=\"2026-12-22T10:00:00\" stEvt:changed=\"/\"/>\n";
    xmp += "</rdf:Seq></xmpMM:History>\n<dc:title>A title</dc:title><dc:creator>A creator</dc:creator><dc:description>a = b</dc:description><dc:rights>Rights</dc:rights>"
           "</rdf:Description></rdf:RDF></x:xmpmeta>\n<?xpacket end=\"w\"?>";
    QVERIFY(events > 1500);
    const auto record = parseHeader(webp(webpChunk("XMP ", xmp)));
    QCOMPARE(record.items.size(), 4);
    QCOMPARE(record.iptcTitle, QStringLiteral("A title"));
    QCOMPARE(record.iptcCreator, QStringLiteral("A creator"));
    QCOMPARE(record.iptcDescription, QStringLiteral("a = b"));
    QCOMPARE(record.iptcCopyright, QStringLiteral("Rights"));
}

QTEST_MAIN(MetadataSafetyTests)
#include "metadata_safety_tests.moc"
