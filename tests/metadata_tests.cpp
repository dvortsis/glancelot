#include <QTest>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QImage>
#include <QFile>
#include <QBuffer>
#include "glancelot/metadata_model.hpp"
#include "glancelot/metadata_parser.hpp"
#include "metadata_payload.hpp"
#include "../src/worker/picture_reader.hpp"
#include <QLocale>
#include <QScopeGuard>
#include <QSemaphore>
#include <memory>
#include <thread>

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
    void rawFiles_data();
    void rawFiles();
    void rawSizeFromLinkedDirectories_data();
    void rawSizeFromLinkedDirectories();
    void formatsByContent_data();
    void formatsByContent();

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

// What the decoder process says about a file.
static glancelot::detail::PictureFacts factsOfFile(const QString& path) {
    QFile file(path);
    QImageReader reader;
    return file.open(QIODevice::ReadOnly) && glancelot::detail::selectFormat(reader, file) ? glancelot::detail::factsOf(reader) : glancelot::detail::PictureFacts{};
}

void MetadataTests::testParserWithSampleImage() {
    const QString imgPath = tempDir_->filePath("sample.png");
    QImage testImg(100, 80, QImage::Format_RGB32);
    testImg.fill(Qt::blue);
    QVERIFY(testImg.save(imgPath, "PNG"));

    const auto record = glancelot::detail::readMetadata(imgPath, factsOfFile(imgPath), 1);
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
    QCOMPARE(record.exposureTime, QStringLiteral("1/250 s"));
    QCOMPARE(record.fNumber, QStringLiteral("f/2.8"));
    QCOMPARE(record.focalLength, QStringLiteral("50 mm"));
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
    record.exposureTime = QStringLiteral("1/500 s");
    record.fNumber = QStringLiteral("f/2.8");
    record.isoRating = QStringLiteral("100");
    record.focalLength = QStringLiteral("70 mm");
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
    QVERIFY(summary.contains("1/500 s"));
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
    // XMP fills the field, whichever comes first; IPTC still adds its rows. metadata_inspector_tests has the checksum that turns it round.
    const auto xmpFirst = readSegments(xmp + iptc);
    QCOMPARE(xmpFirst.iptcTitle, QStringLiteral("X title"));
    QCOMPARE(xmpFirst.iptcKeywords, (QStringList{QStringLiteral("x1"), QStringLiteral("x2")}));
    QCOMPARE(rowsOf(xmpFirst), QStringLiteral("Title=X title | Keywords=x1, x2 | Title=I title | Keyword=i1 | Keyword=i2"));
    const auto iptcFirst = readSegments(iptc + xmp);
    QCOMPARE(iptcFirst.iptcTitle, QStringLiteral("X title"));
    QCOMPARE(iptcFirst.iptcKeywords, (QStringList{QStringLiteral("x1"), QStringLiteral("x2")}));
    QCOMPARE(rowsOf(iptcFirst), rowsOf(xmpFirst));
    // A blank IPTC keyword is no value, so it doesn't hide the XMP keywords.
    const auto blankFirst = readSegments(iptcSegment({{25, ""}, {25, " "}}) + xmp);
    QCOMPARE(blankFirst.iptcKeywords, (QStringList{QStringLiteral("x1"), QStringLiteral("x2")}));
    QVERIFY2(rowsOf(blankFirst).contains("Keywords=x1, x2"), qPrintable(rowsOf(blankFirst)));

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

// READER-FORMATS: RAW-shaped files, built in the directory layout each camera maker uses. No camera wrote them.
namespace {
struct TiffEntry {
    quint16 tag, type;
    quint32 count, value;
    int directory = -1;  // the value is the offset of this directory
    QByteArray data = {}; // the value is these bytes, or their offset if there are more than four
};
using TiffDirectory = QList<TiffEntry>;

// The directories follow each other; next[i] is the directory chained to directory i, or -1. Values are LONG or SHORT.
QByteArray tiffFile(const QList<TiffDirectory>& directories, const QList<int>& next, const char* order = "II") {
    const bool little = order[0] == 'I';
    QByteArray out, data;
    const auto put = [&](QByteArray& to, quint32 v, int size) {
        for (int i = 0; i < size; ++i) to += char(v >> (little ? i * 8 : (size - 1 - i) * 8));
    };
    QList<quint32> offsets;
    quint32 end = 8;
    for (const auto& d : directories) { offsets << end; end += quint32(2 + d.size() * 12 + 4); }
    out += order;
    put(out, 42, 2);
    put(out, 8, 4);
    for (qsizetype i = 0; i < directories.size(); ++i) {
        put(out, quint32(directories[i].size()), 2);
        for (const TiffEntry& e : directories[i]) {
            put(out, e.tag, 2);
            put(out, e.type, 2);
            put(out, e.count, 4);
            if (e.directory >= 0) put(out, offsets[e.directory], 4);
            else if (!e.data.isEmpty() && e.data.size() <= 4) out += e.data + QByteArray(4 - e.data.size(), '\0');
            else if (!e.data.isEmpty()) { put(out, end + quint32(data.size()), 4); data += e.data + QByteArray(e.data.size() % 2, '\0'); }
            else if (e.type == 3 && e.count == 1) { put(out, e.value, 2); put(out, 0, 2); }
            else put(out, e.value, 4);
        }
        put(out, next[i] < 0 ? 0 : offsets[next[i]], 4);
    }
    return out + data + QByteArray(65536, '\0'); // stands in for the pixels
}
TiffEntry text(quint16 tag, const QByteArray& value) { return {tag, 2, quint32(value.size() + 1), 0, -1, value + '\0'}; }
TiffEntry number(quint16 tag, quint32 value) { return {tag, 4, 1, value}; }
TiffEntry small(quint16 tag, quint16 value) { return {tag, 3, 1, value}; }
TiffEntry directory(quint16 tag, int index) { return {tag, 4, 1, 0, index}; }
QByteArray le32s(std::initializer_list<quint32> values) {
    QByteArray out;
    for (const quint32 v : values) for (int i = 0; i < 4; ++i) out += char(v >> (i * 8));
    return out;
}
// An uncompressed image of 8-bit grey or RGB pixels.
TiffDirectory image(quint32 width, quint32 height, quint16 samples) {
    return {number(0x0100, width), number(0x0101, height), small(0x0102, 8), small(0x0103, 1), small(0x0106, samples == 3 ? 2 : 1),
            number(0x0111, 4096), small(0x0115, samples), number(0x0116, height), number(0x0117, width * height * samples)};
}
} // namespace

void MetadataTests::rawFiles_data() {
    QTest::addColumn<QString>("name");
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("camera");
    QTest::addColumn<QSize>("stored");
    QTest::addColumn<QSize>("display");
    QTest::addColumn<int>("orientation");
    const QSize none(-1, -1);

    // A small RGB image first, then a JPEG preview and the photo below it. The camera was turned.
    const auto nikon = [](const char* order) {
        QByteArray offsets(8, '\0'); // filled in below: the two directories below the first
        TiffDirectory first = TiffDirectory{number(0x00FE, 1)} + image(160, 120, 3) + TiffDirectory{text(0x010F, "NIKON CORPORATION"), text(0x0110, "NIKON Z 8"), small(0x0112, 6)};
        first << TiffEntry{0x014A, 4, 2, 0, -1, offsets} << directory(0x8769, 3);
        const QList<TiffDirectory> all{first, {number(0x00FE, 1), number(0x0201, 4096), number(0x0202, 2048)}, TiffDirectory{number(0x00FE, 0)} + image(8280, 5520, 1), {small(0x8827, 400)}};
        quint32 at = 8;
        QList<quint32> starts;
        for (const auto& d : all) { starts << at; at += quint32(2 + d.size() * 12 + 4); }
        const bool little = order[0] == 'I';
        for (int i = 0; i < 2; ++i) for (int b = 0; b < 4; ++b) offsets[i * 4 + b] = char(starts[1 + i] >> (little ? b * 8 : 24 - b * 8));
        QList<TiffDirectory> filled = all;
        for (TiffEntry& e : filled[0]) if (e.tag == 0x014A) e.data = offsets;
        return tiffFile(filled, {-1, -1, -1, -1}, order);
    };
    QTest::newRow("NEF") << "a.nef" << nikon("II") << "NIKON CORPORATION NIKON Z 8 400" << QSize(8280, 5520) << QSize(5520, 8280) << 6;
    QTest::newRow("NEF, big-endian") << "b.NEF" << nikon("MM") << "NIKON CORPORATION NIKON Z 8 400" << QSize(8280, 5520) << QSize(5520, 8280) << 6;
    // The first directory is the full-size preview, a thumbnail follows, and Exif has the size.
    QTest::newRow("CR2") << "a.cr2" << tiffFile({image(5472, 3648, 3) + TiffDirectory{text(0x010F, "Canon"), text(0x0110, "Canon EOS 6D"), small(0x0112, 1), directory(0x8769, 2)},
                                                 {number(0x0201, 4096), number(0x0202, 2048)}, {small(0x8827, 200), number(0xA002, 5472), number(0xA003, 3648)}}, {1, -1, -1})
                         << "Canon Canon EOS 6D 200" << QSize(5472, 3648) << QSize(5472, 3648) << 1;
    // The recorded image has a border; Exif has the size without it.
    QTest::newRow("ARW") << "a.arw" << tiffFile({TiffDirectory{number(0x00FE, 1)} + image(1616, 1080, 3) + TiffDirectory{text(0x010F, "SONY"), text(0x0110, "ILCE-7M4"), small(0x0112, 8), directory(0x014A, 1), directory(0x8769, 2)},
                                                 TiffDirectory{number(0x00FE, 0)} + image(7040, 4688, 1), {small(0x8827, 100), number(0xA002, 7008), number(0xA003, 4672)}}, {-1, -1, -1})
                         << "SONY ILCE-7M4 100" << QSize(7008, 4672) << QSize(4672, 7008) << 8;
    QTest::newRow("DNG") << "a.dng" << tiffFile({TiffDirectory{number(0x00FE, 1)} + image(256, 171, 3) + TiffDirectory{text(0x010F, "Leica"), text(0x0110, "Q3"), small(0x0112, 1), directory(0x014A, 1)},
                                                 TiffDirectory{number(0x00FE, 0)} + image(9536, 6336, 1) + TiffDirectory{{0xC620, 5, 2, 0, -1, le32s({9520, 1, 6336, 1})}}}, {-1, -1})
                         << "Leica Q3 " << QSize(9520, 6336) << QSize(9520, 6336) << 1;
    QTest::newRow("PEF") << "a.pef" << tiffFile({image(7424, 4960, 1) + TiffDirectory{text(0x010F, "PENTAX"), text(0x0110, "K-1"), small(0x0112, 1)}}, {-1}, "MM")
                         << "PENTAX K-1 " << QSize(7424, 4960) << QSize(7424, 4960) << 1;
    // Only a preview's size is known, so no size is shown.
    QTest::newRow("only a preview") << "p.nef" << tiffFile({TiffDirectory{number(0x00FE, 1)} + image(160, 120, 3) + TiffDirectory{text(0x0110, "Cam")}}, {-1}) << " Cam " << none << none << 1;

    // Not TIFF, or with a signature of their own. Here is nothing but the signature; metadata_inspector_tests and raw_dates_tests have files with details.
    const QByteArray rest(65536, '\0');
    QTest::newRow("ORF") << "a.orf" << QByteArray("IIRO\x08\0\0\0", 8) + rest << "  " << none << none << 1;
    QTest::newRow("RW2") << "a.rw2" << QByteArray("IIU\0\x18\0\0\0", 8) + rest << "  " << none << none << 1;
    QTest::newRow("RAF") << "a.raf" << "FUJIFILMCCD-RAW 0201" + rest << "  " << none << none << 1;
    QTest::newRow("CR3") << "a.cr3" << QByteArray("\0\0\0\x18" "ftypcrx ", 12) + rest << "  " << none << none << 1;
}

void MetadataTests::rawFiles() {
    QFETCH(QString, name);
    QFETCH(QByteArray, bytes);
    QFETCH(QString, camera);
    QFETCH(QSize, stored);
    QFETCH(QSize, display);
    QFETCH(int, orientation);
    const QString path = tempDir_->filePath(name);
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(bytes);
    f.close();
    const auto record = glancelot::MetadataParser::parse(path, 30);
    const auto sizeText = [](int w, int h) { return QStringLiteral("%1x%2").arg(w).arg(h); };
    const QString all = QStringLiteral("%1 | %2 | stored %3 | display %4 | orientation %5");
    QCOMPARE(all.arg(record.fileFormat, record.cameraMake + ' ' + record.cameraModel + ' ' + record.isoRating, sizeText(record.storedWidth, record.storedHeight),
                     sizeText(record.displayWidth, record.displayHeight)).arg(record.orientationCode),
             all.arg(name.section('.', -1).toUpper(), camera, sizeText(stored.width(), stored.height()), sizeText(display.width(), display.height())).arg(orientation));
    const bool row = std::any_of(record.items.cbegin(), record.items.cend(), [](const auto& item) { return item.key == QStringLiteral("Image.Dimensions"); });
    QCOMPARE(row, stored.isValid());
}

void MetadataTests::rawSizeFromLinkedDirectories_data() {
    QTest::addColumn<QList<TiffDirectory>>("directories");
    QTest::addColumn<QList<int>>("next");
    QTest::addColumn<QSize>("size");
    const TiffDirectory photo = TiffDirectory{number(0x00FE, 0)} + image(6000, 4000, 1);
    const TiffDirectory preview = TiffDirectory{number(0x00FE, 1)} + image(160, 120, 1);
    const QSize found(6000, 4000), none(-1, -1);
    // Each directory is read once.
    QTest::newRow("one directory") << QList<TiffDirectory>{photo} << QList<int>{0} << found;
    QTest::newRow("an empty directory last") << QList<TiffDirectory>{photo, {}} << QList<int>{1, 1} << found;
    QTest::newRow("two directories") << QList<TiffDirectory>{preview, photo} << QList<int>{1, 0} << found;
    QTest::newRow("a sub-directory") << QList<TiffDirectory>{preview + TiffDirectory{directory(0x014A, 1)}, photo + TiffDirectory{directory(0x014A, 0)}} << QList<int>{-1, 0} << found;
    // The photo is the last of a chain. The first 32 directories count.
    for (const int count : {31, 32, 33}) {
        QList<TiffDirectory> chain(count - 1, preview);
        chain << photo;
        QList<int> next;
        for (int i = 1; i < count; ++i) next << i;
        next << -1;
        QTest::addRow("%d directories", count) << chain << next << (count <= 32 ? found : none);
    }
    // The height is the last entry. The first 4096 entries count.
    for (const int count : {4095, 4096, 4097})
        QTest::addRow("%d entries", count) << QList<TiffDirectory>{TiffDirectory(count - 2, small(0x0001, 0)) + TiffDirectory{number(0x0100, 6000), number(0x0101, 4000)}} << QList<int>{-1}
                                           << (count <= 4096 ? found : none);
}

void MetadataTests::rawSizeFromLinkedDirectories() {
    QFETCH(QList<TiffDirectory>, directories);
    QFETCH(QList<int>, next);
    QFETCH(QSize, size);
    const QString path = tempDir_->filePath("linked.dng");
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(tiffFile(directories, next));
    f.close();
    // On a thread of its own, with a time limit.
    struct Answer { QSemaphore ready; QSize size; };
    const auto answer = std::make_shared<Answer>();
    std::thread([answer, path] {
        const auto record = glancelot::MetadataParser::parse(path, 32);
        answer->size = QSize(record.storedWidth, record.storedHeight);
        answer->ready.release();
    }).detach();
    QVERIFY2(answer->ready.tryAcquire(1, 10000), "the size was not read in time");
    QCOMPARE(answer->size, size);
}

void MetadataTests::formatsByContent_data() {
    QTest::addColumn<QString>("name");
    QTest::addColumn<QByteArray>("format"); // what the file holds
    QTest::addColumn<QString>("shown");
    QTest::addColumn<QSize>("size");
    QTest::newRow("PNG") << "c1.png" << QByteArray("PNG") << "PNG" << QSize(40, 30);
    QTest::newRow("JPEG named PNG") << "c2.png" << QByteArray("JPG") << "JPEG" << QSize(40, 30);
    QTest::newRow("BMP") << "c3.bmp" << QByteArray("BMP") << "BMP" << QSize(40, 30);
    QTest::newRow("TIFF") << "c4.tif" << QByteArray("TIFF") << "TIFF" << QSize(40, 30);
    QTest::newRow("unlisted format named PNG") << "c5.png" << QByteArray("PPM") << "" << QSize(-1, -1);
    QTest::newRow("PNG named NEF") << "c6.nef" << QByteArray("PNG") << "NEF" << QSize(-1, -1);
    QTest::newRow("JPEG named DNG") << "c7.dng" << QByteArray("JPG") << "DNG" << QSize(-1, -1);
}

void MetadataTests::formatsByContent() {
    QFETCH(QString, name);
    QFETCH(QByteArray, format);
    QFETCH(QString, shown);
    QFETCH(QSize, size);
    const QString path = tempDir_->filePath(name);
    QImage picture(40, 30, QImage::Format_RGB32);
    picture.fill(Qt::darkCyan);
    QVERIFY(picture.save(path, format.constData()));
    const auto record = glancelot::detail::readMetadata(path, factsOfFile(path), 31);
    QVERIFY(record.valid);
    QCOMPARE(record.fileFormat, shown);
    QCOMPARE(QSize(record.storedWidth, record.storedHeight), size);
    QCOMPARE(record.items.first().key, QStringLiteral("File.Name"));
}

QTEST_MAIN(MetadataTests)
#include "metadata_tests.moc"
