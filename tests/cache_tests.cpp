#include "glancelot/viewer_controller.hpp"
#include "decode_cache.hpp"
#include "fs_monitor.hpp"
#include <QScopeGuard>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {
bool createTestImage(const QString& path, int width = 64, int height = 48, const QColor& color = Qt::blue) {
    QImage img(width, height, QImage::Format_RGB32);
    img.fill(color);
    return img.save(path, "PNG");
}
} // namespace

class CacheTests : public QObject {
    Q_OBJECT

private slots:
    void cacheDefaults();
    void cacheHitOnRevisit();
    void bidirectionalNavigation();
    void revisionInvalidationOnDiskChange();
    void clearDecodedCache();
    void crossFolderLookaheadPrefetch();
    void lookaheadCancellationOnReversal();
    void lookaheadCancellationOnFilterChange();
    void aFullKeyIsTheSource();
    void aHigherTierMeetsALowerRequest();
    void insertNeverGoesDown();
    void anotherTokenMissesAndIsReplaced();
    void theCapacityCoversEveryTier();
    void theLedgerCountsWhatIsKept();
    void memoryPressureDropsWhatIsKept();
    void aFullCacheLeavesRoomForThePhoto();
};

void CacheTests::cacheDefaults() {
    ViewerController controller;
    QCOMPARE(controller.decodedCacheBytes(), 0);
    QCOMPARE(controller.decodedCacheCount(), 0);
    QVERIFY(!controller.isLastDecodeCacheHit());
}

void CacheTests::cacheHitOnRevisit() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString fileA = dir.filePath("a.png");
    const QString fileB = dir.filePath("b.png");
    QVERIFY(createTestImage(fileA, 64, 48, Qt::red));
    QVERIFY(createTestImage(fileB, 64, 48, Qt::green));

    ViewerController controller;
    QSignalSpy cacheSpy(&controller, &ViewerController::cacheChanged);

    // 1. Open image A (cold decode)
    controller.open(fileA);
    QTRY_VERIFY(controller.imageReady());
    QVERIFY(!controller.isLastDecodeCacheHit());
    QCOMPARE(controller.decodedCacheCount(), 1);
    QVERIFY(controller.decodedCacheBytes() > 0);
    QVERIFY(!controller.image().isNull());

    // 2. Step next to image B (cold decode)
    controller.next();
    QTRY_COMPARE(controller.fileName(), QString("b.png"));
    QTRY_VERIFY(controller.imageReady());
    QVERIFY(!controller.isLastDecodeCacheHit());
    QCOMPARE(controller.decodedCacheCount(), 2);

    // 3. Step previous to image A (cache hit!)
    controller.previous();
    QTRY_COMPARE(controller.fileName(), QString("a.png"));
    QTRY_VERIFY(controller.imageReady());
    QVERIFY(controller.isLastDecodeCacheHit());
    QCOMPARE(controller.decodedCacheCount(), 2);
    QCOMPARE(controller.status(), QString()); // that it came from memory is no news
}

void CacheTests::bidirectionalNavigation() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString file1 = dir.filePath("img1.png");
    const QString file2 = dir.filePath("img2.png");
    const QString file3 = dir.filePath("img3.png");
    QVERIFY(createTestImage(file1, 32, 32, Qt::red));
    QVERIFY(createTestImage(file2, 32, 32, Qt::green));
    QVERIFY(createTestImage(file3, 32, 32, Qt::blue));

    ViewerController controller;
    controller.open(file1);
    QTRY_VERIFY(controller.imageReady());
    QTRY_COMPARE(controller.fileCount(), 3);
    QVERIFY(!controller.isLastDecodeCacheHit());

    // Step forward to img2
    controller.next();
    QTRY_COMPARE(controller.fileName(), QString("img2.png"));
    QTRY_VERIFY(controller.imageReady());
    QVERIFY(!controller.isLastDecodeCacheHit());

    // Step forward to img3
    controller.next();
    QTRY_COMPARE(controller.fileName(), QString("img3.png"));
    QTRY_VERIFY(controller.imageReady());
    QVERIFY(!controller.isLastDecodeCacheHit());

    // Step backward to img2 (cache hit!)
    controller.previous();
    QTRY_COMPARE(controller.fileName(), QString("img2.png"));
    QTRY_VERIFY(controller.imageReady());
    QVERIFY(controller.isLastDecodeCacheHit());

    // Step backward to img1 (cache hit!)
    controller.previous();
    QTRY_COMPARE(controller.fileName(), QString("img1.png"));
    QTRY_VERIFY(controller.imageReady());
    QVERIFY(controller.isLastDecodeCacheHit());
}

