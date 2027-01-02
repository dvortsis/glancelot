// C2A: how long the window stands still when many selected photos get a mark, in a large folder, with the grid and its tiles. What is
// measured is printed. The limit is only there for what grows with the square of the number. Three entries of CTest: culling_large_ui for the
// large folder, culling_pairs_ui for the pairs, and culling_question_ui for the question that "Delete rejected photos" asks (C2B).
#include "culling_ui_support.hpp"
#include "meta_roles_test_support.hpp"
#include "glancelot/file_operations.hpp"
#include <functional>
#include <numeric>

// Nothing is deleted here.
struct NoTrash final : TrashBackend { DeleteResult moveToTrash(const MutationTarget& target) override { return {target.path, DeleteOutcome::Denied, "not in this test"}; } };

class CullingLargeUiTests : public QObject, private CullingWindow {
    Q_OBJECT
    // With the 300 sidecars it stays below the 20,000 files up to which the folder's watcher looks at single ones. The waits together
    // stay below the limits that CTest has.
    static constexpr int kMany = 19500, kSome = 300, kPairs = 1000, kLimitMs = 5000, kLong = 60000, kProgress = 30000;
    std::unique_ptr<Photos> media;

    // Until everything is written or taken back. Nothing here waits, so all of the time is work. With `done`, which counts the files that are
    // written, it goes on as long as that number grows: only a write that hangs ends it early.
    qint64 longestWait(const int* done = nullptr) const {
        qint64 longest = 0;
        QElapsedTimer clock;
        int before = done ? *done : 0;
        QDeadlineTimer limit(done ? kProgress : kLong);
        while (culling->saving() && !limit.hasExpired()) {
            clock.restart();
            QCoreApplication::processEvents();
            longest = std::max(longest, clock.elapsed());
            if (done && std::exchange(before, *done) != *done) limit.setRemainingTime(kProgress);
        }
        return longest;
    }
    void showInGrid(Photos& photos, int count, int otherFiles = 0) {
        photos.count = count;
        h->viewer.open(photos.path(0));
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageReady() && h->viewer.fileCount() == count && shownPath() == photos.path(0), kLong);
        if (!flag(*h, "gridScope")) h->viewer.trigger("grid");
        auto* grid = h->window->findChild<QQuickItem*>("photoGridView"); QVERIFY(grid);
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "gridScope") && !h->fileGrid.loading() && h->fileGrid.count() == count + otherFiles && grid->hasActiveFocus(), kLong);
    }
    void openTheLargeFolder() {
        if (media) return;
        media = std::make_unique<Photos>(1);
        const QByteArray bytes = contentOf(media->path(0));
        for (int i = 1; i < kMany; ++i) if (!writeAll(media->path(i), bytes)) QFAIL("can't create the photos");
        showInGrid(*media, kMany);
    }
