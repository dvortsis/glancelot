#include <QtTest>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QImage>
#include <QImageReader>
#include "glancelot/navigation.hpp"
#include "glancelot/raw_preview.hpp"
#include "glancelot/animation_controller.hpp"
#include "metadata_payload.hpp"
#include "hdr_color_range.hpp"
#include "../src/worker/picture_reader.hpp"
#include "transfer_segment.hpp"
#include <QColorSpace>
#include <QRgbaFloat>
#include <QtEndian>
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

// What the information panel shows once the decoder has sent this message.
glancelot::MetadataRecord infoAfter(const QString& path, const QJsonObject& message) {
    return glancelot::detail::readMetadata(path, glancelot::detail::PictureFacts::from(message));
}

// Decodes a file as the viewer does: size first, then the pixels through shared memory. In full, or in the step given.
Decoded decodePhoto(const QString& path, const QStringList& step = {}) {
    QProcess decoder;
    decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), step + QStringList{path});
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

// The picture as the decoder's functions give it, read in this process.
QImage readDirectly(const QString& path) {
    QFile file(path);
    QImageReader reader;
    return file.open(QIODevice::ReadOnly) && glancelot::detail::selectFormat(reader, file) ? glancelot::detail::readImage(reader) : QImage();
}

bool writeFile(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

template <class T> void put(QByteArray& bytes, qsizetype at, T value) { qToLittleEndian(value, bytes.data() + at); }

// A picture whose colours a 16-bit file can hold, with an alpha channel of 0 and 255, or of all values if it is deep.
QImage tgaPicture(int depth, QSize size = {20, 12}) {
    QImage image(size, QImage::Format_ARGB32);
    const auto five = [](int v) { v &= 31; return v << 3 | v >> 2; };
    for (int y = 0; y < size.height(); ++y)
        for (int x = 0; x < size.width(); ++x)
            image.setPixel(x, y, qRgba(five(x + 3), five(31 - y), five(x * y), depth == 32 ? (x * 12 + y) & 255 : (x + y) % 3 ? 255 : 0));
    return image;
}

struct TgaOptions {
    int alphaBits = 0;
    bool topDown = false;
    int extension = -1; // what the extension area says about the alpha channel, if there is one
};

// An uncompressed true-colour TGA file with the version 2 footer.
QByteArray tgaFile(const QImage& image, int depth, TgaOptions options) {
    QByteArray bytes(18, '\0');
    bytes[2] = 2;
    put<quint16>(bytes, 12, image.width());
    put<quint16>(bytes, 14, image.height());
    bytes[16] = char(depth);
    bytes[17] = char(options.alphaBits | (options.topDown ? 0x20 : 0));
    for (int row = 0; row < image.height(); ++row)
        for (int x = 0; x < image.width(); ++x) {
            const QRgb c = image.pixel(x, options.topDown ? row : image.height() - 1 - row);
            const int alpha = options.alphaBits || options.extension >= 0 ? qAlpha(c) : 0;
            if (depth == 16) {
                const int v = (alpha ? 0x8000 : 0) | (qRed(c) >> 3) << 10 | (qGreen(c) >> 3) << 5 | qBlue(c) >> 3;
                bytes.append(char(v & 255)).append(char(v >> 8));
            } else {
                bytes.append(char(qBlue(c))).append(char(qGreen(c))).append(char(qRed(c)));
                if (depth == 32) bytes.append(char(alpha));
            }
        }
    QByteArray footer = QByteArray(8, '\0') + QByteArray("TRUEVISION-XFILE.\0", 18);
    if (options.extension >= 0) {
        put<quint32>(footer, 0, quint32(bytes.size()));
        QByteArray extension(495, '\0');
        put<quint16>(extension, 0, 495);
        extension[494] = char(options.extension);
        bytes += extension;
    }
    return bytes + footer;
}

QImage opaque(QImage image) {
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) image.setPixel(x, y, image.pixel(x, y) | 0xFF000000);
    return image;
}

// A 6x4 grey TIFF with one strip: classic or BigTIFF, in either byte order. The grey is 10 for each pixel before it.
QByteArray greyTiff(bool big, bool bigEndian) {
    QByteArray bytes;
    const auto number = [&](quint64 value, int size) {
        for (int i = 0; i < size; ++i) bytes.append(char(value >> 8 * (bigEndian ? size - 1 - i : i)));
    };
    const int wide = big ? 8 : 4, header = big ? 16 : 8;
    const QList<std::pair<int, int>> entries{{256, 6}, {257, 4}, {258, 8}, {259, 1}, {262, 1}, {273, 0}, {277, 1}, {278, 4}, {279, 24}};
    const int pixels = header + (big ? 8 : 2) + int(entries.size()) * (big ? 20 : 12) + wide;
    bytes += bigEndian ? "MM" : "II";
    number(big ? 43 : 42, 2);
    if (big) { number(8, 2); number(0, 2); }
    number(header, wide);
    number(entries.size(), big ? 8 : 2);
    for (const auto& [tag, value] : entries) { // each value is one 16-bit number, at the start of its field
        number(tag, 2);
        number(3, 2);
        number(1, wide);
        number(tag == 273 ? pixels : value, 2);
        number(0, wide - 2);
    }
    number(0, wide);
    for (int i = 0; i < 24; ++i) bytes.append(char(i * 10));
    return bytes;
}

// One picture of an icon file, and what the file's directory says about it.
struct Icon {
    QByteArray data;
    QSize listed;
    int depth = 32;
};

