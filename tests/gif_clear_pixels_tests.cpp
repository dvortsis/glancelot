// GIF-CLEAR-PIXELS: wherever a GIF is read, fully transparent pixels have the colour value 0, and the area that a small
// first frame leaves free on an opaque canvas has the background colour. A small first frame with its own colour table is
// enough for both. Nothing else changes. Also: what a BMP file with alpha doesn't hold any more is empty.
#include <QtTest>
#include <QBuffer>
#include <QColorSpace>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtEndian>
#include "glancelot/animation_controller.hpp"
#include "../src/worker/picture_reader.hpp"
#include "transfer_segment.hpp"

using namespace glancelot;

namespace {
constexpr int kDeadline = 20000, kEdge = 512; // a size that the viewer asks for
constexpr int kBeforeControl = 10; // bytes of the comment in front of the first control extension

QByteArray le(quint32 value, int bytes) {
    QByteArray out(4, '\0');
    qToLittleEndian(value, out.data());
    return out.left(bytes);
}

struct Frame {
    QRect place;
    int clear = -1;     // the index that is transparent, which every third pixel has
    int disposal = 0;   // 2: the place is cleared afterwards, 3: it gets back what was there
    int tableBits = 8;  // its own table has 2 to this power colours; 0: it has none
};

struct Gif {
    QSize canvas;
    int tableBits = 0; // of the table for all frames
    int background = 0;
    QList<Frame> frames;
};

QByteArray colours(int bits, int seed) {
    QByteArray out;
    for (int i = 0; bits && i < 1 << bits; ++i) {
        out += char(10 + i * 3 + seed * 17);
        out += char(20 + i * 5 + seed * 11);
        out += char(30 + i * 7 + seed * 5);
    }
    return out;
}

// White is what the reader takes for an index outside the table.
QRgb colour(const QByteArray& table, int index) {
    return index * 3 < table.size() ? qRgb(uchar(table[index * 3]), uchar(table[index * 3 + 1]), uchar(table[index * 3 + 2])) : 0xFFFFFFFF;
}

int indexAt(const Frame& frame, int x, int y) { return frame.clear >= 0 && (x + y) % 3 == 0 ? frame.clear : 1 + x * 3 / frame.place.width(); }

// The seed changes the colours only. The pixels are coded one by one, without compression.
QByteArray file(const Gif& gif, int seed) {
    QByteArray out = "GIF89a" + le(quint32(gif.canvas.width()), 2) + le(quint32(gif.canvas.height()), 2);
    out += le(0x70 | (gif.tableBits ? 0x80 | (gif.tableBits - 1) : 0), 1) + le(quint32(gif.background), 2) + colours(gif.tableBits, seed);
    out += QByteArray("\x21\xFE\x03,!;\x02\x2C\xF9\0", 10); // a comment in two parts
    for (const Frame& frame : gif.frames) {
        out += "\x21\xF9\x04" + le(quint32(frame.disposal << 2 | (frame.clear >= 0)), 1) + le(20, 2) + le(quint32(qMax(0, frame.clear)), 2);
        out += "," + le(quint32(frame.place.x()), 2) + le(quint32(frame.place.y()), 2) + le(quint32(frame.place.width()), 2) + le(quint32(frame.place.height()), 2);
        out += le(frame.tableBits ? 0x80 | (frame.tableBits - 1) : 0, 1) + colours(frame.tableBits, seed + 3);
        QByteArray codes;
        quint32 pending = 0;
        int bits = 0, count = 0;
        const auto put = [&](int code) { // 9 bits each
            pending |= quint32(code) << bits;
            for (bits += 9; bits >= 8; bits -= 8, pending >>= 8) codes += char(pending & 0xFF);
        };
        for (int y = 0; y < frame.place.height(); ++y)
            for (int x = 0; x < frame.place.width(); ++x) {
                if (count++ % 200 == 0) put(256); // start again, before the codes get longer
                put(indexAt(frame, x, y));
            }
        put(257);
        if (bits) codes += char(pending & 0xFF);
        out += '\x08';
        for (qsizetype at = 0; at < codes.size(); at += 255) out += le(quint32(qMin<qsizetype>(255, codes.size() - at)), 1) + codes.mid(at, 255);
        out += '\0';
    }
    return out + ';';
}

// The pictures of that file, drawn here without the reader. The first frame decides whether the canvas has transparency.
QList<QImage> drawn(const Gif& gif, int seed) {
    const QByteArray shared = colours(gif.tableBits, seed);
    const bool transparent = gif.frames.first().clear >= 0;
    QImage canvas(gif.canvas, transparent ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    canvas.fill(transparent ? 0U : gif.tableBits ? colour(shared, gif.background) : 0xFF000000);
    QList<QImage> pictures;
    for (const Frame& frame : gif.frames) {
        const QByteArray table = frame.tableBits ? colours(frame.tableBits, seed + 3) : shared;
        const QImage before = canvas;
        const auto fill = [&](auto value) {
            for (int y = 0; y < frame.place.height(); ++y)
                for (int x = 0; x < frame.place.width(); ++x)
                    if (const std::optional<QRgb> pixel = value(x, y); pixel && canvas.valid(frame.place.topLeft() + QPoint(x, y))) canvas.setPixel(frame.place.topLeft() + QPoint(x, y), *pixel);
        };
        fill([&](int x, int y) -> std::optional<QRgb> {
            const int index = indexAt(frame, x, y);
            return index == frame.clear ? std::nullopt : std::optional(colour(table, index));
        });
        pictures << canvas;
        const QRgb corner = canvas.pixel(0, 0);
        if (frame.disposal == 2) fill([&](int, int) { return std::optional<QRgb>(frame.clear >= 0 ? (transparent ? 0U : 0xFFFFFFFF) : gif.tableBits ? colour(table, gif.background) : corner); });
        if (frame.disposal == 3) canvas = before;
    }
    return pictures;
}

quint32 pixel(const QImage& rgba, int x, int y) { return qFromBigEndian<quint32>(rgba.constScanLine(y) + x * 4); } // RGBA

// The first pixel that differs, with the colour of clear ones too. Empty if there is none.
QString difference(const QImage& shown, const QImage& expected) {
    if (shown.isNull() || shown.size() != expected.size()) return QStringLiteral("%1 by %2 pixels").arg(shown.width()).arg(shown.height());
    const QImage is = shown.convertToFormat(QImage::Format_RGBA8888), wanted = expected.convertToFormat(QImage::Format_RGBA8888);
    for (int y = 0; y < is.height(); ++y)
        for (int x = 0; x < is.width(); ++x)
            if (pixel(is, x, y) != pixel(wanted, x, y)) return QStringLiteral("pixel %1, %2 is %3, not %4").arg(x).arg(y).arg(pixel(is, x, y), 8, 16, QLatin1Char('0')).arg(pixel(wanted, x, y), 8, 16, QLatin1Char('0'));
    return {};
}

// The picture as the viewer reads it, and as the reader alone does.
struct Both {
    QImage shown, alone;
    bool refused = false;
};
Both readBoth(QByteArray bytes) {
    QBuffer source(&bytes);
    source.open(QIODevice::ReadOnly);
    Both both;
    {
        QImageReader reader;
        both.refused = !detail::selectFormat(reader, source);
        if (!both.refused) both.shown = detail::withPlainClearPixels(reader, detail::readImage(reader));
    }
    source.seek(0);
    both.alone = QImageReader(&source, "gif").read();
    return both;
}

// The only form that is refused though the reader may take it: an extension of these two kinds without a first block.
bool hasEmptyExtension(const QByteArray& bytes) { return bytes.contains(QByteArray("\x21\xF9\0", 3)) || bytes.contains(QByteArray("\x21\xFF\0", 3)); }

// Says that its file is whole and puts all of it in place, but answers with less.
class Shrunk final : public QIODevice {
public:
    Shrunk(const QByteArray& bytes, qint64 held) : m_bytes(bytes), m_held(held) { open(QIODevice::ReadOnly | QIODevice::Unbuffered); }
    qint64 size() const override { return m_bytes.size(); }

protected:
    qint64 readData(char* data, qint64 most) override {
        const QByteArray part = m_bytes.mid(pos(), most);
        std::copy(part.begin(), part.end(), data);
        return qBound<qint64>(0, m_held - pos(), part.size());
    }
    qint64 writeData(const char*, qint64) override { return -1; }

private:
    const QByteArray m_bytes;
    const qint64 m_held;
};

// On an opaque canvas everything outside the first frame has the background colour, and on another one it is 0. The
// reader alone says which it is.
QString freeArea(const Both& both, const QByteArray& bytes, const QRect& frame) {
    if (both.shown.size() != both.alone.size() || both.shown.format() != both.alone.format()) return QStringLiteral("another picture");
    const int flags = uchar(bytes[10]);
    const QRgb background = flags & 0x80 ? colour(bytes.mid(13, 3 * (2 << (flags & 7))), uchar(bytes[11])) : 0xFF000000;
    const QRgb expected = both.alone.format() == QImage::Format_RGB32 ? background : 0;
    for (int y = 0; y < both.shown.height(); ++y)
        for (int x = 0; x < both.shown.width(); ++x)
            if (!frame.contains(x, y) && both.shown.pixel(x, y) != expected) return QStringLiteral("pixel %1, %2 has another colour").arg(x).arg(y);
    return {};
}

QJsonObject nextMessage(QProcess& process) {
    while (!process.canReadLine() && process.waitForReadyRead(kDeadline)) {}
    return QJsonDocument::fromJson(process.readLine()).object();
}

// A BMP file with 32 bits for each pixel and a mask for alpha. The header has 108 (version 4) or 124 bytes (version 5).
QByteArray bmp(const QImage& picture, int header, bool masks, bool topRowFirst) {
    const int width = picture.width(), height = picture.height(), start = 14 + header;
    QByteArray out = "BM" + le(quint32(start + width * height * 4), 4) + le(0, 4) + le(quint32(start), 4);
    out += le(quint32(header), 4) + le(quint32(width), 4) + le(quint32(topRowFirst ? -height : height), 4) + le(1, 2) + le(32, 2) + le(masks ? 3 : 0, 4);
    out += le(quint32(width * height * 4), 4) + le(2835, 4) + le(2835, 4) + le(0, 4) + le(0, 4) + le(0xFF0000, 4) + le(0xFF00, 4) + le(0xFF, 4) + le(0xFF000000, 4);
    out += "BGRs";
    out = out.leftJustified(start, '\0');
    for (int row = 0; row < height; ++row)
        for (int x = 0; x < width; ++x) out += le(picture.pixel(x, topRowFirst ? row : height - 1 - row), 4);
    return out;
}
} // namespace

class GifClearPixelsTests final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void thumbnail_data() { gifs(); }
    void thumbnail();
    void photo_data() { gifs(); }
    void photo();
    void playedFrames_data() { gifs(); }
    void playedFrames();
    void longAnimation();
    void onlyClearPixelsChange();
    void otherPicturesAreNotTouched();
    void onlyThatFileGetsAFrame_data() { gifs(); }
    void onlyThatFileGetsAFrame();
    void extensionsInFront_data();
    void extensionsInFront();
    void emptyExtensionWithoutTable();
    void fileThatShrinks();
    void cutOffGif();
    void damagedHeader();
    void cutOffBmp_data();
    void cutOffBmp();

private:
    static void gifs();
    QString write(const QString& name, const QByteArray& bytes);
    // The pictures that one decoder process answers with, in order; an empty one for an error.
    QList<QImage> thumbnails(const QStringList& paths);
    QImage decoded(const QString& path, int edge);

