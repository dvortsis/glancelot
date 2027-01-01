// META-01-FULL: what the parser lists of a photo's metadata, and the sections that the inspector's model makes of it. Without a window.
#include "glancelot/metadata_model.hpp"
#include "metadata_inspector_model.hpp"
#include "metadata_inspector_test_support.hpp"
#include "metadata_payload.hpp"
#include "metadata_text.hpp"
#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QXmlStreamReader>
#include <cstring>

using namespace metadata_files;
using glancelot::MetadataRecord;
using glancelot::RawTag;
using glancelot::detail::kMaxRawTags;

namespace {
MetadataRecord parsed(const QByteArray& bytes) {
    MetadataRecord record; record.valid = true;
    glancelot::detail::parseMetadataHeader(bytes, record);
    return record;
}
QString raw(const MetadataRecord& record, RawTag::Block block, const QString& name) {
    for (const auto& tag : record.rawTags) if (tag.block == block && tag.name == name) return tag.value;
    return "(not there)";
}
struct Details {
    MetadataModel model;
    MetadataInspectorModel* list = qobject_cast<MetadataInspectorModel*>(model.details());
    explicit Details(const MetadataRecord& record = {}) { list->setActive(true); model.setRecord(record); }
    QString at(int row, int role) const { return list->data(list->index(row), role).toString(); }
    QStringList lines() const { // "[Photo]", "Camera=Example C1", "!a note"
        QStringList all;
        for (int i = 0; i < list->rowCount(); ++i) {
            const QString kind = at(i, MetadataInspectorModel::KindRole), label = at(i, MetadataInspectorModel::LabelRole), value = at(i, MetadataInspectorModel::ValueRole), id = at(i, MetadataInspectorModel::IdRole);
            all << (kind == "note" ? '!' + label : kind == "section" ? '[' + label + ']' : kind == "block" ? '[' + label + "] " + value : (id.isEmpty() ? QString() : id + ' ') + label + '=' + value);
        }
        return all;
    }
    QString value(const QString& label) const {
        for (int i = 0; i < list->rowCount(); ++i) if (at(i, MetadataInspectorModel::LabelRole) == label) return at(i, MetadataInspectorModel::ValueRole);
        return "(not there)";
    }
    int row(const QString& label) const {
        for (int i = 0; i < list->rowCount(); ++i) if (at(i, MetadataInspectorModel::LabelRole) == label) return i;
        return -1;
    }
};
QByteArray profile(const QByteArray& description) {
    return QByteArray(128, '\0') + be32(1) + "desc" + be32(144) + be32(quint32(description.size())) + description;
}
} // namespace

