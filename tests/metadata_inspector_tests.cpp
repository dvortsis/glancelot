// META-01-FULL: what the parser lists of a photo's metadata, and the sections that the inspector's model makes of it. Without a window.
#include "glancelot/metadata_model.hpp"
#include "metadata_inspector_model.hpp"
#include "metadata_inspector_test_support.hpp"
#include "metadata_payload.hpp"
#include "metadata_text.hpp"
#include "shared_file_read.hpp" // windows.h
#include <QClipboard>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QXmlStreamReader>
#include <cmath>
#include <cstring>
#include <stop_token>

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
    QString at(int row, int role) const { return list->data(list->index(row), role).toString().replace(QChar(0x202f), u' '); } // a narrow space stands before PM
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
        const QString size = QLocale().formattedDataSize(QFileInfo(path).size(), 1, QLocale::DataSizeTraditionalFormat);
        const QStringList expected{"[Photo]", "Camera=Example C1", "Lens=35mm F1.8", "Focal length=35 mm (like 52 mm in 35 mm terms)", "Aperture=f/2.8", "Shutter speed=1/250 s", "ISO=400",
            "Date taken=5/1/2026 2:03:22 PM +02:00", QString::fromUtf8("Size=320 × 200 (0.1 MP)"),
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
                 "0x927C Exif MakerNote=Data, 2.0 kB", "0x0002 GPS GPSLatitude=37/1, 46/1, 295/10", "0x0005 GPS GPSAltitudeRef=0", "2:25 Keywords=sea", "2:90 City=San Francisco",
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
        QTest::newRow("a wide aperture") << exif({ratio(0x829D, {95, 100})}) << "Aperture" << "f/0.95";
        QTest::newRow("an aperture between two stops") << exif({ratio(0x829D, {125, 100})}) << "Aperture" << "f/1.25";
        QTest::newRow("compensation without a value") << exif({ratio(0x9204, {0, 0}, 10)}) << "Exposure compensation" << "(not there)";
        QTest::newRow("no compensation") << exif({ratio(0x9204, {0, 3}, 10)}) << "Exposure compensation" << "+0.0 EV";
        QTest::newRow("a long text") << tiff({text(0x0131, QByteArray(5000, 'x'))}) << "Software" << QString(4096, 'x') + QChar(0x2026);
        QTest::newRow("only the last change, not when it was taken") << tiff({text(0x0132, "2026:06:01 10:00:00")}) << "Date taken" << "(not there)";
        QTest::newRow("only the last change") << tiff({text(0x0132, "2026:06:01 10:00:00")}) << "Changed" << "6/1/2026 10:00:00 AM";
        QTest::newRow("changed later") << tiff({text(0x0132, "2026:06:01 10:00:00")}, {text(0x9003, "2026:05:01 14:03:22")}) << "Date taken" << "5/1/2026 2:03:22 PM";
        QTest::newRow("a blank time zone") << exif({text(0x9003, "2026:05:01 14:03:22"), text(0x9011, "   :  ")}) << "Date taken" << "5/1/2026 2:03:22 PM";
        QTest::newRow("focal length alone") << exif({ratio(0x920A, {183, 10})}) << "Focal length" << "18.3 mm";
        QTest::newRow("the same focal length twice") << exif({ratio(0x920A, {50, 1}), number(0xA405, 50)}) << "Focal length" << "50 mm";
        QTest::newRow("ISO above 65535") << exif({number(0x8827, 65535), longNumber(0x8832, 102400)}) << "ISO" << "102400";
        QTest::newRow("a clock that isn't set") << exif({text(0x9003, "0000:00:00 00:00:00")}) << "Date taken" << "(not there)";
        QTest::newRow("a blank date") << exif({text(0x9003, "    :  :     :  :  ")}) << "Date taken" << "(not there)";
        QTest::newRow("turned") << tiff({number(0x0112, 6)}) << "Orientation" << QString::fromUtf8("Rotated 90° CW (6)");
        QTest::newRow("not turned") << tiff({number(0x0112, 1)}) << "Orientation" << "(not there)";
        QTest::newRow("no position") << tiff({}, {}, {text(1, "N"), ratio(2, {0, 0, 0, 0, 0, 0}), text(3, "E"), ratio(4, {0, 0, 0, 0, 0, 0})}) << "Position" << "(not there)";
        QTest::newRow("half a position") << tiff({}, {}, {text(1, "N"), ratio(2, {1, 1, 2, 1, 3, 1})}) << "Position" << "(not there)";
        const auto place = [](const QList<quint32>& latitude, const QByteArray& north = "N", const QByteArray& east = "E") {
            QList<Entry> gps{ratio(2, latitude), ratio(4, {0, 1, 7, 1, 0, 1})}; // the letters come behind the numbers
            if (!north.isEmpty()) gps << text(1, north);
            if (!east.isEmpty()) gps << text(3, east);
            return tiff({}, {}, gps);
        };
        QTest::newRow("minutes with decimals") << place({51, 1, 3056, 100, 0, 1}) << "Position" << QString::fromUtf8("51° 30' 33.6\" N, 0° 7' 0.0\" E");
        QTest::newRow("degrees with decimals") << place({515, 10, 0, 1, 0, 1}) << "Position" << QString::fromUtf8("51° 30' 0.0\" N, 0° 7' 0.0\" E");
        QTest::newRow("seconds that fill the minute") << place({51, 1, 30, 1, 5996, 100}) << "Position" << QString::fromUtf8("51° 31' 0.0\" N, 0° 7' 0.0\" E");
        QTest::newRow("seconds that fill the degree") << place({50, 1, 59, 1, 5996, 100}) << "Position" << QString::fromUtf8("51° 0' 0.0\" N, 0° 7' 0.0\" E");
        QTest::newRow("in the south and west") << place({51, 1, 30, 1, 0, 1}, "S", "W") << "Position" << QString::fromUtf8("51° 30' 0.0\" S, 0° 7' 0.0\" W");
        QTest::newRow("no direction") << place({51, 1, 30, 1, 0, 1}, {}, {}) << "Position" << QString::fromUtf8("51° 30' 0.0\", 0° 7' 0.0\" (direction not given)");
        QTest::newRow("one direction") << place({51, 1, 30, 1, 0, 1}, "N", {}) << "Position" << QString::fromUtf8("51° 30' 0.0\" N, 0° 7' 0.0\" (direction not given)");
        QTest::newRow("no place on earth") << place({95, 1, 0, 1, 0, 1}) << "Position" << "(not there)";
        QTest::newRow("no altitude") << tiff({}, {}, {ratio(6, {0, 0})}) << "Altitude" << "(not there)";
        QTest::newRow("below the sea") << tiff({}, {}, {{5, 1, 1, QByteArray(1, '\1')}, ratio(6, {43, 1})}) << "Altitude" << "43.0 m below sea level";
        QTest::newRow("the camera's own caption") << tiff({text(0x010E, "OLYMPUS DIGITAL CAMERA         ")}) << "Caption" << "(not there)";
        QTest::newRow("a caption in EXIF") << tiff({text(0x010E, "Two boats")}) << "Caption" << "Two boats";
    }
    void valuesReadAsOnACamera() {
        QFETCH(QByteArray, file); QFETCH(QString, label); QFETCH(QString, value);
        QCOMPARE(Details(parsed(file)).value(label), value);
    }

    // What other parts of the program may use as a position.
    void aPositionNeedsBothDirections_data() {
        QTest::addColumn<QByteArray>("north"); QTest::addColumn<QByteArray>("east"); QTest::addColumn<bool>("position");
        QTest::newRow("both") << QByteArray("S") << QByteArray("W") << true;
        QTest::newRow("none") << QByteArray() << QByteArray() << false;
        QTest::newRow("one") << QByteArray("S") << QByteArray() << false;
        QTest::newRow("another letter") << QByteArray("X") << QByteArray("W") << false;
    }
    void aPositionNeedsBothDirections() {
        QFETCH(QByteArray, north); QFETCH(QByteArray, east); QFETCH(bool, position);
        QList<Entry> gps{ratio(2, {51, 1, 3056, 100, 0, 1}), ratio(4, {0, 1, 7, 1, 0, 1}), ratio(6, {43, 1})};
        if (!north.isEmpty()) gps << text(1, north);
        if (!east.isEmpty()) gps << text(3, east);
        const Details details(parsed(tiff({}, {}, gps))); const auto& record = details.model.record();
        QCOMPARE(record.hasGps, position); QCOMPARE(details.model.hasGps(), position); QCOMPARE(details.model.locationSummary().isEmpty(), !position); QCOMPARE(details.model.copyGps().isEmpty(), !position);
        QVERIFY(std::abs(record.latitude - (position ? -51.509333 : 0)) < 0.00001); QVERIFY(std::abs(record.longitude - (position ? -0.116667 : 0)) < 0.00001);
        QCOMPARE(details.value("Altitude"), QString("43.0 m"));
    }
    // The fields and the list of raw tags read the same text.
    void iptcText_data() {
        QTest::addColumn<QByteArray>("before"); QTest::addColumn<QByteArray>("author"); QTest::addColumn<QString>("shown");
        const auto coded = [](const char* name) { return dataset(1, 90, name); };
        QTest::newRow("UTF-8") << QByteArray() << QByteArray("M\xc3\xbcller") << QString::fromUtf8("Müller");
        QTest::newRow("Latin-1") << QByteArray() << QByteArray("M\xfcller") << QString::fromUtf8("Müller");
        QTest::newRow("Windows-1252") << QByteArray() << QByteArray("\x93M\xfcller\x94 \x80") << QString::fromUtf8("“Müller” €");
        QTest::newRow("Latin-1 that reads as UTF-8") << coded("\x1b.A") << QByteArray("M\xc3\xbcller") << QString::fromUtf8("MÃ¼ller");
        QTest::newRow("says UTF-8 and isn't") << coded("\x1b%G") << QByteArray("M\xfcller") << QString::fromUtf8("Müller");
        QTest::newRow("says UTF-8") << coded("\x1b%G") << QByteArray("M\xc3\xbcller") << QString::fromUtf8("Müller");
    }
    void iptcText() {
        QFETCH(QByteArray, before); QFETCH(QByteArray, author); QFETCH(QString, shown);
        Details details(parsed(jpeg(iptcSegment(before + dataset(2, 80, author) + dataset(2, 25, author) + dataset(2, 90, author)))));
        for (const char* label : {"Author", "Keywords", "City"}) QCOMPARE(details.value(label), shown);
        QVERIFY(details.list->toggle(details.row("IPTC"))); const QStringList lines = details.lines();
        for (const char* line : {"2:80 Byline=", "2:25 Keywords=", "2:90 City="}) QVERIFY2(lines.contains(line + shown), line);
    }
    // XMP, unless the checksum says that a program changed the IPTC block later and didn't know of the XMP.
    void whoseValueCounts_data() {
        QTest::addColumn<int>("checksum"); QTest::addColumn<bool>("iptcFirst"); QTest::addColumn<QString>("from");
        for (const bool first : {false, true}) for (const auto& [name, checksum, from] : {std::tuple{"no checksum", 0, "XMP"}, {"the block is as it was", 1, "XMP"}, {"changed later", 2, "IPTC"}})
            QTest::addRow("%s, %s first", name, first ? "IPTC" : "XMP") << checksum << first << QString(from);
    }
    void whoseValueCounts() {
        QFETCH(int, checksum); QFETCH(bool, iptcFirst); QFETCH(QString, from);
        const QByteArray fields = dataset(2, 5, "title in IPTC") + dataset(2, 90, "city in IPTC") + dataset(2, 25, "keyword in IPTC") + dataset(2, 101, "country in IPTC");
        const QByteArray iptc = iptcSegment(fields, checksum == 0 ? QByteArray() : QCryptographicHash::hash(checksum == 1 ? fields : QByteArray("older"), QCryptographicHash::Md5));
        const QByteArray xmp = xmpSegment(rdf("<dc:title>title in XMP</dc:title><dc:subject><rdf:Bag><rdf:li>keyword in XMP</rdf:li></rdf:Bag></dc:subject><photoshop:Credit>credit in XMP</photoshop:Credit>", "photoshop:City=\"city in XMP\""));
        const Details details(parsed(jpeg(iptcFirst ? iptc + xmp : xmp + iptc)));
        QCOMPARE(details.value("Title"), "title in " + from); QCOMPARE(details.value("City"), "city in " + from); QCOMPARE(details.value("Keywords"), "keyword in " + from);
        QCOMPARE(details.value("Country"), QString("country in IPTC")); QCOMPARE(details.value("Credit"), QString("credit in XMP")); // only one has it
    }
    // The directory behind the main one is about the small picture. Programs that turn a photo often leave the old direction there.
    void theSmallPictureChangesNothing() {
        QTemporaryDir dir; QVERIFY(dir.isValid()); const QString path = dir.filePath("photo.jpg");
        const QList<Entry> thumbnail{text(0x0110, "Small"), number(0x0112, 6), text(0x0131, "Small"), text(0x0132, "2020:01:01 00:00:00"), {0x02BC, 1, quint32(rdf("<dc:title>Small</dc:title>").size()), rdf("<dc:title>Small</dc:title>")}};
        QVERIFY(write(path, jpeg(exifSegment(withSmallPicture({text(0x0110, "C1"), number(0x0112, 1)}, thumbnail)))));
        glancelot::detail::PictureFacts facts; facts.size = {320, 200};
        Details details(glancelot::detail::readMetadata(path, facts, 1));
        QCOMPARE(details.value("Camera"), QString("C1")); QCOMPARE(details.value("Size"), QString::fromUtf8("320 × 200 (0.1 MP)"));
        for (const char* label : {"Orientation", "Software", "Changed", "Title"}) QCOMPARE(details.value(label), QString("(not there)"));
        QVERIFY(details.list->toggle(details.row("EXIF"))); QVERIFY(details.lines().contains("0x0112 IFD1 Orientation=6")); // but it is listed
        const auto turned = parsed(withSmallPicture({text(0x0110, "C1"), number(0x0112, 6)}, {number(0x0112, 1)}));
        QCOMPARE(turned.orientationCode, 6);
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
        QVERIFY(write(dir.filePath("c.png"), pngBehind({int(picture.size())}, pngChunk("tEXt", QByteArray("Title\0Hallo", 11)) + pngChunk("eXIf", exif))));
        for (const char* name : {"a.webp", "b.tif", "c.png"}) {
            const auto record = glancelot::detail::readMetadata(dir.filePath(name), {}, 1);
            QVERIFY2(record.cameraModel == "C1" && !record.damaged && !record.leftOut && !record.unseen, name);
        }
        QCOMPARE(glancelot::detail::readMetadata(dir.filePath("c.png"), {}, 1).iptcTitle, QString("Hallo"));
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
        QTest::newRow("RAF, filling bytes in its picture") << "a.raf" << raf(jpeg(QByteArray("\xFF\xFF", 2) + exifSegment(tiff(main, exifTags(), gpsTags())))) << parts + 2;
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
                 {"Date taken", "5/1/2026 2:03:22 PM +02:00"}, {"Size", "(not there)"}, {"Position", "37\u00b0 46' 29.5\" N, 122\u00b0 25' 9.8\" W"}, {"Altitude", "12.5 m"}};
        for (const auto& [label, value] : expected)
            QVERIFY2(details.value(label) == QString::fromUtf8(value), qPrintable(QString(label) + ": " + details.value(label)));
        QCOMPARE(details.lines().filter(QRegularExpression("^!")).size(), 0);
        for (const auto& item : record.items) QVERIFY2(!item.key.endsWith("Orientation"), qPrintable(item.value));
    }
    void aRawFileThatIsDamagedOrTooLong_data() {
        QTest::addColumn<QByteArray>("file"); QTest::addColumn<qint64>("fileSize"); QTest::addColumn<QString>("camera"); QTest::addColumn<bool>("damaged"); QTest::addColumn<bool>("leftOut"); QTest::addColumn<bool>("unseen");
        const auto row = [](const char* name, const QByteArray& file, const char* camera, bool damaged, bool leftOut, qint64 fileSize = 0, bool unseen = false) { QTest::newRow(name) << file << std::max<qint64>(fileSize, file.size()) << QString(camera) << damaged << leftOut << unseen; };
        const QByteArray picture = jpeg(exifSegment(tiff(mainTags(), exifTags(), gpsTags()))), none, longer = jpeg(exifSegment(tiff(mainTags())) + segment(0xED, QByteArray(30000, 'x')));
        const auto lost = mainTags() + QList<Entry>{{0x013B, 2, 9000, le32(0xFFFFFF00u)}};
        row("RW2, only its own directory", rw2(none, exifTags()), "Example C1", false, false);
        row("RW2, a picture without details", rw2(jpeg({}), exifTags()), "Example C1", false, false);
        row("RAF, a picture without details", raf(jpeg({})), "(not there)", false, false);
        row("RAF, a picture that goes on behind the read", raf(longer).first(148 + 2000), "Example C1", false, true, 400000);
        row("RAF, a picture behind the read", raf(picture, 9000).first(5000), "(not there)", false, false, 400000, true);
        row("RAF, a place without a picture", raf(picture).replace(84, 4, be32(20)), "(not there)", false, false, 400000, true);
        row("RAF, a picture without a length", raf(picture).replace(88, 4, be32(0)), "(not there)", false, false, 400000, true);
        const QByteArray panasonic = rw2(picture, exifTags());
        row("RW2, a picture behind the read", panasonic.first(panasonic.size() - picture.size()), "Example C1", false, false, 400000, true);
        row("RAF, a file that ends before its picture", raf(picture, 9000).first(5000), "(not there)", true, false);
        row("CR3, a value outside of its block", cr3(lost, exifTags(), gpsTags()), "Example C1", true, false);
        row("CR3, a box that is no TIFF", cr3(mainTags(), exifTags(), gpsTags()).replace("CMT4" + QByteArray("II*\0", 4), "CMT4" "JUNK"), "Example C1", true, false);
        const QByteArray canon = cr3(mainTags(), exifTags(), gpsTags());
        row("CR3, a box that goes on behind the read", canon.first(canon.size() - 20), "Example C1", false, true, 400000, true);
        row("CR3, all of it behind the read", box("ftyp", QByteArray("crx \0\0\0\1crx isom", 16)) + box("free", QByteArray(500, '\0')), "(not there)", false, false, 400000, true);
        row("ORF, a value outside of the file", orf(tiff(lost, exifTags())), "Example C1", true, false);
        row("ORF, a value behind the read", orf(tiff(mainTags() + QList<Entry>{{0x013B, 2, 9000, le32(200000)}}, exifTags())), "Example C1", false, true, 400000);
    }
    void aRawFileThatIsDamagedOrTooLong() {
        QFETCH(QByteArray, file); QFETCH(qint64, fileSize); QFETCH(QString, camera); QFETCH(bool, damaged); QFETCH(bool, leftOut); QFETCH(bool, unseen);
        MetadataRecord record; record.valid = true;
        glancelot::detail::parseMetadataHeader(file, record, {fileSize, {}, 0});
        QVERIFY(record.known); QCOMPARE(record.damaged, damaged); QCOMPARE(record.leftOut, leftOut); QCOMPARE(record.unseen, unseen);
        const Details details(record); QCOMPARE(details.value("Camera"), camera);
        QCOMPARE(details.lines().contains("!Only the beginning of this file was read. It may have more details."), unseen);
        if (unseen) QVERIFY(!details.lines().contains("!This photo has no EXIF, IPTC or XMP."));
        if (file.startsWith("IIU")) { // the sensor's numbers are listed, and are no position
            QCOMPARE(details.value("Position"), QString("(not there)")); QVERIFY(!record.hasGps); QCOMPARE(raw(record, RawTag::Block::Exif, "IFD0"), QString("0340")); QCOMPARE(details.value("Shutter speed"), QString("1/250 s"));
        }
    }
    // XMP has a place of its own in two of the formats.
    void xmpOfRawFiles() {
        const QByteArray packet = rdf("<dc:title>Bridge</dc:title>", "my:Rating=\"4\""), picture = jpeg(exifSegment(tiff(mainTags(), exifTags(), gpsTags()))), canon = cr3(mainTags(), exifTags(), gpsTags());
        const QByteArray withBox = canon + box("uuid", QByteArray::fromHex("be7acfcb97a942e89c71999491e3afac") + packet + QByteArray(2000, ' '));
        for (const QByteArray& file : {withBox, rw2(picture, exifTags(), {{0x02BC, 1, quint32(packet.size()), packet}}), rw2({}, exifTags(), {{0x02BC, 1, quint32(packet.size()), packet}})}) {
            const auto record = parsed(file); const QByteArray start = file.first(12).toHex();
            QVERIFY2(raw(record, RawTag::Block::Xmp, "my:Rating") == "4" && record.iptcTitle == "Bridge" && record.cameraModel == "Example C1", start.constData());
            QVERIFY2(record.rawTagCounts[2] == 2 && !record.damaged && !record.leftOut && !record.unseen, start.constData());
        }
        const auto notes = [](const QByteArray& file, qint64 size) { MetadataRecord record; record.valid = true; glancelot::detail::parseMetadataHeader(file, record, {size, {}, 0}); return QList<bool>{record.damaged, record.leftOut, record.unseen}; };
        QCOMPARE(notes(withBox.chopped(100), 400000), (QList<bool>{false, true, false})); // the box goes on behind the read
        QCOMPARE(notes(canon, 400000), (QList<bool>{false, false, true}));                // no box so far
        const QByteArray outside = rw2(picture, exifTags(), {{0x02BC, 1, 5000000, le32(100)}}); QCOMPARE(notes(outside, outside.size()), (QList<bool>{true, false, false}));
    }
    // What holds for other photos holds here: the directions, the date of the last change, the small picture, and one budget and stop for all blocks.
    void rawFilesFollowTheSameRules() {
        const auto gps = QList<Entry>{ratio(2, {51, 1, 3056, 100, 0, 1}), ratio(4, {0, 1, 7, 1, 0, 1})}; auto main = mainTags(); main << text(0x0132, "2026:06:01 10:00:00");
        for (const QByteArray& file : {cr3(main, exifTags(), gps), raf(jpeg(exifSegment(tiff(main, exifTags(), gps)))), orf(tiff(main, exifTags(), gps)), rw2(jpeg(exifSegment(tiff(main, exifTags(), gps))), exifTags())}) {
            const Details details(parsed(file)); const QByteArray start = file.first(12).toHex(); const char* const name = start.constData();
            QVERIFY2(details.value("Position") == QString::fromUtf8("51° 30' 33.6\", 0° 7' 0.0\" (direction not given)") && !details.model.hasGps(), name);
            QVERIFY2(details.value("Date taken") == "5/1/2026 2:03:22 PM +02:00" && details.value("Changed") == "6/1/2026 10:00:00 AM", name);
            std::stop_source passed; passed.request_stop(); MetadataRecord record;
            glancelot::detail::parseMetadataHeader(file, record, {}, passed.get_token()); QVERIFY2(record.rawTags.isEmpty(), name);
        }
        const auto first = parsed(orf(withSmallPicture({text(0x0110, "C1")}, {text(0x0110, "Small")}))); QCOMPARE(first.cameraModel, QString("C1"));
        const auto often = parsed(orf(namedOften(0x02BC, QByteArray(300, ' ') + rdf("<my:b>" + QByteArray(60000, 'x') + "</my:b>"), 300, 1)));
        QVERIFY(often.leftOut); QVERIFY(often.rawTagCounts[2] >= 1 && often.rawTagCounts[2] <= glancelot::detail::kMaxMetadataWork / 60000 + 1);
    }

    // "No details" only after a look at the whole file.
    void aPngFileThatGoesOn() {
        QTemporaryDir dir; QVERIFY(dir.isValid());
        const QString unseen = "!Only the beginning of this file was read. It may have more details.", none = "!This photo has no EXIF, IPTC or XMP.";
        const QByteArray exif = pngChunk("eXIf", tiff({text(0x0110, "C1")}));
        const auto lines = [&](const QByteArray& bytes) { const QString path = dir.filePath("photo.png"); return write(path, bytes) ? Details(glancelot::detail::readMetadata(path, {}, 1)).lines() : QStringList(); };
        const QStringList without = lines(pngBehind({400 * 1024}, {})); QVERIFY(without.contains(none)); QVERIFY(!without.contains(unseen));
        const QStringList many = lines(pngBehind(QList<int>(glancelot::detail::kMaxPngChunks + 10, 64), exif)); QVERIFY(many.contains(unseen)); QVERIFY(!many.contains(none));
        const QStringList packed = lines(pngBehind({10}, pngChunk("zTXt", QByteArray("Title\0\0packed", 13)))); QVERIFY(packed.contains("!This photo has more details than are read here.")); QVERIFY(!packed.contains(none));
        // With EXIF in front of a picture as long, nobody misses more. A text there says nothing about the rest.
        const QList<int> parts(glancelot::detail::kMaxPngChunks + 10, 64);
        const QStringList found = lines(pngBehind(parts, {}).insert(33, exif)); QVERIFY(found.contains("Camera=C1")); QCOMPARE(found.filter(QRegularExpression("^!")), QStringList());
        const QStringList program = lines(pngBehind(parts, exif).insert(33, pngChunk("tEXt", QByteArray("Software\0Maker", 14)))); QVERIFY(program.contains(unseen)); QVERIFY(!program.contains("Camera=C1"));
        // The beginning alone.
        const QByteArray whole = pngBehind({40000}, exif);
        MetadataRecord record; record.valid = true; glancelot::detail::parseMetadataHeader(whole.first(1000), record, {whole.size(), {}, 0});
        QVERIFY(record.unseen); QVERIFY(Details(record).lines().contains(unseen)); QVERIFY(!Details(record).lines().contains(none));
    }
    // On a slow drive, the picture between the headers isn't read for them.
    void theWayBehindAPictureReadsOnlyHeaders() {
        const auto readSoFar = [] { QFile io("/proc/self/io"); return io.open(QIODevice::ReadOnly) ? io.readAll().split('\n').value(0).mid(7).toLongLong() : -1; };
        if (readSoFar() < 0) QSKIP("Only Linux says how much a program has read.");
        QTemporaryDir dir; QVERIFY(dir.isValid()); const QString path = dir.filePath("photo.png");
        QVERIFY(write(path, pngBehind(QList<int>(1000, 8192), pngChunk("eXIf", tiff({text(0x0110, "C1")})))));
        const qint64 before = readSoFar(); QCOMPARE(glancelot::detail::readMetadata(path, {}, 1).cameraModel, QString("C1"));
        const qint64 read = readSoFar() - before; QVERIFY2(read >= glancelot::detail::kMetadataReadBytes && read < 1024 * 1024, qPrintable(QString::number(read)));
    }
    void aFileThatCannotBeRead() {
        QTemporaryDir dir; QVERIFY(dir.isValid()); const QString path = dir.filePath("photo.jpg"); QVERIFY(write(path, fullPhoto()));
        QVERIFY(!glancelot::detail::readMetadata(path, {}, 1).unopened);
#ifdef Q_OS_WIN // where a file can't lose the right to be read this way, but another program can have it to itself
        const HANDLE other = CreateFileW(QDir::toNativeSeparators(path).toStdWString().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(other != INVALID_HANDLE_VALUE); const auto closed = qScopeGuard([other] { CloseHandle(other); });
        const bool readable = false;
#else
        QVERIFY(QFile::setPermissions(path, {})); const auto back = qScopeGuard([&] { QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner); });
        const bool readable = [&] { QFile file(path); return file.open(QIODevice::ReadOnly); }(); // a system administrator still can
#endif
        QCOMPARE(glancelot::detail::readMetadata(path, {}, 1).unopened, !readable);
        MetadataRecord record; record.valid = record.unopened = true; record.fileName = "photo.jpg";
        const QStringList lines = Details(record).lines();
        QCOMPARE(lines.value(0), QString("!This file can't be read, so its details aren't known.")); QVERIFY(!lines.value(1).startsWith('!')); QVERIFY(lines.contains("File name=photo.jpg"));
    }

    // ---- damaged files and limits

    void aBlockIsReadOnce() {
        const auto xmp = parsed(namedOften(0x02BC, rdf("<my:a>1</my:a><my:b>2</my:b>"), 1000, 0));
        QCOMPARE(xmp.rawTagCounts[0], 1001); QCOMPARE(xmp.rawTagCounts[2], 2); QVERIFY(!xmp.leftOut); QVERIFY(!xmp.damaged);
        const auto iptc = parsed(namedOften(0x83BB, dataset(2, 25, "one"), 1000, 0));
        QCOMPARE(iptc.rawTagCounts[1], 1); QCOMPARE(iptc.iptcKeywords, QStringList{"one"}); QVERIFY(!iptc.leftOut); QVERIFY(!iptc.damaged);
    }
    // Blocks that lie over each other count each time, so the work has one limit whatever the directory says.
    void theWorkHasALimit() {
        const QByteArray packet = QByteArray(300, ' ') + rdf("<my:a>1</my:a><my:b>" + QByteArray(60000, 'x') + "</my:b>");
        const auto xmp = parsed(namedOften(0x02BC, packet, 300, 1));
        QVERIFY(xmp.leftOut); QCOMPARE(xmp.cameraModel, QString("C1")); QVERIFY(Details(xmp).lines().contains("!This photo has more details than are read here."));
        QVERIFY2(xmp.rawTagCounts[2] >= 2 && xmp.rawTagCounts[2] <= 2 * (glancelot::detail::kMaxMetadataWork / packet.size() + 1), qPrintable(QString::number(xmp.rawTagCounts[2])));
        const auto iptc = parsed(namedOften(0x83BB, dataset(2, 90, "k").repeated(10000), 300, 6));
        QVERIFY(iptc.leftOut); QCOMPARE(iptc.city, QString("k"));
        QVERIFY2(iptc.rawTagCounts[1] >= 10000 && iptc.rawTagCounts[1] <= glancelot::detail::kMaxTiffEntries, qPrintable(QString::number(iptc.rawTagCounts[1])));
        // Photoshop resources without one that is known. So few entries stay within the limit if only the entries count.
        QVERIFY(parsed(namedOften(0x8649, QByteArray(60000, '\0'), 100, 1)).leftOut); QVERIFY(!parsed(namedOften(0xC000, QByteArray(60000, '\0'), 100, 1)).leftOut);
        QVERIFY(parsed(namedOften(0x010F, QByteArray(60000, 'x'), 300, 1)).leftOut); // a text that isn't said to be one
    }
    void aReadOfAPassedPhotoEnds() {
        std::stop_source passed; MetadataRecord record;
        glancelot::detail::parseMetadataHeader(fullPhoto(), record, {}, passed.get_token()); QVERIFY(!record.rawTags.isEmpty()); // nobody has asked yet
        passed.request_stop(); record = {};
        glancelot::detail::parseMetadataHeader(fullPhoto(), record, {}, passed.get_token()); QVERIFY(record.rawTags.isEmpty()); QVERIFY(record.items.isEmpty());
        QTemporaryDir dir; QVERIFY(dir.isValid()); const QString path = dir.filePath("photo.jpg"); QVERIFY(write(path, fullPhoto()));
        const int before = glancelot::detail::stoppedMetadataReads;
        QVERIFY(glancelot::detail::readMetadata(path, {}, 1, glancelot::detail::kMetadataReadBytes, passed.get_token()).items.isEmpty());
        QCOMPARE(glancelot::detail::stoppedMetadataReads - before, 1);
    }
    // One block in two segments, and a value with a length of its own.
    void longIptcBlocks() {
        const QByteArray caption(40000, 'c'), fields = dataset(2, 5, "Title") + QByteArray("\x1C\x02\x78\x80\x04", 5) + be32(quint32(caption.size())) + caption + dataset(2, 90, "City").repeated(5000);
        const QByteArray all = resource(0x0404, fields), name("Photoshop 3.0\0", 14);
        const auto record = parsed(jpeg(segment(0xED, name + all.first(60000)) + segment(0xED, name + all.sliced(60000))));
        QVERIFY(!record.damaged); QVERIFY(!record.leftOut); QCOMPARE(record.iptcDescription, QString(caption)); QCOMPARE(record.rawTagCounts[1], 5002); QCOMPARE(record.iptcTitle, QString("Title"));
        // Behind a resource of one byte that isn't filled up to two.
        const auto next = parsed(jpeg(segment(0xED, name + resource(0x0409, "x").chopped(1) + resource(0x0404, dataset(2, 90, "City")))));
        QCOMPARE(next.city, QString("City")); QVERIFY(!next.leftOut); QVERIFY(!next.damaged);
    }

    void whatIsDamagedAndWhatIsLeftOut_data() {
        QTest::addColumn<QByteArray>("file"); QTest::addColumn<qint64>("fileSize"); QTest::addColumn<bool>("damaged"); QTest::addColumn<bool>("leftOut"); QTest::addColumn<bool>("unseen");
        const auto row = [](const char* name, const QByteArray& file, bool damaged, bool leftOut, qint64 more = 0, bool unseen = false) { QTest::newRow(name) << file << file.size() + more << damaged << leftOut << unseen; };
        const QList<Entry> model{text(0x0110, "C1")};
        row("sound", jpeg(exifSegment(tiff(model))), false, false);
        row("a value outside of its block", jpeg(exifSegment(tiff(model + QList<Entry>{{0x010F, 2, 50000, le32(60000)}}))), true, false);
        row("a directory outside of its block", jpeg(exifSegment(tiff(model + QList<Entry>{longNumber(0x8769, 60000)}))), true, false);
        row("maker notes outside of their block", jpeg(exifSegment(tiff(model + QList<Entry>{{0x927C, 7, 50000, le32(60000)}}))), false, false);
        row("no TIFF header", jpeg(exifSegment("JUNKJUNKJUNK")), true, false);
        row("XML that ends", jpeg(exifSegment(tiff(model)) + xmpSegment(rdf("<dc:subject>x</dc:subject>").chopped(20))), true, false);
        row("XML that isn't", jpeg(exifSegment(tiff(model)) + xmpSegment("<a><b></a>")), true, false);
        row("XML that ends before it begins", jpeg(exifSegment(tiff(model)) + xmpSegment("<?xpacket begin=\"\"?>\n<x:xmp")), true, false);
        row("XMP that is blank", jpeg(exifSegment(tiff(model)) + xmpSegment(QByteArray(50, ' ') + QByteArray(50, '\0'))), false, false);
        row("filling bytes before a marker", jpeg(QByteArray("\xFF\xFF\xFF", 3) + exifSegment(tiff(model)) + QByteArray("\xFF", 1) + iptcSegment(dataset(2, 90, "City"))), false, false);
        row("an IPTC field that is too long", jpeg(exifSegment(tiff(model)) + iptcSegment(dataset(2, 5, "x") + QByteArray("\x1C\x02\x19\x40\x00k", 6))), true, false);
        row("an IPTC length that is too long", jpeg(exifSegment(tiff(model)) + iptcSegment(dataset(2, 5, "x") + QByteArray("\x1C\x02\x78\x80\x04\xff\xff\xff\xffk", 10))), true, false);
        row("an IPTC length of nine bytes", jpeg(exifSegment(tiff(model)) + iptcSegment(dataset(2, 5, "x") + QByteArray("\x1C\x02\x78\x80\x09\0\0\0\0\0\0\0\0\1k", 15))), true, false);
        row("Photoshop resources of another kind", jpeg(exifSegment(tiff(model)) + segment(0xED, QByteArray("Photoshop 3.0\0", 14) + resource(0x0409, "xy") + "MeSa\x04\x04 and so on")), false, true);
        row("the rest of the XMP in other segments", jpeg(exifSegment(tiff(model)) + segment(0xE1, QByteArray("http://ns.adobe.com/xmp/extension/\0", 35) + "abc")), false, true);
        const QByteArray whole = QByteArray("\xFF\xD8") + exifSegment(tiff(model)) + segment(0xED, QByteArray(30000, 'x'));
        row("longer than the read", whole.first(20000), false, true, 50000);
        row("a read that ends before the photo begins", QByteArray("\xFF\xD8") + exifSegment(tiff(model)), false, false, 50000, true);
        row("a file that ends early", whole.first(20000), true, false);
        row("text behind the read", tiff(model + QList<Entry>{{0x010F, 2, 100, le32(60000)}}), false, true, 90000);
        row("picture data behind the read", tiff(model + QList<Entry>{{0x0111, 4, 100, le32(60000)}}), false, false, 90000);
    }
    void whatIsDamagedAndWhatIsLeftOut() {
        QFETCH(QByteArray, file); QFETCH(qint64, fileSize); QFETCH(bool, damaged); QFETCH(bool, leftOut); QFETCH(bool, unseen);
        MetadataRecord record; record.valid = true;
        glancelot::detail::parseMetadataHeader(file, record, {fileSize, {}, 0});
        QCOMPARE(record.damaged, damaged); QCOMPARE(record.leftOut, leftOut); QCOMPARE(record.unseen, unseen);
        const QStringList lines = Details(record).lines();
        QCOMPARE(lines.contains("!Some details of this photo are damaged and can't be read."), damaged);
        QCOMPARE(lines.contains("!This photo has more details than are read here."), leftOut);
        QCOMPARE(lines.contains("!Only the beginning of this file was read. It may have more details."), unseen);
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
        const auto same = [](const char* name, const QString& text) { QTest::newRow(name) << text << text; };
        same("a family", QString::fromUcs4(U"\U0001F468\u200D\U0001F469\u200D\U0001F467 and \U0001F44D\U0001F3FD \u2764\uFE0F\u200D\U0001F525"));
        same("flags", QString::fromUcs4(U"\U0001F1E9\U0001F1EA \U0001F3F4\U000E0067\U000E0062\U000E0073\U000E0063\U000E0074\U000E007F"));
        same("Persian", QString::fromUcs4(U"\u0645\u06CC\u200C\u062E\u0648\u0627\u0647\u0645 12"));
        same("Hebrew", QString::fromUcs4(U"\u05EA\u05DE\u05D5\u05E0\u05D4 2026-05.jpg"));
        same("parts with their own direction", QString::fromUcs4(U"\u05EA\u05DE \u2066photo (1).jpg\u2069 \u202Bab \u2068c\u2069 d\u202C"));
        QTest::newRow("parts without an end") << QString::fromUcs4(U"a\u2067b\u202Ac\u2069d\ne\u202Cf\u2069") << QString::fromUcs4(U"a\uFFFDb\uFFFDc\uFFFDd\ne\uFFFDf\uFFFD");
        QTest::newRow("a part that ends on another line") << QString::fromUcs4(U"a\u2067b\nc\u2069") << QString::fromUcs4(U"a\uFFFDb\nc\uFFFD");
        QTest::newRow("what can't be seen") << QString::fromUcs4(U"pa\u200By\u2060p\u00ADa\u206Al\u200C.\u200Dex\U000E0061am\uFFF9ple") << "paypal.example";
        QTest::newRow("half of a pair") << QString("a") + QChar(0xD83D) + 'b' + QChar(0xDE00) << QString("a") + mark + 'b' + mark;
        QTest::newRow("lines") << QString("a\r\nb\rc\nd") + QChar(0x2028) + "e\tf" << "a\nb\nc\nd\ne f";
        QTest::newRow("many lines") << QString("x\n").repeated(200) + 'y' << QString("x\n").repeated(glancelot::detail::kMaxDisplayLines) + QString("x ").repeated(200 - glancelot::detail::kMaxDisplayLines) + 'y';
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
    // CLEAN-TEXT: the line shows the name as the rest of the app does, and the clipboard gets the file's own.
    void theFileNameIsCopiedAsItIs() {
        const QString name = QString("a") + QChar(0x202D) + "b.jpg", shown = QString("a") + QChar(0xFFFD) + "b.jpg";
        auto record = parsed(fullPhoto()); record.fileName = name;
        Details details(record); auto* clipboard = QGuiApplication::clipboard();
        QCOMPARE(details.value("File name"), shown);
        QVERIFY(details.list->copy(details.row("File name"))); QCOMPARE(clipboard->text(), name);
        QVERIFY(details.list->copy(details.row("More"))); QVERIFY(clipboard->text().contains(": " + name));
        QVERIFY(details.model.copySummary().startsWith("File: " + name));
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