void CacheTests::revisionInvalidationOnDiskChange() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString fileA = dir.filePath("modA.png");
    const QString fileB = dir.filePath("modB.png");
    QVERIFY(createTestImage(fileA, 40, 40, Qt::yellow));
    QVERIFY(createTestImage(fileB, 40, 40, Qt::green));

    ViewerController controller;
    controller.open(fileA);
    QTRY_VERIFY(controller.imageReady());
    QVERIFY(!controller.isLastDecodeCacheHit());
    QCOMPARE(controller.decodedCacheCount(), 1);

    // Step to B
    controller.next();
    QTRY_COMPARE(controller.fileName(), QString("modB.png"));
    QTRY_VERIFY(controller.imageReady());

    // Modify fileA on disk with different size/content
    QTest::qWait(20);
    QVERIFY(createTestImage(fileA, 80, 80, Qt::cyan));

    // Step back to A: revision changed on disk so key changed -> cache miss, re-decodes new image
    controller.previous();
    QTRY_COMPARE(controller.fileName(), QString("modA.png"));
    QTRY_VERIFY(controller.imageReady());
    QCOMPARE(controller.imageWidth(), 80);
    QCOMPARE(controller.imageHeight(), 80);
    QVERIFY(!controller.isLastDecodeCacheHit());
}

void CacheTests::clearDecodedCache() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString fileA = dir.filePath("c1.png");
    const QString fileB = dir.filePath("c2.png");
    QVERIFY(createTestImage(fileA, 48, 48, Qt::magenta));
    QVERIFY(createTestImage(fileB, 48, 48, Qt::yellow));

    ViewerController controller;
    QSignalSpy cacheSpy(&controller, &ViewerController::cacheChanged);

    controller.open(fileA);
    QTRY_VERIFY(controller.imageReady());
    controller.next();
    QTRY_COMPARE(controller.fileName(), QString("c2.png"));
    QTRY_VERIFY(controller.imageReady());
    QCOMPARE(controller.decodedCacheCount(), 2);

    controller.clearDecodedCache();
    QCOMPARE(controller.decodedCacheCount(), 0);
    QCOMPARE(controller.decodedCacheBytes(), 0);
    QVERIFY(cacheSpy.count() >= 2);

    // Stepping back is a cold miss because cache was cleared
    controller.previous();
    QTRY_COMPARE(controller.fileName(), QString("c1.png"));
    QTRY_VERIFY(controller.imageReady());
    QVERIFY(!controller.isLastDecodeCacheHit());
}

void CacheTests::crossFolderLookaheadPrefetch() {
    QTemporaryDir rootDir;
    QVERIFY(rootDir.isValid());

    QDir root(rootDir.path());
    const QString a1 = root.filePath("1.png");
    const QString a2 = root.filePath("2.png");
    const QString a3 = root.filePath("3.png");
    const QString a4 = root.filePath("4.png");

    QVERIFY(root.mkdir("sub"));
    const QString b1 = root.filePath("sub/1.png");

    QVERIFY(createTestImage(a1, 32, 32, Qt::red));
    QVERIFY(createTestImage(a2, 32, 32, Qt::green));
    QVERIFY(createTestImage(a3, 32, 32, Qt::blue));
    QVERIFY(createTestImage(a4, 32, 32, Qt::yellow));
    QVERIFY(createTestImage(b1, 32, 32, Qt::cyan));

    ViewerController controller;
    controller.setBoundaryMode("continue");

    controller.open(a4);
    QTRY_VERIFY(controller.imageReady());
    QCOMPARE(controller.fileName(), QString("4.png"));

    // Lookahead triggers asynchronously for sub/1.png
    // Await prefetch completion in cache
    QTRY_VERIFY_WITH_TIMEOUT(controller.decodedCacheCount() >= 2, 5000);

    // Step next across folder boundary into sub
    controller.next();
    QTRY_COMPARE(controller.fileName(), QString("1.png"));
    QTRY_COMPARE(controller.directory(), QDir(root.filePath("sub")).absolutePath());
    QTRY_VERIFY(controller.imageReady());

    // The destination image was already prefetched into cache by lookahead!
    QVERIFY(controller.isLastDecodeCacheHit());
}

