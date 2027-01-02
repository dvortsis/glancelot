// READER-LIMITS: the search for RAW previews is bounded, and an animation's canvas is filled where no frame covers it.
#include <QtTest>
#include <QBuffer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtEndian>
#include <filesystem>
#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN // without it, small is a macro
#include <windows.h>
#include <winioctl.h>
#else
#include <sys/stat.h>
#endif
#include "glancelot/animation_controller.hpp"
#include "glancelot/raw_preview.hpp"
#include "../src/worker/picture_reader.hpp"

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
    struct Entry { quint16 tag; quint32 count; quint32 value; quint16 type = 4; };

    quint32 add(const QByteArray& data) {
        bytes += data;
        return quint32(bytes.size() - data.size());
    }
    void first(quint32 directory) { bytes.replace(4, 4, le(directory, 4)); }
    static QByteArray directory(const QList<Entry>& entries, quint32 next = 0) {
        QByteArray out = le(quint32(entries.size()), 2);
        for (const Entry& entry : entries) out += le(entry.tag, 2) + le(entry.type, 2) + le(entry.count, 4) + le(entry.value, 4);
        return out + le(next, 4);
    }
    static QList<Entry> preview(quint32 at, const QByteArray& jpeg) { return {{0x0201, 1, at}, {0x0202, 1, quint32(jpeg.size())}}; }
};

// A file that can be read a number of times only, and only up to a place.
class Failing final : public QBuffer {
public:
    using QBuffer::QBuffer;
    int left = 0;
    qint64 end = 0;

protected:
    qint64 readData(char* data, qint64 most) override { return left-- > 0 && pos() < end ? QBuffer::readData(data, qMin(most, end - pos())) : -1; }
};

// Makes the file longer without taking up space for it. False if the file system can't do that.
bool lengthen(const QString& path, qint64 size) {
    const std::filesystem::path native(path.toStdU16String());
#ifdef Q_OS_WIN
    const HANDLE file = CreateFileW(native.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD returned = 0;
    LARGE_INTEGER end;
    end.QuadPart = size;
    const bool done = DeviceIoControl(file, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &returned, nullptr) && SetFilePointerEx(file, end, nullptr, FILE_BEGIN) && SetEndOfFile(file);
    FILE_STANDARD_INFO info{};
    const bool known = GetFileInformationByHandleEx(file, FileStandardInfo, &info, sizeof(info));
    CloseHandle(file);
    return done && known && info.EndOfFile.QuadPart == size && info.AllocationSize.QuadPart < 1024 * 1024;
#else
    std::error_code error;
    std::filesystem::resize_file(native, std::uintmax_t(size), error);
    struct stat info {};
    return !error && stat(native.c_str(), &info) == 0 && info.st_size == size && qint64(info.st_blocks) * 512 < 1024 * 1024;
#endif
}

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
    void fileThatCannotBeReadGivesNoPicture();
    void playedCanvasIsFilled_data();
    void playedCanvasIsFilled();
    void coveredCanvasIsReadOnce_data();
    void coveredCanvasIsReadOnce();
    void previewSearchEnds_data();
    void previewSearchEnds();
    void directoriesAreLimited_data();
    void directoriesAreLimited();
    void entriesAreLimited_data();
    void entriesAreLimited();
    void linkedDirectoriesAreRead_data();
    void linkedDirectoriesAreRead();
    void otherDataIsNoDirectory();
    void linkedDirectoriesComeFirst();
    void sensorDataIsNoPreview_data();
    void sensorDataIsNoPreview();
    void statedLengthHasALimit();
    void statedLengthFitsIntoTheFile();
    void previewsAreFoundAnywhere_data();
    void previewsAreFoundAnywhere();
    void bytesByChanceAreNoPreview();
    void gapsBetweenHeadersAreAllowed();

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
    QList<QImage> expected;
    for (int n = 0; n < 6; ++n) {
        const Placed first = n % 2 ? m_first : Placed{scene(kCanvas, n + 3), {0, 0}}; // with a part of the canvas open, and covered
        paths << write(QStringLiteral("canvas%1.webp").arg(n), animation({first, m_second}, false));
        expected << canvasWith({first});
    }
    const QList<QImage> shown = thumbnails(paths);
    QCOMPARE(shown.size(), paths.size());
    for (int n = 0; n < 6; ++n) QCOMPARE(difference(shown[n], expected[n]), QString());
}

