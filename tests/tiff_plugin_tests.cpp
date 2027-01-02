// The TIFF plugin that the build makes (cmake/TiffPlugin.cmake): it is the one that loads, in this process and in the
// decoder, and it reads the usual kinds of TIFF. The files are generated.
#include <QtTest>
#include <QBuffer>
#include <QDir>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibraryInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QtEndian>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
// Baseline little-endian TIFF with one strip.
struct Tiff {
    quint32 width, height;
    quint16 compression = 1, photometric = 2, bits = 8, samples = 3;
    QByteArray data;
    QList<quint16> subsampling;

    QByteArray bytes() const {
        QByteArray out;
        const auto u16 = [&](quint32 v) { const quint16 le = qToLittleEndian(quint16(v)); out.append(reinterpret_cast<const char*>(&le), 2); };
        const auto u32 = [&](quint32 v) { const quint32 le = qToLittleEndian(v); out.append(reinterpret_cast<const char*>(&le), 4); };
        const auto entry = [&](quint16 tag, quint32 value) { u16(tag); u16(4); u32(1); u32(value); };       // LONG
        const auto shortEntry = [&](quint16 tag, quint16 value) { u16(tag); u16(3); u32(1); u16(value); u16(0); };
        const quint16 entries = subsampling.isEmpty() ? 10 : 11;
        const quint32 bitsAt = 8 + 2 + entries * 12 + 4, dataAt = bitsAt + 8;
        out.append("II", 2); u16(42); u32(8);
        u16(entries);
        entry(256, width);
        entry(257, height);
        if (samples == 1) shortEntry(258, bits);
        else { u16(258); u16(3); u32(samples); u32(bitsAt); }
        shortEntry(259, compression);
        shortEntry(262, photometric);
        entry(273, dataAt);
        shortEntry(277, samples);
        entry(278, height);
        entry(279, quint32(data.size()));
        shortEntry(284, 1);
        if (!subsampling.isEmpty()) { u16(530); u16(3); u32(2); u16(subsampling[0]); u16(subsampling[1]); }
        u32(0);
        for (int i = 0; i < 4; ++i) u16(bits);
        return out + data;
    }
};

QByteArray ramp(int size) {
    QByteArray out(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i) out[i] = char(i * 37 + i / 7);
    return out;
}

QByteArray packBits(const QByteArray& data) { // literal runs only
    QByteArray out;
    for (qsizetype at = 0; at < data.size(); at += 128) {
        const QByteArray run = data.mid(at, 128);
        out += char(run.size() - 1) + run;
    }
    return out;
}

QImage read(QByteArray bytes) {
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    return reader.format() == "tiff" ? reader.read() : QImage();
}
} // namespace

class TiffPluginTests final : public QObject {
    Q_OBJECT
private slots:
    void pluginComesFromTheBuild();
    void rgb_data();
    void rgb();
    void ink();
    void writtenFilesReadBack_data();
    void writtenFilesReadBack();
    void decoderChecksTheSampledSize_data();
    void decoderChecksTheSampledSize();
};

void TiffPluginTests::pluginComesFromTheBuild() {
    const QString folder = QDir(QStringLiteral(GLANCELOT_PLUGIN_ROOT)).canonicalPath();
    QVERIFY(!folder.isEmpty());
    QCOMPARE(QDir(QLibraryInfo::path(QLibraryInfo::PluginsPath)).canonicalPath(), folder);
    QVERIFY(!read(Tiff{.width = 2, .height = 2, .data = ramp(12)}.bytes()).isNull()); // loads the plugin
    QString loaded;
#ifdef Q_OS_WIN
    HMODULE module = GetModuleHandleW(L"qtiff.dll");
    if (!module) module = GetModuleHandleW(L"qtiffd.dll");
    wchar_t path[4096]{};
    if (module && GetModuleFileNameW(module, path, 4096)) loaded = QString::fromWCharArray(path);
#else
    QFile maps(QStringLiteral("/proc/self/maps"));
    QVERIFY(maps.open(QIODevice::ReadOnly));
    for (const QByteArray& line : maps.readAll().split('\n'))
        if (line.endsWith("/libqtiff.so")) loaded = QString::fromLocal8Bit(line.mid(line.indexOf('/')));
#endif
    QCOMPARE(QFileInfo(loaded).canonicalPath(), folder + QStringLiteral("/imageformats"));
}

void TiffPluginTests::rgb_data() {
    QTest::addColumn<int>("compression");
    QTest::newRow("none") << 1;
    QTest::newRow("ZIP") << 8;
    QTest::newRow("PackBits") << 32773;
}