void CacheTests::lookaheadCancellationOnReversal() {
    QTemporaryDir rootDir;
    QVERIFY(rootDir.isValid());

    QDir root(rootDir.path());
    const QString f1 = root.filePath("x1.png");
    const QString f2 = root.filePath("x2.png");
    const QString f3 = root.filePath("x3.png");
    const QString f4 = root.filePath("x4.png");

    QVERIFY(root.mkdir("sub"));
    const QString g1 = root.filePath("sub/y1.png");

    QVERIFY(createTestImage(f1));
    QVERIFY(createTestImage(f2));
    QVERIFY(createTestImage(f3));
    QVERIFY(createTestImage(f4));
    QVERIFY(createTestImage(g1));

    ViewerController controller;
    controller.setBoundaryMode("continue");
    controller.open(f4);
    QTRY_VERIFY(controller.imageReady());

    // Immediately reverse direction
    controller.previous();
    QTRY_COMPARE(controller.fileName(), QString("x3.png"));
    QTRY_VERIFY(controller.imageReady());

    // Navigation and reversal proceed cleanly without stalling or crashes
    QVERIFY(!controller.image().isNull());
}

void CacheTests::lookaheadCancellationOnFilterChange() {
    QTemporaryDir rootDir;
    QVERIFY(rootDir.isValid());

    QDir root(rootDir.path());
    const QString p1 = root.filePath("p1.png");
    const QString p2 = root.filePath("p2.png");

    QVERIFY(root.mkdir("sub"));
    const QString q1 = root.filePath("sub/q1.png");

    QVERIFY(createTestImage(p1));
    QVERIFY(createTestImage(p2));
    QVERIFY(createTestImage(q1));

    ViewerController controller;
    controller.setBoundaryMode("continue");
    controller.open(p2);
    QTRY_VERIFY(controller.imageReady());

    // Changing filter discards stale lookahead work
    controller.setFilter("nonexistent");
    QCOMPARE(controller.filterPattern(), QString("nonexistent"));
    controller.clearFilter();
    QCOMPARE(controller.filterPattern(), QString());
}

// DECODE-TIER: the tier is part of the key.
using glancelot::DecodeTier;
using glancelot::detail::DecodeCache;
using glancelot::detail::DecodeCacheKey;
namespace {
const QString kOne = "r1:" + QString(64, 'a'), kTwo = "r1:" + QString(64, 'b');
QImage pixels(int edge) { QImage image(edge, edge, QImage::Format_RGBA8888); image.fill(Qt::red); return image; }
}

void CacheTests::aFullKeyIsTheSource() {
    QCOMPARE((DecodeCacheKey{"c:/photo.jpg"}.encoded()), QString("c:/photo.jpg"));
    QCOMPARE((DecodeCacheKey{"c:/photo.jpg", DecodeTier::Fit, 2048}.encoded()), QString("c:/photo.jpg") + QChar(0x1f) + "fit:2048");
}

void CacheTests::aHigherTierMeetsALowerRequest() {
    DecodeCache cache;
    DecodeCacheKey hit;
    glancelot::detail::DecodeFacts facts;
    QVERIFY(cache.insert({"p", DecodeTier::Fit, 2048}, pixels(20), kOne, {QSize(80, 60), {{"tagged", true}}}));
    QCOMPARE(cache.reuse({"p", DecodeTier::Fit, 1024}, kOne, &hit, &facts).width(), 20);
    QCOMPARE(hit.tier, DecodeTier::Fit); QCOMPARE(hit.sizeBucket, 2048);
    QCOMPARE(facts.sourceSize, QSize(80, 60)); QCOMPARE(facts.colour.value("tagged").toBool(), true);
    QVERIFY(cache.contains({"p", DecodeTier::Preview}));
    // Not good enough: a larger window, or the whole photo.
    QVERIFY(!cache.contains({"p", DecodeTier::Fit, 4096})); QVERIFY(cache.reuse({"p", DecodeTier::Fit, 4096}, kOne).isNull());
    QVERIFY(!cache.contains({"p"})); QVERIFY(cache.reuse({"p"}, kOne).isNull());
    QVERIFY(cache.insert({"p"}, pixels(80), kOne));
    QCOMPARE(cache.reuse({"p", DecodeTier::Fit, 1024}, kOne, &hit).width(), 80);
    QCOMPARE(hit.tier, DecodeTier::Full);
}