// A picture as icon files hold it: the bitmap, its colours, then the mask of the clear pixels.
QByteArray iconBitmap(const QImage& image, int depth, bool withMask = true) {
    const int w = image.width(), h = image.height(), row = (w * depth + 31) / 32 * 4, maskRow = (w + 31) / 32 * 4;
    const int colours = depth <= 8 ? 1 << depth : 0;
    QByteArray bytes(40 + colours * 4 + row * h + (withMask ? maskRow * h : 0), '\0');
    put<quint32>(bytes, 0, 40);
    put<qint32>(bytes, 4, w);
    put<qint32>(bytes, 8, h * 2);
    put<quint16>(bytes, 12, 1);
    put<quint16>(bytes, 14, depth);
    for (int n = 0; n < colours; ++n) put<quint32>(bytes, 40 + n * 4, image.colorTable().value(n) & 0xFFFFFF);
    const int pixels = 40 + colours * 4, mask = pixels + row * h;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const QRgb c = image.pixel(x, h - 1 - y);
            const int at = pixels + y * row;
            if (depth <= 8) bytes[at + x * depth / 8] = char(uchar(bytes[at + x * depth / 8]) | image.pixelIndex(x, h - 1 - y) << (8 - depth - x * depth % 8));
            else for (int n = 0; n < depth / 8; ++n) bytes[at + x * depth / 8 + n] = char(c >> 8 * n);
            if (withMask && qAlpha(c) == 0) bytes[mask + y * maskRow + x / 8] = char(uchar(bytes[mask + y * maskRow + x / 8]) | 0x80 >> x % 8);
        }
    return bytes;
}

QByteArray pngOf(const QImage& image) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

// The checksum of a PNG chunk, from its kind to the end of its data.
quint32 pngChecksum(const QByteArray& bytes) {
    quint32 sum = 0xFFFFFFFF;
    for (const char c : bytes) {
        sum ^= uchar(c);
        for (int n = 0; n < 8; ++n) sum = sum & 1 ? sum >> 1 ^ 0xEDB88320 : sum >> 1;
    }
    return ~sum;
}

QByteArray iconFile(const QList<Icon>& pictures) {
    QByteArray bytes(6 + pictures.size() * 16, '\0');
    bytes[2] = 1;
    put<quint16>(bytes, 4, pictures.size());
    for (qsizetype n = 0; n < pictures.size(); ++n) {
        const qsizetype entry = 6 + n * 16;
        bytes[entry] = char(pictures[n].listed.width()); // 256 is 0
        bytes[entry + 1] = char(pictures[n].listed.height());
        put<quint16>(bytes, entry + 4, 1);
        put<quint16>(bytes, entry + 6, pictures[n].depth);
        put<quint32>(bytes, entry + 8, pictures[n].data.size());
        put<quint32>(bytes, entry + 12, bytes.size());
        bytes += pictures[n].data;
    }
    return bytes;
}

// A picture that is not the same mirrored or turned, with clear pixels in a corner.
QImage iconPicture(QSize size, int depth = 32) {
    if (depth <= 8) {
        QImage image(size, QImage::Format_Indexed8);
        QList<QRgb> colours;
        for (int n = 0; n < 1 << depth; ++n) colours << qRgb(n * 255 / ((1 << depth) - 1), n * 37 & 255, 255 - (n * 91 & 255));
        image.setColorTable(colours);
        for (int y = 0; y < size.height(); ++y) for (int x = 0; x < size.width(); ++x) image.setPixel(x, y, (x / 3 + y * 2 + x * y / 7) % (1 << depth));
        return image;
    }
    QImage image(size, QImage::Format_ARGB32);
    for (int y = 0; y < size.height(); ++y)
        for (int x = 0; x < size.width(); ++x)
            image.setPixel(x, y, x + y < 4 ? 0 : qRgba(x * 255 / size.width(), y * 255 / size.height(), (x + y) & 255, 255));
    return image;
}

Icon bitmapIcon(QSize size, int depth = 32) { return {iconBitmap(iconPicture(size, depth), depth), size, depth}; }
Icon pngIcon(QSize size) { return {pngOf(iconPicture(size)), size, 32}; }
// Its header says that it is 8 wide, and the checksum doesn't fit.
Icon damagedPngIcon(QSize size, QSize listed) {
    Icon icon{pngOf(iconPicture(size)), listed};
    qToBigEndian<quint32>(8, icon.data.data() + 16);
    return icon;
}