class MetadataInspectorTests final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); }

    void everySectionInItsOrder() {
        QTemporaryDir dir; QVERIFY(dir.isValid()); const QString path = dir.filePath("photo.jpg"); QVERIFY(write(path, fullPhoto()));
        glancelot::detail::PictureFacts facts; facts.size = {320, 200}; facts.format = "JPEG";
        const Details details(glancelot::detail::readMetadata(path, facts, 1));
        const QString size = QLocale().formattedDataSize(QFileInfo(path).size());
        const QStringList expected{"[Photo]", "Camera=Example C1", "Lens=35mm F1.8", "Focal length=35 mm (like 52 mm in 35 mm terms)", "Aperture=f/2.8", "Shutter speed=1/250 s", "ISO=400",
            "Date taken=2026-05-01 14:03:22 +02:00", QString::fromUtf8("Size=320 × 200 (0.1 MP)"),
            "[Place]", QString::fromUtf8("Position=37° 46' 29.5\" N, 122° 25' 9.8\" W"), "Altitude=12.5 m", "City=San Francisco", "State or province=California", "Country=USA",
            "[Author and rights]", "Author=A. Author", "Copyright=(c) 2026 A. Author",
            "[Caption and keywords]", "Title=Bridge at dawn", "Caption=The bridge in the fog", "Keywords=bridge, sea",
            "[Colour]", "Colour space=sRGB",
            "[More]", "Exposure compensation=-0.3 EV", "Exposure program=Aperture Priority", "Metering=Pattern / Multi-Segment", "Flash=Flash fired", "Software=Maker 2.1", "File name=photo.jpg", "File size=" + size, "File format=JPEG",
            "[EXIF] 27", "[IPTC] 8", "[XMP] 4"};
        const QStringList lines = details.lines();
        for (qsizetype i = 0; i < std::min(lines.size(), expected.size()); ++i) QCOMPARE(lines[i], expected[i]);
        QCOMPARE(lines.size(), expected.size());
    }
    void theTagsOfEachBlock() {
        Details details(parsed(fullPhoto()));
        for (const char* block : {"EXIF", "IPTC", "XMP"}) QVERIFY(details.list->toggle(details.row(block)));
        const QStringList lines = details.lines();
        for (const char* line : {"0x010F IFD0 Make=Example", "0x829A Exif ExposureTime=1/250", "0x829D Exif FNumber=28/10", "0x9000 Exif ExifVersion=0232", "0x9204 Exif ExposureBiasValue=-1/3",
                 "0x927C Exif MakerNote=Data, 1.95 KiB", "0x0002 GPS GPSLatitude=37/1, 46/1, 295/10", "0x0005 GPS GPSAltitudeRef=0", "2:25 Keywords=sea", "2:90 City=San Francisco",
                 "my:Rating=4", "photoshop:State=California", "my:Steps[1]/my:what=crop", "my:Steps[2]/my:what=sharpen"})
            QVERIFY2(lines.contains(QString(line)), qPrintable(QString(line) + "\nis not among\n" + lines.join('\n')));
        QVERIFY(!lines.join('\n').contains('!')); // nothing is damaged or missing
        QVERIFY(details.list->toggle(details.row("EXIF"))); // closed again, and the others stay open
        QVERIFY(!details.lines().contains("0x010F IFD0 Make=Example")); QVERIFY(details.lines().contains("2:25 Keywords=sea"));
    }
    void everyTypeOfValue() {
        const auto little = [](auto value) { QByteArray b(qsizetype(sizeof value), '\0'); std::memcpy(b.data(), &value, sizeof value); return b; }; // every machine that runs this is little-endian
        const auto record = parsed(tiff({{0xD001, 1, 3, QByteArray("\x01\x02\xff", 3)}, {0xD002, 6, 2, QByteArray("\xff\x7f", 2)}, {0xD003, 8, 1, le16(-5)}, {0xD004, 9, 1, le32(quint32(-70000))}, {0xD005, 11, 1, little(0.5f)},
            {0xD006, 12, 1, little(0.25)}, {0xD007, 13, 1, le32(4096)}, {0xD008, 99, 2, "ab"}, bytes(0xD009, QByteArray("\x01\x02\x03\0", 4)), bytes(0x9286, QByteArray("UNICODE\0H\0i\0", 12)), bytes(0x9286, QByteArray("ASCII\0\0\0Hello", 13)),
            {0x9C9B, 1, 6, QByteArray("H\0o\0\0\0", 6)}, {0xD00A, 3, 20, QByteArray(40, '\x01')}, text(0xD00B, "caf\xe9"), text(0xD00C, "caf\xc3\xa9")}));
        const QStringList expected{"1, 2, 255", "-1, 127", "-5", "-70000", "0.5", "0.25", "4096", "", "01 02 03 00", "Hi", "Hello", "Ho", "", QString::fromUtf8("café"), QString::fromUtf8("café")};
        QCOMPARE(record.rawTags.size(), expected.size());
        for (qsizetype i = 0; i < expected.size(); ++i) QVERIFY2(record.rawTags[i].value == expected[i], qPrintable(QString("%1: %2").arg(record.rawTags[i].number, 0, 16).arg(record.rawTags[i].value)));
        QCOMPARE(record.rawTags[12].bytes, qint64(40)); QVERIFY(!record.damaged); QVERIFY(!record.leftOut);
    }
    // As on a camera.
    void valuesReadAsOnACamera_data() {
        QTest::addColumn<QByteArray>("file"); QTest::addColumn<QString>("label"); QTest::addColumn<QString>("value");
        const auto exif = [](const QList<Entry>& tags) { return tiff({text(0x0110, "C1")}, tags); };
        for (const auto& [parts, shown] : {std::pair<QList<quint32>, const char*>{{1, 250}, "1/250 s"}, {{10, 2500}, "1/250 s"}, {{6, 10}, "0.6 s"}, {{1, 3}, "0.3 s"}, {{1, 4}, "1/4 s"}, {{30, 1}, "30 s"}, {{25, 10}, "2.5 s"}})
            QTest::addRow("shutter %u/%u", parts[0], parts[1]) << exif({ratio(0x829A, parts)}) << "Shutter speed" << shown;
        QTest::newRow("whole aperture") << exif({ratio(0x829D, {8, 1})}) << "Aperture" << "f/8";
        QTest::newRow("focal length alone") << exif({ratio(0x920A, {183, 10})}) << "Focal length" << "18.3 mm";
        QTest::newRow("the same focal length twice") << exif({ratio(0x920A, {50, 1}), number(0xA405, 50)}) << "Focal length" << "50 mm";
        QTest::newRow("ISO above 65535") << exif({number(0x8827, 65535), longNumber(0x8832, 102400)}) << "ISO" << "102400";
        QTest::newRow("a clock that isn't set") << exif({text(0x9003, "0000:00:00 00:00:00")}) << "Date taken" << "(not there)";
        QTest::newRow("a blank date") << exif({text(0x9003, "    :  :     :  :  ")}) << "Date taken" << "(not there)";
        QTest::newRow("turned") << tiff({number(0x0112, 6)}) << "Orientation" << QString::fromUtf8("Rotated 90° CW (6)");
        QTest::newRow("not turned") << tiff({number(0x0112, 1)}) << "Orientation" << "(not there)";
        QTest::newRow("no position") << tiff({}, {}, {text(1, "N"), ratio(2, {0, 0, 0, 0, 0, 0}), text(3, "E"), ratio(4, {0, 0, 0, 0, 0, 0})}) << "Position" << "(not there)";
        QTest::newRow("half a position") << tiff({}, {}, {text(1, "N"), ratio(2, {1, 1, 2, 1, 3, 1})}) << "Position" << "(not there)";
        QTest::newRow("below the sea") << tiff({}, {}, {{5, 1, 1, QByteArray(1, '\1')}, ratio(6, {43, 1})}) << "Altitude" << "43.0 m below sea level";
        QTest::newRow("the camera's own caption") << tiff({text(0x010E, "OLYMPUS DIGITAL CAMERA         ")}) << "Caption" << "(not there)";
        QTest::newRow("a caption in EXIF") << tiff({text(0x010E, "Two boats")}) << "Caption" << "Two boats";
    }
    void valuesReadAsOnACamera() {
        QFETCH(QByteArray, file); QFETCH(QString, label); QFETCH(QString, value);
        QCOMPARE(Details(parsed(file)).value(label), value);
    }

    // ---- where the blocks are

    void theBlocksOfEachFormat_data() {
        QTest::addColumn<QByteArray>("file"); QTest::addColumn<QList<int>>("counts"); QTest::addColumn<QString>("profile");
        const QByteArray xmp = rdf("<dc:subject><rdf:Bag><rdf:li>one</rdf:li><rdf:li>two</rdf:li></rdf:Bag></dc:subject>"), iptc = dataset(2, 90, "Nowhere");
        const QByteArray old = profile(QByteArray("desc\0\0\0\0", 8) + be32(12) + QByteArray("Example RGB\0", 12) + QByteArray(79, '\0'));
        const QByteArray name = QByteArray("\0E\0x\0 \0R\0G\0B", 12);
        const QByteArray modern = profile(QByteArray("mluc\0\0\0\0", 8) + be32(1) + be32(12) + "enUS" + be32(quint32(name.size())) + be32(28) + name);
        const QByteArray exif = tiff({text(0x0110, "C1")});
        QTest::newRow("JPEG") << jpeg(exifSegment(exif) + xmpSegment(xmp) + iptcSegment(iptc) + segment(0xE2, QByteArray("ICC_PROFILE\0\1\1", 14) + old)) << QList<int>{1, 1, 2, 0} << "Example RGB";
        QTest::newRow("TIFF") << tiff({text(0x0110, "C1"), {0x02BC, 1, quint32(xmp.size()), xmp}, bytes(0x83BB, iptc), bytes(0x8773, modern)}) << QList<int>{4, 1, 2, 0} << "Ex RGB";
        QTest::newRow("PNG") << png(pngChunk("iCCP", QByteArray("Example RGB\0\0packed", 19)) + pngChunk("iTXt", QByteArray("XML:com.adobe.xmp\0\0\0\0\0", 22) + xmp)
            + pngChunk("iTXt", QByteArray("Title\0\0\0de\0Titel\0Hallo", 22)) + pngChunk("eXIf", exif)) << QList<int>{1, 0, 2, 1} << "Example RGB";
        const auto chunk = [](const char* type, const QByteArray& data) { return type + le32(quint32(data.size())) + data + QByteArray(data.size() % 2, '\0'); };
        QTest::newRow("WebP") << QByteArray("RIFF" + le32(0) + "WEBP" + chunk("ICCP", old) + chunk("EXIF", exif) + chunk("XMP ", xmp)) << QList<int>{1, 0, 2, 0} << "Example RGB";
    }
    void theBlocksOfEachFormat() {
        QFETCH(QByteArray, file); QFETCH(QList<int>, counts); QFETCH(QString, profile);
        const auto record = parsed(file);
        QCOMPARE(QList<int>(record.rawTagCounts.begin(), record.rawTagCounts.end()), counts);
        QCOMPARE(record.cameraModel, QString("C1")); QCOMPARE(record.iptcKeywords, (QStringList{"one", "two"})); QCOMPARE(raw(record, RawTag::Block::Xmp, "dc:subject[2]"), QString("two"));
        QVERIFY(record.hasIccProfile); QCOMPARE(record.iccProfileName, profile); QCOMPARE(Details(record).value("Colour profile"), profile);
        if (counts[1]) QCOMPARE(record.city, QString("Nowhere"));
        if (counts[3]) { QCOMPARE(record.iptcTitle, QString("Hallo")); QCOMPARE(raw(record, RawTag::Block::Text, "Title"), QString("Hallo")); }
        QVERIFY(record.known); QVERIFY(!record.damaged); QVERIFY(!record.leftOut);
    }
    // The metadata behind more than 256 KiB of picture.
    void detailsBehindThePicture() {
        QTemporaryDir dir; QVERIFY(dir.isValid()); const QByteArray picture(400 * 1024, '\x55');
        const QByteArray exif = tiff({text(0x0110, "C1")});
        QVERIFY(write(dir.filePath("a.webp"), "RIFF" + le32(0) + "WEBP" + QByteArray("VP8X\x0a\0\0\0\x08\0\0\0\0\0\0\0\0\0", 18) + "VP8 " + le32(quint32(picture.size())) + picture + "EXIF" + le32(quint32(exif.size())) + exif));
        QVERIFY(write(dir.filePath("b.tif"), tiff({text(0x0110, "C1")}, {ratio(0x829A, {1, 60})}, {}, quint32(picture.size()))));
        for (const char* name : {"a.webp", "b.tif"}) {
            const auto record = glancelot::detail::readMetadata(dir.filePath(name), {}, 1);
            QVERIFY2(record.cameraModel == "C1" && !record.damaged && !record.leftOut, name);
        }
        QCOMPARE(glancelot::detail::readMetadata(dir.filePath("b.tif"), {}, 1).exposureTime, QString("1/60 s"));
    }

    // ---- CR3, RAF, ORF and RW2

    void theFourRawFormats_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QByteArray>("file"); QTest::addColumn<int>("tags");
        auto main = mainTags(); main[2] = number(0x0112, 6); // turned: that is about the small picture, and isn't used
        const int parts = int(main.size() + exifTags().size() + gpsTags().size());
        const QByteArray picture = jpeg(exifSegment(tiff(main, exifTags(), gpsTags())));
        QTest::newRow("CR3") << "a.cr3" << cr3(main, exifTags(), gpsTags()) << parts;
        QTest::newRow("RAF") << "a.raf" << raf(picture) << parts + 2;
        QTest::newRow("ORF") << "a.orf" << orf(tiff(main, exifTags(), gpsTags())) << parts + 2;
        QTest::newRow("RW2") << "a.rw2" << rw2(picture, exifTags(60)) << parts + 2; // the picture's block comes first
    }
    void theFourRawFormats() {
        QFETCH(QString, name); QFETCH(QByteArray, file); QFETCH(int, tags);
        QTemporaryDir dir; QVERIFY(dir.isValid()); QVERIFY(write(dir.filePath(name), file));
        const auto record = glancelot::detail::readMetadata(dir.filePath(name), {}, 1);
        QVERIFY(record.known); QVERIFY(!record.damaged); QVERIFY(!record.leftOut); QCOMPARE(record.orientationCode, 1); QVERIFY(record.storedWidth <= 0);
        QCOMPARE(record.rawTagCounts[0], tags);
        const Details details(record);
        const QList<std::pair<const char*, const char*>> expected{{"Camera", "Example C1"}, {"Lens", "35mm F1.8"}, {"Focal length", "35 mm (like 52 mm in 35 mm terms)"}, {"Aperture", "f/2.8"}, {"Shutter speed", "1/250 s"}, {"ISO", "400"},
                 {"Date taken", "2026-05-01 14:03:22 +02:00"}, {"Size", "(not there)"}, {"Position", "37\u00b0 46' 29.5\" N, 122\u00b0 25' 9.8\" W"}, {"Altitude", "12.5 m"}};
        for (const auto& [label, value] : expected)
            QVERIFY2(details.value(label) == QString::fromUtf8(value), qPrintable(QString(label) + ": " + details.value(label)));
        QCOMPARE(details.lines().filter(QRegularExpression("^!")).size(), 0);
        for (const auto& item : record.items) QVERIFY2(!item.key.endsWith("Orientation"), qPrintable(item.value));
    }
    void aRawFileThatIsDamagedOrTooLong_data() {
        QTest::addColumn<QByteArray>("file"); QTest::addColumn<qint64>("fileSize"); QTest::addColumn<QString>("camera"); QTest::addColumn<bool>("damaged"); QTest::addColumn<bool>("leftOut");
        const auto row = [](const char* name, const QByteArray& file, const char* camera, bool damaged, bool leftOut, qint64 fileSize = 0) { QTest::newRow(name) << file << std::max<qint64>(fileSize, file.size()) << QString(camera) << damaged << leftOut; };
        const QByteArray picture = jpeg(exifSegment(tiff(mainTags(), exifTags(), gpsTags()))), none, longer = jpeg(exifSegment(tiff(mainTags())) + segment(0xED, QByteArray(30000, 'x')));
        const auto lost = mainTags() + QList<Entry>{{0x013B, 2, 9000, le32(0xFFFFFF00u)}};
        row("RW2, only its own directory", rw2(none, exifTags()), "Example C1", false, false);
        row("RW2, a picture without details", rw2(jpeg({}), exifTags()), "Example C1", false, false);
        row("RAF, a picture without details", raf(jpeg({})), "(not there)", false, false);
        row("RAF, a picture that goes on behind the read", raf(longer).first(148 + 2000), "Example C1", false, true, 400000);
        row("RAF, a picture behind the read", raf(picture, 9000).first(5000), "(not there)", false, true, 400000);
        row("RAF, a file that ends before its picture", raf(picture, 9000).first(5000), "(not there)", true, false);
        row("CR3, a value outside of its block", cr3(lost, exifTags(), gpsTags()), "Example C1", true, false);
        row("CR3, a box that is no TIFF", cr3(mainTags(), exifTags(), gpsTags()).replace("CMT4" + QByteArray("II*\0", 4), "CMT4" "JUNK"), "Example C1", true, false);
        const QByteArray canon = cr3(mainTags(), exifTags(), gpsTags());
        row("CR3, a box that goes on behind the read", canon.first(canon.size() - 20), "Example C1", false, true, 400000);
        row("CR3, all of it behind the read", box("ftyp", QByteArray("crx \0\0\0\1crx isom", 16)) + box("free", QByteArray(500, '\0')), "(not there)", false, true, 400000);
        row("ORF, a value outside of the file", orf(tiff(lost, exifTags())), "Example C1", true, false);
        row("ORF, a value behind the read", orf(tiff(mainTags() + QList<Entry>{{0x013B, 2, 9000, le32(200000)}}, exifTags())), "Example C1", false, true, 400000);
    }
    void aRawFileThatIsDamagedOrTooLong() {
        QFETCH(QByteArray, file); QFETCH(qint64, fileSize); QFETCH(QString, camera); QFETCH(bool, damaged); QFETCH(bool, leftOut);
        MetadataRecord record; record.valid = true;
        glancelot::detail::parseMetadataHeader(file, record, {fileSize, {}, 0});
        QVERIFY(record.known); QCOMPARE(record.damaged, damaged); QCOMPARE(record.leftOut, leftOut);
        const Details details(record); QCOMPARE(details.value("Camera"), camera);
        if (file.startsWith("IIU")) { // the sensor's numbers are listed, and are no position
            QCOMPARE(details.value("Position"), QString("(not there)")); QVERIFY(!record.hasGps); QCOMPARE(raw(record, RawTag::Block::Exif, "IFD0"), QString("0340")); QCOMPARE(details.value("Shutter speed"), QString("1/250 s"));
        }
    }

    // ---- damaged files and limits

    void whatIsDamagedAndWhatIsLeftOut_data() {
        QTest::addColumn<QByteArray>("file"); QTest::addColumn<qint64>("fileSize"); QTest::addColumn<bool>("damaged"); QTest::addColumn<bool>("leftOut");
        const auto row = [](const char* name, const QByteArray& file, bool damaged, bool leftOut, qint64 more = 0) { QTest::newRow(name) << file << file.size() + more << damaged << leftOut; };
        const QList<Entry> model{text(0x0110, "C1")};
        row("sound", jpeg(exifSegment(tiff(model))), false, false);
        row("a value outside of its block", jpeg(exifSegment(tiff(model + QList<Entry>{{0x010F, 2, 50000, le32(60000)}}))), true, false);
        row("a directory outside of its block", jpeg(exifSegment(tiff(model + QList<Entry>{longNumber(0x8769, 60000)}))), true, false);
        row("maker notes outside of their block", jpeg(exifSegment(tiff(model + QList<Entry>{{0x927C, 7, 50000, le32(60000)}}))), false, false);
        row("no TIFF header", jpeg(exifSegment("JUNKJUNKJUNK")), true, false);
        row("XML that ends", jpeg(exifSegment(tiff(model)) + xmpSegment(rdf("<dc:subject>x</dc:subject>").chopped(20))), true, false);
        row("XML that isn't", jpeg(exifSegment(tiff(model)) + xmpSegment("<a><b></a>")), true, false);
        row("an IPTC field that is too long", jpeg(exifSegment(tiff(model)) + iptcSegment(dataset(2, 5, "x") + QByteArray("\x1C\x02\x19\x40\x00k", 6))), true, false);
        row("the rest of the XMP in other segments", jpeg(exifSegment(tiff(model)) + segment(0xE1, QByteArray("http://ns.adobe.com/xmp/extension/\0", 35) + "abc")), false, true);
        const QByteArray whole = QByteArray("\xFF\xD8") + exifSegment(tiff(model)) + segment(0xED, QByteArray(30000, 'x'));
        row("longer than the read", whole.first(20000), false, true, 50000);
        row("a file that ends early", whole.first(20000), true, false);
        row("text behind the read", tiff(model + QList<Entry>{{0x010F, 2, 100, le32(60000)}}), false, true, 90000);
        row("picture data behind the read", tiff(model + QList<Entry>{{0x0111, 4, 100, le32(60000)}}), false, false, 90000);
    }
    void whatIsDamagedAndWhatIsLeftOut() {
        QFETCH(QByteArray, file); QFETCH(qint64, fileSize); QFETCH(bool, damaged); QFETCH(bool, leftOut);
        MetadataRecord record; record.valid = true;
        glancelot::detail::parseMetadataHeader(file, record, {fileSize, {}, 0});
        QCOMPARE(record.damaged, damaged); QCOMPARE(record.leftOut, leftOut);
        const QStringList lines = Details(record).lines();
        QCOMPARE(lines.contains("!Some details of this photo are damaged and can't be read."), damaged);
        QCOMPARE(lines.contains("!This photo has more details than are read here."), leftOut);
        if (!file.contains("JUNK")) QCOMPARE(record.cameraModel, QString("C1")); // what can be read is there
    }
    void aFileWithoutDetailsSaysSo() {
        QCOMPARE(Details(parsed(jpeg({}))).lines().value(0), QString("!This photo has no EXIF, IPTC or XMP."));
        QCOMPARE(Details(parsed("BM12345678901234")).lines().value(0), QString("!EXIF, IPTC and XMP aren't read from this type of file."));
        QVERIFY(Details(MetadataRecord{}).lines().isEmpty()); // no photo
    }
    void eachBlockHasItsOwnLimit() {
        QByteArray properties; for (int i = 0; i < kMaxRawTags + 100; ++i) properties += "<my:p" + QByteArray::number(i) + ">" + QByteArray::number(i) + "</my:p" + QByteArray::number(i) + ">";
        QByteArray fields; for (int i = 0; i < kMaxRawTags; ++i) fields += dataset(2, 25, QByteArray::number(i));
        QByteArray many = manyTags(600);
        const auto record = parsed(many.insert(2, xmpSegment(rdf(properties)) + iptcSegment(fields)));
        QCOMPARE(record.rawTagCounts[0], 600); QCOMPARE(record.rawTagCounts[1], kMaxRawTags); QCOMPARE(record.rawTagCounts[2], kMaxRawTags + 100);
        QCOMPARE(record.rawTags.size(), 3 * kMaxRawTags); QCOMPARE(record.cameraModel, QString("Example C1"));
        Details details(record);
        QCOMPARE(details.value("EXIF"), QString("512 of 600")); QCOMPARE(details.value("IPTC"), QString("512")); QCOMPARE(details.value("XMP"), QString("512 of 612"));
        const int before = details.list->rowCount(); QVERIFY(details.list->toggle(details.row("EXIF")));
        QCOMPARE(details.list->rowCount(), before + kMaxRawTags + 1); QVERIFY(details.lines().contains("!The list ends here. Tags that aren't shown: 88"));
    }
    void aLongXmpPathEnds() {
        QByteArray deep; for (int i = 0; i < 200; ++i) deep += "<my:level>"; deep += "x"; for (int i = 0; i < 200; ++i) deep += "</my:level>";
        const auto record = parsed(jpeg(xmpSegment(rdf(deep + "<my:after>still here</my:after>"))));
        QVERIFY(record.leftOut); QVERIFY(!record.damaged); QCOMPARE(raw(record, RawTag::Block::Xmp, "my:after"), QString("still here"));
        for (const auto& tag : record.rawTags) QVERIFY(tag.name.size() <= 256);
    }

    // ---- text

    void textIsCleaned_data() {
        QTest::addColumn<QString>("text"); QTest::addColumn<QString>("shown");
        const QChar mark(QChar::ReplacementCharacter);
        QTest::newRow("plain") << "A <b>bridge</b> & more" << "A <b>bridge</b> & more";
        QTest::newRow("control characters") << QString::fromLatin1("a\x1b[31mb\x7f") + QChar(0x85) + 'c' << QString("a") + mark + "[31mb" + mark + mark + 'c';
        QTest::newRow("turned around") << QString("photo") + QChar(0x202E) + "gpj.exe" + QChar(0x2066) + 'x' << QString("photo") + mark + "gpj.exe" + mark + 'x';
        QTest::newRow("marks that are dropped") << QString(QChar(0x200F)) + "a" + QChar(0x200E) + QChar(0xFEFF) + 'b' << "ab";
        QTest::newRow("lines") << QString("a\r\nb\rc\nd") + QChar(0x2028) + "e\tf" << "a\nb\nc\nd\ne f";
        QTest::newRow("many lines") << QString("x\n").repeated(200) + 'y' << QString("x\n").repeated(glancelot::detail::kMaxMetadataLines) + QString("x ").repeated(200 - glancelot::detail::kMaxMetadataLines) + 'y';
        QTest::newRow("long") << QString(5000, 'x') << QString(4096, 'x') + QChar(0x2026);
        QTest::newRow("cut in a character") << QString(4095, 'x') + QString::fromUcs4(U"\U0001F600") + "yy" << QString(4095, 'x') + QChar(0x2026);
    }
    void textIsCleaned() { QFETCH(QString, text); QFETCH(QString, shown); QCOMPARE(glancelot::detail::displayText(text), shown); }
    // In both views and on the clipboard.
    void noUncleanTextLeavesTheModel() {
        const QByteArray evil = "safe\x1b\xe2\x80\xae" "evil";
        const auto record = parsed(jpeg(exifSegment(tiff({text(0x010F, evil), text(0x0110, evil), text(0x0131, evil)}, {text(0xA434, evil), text(0x9003, evil)}, {text(1, evil)}))
            + xmpSegment(rdf("<dc:title>" + evil.mid(5) + "</dc:title>")) + iptcSegment(dataset(2, 90, evil.mid(5)))) );
        QVERIFY(record.cameraMake.contains(QChar(0x1b))); // the case is real
        const auto clean = [](const QString& text) { for (const QChar c : text) if ((c < QChar(0x20) && c != '\n') || (c >= QChar(0x202A) && c <= QChar(0x202E))) return false; return true; };
        Details details(record); for (const char* block : {"EXIF", "IPTC", "XMP"}) QVERIFY(details.list->toggle(details.row(block)));
        for (const QString& line : details.lines()) QVERIFY2(clean(line), qPrintable(line));
        for (int i = 0; i < details.model.rowCount(); ++i) for (const int role : {MetadataModel::LabelRole, MetadataModel::ValueRole, MetadataModel::RawValueRole}) QVERIFY(clean(details.model.data(details.model.index(i), role).toString()));
        for (const QString& text : {details.model.cameraSummary(), details.model.dateTimeSummary(), details.model.locationSummary(), details.model.copySummary()}) QVERIFY2(clean(text), qPrintable(text));
        QVERIFY(details.list->copy(details.row("Camera"))); QVERIFY(clean(QGuiApplication::clipboard()->text())); QVERIFY(QGuiApplication::clipboard()->text().startsWith("safe"));
    }

    // ---- the list

    void copying() {
        Details details(parsed(fullPhoto())); auto* clipboard = QGuiApplication::clipboard();
        QVERIFY(details.list->copy(details.row("Shutter speed"))); QCOMPARE(clipboard->text(), QString("1/250 s"));
        QVERIFY(details.list->copy(details.row("Author and rights"))); QCOMPARE(clipboard->text(), QString("Author and rights\nAuthor: A. Author\nCopyright: (c) 2026 A. Author"));
        QVERIFY(details.list->copy(details.row("XMP"))); // closed
        QCOMPARE(clipboard->text(), QString("XMP\nmy:Rating: 4\nphotoshop:State: California\nmy:Steps[1]/my:what: crop\nmy:Steps[2]/my:what: sharpen"));
        QVERIFY(details.list->copy(details.row("EXIF"))); QVERIFY(clipboard->text().contains("\n0x829A Exif ExposureTime: 1/250\n"));
        QVERIFY(!details.list->copy(-1)); QVERIFY(!details.list->copy(details.list->rowCount())); QVERIFY(!details.list->toggle(details.row("Camera")));
    }
    void theSameLineInTheNextPhoto() {
        Details details(parsed(fullPhoto())); QVERIFY(details.list->toggle(details.row("IPTC")));
        const QString second = details.list->key(details.row("Keywords")), speed = details.list->key(details.row("Shutter speed"));
        int sea = -1; for (int i = 0; i < details.list->rowCount(); ++i) if (details.lines()[i] == "2:25 Keywords=sea") sea = i;
        QVERIFY(sea > 0); const QString seaKey = details.list->key(sea); QCOMPARE(details.list->rowOf(seaKey), sea); QVERIFY(seaKey != details.list->key(sea - 1));
        QCOMPARE(details.list->rowOf(second), details.row("Keywords"));
        QSignalSpy before(details.list, &MetadataInspectorModel::aboutToRefill), after(details.list, &MetadataInspectorModel::refilled);
        details.model.clear(); QCOMPARE(details.list->rowCount(), 0); QCOMPARE(details.list->rowOf(speed), -1);
        details.model.setRecord(parsed(fullPhoto(60)));
        QCOMPARE(details.at(details.list->rowOf(speed), MetadataInspectorModel::ValueRole), QString("1/60 s")); QVERIFY(details.lines().contains("2:25 Keywords=sea")); // and the block is still open
        QCOMPARE(before.size(), 2); QCOMPARE(after.size(), 2);
    }
    void noRowsUnlessItIsOnScreen() {
        Details details; details.list->setActive(false);
        QSignalSpy resets(details.list, &QAbstractItemModel::modelReset);
        details.model.setRecord(parsed(fullPhoto())); QCOMPARE(details.list->rowCount(), 0); QCOMPARE(resets.size(), 0);
        details.list->setActive(true); QVERIFY(details.list->rowCount() > 20);
        details.list->setActive(false); QCOMPARE(details.list->rowCount(), 0);
    }
    void everyTextIsInThePseudoLocale() {
        const auto file = [](const char* name) { QFile f(QString(GLANCELOT_TEST_SOURCE_DIR "/") + name); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString(); };
        QXmlStreamReader xml(file("translations/glancelot_en_XA.ts")); QString context, source; QSet<QString> finished;
        while (!xml.atEnd()) {
            if (!xml.readNextStartElement()) continue;
            if (xml.name() == u"name") context = xml.readElementText();
            else if (xml.name() == u"source") source = xml.readElementText();
            else if (xml.name() == u"translation" && !xml.attributes().hasAttribute("type") && xml.readElementText(QXmlStreamReader::SkipChildElements).startsWith('[')) finished << context + '/' + source;
        }
        QVERIFY(!xml.hasError());
        static const QRegularExpression inCode("\\b(?:tr\\(|QT_TRANSLATE_NOOP\\(\"MetadataInspectorModel\", )\"([^\"]+)\""), inQml("qsTr\\(\"([^\"]+)\"\\)");
        for (const auto& [name, where, call, least] : {std::tuple{"src/app/metadata_inspector_model.cpp", "MetadataInspectorModel", &inCode, 60}, {"ui/MetadataInspector.qml", "MetadataInspector", &inQml, 8}, {"ui/MetadataHud.qml", "MetadataHud", &inQml, 20}}) {
            int count = 0;
            for (const auto& match : call->globalMatch(file(name))) { ++count; const QString key = QString(where) + '/' + match.captured(1); QVERIFY2(finished.contains(key), qPrintable(key)); }
            QVERIFY2(count >= least, qPrintable(QString("%1: %2").arg(name).arg(count)));
        }
    }
};

QTEST_MAIN(MetadataInspectorTests)
#include "metadata_inspector_tests.moc"
