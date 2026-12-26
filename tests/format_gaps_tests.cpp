// FORMAT-GAPS: PNG files are turned as JPEG files are, BMP files may have their top row first, and CMYK becomes sRGB.
// tests/format_fixture_tests.cpp decodes whole files of these kinds, with the pixels to expect from elsewhere.
#include <QtTest>
#include <QBuffer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtEndian>
#include "glancelot/animation_controller.hpp"
#include "metadata_payload.hpp"
#include "../src/worker/picture_reader.hpp"

using namespace glancelot;

namespace {
constexpr int kDeadline = 20000;

QByteArray number(quint32 value, int bytes, bool big) {
    QByteArray out;
    for (int n = 0; n < bytes; ++n) out += char(value >> 8 * (big ? bytes - 1 - n : n));
    return out;
}

// No two rows or columns are alike, and few pixels.
QImage scene(QSize size, QImage::Format format = QImage::Format_RGB32) {
    QImage image(size, QImage::Format_ARGB32);
    for (int y = 0; y < size.height(); ++y)
        for (int x = 0; x < size.width(); ++x) image.setPixel(x, y, qRgba((x * 23 + y * 3) % 256, (y * 37 + 20) % 256, (x * y * 5) % 256, format == QImage::Format_ARGB32 && x % 3 == 0 ? 0 : 255));
    return image.convertToFormat(format, Qt::ThresholdDither);
}

QByteArray saved(const QImage& image, const char* format) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    return image.save(&buffer, format, 100) ? bytes : QByteArray();
}

struct Read {
    QImage image;
    QSize size;
    QImageIOHandler::Transformations turns;
    detail::PictureFacts facts = {};
};

Read read(QByteArray bytes, QSize scaled = {}, bool turn = true) {
    QBuffer source(&bytes);
    source.open(QIODevice::ReadOnly);
    QImageReader reader;
    reader.setAutoTransform(turn);
    if (!detail::selectFormat(reader, source)) return {};
    Read result;
    result.size = reader.size();
    result.turns = detail::transformation(reader);
    result.facts = detail::factsOf(reader);
    if (scaled.isValid()) reader.setScaledSize(scaled);
    result.image = detail::readImage(reader);
    return result;
}

QString difference(const QImage& shown, const QImage& expected, int tolerance = 0) {
    if (shown.size() != expected.size()) return QStringLiteral("%1 by %2 pixels").arg(shown.width()).arg(shown.height());
    for (int y = 0; y < shown.height(); ++y)
        for (int x = 0; x < shown.width(); ++x) {
            const QRgb a = shown.pixel(x, y), b = expected.pixel(x, y);
            if (qMax(qMax(qAbs(qRed(a) - qRed(b)), qAbs(qGreen(a) - qGreen(b))), qMax(qAbs(qBlue(a) - qBlue(b)), qAbs(qAlpha(a) - qAlpha(b)))) > tolerance)
                return QStringLiteral("pixel %1, %2 is %3, not %4").arg(x).arg(y).arg(a, 8, 16).arg(b, 8, 16);
        }
    return {};
}

// What the EXIF standard asks for, pixel by pixel.
QImage turned(const QImage& stored, int orientation) {
    const int right = stored.width() - 1, bottom = stored.height() - 1;
    QImage out(orientation > 4 ? stored.size().transposed() : stored.size(), QImage::Format_ARGB32);
    for (int y = 0; y < out.height(); ++y)
        for (int x = 0; x < out.width(); ++x) {
            const QPoint from[] = {{x, y}, {right - x, y}, {right - x, bottom - y}, {x, bottom - y}, {y, x}, {y, bottom - x}, {right - y, bottom - x}, {right - y, x}};
            out.setPixel(x, y, stored.pixel(from[orientation - 1]));
        }
    return out;
}

struct Entry { quint32 tag = 0x112, type = 3, count = 1, value = 6; };

QByteArray exif(const QList<Entry>& entries, bool big = true, const QList<Entry>& second = {}) {
    const auto directory = [&](const QList<Entry>& list, quint32 next) {
        QByteArray out = number(quint32(list.size()), 2, big);
        for (const Entry& entry : list) out += number(entry.tag, 2, big) + number(entry.type, 2, big) + number(entry.count, 4, big)
                                               + (entry.type == 3 ? number(entry.value, 2, big) + number(0, 2, big) : number(entry.value, 4, big));
        return out + number(next, 4, big);
    };
    const QByteArray header = (big ? "MM" : "II") + number(42, 2, big) + number(8, 4, big);
    return header + directory(entries, second.isEmpty() ? 0 : quint32(8 + 2 + entries.size() * 12 + 4)) + (second.isEmpty() ? QByteArray() : directory(second, 0));
}

QByteArray jpegWith(const QImage& image, const QByteArray& exif) {
    const QByteArray data = QByteArray("Exif\0\0", 6) + exif;
    return saved(image, "jpg").insert(2, "\xFF\xE1" + number(quint32(data.size() + 2), 2, true) + data);
}

