#include <QTest>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QImage>
#include <QFile>
#include <QBuffer>
#include "glancelot/metadata_model.hpp"
#include "glancelot/metadata_parser.hpp"
#include "metadata_payload.hpp"
#include <QLocale>
#include <QScopeGuard>

class MetadataTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void testBasicModelOperations();
    void testSearchAndCategoryFilter();
    void testParserWithSampleImage();
    void testValidJpegExif();
    void testGpsMetadataAndFormatting();
    void testIptcMetadataExtraction();
    void testMalformedHeaderResilience();
    void testCircularIfdLoopPrevention();
    void testOrientationMapping();
    void testClipboardHelpers();
    void testGenerationValidation();
    void xmpFromPrograms_data();
    void xmpFromPrograms();
    void xmpForms_data();
    void xmpForms();
    void xmpLanguage_data();
    void xmpLanguage();
    void xmpPrecedence();
    void xmpRowsInTheModel();

private:
    std::unique_ptr<QTemporaryDir> tempDir_;

    QByteArray createJpegWithExif(const QString& make, const QString& model, int iso,
                                 double exposureTime, double fNumber, double focalLength,
                                 const QString& dateTime, int orientation = 1);
    QByteArray createJpegWithGps(double lat, double lon, double alt);
    QByteArray createJpegWithIptc(const QString& title, const QString& author, const QString& copyright);
};

void MetadataTests::initTestCase() {
    tempDir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(tempDir_->isValid());
}

QByteArray MetadataTests::createJpegWithExif(const QString& make, const QString& model, int iso,
                                             double exposureTime, double fNumber, double focalLength,
                                             const QString& dateTime, int orientation) {
    QByteArray tiff;
    QDataStream ds(&tiff, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);

    // TIFF Header (8 bytes)
    ds << quint8('I') << quint8('I');
    ds << quint16(42);
    ds << quint32(8); // Offset to IFD0

    // Offsets calculation
    // IFD0: 2 (count) + 4 entries * 12 + 4 (next) = 54 bytes
    // So IFD0 ends at 8 + 54 = 62.
    // Exif SubIFD will start at offset 62.
    const quint32 exifIfdOffset = 62;

    // IFD0 has 4 entries: Make, Model, Orientation, ExifIFD pointer
    ds << quint16(4); // entry count

    // Tag 0x0112: Orientation (SHORT, count 1, value)
    ds << quint16(0x0112) << quint16(3) << quint32(1) << quint32(orientation);

    // Value data area starts after Exif SubIFD
    // Exif SubIFD: 2 (count) + 5 entries * 12 + 4 (next) = 66 bytes.
    // String data starts at 62 + 66 = 128.
    quint32 strOffset = 128;

    // Tag 0x010F: Make (ASCII)
    const QByteArray makeBytes = make.toUtf8() + '\0';
    ds << quint16(0x010F) << quint16(2) << quint32(makeBytes.size()) << quint32(strOffset);
    strOffset += makeBytes.size();

    // Tag 0x0110: Model (ASCII)
    const QByteArray modelBytes = model.toUtf8() + '\0';
    ds << quint16(0x0110) << quint16(2) << quint32(modelBytes.size()) << quint32(strOffset);
    strOffset += modelBytes.size();

    // Tag 0x8769: ExifIFD Pointer (LONG)
    ds << quint16(0x8769) << quint16(4) << quint32(1) << quint32(exifIfdOffset);
    ds << quint32(0); // Next IFD = 0

    // --- Exif SubIFD at offset 62 ---
    ds << quint16(5); // 5 entries

    // Tag 0x8827: ISO (SHORT)
    ds << quint16(0x8827) << quint16(3) << quint32(1) << quint32(iso);

    // Rationals data area starts at strOffset
    quint32 rationalOffset = strOffset;
    const QByteArray dateBytes = dateTime.toUtf8() + '\0';
    rationalOffset += dateBytes.size();

    // Tag 0x829A: ExposureTime (RATIONAL, 8 bytes)
    ds << quint16(0x829A) << quint16(5) << quint32(1) << quint32(rationalOffset);
    rationalOffset += 8;

    // Tag 0x829D: FNumber (RATIONAL, 8 bytes)
    ds << quint16(0x829D) << quint16(5) << quint32(1) << quint32(rationalOffset);
    rationalOffset += 8;

    // Tag 0x920A: FocalLength (RATIONAL, 8 bytes)
    ds << quint16(0x920A) << quint16(5) << quint32(1) << quint32(rationalOffset);
    rationalOffset += 8;

    // Tag 0x9003: DateTimeOriginal (ASCII)
    ds << quint16(0x9003) << quint16(2) << quint32(dateBytes.size()) << quint32(strOffset);

    ds << quint32(0); // Next SubIFD = 0

    // Write String data
    ds.writeRawData(makeBytes.constData(), makeBytes.size());
    ds.writeRawData(modelBytes.constData(), modelBytes.size());
    ds.writeRawData(dateBytes.constData(), dateBytes.size());

    // Write Rational data
    // ExposureTime: e.g. 1 / (1/exposureTime)
    quint32 expNum = 1;
    quint32 expDen = exposureTime > 0 ? static_cast<quint32>(std::round(1.0 / exposureTime)) : 100;
    ds << expNum << expDen;

    // FNumber: e.g. (fNumber * 10) / 10
    quint32 fNum = static_cast<quint32>(std::round(fNumber * 10.0));
    quint32 fDen = 10;
    ds << fNum << fDen;

    // FocalLength: e.g. (focalLength * 10) / 10
    quint32 flNum = static_cast<quint32>(std::round(focalLength * 10.0));
    quint32 flDen = 10;
    ds << flNum << flDen;

    // Build JPEG stream
    QByteArray jpeg;
    jpeg.append("\xFF\xD8", 2); // SOI
    jpeg.append("\xFF\xE1", 2); // APP1
    const quint16 app1Len = static_cast<quint16>(2 + 6 + tiff.size());
    jpeg.append(static_cast<char>((app1Len >> 8) & 0xFF));
    jpeg.append(static_cast<char>(app1Len & 0xFF));
    jpeg.append("Exif\0\0", 6);
    jpeg.append(tiff);
    jpeg.append("\xFF\xD9", 2); // EOI

    return jpeg;
}