QString firstDifference(const QImage& shown, const QImage& expected) { // empty if there is none; a clear pixel has no colour
    if (shown.size() != expected.size()) return QStringLiteral("%1 by %2 pixels").arg(shown.width()).arg(shown.height());
    for (int y = 0; y < shown.height(); ++y)
        for (int x = 0; x < shown.width(); ++x) {
            const QRgb is = shown.pixel(x, y), wanted = expected.pixel(x, y);
            if (qAlpha(is) != qAlpha(wanted) || (qAlpha(wanted) && is != wanted))
                return QStringLiteral("%1 at %2, %3, not %4").arg(is, 8, 16).arg(x).arg(y).arg(wanted, 8, 16);
        }
    return {};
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
    void testTgaPictures_data();
    void testTgaPictures();
    void testTgaRefused_data();
    void testTgaRefused();
    void testTgaThumbnailColors_data();
    void testTgaThumbnailColors();
    void testIconPictures_data();
    void testIconPictures();
    void testIconShowsLargestPicture();
    void testIconLargerThanItsDirectoryCanSay();
    void testDamagedIcon_data();
    void testDamagedIcon();
    void testIconWithDamagedHeader_data();
    void testIconWithDamagedHeader();
    void testIconWithDamagedSmallerPicture();
    void testIconCutAnywhere();
    void testCutShortIcon_data();
    void testCutShortIcon();
    void testIconThatChangesWhileItIsRead();
    void testIconReplacedWhileItIsRead();
    void testIconIsNeverTurned();
    void testIconLimits();
    void testIconWithDamagedPixels();
    void testCutShortBitmap_data();
    void testCutShortBitmap();
    void testBitmapOverSizeLimit();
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
    QTest::newRow("TGA with an image ID") << tga(24, "photo") << QByteArray();
    QTest::newRow("WBMP, two-byte width") << QByteArray("\0\0\x81\0\x01", 5) + QByteArray(16, '\x55') << QByteArray("wbmp");
    // Two pixels wide and 60 tall: its first bytes are those of a TGA file of one 24-bit pixel too.
    QByteArray narrow("\0\0\x02\x3C", 4);
    narrow += QByteArray(60, '\0');
    narrow[12] = narrow[14] = 1;
    narrow[16] = 24;
    QTest::newRow("WBMP that begins like a TGA") << narrow << QByteArray("wbmp");
    for (const bool big : {false, true})
        for (const bool bigEndian : {false, true})
            QTest::addRow("%s, %s-endian", big ? "BigTIFF" : "TIFF", bigEndian ? "big" : "little") << greyTiff(big, bigEndian) << QByteArray("tiff");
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

void FormatTests::testTgaPictures_data() {
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QImage>("expected");
    for (const int depth : {16, 24, 32}) {
        const QImage picture = tgaPicture(depth);
        for (const bool topDown : {false, true}) {
            const char* rows = topDown ? "top-down" : "bottom-up";
            QTest::addRow("%d bits, no alpha, %s", depth, rows) << tgaFile(picture, depth, {0, topDown}) << opaque(picture);
            if (depth != 24) QTest::addRow("%d bits, alpha, %s", depth, rows) << tgaFile(picture, depth, {depth == 32 ? 8 : 1, topDown}) << picture;
        }
    }
    const QImage picture = tgaPicture(32);
    QTest::newRow("extension area: alpha") << tgaFile(picture, 32, {8, false, 3}) << picture;
    QTest::newRow("extension area: alpha to be ignored") << tgaFile(picture, 32, {8, false, 1}) << opaque(picture);
    QTest::newRow("extension area: alpha of no known use") << tgaFile(picture, 32, {8, false, 2}) << opaque(picture);
    QTest::newRow("extension area: no alpha") << tgaFile(picture, 32, {0, false, 0}) << opaque(picture);
}

// Every pixel is right in the photo, the thumbnail and the viewer's own reader.
void FormatTests::testTgaPictures() {
    QFETCH(QByteArray, bytes);
    QFETCH(QImage, expected);
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("picture.tga"));
    QVERIFY(writeFile(path, bytes));
    const auto photo = decodePhoto(path);
    const auto thumbnail = decodeThumbnail(path);
    QVERIFY2(!photo.second.isNull(), qPrintable(photo.first.value("error").toString()));
    QVERIFY2(!thumbnail.second.isNull(), qPrintable(thumbnail.first.value("error").toString()));
    for (const QImage& image : {photo.second, thumbnail.second, readDirectly(path)}) QCOMPARE(image.convertToFormat(QImage::Format_ARGB32), expected);
}

void FormatTests::testTgaRefused_data() {
    QTest::addColumn<QByteArray>("bytes");
    const QByteArray good = tgaFile(tgaPicture(32), 32, {8});
    const auto with = [&](int at, int value) { QByteArray bytes = good; bytes[at] = char(value); return bytes; };
    for (const int depth : {16, 24, 32})
        for (const int length : {1, 3, 17}) {
            QByteArray bytes = tgaFile(tgaPicture(depth), depth, {});
            bytes[0] = char(length);
            QTest::addRow("%d bits, image ID of %d", depth, length) << bytes.insert(18, QByteArray(length, 'x'));
        }
    QByteArray map = with(1, 1);
    map[5] = 2;
    map[7] = 24;
    QTest::newRow("colour map") << map.insert(18, QByteArray(6, 'x'));
    QTest::newRow("RLE") << with(2, 10);
    QTest::newRow("right to left") << with(17, 0x18);
    QTest::newRow("interleaved") << with(17, 0x48);
    QTest::newRow("four alpha bits") << with(17, 4);
    QTest::newRow("no footer") << good.chopped(26);
    QTest::newRow("a row missing") << QByteArray(good).remove(18, 80);
    QTest::newRow("no width") << with(12, 0);
    QTest::newRow("extension area: premultiplied alpha") << tgaFile(tgaPicture(32), 32, {8, false, 4});
    QTest::newRow("extension area: no alpha, against the header") << tgaFile(tgaPicture(32), 32, {8, false, 0});
    QTest::newRow("extension area beyond the end") << with(int(good.size()) - 23, 1);
}

// A file whose picture might be wrong gives the usual error.
void FormatTests::testTgaRefused() {
    QFETCH(QByteArray, bytes);
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("refused.tga"));
    QVERIFY(writeFile(path, bytes));
    const QString error = decodePhoto(path).first.value("error").toString();
    QVERIFY2(error.startsWith("This alpha supports"), qPrintable(error));
    QCOMPARE(decodeThumbnail(path).first.value("error").toString(), QStringLiteral("Unsupported format for thumbnails."));
    QVERIFY(readDirectly(path).isNull());
}

void FormatTests::testTgaThumbnailColors_data() {
    QTest::addColumn<int>("depth");
    QTest::newRow("16 bits") << 16;
    QTest::newRow("32 bits") << 32;
}

// A smaller thumbnail has the picture's colours too.
void FormatTests::testTgaThumbnailColors() {
    QFETCH(int, depth);
    QImage picture(200, 100, QImage::Format_ARGB32);
    picture.fill(0xFFE7DEB5);
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("large.tga"));
    QVERIFY(writeFile(path, tgaFile(picture, depth, {})));
    const auto [message, image] = decodeThumbnail(path);
    QVERIFY2(!image.isNull(), qPrintable(message.value("error").toString()));
    QCOMPARE(image.size(), QSize(64, 32));
    QCOMPARE(image.pixel(30, 15), QRgb(0xFFE7DEB5));
}