QByteArray pngChunk(const QByteArray& name, const QByteArray& data) {
    quint32 crc = 0xFFFFFFFF;
    for (const char c : name + data) {
        crc ^= uchar(c);
        for (int bit = 0; bit < 8; ++bit) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320 : 0);
    }
    return number(quint32(data.size()), 4, true) + name + data + number(~crc, 4, true);
}

// The chunks go behind the header, or behind the pixels.
QByteArray pngWith(const QImage& image, const QByteArray& chunks, bool atEnd = false) {
    QByteArray png = saved(image, "png");
    return png.insert(atEnd ? png.size() - 12 : 33, chunks);
}

// The same picture with its top row first.
QByteArray topRowFirst(QByteArray bmp, int height) {
    const int start = qFromLittleEndian<qint32>(bmp.constData() + 10), line = int(bmp.size() - start) / height;
    QByteArray rows;
    for (int y = height - 1; y >= 0; --y) rows += bmp.mid(start + y * line, line);
    return bmp.replace(start, rows.size(), rows).replace(22, 4, number(quint32(-height), 4, false));
}

// One page, with its data behind the directory: the entries for the place of the data, 273 and 324, name the first byte.
QByteArray tiff(const QList<Entry>& entries, const QByteArray& data, bool big = false, bool wide = false) {
    const int size = wide ? 8 : 4;
    const auto offset = [&](quint32 value) { return big ? QByteArray(size - 4, '\0') + number(value, 4, big) : number(value, 4, big) + QByteArray(size - 4, '\0'); };
    const quint32 lists = quint32((wide ? 16 + 8 : 8 + 2) + entries.size() * (4 + 2 * size) + size); // of 64 bytes each, for values with a count
    QByteArray out = (big ? "MM" : "II") + (wide ? number(43, 2, big) + number(8, 2, big) + number(0, 2, big) : number(42, 2, big)) + offset(wide ? 16 : 8), behind;
    out += wide ? offset(quint32(entries.size())) : number(quint32(entries.size()), 2, big);
    for (const Entry& entry : entries) {
        const int bytes = entry.type == 3 ? 2 : 4;
        const QByteArray value = number(entry.tag == 273 || entry.tag == 324 ? lists + 64 * quint32(entries.size()) + entry.value : entry.value, bytes, big).repeated(entry.count);
        out += number(entry.tag, 2, big) + number(entry.type, 2, big) + offset(entry.count) + (value.size() <= size ? value.leftJustified(size, '\0') : offset(lists + quint32(behind.size())));
        behind += value.leftJustified(64, '\0');
    }
    return out + offset(0) + behind + data;
}

// Inks in tiles, and what they look like on white paper.
QImage inks(QSize size, QImage* shown = nullptr) {
    QImage ink(size, QImage::Format_CMYK8888);
    if (shown) *shown = QImage(size, QImage::Format_RGB32);
    for (int y = 0; y < size.height(); ++y)
        for (int x = 0; x < size.width(); ++x) {
            const int tile = x * 5 / size.width() + 5 * (y * 3 / size.height());
            const uchar values[] = {uchar(tile * 47 % 256), uchar(tile * 101 % 256), uchar(tile * 29 % 256), uchar(tile * 13 % 128)};
            std::copy(values, values + 4, ink.scanLine(y) + x * 4);
            const auto left = [&](int n) { return ((255 - values[n]) * (255 - values[3]) + 127) / 255; };
            if (shown) shown->setPixel(x, y, qRgb(left(0), left(1), left(2)));
        }
    return ink;
}
} // namespace

class FormatGapsTests final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void pngIsTurnedAsTheStandardSays_data();
    void pngIsTurnedAsTheStandardSays();
    void pngIsReadAsJpegIs_data();
    void pngIsReadAsJpegIs();
    void longPngIsTurned();
    void pngIsTurnedOnce();
    void infoSaysHowThePngIsTurned();
    void everyKindOfPngIsTurned_data();
    void everyKindOfPngIsTurned();
    void turnedPngIsScaledFirst();
    void topRowFirst_data();
    void topRowFirst();
    void topRowFirstCutOff();
    void heightsOutOfRange_data();
    void heightsOutOfRange();
    void inkIsScaled();
    void inkIsTurned();
    void inkWithAnotherProfile();
    void inkOnALatePage();
    void tiffRowsHoldEveryColour();
    void sixteenBitColourIsRead_data();
    void sixteenBitColourIsRead();
    void adobeMarkerIsFound_data();
    void adobeMarkerIsFound();
    void repeatedEntryGivesOnePicture();
    void tilesStartEmpty();
    void greyTilesStartEmpty();
    void paletteIsScaledInColour();
    void damagedFilesAreAnswered();

private:
    // The pictures of a file in a row of others.
    QList<QImage> repeated(const QByteArray& file, int edge = 256);
    // What one decoder process answers, in order: a picture or an error.
    QList<std::pair<QImage, QString>> thumbnails(const QList<QByteArray>& files, int edge);

    QTemporaryDir m_folder;
    const QImage m_picture = scene({12, 8});
};

void FormatGapsTests::initTestCase() {
    QVERIFY(m_folder.isValid());
    qputenv("GLANCELOT_CONFIG_DIR", m_folder.filePath("config").toUtf8());
}