    QTemporaryDir m_folder;
};

void GifClearPixelsTests::initTestCase() {
    QVERIFY(m_folder.isValid());
    qputenv("GLANCELOT_CONFIG_DIR", m_folder.filePath("config").toUtf8());
}

QString GifClearPixelsTests::write(const QString& name, const QByteArray& bytes) {
    QFile out(m_folder.filePath(name));
    return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() ? out.fileName() : QString();
}

void GifClearPixelsTests::gifs() {
    QTest::addColumn<Gif>("gif");
    QTest::addColumn<bool>("front"); // whether the reader gets a frame in front
    const QSize canvas(100, 60);
    const QRect inner(10, 10, 20, 20), other(50, 20, 20, 20), whole(0, 0, 100, 60);
    QTest::newRow("clear, own table") << Gif{canvas, 0, 0, {{inner, 2}}} << false;
    QTest::newRow("clear, both tables") << Gif{canvas, 8, 200, {{inner, 2}}} << false;
    QTest::newRow("clear, table of the file") << Gif{canvas, 8, 200, {{inner, 2, 0, 0}}} << false;
    QTest::newRow("clear, index outside the table") << Gif{canvas, 0, 0, {{inner, 9, 0, 2}}} << false;
    QTest::newRow("clear, covered canvas") << Gif{canvas, 0, 0, {{whole, 2}}} << false;
    QTest::newRow("clear, large canvas") << Gif{{1000, 600}, 0, 0, {{{100, 100, 200, 200}, 2}}} << false;
    QTest::newRow("clear, every disposal") << Gif{canvas, 0, 0, {{inner, 2, 2}, {other, 2, 3}, {{0, 0, 30, 30}, 2, 1}, {other, -1, 2}, {inner, 2}}} << false;
    QTest::newRow("free, both tables") << Gif{canvas, 8, 200, {{inner}}} << true;
    QTest::newRow("free, small table of its own") << Gif{canvas, 8, 200, {{inner, -1, 0, 2}}} << true;
    QTest::newRow("free, first colour") << Gif{canvas, 2, 0, {{{0, 0, 100, 59}}}} << true;
    QTest::newRow("free, as large as the canvas") << Gif{canvas, 8, 200, {{{10, 10, 100, 60}}}} << true;
    QTest::newRow("free, background outside the table") << Gif{canvas, 2, 9, {{inner}}} << true;
    QTest::newRow("free, large canvas") << Gif{{1000, 600}, 8, 200, {{{100, 100, 200, 200}}}} << true;
    QTest::newRow("free, every disposal") << Gif{canvas, 8, 200, {{inner, -1, 2}, {other, 2, 3}, {{0, 0, 30, 30}, 2, 1}, {other, -1, 2, 0}, {inner, 2, 2}, {other, 2}}} << true;
    QTest::newRow("free, first frame taken back") << Gif{canvas, 8, 200, {{inner, -1, 3}, {other}}} << true;
    QTest::newRow("free, table of the file") << Gif{canvas, 8, 200, {{inner, -1, 0, 0}, {other}}} << false;
    QTest::newRow("free, no table of the file") << Gif{canvas, 0, 0, {{inner}, {other}}} << false;
    QTest::newRow("opaque") << Gif{canvas, 8, 200, {{whole, -1, 0, 0}, {inner}}} << false;
    QTest::newRow("opaque, own table") << Gif{canvas, 8, 200, {{whole}, {inner}}} << false;
    QTest::newRow("opaque, frames that clear") << Gif{canvas, 8, 200, {{whole, -1, 1}, {inner, 2, 2}, {other, 2, 3}, {inner, 2}}} << false;
}