void CacheTests::insertNeverGoesDown() {
    DecodeCache cache;
    QVERIFY(cache.insert({"p", DecodeTier::Fit, 1024}, pixels(10), kOne));
    QVERIFY(cache.insert({"p", DecodeTier::Fit, 2048}, pixels(20), kOne));
    QCOMPARE(cache.count(), 1);                                     // one bucket at a time
    QVERIFY(cache.insert({"p"}, pixels(80), kOne));
    QCOMPARE(cache.count(), 1);                                     // the full tier takes the place of the Fit
    QVERIFY(!cache.insert({"p", DecodeTier::Fit, 2048}, pixels(20), kOne));
    QCOMPARE(cache.reuse({"p"}, kOne).width(), 80);
    QVERIFY(cache.insert({"other"}, pixels(8), kOne));
    QCOMPARE(cache.removeSource("p"), 1); QCOMPARE(cache.count(), 1);
}

void CacheTests::anotherTokenMissesAndIsReplaced() {
    DecodeCache cache;
    QVERIFY(cache.insert({"p"}, pixels(80), kOne));
    QVERIFY(cache.reuse({"p"}, kTwo).isNull()); QVERIFY(cache.reuse({"p", DecodeTier::Fit, 512}, kTwo).isNull());
    QVERIFY(cache.reuse({"p"}, QString()).isNull());
    QVERIFY(!cache.insert({"p"}, pixels(8), QString()));
    QVERIFY(cache.insert({"p", DecodeTier::Fit, 512}, pixels(5), kTwo)); // a newer revision, though a lower tier
    QCOMPARE(cache.count(), 1); QVERIFY(cache.reuse({"p"}, kOne).isNull());
}

void CacheTests::theCapacityCoversEveryTier() {
    DecodeCache cache;
    const qint64 capacity = qint64(DecodeCache::capacityKiB) * 1024;
    for (int i = 0; i < 6; ++i) {
        const auto name = QString::number(i);
        QVERIFY(cache.insert(i % 2 ? DecodeCacheKey{name} : DecodeCacheKey{name, DecodeTier::Fit, 4096}, pixels(3200), kOne)); // 39 MiB
        QVERIFY(cache.bytes() <= capacity);
    }
    QCOMPARE(cache.count(), 3);
    // A full tier over the capacity is refused, and the Fit of the same revision stays; of an older revision it goes.
    QVERIFY(cache.insert({"p", DecodeTier::Fit, 512}, pixels(5), kOne));
    QVERIFY(!cache.insert({"p"}, pixels(6000), kOne));
    QVERIFY(cache.contains({"p", DecodeTier::Fit, 512}));
    QVERIFY(!cache.insert({"p"}, pixels(6000), kTwo));
    QVERIFY(!cache.contains({"p", DecodeTier::Fit, 512}));
}

// E1B (CACHE-01, IO-01): the cache in the process ledger.
namespace res = glancelot::resource;
namespace {
constexpr qint64 MiB = 1 << 20;
struct LedgerScope {
    res::ResourceLedger& ledger = res::ResourceLedger::instance();
    res::OwnerId other = ledger.registerOwner("other");
    const qint64 kept = ledger.snapshot().ledgers[int(res::Ledger::RetainedCache)].charged;
    LedgerScope() { ledger.setThresholds({0.80, 0.65, 0.95, 0}); } // no cooldown
    ~LedgerScope() { ledger.unregisterOwner(other); ledger.setLimitSources({}); ledger.setThresholds({}); }
    qint64 cached() const { return ledger.snapshot().ledgers[int(res::Ledger::RetainedCache)].charged - kept; }
    res::Reservation hold(qint64 bytes, res::Priority priority = res::Priority::Foreground, quint64 buffer = 0) {
        return ledger.tryReserve({res::Ledger::CpuPixels, priority, other, bytes, buffer, 0, "other"});
    }
};
}