QList<std::pair<QImage, QString>> FormatGapsTests::thumbnails(const QList<QByteArray>& files, int edge) {
    QProcess decoder;
    decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {QStringLiteral("--thumbnail-server")});
    for (qsizetype n = 0; n < files.size(); ++n) {
        QFile file(m_folder.filePath(QStringLiteral("file%1").arg(n)));
        if (!file.open(QIODevice::WriteOnly) || file.write(files[n]) != files[n].size()) return {};
        decoder.write(QJsonDocument(QJsonObject{{"id", int(n)}, {"path", file.fileName()}, {"edge", edge}}).toJson(QJsonDocument::Compact) + '\n');
    }
    decoder.closeWriteChannel();
    if (!decoder.waitForFinished(kDeadline)) {
        decoder.kill();
        decoder.waitForFinished(kDeadline);
        return {};
    }
    if (decoder.exitStatus() != QProcess::NormalExit || decoder.exitCode() != 0) return {};
    QList<std::pair<QImage, QString>> answers;
    while (decoder.canReadLine()) {
        const QJsonObject message = QJsonDocument::fromJson(decoder.readLine()).object();
        const QByteArray pixels = decoder.read(message.value("bytes").toInteger());
        const QSize size(message.value("width").toInt(), message.value("height").toInt());
        answers << std::pair(size.isEmpty() ? QImage() : QImage(reinterpret_cast<const uchar*>(pixels.constData()), size.width(), size.height(), size.width() * 4, QImage::Format_RGBA8888).copy(),
                             message.value("error").toString());
    }
    return answers;
}

QList<QImage> FormatGapsTests::repeated(const QByteArray& file, int edge) {
    QList<QByteArray> files;
    for (int n = 0; n < 24; ++n) {
        QImage other({64, 8 + n * 4}, n % 2 ? QImage::Format_RGB888 : QImage::Format_Grayscale8);
        other.fill(QColor::fromHsv(n * 15, 200, 100 + n * 6));
        files << file << saved(other, n % 3 ? "png" : "bmp") << saved(other, "tiff");
    }
    const auto answers = thumbnails(files, edge);
    QList<QImage> images;
    for (qsizetype n = 0; n < answers.size(); n += 3) images << answers[n].first;
    return answers.size() == files.size() ? images : QList<QImage>();
}

void FormatGapsTests::pngIsTurnedAsTheStandardSays_data() {
    QTest::addColumn<int>("orientation");
    QTest::addColumn<bool>("big");
    QTest::addColumn<bool>("atEnd");
    for (int orientation = 1; orientation <= 8; ++orientation)
        for (const bool big : {true, false})
            for (const bool atEnd : {true, false}) QTest::addRow("%d, %s, %s the pixels", orientation, big ? "MM" : "II", atEnd ? "behind" : "in front of") << orientation << big << atEnd;
}

void FormatGapsTests::pngIsTurnedAsTheStandardSays() {
    QFETCH(int, orientation);
    QFETCH(bool, big);
    QFETCH(bool, atEnd);
    const QByteArray png = pngWith(m_picture, pngChunk("eXIf", exif({{0x100, 4, 1, 77}, {0x112, 3, 1, quint32(orientation)}}, big)), atEnd);
    const Read shown = read(png);
    QCOMPARE(shown.size, m_picture.size()); // as stored, as for JPEG
    QCOMPARE(difference(shown.image, turned(m_picture, orientation)), QString());
    QCOMPARE(difference(read(png, {}, false).image, m_picture), QString());
}

void FormatGapsTests::pngIsReadAsJpegIs_data() {
    QTest::addColumn<QByteArray>("exif");
    QTest::addColumn<bool>("turns");
    for (int orientation = 1; orientation <= 8; ++orientation) QTest::addRow("%d", orientation) << exif({{0x112, 3, 1, quint32(orientation)}}) << (orientation > 1);
    QTest::newRow("0") << exif({{0x112, 3, 1, 0}}) << false;
    QTest::newRow("9") << exif({{0x112, 3, 1, 9}}) << false;
    QTest::newRow("another type") << exif({{0x112, 4, 1, 6}}, false) << false;
    QTest::newRow("two values") << exif({{0x112, 3, 2, 6}}) << false;
    QTest::newRow("no entries") << exif({}) << false;
    QTest::newRow("in the second directory") << exif({{0x100, 4, 1, 77}}, true, {Entry{}}) << true;
    QTest::newRow("in both directories") << exif({{0x112, 3, 1, 3}}, true, {Entry{}}) << true;
    QTest::newRow("cut off in the entry") << exif({Entry{}}).first(16) << false;
    QTest::newRow("cut off behind the entry") << exif({Entry{}}).first(22) << true;
    QTest::newRow("more entries than there are") << exif({{0x100, 4, 1, 77}}).replace(8, 2, "\xFF\xFF") << false;
    QTest::newRow("directory past the end") << exif({Entry{}}).replace(4, 4, "\x7F\xFF\xFF\xFF") << false;
    QTest::newRow("directory in the header") << exif({Entry{}}).replace(4, 4, QByteArray(4, '\0')) << false;
    QTest::newRow("no header") << QByteArray("something else, long enough") << false;
    QTest::newRow("empty") << QByteArray() << false;
}