QList<QImage> GifClearPixelsTests::thumbnails(const QStringList& paths) {
    QProcess decoder;
    decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {QStringLiteral("--thumbnail-server")});
    for (qsizetype n = 0; n < paths.size(); ++n)
        decoder.write(QJsonDocument(QJsonObject{{"id", int(n)}, {"path", paths[n]}, {"edge", 256}}).toJson(QJsonDocument::Compact) + '\n');
    decoder.closeWriteChannel();
    if (!decoder.waitForFinished(kDeadline)) {
        decoder.kill();
        decoder.waitForFinished(kDeadline);
        return {};
    }
    QList<QImage> images;
    while (decoder.canReadLine()) {
        const QJsonObject message = QJsonDocument::fromJson(decoder.readLine()).object();
        const QByteArray pixels = decoder.read(message.value("bytes").toInteger());
        const QSize size(message.value("width").toInt(), message.value("height").toInt());
        images << (size.isEmpty() ? QImage() : QImage(reinterpret_cast<const uchar*>(pixels.constData()), size.width(), size.height(), size.width() * 4, QImage::Format_RGBA8888).copy());
    }
    return images;
}

// As the viewer asks for a photo: in full, or scaled to an edge.
QImage GifClearPixelsTests::decoded(const QString& path, int edge) {
    QProcess decoder;
    decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), edge ? QStringList{"--tier", "fit", "--edge", QString::number(edge), path} : QStringList{path});
    QImage image;
    detail::TransferSegment memory(detail::newTransferKey());
    if (memory.create(nextMessage(decoder).value("bytes").toInteger())) {
        decoder.write(QJsonDocument(QJsonObject{{"key", memory.key()}}).toJson(QJsonDocument::Compact) + '\n');
        const QJsonObject message = nextMessage(decoder);
        if (message.value("phase").toString() == "decoded")
            image = QImage(static_cast<const uchar*>(memory.constData()), message["width"].toInt(), message["height"].toInt(), QImage::Format_RGBA8888).copy();
    }
    decoder.write("ok\n");
    decoder.closeWriteChannel();
    decoder.waitForFinished(kDeadline);
    return image;
}