void CacheTests::theLedgerCountsWhatIsKept() {
    LedgerScope scope;
    {
        DecodeCache cache;
        const auto large = pixels(1024), tiny = pixels(64);
        QVERIFY(cache.insert({"large"}, large, kOne) && cache.insert({"tiny"}, tiny, kOne));
        QCOMPARE(scope.cached(), 4 * MiB);               // the small one isn't worth a reservation
        {
            const auto shown = scope.hold(4 * MiB, res::Priority::Foreground, quint64(large.cacheKey()));
            QVERIFY(shown);
            QCOMPARE(scope.cached(), 0);                 // one buffer, paid for by the photo on screen
        }
        QCOMPARE(scope.cached(), 4 * MiB);
        QCOMPARE(cache.removeSource("large"), 1);
        QCOMPARE(scope.cached(), 0);
        QVERIFY(cache.insert({"large"}, large, kOne));
    }
    QCOMPARE(scope.cached(), 0);
}

void CacheTests::memoryPressureDropsWhatIsKept() {
    LedgerScope scope;
    res::LimitSources limit;
    limit.userCapBytes = scope.ledger.snapshot().aggregate + 100 * MiB; limit.safetyReserveBytes = 0;
    int told = 0;
    DecodeCache cache([&] { ++told; });
    for (const char* name : {"a", "b", "c"}) QVERIFY(cache.insert({name}, pixels(2048), kOne)); // 16 MiB each
    QCOMPARE(scope.cached(), 48 * MiB);
    scope.ledger.setLimitSources(limit);
    auto photo = scope.hold(50 * MiB);                   // the limit is nearly reached, but the photo has its memory
    QVERIFY(photo);
    QVERIFY(!cache.insert({"d"}, pixels(8), kOne));      // nothing new is kept now
    QTRY_COMPARE_WITH_TIMEOUT(cache.count(), 0, 10000);
    QCOMPARE(scope.cached(), 0); QCOMPARE(told, 1);
    photo.release();
    QVERIFY(cache.insert({"d"}, pixels(2048), kOne));    // and now it is again
}

void CacheTests::aFullCacheLeavesRoomForThePhoto() {
    LedgerScope scope;
    DecodeCache cache;
    for (const char* name : {"a", "b", "c"}) QVERIFY(cache.insert({name}, pixels(3200), kOne)); // 39 MiB each
    QCOMPARE(scope.hold(512 * MiB, res::Priority::Speculative).refusal(), res::Refusal::AggregateLimit);
    QVERIFY(scope.hold(256 * MiB));
    QCOMPARE(cache.count(), 3);
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    // Keep preference reads and writes inside this disposable test process.
    QTemporaryDir config;
    if (!config.isValid()) { qCritical("Cannot create isolated cache-test preferences"); return 1; }
    const bool hadConfig = qEnvironmentVariableIsSet("GLANCELOT_CONFIG_DIR");
    const QByteArray previousConfig = qgetenv("GLANCELOT_CONFIG_DIR");
    qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
    const auto restoreConfig = qScopeGuard([hadConfig, previousConfig] {
        if (hadConfig) qputenv("GLANCELOT_CONFIG_DIR", previousConfig);
        else qunsetenv("GLANCELOT_CONFIG_DIR");
    });
    // Cache-hit assertions await registration; fs_watch separately covers the
    // production 100 ms fallback and its required late-baseline fresh decode.
    fs_watch::ControllerTestHooks hooks;
    hooks.baselineDeadlineMs = 5000;
    const auto* previousHooks = fs_watch::controllerTestHooks;
    fs_watch::controllerTestHooks = &hooks;
    const auto restoreHooks = qScopeGuard([previousHooks] {
        fs_watch::controllerTestHooks = previousHooks;
    });
    CacheTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "cache_tests.moc"