// Qt reads the orientation of the JPEG file.
void FormatGapsTests::pngIsReadAsJpegIs() {
    QFETCH(QByteArray, exif);
    QFETCH(bool, turns);
    const Read jpeg = read(jpegWith(m_picture, exif)), png = read(pngWith(m_picture, pngChunk("eXIf", exif)));
    QCOMPARE(jpeg.turns != QImageIOHandler::TransformationNone, turns);
    QCOMPARE(png.turns, jpeg.turns);
    QCOMPARE(png.image.size(), jpeg.image.size());
    QCOMPARE(read(pngWith(m_picture, pngChunk("eXIf", QByteArray("Exif\0\0", 6) + exif))).turns, jpeg.turns); // some programs keep JPEG's prefix
}

// Behind a megabyte of pixels, in many chunks or in one.
void FormatGapsTests::longPngIsTurned() {
    QImage noise({700, 500}, QImage::Format_RGB888);
    quint32 value = 1;
    for (int y = 0; y < noise.height(); ++y)
        for (int x = 0; x < noise.width() * 3; ++x) noise.scanLine(y)[x] = uchar((value = value * 69069 + 1) >> 24);
    QByteArray png = pngWith(noise, pngChunk("eXIf", exif({Entry{}})), true);
    QVERIFY(png.size() > 1000000);
    QCOMPARE(read(png).turns, QImageIOHandler::TransformationRotate90);
    QByteArray pixels;
    qsizetype first = 33;
    while (png.mid(first + 4, 4) != "IDAT") first += 12 + qFromBigEndian<quint32>(png.constData() + first);
    qsizetype at = first;
    int chunks = 0;
    for (; png.mid(at + 4, 4) == "IDAT"; ++chunks) {
        const qsizetype length = qFromBigEndian<quint32>(png.constData() + at);
        pixels += png.mid(at + 8, length);
        at += 12 + length;
    }
    QVERIFY(chunks > 100);
    const Read shown = read(png.first(first) + pngChunk("IDAT", pixels) + png.sliced(at));
    QCOMPARE(shown.turns, QImageIOHandler::TransformationRotate90);
    QCOMPARE(difference(shown.image, turned(noise, 6)), QString());
}

// Only the first eXIf chunk counts, as only the EXIF data counts in a JPEG file.
void FormatGapsTests::pngIsTurnedOnce() {
    const QByteArray turn = pngChunk("eXIf", exif({Entry{}})), other = pngChunk("eXIf", exif({{0x112, 3, 1, 3}}));
    const QByteArray packet = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><rdf:Description rdf:about=\"\" "
                              "xmlns:tiff=\"http://ns.adobe.com/tiff/1.0/\" tiff:Orientation=\"6\"/></rdf:RDF></x:xmpmeta>";
    const QByteArray xmp = pngChunk("iTXt", QByteArray("XML:com.adobe.xmp\0\0\0\0\0", 22) + packet);
    QCOMPARE(difference(read(pngWith(m_picture, turn + xmp)).image, turned(m_picture, 6)), QString());
    QCOMPARE(difference(read(pngWith(m_picture, xmp + turn)).image, turned(m_picture, 6)), QString());
    QCOMPARE(difference(read(pngWith(m_picture, turn + other)).image, turned(m_picture, 6)), QString());
    QCOMPARE(difference(read(pngWith(m_picture, xmp)).image, m_picture), QString());
}

// Info reads only the start of the file for itself.
void FormatGapsTests::infoSaysHowThePngIsTurned() {
    QFile file(m_folder.filePath("info.png"));
    for (int orientation = 1; orientation <= 8; ++orientation) {
        QVERIFY(file.open(QIODevice::WriteOnly));
        const QByteArray png = pngWith(m_picture, pngChunk("eXIf", exif({{0x112, 3, 1, quint32(orientation)}})), true);
        file.write(png);
        file.close();
        const auto record = detail::readMetadata(file.fileName(), read(png).facts, 1, 64);
        QCOMPARE(record.fileFormat, QStringLiteral("PNG"));
        QCOMPARE(record.orientationCode, orientation);
        QCOMPARE(QSize(record.storedWidth, record.storedHeight), QSize(12, 8));
        QCOMPARE(QSize(record.displayWidth, record.displayHeight), orientation > 4 ? QSize(8, 12) : QSize(12, 8));
    }
}

void FormatGapsTests::everyKindOfPngIsTurned_data() {
    QTest::addColumn<QImage>("picture");
    QTest::newRow("black and white") << scene({12, 8}, QImage::Format_Mono);
    QTest::newRow("palette") << scene({12, 8}, QImage::Format_Indexed8);
    QTest::newRow("grey") << scene({12, 8}, QImage::Format_Grayscale8);
    QTest::newRow("grey, 16 bits") << scene({12, 8}, QImage::Format_Grayscale16);
    QTest::newRow("alpha") << scene({12, 8}, QImage::Format_ARGB32);
    QTest::newRow("colour, 16 bits") << scene({12, 8}, QImage::Format_RGBX64);
}