void FormatTests::testIconPictures_data() {
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QImage>("expected");
    for (const int depth : {1, 4, 8, 24, 32}) {
        const QSize size(37, 21); // rows that don't end with a whole byte
        QTest::addRow("%d bits", depth) << iconFile({bitmapIcon(size, depth)}) << iconPicture(size, depth);
    }
    const QImage picture = iconPicture({32, 32});
    QTest::newRow("PNG") << iconFile({pngIcon({32, 32})}) << picture;
    QTest::newRow("32 bits, no mask") << iconFile({{iconBitmap(picture, 32, false), {32, 32}}}) << picture;
    QByteArray masked = iconBitmap(picture, 32);
    for (int n = 0; n < 32 * 32; ++n) masked[40 + n * 4 + 3] = 0;
    QTest::newRow("32 bits, only the mask says what is clear") << iconFile({{masked, {32, 32}}}) << picture;
    QTest::newRow("wrong size in the directory") << iconFile({{iconBitmap(picture, 32), {16, 99}}}) << picture;
    QTest::newRow("PNG, wrong size in the directory") << iconFile({{pngOf(picture), {16, 99}}}) << picture;
    QByteArray cursor = iconFile({bitmapIcon({32, 32})});
    cursor[2] = 2; // the kind; then the point it points with
    cursor[10] = 7;
    cursor[12] = 9;
    QTest::newRow("cursor") << cursor << picture;
    QTest::newRow("PNG file") << pngOf(picture) << picture;
    // Four colours where 256 have a place.
    QByteArray few = iconBitmap(iconPicture({32, 32}, 8), 8);
    QImage four = iconPicture({32, 32}, 8);
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) four.setPixel(x, y, four.pixelIndex(x, y) & 3);
    few = iconBitmap(four, 8);
    few.remove(40 + 16, 252 * 4);
    put<quint32>(few, 32, 4);
    QTest::newRow("8 bits, four colours") << iconFile({{few, {32, 32}, 8}}) << four;
}

// Every pixel is right in the photo, the thumbnail and the viewer's own reader.
void FormatTests::testIconPictures() {
    QFETCH(QByteArray, bytes);
    QFETCH(QImage, expected);
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("picture.ico"));
    QVERIFY(writeFile(path, bytes));
    const auto photo = decodePhoto(path);
    const auto thumbnail = decodeThumbnail(path);
    QVERIFY2(!photo.second.isNull(), qPrintable(photo.first.value("error").toString()));
    QVERIFY2(!thumbnail.second.isNull(), qPrintable(thumbnail.first.value("error").toString()));
    QCOMPARE(firstDifference(photo.second, expected), QString());
    QCOMPARE(firstDifference(thumbnail.second, expected), QString());
    QCOMPARE(firstDifference(readDirectly(path), expected), QString());
}

// In the folder, the viewer, the thumbnail and the information panel, wherever the largest picture stands in the file.
void FormatTests::testIconShowsLargestPicture() {
    const QList<Icon> pictures{bitmapIcon({16, 16}), bitmapIcon({48, 48}), pngIcon({256, 256})};
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    for (int first = 0; first < pictures.size(); ++first) {
        const QString path = QDir(folder.path()).filePath(QStringLiteral("Icon%1.ICO").arg(first));
        QVERIFY(writeFile(path, iconFile({pictures[first], pictures[(first + 1) % 3], pictures[(first + 2) % 3]})));
        const auto photo = decodePhoto(path);
        QCOMPARE(firstDifference(photo.second, iconPicture({256, 256})), QString());
        const QImage thumbnail = decodeThumbnail(path).second;
        QCOMPARE(thumbnail.size(), QSize(64, 64));
        QVERIFY(qAbs(qRed(thumbnail.pixel(60, 30)) - qRed(iconPicture({256, 256}).pixel(242, 122))) < 8); // made from it, not from the 48
        const glancelot::MetadataRecord record = infoAfter(path, photo.first);
        QCOMPARE(QSize(record.displayWidth, record.displayHeight), QSize(256, 256));
        QCOMPARE(record.fileFormat, QStringLiteral("ICO"));
        // The other sizes are no pages and no animation.
        glancelot::AnimationController controller;
        QSignalSpy loaded(&controller, &glancelot::AnimationController::loaded);
        controller.load(path, 1);
        QTRY_COMPARE_WITH_TIMEOUT(loaded.count(), 1, 10000);
        QVERIFY(!controller.isActive());
    }
    QCOMPARE(glancelot::imageFiles(folder.path().toStdString()).size(), std::size_t(3));
    // Of two with one size, the one with more colours.
    const QString path = QDir(folder.path()).filePath(QStringLiteral("depths.ico"));
    QVERIFY(writeFile(path, iconFile({bitmapIcon({32, 32}, 4), bitmapIcon({32, 32}, 32), bitmapIcon({32, 32}, 8)})));
    QCOMPARE(firstDifference(decodePhoto(path).second, iconPicture({32, 32})), QString());
}

void FormatTests::testIconLargerThanItsDirectoryCanSay() {
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("large.ico"));
    QVERIFY(writeFile(path, iconFile({pngIcon({256, 256}), {pngOf(iconPicture({400, 300})), {256, 256}}})));
    QCOMPARE(firstDifference(decodePhoto(path).second, iconPicture({400, 300})), QString());
    const glancelot::MetadataRecord record = infoAfter(path, decodePhoto(path).first);
    QCOMPARE(QSize(record.displayWidth, record.displayHeight), QSize(400, 300));
    QCOMPARE(record.fileFormat, QStringLiteral("PNG")); // what is inside: an icon can't hold more than 256
    // A size over the limit is refused before any pixel is read. The checksum is right, so the size is what counts.
    QByteArray huge = pngOf(iconPicture({20, 20}));
    qToBigEndian<quint32>(30000, huge.data() + 16);
    qToBigEndian<quint32>(30000, huge.data() + 20);
    qToBigEndian<quint32>(pngChecksum(huge.mid(12, 17)), huge.data() + 29);
    QVERIFY(writeFile(path, iconFile({pngIcon({16, 16}), {huge, {256, 256}}})));
    QCOMPARE(decodePhoto(path).first.value("error").toString(), QStringLiteral("Image exceeds the 256 MiB decoded-image limit."));
}