// One process reads files with other colours in turn.
void GifClearPixelsTests::thumbnail() {
    QFETCH(Gif, gif);
    QStringList paths;
    QList<QImage> expected;
    for (int n = 0; n < 8; ++n) {
        paths << write(QStringLiteral("thumbnail%1.gif").arg(n), file(gif, n));
        const QImage first = drawn(gif, n).first();
        expected << (gif.canvas.width() > 256 ? first.scaled(256, qRound(gif.canvas.height() * 256.0 / gif.canvas.width()), Qt::IgnoreAspectRatio, Qt::SmoothTransformation) : first);
    }
    const auto shown = thumbnails(paths);
    QCOMPARE(shown.size(), paths.size());
    for (qsizetype n = 0; n < shown.size(); ++n) QCOMPARE(difference(shown[n], expected[n]), QString());
}

void GifClearPixelsTests::photo() {
    QFETCH(Gif, gif);
    for (int n = 0; n < 2; ++n) {
        const QString path = write(QStringLiteral("photo%1.gif").arg(n), file(gif, n));
        const QImage first = drawn(gif, n).first();
        QCOMPARE(difference(decoded(path, 0), first), QString());
        if (n > 0) break; // once is enough for the other size
        QImage scaled = first;
        if (gif.canvas.width() > kEdge) scaled = first.scaled(gif.canvas.scaled(kEdge, kEdge, Qt::KeepAspectRatio), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        QCOMPARE(difference(decoded(path, kEdge), scaled), QString());
    }
}

void GifClearPixelsTests::playedFrames() {
    QFETCH(Gif, gif);
    if (gif.frames.size() == 1) gif.frames << gif.frames.first(); // else it isn't an animation
    for (int n = 0; n < 3; ++n) {
        const auto expected = drawn(gif, n);
        AnimationController controller;
        QSignalSpy loaded(&controller, &AnimationController::loaded);
        controller.load(write(QStringLiteral("played%1.gif").arg(n), file(gif, n)), quint64(n) + 1);
        QVERIFY(loaded.count() == 1 || loaded.wait(kDeadline));
        controller.pause();
        QCOMPARE(controller.frameCount(), int(gif.frames.size()));
        for (int frame = 0; frame < gif.frames.size(); ++frame) {
            controller.jumpToFrame(frame);
            QCOMPARE(controller.currentDelayMs(), 200);
            QCOMPARE(controller.frameImage().format(), QImage::Format_RGBA8888);
            QCOMPARE(difference(controller.frameImage(), expected[frame]), QString());
        }
    }
}

// Many frames, which the viewer reads one after the other, for the reader can't jump to one.
void GifClearPixelsTests::longAnimation() {
    for (const bool clear : {true, false}) {
        Gif gif{{40, 30}, 8, 200, {}};
        for (int n = 0; n < 64; ++n) gif.frames << Frame{{n % 20, n % 10, 10, 10}, clear ? 2 : -1, 2};
        const auto expected = drawn(gif, 1);
        const QString path = write("long.gif", file(gif, 1));
        AnimationController controller;
        QSignalSpy loaded(&controller, &AnimationController::loaded);
        controller.load(path, 1);
        QVERIFY(loaded.count() == 1 || loaded.wait(kDeadline));
        controller.pause();
        QCOMPARE(controller.frameCount(), 64);
        for (int frame = 0; frame < 64; ++frame) {
            controller.jumpToFrame(frame);
            QCOMPARE(difference(controller.frameImage(), expected[frame]), QString());
        }
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        QImageReader reader;
        QVERIFY(detail::selectFormat(reader, source));
        QVERIFY(!reader.jumpToImage(1));
    }
}

// Every alpha value, in rows that need a change and rows that don't.
void GifClearPixelsTests::onlyClearPixelsChange() {
    QImageReader gif(QString(), "gif");
    QImage image(256, 8, QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) image.setPixel(x, y, y < 3 && x == 0 ? 0 : qRgba(200 - y, x, 7 + y, x));
    image.setDotsPerMeterX(1234);
    image.setColorSpace(QColorSpace::DisplayP3);
    const QImage before = image, shown = detail::withPlainClearPixels(gif, image);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) QCOMPARE(shown.pixel(x, y), x == 0 ? 0U : before.pixel(x, y));
    QCOMPARE(shown.dotsPerMeterX(), 1234);
    QCOMPARE(shown.colorSpace(), QColorSpace(QColorSpace::DisplayP3));
    QCOMPARE(before.pixel(0, 7), qRgba(193, 0, 14, 0)); // the reader's own picture stays as it is
    QVERIFY(detail::withPlainClearPixels(gif, shown).constBits() == shown.constBits()); // no copy without need
    QVERIFY(detail::withPlainClearPixels(gif, QImage()).isNull());
}