QByteArray MetadataTests::createJpegWithGps(double lat, double lon, double alt) {
    QByteArray tiff;
    QDataStream ds(&tiff, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);

    // TIFF Header
    ds << quint8('I') << quint8('I') << quint16(42) << quint32(8);

    // IFD0 with 1 entry: GPSInfo pointer (0x8825)
    ds << quint16(1);
    const quint32 gpsIfdOffset = 26; // 8 + 2 + 12 + 4
    ds << quint16(0x8825) << quint16(4) << quint32(1) << quint32(gpsIfdOffset);
    ds << quint32(0);

    // GPS IFD at offset 26
    ds << quint16(5); // 5 entries: LatRef, Lat, LonRef, Lon, Alt
    quint32 dataOffset = 26 + 2 + 5 * 12 + 4; // 92

    // Tag 0x0001: GPSLatitudeRef
    const char latRef = lat >= 0.0 ? 'N' : 'S';
    ds << quint16(0x0001) << quint16(2) << quint32(2) << quint32(latRef);

    // Tag 0x0002: GPSLatitude (3 rationals = 24 bytes)
    ds << quint16(0x0002) << quint16(5) << quint32(3) << quint32(dataOffset);
    dataOffset += 24;

    // Tag 0x0003: GPSLongitudeRef
    const char lonRef = lon >= 0.0 ? 'E' : 'W';
    ds << quint16(0x0003) << quint16(2) << quint32(2) << quint32(lonRef);

    // Tag 0x0004: GPSLongitude (3 rationals = 24 bytes)
    ds << quint16(0x0004) << quint16(5) << quint32(3) << quint32(dataOffset);
    dataOffset += 24;

    // Tag 0x0006: GPSAltitude (1 rational = 8 bytes)
    ds << quint16(0x0006) << quint16(5) << quint32(1) << quint32(dataOffset);

    ds << quint32(0); // End of GPS IFD

    // Data values:
    double absLat = std::abs(lat);
    quint32 latDeg = static_cast<quint32>(absLat);
    double latRemMin = (absLat - latDeg) * 60.0;
    quint32 latMin = static_cast<quint32>(latRemMin);
    quint32 latSec = static_cast<quint32>(std::round((latRemMin - latMin) * 60.0 * 10.0));
    ds << latDeg << quint32(1) << latMin << quint32(1) << latSec << quint32(10);

    double absLon = std::abs(lon);
    quint32 lonDeg = static_cast<quint32>(absLon);
    double lonRemMin = (absLon - lonDeg) * 60.0;
    quint32 lonMin = static_cast<quint32>(lonRemMin);
    quint32 lonSec = static_cast<quint32>(std::round((lonRemMin - lonMin) * 60.0 * 10.0));
    ds << lonDeg << quint32(1) << lonMin << quint32(1) << lonSec << quint32(10);

    ds << static_cast<quint32>(std::round(alt * 10.0)) << quint32(10);

    // Wrap in JPEG APP1
    QByteArray jpeg;
    jpeg.append("\xFF\xD8\xFF\xE1", 4);
    const quint16 len = static_cast<quint16>(2 + 6 + tiff.size());
    jpeg.append(static_cast<char>((len >> 8) & 0xFF));
    jpeg.append(static_cast<char>(len & 0xFF));
    jpeg.append("Exif\0\0", 6);
    jpeg.append(tiff);
    jpeg.append("\xFF\xD9", 2);

    return jpeg;
}