void FormatGapsTests::everyKindOfPngIsTurned() {
    QFETCH(QImage, picture);
    if (!picture.allGray()) picture.setColorSpace(QColorSpace::DisplayP3); // a grey PNG file can't hold this one
    for (int orientation = 1; orientation <= 8; ++orientation) {
        const QImage shown = read(pngWith(picture, pngChunk("eXIf", exif({{0x112, 3, 1, quint32(orientation)}})))).image;
        QCOMPARE(difference(shown, turned(picture, orientation)), QString());
        QVERIFY(shown.colorSpace() == read(saved(picture, "png")).image.colorSpace());
    }
}

// Sizes are those of the stored picture, as for JPEG. The decoder makes a thumbnail that way.
void FormatGapsTests::turnedPngIsScaledFirst() {
    const QByteArray turn = pngChunk("eXIf", exif({Entry{}}));
    QCOMPARE(read(pngWith(m_picture, turn), {6, 4}).image.size(), QSize(4, 6));
    QImage tall(QSize(300, 200), QImage::Format_RGB32);
    tall.fill(Qt::blue);
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 100; ++x) tall.setPixel(x, y, qRgb(255, 0, 0)); // on the left: at the top once turned
    const auto answers = thumbnails({pngWith(tall, turn), jpegWith(tall, exif({Entry{}}))}, 60);
    QCOMPARE(answers.size(), 2);
    for (const auto& [image, error] : answers) {
        QVERIFY2(!image.isNull(), qPrintable(error));
        QCOMPARE(image.size(), QSize(40, 60));
        QVERIFY(qRed(image.pixel(20, 5)) > 240 && qBlue(image.pixel(20, 5)) < 15);
        QVERIFY(qBlue(image.pixel(20, 50)) > 240 && qRed(image.pixel(20, 50)) < 15);
    }
}

void FormatGapsTests::topRowFirst_data() {
    QTest::addColumn<QImage>("picture");
    QTest::newRow("1 bit") << scene({13, 8}, QImage::Format_Mono);
    QTest::newRow("8 bits") << scene({13, 8}, QImage::Format_Indexed8);
    QTest::newRow("24 bits") << scene({13, 8}, QImage::Format_RGB888);
    QTest::newRow("one row") << scene({13, 1}, QImage::Format_RGB888);
    QTest::newRow("many rows") << scene({3, 5000}, QImage::Format_RGB888);
}

void FormatGapsTests::topRowFirst() {
    QFETCH(QImage, picture);
    const QByteArray bmp = saved(picture, "bmp");
    const Read shown = read(::topRowFirst(bmp, picture.height()));
    QCOMPARE(shown.size, picture.size());
    QCOMPARE(difference(shown.image, picture), QString());
    QCOMPARE(difference(read(bmp).image, picture), QString()); // and the usual order
    const QSize half = (picture.size() / 2).expandedTo({1, 1});
    QCOMPARE(difference(read(::topRowFirst(bmp, picture.height()), half).image, read(bmp, half).image, 1), QString());
}

// Every row that the file doesn't hold is empty, or there is no picture.
void FormatGapsTests::topRowFirstCutOff() {
    const QImage picture = scene({12, 8}, QImage::Format_RGB888);
    const QByteArray bmp = ::topRowFirst(saved(picture, "bmp"), 8);
    const int line = 36, start = int(bmp.size()) - 8 * line;
    QImage black(12, 1, QImage::Format_RGB32);
    black.fill(Qt::black);
    int shown = 0;
    for (int size = 0; size < bmp.size(); ++size) {
        const QImage image = read(bmp.first(size)).image;
        if (image.isNull()) continue;
        ++shown;
        QCOMPARE(image.size(), picture.size());
        const int whole = qMax(0, size - start) / line;
        for (int y = 0; y < 8; ++y)
            if (y != whole) QCOMPARE(difference(image.copy(0, y, 12, 1), y < whole ? picture.copy(0, y, 12, 1) : black), QString());
    }
    QVERIFY(shown > 0);
}

void FormatGapsTests::heightsOutOfRange_data() {
    QTest::addColumn<int>("height");
    QTest::newRow("lowest number") << std::numeric_limits<int>::min();
    QTest::newRow("next number") << std::numeric_limits<int>::min() + 1;
    QTest::newRow("too high") << -32769;
}

// The decoder refuses them by their size, and goes on with the next file.
void FormatGapsTests::heightsOutOfRange() {
    QFETCH(int, height);
    const QByteArray good = ::topRowFirst(saved(scene({12, 8}, QImage::Format_RGB888), "bmp"), 8);
    QByteArray bmp = good;
    bmp.replace(22, 4, number(quint32(height), 4, false));
    const auto answers = thumbnails({bmp, good}, 64);
    QCOMPARE(answers.size(), 2);
    QVERIFY(answers[0].first.isNull());
    QCOMPARE(answers[0].second, QStringLiteral("Invalid or unsupported image dimensions."));
    QCOMPARE(answers[1].first.size(), QSize(12, 8));
}

