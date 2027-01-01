#include <QTest>
#include <QTemporaryDir>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QSignalSpy>
#include <QBuffer>
#include <QScopeGuard>
#include <QtEndian>
#include "animation_stream.hpp"
#include "glancelot/animation_controller.hpp"

class AnimationTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void testInitialState();
    void testStillImageNonAnimation();
    void testAnimatedGifPlayback();
    void testSpeedControlAndClamping();
    void testLoopToggle();
    void testMultipageTiffNavigation();
    void testGenerationValidation();
    void testSeekAndClamp();
    void testClearLifecycle();
    void testAnimatedWebp();
    void testStillByFormat_data();
    void testStillByFormat();
    void testFileReplacedOnDisk();
    void testLateFrameOfLongGif();

private:
    QTemporaryDir m_tempDir;
    QString m_gifPath;
    QString m_tiffPath;
    QString m_pngPath;
};

void AnimationTests::initTestCase() {
    QVERIFY(m_tempDir.isValid());

    // 1. Minimal 2-frame 2x2 animated GIF89a with 100ms and 200ms delays
    const unsigned char gifData[] = {
        0x47, 0x49, 0x46, 0x38, 0x39, 0x61, // GIF89a
        0x02, 0x00, 0x02, 0x00,             // width=2, height=2
        0x80, 0x00, 0x00,                   // GCT flag, 2 entries
        0xFF, 0x00, 0x00,                   // Color 0: Red
        0x00, 0x00, 0xFF,                   // Color 1: Blue
        // Netscape application block (loop forever)
        0x21, 0xFF, 0x0B,
        0x4E, 0x45, 0x54, 0x53, 0x43, 0x41, 0x50, 0x45, 0x32, 0x2E, 0x30,
        0x03, 0x01, 0x00, 0x00, 0x00,
        // Frame 1 GCE (delay 100ms = 10 hundredths)
        0x21, 0xF9, 0x04, 0x00, 0x0A, 0x00, 0x00, 0x00,
        // Frame 1 Image Descriptor
        0x2C, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x00,
        // Frame 1 LZW data
        0x02, 0x02, 0x44, 0x01, 0x00,
        // Frame 2 GCE (delay 200ms = 20 hundredths)
        0x21, 0xF9, 0x04, 0x00, 0x14, 0x00, 0x00, 0x00,
        // Frame 2 Image Descriptor
        0x2C, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x00,
        // Frame 2 LZW data
        0x02, 0x02, 0x4C, 0x01, 0x00,
        // Trailer
        0x3B
    };

    m_gifPath = m_tempDir.filePath("animated.gif");
    QFile gifFile(m_gifPath);
    QVERIFY(gifFile.open(QIODevice::WriteOnly));
    gifFile.write(reinterpret_cast<const char*>(gifData), sizeof(gifData));
    gifFile.close();

    // 2. Minimal 2-page TIFF document
    const unsigned char tiffData[] = {
        0x49, 0x49, 0x2A, 0x00, 0x08, 0x00, 0x00, 0x00, // II, 42, IFD0 offset 8
        // IFD0 (8 entries)
        0x08, 0x00,
        0x00, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, // 256: Width = 2
        0x01, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, // 257: Length = 2
        0x02, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, // 258: BitsPerSample = 8
        0x03, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, // 259: Compression = 1
        0x06, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, // 262: Photometric = 1
        0x11, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0xD4, 0x00, 0x00, 0x00, // 273: StripOffsets = 212
        0x16, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, // 278: RowsPerStrip = 2
        0x17, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, // 279: StripByteCounts = 4
        0x6E, 0x00, 0x00, 0x00, // Next IFD offset = 110
        // IFD1 (8 entries)
        0x08, 0x00,
        0x00, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, // 256: Width = 2
        0x01, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, // 257: Length = 2
        0x02, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, // 258: BitsPerSample = 8
        0x03, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, // 259: Compression = 1
        0x06, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, // 262: Photometric = 1
        0x11, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0xD8, 0x00, 0x00, 0x00, // 273: StripOffsets = 216
        0x16, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, // 278: RowsPerStrip = 2
        0x17, 0x01, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, // 279: StripByteCounts = 4
        0x00, 0x00, 0x00, 0x00, // Next IFD = 0 (End)
        // Pixel data: page 1 (4 bytes), page 2 (4 bytes)
        0x00, 0x55, 0xAA, 0xFF,
        0xFF, 0xAA, 0x55, 0x00
    };

    m_tiffPath = m_tempDir.filePath("multipage.tiff");
    QFile tiffFile(m_tiffPath);
    QVERIFY(tiffFile.open(QIODevice::WriteOnly));
    tiffFile.write(reinterpret_cast<const char*>(tiffData), sizeof(tiffData));
    tiffFile.close();

    // 3. Single-frame PNG
    m_pngPath = m_tempDir.filePath("single.png");
    QImage singleImg(4, 4, QImage::Format_RGBA8888);
    singleImg.fill(Qt::green);
    QVERIFY(singleImg.save(m_pngPath, "PNG"));
}