QByteArray MetadataTests::createJpegWithIptc(const QString& title, const QString& author, const QString& copyright) {
    QByteArray iptc;
    // Title (Dataset 2:05)
    const QByteArray titleBytes = title.toUtf8();
    iptc.append(char(0x1C)); iptc.append(char(2)); iptc.append(char(5));
    iptc.append(char((titleBytes.size() >> 8) & 0xFF)); iptc.append(char(titleBytes.size() & 0xFF));
    iptc.append(titleBytes);

    // Author (Dataset 2:80)
    const QByteArray authorBytes = author.toUtf8();
    iptc.append(char(0x1C)); iptc.append(char(2)); iptc.append(char(80));
    iptc.append(char((authorBytes.size() >> 8) & 0xFF)); iptc.append(char(authorBytes.size() & 0xFF));
    iptc.append(authorBytes);

    // Copyright (Dataset 2:116)
    const QByteArray copyBytes = copyright.toUtf8();
    iptc.append(char(0x1C)); iptc.append(char(2)); iptc.append(char(116));
    iptc.append(char((copyBytes.size() >> 8) & 0xFF)); iptc.append(char(copyBytes.size() & 0xFF));
    iptc.append(copyBytes);

    // Wrap in Photoshop 3.0 APP13
    QByteArray app13;
    app13.append("Photoshop 3.0\0", 14);
    app13.append("8BIM", 4);
    app13.append(char(0x04)); app13.append(char(0x04)); // IPTC-NAA
    app13.append(char(0)); app13.append(char(0)); // Name string (empty)
    app13.append(char((iptc.size() >> 24) & 0xFF));
    app13.append(char((iptc.size() >> 16) & 0xFF));
    app13.append(char((iptc.size() >> 8) & 0xFF));
    app13.append(char(iptc.size() & 0xFF));
    app13.append(iptc);

    QByteArray jpeg;
    jpeg.append("\xFF\xD8\xFF\xED", 4);
    const quint16 len = static_cast<quint16>(2 + app13.size());
    jpeg.append(static_cast<char>((len >> 8) & 0xFF));
    jpeg.append(static_cast<char>(len & 0xFF));
    jpeg.append(app13);
    jpeg.append("\xFF\xD9", 2);

    return jpeg;
}

void MetadataTests::testBasicModelOperations() {
    MetadataModel model;
    QCOMPARE(model.count(), 0);
    QCOMPARE(model.loading(), false);
    QCOMPARE(model.hasMetadata(), false);

    glancelot::MetadataRecord record;
    record.valid = true;
    record.fileName = QStringLiteral("test.jpg");
    record.cameraMake = QStringLiteral("Nikon");
    record.cameraModel = QStringLiteral("Z8");
    record.displayWidth = 8256;
    record.displayHeight = 5504;
    record.items.append(glancelot::MetadataItem{
        QStringLiteral("Exif.Image.Make"),
        QStringLiteral("Make"),
        QStringLiteral("Nikon"),
        QStringLiteral("Nikon"),
        QStringLiteral("Camera")
    });

    model.setRecord(record);
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.hasMetadata(), true);
    QCOMPARE(model.cameraSummary(), QStringLiteral("Nikon Z8"));

    model.clear();
    QCOMPARE(model.count(), 0);
    QCOMPARE(model.hasMetadata(), false);
    // No make or model: an empty summary (the HUD hides it) rather than an English placeholder.
    QVERIFY(model.cameraSummary().isEmpty());
    QVERIFY(!model.copySummary().contains(QStringLiteral("Camera")));
}

void MetadataTests::testSearchAndCategoryFilter() {
    MetadataModel model;
    glancelot::MetadataRecord record;
    record.valid = true;
    record.items.append(glancelot::MetadataItem{
        QStringLiteral("Make"), QStringLiteral("Camera Make"), QStringLiteral("Sony"), QStringLiteral("Sony"), QStringLiteral("Camera")
    });
    record.items.append(glancelot::MetadataItem{
        QStringLiteral("FocalLength"), QStringLiteral("Focal Length"), QStringLiteral("50mm"), QStringLiteral("50/1"), QStringLiteral("Camera")
    });
    record.items.append(glancelot::MetadataItem{
        QStringLiteral("GPSLatitude"), QStringLiteral("Latitude"), QStringLiteral("37.77"), QStringLiteral("37.77"), QStringLiteral("GPS")
    });

    model.setRecord(record);
    QCOMPARE(model.count(), 3);

    model.setCategoryFilter(QStringLiteral("GPS"));
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.data(model.index(0, 0), MetadataModel::KeyRole).toString(), QStringLiteral("GPSLatitude"));

    model.setCategoryFilter(QStringLiteral("All"));
    QCOMPARE(model.count(), 3);

    model.setSearchFilter(QStringLiteral("50mm"));
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.data(model.index(0, 0), MetadataModel::KeyRole).toString(), QStringLiteral("FocalLength"));
}

void MetadataTests::testParserWithSampleImage() {
    const QString imgPath = tempDir_->filePath("sample.png");
    QImage testImg(100, 80, QImage::Format_RGB32);
    testImg.fill(Qt::blue);
    QVERIFY(testImg.save(imgPath, "PNG"));

    const auto record = glancelot::MetadataParser::parse(imgPath, 1);
    QVERIFY(record.valid);
    QCOMPARE(record.storedWidth, 100);
    QCOMPARE(record.storedHeight, 80);
    QCOMPARE(record.displayWidth, 100);
    QCOMPARE(record.displayHeight, 80);
    QCOMPARE(record.fileFormat, QStringLiteral("PNG"));
}

void MetadataTests::testValidJpegExif() {
    const QByteArray jpeg = createJpegWithExif(
        QStringLiteral("Sony"), QStringLiteral("ILCE-7RM5"),
        400, 0.004 /* 1/250s */, 2.8, 50.0,
        QStringLiteral("2026:10:18 15:30:00"), 1);

    const QString path = tempDir_->filePath("sony_a7r5.jpg");
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(jpeg);
    f.close();

    const auto record = glancelot::MetadataParser::parse(path, 10);
    QVERIFY(record.valid);
    QCOMPARE(record.cameraMake, QStringLiteral("Sony"));
    QCOMPARE(record.cameraModel, QStringLiteral("ILCE-7RM5"));
    QCOMPARE(record.isoRating, QStringLiteral("400"));
    QCOMPARE(record.exposureTime, QStringLiteral("1/250s"));
    QCOMPARE(record.fNumber, QStringLiteral("f/2.8"));
    QCOMPARE(record.focalLength, QStringLiteral("50.0 mm"));
    QCOMPARE(record.dateTimeOriginal, QStringLiteral("2026:10:18 15:30:00"));
    QCOMPARE(record.orientationCode, 1);
}

