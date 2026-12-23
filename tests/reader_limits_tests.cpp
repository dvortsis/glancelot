// READER-LIMITS: the search for RAW previews is bounded, and an animation's canvas is filled where no frame covers it.
#include <QtTest>
#include <QBuffer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtEndian>
#include "glancelot/animation_controller.hpp"
#include "glancelot/raw_preview.hpp"
#include "image_formats.hpp"

namespace {
constexpr int kDeadline = 20000;
const QSize kCanvas(200, 160);

QByteArray le(quint32 value, int bytes) {
    QByteArray out(4, '\0');
    qToLittleEndian(value, out.data());
    return out.left(bytes);
}

QImage scene(QSize size, int seed) {
    QImage image(size, QImage::Format_RGB32);
    for (int y = 0; y < size.height(); ++y)
        for (int x = 0; x < size.width(); ++x) image.setPixel(x, y, qRgb((x * 7 + seed * 50) % 256, (y * 5 + seed * 90) % 256, (x + y + seed * 30) % 256));
    return image;
}

QByteArray saved(const QImage& image, const char* format) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    return image.save(&buffer, format, 100) ? bytes : QByteArray(); // WebP: lossless
}

QByteArray chunk(const char* name, const QByteArray& data) { return name + le(quint32(data.size()), 4) + data + QByteArray(data.size() % 2, '\0'); }

struct Placed {
    QImage picture;
    QPoint at; // even numbers
    bool readable = true;
};

// An animated WebP file, which says that it has alpha or not.
QByteArray animation(const QList<Placed>& frames, bool alpha) {
    QByteArray chunks = chunk("VP8X", le(alpha ? 0x12 : 0x02, 4) + le(quint32(kCanvas.width() - 1), 3) + le(quint32(kCanvas.height() - 1), 3)) + chunk("ANIM", QByteArray(6, '\0'));
    for (const Placed& frame : frames) {
        const QByteArray file = saved(frame.picture, "webp");
        const qsizetype start = file.indexOf("VP8L");
        if (start < 0) return {};
        QByteArray image = file.mid(start);
        if (!frame.readable) image.replace(13, image.size() - 13, QByteArray(image.size() - 13, '\xFF')); // after the size
        chunks += chunk("ANMF", le(quint32(frame.at.x() / 2), 3) + le(quint32(frame.at.y() / 2), 3) + le(quint32(frame.picture.width() - 1), 3)
                                    + le(quint32(frame.picture.height() - 1), 3) + le(100, 3) + le(0, 1) + image);
    }
    return "RIFF" + le(quint32(chunks.size() + 4), 4) + "WEBP" + chunks;
}

QImage canvasWith(const QList<Placed>& frames) {
    QImage canvas(kCanvas, QImage::Format_ARGB32);
    canvas.fill(0);
    for (const Placed& frame : frames)
        for (int y = 0; frame.readable && y < frame.picture.height(); ++y)
            for (int x = 0; x < frame.picture.width(); ++x) canvas.setPixel(frame.at + QPoint(x, y), frame.picture.pixel(x, y));
    return canvas;
}

// Every pixel, with the colour of clear ones too. Empty if they are the same.
QString difference(const QImage& shown, const QImage& expected) {
    if (shown.size() != expected.size()) return QStringLiteral("another size");
    const QImage is = shown.convertToFormat(QImage::Format_RGBA8888), wanted = expected.convertToFormat(QImage::Format_RGBA8888);
    for (int y = 0; y < is.height(); ++y)
        for (int x = 0; x < is.width(); ++x) {
            const quint32 a = qFromBigEndian<quint32>(is.constScanLine(y) + x * 4), b = qFromBigEndian<quint32>(wanted.constScanLine(y) + x * 4);
            if (a != b) return QStringLiteral("pixel %1, %2 is %3, not %4").arg(x).arg(y).arg(a, 8, 16).arg(b, 8, 16);
        }
    return {};
}

// A TIFF header with directories, each a list of (tag, count, value). Data goes in front of them.
struct RawFile {
    QByteArray bytes = QByteArray("II*\0", 4) + QByteArray(4, '\0');
    struct Entry { quint16 tag; quint32 count; quint32 value; };

    quint32 add(const QByteArray& data) {
        bytes += data;
        return quint32(bytes.size() - data.size());
    }
    void first(quint32 directory) { bytes.replace(4, 4, le(directory, 4)); }
    static QByteArray directory(const QList<Entry>& entries, quint32 next = 0) {
        QByteArray out = le(quint32(entries.size()), 2);
        for (const Entry& entry : entries) out += le(entry.tag, 2) + le(4, 2) + le(entry.count, 4) + le(entry.value, 4);
        return out + le(next, 4);
    }
    static QList<Entry> preview(quint32 at, const QByteArray& jpeg) { return {{0x0201, 1, at}, {0x0202, 1, quint32(jpeg.size())}}; }
};