void AnimationTests::cleanupTestCase() {
    // TempDir auto-cleans on destruction
}

void AnimationTests::testInitialState() {
    glancelot::AnimationController controller;
    QCOMPARE(controller.isActive(), false);
    QCOMPARE(controller.isAnimated(), false);
    QCOMPARE(controller.isPlaying(), false);
    QCOMPARE(controller.currentFrame(), 0);
    QCOMPARE(controller.frameCount(), 0);
    QCOMPARE(controller.speed(), 1.0);
    QCOMPARE(controller.isLoop(), true);
    QCOMPARE(controller.currentDelayMs(), 100);
    QVERIFY(controller.frameLabel().isEmpty());
    QVERIFY(controller.frameImage().isNull());
}

void AnimationTests::testStillImageNonAnimation() {
    glancelot::AnimationController controller;
    QSignalSpy loadedSpy(&controller, &glancelot::AnimationController::loaded);
    controller.load(m_pngPath, 1);

    // Wait for worker to finish probing
    QTRY_COMPARE_WITH_TIMEOUT(loadedSpy.count(), 1, 10000);
    QCOMPARE(controller.isActive(), false);
    QCOMPARE(controller.isAnimated(), false);
    QCOMPARE(controller.frameCount(), 0);
    QCOMPARE(controller.isPlaying(), false);
    QVERIFY(controller.frameImage().isNull());
}

void AnimationTests::testAnimatedGifPlayback() {
    glancelot::AnimationController controller;
    QSignalSpy loadedSpy(&controller, &glancelot::AnimationController::loaded);

    controller.load(m_gifPath, 2);

    QTRY_COMPARE_WITH_TIMEOUT(loadedSpy.count(), 1, 10000);
    QCOMPARE(controller.isActive(), true);
    QCOMPARE(controller.isAnimated(), true);
    QCOMPARE(controller.frameCount(), 2);
    QCOMPARE(controller.currentFrame(), 0);
    QCOMPARE(controller.currentDelayMs(), 100);
    QCOMPARE(controller.frameLabel(), QString("Frame 1 / 2"));
    QVERIFY(!controller.frameImage().isNull());

    // Auto-plays on open
    QTRY_VERIFY(controller.isPlaying());

    // Pause and Play
    controller.pause();
    QCOMPARE(controller.isPlaying(), false);

    controller.play();
    QCOMPARE(controller.isPlaying(), true);

    controller.togglePlayPause();
    QCOMPARE(controller.isPlaying(), false);

    // Explicitly reset to frame 0 to test deterministic stepping
    controller.jumpToFrame(0);
    QCOMPARE(controller.currentFrame(), 0);
    QCOMPARE(controller.currentDelayMs(), 100);

    // Step next frame: from 0 to 1
    controller.nextFrame();
    QCOMPARE(controller.currentFrame(), 1);
    QCOMPARE(controller.currentDelayMs(), 200);
    QCOMPARE(controller.frameLabel(), QString("Frame 2 / 2"));

    // Step next frame again: wraps to 0 (since loop is true)
    controller.nextFrame();
    QCOMPARE(controller.currentFrame(), 0);
    QCOMPARE(controller.currentDelayMs(), 100);
    QCOMPARE(controller.frameLabel(), QString("Frame 1 / 2"));

    // Step previous frame: wraps to 1
    controller.previousFrame();
    QCOMPARE(controller.currentFrame(), 1);
    QCOMPARE(controller.frameLabel(), QString("Frame 2 / 2"));
}

void AnimationTests::testSpeedControlAndClamping() {
    glancelot::AnimationController controller;
    controller.setSpeed(2.0);
    QCOMPARE(controller.speed(), 2.0);

    // Clamping limits
    controller.setSpeed(10.0);
    QCOMPARE(controller.speed(), 4.0);

    controller.setSpeed(0.01);
    QCOMPARE(controller.speed(), 0.1);

    controller.setSpeed(1.5);
    QCOMPARE(controller.speed(), 1.5);
}