void GifClearPixelsTests::otherPicturesAreNotTouched() {
    QImageReader gif(QString(), "gif"), png(QString(), "png");
    for (const auto format : {QImage::Format_RGB32, QImage::Format_ARGB32_Premultiplied}) { // the first byte of RGB32 says nothing
        QImage image(10, 10, format);
        std::fill_n(reinterpret_cast<quint32*>(image.bits()), 100, 0x00010203);
        QVERIFY(detail::withPlainClearPixels(gif, image).constBits() == std::as_const(image).constBits());
    }
    QImage clear(10, 10, QImage::Format_ARGB32);
    clear.fill(0x00123456);
    QVERIFY(detail::withPlainClearPixels(png, clear).constBits() == std::as_const(clear).constBits());
    QVERIFY(detail::withPlainClearPixels(gif, clear).constBits() != std::as_const(clear).constBits());
}

// Every other file goes to the reader as it is, and no file is read differently because of how it is asked for.
void GifClearPixelsTests::onlyThatFileGetsAFrame() {
    QFETCH(Gif, gif);
    QFETCH(bool, front);
    QByteArray bytes = file(gif, 1);
    QBuffer source(&bytes);
    QVERIFY(source.open(QIODevice::ReadOnly));
    QImageReader reader;
    QVERIFY(detail::selectFormat(reader, source));
    QCOMPARE(reader.device() != &source, front);
    QCOMPARE(reader.size(), gif.canvas);
    QCOMPARE(detail::pictureCount(reader), int(gif.frames.size()));
    QIODevice& device = *reader.device();
    const QByteArray all = device.seek(0) ? device.readAll() : QByteArray();
    QCOMPARE(all.size(), device.size());
    for (qint64 at = 0; at < all.size(); at += 7) QVERIFY(device.seek(at) && device.read(11) == all.mid(at, 11));
    QVERIFY(device.seek(0));
    if (!front) QCOMPARE(all, bytes);
    int pictures = 0;
    while (!detail::readPage(reader).isNull()) ++pictures;
    QCOMPARE(pictures, int(gif.frames.size()));
}