void FormatTests::testDamagedIcon_data() {
    QTest::addColumn<QByteArray>("bytes");
    const QByteArray good = iconFile({bitmapIcon({16, 16}), bitmapIcon({48, 48}), pngIcon({256, 256})});
    const QByteArray bitmaps = iconFile({bitmapIcon({16, 16}), bitmapIcon({48, 48}, 8)});
    const auto changed = [](QByteArray bytes, qsizetype at, quint32 value, int size) {
        for (int n = 0; n < size; ++n) bytes[at + n] = char(value >> 8 * n);
        return bytes;
    };
    QTest::newRow("header only") << good.first(6);
    QTest::newRow("cut in the directory") << good.first(30);
    QTest::newRow("cut behind the directory") << good.first(54);
    QTest::newRow("cut in the largest picture") << good.first(good.size() - 100);
    QTest::newRow("cut in the largest bitmap") << bitmaps.first(bitmaps.size() - 900);
    QTest::newRow("no pictures") << changed(good, 4, 0, 2);
    QTest::newRow("more pictures than the file holds") << changed(good, 4, 0xFFFF, 2);
    QTest::newRow("offset behind the end") << changed(good, 6 + 32 + 12, quint32(good.size()), 4);
    QTest::newRow("offset of 4 GB") << changed(good, 6 + 32 + 12, 0xFFFFFFFF, 4);
    QTest::newRow("offset in the directory") << changed(good, 6 + 32 + 12, 0, 4);
    QTest::newRow("length of 4 GB") << changed(good, 6 + 32 + 8, 0xFFFFFFFF, 4);
    QTest::newRow("length of nothing") << changed(good, 6 + 32 + 8, 0, 4);
    const Icon one = bitmapIcon({48, 48}, 8);
    const auto bitmap = [&](qsizetype at, quint32 value, int size) { return iconFile({{changed(one.data, at, value, size), {48, 48}, 8}}); };
    QTest::newRow("bitmap: wider than its pixels") << bitmap(4, 200, 4);
    QTest::newRow("bitmap: width of 2 billion") << bitmap(4, 0x7FFFFFFF, 4);
    QTest::newRow("bitmap: negative width") << bitmap(4, 0xFFFFFFD0, 4);
    QTest::newRow("bitmap: height of 2 billion") << bitmap(8, 0x7FFFFFFF, 4);
    QTest::newRow("bitmap: lowest height") << bitmap(8, 0x80000000, 4);
    QTest::newRow("bitmap: no height") << bitmap(8, 0, 4);
    QTest::newRow("bitmap: no depth") << bitmap(14, 0, 2);
    QTest::newRow("bitmap: deeper than its pixels") << bitmap(14, 32, 2);
    QTest::newRow("bitmap: compressed") << bitmap(16, 1, 4);
    QTest::newRow("bitmap: another header") << bitmap(0, 124, 4);
    // Each damaged PNG would count as the smaller picture if its header were believed.
    const QSize most(0, 0); // 256 or more
    QTest::newRow("PNG: the largest is damaged") << iconFile({pngIcon({64, 64}), damagedPngIcon({400, 300}, most)});
    QTest::newRow("PNG: damaged, listed as large as the whole one") << iconFile({pngIcon({64, 64}), damagedPngIcon({64, 64}, {64, 64})});
    QTest::newRow("PNG: damaged, listed as 256 or more") << iconFile({{pngOf(iconPicture({400, 300})), most}, damagedPngIcon({300, 300}, most)});
    QTest::newRow("PNG: all damaged") << iconFile({damagedPngIcon({64, 64}, {64, 64}), damagedPngIcon({16, 16}, {16, 16})});
    const Icon noise{QByteArray(4096, '\xAA'), {16, 16}};
    QTest::newRow("a small picture that doesn't say its size") << iconFile({bitmapIcon({48, 48}), noise});
    QTest::newRow("16 bits beside 8 bits") << iconFile({bitmapIcon({32, 32}, 8), bitmapIcon({32, 32}, 16)});
    QTest::newRow("noise") << iconFile({{QByteArray(4096, '\xAA'), {256, 256}}});
}

// The photo, the thumbnail and the reading functions themselves all refuse it, and the decoder says so instead of ending early.
void FormatTests::testDamagedIcon() {
    QFETCH(QByteArray, bytes);
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("damaged.ico"));
    QVERIFY(writeFile(path, bytes));
    const auto photo = decodePhoto(path);
    const auto thumbnail = decodeThumbnail(path);
    QVERIFY(photo.second.isNull() && thumbnail.second.isNull());
    QCOMPARE(photo.first.value("phase").toString(), QStringLiteral("error"));
    QCOMPARE(thumbnail.first.value("phase").toString(), QStringLiteral("error"));
    const QString error = photo.first.value("error").toString(); // the viewer turns it into "It may be damaged"
    QVERIFY2(error.contains("alpha supports"), qPrintable(error));
    QVERIFY(readDirectly(path).isNull());
    const glancelot::MetadataRecord record = infoAfter(path, photo.first);
    QVERIFY(record.valid); // the name and the file size
    QCOMPARE(record.fileFormat, QString());
    QVERIFY(record.displayWidth <= 0 && record.displayHeight <= 0);
}

void FormatTests::testIconWithDamagedHeader_data() {
    QTest::addColumn<int>("first");
    QTest::addColumn<int>("end");
    QTest::newRow("signature") << 0 << 8;
    QTest::newRow("length") << 8 << 12; // the checksum doesn't cover it
    QTest::newRow("kind") << 12 << 16;
    QTest::newRow("size and colours") << 16 << 29;
    QTest::newRow("checksum") << 29 << 33;
}

// Any wrong byte in the header of a PNG picture is noticed. If the directory lists the picture as the largest, no smaller one
// takes its place. If it lists it as a smaller one, the largest is still shown. Without its signature nothing says that it is
// a PNG, and the file is refused, as for any picture that doesn't say its size.
void FormatTests::testIconWithDamagedHeader() {
    QFETCH(int, first);
    QFETCH(int, end);
    const auto chosen = [](const QList<Icon>& pictures) {
        QByteArray bytes = iconFile(pictures);
        QBuffer file(&bytes);
        const auto picture = file.open(QIODevice::ReadOnly) ? glancelot::detail::largestIconPicture(file) : std::nullopt;
        return picture ? picture->bytes : QByteArray();
    };
    const Icon little = pngIcon({16, 16}), middle = bitmapIcon({48, 48}), large{pngOf(iconPicture({300, 200})), {0, 200}};
    const QByteArray shown = chosen({middle});
    QVERIFY(!shown.isEmpty() && chosen({little, middle}) == shown && chosen({large, middle}) == chosen({large}));
    for (const Icon& picture : {little, large}) {
        const QByteArray expected = picture.data == little.data && first >= 8 ? shown : QByteArray();
        for (int at = first; at < end; ++at)
            for (const int change : {0x01, 0x80, 0xFF}) {
                Icon damaged = picture;
                damaged.data[at] = char(uchar(damaged.data[at]) ^ change);
                QVERIFY2(chosen({damaged, middle}) == expected && chosen({middle, damaged}) == expected,
                         qPrintable(QStringLiteral("%1 picture, byte %2, change %3").arg(QString(expected.isEmpty() ? "no" : "a whole")).arg(at).arg(change)));
            }
    }
}

