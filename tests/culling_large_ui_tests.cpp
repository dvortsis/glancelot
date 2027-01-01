// C2A: how long the window stands still when many selected photos get a mark, in a large folder, with the grid and its tiles. What is
// measured is printed. The limit is only there for what grows with the square of the number.
#include "culling_ui_support.hpp"
#include <numeric>

class CullingLargeUiTests : public QObject, private CullingWindow {
    Q_OBJECT
    static constexpr int kLimitMs = 5000, kLong = 120000;

    // Shows a folder of so many photos in the grid, which has the keyboard then.
    bool showFolder(const Photos& media, int count) {
        const QByteArray bytes = contentOf(media.path(0));
        for (int i = 1; i < count; ++i) if (!writeAll(media.path(i), bytes)) return false;
        if (flag(*h, "gridMode")) h->viewer.trigger("grid");
        h->viewer.open(media.path(0));
        if (!QTest::qWaitFor([&] { return h->viewer.imageReady() && h->viewer.fileCount() == count && shownPath() == media.path(0) && !flag(*h, "gridMode"); }, kLong)) return false;
        h->viewer.trigger("grid");
        auto* grid = h->window->findChild<QQuickItem*>("photoGridView");
        return grid && QTest::qWaitFor([&] { return flag(*h, "gridScope") && !h->fileGrid.loading() && h->fileGrid.count() == count && grid->hasActiveFocus(); }, kLong);
    }

    // Until everything is written or taken back. Nothing here waits, so all of the time is work.
    qint64 longestWait() const {
        qint64 longest = 0;
        QElapsedTimer clock;
        QDeadlineTimer limit(3 * kLong);
        while (culling->saving() && !limit.hasExpired()) {
            clock.restart();
            QCoreApplication::processEvents();
            longest = std::max(longest, clock.elapsed());
        }
        return longest;
    }
private slots:
    void initTestCase() {
        openWindow(); if (QTest::currentTestFailed()) return;
        for (const char* key : {"3", "4"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
    }
    void cleanupTestCase() { closeWindow(); }

    // Without a journal nothing can be written, and all marks are taken back.
    void allOfThemAreTakenBack() {
        constexpr int kMany = 20000;
        Photos media(1); QVERIFY(showFolder(media, kMany));
        mutation_journal::install(nullptr);
        const auto again = qScopeGuard([this] { installJournal(); });
        h->fileGrid.selectAll();
        QCOMPARE(h->fileGrid.selectedCount(), kMany);
        QElapsedTimer clock;
        QVariant photos;
        clock.start();
        QVERIFY(QMetaObject::invokeMethod(h->object("photoGrid"), "photoTargets", Q_RETURN_ARG(QVariant, photos)));
        const qint64 targets = clock.restart();
        press(Qt::Key_3);
        const qint64 key = clock.elapsed();
        QVERIFY(culling->saving());
        const qint64 longest = longestWait();
        qInfo("20,000 selected photos: finding them %lld ms, the key press %lld ms, the longest wait until all are taken back %lld ms",
              static_cast<long long>(targets), static_cast<long long>(key), static_cast<long long>(longest));
        QVERIFY(!culling->saving());
        QVERIFY2(canvasNotice().contains(QStringLiteral("%L1 other photos").arg(kMany - 1)), qPrintable(canvasNotice()));
        QVERIFY(key < kLimitMs && longest < kLimitMs);
    }
    // Portions that are written, with the sidecars appearing in the folder while the grid shows it. All files together stay below the
    // 20,000 up to which the folder's watcher looks at single ones.
    void portionsAreWrittenWhileTheGridShows() {
        constexpr int kMany = 19000, kSome = 600;
        Photos media(1); QVERIFY(showFolder(media, kMany));
        h->fileGrid.select(0);
        h->fileGrid.select(kSome - 1, DirectoryEntryModel::Range);
        QCOMPARE(h->fileGrid.selectedCount(), kSome);
        const QStringList photos = h->fileGrid.selectedPaths();
        QList<int> sizes;
        QObject scope;
        connect(h->viewer.sidecarService(), &SidecarService::finished, &scope, [&sizes](const sidecar::WriteResult& result) { sizes << int(result.photos.size()); });
        QElapsedTimer all, clock;
        all.start(); clock.start();
        press(Qt::Key_4);
        const qint64 key = clock.elapsed();
        QVERIFY(culling->saving());
        const qint64 longest = longestWait(), written = all.elapsed();
        QStringList said;
        for (const int size : std::as_const(sizes)) said << QString::number(size);
        qInfo("600 of 19,000 photos: the key press %lld ms, all written after %lld ms in portions of %s, the longest wait meanwhile %lld ms",
              static_cast<long long>(key), static_cast<long long>(written), qPrintable(said.join(QStringLiteral(", "))), static_cast<long long>(longest));
        QVERIFY(!culling->saving());
        QVERIFY(sizes.size() > 1); QCOMPARE(std::accumulate(sizes.begin(), sizes.end(), 0), kSome);
        const auto files = h->viewer.sidecarService()->reader()(photos, {});
        QCOMPARE(files.size(), std::size_t(kSome));
        for (const auto& file : files) { QVERIFY(file.known && file.rating() == std::optional<std::int8_t>(4)); QCOMPARE(culling->marksOf(file.photo).value("rating").toInt(), 4); }
        QVERIFY(key < kLimitMs && longest < kLimitMs); QVERIFY(media.untouched());
    }
};

QTEST_MAIN(CullingLargeUiTests)
#include "culling_large_ui_tests.moc"
