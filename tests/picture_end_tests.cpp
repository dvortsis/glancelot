// INCOMPLETE-PHOTO: what the decoder process says about a photo whose file ends early. All files are generated, and cut at several
// places. A picture that lacks a part says so; one that lacks only what comes behind its pixels doesn't.
#include "decoder_process.hpp"
#include "../src/worker/decode_protocol.hpp"
#include "../src/worker/picture_end.hpp"
#include <QBuffer>
#include <QFile>
#include <QImageWriter>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtTest>

using namespace glancelot;

namespace {
enum class Seen { Whole, Part, EndsEarly, NoSize };

QByteArray number(quint32 value, int bytes) { QByteArray out; for (int n = 0; n < bytes; ++n) out += char(value >> 8 * n); return out; }
QImage noise(QSize size) { // doesn't compress, so half of the file is about half of the picture
    QImage image(size, QImage::Format_RGB32);
    QRandomGenerator random(7);
    for (int y = 0; y < size.height(); ++y) for (int x = 0; x < size.width(); ++x) image.setPixel(x, y, random.generate() | 0xff000000u);
    return image;
}
QByteArray saved(const QImage& image, const char* format, bool progressive = false) {
    QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, format);
    writer.setProgressiveScanWrite(progressive);
    return writer.write(image) ? bytes : QByteArray();
}
// 64 by 48 pixels of 256 colours. Each pixel is a code of its own, and the table starts again before the codes get longer.
QByteArray gif(qsizetype* firstPart = nullptr) {
    QByteArray file = "GIF89a" + number(64, 2) + number(48, 2) + QByteArray("\xF7\0\0", 3);
    for (int n = 0; n < 256; ++n) file += QByteArray(3, char(n));
    file += "," + number(0, 4) + number(64, 2) + number(48, 2) + QByteArray("\0\x08", 2);
    QByteArray codes; quint32 held = 0; int bits = 0;
    const auto put = [&](quint32 code) { held |= code << bits; for (bits += 9; bits >= 8; bits -= 8, held >>= 8) codes += char(held & 255); };
    for (int n = 0; n < 64 * 48; ++n) { if (n % 200 == 0) put(256); put(quint32(n * 37 % 251 + 2)); }
    put(257);
    if (bits > 0) codes += char(held & 255);
    if (firstPart) *firstPart = file.size();
    for (qsizetype at = 0; at < codes.size(); at += 255) { const QByteArray part = codes.mid(at, 255); file += char(part.size()); file += part; }
    return file + QByteArray("\0;", 2);
}
// Grey, with what is in it in front of the pixels.
QByteArray tiff(quint32 width, quint32 height) {
    QByteArray file = "II" + number(42, 2) + number(8, 4) + number(9, 2);
    const quint32 pixels = 10 + 9 * 12 + 4;
    for (const auto& [tag, value] : {std::pair<int, quint32>{256, width}, {257, height}, {258, 8}, {259, 1}, {262, 1}, {273, pixels}, {277, 1}, {278, height}, {279, width * height}})
        file += number(quint32(tag), 2) + number(tag == 273 || tag == 279 ? 4u : 3u, 2) + number(1, 4) + number(value, 4);
    return file + number(0, 4) + QByteArray(qsizetype(width) * height, '\x5A');
}
}

class PictureEndTests final : public QObject {
    Q_OBJECT
    QTemporaryDir folder;

private slots:
    void initTestCase() { QVERIFY(folder.isValid()); }