// Everything that shows the icon takes the whole picture, wherever the damaged one stands in the file.
void FormatTests::testIconWithDamagedSmallerPicture() {
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("smaller.ico"));
    const QImage largest = iconPicture({256, 256});
    const Icon whole = pngIcon({256, 256}), damaged = damagedPngIcon({16, 16}, {16, 16});
    for (const QList<Icon>& pictures : {QList<Icon>{whole, damaged}, QList<Icon>{damaged, whole}}) {
        QVERIFY(writeFile(path, iconFile(pictures)));
        const auto photo = decodePhoto(path), step = decodePhoto(path, {"--tier", "fit", "--edge", "1024"});
        QVERIFY2(!photo.second.isNull(), qPrintable(photo.first.value("error").toString()));
        QCOMPARE(firstDifference(photo.second, largest), QString());
        QCOMPARE(firstDifference(step.second, largest), QString());
        QCOMPARE(firstDifference(readDirectly(path), largest), QString());
        const QImage thumbnail = decodeThumbnail(path).second;
        QCOMPARE(thumbnail.size(), QSize(64, 64));
        QVERIFY(qAbs(qRed(thumbnail.pixel(60, 30)) - qRed(largest.pixel(242, 122))) < 8);
        const glancelot::MetadataRecord record = infoAfter(path, photo.first);
        QCOMPARE(QSize(record.displayWidth, record.displayHeight), QSize(256, 256));
        QCOMPARE(record.fileFormat, QStringLiteral("ICO"));
        glancelot::AnimationController controller;
        QSignalSpy loaded(&controller, &glancelot::AnimationController::loaded);
        controller.load(path, 1);
        QTRY_COMPARE_WITH_TIMEOUT(loaded.count(), 1, 10000);
        QVERIFY(!controller.isActive());
    }
}

// Each length of a small file, and each byte of it changed: a picture or none, always of the size that was announced.
void FormatTests::testIconCutAnywhere() {
    const QByteArray good = iconFile({bitmapIcon({5, 3}, 4), pngIcon({9, 7}), bitmapIcon({12, 10}, 1)});
    const auto check = [](QByteArray bytes) {
        QBuffer file(&bytes);
        QImageReader reader;
        if (!file.open(QIODevice::ReadOnly) || !glancelot::detail::selectFormat(reader, file)) return true;
        const QSize size = reader.size();
        const QImage image = glancelot::detail::readImage(reader);
        return image.isNull() || image.size() == size;
    };
    for (qsizetype length = 0; length < good.size(); ++length) {
        QVERIFY2(check(good.first(length)), qPrintable(QString::number(length)));
        QByteArray start = good.first(length);
        QBuffer file(&start);
        QImageReader reader;
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY2(!glancelot::detail::selectFormat(reader, file), qPrintable(QString::number(length))); // the largest picture is the last
    }
    for (qsizetype at = 0; at < good.size(); ++at)
        for (const char value : {'\0', '\x01', '\x7F', '\x80', '\xFF'}) {
            QByteArray bytes = good;
            bytes[at] = value;
            QVERIFY2(check(bytes), qPrintable(QString::number(at)));
        }
}

void FormatTests::testCutShortIcon_data() {
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<bool>("decode"); // in the decoder too, which takes a process for each file
    const Icon whole = bitmapIcon({32, 32});
    const auto rows = [](const char* name, const Icon& other, const Icon& cut) {
        const QByteArray bytes = iconFile({other, cut});
        const qsizetype start = bytes.size() - cut.data.size();
        for (const bool first : {false, true}) {
            QByteArray file = bytes; // the cut picture is the last in the file, and the first or last in its directory
            if (first) file.replace(6, 32, bytes.mid(22, 16) + bytes.mid(6, 16));
            const char* place = first ? "first" : "last";
            QTest::addRow("%s, %s, without its end", name, place) << file.chopped(100) << true;
            QTest::addRow("%s, %s, header only", name, place) << file.first(start + 40) << false;
            QTest::addRow("%s, %s, part of its header", name, place) << file.first(start + 20) << false;
        }
    };
    // The directory gives them as smaller than the whole picture, or as no larger.
    rows("8 bits", whole, {iconBitmap(iconPicture({48, 48}, 8), 8), {16, 16}, 8});
    rows("32 bits", whole, {iconBitmap(iconPicture({48, 48}), 32), {16, 16}});
    rows("PNG", whole, {pngOf(iconPicture({48, 48})), {16, 16}});
    rows("PNG of 400 by 300", pngIcon({256, 256}), {pngOf(iconPicture({400, 300})), {256, 256}});
    rows("same size, more colours", bitmapIcon({32, 32}, 4), whole);
}

// The largest picture is known by its own header, and no other one takes its place.
void FormatTests::testCutShortIcon() {
    QFETCH(QByteArray, bytes);
    QFETCH(bool, decode);
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("short.ico"));
    QVERIFY(writeFile(path, bytes));
    const QImage shown = readDirectly(path);
    QVERIFY2(shown.isNull(), qPrintable(QStringLiteral("%1 by %2").arg(shown.width()).arg(shown.height())));
    if (!decode) return;
    const auto photo = decodePhoto(path);
    const glancelot::MetadataRecord record = infoAfter(path, photo.first);
    QVERIFY(record.displayWidth <= 0 && record.displayHeight <= 0);
    QVERIFY(photo.second.isNull() && !photo.first.value("error").toString().isEmpty());
    QVERIFY(decodeThumbnail(path).second.isNull());
}