void AnimationTests::testLoopToggle() {
    glancelot::AnimationController controller;
    QSignalSpy loadedSpy(&controller, &glancelot::AnimationController::loaded);
    controller.load(m_gifPath, 3);
    QTRY_COMPARE_WITH_TIMEOUT(loadedSpy.count(), 1, 10000);
    QVERIFY(controller.isActive());

    controller.pause();
    controller.setLoop(false);
    QCOMPARE(controller.isLoop(), false);

    controller.jumpToFrame(1);
    QCOMPARE(controller.currentFrame(), 1);

    // Stepping past end when loop is false stops at end
    controller.nextFrame();
    QCOMPARE(controller.currentFrame(), 1);

    // Stepping before start when loop is false stops at start
    controller.jumpToFrame(0);
    controller.previousFrame();
    QCOMPARE(controller.currentFrame(), 0);
}

void AnimationTests::testMultipageTiffNavigation() {
    if (!QImageReader::supportedImageFormats().contains("tiff") && !QImageReader::supportedImageFormats().contains("tif")) {
        QSKIP("TIFF format not supported by current Qt image formats plugins on this platform");
    }
    glancelot::AnimationController controller;
    QSignalSpy loadedSpy(&controller, &glancelot::AnimationController::loaded);
    controller.load(m_tiffPath, 4);

    QTRY_COMPARE_WITH_TIMEOUT(loadedSpy.count(), 1, 10000);
    QVERIFY(controller.isActive());
    // Requirement ADV-06: TIFF pages have NO invented timing and are not animated
    QCOMPARE(controller.isAnimated(), false);
    QCOMPARE(controller.frameCount(), 2);
    QCOMPARE(controller.currentFrame(), 0);
    QCOMPARE(controller.frameLabel(), QString("Page 1 / 2"));

    // Multipage TIFF documents must NOT auto-play
    QCOMPARE(controller.isPlaying(), false);

    // Explicit play() should do nothing on document format
    controller.play();
    QCOMPARE(controller.isPlaying(), false);

    // Page navigation works
    controller.nextFrame();
    QCOMPARE(controller.currentFrame(), 1);
    QCOMPARE(controller.frameLabel(), QString("Page 2 / 2"));

    controller.previousFrame();
    QCOMPARE(controller.currentFrame(), 0);
    QCOMPARE(controller.frameLabel(), QString("Page 1 / 2"));
}

void AnimationTests::testGenerationValidation() {
    glancelot::AnimationController controller;
    QSignalSpy loadedSpy(&controller, &glancelot::AnimationController::loaded);

    // Load with gen 100, then immediately gen 101 with another file
    controller.load(m_gifPath, 100);
    controller.load(m_pngPath, 101);

    // The result should converge to gen 101 (still image -> inactive)
    QTRY_VERIFY_WITH_TIMEOUT(loadedSpy.count() >= 1, 10000);
    QTRY_COMPARE(controller.isActive(), false);
    QCOMPARE(controller.frameCount(), 0);
}

void AnimationTests::testSeekAndClamp() {
    glancelot::AnimationController controller;
    QSignalSpy loadedSpy(&controller, &glancelot::AnimationController::loaded);
    controller.load(m_gifPath, 5);
    QTRY_COMPARE_WITH_TIMEOUT(loadedSpy.count(), 1, 10000);
    QVERIFY(controller.isActive());

    controller.pause();
    controller.jumpToFrame(999);
    QCOMPARE(controller.currentFrame(), 1); // Clamped to frameCount - 1

    controller.jumpToFrame(-50);
    QCOMPARE(controller.currentFrame(), 0); // Clamped to 0
}

void AnimationTests::testClearLifecycle() {
    glancelot::AnimationController controller;
    QSignalSpy loadedSpy(&controller, &glancelot::AnimationController::loaded);
    controller.load(m_gifPath, 6);
    QTRY_COMPARE_WITH_TIMEOUT(loadedSpy.count(), 1, 10000);
    QVERIFY(controller.isActive());

    controller.clear();
    QCOMPARE(controller.isActive(), false);
    QCOMPARE(controller.isPlaying(), false);
    QCOMPARE(controller.frameCount(), 0);
    QCOMPARE(controller.currentFrame(), 0);
    QVERIFY(controller.frameImage().isNull());
    QVERIFY(controller.frameLabel().isEmpty());
}