// Large pictures are scaled while they are read.
void FormatGapsTests::inkIsScaled() {
    QImage colours;
    const QByteArray jpeg = saved(inks({1000, 600}, &colours), "jpg");
    const auto answers = thumbnails({jpeg}, 100);
    QCOMPARE(answers.size(), 1);
    QVERIFY2(!answers[0].first.isNull(), qPrintable(answers[0].second));
    QCOMPARE(answers[0].first.size(), QSize(100, 60));
    for (int y = 10; y < 60; y += 20)
        for (int x = 10; x < 100; x += 20) QCOMPARE(difference(answers[0].first.copy(x, y, 1, 1), colours.copy(x * 10, y * 10, 1, 1), 3), QString());
}

void FormatGapsTests::inkIsTurned() {
    QImage colours;
    const Read shown = read(jpegWith(inks({80, 48}, &colours), exif({Entry{}})));
    QCOMPARE(shown.image.format(), QImage::Format_RGB32);
    QCOMPARE(shown.image.size(), QSize(48, 80));
    const QImage expected = turned(colours, 6);
    for (int y = 8; y < 80; y += 16)
        for (int x = 8; x < 48; x += 16) QCOMPARE(difference(shown.image.copy(x, y, 1, 1), expected.copy(x, y, 1, 1), 3), QString());
}

// A profile for other colours, or one that can't be read, doesn't count.
void FormatGapsTests::inkWithAnotherProfile() {
    const QByteArray jpeg = saved(inks({80, 48}), "jpg");
    const QImage plain = read(jpeg).image;
    QVERIFY(!plain.isNull());
    for (const QByteArray& profile : {QColorSpace(QColorSpace::DisplayP3).iccProfile(), QByteArray(500, 'P')}) {
        const QByteArray data = QByteArray("ICC_PROFILE\0\x01\x01", 14) + profile;
        QByteArray tagged = jpeg;
        tagged.insert(2, "\xFF\xE2" + number(quint32(data.size() + 2), 2, true) + data);
        const QImage shown = read(tagged).image;
        QCOMPARE(difference(shown, plain), QString());
        QVERIFY(!shown.colorSpace().isValid());
    }
}

// Only the pages whose rows hold whole pixels are read by the reader as they are.
void FormatGapsTests::tiffRowsHoldEveryColour() {
    struct Page { quint32 kind, samples, planes; bool whole; bool floating = false; };
    for (const Page& page : {Page{1, 1, 1, true, true}, Page{1, 3, 2, true, true}, Page{1, 3, 1, false}, Page{2, 3, 1, true}, Page{2, 4, 1, true}, Page{5, 4, 1, true}, Page{2, 3, 2, false}, Page{5, 4, 2, false}, Page{2, 1, 1, false}, Page{2, 3, 2, false, true},
                             Page{3, 3, 1, true}, Page{3, 3, 2, false}, Page{3, 1, 1, false}})
        for (const bool big : {false, true})
            for (const int pages : {1, 3}) {
                QByteArray tiff = (big ? "MM" : "II") + number(42, 2, big) + number(8, 4, big);
                for (int n = 1; n <= pages; ++n) { // only the last one is of this kind
                    tiff += number(3, 2, big);
                    for (const auto& [tag, value] : {std::pair(262, n == pages ? page.kind : 1), std::pair(277, n == pages ? page.samples : 1), std::pair(284, n == pages ? page.planes : 1)})
                        tiff += number(quint32(tag), 2, big) + number(3, 2, big) + number(1, 4, big) + number(value, 2, big) + number(0, 2, big);
                    tiff += number(n == pages ? 0 : quint32(tiff.size() + 4), 4, big);
                }
                QBuffer source(&tiff);
                QVERIFY(source.open(QIODevice::ReadOnly));
                QCOMPARE(detail::tiffRowsAreWhole(source, pages - 1, page.floating), page.whole);
                QCOMPARE(source.pos(), 0);
            }
}