// As the decoder reads a photo, also when it is scaled.
void ReaderLimitsTests::pictureCanvasIsFilled() {
    for (int round = 0; round < 6; ++round) {
        const Placed first = round % 2 ? m_first : Placed{scene(kCanvas, round + 3), {0, 0}};
        QByteArray bytes = animation({first, m_second}, false);
        QBuffer source(&bytes);
        QVERIFY(source.open(QIODevice::ReadOnly));
        QImageReader reader;
        QVERIFY(glancelot::detail::selectFormat(reader, source));
        if (round == 5) reader.setScaledSize(kCanvas / 2);
        const QImage image = glancelot::detail::readImage(reader);
        QVERIFY(reader.device() == &source);
        if (round < 5) QCOMPARE(difference(image, canvasWith({first})), QString());
        else {
            QCOMPARE(image.size(), kCanvas / 2);
            QCOMPARE(image.pixel(95, 75), 0U);
        }
    }
}

// Wherever reading fails: the right picture or none.
void ReaderLimitsTests::fileThatCannotBeReadGivesNoPicture() {
    QByteArray bytes = animation({m_first, m_second}, false);
    int shown = 0, failed = 0;
    for (int reads = 0; reads < 40; ++reads)
        for (const bool play : {false, true}) {
            Failing source(&bytes);
            QVERIFY(source.open(QIODevice::ReadOnly | QIODevice::Unbuffered));
            source.left = 1000;
            source.end = bytes.size();
            QBuffer copy;
            QImageReader reader;
            QVERIFY(glancelot::detail::selectFormat(reader, source));
            if (play) QCOMPARE(reader.imageCount(), 2);
            source.left = reads % 20;
            if (reads >= 20) source.end = bytes.size() - 1;
            const QImage image = play ? glancelot::detail::readFirstPicture(reader, copy) : glancelot::detail::readImage(reader);
            ++(image.isNull() ? failed : shown);
            QVERIFY(image.isNull() || reads < 20); // a part of the file isn't enough
            if (image.isNull()) QVERIFY(!play || !reader.device()); // no later frame either
            else QCOMPARE(difference(image, canvasWith({m_first})), QString());
        }
    QVERIFY(shown > 0 && failed > 0);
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
    QTest::newRow("open") << false << false;
    QTest::newRow("open, with alpha") << true << false;
}