namespace {
// A file that another program makes shorter after some reads.
class ShrinkingFile final : public QBuffer {
public:
    ShrinkingFile(const QByteArray& bytes, int reads, qint64 end) : m_reads(reads), m_end(end) {
        setData(bytes);
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    qint64 size() const override { return m_reads < 0 ? (std::min)(m_end, QBuffer::size()) : QBuffer::size(); }

protected:
    qint64 readData(char* data, qint64 most) override {
        --m_reads;
        return m_reads < 0 && pos() >= m_end ? 0 : QBuffer::readData(data, m_reads < 0 ? (std::min)(most, m_end - pos()) : most);
    }

private:
    int m_reads;
    qint64 m_end;
};
} // namespace

// The whole picture or none.
void FormatTests::testIconThatChangesWhileItIsRead() {
    for (const Icon& largest : {bitmapIcon({48, 48}, 8), bitmapIcon({48, 48}), pngIcon({48, 48}), pngIcon({300, 200})}) {
        const QByteArray bytes = iconFile({bitmapIcon({16, 16}), largest});
        QByteArray copy = bytes;
        QBuffer whole(&copy);
        QVERIFY(whole.open(QIODevice::ReadOnly));
        const auto expected = glancelot::detail::largestIconPicture(whole);
        QVERIFY(expected);
        const qint64 start = bytes.size() - largest.data.size();
        int refused = 0;
        for (int reads = 0; reads < 10; ++reads)
            for (const qint64 end : {qint64(0), qint64(5), qint64(30), start, start + 20, start + 40, start + 60, bytes.size() - 1}) {
                ShrinkingFile file(bytes, reads, end);
                const auto picture = glancelot::detail::largestIconPicture(file);
                refused += !picture;
                QVERIFY2(!picture || (picture->format == expected->format && picture->bytes == expected->bytes),
                         qPrintable(QStringLiteral("%1 reads, then %2 bytes").arg(reads).arg(end)));
            }
        QVERIFY(refused > 0 && refused < 80); // it changed in time, and too late
    }
}

namespace {
// A file that another program replaces with one of the same size after some reads.
class ReplacedFile final : public QBuffer {
public:
    ReplacedFile(const QByteArray& before, const QByteArray& after, int reads) : m_after(after), m_reads(reads) {
        setData(before);
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    int reads() const { return m_done; }

protected:
    qint64 readData(char* data, qint64 most) override {
        if (most <= 0 || m_done++ < m_reads) return QBuffer::readData(data, most);
        const QByteArray part = m_after.mid(pos(), most);
        std::memcpy(data, part.constData(), size_t(part.size()));
        return part.size();
    }

private:
    QByteArray m_after;
    int m_reads, m_done = 0;
};
} // namespace

// Two pictures change places, and the directory says the same as before. The larger one is shown or none, never the smaller
// one, and never the size of one with the pixels of the other.
void FormatTests::testIconReplacedWhileItIsRead() {
    const std::pair<Icon, Icon> pairs[]{{bitmapIcon({48, 48}), bitmapIcon({16, 16})}, {bitmapIcon({48, 48}, 8), bitmapIcon({16, 16}, 8)},
                                        {pngIcon({200, 100}), pngIcon({50, 25})}, {pngIcon({400, 300}), pngIcon({40, 30})}};
    for (auto [larger, smaller] : pairs) {
        QVERIFY(smaller.data.size() < larger.data.size());
        smaller.data.append(QByteArray(larger.data.size() - smaller.data.size(), '\0'));
        larger.listed = smaller.listed = {};
        const QByteArray one = iconFile({larger, smaller}), other = iconFile({smaller, larger});
        for (const auto& [before, after] : {std::pair{one, other}, std::pair{other, one}}) {
            ReplacedFile whole(before, after, 1000);
            const auto expected = glancelot::detail::largestIconPicture(whole);
            QVERIFY(expected);
            const int all = whole.reads();
            QVERIFY(all > 1 && all < 1000);
            for (int reads = 0; reads <= all; ++reads) {
                ReplacedFile file(before, after, reads);
                const auto picture = glancelot::detail::largestIconPicture(file);
                const QString place = QStringLiteral("picture of %1 bytes, %2 of %3 reads").arg(expected->bytes.size()).arg(reads).arg(all);
                QVERIFY2(!picture || (picture->format == expected->format && picture->bytes == expected->bytes), qPrintable(place));
                if (reads == 0 || reads == all) QVERIFY2(picture, qPrintable(place)); // one whole file or the other
                if (reads == all - 1) QVERIFY2(!picture, qPrintable(place)); // the sizes come from one, the pixels from the other
            }
        }
    }
}

// An orientation in the EXIF data of a PNG picture means nothing in an icon, whatever the picture's size.
void FormatTests::testIconIsNeverTurned() {
    QByteArray chunk("eXIfMM\0*\0\0\0\x08\0\x01\x01\x12\0\x03\0\0\0\x01\0\x06\0\0\0\0\0\0", 30);
    QByteArray length(4, '\0'), check(4, '\0');
    qToBigEndian<quint32>(chunk.size() - 4, length.data());
    qToBigEndian<quint32>(pngChecksum(chunk), check.data());
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("turned.ico"));
    for (const QSize size : {QSize(200, 100), QSize(300, 150)}) {
        const QByteArray plain = pngOf(iconPicture(size)), end = plain.last(12);
        for (const QByteArray& png : {plain.first(33) + length + chunk + check + plain.sliced(33), plain.chopped(12) + length + chunk + check + end}) {
            const QByteArray bytes = iconFile({{png, size}});
            QVERIFY(writeFile(path, bytes));
            QCOMPARE(firstDifference(decodePhoto(path).second, iconPicture(size)), QString());
            const QSize thumbnail = decodeThumbnail(path).second.size();
            QVERIFY(thumbnail.width() == 2 * thumbnail.height());
            const glancelot::MetadataRecord record = infoAfter(path, decodePhoto(path).first);
            QCOMPARE(QSize(record.displayWidth, record.displayHeight), size);
            QCOMPARE(record.orientationCode, 1);
            QByteArray copy = bytes;
            QBuffer file(&copy);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto picture = glancelot::detail::largestIconPicture(file);
            QVERIFY(picture && !picture->bytes.contains("eXIf")); // no reader can turn it
        }
    }
}

void FormatTests::testIconLimits() {
    const auto opens = [](QByteArray bytes) {
        QBuffer file(&bytes);
        return file.open(QIODevice::ReadOnly) && glancelot::detail::largestIconPicture(file).has_value();
    };
    const Icon tiny = bitmapIcon({2, 2}, 1);
    QVERIFY(opens(iconFile(QList<Icon>(1024, tiny))));
    QVERIFY(!opens(iconFile(QList<Icon>(1025, tiny))));
    Icon padded = pngIcon({300, 300});
    padded.data.resize(16 << 20, '\0');
    QVERIFY(opens(iconFile({padded})));
    padded.data.append('\0');
    QVERIFY(!opens(iconFile({tiny, padded})));
}

// The file is whole, but not the pixels of its largest picture.
void FormatTests::testIconWithDamagedPixels() {
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("pixels.ico"));
    for (const QSize size : {QSize(64, 64), QSize(300, 300)}) {
        Icon damaged = pngIcon(size);
        const qsizetype middle = damaged.data.indexOf("IDAT") + 44;
        damaged.data[middle] = char(damaged.data[middle] ^ 0x55);
        QVERIFY(writeFile(path, iconFile({bitmapIcon({16, 16}), damaged})));
        const auto photo = decodePhoto(path);
        QVERIFY2(photo.second.isNull(), qPrintable(QStringLiteral("%1 by %2").arg(photo.second.width()).arg(photo.second.height())));
        const QString error = photo.first.value("error").toString();
        QVERIFY2(error.startsWith("Image decode failed"), qPrintable(error)); // "This photo is damaged or incomplete"
        QVERIFY(decodeThumbnail(path).second.isNull());
        QVERIFY(readDirectly(path).isNull());
    }
}

