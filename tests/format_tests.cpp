#include <QtTest>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QImage>
#include <QImageReader>
#include "glancelot/navigation.hpp"
#include "glancelot/raw_preview.hpp"
#include "hdr_color_range.hpp"
#include "image_formats.hpp"
#include "transfer_segment.hpp"
#include <QColorSpace>
#include <QRgbaFloat>
#include <cstring>

namespace {
using Decoded = std::pair<QJsonObject, QImage>; // the decoder's last message, and the pixels if it sent any

QJsonObject nextMessage(QProcess& decoder) {
    QElapsedTimer timer;
    timer.start();
    while (!decoder.canReadLine() && timer.elapsed() < 10000)
        if (!decoder.waitForReadyRead(10000)) break;
    return QJsonDocument::fromJson(decoder.readLine()).object();
}

// Decodes a file as the viewer does: size first, then the pixels through shared memory.
Decoded decodePhoto(const QString& path) {
    QProcess decoder;
    decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {path});
    QJsonObject message = nextMessage(decoder);
    QImage image;
    if (message.value("phase").toString() == "probe") {
        glancelot::detail::TransferSegment memory(QStringLiteral("glancelot-format-test-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
        if (memory.create(message.value("bytes").toInteger())) {
            decoder.write(QJsonDocument(QJsonObject{{"key", memory.key()}}).toJson(QJsonDocument::Compact) + '\n');
            message = nextMessage(decoder);
            if (message.value("phase").toString() == "decoded")
                image = QImage(static_cast<const uchar*>(memory.constData()), message.value("width").toInt(), message.value("height").toInt(), QImage::Format_RGBA8888).copy();
        }
    }
    decoder.write("\n");
    decoder.closeWriteChannel();
    decoder.waitForFinished(10000);
    return {message, image};
}

Decoded decodeThumbnail(const QString& path) {
    QProcess decoder;
    decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {QStringLiteral("--thumbnail-server")});
    decoder.write(QJsonDocument(QJsonObject{{"id", 1}, {"path", path}, {"edge", 64}}).toJson(QJsonDocument::Compact) + '\n');
    const QJsonObject message = nextMessage(decoder);
    decoder.closeWriteChannel();
    decoder.waitForFinished(10000);
    const QByteArray pixels = decoder.readAllStandardOutput();
    QImage image;
    if (message.value("phase").toString() == "thumb" && pixels.size() == message.value("bytes").toInteger())
        image = QImage(reinterpret_cast<const uchar*>(pixels.constData()), message.value("width").toInt(), message.value("height").toInt(), QImage::Format_RGBA8888).copy();
    return {message, image};
}
} // namespace

class FormatTests final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void testCommonRasterExtensions();
    void testRawExtensions();
    void testUnsupportedExtensions();
    void testBmpDecode();
    void testRawPreviewExtractionFromTiff();
    void testRawPreviewFallbackScan();
    void testRawAbsentPreview();
    void testMalformedRawInputs();
    void testFormatByFirstBytes_data();
    void testFormatByFirstBytes();
    void testHdrColorsInRange_data();
    void testHdrColorsInRange();
    void testOtherColorsUnchanged_data();
    void testOtherColorsUnchanged();

private:
    std::unique_ptr<QTemporaryDir> m_tempDir;
};

void FormatTests::initTestCase() {
    m_tempDir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_tempDir->isValid());
}