void MetadataTests::testGpsMetadataAndFormatting() {
    const QByteArray jpeg = createJpegWithGps(37.774929, -122.419416, 15.5);
    const QString path = tempDir_->filePath("gps_photo.jpg");
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(jpeg);
    f.close();

    const auto record = glancelot::MetadataParser::parse(path, 11);
    QVERIFY(record.valid);
    QVERIFY(record.hasGps);
    QVERIFY(std::abs(record.latitude - 37.7749) < 0.01);
    QVERIFY(std::abs(record.longitude - (-122.4194)) < 0.01);
    QVERIFY(record.gpsLatitudeStr.contains("N"));
    QVERIFY(record.gpsLongitudeStr.contains("W"));
    QCOMPARE(record.gpsAltitudeStr, QStringLiteral("15.5 m"));
}

void MetadataTests::testIptcMetadataExtraction() {
    const QByteArray jpeg = createJpegWithIptc(
        QStringLiteral("Golden Gate at Sunset"),
        QStringLiteral("Ansel Adams"),
        QStringLiteral("Copyright 2026 All Rights Reserved"));

    const QString path = tempDir_->filePath("iptc_photo.jpg");
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(jpeg);
    f.close();

    const auto record = glancelot::MetadataParser::parse(path, 12);
    QVERIFY(record.valid);
    QCOMPARE(record.iptcTitle, QStringLiteral("Golden Gate at Sunset"));
    QCOMPARE(record.iptcCreator, QStringLiteral("Ansel Adams"));
    QCOMPARE(record.iptcCopyright, QStringLiteral("Copyright 2026 All Rights Reserved"));
}

void MetadataTests::testMalformedHeaderResilience() {
    // 1. Corrupted JPEG with truncated APP1
    QByteArray corrupted;
    corrupted.append("\xFF\xD8\xFF\xE1\x00\x10", 6);
    corrupted.append("Exif\0\0II\x2a\x00\xFF\xFF", 12);
    const QString path1 = tempDir_->filePath("corrupt1.jpg");
    QFile f1(path1);
    QVERIFY(f1.open(QIODevice::WriteOnly));
    f1.write(corrupted);
    f1.close();

    // Must not crash or throw
    const auto record1 = glancelot::MetadataParser::parse(path1, 13);
    QVERIFY(record1.valid);

    // 2. Pure garbage file
    QByteArray garbage(1024, '\xDE');
    const QString path2 = tempDir_->filePath("garbage.dat");
    QFile f2(path2);
    QVERIFY(f2.open(QIODevice::WriteOnly));
    f2.write(garbage);
    f2.close();

    const auto record2 = glancelot::MetadataParser::parse(path2, 14);
    QVERIFY(record2.valid);
}

void MetadataTests::testCircularIfdLoopPrevention() {
    // Construct TIFF header with an IFD pointing back to offset 8 (itself)
    QByteArray tiff;
    QDataStream ds(&tiff, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);

    ds << quint8('I') << quint8('I') << quint16(42) << quint32(8);
    // IFD0 at offset 8 with 1 entry pointing to SubIFD at offset 8!
    ds << quint16(1);
    ds << quint16(0x8769) << quint16(4) << quint32(1) << quint32(8); // Loop back!
    ds << quint32(8); // Next IFD points back to 8!

    QByteArray jpeg;
    jpeg.append("\xFF\xD8\xFF\xE1", 4);
    const quint16 len = static_cast<quint16>(2 + 6 + tiff.size());
    jpeg.append(static_cast<char>((len >> 8) & 0xFF));
    jpeg.append(static_cast<char>(len & 0xFF));
    jpeg.append("Exif\0\0", 6);
    jpeg.append(tiff);
    jpeg.append("\xFF\xD9", 2);

    const QString path = tempDir_->filePath("loop.jpg");
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(jpeg);
    f.close();

    // Must safely detect loop and return without hanging or blowing the stack
    const auto record = glancelot::MetadataParser::parse(path, 15);
    QVERIFY(record.valid);
}

void MetadataTests::testOrientationMapping() {
    // Orientation 6: Rotated 90° CW
    const QByteArray jpeg = createJpegWithExif(
        QStringLiteral("Apple"), QStringLiteral("iPhone 15"),
        50, 0.01, 1.8, 24.0, QStringLiteral("2026:10:19 12:00:00"), 6);

    const QString path = tempDir_->filePath("orient6.jpg");
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(jpeg);
    f.close();

    const auto record = glancelot::MetadataParser::parse(path, 16);
    QVERIFY(record.valid);
    QCOMPARE(record.orientationCode, 6);
    QVERIFY(record.orientationDescription.contains("90") && record.orientationDescription.contains("CW"));
}