void GifClearPixelsTests::extensionsInFront_data() {
    QTest::addColumn<QByteArray>("extensions");
    QTest::addColumn<bool>("opaque");
    QTest::addColumn<bool>("refused");
    const QByteArray clear("\x21\xF9\x04\1\5\0\2\0", 8), opaque("\x21\xF9\x04\0\5\0\0\0", 8);
    QTest::newRow("none") << QByteArray() << true << false;
    QTest::newRow("transparent, then opaque") << clear + opaque << true << false;
    QTest::newRow("opaque, then transparent") << opaque + clear << false << false;
    QTest::newRow("transparent, then a comment") << clear + QByteArray("\x21\xFE\2ab\0", 6) << false << false;
    QTest::newRow("5 bytes") << QByteArray("\x21\xF9\x05\0\5\0\0\0\0", 9) << true << false;
    QTest::newRow("3 bytes") << QByteArray("\x21\xF9\x03\0\5\0\0", 7) << true << false;
    QTest::newRow("a second block") << QByteArray("\x21\xF9\x04\0\5\0\0\2\1\1\0", 11) << true << false;
    QTest::newRow("very many blocks") << "\x21\xFE" + QByteArray("\1a").repeated(70000) + '\0' << true << false;
    QTest::newRow("very many extensions") << QByteArray("\x21\xFE\0", 3).repeated(70000) + opaque << true << false;
    QTest::newRow("very many blocks, then transparent") << "\x21\xFE" + QByteArray("\1a").repeated(70000) + '\0' + clear << false << false;
    QTest::newRow("empty comment") << QByteArray("\x21\xFE\0", 3) << true << false;
    QTest::newRow("empty control") << QByteArray("\x21\xF9\0", 3) << true << true;
    QTest::newRow("empty control and a 0") << QByteArray("\x21\xF9\0\0", 4) << true << true;
    QTest::newRow("opaque, then empty control and a 0") << opaque + QByteArray("\x21\xF9\0\0", 4) << true << true;
    QTest::newRow("empty application") << QByteArray("\x21\xFF\0", 3) << true << true;
    QTest::newRow("empty application and a 0") << QByteArray("\x21\xFF\0\0", 4) << true << true;
}