QSize previewSize(const QByteArray& raw) {
    const auto result = glancelot::RawPreviewExtractor::extractPreviewFromData(reinterpret_cast<const uchar*>(raw.constData()), raw.size());
    return result.success ? QSize(result.width, result.height) : QSize();
}
} // namespace

class ReaderLimitsTests final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void thumbnailCanvasIsFilled();
    void pictureCanvasIsFilled();
    void playedCanvasIsFilled_data();
    void playedCanvasIsFilled();
    void coveredCanvasIsReadOnce_data();
    void coveredCanvasIsReadOnce();
    void previewSearchEnds_data();
    void previewSearchEnds();
    void directoriesAreLimited_data();
    void directoriesAreLimited();

private:
    QString write(const QString& name, const QByteArray& bytes);
    // The pictures that one decoder process answers with, in order.
    QList<QImage> thumbnails(const QStringList& paths);

    QTemporaryDir m_folder;
    const Placed m_first{scene({40, 30}, 1), {20, 10}};
    const Placed m_second{scene({30, 30}, 2), {100, 80}};
};

void ReaderLimitsTests::initTestCase() {
    QVERIFY(m_folder.isValid());
    qputenv("GLANCELOT_CONFIG_DIR", m_folder.filePath("config").toUtf8());
    QVERIFY(!animation({m_first, m_second}, false).isEmpty());
}

QString ReaderLimitsTests::write(const QString& name, const QByteArray& bytes) {
    QFile file(m_folder.filePath(name));
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() ? file.fileName() : QString();
}