// Two frames of 100 and 250 ms, put together from two still WebP files.
static QByteArray animatedWebp() {
    const auto le = [](quint32 v, int size) {
        QByteArray out;
        for (int i = 0; i < size; ++i) out += char(v >> (i * 8));
        return out;
    };
    const auto chunk = [&](const char* type, const QByteArray& data) { return type + le(quint32(data.size()), 4) + data + QByteArray(data.size() % 2, '\0'); };
    QByteArray chunks = chunk("VP8X", le(0x02, 4) + le(15, 3) + le(15, 3)) + chunk("ANIM", le(0xFFFFFFFF, 4) + le(0, 2));
    for (const auto& [color, delay] : {std::pair{Qt::red, 100}, std::pair{Qt::blue, 250}}) {
        QImage frame(16, 16, QImage::Format_RGB32);
        frame.fill(color);
        QByteArray file;
        QBuffer buffer(&file);
        buffer.open(QIODevice::WriteOnly);
        if (!frame.save(&buffer, "WEBP")) return {};
        const qsizetype still = file.indexOf("VP8", 12); // the image chunk, "VP8 " or "VP8L"
        const qsizetype header = file.mid(still, 4) == "VP8X" ? still + 18 : still;
        chunks += chunk("ANMF", le(0, 3) + le(0, 3) + le(15, 3) + le(15, 3) + le(quint32(delay), 3) + le(0, 1) + file.mid(header));
    }
    return "RIFF" + le(quint32(chunks.size() + 4), 4) + "WEBP" + chunks;
}

void AnimationTests::testAnimatedWebp() {
    const QByteArray bytes = animatedWebp();
    QVERIFY(!bytes.isEmpty());
    const QString path = m_tempDir.filePath("animated.webp");
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
    file.close();
    glancelot::AnimationController controller;
    QSignalSpy loadedSpy(&controller, &glancelot::AnimationController::loaded);
    controller.load(path, 7);
    QTRY_COMPARE_WITH_TIMEOUT(loadedSpy.count(), 1, 10000);
    QVERIFY(controller.isActive());
    QVERIFY(controller.isAnimated());
    QCOMPARE(controller.frameCount(), 2);
    controller.pause();
    controller.jumpToFrame(1);
    QVERIFY(!controller.frameImage().isNull());
}

// The icon images of several sizes in one ICNS file, repeated.
static QByteArray icnsFile(const QList<int>& sides, int repeat) {
    QByteArray entries;
    for (const int side : sides) {
        QImage icon(side, side, QImage::Format_ARGB32);
        icon.fill(Qt::green);
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        if (!icon.save(&buffer, "ICNS")) return {};
        for (qsizetype at = 8; at + 8 <= bytes.size();) { // type, then the size of the entry
            const quint32 size = qFromBigEndian<quint32>(bytes.constData() + at + 4);
            if (size < 8) return {};
            if (bytes.mid(at, 4) != "TOC ") entries += bytes.mid(at, size);
            at += size;
        }
    }
    entries = entries.repeated(repeat);
    QByteArray total(4, '\0');
    qToBigEndian(quint32(entries.size() + 8), total.data());
    return "icns" + total + entries;
}

void AnimationTests::testStillByFormat_data() {
    QTest::addColumn<QString>("source");
    QTest::addColumn<QString>("name");
    QTest::addColumn<bool>("active");
    QTest::newRow("GIF named PNG") << "gif" << "g.png" << true; // the content decides
    QTest::newRow("GIF named NEF") << "gif" << "g.nef" << false;
    QTest::newRow("pages in a DNG") << "tiff" << "p.dng" << false;
    QTest::newRow("pages in a CR2, upper case") << "tiff" << "p.CR2" << false;
    QTest::newRow("unlisted format with several images, named PNG") << "icns" << "i.png" << false;
}