// The reader decides whether the canvas is opaque, whatever stands in front of the first frame. Damaged extensions that
// can be read in more than one way are refused.
void GifClearPixelsTests::extensionsInFront() {
    QFETCH(QByteArray, extensions);
    QFETCH(bool, opaque);
    QFETCH(bool, refused);
    const Gif gif{{40, 30}, 2, 2, {{{5, 5, 20, 20}}}};
    const QByteArray bytes = file(gif, 1).replace(13 + 12 + kBeforeControl, 8, extensions);
    const Both both = readBoth(bytes);
    QCOMPARE(both.refused, refused);
    if (refused) return;
    QCOMPARE(both.alone.format(), opaque ? QImage::Format_RGB32 : QImage::Format_ARGB32);
    QCOMPARE(freeArea(both, bytes, gif.frames.first().place), QString());
}

// Without a table for all frames the free area has a fixed colour anyway, so that nothing has to be refused.
void GifClearPixelsTests::emptyExtensionWithoutTable() {
    const Gif gif{{40, 30}, 0, 0, {{{5, 5, 20, 20}}}};
    const QByteArray bytes = file(gif, 1).replace(13 + kBeforeControl, 8, QByteArray("\x21\xF9\0\0", 4));
    const Both both = readBoth(bytes);
    QVERIFY(!both.refused && !both.alone.isNull());
    QCOMPARE(freeArea(both, bytes, gif.frames.first().place), QString());
}

// Bytes that the file no longer has when they are read don't count.
void GifClearPixelsTests::fileThatShrinks() {
    const QByteArray bytes = file({{40, 30}, 2, 2, {{{5, 5, 20, 20}}}}, 1);
    const qsizetype needed = 13 + 12 + kBeforeControl + 8 + 10; // up to the end of the first frame's header
    for (qsizetype held = 0; held <= bytes.size(); ++held) {
        Shrunk source(bytes, held);
        QCOMPARE(detail::FilledCanvasGif::front(source).has_value(), held >= needed);
    }
}

// Cut off anywhere: no picture, or one whose free area and missing pixels have the background colour.
void GifClearPixelsTests::cutOffGif() {
    const Gif gif{{40, 30}, 2, 2, {{{5, 5, 20, 20}}}};
    const QByteArray whole = file(gif, 1);
    const QImage complete = drawn(gif, 1).first();
    const QRgb background = complete.pixel(0, 0);
    int shown = 0;
    for (qsizetype size = 0; size <= whole.size(); ++size) {
        QByteArray bytes = whole.first(size);
        QBuffer source(&bytes);
        QVERIFY(source.open(QIODevice::ReadOnly));
        QImageReader reader;
        if (!detail::selectFormat(reader, source)) continue;
        const QImage image = detail::readImage(reader);
        source.seek(0);
        QCOMPARE(image.isNull(), QImageReader(&source, "gif").read().isNull());
        if (image.isNull()) continue;
        ++shown;
        QCOMPARE(image.size(), complete.size());
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) QVERIFY(image.pixel(x, y) == background || image.pixel(x, y) == complete.pixel(x, y));
    }
    QVERIFY(shown > 100);
    QCOMPARE(background, colour(colours(2, 1), 2));
}