void FormatTests::testCommonRasterExtensions() {
    // FMT-02: bmp, tga, tif, tiff, gif
    const QStringList rasters = {
        QStringLiteral("photo.bmp"), QStringLiteral("photo.BMP"),
        QStringLiteral("photo.tga"), QStringLiteral("photo.TGA"),
        QStringLiteral("photo.tif"), QStringLiteral("photo.TIF"),
        QStringLiteral("photo.tiff"), QStringLiteral("photo.TIFF"),
        QStringLiteral("photo.jpg"), QStringLiteral("photo.jpeg"),
        QStringLiteral("photo.png"), QStringLiteral("photo.PNG")
    };

    for (const auto& name : rasters) {
        const std::filesystem::path p = name.toStdString();
        QVERIFY2(glancelot::isSupportedImage(p), qPrintable(name));
        QCOMPARE(glancelot::imageCategory(p), glancelot::ImageFormatCategory::Raster);
    }

    // FMT-02/FMT-03: gif, webp, apng (Animated)
    const QStringList animated = {
        QStringLiteral("anim.gif"), QStringLiteral("anim.GIF"),
        QStringLiteral("anim.webp"), QStringLiteral("anim.WEBP"),
        QStringLiteral("anim.apng"), QStringLiteral("anim.APNG")
    };

    for (const auto& name : animated) {
        const std::filesystem::path p = name.toStdString();
        QVERIFY2(glancelot::isSupportedImage(p), qPrintable(name));
        QCOMPARE(glancelot::imageCategory(p), glancelot::ImageFormatCategory::Animated);
    }
}

void FormatTests::testRawExtensions() {
    // FMT-06: dng, cr2, cr3, nef, nrw, arw, sr2, raf, orf, rw2, pef, iiq
    const QStringList raws = {
        QStringLiteral("shot.dng"), QStringLiteral("shot.DNG"),
        QStringLiteral("shot.cr2"), QStringLiteral("shot.CR2"),
        QStringLiteral("shot.cr3"), QStringLiteral("shot.CR3"),
        QStringLiteral("shot.nef"), QStringLiteral("shot.NEF"),
        QStringLiteral("shot.nrw"), QStringLiteral("shot.NRW"),
        QStringLiteral("shot.arw"), QStringLiteral("shot.ARW"),
        QStringLiteral("shot.sr2"), QStringLiteral("shot.SR2"),
        QStringLiteral("shot.raf"), QStringLiteral("shot.RAF"),
        QStringLiteral("shot.orf"), QStringLiteral("shot.ORF"),
        QStringLiteral("shot.rw2"), QStringLiteral("shot.RW2"),
        QStringLiteral("shot.pef"), QStringLiteral("shot.PEF"),
        QStringLiteral("shot.iiq"), QStringLiteral("shot.IIQ")
    };

    for (const auto& name : raws) {
        const std::filesystem::path p = name.toStdString();
        QVERIFY2(glancelot::isSupportedImage(p), qPrintable(name));
        QCOMPARE(glancelot::imageCategory(p), glancelot::ImageFormatCategory::Raw);
        QVERIFY2(glancelot::RawPreviewExtractor::isRawExtension(name), qPrintable(name));
    }
}

void FormatTests::testUnsupportedExtensions() {
    const QStringList unsupp = {
        QStringLiteral("doc.txt"), QStringLiteral("manual.pdf"),
        QStringLiteral("video.mp4"), QStringLiteral("archive.zip"),
        QStringLiteral("app.exe"), QStringLiteral("data.bin"),
        QStringLiteral("photo.png.txt"), QStringLiteral("noext")
    };

    for (const auto& name : unsupp) {
        const std::filesystem::path p = name.toStdString();
        QVERIFY2(!glancelot::isSupportedImage(p), qPrintable(name));
        QCOMPARE(glancelot::imageCategory(p), glancelot::ImageFormatCategory::Unsupported);
        QVERIFY2(!glancelot::RawPreviewExtractor::isRawExtension(name), qPrintable(name));
    }
}

void FormatTests::testBmpDecode() {
    const QString bmpPath = QDir(m_tempDir->path()).filePath(QStringLiteral("test.bmp"));
    QImage srcImg(120, 80, QImage::Format_RGB32);
    srcImg.fill(Qt::darkCyan);
    QVERIFY(srcImg.save(bmpPath, "BMP"));

    QImageReader reader(bmpPath);
    QVERIFY(reader.canRead());
    const QImage decoded = reader.read();
    QVERIFY(!decoded.isNull());
    QCOMPARE(decoded.width(), 120);
    QCOMPARE(decoded.height(), 80);
}