// The page view reads the first 64 pages at once, and the others when they are shown.
void FormatGapsTests::inkOnALatePage() {
    constexpr int pages = 66;
    QByteArray tiff = "II" + number(42, 2, false) + number(8, 4, false);
    for (int n = 1; n <= pages; ++n) {
        const bool ink = n == pages; // 16 by 16 pixels: grey, or full cyan
        const quint32 at = quint32(tiff.size()), depths = at + 2 + 9 * 12 + 4, pixels = depths + 8;
        const Entry entries[] = {{256, 3, 1, 16}, {257, 3, 1, 16}, {258, 3, ink ? 4U : 1U, 8}, {259, 3, 1, 1}, {262, 3, 1, ink ? 5U : 1U}, {273, 4, 1, pixels}, {277, 3, 1, ink ? 4U : 1U}, {278, 3, 1, 16},
                                 {279, 4, 1, ink ? 1024U : 256U}};
        tiff += number(9, 2, false);
        for (const Entry& entry : entries) tiff += number(entry.tag, 2, false) + number(entry.type, 2, false) + number(entry.count, 4, false) + number(entry.count > 1 ? depths : entry.value, 4, false);
        tiff += number(ink ? 0 : pixels + 256, 4, false) + number(8, 2, false).repeated(4) + (ink ? QByteArray("\xFF\0\0\0", 4).repeated(256) : QByteArray(256, 'g'));
    }
    QFile file(m_folder.filePath("pages.tif"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(tiff);
    file.close();
    AnimationController controller;
    QSignalSpy loaded(&controller, &AnimationController::loaded);
    controller.load(file.fileName(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(loaded.count(), 1, kDeadline);
    QCOMPARE(controller.frameCount(), pages);
    controller.jumpToFrame(pages - 1);
    QVERIFY(controller.frameImage().format() != QImage::Format_CMYK8888);
    QCOMPARE(controller.frameImage().size(), QSize(16, 16));
    QCOMPARE(controller.frameImage().pixel(8, 8), qRgb(0, 255, 255));
}

void FormatGapsTests::sixteenBitColourIsRead_data() {
    QTest::addColumn<int>("kind");
    QTest::addColumn<bool>("big");
    QTest::addColumn<bool>("wide");
    for (const int kind : {2, 3}) // 3 stands for a palette, but there is none
        for (const bool big : {false, true})
            for (const bool wide : {false, true}) QTest::addRow("kind %d, %s, %s", kind, big ? "MM" : "II", wide ? "BigTIFF" : "TIFF") << kind << big << wide;
}

void FormatGapsTests::sixteenBitColourIsRead() {
    QFETCH(int, kind);
    QFETCH(bool, big);
    QFETCH(bool, wide);
    QByteArray data;
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 12; ++x)
            for (const int value : {qRed(m_picture.pixel(x, y)), qGreen(m_picture.pixel(x, y)), qBlue(m_picture.pixel(x, y))}) data += number(quint32(value * 257), 2, big);
    const Read shown = read(tiff({{256, 3, 1, 12}, {257, 3, 1, 8}, {258, 3, 3, 16}, {259, 3, 1, 1}, {262, 3, 1, quint32(kind)}, {273, 4, 1, 0}, {277, 3, 1, 3}, {278, 3, 1, 8}, {279, 4, 1, quint32(data.size())}, {284, 3, 1, 1}}, data, big, wide));
    QCOMPARE(difference(shown.image, m_picture), QString());
}

void FormatGapsTests::adobeMarkerIsFound_data() {
    QTest::addColumn<QByteArray>("before");
    QTest::newRow("nothing") << QByteArray();
    QTest::newRow("zero bytes") << QByteArray(3, '\0');
    QTest::newRow("FF bytes") << QByteArray(5, '\xFF');
    QTest::newRow("FF 00") << QByteArray("\xFF\0", 2);
    QTest::newRow("many bytes") << QByteArray(3000, 'x');
    QTest::newRow("another segment") << QByteArray("\xFF\xFE\0\4xy\0\0", 8);
    QTest::newRow("a segment without a length") << QByteArray("\xFF\x01", 2);
}

// With the marker the ink is upside down, without it it isn't. The bytes in front of it are none of a segment's.
void FormatGapsTests::adobeMarkerIsFound() {
    QFETCH(QByteArray, before);
    QImage colours;
    QByteArray jpeg = saved(inks({80, 48}, &colours), "jpg");
    const qsizetype marker = jpeg.indexOf(QByteArray("\xFF\xEE\0\x0E""Adobe", 9));
    QVERIFY(marker > 0);
    jpeg.insert(marker, before);
    const QImage shown = read(jpeg).image;
    for (int y = 8; y < 48; y += 16)
        for (int x = 8; x < 80; x += 16) QCOMPARE(difference(shown.copy(x, y, 1, 1), colours.copy(x, y, 1, 1), 3), QString());
    QByteArray plain = jpeg;
    plain[marker + before.size() + 1] = '\xEC'; // for programs of another maker
    QVERIFY(!difference(read(plain).image, shown, 60).isEmpty());
}

void FormatGapsTests::repeatedEntryGivesOnePicture() {
    const QByteArray data(40 * 30 * 2 * 3, '\x55');
    const auto images = repeated(tiff({{256, 3, 1, 40}, {257, 3, 1, 30}, {258, 3, 3, 16}, {259, 3, 1, 1}, {262, 3, 1, 2}, {273, 4, 3, 0}, {277, 3, 1, 3}, {278, 3, 1, 30}, {279, 4, 3, 40 * 30 * 2}, {284, 3, 1, 2}, {284, 3, 1, 1}}, data));
    QVERIFY(!images.isEmpty() && !images[0].isNull());
    for (const QImage& image : images) QCOMPARE(difference(image, images[0]), QString());
}

// Every read starts from an empty tile.
void FormatGapsTests::tilesStartEmpty() {
    // Black and white, 64 by 64 pixels a tile: a black one and a white one.
    QString black = "001" "00110101" "0000001111" "0000110111" + QString("11").repeated(63) + "000000000001000000000001", white = QString("1").repeated(8) + "000000000001000000000001";
    QByteArray data;
    for (QString bits : {black, white}) {
        while (bits.size() < 512 * 8) bits += '0';
        for (int at = 0; at < bits.size(); at += 8) data += char(bits.mid(at, 8).toInt(nullptr, 2));
    }
    QList<Entry> entries{{256, 3, 1, 128}, {257, 3, 1, 64}, {258, 3, 1, 1}, {259, 3, 1, 4}, {262, 3, 1, 0}, {277, 3, 1, 1}, {322, 3, 1, 64}, {323, 3, 1, 64}, {324, 4, 2, 0}, {325, 4, 2, 512}};
    QByteArray file = tiff(entries, data);
    const quint32 start = quint32(file.size() - data.size());
    const qsizetype list = file.indexOf(number(start, 4, false) + number(start, 4, false));
    QVERIFY(list > 0);
    file.replace(list + 4, 4, number(start + 512, 4, false));
    QImage expected({128, 64}, QImage::Format_RGB32);
    expected.fill(Qt::white);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) expected.setPixel(x, y, qRgb(0, 0, 0));
    const auto images = repeated(file);
    QVERIFY(!images.isEmpty());
    for (const QImage& image : images) QCOMPARE(difference(image, expected), QString());
}

// Two tiles with the same data.
void FormatGapsTests::greyTilesStartEmpty() {
    QByteArray grey;
    for (int n = 0; n < 64 * 64; ++n) grey += number(n % 100 ? 0 : 1000, 2, false);
    grey = qCompress(grey).mid(4);
    const auto images = repeated(tiff({{256, 3, 1, 100}, {257, 3, 1, 64}, {258, 3, 1, 8}, {259, 3, 1, 32909}, {262, 3, 1, 1}, {277, 3, 1, 1}, {322, 3, 1, 64}, {323, 3, 1, 64}, {324, 4, 2, 0}, {325, 4, 2, quint32(grey.size())}}, grey));
    QVERIFY(!images.isEmpty() && !images[0].isNull());
    QVERIFY(qGray(images[0].pixel(30, 30)) > 0);
    for (const QImage& image : images) {
        QCOMPARE(difference(image, images[0]), QString());
        for (int x = 0; x < 100; ++x) QCOMPARE(image.pixel(x, 63), qRgb(0, 0, 0));
    }
}

// The colours are the same in every size.
void FormatGapsTests::paletteIsScaledInColour() {
    QImage picture({64, 32}, QImage::Format_Indexed8);
    QList<QRgb> colours;
    for (int n = 0; n < 256; ++n) colours << qRgb(n < 2 ? 200 : n, 100, 255 - n);
    picture.setColorTable(colours);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x) picture.scanLine(y)[x] = uchar(x < 32 ? x / 8 % 2 : x * 4 + y);
    QByteArray bmp = saved(picture, "bmp");
    bmp.replace(46, 4, number(2, 4, false));
    bmp.remove(54 + 8, 254 * 4).replace(10, 4, number(54 + 8, 4, false));
    const QImage whole = read(bmp).image.convertToFormat(QImage::Format_RGB32);
    QCOMPARE(whole.pixel(4, 4), qRgb(200, 100, 255));
    QCOMPARE(whole.pixel(12, 4), qRgb(200, 100, 254));
    QCOMPARE(whole.pixel(60, 20), qRgb(0, 0, 0));
    for (const QSize size : {QSize(48, 24), QSize(100, 50), QSize(20, 10)})
        QCOMPARE(difference(read(bmp, size).image, whole.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)), QString());
    const auto images = repeated(bmp, 48);
    QVERIFY(!images.isEmpty());
    for (const QImage& image : images) QCOMPARE(difference(image, whole.scaled(48, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)), QString());
}