void FormatTests::testCutShortBitmap_data() {
    QTest::addColumn<QByteArray>("bytes");
    QImage picture(100, 80, QImage::Format_RGB32);
    picture.fill(QColor(200, 100, 50));
    QImage grey(100, 80, QImage::Format_Indexed8);
    for (int i = 0; i < 256; ++i) grey.setColor(i, qRgb(i, i, i));
    grey.fill(200);
    const auto bitmap = [](const QImage& image) {
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "BMP");
        return bytes;
    };
    const QByteArray color = bitmap(picture), indexed = bitmap(grey);
    QTest::newRow("24 bits") << color.first(color.size() / 2);
    QTest::newRow("8 bits") << indexed.first(indexed.size() * 3 / 4);
    const QByteArray mono = bitmap(picture.convertToFormat(QImage::Format_Mono));
    QTest::newRow("1 bit") << mono.first(mono.size() / 2);

    // 32 bits with an alpha mask but no word about it in the compression field.
    QByteArray alpha = color.first(54);
    alpha.insert(54, QByteArray(84, '\0'));
    put<quint32>(alpha, 10, 138);
    put<quint32>(alpha, 14, 124);
    put<quint16>(alpha, 28, 32);
    put<quint32>(alpha, 34, 0);
    put<quint32>(alpha, 54, 0xFF0000);
    put<quint32>(alpha, 58, 0xFF00);
    put<quint32>(alpha, 62, 0xFF);
    put<quint32>(alpha, 66, 0xFF000000);
    QTest::newRow("32 bits with alpha") << alpha + QByteArray(100 * 4 * 40, '\x90');

    // Run-length: each row holds five pixels and skips the rest, and the last rows are missing.
    QByteArray runs = indexed.first(qFromLittleEndian<quint32>(indexed.constData() + 10));
    put<quint32>(runs, 30, 1);
    for (int y = 0; y < 40; ++y) runs += QByteArray("\x05\x01\0\0", 4);
    put<quint32>(runs, 34, quint32(runs.size() - qFromLittleEndian<quint32>(runs.constData() + 10)));
    QTest::newRow("run-length, 8 bits") << runs + QByteArray("\0\x01", 2);
}

// The part of the picture that the file lacks is empty each time, whatever pictures were shown before it.
void FormatTests::testCutShortBitmap() {
    QFETCH(QByteArray, bytes);
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("short.bmp"));
    QVERIFY(writeFile(path, bytes));
    const QImage first = readDirectly(path);
    QCOMPARE(first.size(), QSize(100, 80));
    for (int x = 50; x < 100; ++x) // the top row comes last in the file
        QCOMPARE(first.depth() == 32 ? first.pixel(x, 0) & 0xFFFFFF : uint(first.pixelIndex(x, 0)), 0u);
    for (const int value : {0x55, 0xAA, 0x33}) {
        for (int round = 0; round < 4; ++round) {
            QList<QImage> others;
            for (int i = 0; i < 24; ++i) {
                others.append(QImage(first.size(), first.format()));
                std::memset(others.last().bits(), value, size_t(others.last().sizeInBytes()));
            }
            others.clear();
            QCOMPARE(readDirectly(path), first);
        }
    }
    QCOMPARE(decodePhoto(path).second, first.convertToFormat(QImage::Format_RGBA8888));
}

void FormatTests::testBitmapOverSizeLimit() {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImage picture(10, 10, QImage::Format_RGB32);
    picture.fill(Qt::red);
    QVERIFY(picture.save(&buffer, "BMP"));
    put<quint32>(bytes, 18, 10000);
    put<quint32>(bytes, 22, 10000);
    const QString path = QDir(m_tempDir->path()).filePath(QStringLiteral("size.bmp"));
    QVERIFY(writeFile(path, bytes));
    QCOMPARE(decodePhoto(path).first.value("error").toString(), QStringLiteral("Image exceeds the 256 MiB decoded-image limit."));
    QCOMPARE(decodeThumbnail(path).first.value("error").toString(), QStringLiteral("Invalid or unsupported image dimensions."));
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