void MetadataTests::testClipboardHelpers() {
    MetadataModel model;
    glancelot::MetadataRecord record;
    record.valid = true;
    record.fileName = QStringLiteral("IMG_0042.JPG");
    record.cameraMake = QStringLiteral("Canon");
    record.cameraModel = QStringLiteral("EOS R5");
    record.lensModel = QStringLiteral("RF 24-70mm F2.8L IS USM");
    record.exposureTime = QStringLiteral("1/500s");
    record.fNumber = QStringLiteral("f/2.8");
    record.isoRating = QStringLiteral("100");
    record.focalLength = QStringLiteral("70.0 mm");
    record.displayWidth = 8192;
    record.displayHeight = 5464;
    record.hasGps = true;
    record.latitude = 37.7749;
    record.longitude = -122.4194;
    record.gpsLatitudeStr = QStringLiteral("37° 46' 29.6\" N");
    record.gpsLongitudeStr = QStringLiteral("122° 25' 9.8\" W");
    record.items.append(glancelot::MetadataItem{
        QStringLiteral("Exif.Photo.FNumber"), QStringLiteral("Aperture"), QStringLiteral("f/2.8"), QStringLiteral("2.8"), QStringLiteral("Camera")
    });

    model.setRecord(record);

    const QString summary = model.copySummary();
    QVERIFY(summary.contains("IMG_0042.JPG"));
    QVERIFY(summary.contains("Canon EOS R5"));
    QVERIFY(summary.contains("1/500s"));
    QVERIFY(summary.contains("37° 46' 29.6\" N"));

    const QString gps = model.copyGps();
    QVERIFY(gps.contains("37° 46' 29.6\" N"));

    const QString tag = model.copyTag(QStringLiteral("Exif.Photo.FNumber"));
    QCOMPARE(tag, QStringLiteral("f/2.8"));
}

void MetadataTests::testGenerationValidation() {
    MetadataModel model;
    QCOMPARE(model.loading(), false);

    model.setLoading(true);
    QCOMPARE(model.loading(), true);

    glancelot::MetadataRecord rec1;
    rec1.generation = 1;
    rec1.cameraModel = QStringLiteral("Older Model");
    model.setRecord(rec1);
    QCOMPARE(model.loading(), false);
    QCOMPARE(model.cameraSummary(), QStringLiteral("Older Model"));

    glancelot::MetadataRecord rec2;
    rec2.generation = 2;
    rec2.cameraModel = QStringLiteral("Newer Model");
    model.setRecord(rec2);
    QCOMPARE(model.cameraSummary(), QStringLiteral("Newer Model"));
}

// XMP-NESTED-TEXT: the forms in which programs write a title, creators, keywords, rights and a description.
static QByteArray jpegSegment(char marker, const QByteArray& data) {
    const qsizetype size = data.size() + 2;
    return QByteArray("\xFF", 1) + marker + char(size >> 8) + char(size & 0xFF) + data;
}
static QByteArray xmpSegment(const QByteArray& xmp) { return jpegSegment('\xE1', QByteArray("http://ns.adobe.com/xap/1.0/\0", 29) + xmp); }
static QByteArray iptcSegment(std::initializer_list<std::pair<int, QByteArray>> values) {
    QByteArray data("Photoshop 3.0\0", 14);
    for (const auto& [dataset, value] : values) data += QByteArray("\x1C\x02", 2) + char(dataset) + char(value.size() >> 8) + char(value.size() & 0xFF) + value;
    return jpegSegment('\xED', data);
}
static QByteArray jpegWith(const QByteArray& segments) { return QByteArray("\xFF\xD8", 2) + segments + QByteArray("\xFF\xD9", 2); }
static glancelot::MetadataRecord readSegments(const QByteArray& segments) {
    glancelot::MetadataRecord record;
    glancelot::detail::parseMetadataHeader(jpegWith(segments), record);
    return record;
}
// Every row, so an extra or empty one shows up: "Title=A | Keywords=b, c".
static QString rowsOf(const glancelot::MetadataRecord& record) {
    QStringList rows;
    for (const auto& item : record.items) rows << item.label + QLatin1Char('=') + item.value;
    return rows.join(QStringLiteral(" | "));
}
static QByteArray packet(const QByteArray& descriptions) {
    return "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n<x:xmpmeta xmlns:x=\"adobe:ns:meta/\" x:xmptk=\"XMP Core\">\n"
           " <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n" + descriptions + " </rdf:RDF>\n</x:xmpmeta>\n<?xpacket end=\"w\"?>";
}
static const QByteArray kDescription = "<rdf:Description rdf:about=\"\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\""
                                       " xmlns:xmpMM=\"http://ns.adobe.com/xap/1.0/mm/\" xmlns:stRef=\"http://ns.adobe.com/xap/1.0/sType/ResourceRef#\"";
static QByteArray properties(const QByteArray& inner) { return packet(kDescription + ">\n" + inner + "\n</rdf:Description>\n"); }
static QByteArray alt(const QByteArray& text) { return "<rdf:Alt><rdf:li xml:lang=\"x-default\">" + text + "</rdf:li></rdf:Alt>"; }