// Extensions built by chance, and any byte of the headers changed: the file is read as the reader does it, and the free
// area is right, or it is refused for an empty extension.
void GifClearPixelsTests::damagedHeader() {
    const Gif gif{{40, 30}, 2, 2, {{{5, 5, 20, 20}}}};
    const QByteArray whole = file(gif, 1);
    const qsizetype control = 13 + 12 + kBeforeControl, frame = control + 8;
    QCOMPARE(whole[frame], ',');
    QRandomGenerator random(1);
    int opaque = 0, transparent = 0, refused = 0;
    for (int n = 0; n < 2000; ++n) {
        QByteArray extensions;
        for (int count = random.bounded(5); count > 0; --count) {
            extensions += '!';
            extensions += random.bounded(3) ? '\xF9' : random.bounded(2) ? '\xFF' : char(random.bounded(256));
            for (int blocks = random.bounded(4); blocks > 0; --blocks) {
                const int length = random.bounded(8);
                extensions += char(length);
                for (int i = 0; i < length; ++i) extensions += char(random.bounded(256));
            }
            extensions += '\0';
        }
        const QByteArray bytes = QByteArray(whole).replace(control, 8, extensions);
        const Both both = readBoth(bytes);
        if (both.refused) {
            QVERIFY2(hasEmptyExtension(bytes), extensions.toHex(' ').constData());
            ++refused;
            continue;
        }
        QVERIFY2(freeArea(both, bytes, gif.frames.first().place).isEmpty(), extensions.toHex(' ').constData());
        if (!both.alone.isNull()) ++(both.alone.format() == QImage::Format_RGB32 ? opaque : transparent);
    }
    QVERIFY(opaque > 200 && transparent > 200 && refused > 200);

    for (qsizetype at = 6; at < frame + 10; ++at)
        for (const char value : {'\0', '\1', '\3', '\5', '\x7F', '\x80', '\xFF', ',', '!', ';'}) {
            QByteArray bytes = whole;
            bytes[at] = value;
            const Both both = readBoth(bytes);
            const auto number = [&](qsizetype place) { return uchar(bytes[place]) | uchar(bytes[place + 1]) << 8; };
            QRect place(number(frame + 1), number(frame + 3), number(frame + 5), number(frame + 7));
            if (place.size() != gif.frames.first().place.size()) place.setSize({qMax(1, place.width()), gif.canvas.height()}); // the reader draws surplus pixels below
            if (both.refused && (hasEmptyExtension(bytes) || both.alone.isNull())) continue;
            const QString wrong = freeArea(both, bytes, place);
            QVERIFY2(wrong.isEmpty(), qPrintable(QStringLiteral("byte %1 is %2: %3").arg(at).arg(uchar(value)).arg(wrong)));
        }
}

void GifClearPixelsTests::cutOffBmp_data() {
    QTest::addColumn<int>("header");
    QTest::addColumn<bool>("masks");
    QTest::addColumn<bool>("topRowFirst");
    for (const int header : {108, 124})
        for (const bool masks : {true, false})
            for (const bool top : {false, true})
                QTest::addRow("version %d, %s, %s", header == 108 ? 4 : 5, masks ? "masks in use" : "masks not in use", top ? "top row first" : "bottom row first") << header << masks << top;
}

// Each row that the file holds is right, and each other one is empty. A file without any pixels may be refused.
void GifClearPixelsTests::cutOffBmp() {
    QFETCH(int, header);
    QFETCH(bool, masks);
    QFETCH(bool, topRowFirst);
    const QSize size(40, 30);
    const int line = size.width() * 4, start = 14 + header;
    QImage picture(size, QImage::Format_ARGB32);
    for (int y = 0; y < size.height(); ++y)
        for (int x = 0; x < size.width(); ++x) picture.setPixel(x, y, qRgba(x * 6, y * 8, 90, 255 - x * 4));
    const QByteArray whole = bmp(picture, header, masks, topRowFirst);
    QImage other = picture;
    other.fill(0xC0A0B0D0);
    const QString filled = write("whole.bmp", bmp(other, header, masks, topRowFirst));
    QStringList paths;
    QList<int> rows;
    for (const int bytes : {30 * line, 29 * line + 77, 17 * line, 12 * line + 4, 12 * line + 3, line, 1, 0}) {
        paths << filled << write(QStringLiteral("cut%1.bmp").arg(bytes), whole.first(start + bytes));
        rows << bytes / line;
    }
    const auto shown = thumbnails(paths);
    QCOMPARE(shown.size(), paths.size());
    const QImage right = shown[1];
    QCOMPARE(right.size(), size);
    QCOMPARE(difference(right, picture), QString());
    for (qsizetype n = 0; n < rows.size(); ++n) {
        const QImage& image = shown[n * 2 + 1];
        if (image.isNull() && rows[n] == 0) continue;
        QCOMPARE(image.size(), size);
        for (int y = 0; y < size.height(); ++y) {
            const bool held = (topRowFirst ? y : size.height() - 1 - y) < rows[n];
            for (int x = 0; x < size.width(); ++x) QCOMPARE(pixel(image, x, y), held ? pixel(right, x, y) : 0U);
        }
    }
}

QTEST_GUILESS_MAIN(GifClearPixelsTests)
#include "gif_clear_pixels_tests.moc"