private slots:
    void initTestCase() {
        trash = std::make_unique<NoTrash>();
        openWindow(); if (QTest::currentTestFailed()) return;
        for (const char* key : {"3", "4", "P", "U", "X"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
    }
    void cleanupTestCase() { closeWindow(); media.reset(); }

    // Without a journal nothing can be written, and all marks are taken back.
    void allOfThemAreTakenBack() {
        openTheLargeFolder(); if (QTest::currentTestFailed()) return;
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
        qInfo("19,500 selected photos: finding them %lld ms, the key press %lld ms, the longest wait until all are taken back %lld ms",
              static_cast<long long>(targets), static_cast<long long>(key), static_cast<long long>(longest));
        QVERIFY(!culling->saving());
        QVERIFY2(canvasNotice().contains(QStringLiteral("%L1 other photos").arg(kMany - 1)), qPrintable(canvasNotice()));
        QVERIFY(key < kLimitMs && longest < kLimitMs);
    }
    // Portions that are written, with the sidecars appearing in the folder while the grid shows it.
    void portionsAreWrittenWhileTheGridShows() {
        openTheLargeFolder(); if (QTest::currentTestFailed()) return;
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
        qInfo("300 of 19,500 photos: the key press %lld ms, all written after %lld ms in portions of %s, the longest wait meanwhile %lld ms",
              static_cast<long long>(key), static_cast<long long>(written), qPrintable(said.join(QStringLiteral(", "))), static_cast<long long>(longest));
        QVERIFY(!culling->saving());
        QVERIFY(sizes.size() > 1); QCOMPARE(std::accumulate(sizes.begin(), sizes.end(), 0), kSome);
        const auto files = h->viewer.sidecarService()->reader()(photos, {});
        QCOMPARE(files.size(), std::size_t(kSome));
        for (const auto& file : files) { QVERIFY(file.known && file.rating() == std::optional<std::int8_t>(4)); QCOMPARE(culling->marksOf(file.photo).value("rating").toInt(), 4); }
        QVERIFY(key < kLimitMs && longest < kLimitMs); QVERIFY(media->untouched());
    }
    // A rejection and its end have to look inside both files of each pair, for stars that no sidecar has. What the person sees doesn't
    // wait for that: the flags change with the key, and so does the next key's mark while the one before it is being written.
    void rejectedPairsGetTheirStarsBack() {
        Photos pairs(1);
        Exif exif;
        exif.rating = 4;
        const QByteArray raw = tiffBlock(exif), jpg = jpeg(QSize(9, 9));
        QStringList photos;
        for (int i = 0; i < kPairs; ++i) for (const char* type : {"CR2", "jpg"}) {
            photos << pairs.dir.filePath(QStringLiteral("IMG_%1.%2").arg(i, 4, 10, QLatin1Char('0')).arg(QLatin1String(type)));
            const QByteArray& bytes = pairs.bytes[photos.last()] = type[0] == 'C' ? raw : jpg;
            if (!writeAll(photos.last(), bytes)) QFAIL("can't create the photos");
        }
        showInGrid(pairs, 1 + int(photos.size())); if (QTest::currentTestFailed()) return;
        h->fileGrid.select(h->fileGrid.rowOf(photos.first()));
        h->fileGrid.select(h->fileGrid.rowOf(photos.last()), DirectoryEntryModel::Range);
        QCOMPARE(h->fileGrid.selectedCount(), int(photos.size()));
        const auto show = [&](const char* what, bool value) { return std::all_of(photos.begin(), photos.end(), [&](const QString& photo) { return marks(photo, what).toBool() == value; }); };
        QElapsedTimer clock;
        const auto timed = [&](int key) { clock.start(); press(key); return clock.elapsed(); };
        const auto number = [](qint64 value) { return static_cast<long long>(value); };
        int done = 0;
        QObject scope;
        connect(h->viewer.sidecarService(), &SidecarService::finished, &scope, [&done](const sidecar::WriteResult& result) { done += int(result.photos.size()); });

        const qint64 reject = timed(Qt::Key_X);
        QVERIFY(culling->saving() && show("rejected", true));
        const qint64 whileRejecting = longestWait(&done), rejected = clock.elapsed();
        qInfo("1,000 pairs rejected: the key press %lld ms, %d of 2,000 files written after %lld ms, the longest wait meanwhile %lld ms",
              number(reject), std::exchange(done, 0), number(rejected), number(whileRejecting));
        QVERIFY(!culling->saving());

        const qint64 unmark = timed(Qt::Key_U);
        QVERIFY(culling->saving() && show("rejected", false));
        const qint64 pick = timed(Qt::Key_P);                     // while the rejections are being ended
        QVERIFY(culling->saving() && show("picked", true));
        const qint64 whilePicking = longestWait(&done), picked = clock.elapsed();
        qInfo("and unmarked, then picked at once: the key presses %lld and %lld ms, %d files written after %lld ms, the longest wait meanwhile %lld ms",
              number(unmark), number(pick), done, number(picked), number(whilePicking));
        QVERIFY(!culling->saving());
        const auto files = h->viewer.sidecarService()->reader()(photos, {});
        QCOMPARE(files.size(), std::size_t(photos.size()));
        for (const auto& file : files) QVERIFY2(file.known && file.rating() == std::optional<std::int8_t>(4) && file.marks.flag == xmp::Flag::Pick, qPrintable(file.photo));
        QVERIFY(show("picked", true));
        for (const qint64 time : {reject, unmark, pick, whileRejecting, whilePicking}) QVERIFY(time < kLimitMs);
        QVERIFY(pairs.untouched());
    }
    // "Delete rejected photos" in a folder of nearly 100,000 files, which is all that the grid shows: of its photos every fourth is rejected,
    // by a file beside it. From the command to the question, for which all marks and all files are read again.
    void theQuestionInALargeFolder() {
#ifdef Q_OS_WIN
        constexpr int kPhotos = 16000;                         // files take much longer to make there
#else
        constexpr int kPhotos = 79600;
#endif
        constexpr int kEvery = 4, kRejected = kPhotos / kEvery;
        Photos folder(1);
        const QByteArray bytes = contentOf(folder.path(0)), rejection = contentOf(QStringLiteral(GLANCELOT_XMP_SAMPLES "/darktable-list-handwritten.xmp"));
        QVERIFY(rejection.contains("Rating"));
        for (int i = 1; i < kPhotos; ++i) if (!writeAll(folder.path(i), bytes)) QFAIL("can't create the photos");
        for (int i = 0; i < kPhotos; i += kEvery) if (!writeAll(folder.dir.filePath(QFileInfo(folder.path(i)).completeBaseName() + ".xmp"), rejection)) QFAIL("can't create the sidecars");
        showInGrid(folder, kPhotos, kRejected); if (QTest::currentTestFailed()) return;
        QObject* flow = h->object("deleteFlow");
        QObject* dialog = h->object("deleteConfirmation");
        // Until `done`, at most `limit`. How long the interface thread was held at once.
        const auto until = [](const std::function<bool()>& done, qint64 limit) {
            qint64 longest = 0;
            QElapsedTimer clock;
            QDeadlineTimer deadline(limit);
            while (!done() && !deadline.hasExpired()) {
                clock.restart();
                QCoreApplication::processEvents();
                longest = std::max(longest, clock.elapsed());
            }
            return longest;
        };
        const auto number = [](qint64 value) { return static_cast<long long>(value); };
        QElapsedTimer all;
        all.start();
        culling->setFilter("rejected");
        // How the rows came, for a run that is too slow: after how long each further tenth was there, and how often there were fewer than before.
        QStringList pace; int rows = h->fileGrid.count(), fewer = 0;
        const auto note = [&] {
            const int now = h->fileGrid.count();
            if (now < rows) ++fewer;
            if (now / (kRejected / 10) > rows / (kRejected / 10)) pace << QString("%1 after %2 ms").arg(now).arg(all.elapsed());
            rows = now;
        };
        const qint64 whileFiltering = until([&] { note(); return !culling->filling() && !culling->counting() && !h->fileGrid.loading() && !h->fileGrid.property("arriving").toBool() && rows == kRejected; }, 2 * kLong);
        const qint64 filtered = all.elapsed();
        qInfo("the filter's rows: %s. Fewer than before: %d times", qPrintable(pace.join(", ")), fewer);
        QVERIFY2(rows == kRejected && !culling->filling() && !culling->counting(), qPrintable(QString("%1 of %2 rows after %3 ms, marks still being read: %4, counted: %5 (%6 of %7), files being listed: %8, the longest wait of the interface thread %9 ms")
            .arg(rows).arg(kRejected).arg(filtered).arg(culling->filling()).arg(!culling->counting()).arg(culling->reviewed()).arg(culling->total()).arg(h->fileGrid.loading()).arg(whileFiltering)));

        qint64 settled = -1, planned = -1;
        QObject scope;
        connect(culling, &CullingController::marksSettled, &scope, [&] { settled = all.elapsed(); });
        connect(&h->fileOperations, &FileOperationService::planReady, &scope, [&] { planned = all.elapsed(); });
        all.restart();
        h->viewer.trigger("delete-rejected");
        const qint64 command = all.elapsed();
        const qint64 whileAsking = until([&] { return dialog->property("opened").toBool() && flow->property("phase").toString() == "confirm"; }, 2 * kLong);
        const qint64 asked = all.elapsed();
        const QVariantMap summary = flow->property("summary").toMap();
        const int files = int(summary["targets"].toList().size());
        qInfo("a folder of %d photos and %d .xmp files: the filter \"rejected\" after %lld ms, the longest wait meanwhile %lld ms. Delete rejected photos: the command %lld ms, "
              "the marks read again after %lld ms, the plan after %lld ms, the question after %lld ms, the longest wait meanwhile %lld ms. It is about %d files%s",
              kPhotos, kRejected, number(filtered), number(whileFiltering), number(command), number(settled), number(planned), number(asked), number(whileAsking), files,
              summary["companionsIncomplete"].toBool() ? ", and not every .xmp file could be checked" : "");
        QCOMPARE(flow->property("phase").toString(), QString("confirm"));
        QCOMPARE(flow->property("photosGoing").toInt(), kRejected);
        QCOMPARE(files, kRejected + flow->property("sidecarsGoing").toInt());
        QVERIFY(whileFiltering < kLimitMs && command < kLimitMs && whileAsking < kLimitMs);
        QMetaObject::invokeMethod(dialog, "close");
        QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), kWait);
        culling->setFilter("");
    }
};

QTEST_MAIN(CullingLargeUiTests)
#include "culling_large_ui_tests.moc"