// Files cut off at many places: one process answers for all of them, with a picture of the right size or an error.
void FormatGapsTests::damagedFilesAreAnswered() {
    const QByteArray turn = pngChunk("eXIf", exif({Entry{}}));
    const QList<QByteArray> whole{saved(inks({80, 48}), "jpg"), pngWith(scene({80, 48}), turn), pngWith(scene({80, 48}), turn, true),
                                  ::topRowFirst(saved(scene({80, 48}, QImage::Format_RGB888), "bmp"), 48)};
    QList<QByteArray> files;
    for (const QByteArray& file : whole)
        for (int part = 1; part <= 20; ++part) files << file.first(file.size() * part / 20);
    const auto answers = thumbnails(files, 64);
    QCOMPARE(answers.size(), files.size());
    for (qsizetype n = 0; n < answers.size(); ++n) {
        const auto& [image, error] = answers[n];
        QCOMPARE(image.isNull(), !error.isEmpty());
        if (n % 20 == 19) QVERIFY2(!image.isNull(), qPrintable(error));
        if (!image.isNull()) QVERIFY(image.size() == QSize(64, 38) || (n / 20 % 3 != 0 && image.size() == QSize(38, 64)));
    }
}

QTEST_GUILESS_MAIN(FormatGapsTests)
#include "format_gaps_tests.moc"