QList<QImage> ReaderLimitsTests::thumbnails(const QStringList& paths) {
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

// The pixels that no frame covers have one fixed colour.
void ReaderLimitsTests::thumbnailCanvasIsFilled() {
    QStringList paths;
    for (int round = 0; round < 2; ++round) {
        for (int n = 1; n <= 2; ++n) paths << write(QStringLiteral("photo%1%2.png").arg(round).arg(n), saved(scene(kCanvas, round * 10 + n), "png"));
        paths << write(QStringLiteral("part%1.webp").arg(round), animation({m_first, m_second}, false));
    }
    const QList<QImage> shown = thumbnails(paths);
    QCOMPARE(shown.size(), paths.size());
    for (const int n : {2, 5}) QCOMPARE(difference(shown[n], canvasWith({m_first})), QString());
}

// As the decoder reads a photo, also when it is scaled.
void ReaderLimitsTests::pictureCanvasIsFilled() {
    QByteArray bytes = animation({m_first, m_second}, false);
    for (int round = 0; round < 4; ++round) {
        { const QImage before = scene(kCanvas, round), other = scene(kCanvas, round + 4); }
        QBuffer source(&bytes);
        QVERIFY(source.open(QIODevice::ReadOnly));
        QImageReader reader;
        QVERIFY(glancelot::detail::selectFormat(reader, source));
        if (round == 3) reader.setScaledSize(kCanvas / 2);
        const QImage image = glancelot::detail::readImage(reader);
        QVERIFY(reader.device() == &source);
        if (round < 3) QCOMPARE(difference(image, canvasWith({m_first})), QString());
        else {
            QCOMPARE(image.size(), kCanvas / 2);
            QCOMPARE(image.pixel(95, 75), 0U);
        }
    }
}

void ReaderLimitsTests::playedCanvasIsFilled_data() {
    QTest::addColumn<bool>("readable");
    QTest::newRow("small first frame") << true;
    QTest::newRow("unreadable first frame") << false;
}

void ReaderLimitsTests::playedCanvasIsFilled() {
    QFETCH(bool, readable);
    Placed first = m_first;
    if (!readable) first = {scene(kCanvas, 3), {0, 0}, false}; // it would have covered the canvas
    const QString path = write(QStringLiteral("played%1.webp").arg(readable), animation({first, m_second}, false));
    for (int round = 0; round < 3; ++round) {
        { const QImage before = scene(kCanvas, round), other = scene(kCanvas, round + 4); }
        glancelot::AnimationController controller;
        QSignalSpy loaded(&controller, &glancelot::AnimationController::loaded);
        controller.load(path, quint64(round) + 1);
        QTRY_COMPARE_WITH_TIMEOUT(loaded.count(), 1, kDeadline);
        controller.pause();
        QCOMPARE(controller.frameCount(), 2);
        controller.jumpToFrame(0);
        if (readable) QCOMPARE(difference(controller.frameImage(), canvasWith({first})), QString());
        else QVERIFY(controller.frameImage().isNull());
        controller.jumpToFrame(1);
        QCOMPARE(difference(controller.frameImage(), canvasWith({first, m_second})), QString());
        QCOMPARE(controller.currentDelayMs(), 100);
    }
}

void ReaderLimitsTests::coveredCanvasIsReadOnce_data() {
    QTest::addColumn<bool>("alpha");
    QTest::addColumn<bool>("covered");
    QTest::newRow("covered") << false << true;
    QTest::newRow("covered, with alpha") << true << true;
    QTest::newRow("open, with alpha") << true << false;
}

// These files are left to the reader as they are.
void ReaderLimitsTests::coveredCanvasIsReadOnce() {
    QFETCH(bool, alpha);
    QFETCH(bool, covered);
    const Placed first = covered ? Placed{scene(kCanvas, 3), {0, 0}} : m_first;
    QByteArray bytes = animation({first, m_second}, alpha);
    QBuffer source(&bytes), copy;
    QVERIFY(source.open(QIODevice::ReadOnly));
    QImageReader reader;
    QVERIFY(glancelot::detail::selectFormat(reader, source));
    const QImage image = reader.read();
    QVERIFY(!glancelot::detail::restartOnFilledCanvas(reader, image, copy));
    QCOMPARE(difference(image, canvasWith({first})), QString());
    QCOMPARE(difference(reader.read(), canvasWith({first, m_second})), QString()); // it goes on where it was
}

void ReaderLimitsTests::previewSearchEnds_data() {
    QTest::addColumn<QByteArray>("raw");
    QTest::addColumn<QSize>("size");
    const QByteArray jpeg = saved(scene({96, 64}, 5), "jpg");
    RawFile linked;
    const quint32 at = linked.add(jpeg);
    const quint32 preview = linked.add(RawFile::directory(RawFile::preview(at, jpeg)));
    const quint32 list = quint32(linked.bytes.size()), main = list + 19 * 4;
    linked.add(le(main, 4).repeated(18) + le(preview, 4));
    linked.add(RawFile::directory({{0x014A, 19, list}}, main));
    linked.first(main);
    QTest::newRow("directories") << linked.bytes << QSize(96, 64);
    RawFile empty;
    empty.add(jpeg);
    const quint32 itself = quint32(empty.bytes.size());
    empty.add(RawFile::directory({}, itself) + QByteArray(2000, 'R'));
    empty.first(itself);
    QTest::newRow("directory without entries") << empty.bytes << QSize(96, 64); // the scan finds it
    const auto starts = [](char marker) { return QByteArray(16, 'R') + (QByteArray("\xFF\xD8\xFF", 3) + marker).repeated(512 * 1024); };
    QTest::newRow("scan") << starts('\xDA') + jpeg + QByteArray(2000, 'R') << QSize(96, 64);
    // A picture without its end, with a whole one in its first segment: a file that was cut off.
    const QByteArray outer = saved(scene({200, 160}, 6), "jpg"), segment = "Exif" + QByteArray(2, '\0') + jpeg;
    QByteArray size(2, '\0');
    qToBigEndian(quint16(segment.size() + 2), size.data());
    QTest::newRow("scan of a file cut off") << QByteArray(16, 'R') + outer.left(2) + QByteArray("\xFF\xE1", 2) + size + segment + outer.sliced(2, outer.size() / 2)
                                            << QSize(96, 64);
    const QByteArray header("\xFF\xD8\xFF\xC0\0\x08\x08\0\x64\0\x64\x01", 12);
    QTest::newRow("scan without ends") << QByteArray(16, 'R') + header.repeated(1024 * 1024) << QSize(0, 0);
    QTest::newRow("scan with long headers") << starts('\xE0') + QByteArray(250000, 'R') << QSize(0, 0); // nothing to find
}

// In a decoder process, with a deadline.
void ReaderLimitsTests::previewSearchEnds() {
    QFETCH(QByteArray, raw);
    QFETCH(QSize, size);
    const QList<QImage> shown = thumbnails({write("search.dng", raw)});
    QCOMPARE(shown.size(), 1);
    QCOMPARE(shown.first().isNull() ? QSize(0, 0) : shown.first().size(), size);
}

void ReaderLimitsTests::directoriesAreLimited_data() {
    QTest::addColumn<int>("directories");
    QTest::addColumn<QSize>("size");
    QTest::newRow("up to the limit") << 256 << QSize(128, 96);
    QTest::newRow("over the limit") << 257 << QSize(96, 64); // the last one isn't read
}

// A chain with a small preview in the first directory and a larger one in the last.
void ReaderLimitsTests::directoriesAreLimited() {
    QFETCH(int, directories);
    const QByteArray small = saved(scene({96, 64}, 5), "jpg"), large = saved(scene({128, 96}, 6), "jpg");
    RawFile raw;
    const quint32 smallAt = raw.add(small), largeAt = raw.add(large);
    raw.first(quint32(raw.bytes.size()));
    for (int n = 1; n <= directories; ++n) {
        const auto entries = n == 1 ? RawFile::preview(smallAt, small) : n == directories ? RawFile::preview(largeAt, large) : QList<RawFile::Entry>{};
        const quint32 end = quint32(raw.bytes.size() + 2 + entries.size() * 12 + 4);
        raw.add(RawFile::directory(entries, n == directories ? 0 : end));
    }
    QTEST(previewSize(raw.bytes), "size");
}

QTEST_GUILESS_MAIN(ReaderLimitsTests)
#include "reader_limits_tests.moc"