// The copy is only for files whose first frame leaves a part of the canvas open.
void ReaderLimitsTests::coveredCanvasIsReadOnce() {
    QFETCH(bool, alpha);
    QFETCH(bool, covered);
    const Placed first = covered ? Placed{scene(kCanvas, 3), {0, 0}} : m_first;
    QByteArray bytes = animation({first, m_second}, alpha);
    QBuffer source(&bytes), copy;
    QVERIFY(source.open(QIODevice::ReadOnly));
    QImageReader reader;
    QVERIFY(glancelot::detail::selectFormat(reader, source));
    const QImage image = glancelot::detail::readFirstPicture(reader, copy);
    QCOMPARE(copy.data().isEmpty(), covered);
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
    const QByteArray first = saved(scene({80, 64}, 6), "jpg"); // found if the others aren't, so that there is no scan
    linked.add(RawFile::directory(QList<RawFile::Entry>{{0x014A, 19, list}} + RawFile::preview(main + 2 + 3 * 12 + 4, first), main));
    linked.add(first);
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
    QTest::newRow("scan past 32 MB without an end") << QByteArray(16, 'R') + header + QByteArray(33 * 1024 * 1024, 'R') + jpeg + QByteArray(2000, 'R') << QSize(96, 64);
    QTest::newRow("scan with long headers") << starts('\xE0') + QByteArray(250000, '\xFF') << QSize(0, 0); // nothing to find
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

void ReaderLimitsTests::entriesAreLimited_data() {
    QTest::addColumn<QList<int>>("before"); // entries in each directory before the last one, which has the large preview
    QTest::addColumn<int>("inLast");        // entries before the preview's two
    QTest::addColumn<QSize>("size");
    const QSize small(96, 64), large(128, 96);
    QTest::newRow("up to the limit") << QList<int>(15, 1024) + QList<int>{1022} << 0 << large;
    QTest::newRow("over the limit") << QList<int>(16, 1024) << 0 << small;
    QTest::newRow("over the limit within a directory") << QList<int>(15, 1024) + QList<int>{1000} << 23 << small;
    QTest::newRow("up to the limit of one directory") << QList<int>{2} << 1022 << large;
    QTest::newRow("over the limit of one directory") << QList<int>{2} << 1023 << small;
    QTest::newRow("behind a long directory") << QList<int>{3000} << 0 << large;
}

void ReaderLimitsTests::entriesAreLimited() {
    QFETCH(QList<int>, before);
    QFETCH(int, inLast);
    const QByteArray small = saved(scene({96, 64}, 5), "jpg"), large = saved(scene({128, 96}, 6), "jpg");
    RawFile raw;
    const quint32 smallAt = raw.add(small), largeAt = raw.add(large);
    raw.first(quint32(raw.bytes.size()));
    const RawFile::Entry other{0x0100, 1, 100};
    for (qsizetype n = 0; n < before.size(); ++n) {
        QList<RawFile::Entry> entries = n == 0 ? RawFile::preview(smallAt, small) : QList<RawFile::Entry>{};
        entries.resize(before[n], other);
        raw.add(RawFile::directory(entries, quint32(raw.bytes.size() + 2 + entries.size() * 12 + 4)));
    }
    raw.add(RawFile::directory(QList<RawFile::Entry>(inLast, other) + RawFile::preview(largeAt, large)));
    QTEST(previewSize(raw.bytes), "size");
}

void ReaderLimitsTests::linkedDirectoriesAreRead_data() {
    QTest::addColumn<int>("links");
    QTest::addColumn<int>("type");
    for (const int links : {1, 2, 5})
        for (const int type : {4, 13}) QTest::addRow("%d linked, type %d", links, type) << links << type;
}

// The large preview is in the last linked directory. One link stands in the entry itself, more of them in a list.
void ReaderLimitsTests::linkedDirectoriesAreRead() {
    QFETCH(int, links);
    QFETCH(int, type);
    const QByteArray small = saved(scene({96, 64}, 5), "jpg"), large = saved(scene({128, 96}, 6), "jpg");
    RawFile raw;
    const quint32 smallAt = raw.add(small), largeAt = raw.add(large);
    QByteArray list;
    for (int n = 1; n <= links; ++n) list += le(raw.add(RawFile::directory(n == links ? RawFile::preview(largeAt, large) : QList<RawFile::Entry>{{0x0100, 1, 100}})), 4);
    const quint32 value = links == 1 ? qFromLittleEndian<quint32>(list.constData()) : raw.add(list);
    raw.first(raw.add(RawFile::directory(RawFile::preview(smallAt, small) + QList<RawFile::Entry>{{0x014A, quint32(links), value, quint16(type)}})));
    QCOMPARE(previewSize(raw.bytes), QSize(128, 96));
}

// Links to something else, before the directory with the large preview, don't use up the limits. A 16-bit value
// takes only half of its field.
void ReaderLimitsTests::otherDataIsNoDirectory() {
    const QByteArray small = saved(scene({96, 64}, 5), "jpg"), large = saved(scene({128, 96}, 6), "jpg");
    RawFile raw;
    const quint32 smallAt = raw.add(small), largeAt = raw.add(large);
    QByteArray other;
    quint32 value = 1;
    for (int n = 0; n < 300000; ++n) other += le((value = value * 69069 + 1) >> 16, 2);
    QByteArray list;
    for (int n = 0; n < 19; ++n) {
        other.replace(n * 100, 2, le(quint32(40000 + n), 2)); // as many entries as fit
        list += le(quint32(raw.bytes.size() + n * 100), 4);
    }
    raw.add(other);
    const quint32 listAt = raw.add(list), next = raw.add(RawFile::directory(RawFile::preview(largeAt, large)));
    auto preview = RawFile::preview(smallAt, small);
    preview[1].type = 3;
    preview[1].value |= 0x12340000;
    QVERIFY(small.size() < 65536);
    raw.first(raw.add(RawFile::directory(preview)));
    QCOMPARE(previewSize(raw.bytes), QSize(96, 64));
    raw.first(raw.add(RawFile::directory(preview + QList<RawFile::Entry>{{0x014A, 19, listAt}}, next)));
    QCOMPARE(previewSize(raw.bytes), QSize(128, 96));
}

// The linked directories are read before a chain that is longer than the limit.
void ReaderLimitsTests::linkedDirectoriesComeFirst() {
    const QByteArray large = saved(scene({128, 96}, 6), "jpg");
    RawFile raw;
    const quint32 linked = raw.add(RawFile::directory(RawFile::preview(raw.add(large), large)));
    quint32 next = 0;
    for (int n = 0; n < 300; ++n) next = raw.add(RawFile::directory({{0x0100, 1, 100}}, next));
    const QByteArray small = saved(scene({96, 64}, 5), "jpg");
    const quint32 smallAt = raw.add(small);
    raw.first(raw.add(RawFile::directory(RawFile::preview(smallAt, small) + QList<RawFile::Entry>{{0x014A, 1, linked}}, next)));
    QCOMPARE(previewSize(raw.bytes), QSize(128, 96));
}

void ReaderLimitsTests::sensorDataIsNoPreview_data() {
    QTest::addColumn<int>("links");
    QTest::newRow("one linked directory") << 1;
    QTest::newRow("two linked directories") << 2;
}

// Sensor data as lossless JPEG in the linked directories, and the preview where no directory leads to it.
void ReaderLimitsTests::sensorDataIsNoPreview() {
    QFETCH(int, links);
    const QByteArray sensor = QByteArray("\xFF\xD8\xFF\xC3\0\x0B\x0E\x01\0\x01\x40\x01\0\x11\0\xFF\xDA\0\x08\x01\0\0\x01\0\0", 25) + QByteArray(32768, 'S') + "\xFF\xD9";
    const QByteArray preview = saved(scene({96, 64}, 5), "jpg");
    RawFile raw;
    QByteArray list;
    for (int n = 0; n < links; ++n) {
        const quint32 at = raw.add(sensor);
        list += le(raw.add(RawFile::directory({{0x0103, 1, 7, 3}, {0x0111, 1, at}, {0x0117, 1, quint32(sensor.size())}})), 4);
    }
    const quint32 value = links == 1 ? qFromLittleEndian<quint32>(list.constData()) : raw.add(list);
    raw.first(raw.add(RawFile::directory({{0x014A, quint32(links), value}})));
    QCOMPARE(previewSize(raw.bytes + QByteArray(2000, 'R')), QSize());
    QCOMPARE(previewSize(raw.bytes + preview + QByteArray(2000, 'R')), QSize(96, 64));
}

// Two previews in a chain: the small one, then the large one with the length that is stated for it.
static RawFile withStatedLength(const QByteArray& small, const QByteArray& large, quint32 length, quint32& largeAt) {
    RawFile raw;
    const quint32 smallAt = raw.add(small);
    const quint32 main = quint32(raw.bytes.size()), next = main + 2 + 2 * 12 + 4;
    raw.first(main);
    raw.add(RawFile::directory(RawFile::preview(smallAt, small), next));
    largeAt = next + 2 + 2 * 12 + 4;
    raw.add(RawFile::directory({{0x0201, 1, largeAt}, {0x0202, 1, length}}));
    raw.add(large);
    return raw;
}

// In a file that is as long as it has to be.
void ReaderLimitsTests::statedLengthHasALimit() {
    const QByteArray small = saved(scene({96, 64}, 5), "jpg"), large = saved(scene({128, 96}, 6), "jpg");
    constexpr quint32 length = 0x80001000U;
    quint32 largeAt = 0;
    const QString path = write("long.dng", withStatedLength(small, large, length, largeAt).bytes);
    QVERIFY(!path.isEmpty());
    const auto remove = qScopeGuard([&] { QFile::remove(path); });
    if (!lengthen(path, qint64(largeAt) + length + 1024)) QSKIP("The temporary folder's file system can't make a long file that takes up no space.");
    const auto result = glancelot::RawPreviewExtractor::extractPreview(path);
    QVERIFY2(result.success, qPrintable(result.error));
    QCOMPARE(QSize(result.width, result.height), QSize(96, 64));
    QCOMPARE(result.jpegData, small);
}

void ReaderLimitsTests::statedLengthFitsIntoTheFile() {
    const QByteArray small = saved(scene({96, 64}, 5), "jpg"), large = saved(scene({128, 96}, 6), "jpg");
    quint32 largeAt = 0;
    const quint32 size = quint32(large.size());
    QCOMPARE(previewSize(withStatedLength(small, large, size, largeAt).bytes), QSize(128, 96)); // up to the last byte
    QCOMPARE(previewSize(withStatedLength(small, large, size + 1, largeAt).bytes), QSize(96, 64));
}

void ReaderLimitsTests::previewsAreFoundAnywhere_data() {
    QTest::addColumn<QString>("name");
    QTest::addColumn<QByteArray>("start");
    QTest::addColumn<int>("smallAt");
    QTest::addColumn<int>("largeAt");
    const QByteArray fuji("FUJIFILMCCD-RAW 0201FF000000"), canon("\0\0\0\x18" "ftypcrx ", 12);
    for (const auto& [name, start] : {std::pair{"RAF", fuji}, std::pair{"CR3", canon}})
        for (const int smallAt : {200, 201, 202, 203})
            for (const int gap : {0, 1, 2, 3})
                QTest::addRow("%s, small at %d, large %d later", name, smallAt, gap) << "place." + QString(name).toLower() << start << smallAt << gap;
}

// A small preview and a large one behind it, at even and odd positions: the large one is shown.
void ReaderLimitsTests::previewsAreFoundAnywhere() {
    QFETCH(QString, name);
    QFETCH(QByteArray, start);
    QFETCH(int, smallAt);
    QFETCH(int, largeAt);
    const QByteArray small = saved(scene({96, 64}, 5), "jpg"), large = saved(scene({128, 96}, 6), "jpg");
    const QByteArray end(2000, 'R'), first = start.leftJustified(smallAt, '\0');
    QStringList paths;
    for (const QByteArray& pictures : {small, large, small + QByteArray(largeAt, 'R') + large, large + QByteArray(largeAt, 'R') + small})
        paths << write(QString::number(paths.size()) + name, first + pictures + end);
    const QList<QImage> shown = thumbnails(paths);
    QCOMPARE(shown.size(), paths.size());
    QCOMPARE(shown[0].size(), QSize(96, 64));
    for (int n = 1; n < 4; ++n) QCOMPARE(shown[n].size(), QSize(128, 96));
}

// Sensor data that starts like a picture, with a size further on, isn't taken for the largest preview.
void ReaderLimitsTests::bytesByChanceAreNoPreview() {
    const QByteArray jpeg = saved(scene({96, 64}, 5), "jpg");
    const QByteArray chance = QByteArray("\xFF\xD8\xFF\xE3\0\x08", 6) + QByteArray(40, 'R') + QByteArray("\xFF\xC0\0\x11\x08\x20\0\x20\0\x03", 10) + QByteArray(1500, 'R') + "\xFF\xD9";
    for (const int at : {200, 201}) {
        QCOMPARE(previewSize(QByteArray(at, '\0') + chance + jpeg + QByteArray(2000, 'R')), QSize(96, 64));
        QCOMPARE(previewSize(QByteArray(at, '\0') + jpeg + chance + QByteArray(2000, 'R')), QSize(96, 64));
    }
}

// A preview with a few bytes too many between its headers is still found if there is no better one.
void ReaderLimitsTests::gapsBetweenHeadersAreAllowed() {
    QByteArray jpeg = saved(scene({96, 64}, 5), "jpg");
    jpeg.insert(4 + quint8(jpeg[4]) * 256 + quint8(jpeg[5]), QByteArray(3, '\0')); // behind the first header
    for (const int at : {200, 201}) QCOMPARE(previewSize(QByteArray(at, '\0') + jpeg + QByteArray(2000, 'R')), QSize(96, 64));
}

QTEST_GUILESS_MAIN(ReaderLimitsTests)
#include "reader_limits_tests.moc"