void TiffPluginTests::rgb() {
    QFETCH(int, compression);
    const int width = 61, height = 23;
    const QByteArray pixels = ramp(width * height * 3);
    const QByteArray data = compression == 8 ? qCompress(pixels).mid(4) : compression == 32773 ? packBits(pixels) : pixels;
    const QImage image = read(Tiff{.width = width, .height = height, .compression = quint16(compression), .data = data}.bytes());
    QCOMPARE(image.size(), QSize(width, height));
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const auto* p = reinterpret_cast<const uchar*>(pixels.constData()) + (y * width + x) * 3;
            QCOMPARE(image.pixel(x, y), qRgb(p[0], p[1], p[2]));
        }
}

void TiffPluginTests::ink() {
    const QImage image = read(Tiff{.width = 2, .height = 1, .photometric = 5, .samples = 4, .data = QByteArray::fromHex("00000000ff000000")}.bytes());
    QCOMPARE(image.size(), QSize(2, 1));
    QCOMPARE(image.format(), QImage::Format_CMYK8888);
    QCOMPARE(QByteArray(image.constScanLine(0) ? reinterpret_cast<const char*>(image.constScanLine(0)) : "", 8), QByteArray::fromHex("00000000ff000000"));
}

void TiffPluginTests::writtenFilesReadBack_data() {
    QTest::addColumn<QImage::Format>("format");
    QTest::addColumn<int>("compression"); // 1 is LZW in Qt's TIFF writer
    for (const auto& [name, format] : {std::pair{"colour", QImage::Format_RGB32}, std::pair{"alpha", QImage::Format_ARGB32_Premultiplied},
                                       std::pair{"8-bit grey", QImage::Format_Grayscale8}, std::pair{"16-bit grey", QImage::Format_Grayscale16},
                                       std::pair{"16-bit colour", QImage::Format_RGBX64}, std::pair{"black and white", QImage::Format_Mono}})
        for (int compression : {0, 1})
            QTest::addRow("%s, %s", name, compression ? "LZW" : "none") << format << compression;
}

void TiffPluginTests::writtenFilesReadBack() {
    QFETCH(QImage::Format, format);
    QFETCH(int, compression);
    QImage source(97, 41, QImage::Format_RGBA64);
    for (int y = 0; y < source.height(); ++y)
        for (int x = 0; x < source.width(); ++x)
            source.setPixelColor(x, y, QColor::fromRgba64(quint16(x * 673), quint16(y * 1597), quint16((x * y) * 16), quint16(65535 - x * 300)));
    source = source.convertToFormat(format);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, "tiff");
    writer.setCompression(compression);
    QVERIFY2(writer.write(source), qPrintable(writer.errorString()));
    const QImage image = read(bytes);
    QVERIFY(!image.isNull());
    QCOMPARE(image.depth(), source.depth());
    QCOMPARE(image.convertToFormat(QImage::Format_RGBA64), source.convertToFormat(QImage::Format_RGBA64));
}

void TiffPluginTests::decoderChecksTheSampledSize_data() {
    QTest::addColumn<int>("width");
    QTest::addColumn<bool>("readable");
    QTest::newRow("one whole block") << 4 << true;
    QTest::newRow("less than a block") << 2 << false;
}

// YCbCr with one colour sample for each 4x2 block. The decoder runs in its own process, with a time limit.
void TiffPluginTests::decoderChecksTheSampledSize() {
    QFETCH(int, width);
    QFETCH(bool, readable);
    QTemporaryDir folder;
    const QString path = folder.filePath(QStringLiteral("sampled.tif"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(Tiff{.width = quint32(width), .height = 2, .photometric = 6, .data = ramp(10), .subsampling = {4, 2}}.bytes());
    file.close();
    QProcess decoder;
    decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {QStringLiteral("--thumbnail-server")});
    QVERIFY(decoder.waitForStarted(10000));
    decoder.write(QJsonDocument(QJsonObject{{"id", 1}, {"path", path}, {"edge", 64}}).toJson(QJsonDocument::Compact) + '\n');
    decoder.closeWriteChannel();
    QVERIFY(decoder.waitForFinished(20000));
    QCOMPARE(decoder.exitStatus(), QProcess::NormalExit);
    QCOMPARE(decoder.exitCode(), 0);
    const QJsonObject reply = QJsonDocument::fromJson(decoder.readLine()).object();
    QCOMPARE(reply.value("id").toInt(), 1);
    QCOMPARE(reply.value("phase").toString(), readable ? QStringLiteral("thumb") : QStringLiteral("error"));
    if (readable) {
        QCOMPARE(reply.value("width").toInt(), width);
        QCOMPARE(reply.value("height").toInt(), 2);
    }
}

QTEST_GUILESS_MAIN(TiffPluginTests)
#include "tiff_plugin_tests.moc"