    void theEndIsFound_data() {
        QTest::addColumn<QByteArray>("bytes"); QTest::addColumn<int>("seen");
        const auto row = [](const char* name, const QByteArray& bytes, Seen seen) { QTest::newRow(name) << bytes << int(seen); };
        const QImage picture = noise({200, 150});
        const QByteArray jpeg = saved(picture, "jpg"), progressive = saved(picture, "jpg", true), png = saved(picture, "png"), webp = saved(picture, "webp"), bmp = saved(noise({201, 150}), "bmp");
        row("jpeg", jpeg, Seen::Whole);
        row("jpeg without its end mark", jpeg.chopped(2), Seen::Whole);
        row("jpeg, a third", jpeg.first(jpeg.size() / 3), Seen::Part);
        row("jpeg, half", jpeg.first(jpeg.size() / 2), Seen::Part);
        row("jpeg, nearly whole", jpeg.first(jpeg.size() * 19 / 20), Seen::Part);
        row("jpeg, cut in its header", jpeg.first(24), Seen::NoSize);
        row("jpeg in steps", progressive, Seen::Whole);
        row("jpeg in steps, half", progressive.first(progressive.size() / 2), Seen::Part);
        row("png", png, Seen::Whole);
        row("png, half", png.first(png.size() / 2), Seen::EndsEarly);
        row("png, cut in its header", png.first(24), Seen::EndsEarly);
        row("png without its last part", png.chopped(12), Seen::EndsEarly);
        row("webp", webp, Seen::Whole);
        row("webp, half", webp.first(webp.size() / 2), Seen::EndsEarly);
        row("bmp", bmp, Seen::Whole);
        row("bmp without what fills up its last row", bmp.chopped(1), Seen::Whole);
        row("bmp, half", bmp.first(bmp.size() / 2), Seen::Part);
        row("bmp, nearly whole", bmp.chopped(100), Seen::Part);
        qsizetype data = 0;
        const QByteArray moving = gif(&data);
        row("gif", moving, Seen::Whole);
        row("gif without its end", moving.chopped(2), Seen::Whole);
        row("gif, half", moving.first(data + 1500), Seen::Part);
        row("gif, cut between two parts", moving.first(data + 5 * 256), Seen::Part);
        row("gif, cut in front of its picture", moving.first(data - 11), Seen::EndsEarly);
        const QByteArray pages = tiff(100, 80), late = saved(picture, "tiff");
        row("tiff", pages, Seen::Whole);
        row("tiff, half", pages.first(pages.size() / 2), Seen::EndsEarly);
        row("tiff from Qt", late, Seen::Whole);
        row("tiff from Qt, half", late.first(late.size() / 2), Seen::EndsEarly);
    }
    void theEndIsFound() {
        QFETCH(QByteArray, bytes); QFETCH(int, seen);
        QVERIFY(!bytes.isEmpty());
        QFile file(folder.filePath("photo"));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size()); file.close();
        const auto photo = decoder_process::photo(file.fileName());
        QVERIFY2(photo.ended, qPrintable(photo.error));
        const bool opens = Seen(seen) == Seen::Whole || Seen(seen) == Seen::Part;
        QVERIFY2(photo.image.isNull() != opens, qPrintable(photo.error));
        if (opens) { QVERIFY(photo.message.value("incomplete").isBool()); QCOMPARE(photo.message.value("incomplete").toBool(), Seen(seen) == Seen::Part); }
        else QCOMPARE(photo.error, "Image decode failed: " + QString(Seen(seen) == Seen::EndsEarly ? detail::kEndsEarly : detail::kNoValidSize));
    }
    // The header of a BMP file may name any sides. Of those that no photo has it isn't said that the file ends early.
    void sidesOfABitmapAreChecked_data() {
        QTest::addColumn<quint32>("width"); QTest::addColumn<quint32>("height"); QTest::addColumn<bool>("endsEarly");
        const quint32 most = detail::kMaxPictureSide;
        QTest::newRow("as wide as it can be") << most << 1u << true;
        QTest::newRow("as high as it can be") << 1u << most << true;
        QTest::newRow("too wide") << most + 1 << 1u << false;
        QTest::newRow("too high") << 1u << most + 1 << false;
        QTest::newRow("too high, from the top") << 1u << 0u - (most + 1) << false;
        QTest::newRow("both") << 40000u << 40000u << false;
        QTest::newRow("the largest numbers") << 0x7FFFFFFFu << 0x80000000u << false;
    }
    void sidesOfABitmapAreChecked() {
        QFETCH(quint32, width); QFETCH(quint32, height); QFETCH(bool, endsEarly);
        QByteArray header = "BM" + number(0, 4) + number(0, 4) + number(54, 4) + number(40, 4) + number(width, 4) + number(height, 4) + number(1, 2) + number(32, 2) + QByteArray(24, '\0');
        QCOMPARE(header.size(), 54);
        QBuffer source(&header); QVERIFY(source.open(QIODevice::ReadOnly));
        QCOMPARE(detail::bmpEndsEarly(source), endsEarly);
    }
    // A smaller picture comes from the same data.
    void aScaledPictureSaysItToo() {
        const QByteArray jpeg = saved(noise({1400, 1000}), "jpg");
        QFile file(folder.filePath("large.jpg"));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(jpeg.first(jpeg.size() / 2)) == jpeg.size() / 2); file.close();
        const auto photo = decoder_process::photo(file.fileName(), {"--tier", "fit", "--edge", "512"});
        QVERIFY2(photo.ended && !photo.image.isNull(), qPrintable(photo.error)); QVERIFY(photo.image.width() <= 512);
        QVERIFY(photo.message.value("incomplete").toBool());
    }
    // Of a RAW file the decoder reads only the preview, and that says nothing about the photo.
    void aRawFileIsLeftAlone() {
        const QByteArray jpeg = saved(noise({200, 150}), "jpg");
        QFile file(folder.filePath("photo.dng"));
        const QByteArray bytes = decoder_process::rawFile(jpeg.first(jpeg.size() / 2));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size()); file.close();
        const auto photo = decoder_process::photo(file.fileName());
        QVERIFY(photo.ended);
        if (!photo.image.isNull()) QCOMPARE(photo.message.value("incomplete").toBool(true), false);
        else QVERIFY2(!photo.error.contains(QLatin1String(detail::kEndsEarly)), qPrintable(photo.error));
    }
    // Every length and many changed bytes: it always comes to an end, and a whole file is never called cut.
    void damagedHeadersAreSafe() {
        const QImage picture = noise({20, 10});
        const QList<std::pair<QByteArray, QByteArray>> files{{"png", saved(picture, "png")}, {"webp", saved(picture, "webp")}, {"bmp", saved(picture, "bmp")}, {"gif", gif()}, {"tiff", tiff(20, 10)}};
        const auto ends = [](const QByteArray& format, QByteArray bytes) { QBuffer source(&bytes); return source.open(QIODevice::ReadOnly) && detail::fileEndsEarly(format, source); };
        for (const auto& [format, bytes] : files) {
            QVERIFY(!bytes.isEmpty()); QVERIFY2(!ends(format, bytes), format.constData());
            for (qsizetype size = 0; size < bytes.size(); size += size < 64 ? 1 : 23) ends(format, bytes.first(size));
            for (qsizetype at = 0; at < qMin<qsizetype>(bytes.size(), 64); ++at)
                for (const char value : {'\0', '\x7F', '\xFF'}) { QByteArray changed = bytes; changed[at] = value; ends(format, changed); }
        }
    }
};

QTEST_MAIN(PictureEndTests)
#include "picture_end_tests.moc"