void MetadataTests::xmpFromPrograms_data() {
    QTest::addColumn<QByteArray>("xmp");
    QTest::addColumn<QString>("order");
    const QByteArray title = "   <dc:title>\n    <rdf:Alt>\n     <rdf:li xml:lang=\"x-default\">Harbour at dawn</rdf:li>\n    </rdf:Alt>\n   </dc:title>\n";
    const QByteArray creator = "   <dc:creator>\n    <rdf:Seq>\n     <rdf:li>Ana Example</rdf:li>\n     <rdf:li>Ben Example</rdf:li>\n    </rdf:Seq>\n   </dc:creator>\n";
    const QByteArray subject = "   <dc:subject>\n    <rdf:Bag>\n     <rdf:li>harbour</rdf:li>\n     <rdf:li>dawn</rdf:li>\n     <rdf:li>boats</rdf:li>\n    </rdf:Bag>\n   </dc:subject>\n";
    const QByteArray rights = "   <dc:rights>\n    <rdf:Alt>\n     <rdf:li xml:lang=\"x-default\">\xC2\xA9 2026 Example</rdf:li>\n    </rdf:Alt>\n   </dc:rights>\n";
    const QByteArray description = "   <dc:description>\n    <rdf:Alt>\n     <rdf:li xml:lang=\"x-default\">Boats &amp; gulls</rdf:li>\n    </rdf:Alt>\n   </dc:description>\n";
    const QByteArray history = "   <xmpMM:History>\n    <rdf:Seq>\n     <rdf:li rdf:parseType=\"Resource\"><stEvt:action>saved</stEvt:action></rdf:li>\n"
                               "     <rdf:li stEvt:action=\"derived\"/>\n    </rdf:Seq>\n   </xmpMM:History>\n   <xmpMM:DerivedFrom stRef:instanceID=\"xmp.iid:1\"/>\n";
    const QByteArray event = " xmlns:stEvt=\"http://ns.adobe.com/xap/1.0/sType/ResourceEvent#\"";

    QTest::newRow("Lightroom and Camera Raw") << packet("  " + kDescription + event + "\n    xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\"\n   xmp:Rating=\"3\"\n   crs:Exposure2012=\"+0.35\">\n"
        + history + title + creator + rights + description + subject
        + "   <crs:ToneCurvePV2012><rdf:Seq><rdf:li>0, 0</rdf:li></rdf:Seq></crs:ToneCurvePV2012>\n  </rdf:Description>\n") << "TCRDK";
    QTest::newRow("Photoshop") << packet("  " + kDescription + event + "\n   dc:format=\"image/jpeg\">\n" + creator + title + description + subject + rights + history + "  </rdf:Description>\n") << "CTDKR";
    // One description for each schema, and single quotes.
    const auto own = [](const QByteArray& inner) { return "  " + kDescription + ">\n" + inner + "  </rdf:Description>\n"; };
    QTest::newRow("ExifTool") << packet(own(creator + description + rights) + own("   <xmp:Rating>3</xmp:Rating>\n") + own(subject + title)).replace("\"", "'").replace("begin='\xEF\xBB\xBF'", "begin=\"\xEF\xBB\xBF\"") << "CDRKT";
    // The container declares its namespace again.
    QByteArray windows = own(title) + own(creator) + own(subject) + own(rights) + own(description);
    for (const char* kind : {"Alt", "Seq", "Bag"})
        windows.replace("<rdf:" + QByteArray(kind) + ">", "<rdf:" + QByteArray(kind) + " xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">");
    QTest::newRow("Windows") << packet(windows) << "TCKRD";
    QByteArray otherPrefix = packet(own(title + creator + subject + rights + description));
    otherPrefix.replace("xmlns:dc=", "xmlns:d=").replace("<dc:", "<d:").replace("</dc:", "</d:");
    QTest::newRow("another prefix") << otherPrefix << "TCKRD";
}

void MetadataTests::xmpFromPrograms() {
    QFETCH(QByteArray, xmp);
    QFETCH(QString, order);
    const auto record = readSegments(xmpSegment(xmp));
    QStringList expected;
    for (const QChar c : order) {
        switch (c.unicode()) {
        case 'T': expected << QStringLiteral("Title=Harbour at dawn"); break;
        case 'C': expected << QStringLiteral("Creator=Ana Example, Ben Example"); break;
        case 'K': expected << QStringLiteral("Keywords=harbour, dawn, boats"); break;
        case 'R': expected << QString::fromUtf8("Copyright=\xC2\xA9 2026 Example"); break;
        case 'D': expected << QStringLiteral("Description=Boats & gulls"); break;
        }
    }
    QCOMPARE(rowsOf(record), expected.join(QStringLiteral(" | ")));
    QCOMPARE(record.iptcTitle, QStringLiteral("Harbour at dawn"));
    QCOMPARE(record.iptcCreator, QStringLiteral("Ana Example, Ben Example"));
    QCOMPARE(record.iptcKeywords, (QStringList{QStringLiteral("harbour"), QStringLiteral("dawn"), QStringLiteral("boats")}));
    QCOMPARE(record.iptcCopyright, QString::fromUtf8("\xC2\xA9 2026 Example"));
    QCOMPARE(record.iptcDescription, QStringLiteral("Boats & gulls"));
}

void MetadataTests::xmpForms_data() {
    QTest::addColumn<QByteArray>("xmp");
    QTest::addColumn<QString>("rows");
    const QByteArray title = "<dc:title>" + alt("Kept") + "</dc:title>";
    const QByteArray rights = "<dc:rights>" + alt("Mine") + "</dc:rights>";

    QTest::newRow("plain text") << properties("<dc:title>A</dc:title><dc:creator>B</dc:creator><dc:subject>C</dc:subject><dc:rights>D</dc:rights><dc:description>E</dc:description>")
                                << "Title=A | Creator=B | Keywords=C | Copyright=D | Description=E";
    QTest::newRow("attributes") << packet(kDescription + " dc:title=\"A\" dc:creator=\"B\" dc:subject=\"C\" dc:rights=\"D\" dc:description=\" E \"/>")
                                << "Title=A | Creator=B | Keywords=C | Copyright=D | Description=E";
    QTest::newRow("attributes and lists") << packet(kDescription + " dc:creator=\"B\" dc:rights=\"\" xmp:Label=\"Red\">" + title + rights + "</rdf:Description>")
                                          << "Creator=B | Title=Kept | Copyright=Mine";
    QTest::newRow("markup stays text") << properties("<dc:title>" + alt("&lt;b&gt;A&lt;/b&gt; <![CDATA[<i>]]>") + "</dc:title>") << "Title=<b>A</b> <i>";

    QTest::newRow("empty values") << properties("<dc:title/><dc:creator></dc:creator><dc:subject><rdf:Bag/></dc:subject><dc:description>" + alt(" \n ") + "</dc:description>" + rights)
                                  << "Copyright=Mine";
    QTest::newRow("empty attributes") << packet(kDescription + " dc:title=\"\" dc:subject=\" \"/>") << "";
    QTest::newRow("empty entries") << properties("<dc:subject><rdf:Bag><rdf:li/><rdf:li>a</rdf:li><rdf:li> </rdf:li><rdf:li>b</rdf:li></rdf:Bag></dc:subject>") << "Keywords=a, b";
    QTest::newRow("empty, then a value") << properties("<dc:title/>" + title) << "Title=Kept";
    QTest::newRow("a second value") << properties(title + "<dc:title>" + alt("Later") + "</dc:title>" + rights) << "Title=Kept | Copyright=Mine";

    QTest::newRow("unknown structure first") << properties("<xmp:Thumbnails><rdf:Alt><rdf:li rdf:parseType=\"Resource\"><xmp:a><xmp:b><xmp:c>1</xmp:c></xmp:b></xmp:a></rdf:li></rdf:Alt></xmp:Thumbnails>" + title)
                                             << "Title=Kept";
    QTest::newRow("another image's title first") << properties("<xmpMM:Pantry><rdf:Bag><rdf:li><rdf:Description><dc:title>" + alt("Other") + "</dc:title></rdf:Description></rdf:li></rdf:Bag></xmpMM:Pantry>" + title)
                                                 << "Title=Kept";
    QTest::newRow("another schema's title first") << properties("<xmp:title>Other</xmp:title>" + title) << "Title=Kept";
    QTest::newRow("unknown child of a property") << properties("<dc:title><xmp:a>x<xmp:b/></xmp:a>" + alt("Kept") + "</dc:title>" + rights) << "Title=Kept | Copyright=Mine";
    QTest::newRow("only unknown children") << properties("<dc:title><xmp:a>x</xmp:a></dc:title>" + rights) << "Copyright=Mine";
    QTest::newRow("unknown child of a list") << properties("<dc:subject><rdf:Bag><xmp:a>x</xmp:a><rdf:li>a</rdf:li></rdf:Bag></dc:subject>" + rights) << "Keywords=a | Copyright=Mine";
    QTest::newRow("structure as an entry") << properties("<dc:creator><rdf:Seq><rdf:li rdf:parseType=\"Resource\"><xmp:a>x</xmp:a></rdf:li><rdf:li>B</rdf:li></rdf:Seq></dc:creator>" + rights)
                                           << "Creator=B | Copyright=Mine";

    // A packet that ends early keeps what was complete.
    const auto cut = [&](const QByteArray& inner) { return "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">" + kDescription + ">" + inner; };
    QTest::newRow("cut after a property") << cut(title + "<dc:cre") << "Title=Kept";
    QTest::newRow("cut in a list") << cut(title + "<dc:subject><rdf:Bag><rdf:li>a</rdf:li><rdf:li>b</rdf:li><rdf:li>hal") << "Title=Kept | Keywords=a, b";
    QTest::newRow("cut in a title") << cut(rights + "<dc:title><rdf:Alt><rdf:li xml:lang=\"x-default\">Hal") << "Copyright=Mine";
    QTest::newRow("cut in plain text") << cut(rights + "<dc:title>Hal") << "Copyright=Mine";
    QTest::newRow("cut in an entry's end tag") << cut(rights + "<dc:subject><rdf:Bag><rdf:li>a</rdf:li><rdf:li>hal</rdf") << "Copyright=Mine | Keywords=a";
    QTest::newRow("cut in a property's end tag") << cut(rights + "<dc:title>Hal</dc") << "Copyright=Mine";
}

void MetadataTests::xmpForms() {
    QFETCH(QByteArray, xmp);
    QFETCH(QString, rows);
    QCOMPARE(rowsOf(readSegments(xmpSegment(xmp))), rows);
}

void MetadataTests::xmpLanguage_data() {
    QTest::addColumn<QString>("uiLanguage");
    QTest::addColumn<QStringList>("languages"); // each entry's text is its language
    QTest::addColumn<QString>("shown");
    const QString none = QStringLiteral("x-default");
    QTest::newRow("exact") << "de_AT" << QStringList{none, "de-DE", "de-AT", "fr-FR"} << "de-AT";
    QTest::newRow("exact, other case") << "de_AT" << QStringList{none, "de-de", "DE-at"} << "DE-at";
    QTest::newRow("the language without a region") << "de_AT" << QStringList{none, "de-DE", "de"} << "de";
    QTest::newRow("another region") << "de_AT" << QStringList{none, "fr-FR", "de-DE"} << "de-DE";
    QTest::newRow("default") << "de_AT" << QStringList{"fr-FR", none, "it-IT"} << none;
    QTest::newRow("a longer code is another language") << "de_AT" << QStringList{"den", none} << none;
    QTest::newRow("no default: the first") << "de_AT" << QStringList{"fr-FR", "it-IT"} << "fr-FR";
    QTest::newRow("no language: the first") << "de_AT" << QStringList{"", "it-IT"} << "";
}

void MetadataTests::xmpLanguage() {
    QFETCH(QString, uiLanguage);
    QFETCH(QStringList, languages);
    QFETCH(QString, shown);
    QByteArray entries;
    for (const QString& language : std::as_const(languages))
        entries += "<rdf:li" + (language.isEmpty() ? QByteArray() : " xml:lang=\"" + language.toUtf8() + "\"") + ">[" + language.toUtf8() + "]</rdf:li>";
    // An empty entry in the interface language doesn't hide the others.
    const QByteArray xmp = properties("<dc:title><rdf:Alt><rdf:li xml:lang=\"de-AT\"/>" + entries + "</rdf:Alt></dc:title>");
    const QString expected = QStringLiteral("Title=[%1]").arg(shown);

    const QLocale before;
    const bool wasSet = qEnvironmentVariableIsSet("GLANCELOT_LANGUAGE");
    const QByteArray requested = qgetenv("GLANCELOT_LANGUAGE");
    const auto restore = qScopeGuard([&] {
        QLocale::setDefault(before);
        if (wasSet) qputenv("GLANCELOT_LANGUAGE", requested);
        else qunsetenv("GLANCELOT_LANGUAGE");
    });
    qunsetenv("GLANCELOT_LANGUAGE");
    QLocale::setDefault(QLocale(uiLanguage));
    QCOMPARE(rowsOf(readSegments(xmpSegment(xmp))), expected);
    // The variable that picks the translation comes before the system's language.
    QLocale::setDefault(QLocale(QStringLiteral("it_IT")));
    qputenv("GLANCELOT_LANGUAGE", uiLanguage.toUtf8());
    QCOMPARE(rowsOf(readSegments(xmpSegment(xmp))), expected);
}

void MetadataTests::xmpPrecedence() {
    const QByteArray xmp = xmpSegment(properties("<dc:title>" + alt("X title") + "</dc:title><dc:subject><rdf:Bag><rdf:li>x1</rdf:li><rdf:li>x2</rdf:li></rdf:Bag></dc:subject>"));
    const QByteArray iptc = iptcSegment({{5, "I title"}, {25, "i1"}, {25, "i2"}});
    // The first block in the file fills the field; IPTC still adds its rows.
    const auto xmpFirst = readSegments(xmp + iptc);
    QCOMPARE(xmpFirst.iptcTitle, QStringLiteral("X title"));
    QCOMPARE(xmpFirst.iptcKeywords, (QStringList{QStringLiteral("x1"), QStringLiteral("x2")}));
    QCOMPARE(rowsOf(xmpFirst), QStringLiteral("Title=X title | Keywords=x1, x2 | Title=I title | Keyword=i1 | Keyword=i2"));
    const auto iptcFirst = readSegments(iptc + xmp);
    QCOMPARE(iptcFirst.iptcTitle, QStringLiteral("I title"));
    QCOMPARE(iptcFirst.iptcKeywords, (QStringList{QStringLiteral("i1"), QStringLiteral("i2")}));
    QCOMPARE(rowsOf(iptcFirst), QStringLiteral("Title=I title | Keyword=i1 | Keyword=i2"));

    // EXIF artist, inline: a main directory with one entry.
    const QByteArray exif = jpegSegment('\xE1', QByteArray("Exif\0\0II\x2A\0\x08\0\0\0\x01\0\x3B\x01\x02\0\x04\0\0\0Eve\0\0\0\0\0", 32));
    const QByteArray creators = xmpSegment(properties("<dc:creator><rdf:Seq><rdf:li>A</rdf:li><rdf:li>B</rdf:li></rdf:Seq></dc:creator>"));
    QCOMPARE(rowsOf(readSegments(exif + creators)), QStringLiteral("Artist=Eve"));
    const auto creatorsFirst = readSegments(creators + exif);
    QCOMPARE(creatorsFirst.iptcCreator, QStringLiteral("A, B"));
    QCOMPARE(rowsOf(creatorsFirst), QStringLiteral("Creator=A, B | Artist=Eve"));
}

void MetadataTests::xmpRowsInTheModel() {
    const QString path = tempDir_->filePath("xmp_photo.jpg");
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(jpegWith(xmpSegment(properties("<dc:title>" + alt("Kept") + "</dc:title><dc:subject><rdf:Bag><rdf:li>a</rdf:li><rdf:li>b</rdf:li></rdf:Bag></dc:subject>"))));
    f.close();
    MetadataModel model;
    model.setRecord(glancelot::MetadataParser::parse(path, 20));
    model.setCategoryFilter(QStringLiteral("IPTC"));
    QCOMPARE(model.count(), 2);
    QCOMPARE(model.get(0).value("value").toString(), QStringLiteral("Kept"));
    QCOMPARE(model.copyTag(QStringLiteral("XMP.dc.subject")), QStringLiteral("a, b"));
}

QTEST_MAIN(MetadataTests)
#include "metadata_tests.moc"