void FormatTests::testRawPreviewExtractionFromTiff() {
    // Create a mock TIFF-based DNG file with embedded JPEG preview
    // 1. Create a 320x240 test JPEG
    QByteArray jpegBytes;
    {
        QImage previewImg(320, 240, QImage::Format_RGB32);
        previewImg.fill(Qt::darkMagenta);
        QBuffer buf(&jpegBytes);
        buf.open(QIODevice::WriteOnly);
        previewImg.save(&buf, "JPEG");
    }
    QVERIFY(!jpegBytes.isEmpty());

    // 2. Build synthetic TIFF container
    // Header (8 bytes):
    // 0..1: 'I', 'I' (little endian)
    // 2..3: 42 (0x002A)
    // 4..7: Offset to IFD0 = 8
    // IFD0 (starts at 8):
    // 8..9: numEntries = 2
    // Entry 0 (12 bytes): Tag 0x0201 (JPEGInterchangeFormat), Type 4 (LONG), Count 1, Offset to JPEG
    // Entry 1 (12 bytes): Tag 0x0202 (JPEGInterchangeFormatLength), Type 4 (LONG), Count 1, Value = jpegBytes.size()
    // Next IFD (4 bytes): 0
    // JPEG data (starts at 8 + 2 + 12*2 + 4 = 38)
    const quint32 jpegOffset = 38;
    const quint32 jpegLength = static_cast<quint32>(jpegBytes.size());

    QByteArray tiffData;
    tiffData.append("II\x2A\x00", 4);
    const quint32 ifd0Offset = 8;
    tiffData.append(reinterpret_cast<const char*>(&ifd0Offset), 4);

    const quint16 numEntries = 2;
    tiffData.append(reinterpret_cast<const char*>(&numEntries), 2);

    // Entry 0: 0x0201
    const quint16 tag1 = 0x0201;
    const quint16 type1 = 4;
    const quint32 count1 = 1;
    tiffData.append(reinterpret_cast<const char*>(&tag1), 2);
    tiffData.append(reinterpret_cast<const char*>(&type1), 2);
    tiffData.append(reinterpret_cast<const char*>(&count1), 4);
    tiffData.append(reinterpret_cast<const char*>(&jpegOffset), 4);

    // Entry 1: 0x0202
    const quint16 tag2 = 0x0202;
    const quint16 type2 = 4;
    const quint32 count2 = 1;
    tiffData.append(reinterpret_cast<const char*>(&tag2), 2);
    tiffData.append(reinterpret_cast<const char*>(&type2), 2);
    tiffData.append(reinterpret_cast<const char*>(&count2), 4);
    tiffData.append(reinterpret_cast<const char*>(&jpegLength), 4);

    // Next IFD = 0
    const quint32 nextIfd = 0;
    tiffData.append(reinterpret_cast<const char*>(&nextIfd), 4);

    QCOMPARE(tiffData.size(), static_cast<int>(jpegOffset));
    tiffData.append(jpegBytes);

    const QString rawFile = QDir(m_tempDir->path()).filePath(QStringLiteral("sample.dng"));
    {
        QFile f(rawFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(tiffData);
        f.close();
    }

    const glancelot::RawPreviewResult result = glancelot::RawPreviewExtractor::extractPreview(rawFile);
    QVERIFY2(result.success, qPrintable(result.error));
    QCOMPARE(result.width, 320);
    QCOMPARE(result.height, 240);
    QCOMPARE(result.jpegData.size(), jpegBytes.size());
    QVERIFY(result.extractionTimeUs >= 0);

    // Verify JPEG decodes properly
    QImage testDecode;
    QVERIFY(testDecode.loadFromData(result.jpegData, "JPEG"));
    QCOMPARE(testDecode.width(), 320);
    QCOMPARE(testDecode.height(), 240);
}

void FormatTests::testRawPreviewFallbackScan() {
    // Create a mock raw file with 1024 bytes of dummy header followed by JPEG
    QByteArray jpegBytes;
    {
        QImage previewImg(200, 150, QImage::Format_RGB32);
        previewImg.fill(Qt::yellow);
        QBuffer buf(&jpegBytes);
        buf.open(QIODevice::WriteOnly);
        previewImg.save(&buf, "JPEG");
    }
    QVERIFY(!jpegBytes.isEmpty());

    QByteArray mockRaw;
    mockRaw.append(QByteArray(1024, 'R')); // non-TIFF header
    mockRaw.append(jpegBytes);

    const QString cr3File = QDir(m_tempDir->path()).filePath(QStringLiteral("sample.cr3"));
    {
        QFile f(cr3File);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(mockRaw);
        f.close();
    }

    const glancelot::RawPreviewResult result = glancelot::RawPreviewExtractor::extractPreview(cr3File);
    QVERIFY2(result.success, qPrintable(result.error));
    QCOMPARE(result.width, 200);
    QCOMPARE(result.height, 150);
}

void FormatTests::testRawAbsentPreview() {
    // Valid TIFF header with empty IFD (no JPEG preview)
    QByteArray emptyTiff;
    emptyTiff.append("II\x2A\x00", 4);
    const quint32 ifd0 = 8;
    emptyTiff.append(reinterpret_cast<const char*>(&ifd0), 4);
    const quint16 zeroEntries = 0;
    emptyTiff.append(reinterpret_cast<const char*>(&zeroEntries), 2);
    const quint32 nextIfd = 0;
    emptyTiff.append(reinterpret_cast<const char*>(&nextIfd), 4);
    emptyTiff.append(QByteArray(64, '\0')); // Ensure file size > 16

    const QString rawFile = QDir(m_tempDir->path()).filePath(QStringLiteral("nopreview.nef"));
    {
        QFile f(rawFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(emptyTiff);
        f.close();
    }

    const glancelot::RawPreviewResult result = glancelot::RawPreviewExtractor::extractPreview(rawFile);
    QVERIFY(!result.success);
    QVERIFY(result.error.contains(QStringLiteral("No embedded preview")));
}

void FormatTests::testMalformedRawInputs() {
    // 1. Zero-byte file
    const QString emptyFile = QDir(m_tempDir->path()).filePath(QStringLiteral("zero.arw"));
    {
        QFile f(emptyFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
    }
    const auto res1 = glancelot::RawPreviewExtractor::extractPreview(emptyFile);
    QVERIFY(!res1.success);

    // 2. Corrupt truncated header
    const QString truncFile = QDir(m_tempDir->path()).filePath(QStringLiteral("trunc.orf"));
    {
        QFile f(truncFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("II\x2A"); // only 3 bytes
        f.close();
    }
    const auto res2 = glancelot::RawPreviewExtractor::extractPreview(truncFile);
    QVERIFY(!res2.success);

    // 3. Random noise
    const QString noiseFile = QDir(m_tempDir->path()).filePath(QStringLiteral("noise.rw2"));
    {
        QFile f(noiseFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(4096, '\xAA'));
        f.close();
    }
    const auto res3 = glancelot::RawPreviewExtractor::extractPreview(noiseFile);
    QVERIFY(!res3.success);
}

// Every kind of file the decoder reads, whatever its name says, and some it doesn't.
void FormatTests::testFormatByFirstBytes_data() {
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QByteArray>("format"); // empty: refused
    QImage picture(20, 12, QImage::Format_RGB32);
    picture.fill(Qt::red);
    const auto written = [&](const char* format) {
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        return picture.save(&buffer, format) ? bytes : QByteArray();
    };
    for (const auto& [name, format] : {std::pair{"JPEG", "jpeg"}, std::pair{"PNG", "png"}, std::pair{"WEBP", "webp"}, std::pair{"TIFF", "tiff"},
                                       std::pair{"BMP", "bmp"}, std::pair{"ICO", "ico"}, std::pair{"WBMP", "wbmp"}})
        QTest::newRow(name) << written(name) << QByteArray(format);
    for (const char* name : {"PPM", "PBM", "XPM", "XBM", "ICNS"}) QTest::newRow(name) << written(name) << QByteArray();

    QByteArray cursor = written("ICO");
    cursor[2] = 2; // the kind
    QTest::newRow("cursor") << cursor << QByteArray("ico");
    const auto tga = [](char depth, const QByteArray& id) {
        QByteArray bytes(18, '\0');
        bytes[0] = char(id.size());
        bytes[2] = 2; // uncompressed true colour
        bytes[12] = 20;
        bytes[14] = 12;
        bytes[16] = depth;
        return bytes + id + QByteArray(20 * 12 * (depth / 8), '\x40') + QByteArray(8, '\0') + QByteArray("TRUEVISION-XFILE.\0", 18);
    };
    QTest::newRow("TGA, 24 bits") << tga(24, {}) << QByteArray("tga");
    QTest::newRow("TGA, 32 bits") << tga(32, {}) << QByteArray("tga");
    QTest::newRow("TGA, 16 bits") << tga(16, {}) << QByteArray("tga");
    QTest::newRow("TGA with an image ID") << tga(24, "photo") << QByteArray("tga");
    QTest::newRow("WBMP, two-byte width") << QByteArray("\0\0\x81\0\x01", 5) + QByteArray(16, '\x55') << QByteArray("wbmp");
    for (const char* name : {"GIF87a", "GIF89a"})
        QTest::newRow(name) << name + QByteArray("\x01\0\x01\0\x80\0\0\0\0\0\xFF\xFF\xFF\x2C\0\0\0\0\x01\0\x01\0\0\x02\x02\x44\x01\0\x3B", 29) << QByteArray("gif");

    QTest::newRow("empty") << QByteArray() << QByteArray();
    QTest::newRow("one byte") << QByteArray(1, '\0') << QByteArray();
    QTest::newRow("zeros") << QByteArray(64, '\0') << QByteArray();
    QTest::newRow("text") << QByteArray("A text file that is no picture at all.") << QByteArray();
    QTest::newRow("RIFF, not WebP") << QByteArray("RIFF\x24\0\0\0WAVEfmt ", 16) + QByteArray(28, '\0') << QByteArray();
}

void FormatTests::testFormatByFirstBytes() {
    QFETCH(QByteArray, bytes);
    QFETCH(QByteArray, format);
    if (qstrcmp(QTest::currentDataTag(), "empty") != 0) QVERIFY(!bytes.isEmpty()); // the picture was written
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("content.jpg")); // the name says nothing
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
    file.close();
    {
        QVERIFY(file.open(QIODevice::ReadOnly));
        QImageReader reader;
        QCOMPARE(glancelot::detail::selectFormat(reader, file), !format.isEmpty());
        if (!format.isEmpty()) QCOMPARE(reader.format(), format);
        file.close();
    }
    // The decoder process gives the same answer for a photo and for a thumbnail.
    const QJsonObject photo = decodePhoto(path).first;
    const QJsonObject thumbnail = decodeThumbnail(path).first;
    if (format.isEmpty()) {
        QVERIFY2(photo.value("error").toString().startsWith("This alpha supports"), qPrintable(photo.value("error").toString()));
        QCOMPARE(thumbnail.value("error").toString(), QStringLiteral("Unsupported format for thumbnails."));
    } else {
        QVERIFY2(photo.value("phase").toString() == "decoded", qPrintable(photo.value("error").toString()));
        QVERIFY2(thumbnail.value("phase").toString() == "thumb", qPrintable(thumbnail.value("error").toString()));
    }
}

// A floating-point picture whose red runs through the values while blue runs back.
static QImage floatPicture(const QColorSpace& space, const QList<float>& values) {
    QImage image(int(values.size()), 2, QImage::Format_RGBX32FPx4);
    for (int y = 0; y < image.height(); ++y) {
        auto* line = reinterpret_cast<QRgbaFloat32*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) line[x] = QRgbaFloat32{values[x], 0.5f, values[values.size() - 1 - x], 1.0f};
    }
    image.setColorSpace(space);
    return image;
}

void FormatTests::testHdrColorsInRange_data() {
    QTest::addColumn<QColorSpace>("space");
    QTest::newRow("PQ") << QColorSpace(QColorSpace::Bt2100Pq);
    QTest::newRow("HLG") << QColorSpace(QColorSpace::Bt2100Hlg);
}

// Values beyond 0 to 1 look as the nearest value in range does, in the photo and in its thumbnail.
void FormatTests::testHdrColorsInRange() {
    QFETCH(QColorSpace, space);
    const QImage beyond = floatPicture(space, {0.0f, 0.25f, 0.5f, 1.0f, 1.5f, 4.0f, -0.25f, -3.0f});
    const QImage inside = floatPicture(space, {0.0f, 0.25f, 0.5f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f});
    QImage kept = beyond;
    glancelot::detail::keepHdrColorsInRange(kept);
    QCOMPARE(kept.format(), QImage::Format_RGBA64);
    QCOMPARE(kept.colorSpace(), space);
    QImage expected = inside.convertToFormat(QImage::Format_RGBA64);
    QCOMPARE(kept, expected);
    expected.convertToColorSpace(QColorSpace::SRgb, QImage::Format_RGBA8888);

    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("hdr.tif"));
    QVERIFY(beyond.save(path, "TIFF"));
    const QImage stored(path);
    QCOMPARE(stored.colorSpace().transferFunction(), space.transferFunction());
    QCOMPARE(stored.pixelFormat().typeInterpretation(), QPixelFormat::FloatingPoint);
    const auto photo = decodePhoto(path);
    QVERIFY2(!photo.second.isNull(), qPrintable(photo.first.value("error").toString()));
    const auto thumbnail = decodeThumbnail(path);
    QVERIFY2(!thumbnail.second.isNull(), qPrintable(thumbnail.first.value("error").toString()));
    for (const QImage& image : {photo.second, thumbnail.second}) {
        QCOMPARE(image.size(), expected.size());
        for (int x = 0; x < image.width(); ++x) QCOMPARE(image.pixelColor(x, 1), expected.pixelColor(x, 1));
    }
}

void FormatTests::testOtherColorsUnchanged_data() {
    QTest::addColumn<QImage>("image");
    const QList<float> values{0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 0.9f, 1.0f, 0.3f};
    for (const auto& [name, space] : {std::pair{"sRGB", QColorSpace::SRgb}, std::pair{"linear", QColorSpace::SRgbLinear}, std::pair{"Adobe RGB", QColorSpace::AdobeRgb}})
        QTest::addRow("floating point, %s", name) << floatPicture(space, values);
    for (const auto& [name, space] : {std::pair{"PQ", QColorSpace::Bt2100Pq}, std::pair{"HLG", QColorSpace::Bt2100Hlg}, std::pair{"sRGB", QColorSpace::SRgb}}) {
        QTest::addRow("16 bits, %s", name) << floatPicture(space, values).convertToFormat(QImage::Format_RGBX64);
        QTest::addRow("8 bits, %s", name) << floatPicture(space, values).convertToFormat(QImage::Format_RGB32);
    }
    QTest::newRow("no profile") << floatPicture(QColorSpace(), values);
}

void FormatTests::testOtherColorsUnchanged() {
    QFETCH(QImage, image);
    QImage after = image;
    glancelot::detail::keepHdrColorsInRange(after);
    QCOMPARE(after.format(), image.format());
    QCOMPARE(after.cacheKey(), image.cacheKey()); // the very same pixels
    // The decoder shows what a plain conversion gives.
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("plain.tif"));
    QVERIFY(image.save(path, "TIFF"));
    QImage expected(path);
    if (!expected.colorSpace().isValid()) expected.setColorSpace(QColorSpace::SRgb);
    expected.convertToColorSpace(QColorSpace::SRgb, QImage::Format_RGBA8888);
    const auto photo = decodePhoto(path);
    QVERIFY2(!photo.second.isNull(), qPrintable(photo.first.value("error").toString()));
    for (int x = 0; x < expected.width(); ++x) QCOMPARE(photo.second.pixelColor(x, 0), expected.pixelColor(x, 0));
}

QTEST_MAIN(FormatTests)
#include "format_tests.moc"