void AnimationTests::testStillByFormat() {
    QFETCH(QString, source);
    QFETCH(QString, name);
    QFETCH(bool, active);
    const QString path = m_tempDir.filePath(name);
    if (source == "icns") {
        const QByteArray icons = icnsFile({32, 64, 128}, 1);
        QVERIFY(!icons.isEmpty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(icons);
        file.close();
        QImageReader reader(path);
        reader.setDecideFormatFromContent(true);
        QVERIFY(reader.imageCount() > 1);
    } else {
        QVERIFY(QFile::copy(source == "gif" ? m_gifPath : m_tiffPath, path));
    }
    glancelot::AnimationController controller;
    QSignalSpy loadedSpy(&controller, &glancelot::AnimationController::loaded);
    controller.load(path, 8);
    QTRY_COMPARE_WITH_TIMEOUT(loadedSpy.count(), 1, 10000);
    QCOMPARE(controller.isActive(), active);
    QCOMPARE(controller.frameCount(), active ? 2 : 0);
    QCOMPARE(controller.frameImage().isNull(), !active);
}

// A page that isn't kept in memory is read when it is shown. If the file has become another kind by then, the page shown
// stays, and the counter goes on naming it.
void AnimationTests::testFileReplacedOnDisk() {
    constexpr int pages = 70;
    QByteArray tiff("II*\0\x08\0\0\0", 8);
    const auto le = [](quint32 v, int size) {
        QByteArray out;
        for (int i = 0; i < size; ++i) out += char(v >> (i * 8));
        return out;
    };
    constexpr quint32 pageSize = 2 + 9 * 12 + 4 + 4; // the directory, then four grey pixels
    for (int page = 0; page < pages; ++page) {
        const quint32 at = 8 + quint32(page) * pageSize;
        const auto entry = [&](quint16 tag, quint32 value) { return le(tag, 2) + le(4, 2) + le(1, 4) + le(value, 4); };
        const auto shortEntry = [&](quint16 tag, quint16 value) { return le(tag, 2) + le(3, 2) + le(1, 4) + le(value, 4); };
        tiff += le(9, 2) + entry(256, 2) + entry(257, 2) + shortEntry(258, 8) + shortEntry(259, 1) + shortEntry(262, 1) + entry(273, at + pageSize - 4)
              + shortEntry(277, 1) + entry(278, 2) + entry(279, 4) + le(page + 1 < pages ? at + pageSize : 0, 4) + QByteArray(4, char(0x40));
    }
    const QString path = m_tempDir.filePath("pages.tif");
    const auto replaceWith = [&](const QByteArray& bytes) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    };
    QVERIFY(replaceWith(tiff));
    glancelot::detail::AnimationTestHooks::memoryLimit = 1; // the page shown only
    const auto restore = qScopeGuard([] { glancelot::detail::AnimationTestHooks::memoryLimit = 0; });
    glancelot::AnimationController controller;
    QSignalSpy loadedSpy(&controller, &glancelot::AnimationController::loaded);
    controller.load(path, 9);
    QTRY_COMPARE_WITH_TIMEOUT(loadedSpy.count(), 1, 10000);
    QCOMPARE(controller.frameCount(), pages);
    controller.jumpToFrame(65); // read from the file
    QTRY_COMPARE_WITH_TIMEOUT(controller.currentFrame(), 65, 10000);
    const QImage page = controller.frameImage();
    QCOMPARE(page.size(), QSize(2, 2));

    const QByteArray icons = icnsFile({32, 64, 128}, pages);
    QVERIFY(!icons.isEmpty());
    QVERIFY(replaceWith(icons));
    {
        QImageReader reader(path);
        reader.setDecideFormatFromContent(true);
        QVERIFY(reader.jumpToImage(66)); // there is an image to read
        QVERIFY(!reader.read().isNull());
    }
    controller.jumpToFrame(66);
    QVERIFY(!QTest::qWaitFor([&] { return controller.currentFrame() != 65; }, 500)); // sleep-ok: nothing may change
    QCOMPARE(controller.frameImage(), page);
}

// 100 frames, each of which draws one more white pixel into a black row. Playback comes to number 80 with the pixels of 80.
void AnimationTests::testLateFrameOfLongGif() {
    QByteArray gif("GIF89a\x64\0\1\0\x80\0\0\0\0\0\xFF\xFF\xFF", 19);
    for (int n = 0; n < 100; ++n) {
        gif += QByteArray("\x21\xF9\x04\x04\2\0\0\0,", 9) + char(n) + QByteArray("\0\0\0\1\0\1\0\0\2\2\x4C\1\0", 13); // for 20 ms, and kept
    }
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QFile file(folder.filePath("long.gif"));
    QVERIFY(file.open(QIODevice::WriteOnly) && file.write(gif + ';') == gif.size() + 1);
    file.close();
    glancelot::AnimationController controller;
    QImage shown;
    connect(&controller, &glancelot::AnimationController::frameImageChanged, &controller, [&] {
        if (controller.currentFrame() == 80 && shown.isNull()) shown = controller.frameImage();
    });
    controller.load(file.fileName(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(!shown.isNull(), 20000);
    QCOMPARE(controller.frameCount(), 100);
    QCOMPARE(shown.size(), QSize(100, 1));
    for (int x = 0; x < 100; ++x) QCOMPARE(shown.pixelColor(x, 0) == QColor(Qt::white), x <= 80);
}

QTEST_MAIN(AnimationTests)
#include "animation_tests.moc"

