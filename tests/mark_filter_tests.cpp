// C2B: what a filter by marks shows, what a tag is, and when a marked photo leaves. The real sidecar service, journal and decoder, on generated
// files inside a QTemporaryDir; the viewer is a stand-in.
#include <QtTest>
#include <QDirIterator>
#include <QScopeGuard>
#include <QSemaphore>
#include <QTemporaryDir>
#include <algorithm>
#include <filesystem>
#include <memory>
#include <vector>
#include "operation_journal_internal.hpp"   // first: it sets NOMINMAX before windows.h
#include "copy_safety_test_support.hpp"
#include "culling_controller.hpp"
#include "directory_scan.hpp"
#include "glancelot/directory_entry_model.hpp"
#include "meta_roles_test_support.hpp"
#include "mutation_journal.hpp"
#include "sidecar_service.hpp"

using namespace glancelot;
using journal::OperationJournal;
using cstest::writeBytes;

namespace {
constexpr int kWait = 30000;
QByteArray contentOf(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); }
QByteArray sample(const char* name) { return contentOf(QStringLiteral(GLANCELOT_XMP_SAMPLES "/%1-handwritten.xmp").arg(QLatin1String(name))); }
QByteArray photoBytes(int rating = -100) {
    Exif exif;
    exif.rating = rating;
    return jpeg(QSize(9, 9), exifSegment(exif));
}
// Every file below a folder, with its content.
QMap<QString, QByteArray> everythingIn(const QString& folder) {
    QMap<QString, QByteArray> files;
    for (QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories); it.hasNext();) { const QString path = it.next(); files.insert(path, contentOf(path)); }
    return files;
}
struct Rig {
    QTemporaryDir temp;
    std::shared_ptr<OperationJournal> journal;
    std::vector<std::filesystem::path> files;
    QString current, folder;
    bool pinned{};
    std::unique_ptr<SidecarService> service;
    std::unique_ptr<CullingController> culling;

    Rig() : folder(temp.filePath("photos")) {
        QDir().mkpath(folder);
        QDir().mkpath(temp.filePath("config"));
        qputenv("GLANCELOT_CONFIG_DIR", temp.filePath("config").toUtf8());
        MetadataKeyCache::instance().clear();
        journal = OperationJournal::open(temp.filePath("profile/journal"), nullptr);
        mutation_journal::install(mutation_journal::adapt(journal, temp.filePath("profile/journal")));
    }
    ~Rig() {
        culling.reset();
        service.reset();
        mutation_journal::install(nullptr);
        setRatingOverlay({});
        qunsetenv("GLANCELOT_CONFIG_DIR");
    }
    QString file(const QString& name) const { return folder + "/" + name; }
    QString photo(const QString& name, const QByteArray& bytes = photoBytes()) {
        if (!writeBytes(file(name), bytes)) QTest::qFail(qPrintable("can't create " + name), __FILE__, __LINE__);
        files.push_back(directory_scan::nativePath(file(name)));
        return file(name);
    }
    void sidecar(const QString& name, const QByteArray& bytes) const { if (!writeBytes(file(name), bytes)) QTest::qFail("can't create a sidecar", __FILE__, __LINE__); }
    void start() {
        service = std::make_unique<SidecarService>(nullptr, sidecar::Options{QStringLiteral(GLANCELOT_DECODER_PATH), 60000, 60000, 0, 30000, 60000});
        culling = std::make_unique<CullingController>(*service, CullingController::Viewer{
            [this] { return current; }, [this] { return current; }, [] { return true; }, [] {}, [this] { return folder; },
            [this]() -> const std::vector<std::filesystem::path>& { return files; }, [](const QString&) { return true; }, {}, {}, {}, {}, [this] { return pinned; }});
    }
    void open(const QString& path) { current = path; culling->follow(); }
    void goTo(const QString& name) { // another folder, with one photo
        folder = temp.filePath(name);
        QDir().mkpath(folder);
        files.clear();
        open(photo("there.jpg"));
    }
    QStringList shows() const {
        const auto pass = culling->pass();
        QStringList names;
        for (const auto& one : files) if (const QString path = directory_scan::displayPath(one); !pass || pass->shows(path)) names << QFileInfo(path).completeBaseName();
        names.sort();
        return names;
    }
    QVariantMap settled(const QStringList& paths, const QString& filter, bool withStars) const {
        QSignalSpy answers(culling.get(), &CullingController::marksSettled);
        const int id = culling->settle(paths, filter, withStars);
        if (id == 0 || !QTest::qWaitFor([&] { return !answers.isEmpty(); }, kWait) || answers[0][0].toInt() != id) return {};
        return answers[0][1].toMap();
    }
    bool filled() const { return QTest::qWaitFor([this] { return !culling->filling(); }, kWait); }
};
}

class MarkFilterTests : public QObject {
    Q_OBJECT
private slots:
    void eachFilterShowsItsPhotos_data() {
        QTest::addColumn<QString>("filter"); QTest::addColumn<QStringList>("photos"); QTest::addColumn<int>("unclear");
        QTest::newRow("picked") << "picked" << QStringList{"four-and-picked"} << 2;           // the contradiction, and the one that can't be read
        QTest::newRow("rejected") << "rejected" << QStringList{"rejected"} << 2;
        QTest::newRow("unmarked") << "unmarked" << QStringList{"plain"} << -1;
        QTest::newRow("three stars or more") << "stars-3" << QStringList{"four-and-picked", "three-inside"} << -1;
        QTest::newRow("four stars or more") << "stars-4" << QStringList{"four-and-picked"} << -1;
        QTest::newRow("one star or more") << "stars-1" << QStringList{"four-and-picked", "three-inside", "two"} << -1;
        QTest::newRow("tagged") << "tagged" << QStringList{"two"} << 0;
        QTest::newRow("all") << "" << QStringList{"both", "cut-short", "four-and-picked", "plain", "rejected", "three-inside", "two"} << 0;
    }
    void eachFilterShowsItsPhotos() {
        QFETCH(QString, filter); QFETCH(QStringList, photos); QFETCH(int, unclear);
        Rig rig;
        const QString first = rig.photo("plain.jpg");
        rig.photo("three-inside.jpg", photoBytes(3));
        rig.photo("four-and-picked.jpg"); rig.sidecar("four-and-picked.xmp", sample("lightroom-attributes"));
        rig.photo("rejected.jpg"); rig.sidecar("rejected.xmp", sample("darktable-list"));
        const QString two = rig.photo("two.jpg"); rig.sidecar("two.xmp", sample("capture-one-elements"));
        rig.photo("both.jpg"); rig.sidecar("both.jpg.xmp", sample("darktable-list")); rig.sidecar("both.xmp", sample("lightroom-attributes"));
        rig.photo("cut-short.jpg"); rig.sidecar("cut-short.xmp", {}); // as in the middle of a save: nobody can say
        rig.start();
        rig.open(first);
        QCOMPARE(rig.culling->mark("toggle-tag", {two}), 1);
        rig.culling->setFilter(filter);
        QVERIFY(rig.filled());
        QStringList shown = rig.shows();
        if (filter.startsWith("stars")) shown.removeAll("both");       // its stars may or may not be certain. Its rejection never is
        QCOMPARE(shown, photos);
        if (unclear >= 0) QCOMPARE(rig.culling->unclear(), unclear);
        else QVERIFY(rig.culling->unclear() >= 1);
        QCOMPARE(rig.culling->filterName(filter).isEmpty(), filter.isEmpty());
    }
    // What hasn't been read is not unmarked.
    void nothingCountsAsUnmarkedBeforeItIsRead() {
        Rig rig;
        const QString first = rig.photo("a.jpg");
        rig.photo("b.jpg");
        rig.start();
        rig.open(first);
        rig.culling->setFilter("unmarked");
        QVERIFY(rig.culling->filling());
        QCOMPARE(rig.shows(), QStringList());
        QVERIFY(rig.culling->pass()->isOpen(rig.file("b.jpg")));
        QVERIFY(rig.filled());
        QCOMPARE(rig.shows(), QStringList({"a", "b"}));
        QVERIFY(!rig.culling->pass()->isOpen(rig.file("b.jpg")));
    }
    void aTagIsInNoFile() {
        Rig rig;
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg");
        rig.sidecar("b.xmp", sample("lightroom-attributes"));
        rig.start();
        rig.open(a);
        const auto before = everythingIn(rig.folder);
        QSignalSpy marked(rig.culling.get(), &CullingController::marked);
        QVERIFY(rig.culling->isMark("toggle-tag"));
        QCOMPARE(rig.culling->mark("toggle-tag", {a, b}), 1);
        QVERIFY(rig.culling->marksOf(a).value("tagged").toBool() && rig.culling->marksOf(b).value("tagged").toBool());
        QCOMPARE(rig.culling->tagged(), 2);
        QCOMPARE(marked.size(), 1);
        QVERIFY(!rig.culling->saving() && !rig.service->writesPending() && !rig.service->pendingEdit(a));
        // All have one, so it goes.
        QCOMPARE(rig.culling->mark("toggle-tag", {a}), 1);
        QVERIFY(!rig.culling->marksOf(a).value("tagged").toBool());
        QCOMPARE(rig.culling->mark("toggle-tag", {a, b}), 1);           // one of them had none
        QCOMPARE(rig.culling->tagged(), 2);
        // It stays in other folders, and the end of the app is the end of it.
        const QString home = rig.folder;
        rig.goTo("other");
        QCOMPARE(rig.culling->tagged(), 2);
        QVERIFY(rig.culling->marksOf(a).value("tagged").toBool());
        QCOMPARE(everythingIn(home), before);
        QVERIFY(rig.journal->list(10).empty());
        rig.culling->clearTags();
        QCOMPARE(rig.culling->tagged(), 0);
    }
    void aTagGoesWithItsPhoto() {
        Rig rig;
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg"), c = rig.photo("c.jpg");
        rig.start();
        rig.open(a);
        rig.culling->mark("toggle-tag", {a, b, c});
        const auto tagged = [&](const QString& path) { return rig.culling->marksOf(path).value("tagged").toBool(); };
        rig.culling->filesMoved({a}, {rig.file("new.jpg")});
        QVERIFY(!tagged(a) && tagged(rig.file("new.jpg")));
        rig.culling->filesMoved({rig.folder}, {rig.temp.filePath("elsewhere")}); // the folder around them
        QVERIFY(!tagged(b) && tagged(rig.temp.filePath("elsewhere/b.jpg")) && tagged(rig.temp.filePath("elsewhere/new.jpg")));
        rig.culling->filesMoved({rig.temp.filePath("elsewhere/b.jpg")}, {});      // deleted
        QVERIFY(!tagged(rig.temp.filePath("elsewhere/b.jpg")));
        rig.culling->filesMoved({rig.temp.filePath("else")}, {});                 // only the beginning of its name
        QCOMPARE(rig.culling->tagged(), 2);
    }
    // It has lost what the filter asks for, and stays until the person goes on: on the canvas, or in the grid.
    void aMarkedPhotoStaysUntilThePersonGoesOn_data() {
        QTest::addColumn<bool>("grid");
        QTest::newRow("on the canvas") << false;
        QTest::newRow("in the grid") << true;
    }
    void aMarkedPhotoStaysUntilThePersonGoesOn() {
        QFETCH(bool, grid);
        Rig rig;
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg"), c = rig.photo("c.jpg");
        rig.start();
        rig.open(a);
        rig.culling->wentOn(a);
        rig.culling->setFilter("unmarked");
        QVERIFY(rig.filled());
        QCOMPARE(rig.culling->mark("rate-3", {a}), 1);
        QCOMPARE(rig.shows(), QStringList({"a", "b", "c"}));
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(rig.shows(), QStringList({"a", "b", "c"}));
        rig.culling->wentOn(a);                                         // still there
        QCOMPARE(rig.shows(), QStringList({"a", "b", "c"}));
        QSignalSpy news(rig.culling.get(), &CullingController::passChanged);
        if (grid) rig.culling->wentOn(b); else rig.open(b);
        QCOMPARE(news.size(), 0);                                       // whoever moved still counts rows
        QCOMPARE(rig.shows(), QStringList({"b", "c"}));
        QTRY_VERIFY_WITH_TIMEOUT(news.size() > 0, kWait);
        QVERIFY(QFileInfo::exists(c));
    }
    // The folder is read again after every change on the drive. Nothing disappears meanwhile.
    void aRefreshKeepsWhatShows() {
        Rig rig;
        const QString a = rig.photo("a.jpg");
        rig.photo("b.jpg", photoBytes(4));
        rig.photo("c.jpg");
        rig.start();
        rig.open(a);
        rig.culling->setFilter("unmarked");
        QVERIFY(rig.filled());
        QCOMPARE(rig.shows(), QStringList({"a", "c"}));
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->counting(), kWait);
        QStringList others;
        QObject scope;
        connect(rig.culling.get(), &CullingController::progressChanged, &scope, [&] { if (rig.shows() != QStringList({"a", "c"})) others << rig.shows().join(","); });
        rig.culling->folderChanged();
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->counting(), kWait);        // it began
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->counting(), kWait);
        QVERIFY2(others.isEmpty(), qPrintable(others.join(" | ")));
    }
    void theFilterEndsWithTheFolderUnlessItIsPinned() {
        Rig rig;
        const QString a = rig.photo("a.jpg");
        rig.start();
        rig.open(a);
        rig.culling->setFilter("unmarked");
        QVERIFY(rig.filled());
        rig.pinned = true;
        rig.goTo("second");
        QCOMPARE(rig.culling->filter(), QString("unmarked"));
        QVERIFY(rig.culling->filling());                                // nothing of the other folder counts here
        QVERIFY(rig.filled());
        QCOMPARE(rig.shows(), QStringList("there"));
        rig.pinned = false;
        rig.goTo("third");
        QCOMPARE(rig.culling->filter(), QString());
        QVERIFY(!rig.culling->pass());
    }
    // 20,000 rows, of which every third shows, then others. The view keeps its rows when few change.
    void theGridFollowsInPlace() {
        constexpr int kMany = 20000;
        QTemporaryDir temp; QVERIFY(temp.isValid());
        const QString folder = temp.filePath("photos"); QVERIFY(QDir().mkpath(folder) && QDir().mkpath(folder + "/a folder"));
        for (int i = 0; i < kMany; ++i) { QFile file(QString("%1/p%2.jpg").arg(folder).arg(i, 5, 10, QLatin1Char('0'))); QVERIFY(file.open(QIODevice::WriteOnly)); }
        DirectoryEntryModel grid;
        grid.setActive(true);
        grid.setDirectory(folder);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && grid.count() == kMany + 1, 2 * kWait);
        const auto keyOf = [&](int i) { return directory_scan::keyFor(QString("%1/p%2.jpg").arg(folder).arg(i, 5, 10, QLatin1Char('0'))); };
        QSet<QString> keys;
        for (int i = 0; i < kMany; i += 3) keys.insert(keyOf(i));
        QElapsedTimer clock;
        clock.start();
        grid.setPhotoPass(std::make_shared<const QSet<QString>>(keys));
        const qint64 first = clock.restart();
        QCOMPARE(grid.count(), int(keys.size()));                       // no folder
        QVERIFY(grid.hasFilter());
        QSignalSpy resets(&grid, &QAbstractItemModel::modelReset), removed(&grid, &QAbstractItemModel::rowsRemoved), inserted(&grid, &QAbstractItemModel::rowsInserted);
        grid.select(1);
        keys.remove(keyOf(0)); keys.insert(keyOf(1)); keys.insert(keyOf(4));
        clock.start();
        grid.setPhotoPass(std::make_shared<const QSet<QString>>(keys));
        const qint64 second = clock.elapsed();
        qInfo("20,000 photos: the filter goes on in %lld ms, and three rows change in %lld ms", static_cast<long long>(first), static_cast<long long>(second));
        QCOMPARE(resets.size(), 0); QCOMPARE(removed.size(), 1); QVERIFY(inserted.size() >= 1);
        QCOMPARE(grid.count(), int(keys.size()));
        QCOMPARE(grid.selectedPaths().size(), 1);
        QCOMPARE(directory_scan::keyFor(grid.selectedPaths().value(0)), keyOf(3));
        grid.setFilter("p0000", false);                                 // both filters count
        QCOMPARE(grid.count(), 5);                                      // 1, 3, 4, 6 and 9
        grid.clearFilter();
        QCOMPARE(grid.count(), int(keys.size()));
        grid.setPhotoPass(nullptr);
        QCOMPARE(grid.count(), kMany + 1);
        QVERIFY(first < 2000 && second < 2000);
    }
    // What a file command gets. Everything is read from the files again, and what nobody can say for certain stays.
    void onlyCertainRejectionsAreTaken() {
        Rig rig;
        const QString plain = rig.photo("plain.jpg"), rejected = rig.photo("rejected.jpg"), starred = rig.photo("starred.jpg");
        rig.sidecar("rejected.xmp", sample("darktable-list"));
        const QString inside = rig.photo("stars-inside.jpg", photoBytes(4)); rig.sidecar("stars-inside.xmp", sample("darktable-list"));
        const QString both = rig.photo("both.jpg"); rig.sidecar("both.jpg.xmp", sample("darktable-list")); rig.sidecar("both.xmp", sample("lightroom-attributes"));
        const QString cutShort = rig.photo("cut-short.jpg"); rig.sidecar("cut-short.xmp", {});
        rig.start();
        rig.culling->installOverlay();                                 // as in the app: then a sidecar's rejection hides the stars inside
        rig.open(plain);
        QCOMPARE(rig.culling->mark("rate-4", {starred}), 1);
        QCOMPARE(rig.culling->mark("flag-reject", {starred}), 1);      // its stars are hidden now, not gone
        const QStringList all{plain, rejected, starred, inside, both, cutShort};
        QVariantMap now = rig.settled(all, "rejected", false);
        QCOMPARE(now["paths"].toStringList(), QStringList(rejected));
        QCOMPARE(now["stars"].toInt(), 2);
        QCOMPARE(now["conflicting"].toInt(), 1);
        QCOMPARE(now["unread"].toInt(), 1);
        QCOMPARE(now["others"].toInt(), 1);
        now = rig.settled(all, "rejected", true);
        QCOMPARE(now["paths"].toStringList(), QStringList({rejected, starred, inside}));
        // Another program takes the rejection back, and nobody has told the app.
        rig.sidecar("rejected.xmp", sample("lightroom-attributes"));
        now = rig.settled({rejected, starred}, "rejected", true);
        QCOMPARE(now["paths"].toStringList(), QStringList(starred));
        QCOMPARE(now["others"].toInt(), 1);
        rig.culling->mark("toggle-tag", {both});
        QCOMPARE(rig.settled({plain, both}, "tagged", true)["paths"].toStringList(), QStringList(both));
    }
    // Stars that can't be read, a format in which nobody looks for them, and a photo in which nothing points to any.
    void whatNobodyKnowsAboutStars_data() {
        QTest::addColumn<QString>("suffix"); QTest::addColumn<QByteArray>("bytes"); QTest::addColumn<int>("stars");
        const auto row = [](const char* name, const char* suffix, const QByteArray& bytes, OwnStars stars) { QTest::newRow(name) << QString(suffix) << bytes << int(stars); };
        const QByteArray large(50 * 1024, 'x'), profile = segment(0xE2, large);
        row("no such rating", "jpg", photoBytes(99), OwnStars::Unreadable);
        row("another form", "jpg", jpeg(QSize(9, 9), xmpSegment("<x xap:Rating=\"5\"/>")), OwnStars::Unreadable);
        row("metadata past the read limit", "jpg", jpeg(QSize(9, 9), profile + profile), OwnStars::Unreadable);
        row("damaged", "jpg", QByteArray("\xFF\xD8\xFF\xD9", 4), OwnStars::Unreadable);
        row("CR3", "cr3", QByteArray("\0\0\0\x18" "ftypcrx \0\0\0\1crx isom", 24), OwnStars::NotSearched);
        row("RAF", "raf", QByteArray("FUJIFILMCCD-RAW 0201").leftJustified(92, '\0'), OwnStars::NotSearched);
        row("ORF", "orf", QByteArray("IIRO\x08").leftJustified(14, '\0'), OwnStars::NotSearched);
        row("RW2", "rw2", QByteArray("IIU\0\x08", 5).leftJustified(14, '\0'), OwnStars::NotSearched);
        const auto chunk = [](const QByteArray& type, const QByteArray& data) { Writer w{false, {}}; w.number(quint32(data.size()), 4); return w.out + type + data + QByteArray(4, '\0'); };
        row("a large PNG", "png", QByteArray("\x89PNG\r\n\x1A\n", 8) + chunk("IHDR", QByteArray("\0\0\0\x09\0\0\0\x09\x08\2\0\0\0", 13)) + chunk("IDAT", large + large) + chunk("IEND", {}), OwnStars::None);
    }
    void whatNobodyKnowsAboutStars() {
        QFETCH(QString, suffix); QFETCH(QByteArray, bytes); QFETCH(int, stars);
        const bool unreadable = stars == int(OwnStars::Unreadable);
        Rig rig;
        const QString plain = rig.photo("plain." + suffix, bytes), rejected = rig.photo("rejected." + suffix, bytes);
        rig.sidecar("rejected.xmp", sample("darktable-list"));
        rig.start();
        rig.culling->installOverlay();
        rig.open(plain);
        QVariantMap now = rig.settled({rejected}, "rejected", false);
        QCOMPARE(now["paths"].toStringList(), unreadable ? QStringList() : QStringList(rejected));
        QCOMPARE(now["starsUnread"].toInt(), unreadable ? 1 : 0);
        QCOMPARE(now["stars"].toInt(), 0);
        QCOMPARE(now["notSearched"].toStringList(), stars == int(OwnStars::NotSearched) ? QStringList(rejected) : QStringList());
        now = rig.settled({rejected}, "rejected", true);
        QCOMPARE(now["paths"].toStringList(), QStringList(rejected));
        QCOMPARE(now["starsUnread"].toInt(), 0);
        rig.culling->setFilter("unmarked");
        QVERIFY(rig.filled());
        QCOMPARE(rig.shows().contains("plain"), !unreadable);
        QCOMPARE(rig.culling->unclear(), unreadable ? 1 : 0);
        rig.culling->setFilter("stars-1");
        QVERIFY(rig.filled());
        QCOMPARE(rig.shows(), QStringList());
        QCOMPARE(rig.culling->unclear(), unreadable ? 1 : 0);
        rig.culling->setFilter("rejected");
        QVERIFY(rig.filled());
        QCOMPARE(rig.shows(), QStringList("rejected"));
    }
    // A command for a photo, or for the folder around it, goes on when the sidecar is there. Others don't wait.
    void aFileCommandWaitsForTheMark() {
        Rig rig;
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg");
        rig.start();
        rig.open(a);
        QCOMPARE(rig.culling->settle({a, b}, {}, false), 0);
        QSemaphore gate;
        journal::detail::setHookForTesting([&gate](journal::detail::Point point, const QString&) {
            if (point == journal::detail::Point::IntentsDurable) gate.tryAcquire(1, 4 * kWait);
            return false;
        });
        const auto open = qScopeGuard([&gate] { gate.release(100); journal::detail::setHookForTesting({}); });
        QCOMPARE(rig.culling->mark("rate-3", {a}), 1);
        QStringList answers;
        QObject scope;
        connect(rig.culling.get(), &CullingController::marksSettled, &scope, [&](int id) { answers << QString("%1 %2").arg(id).arg(QFileInfo::exists(rig.file("a.xmp"))); });
        QCOMPARE(rig.culling->settle({b}, {}, false), 0);
        const int photo = rig.culling->settle({a}, {}, false), folder = rig.culling->settle({rig.folder}, {}, false);
        QVERIFY(photo > 0 && folder > photo);
        QCoreApplication::processEvents();
        QCOMPARE(answers, QStringList());
        gate.release(100);
        QTRY_COMPARE_WITH_TIMEOUT(answers, QStringList({QString("%1 1").arg(photo), QString("%1 1").arg(folder)}), kWait);
    }
    void aPhotoOnItsWayTakesNoMark() {
        Rig rig;
        const QString a = rig.photo("a.jpg"), half = rig.photo("a.CR2"), b = rig.photo("b.jpg");
        rig.start();
        rig.open(a);
        QSignalSpy notices(rig.culling.get(), &CullingController::notice);
        rig.culling->reserve("move", {a});
        QCOMPARE(rig.culling->mark("rate-3", {b, a}), 0);               // all or nothing, as elsewhere
        QCOMPARE(notices.size(), 1);
        QVERIFY(notices[0][0].toString().contains("a.jpg"));
        QCOMPARE(rig.culling->mark("rate-3", {half}), 0);               // it may have the same sidecar
        rig.culling->reserve("delete", {rig.folder});
        rig.culling->reserve("move", {});
        QCOMPARE(rig.culling->mark("rate-3", {b}), 0);
        rig.culling->reserve("delete", {});
        QCOMPARE(rig.culling->mark("rate-3", {b}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QVERIFY(!QFileInfo::exists(rig.file("a.xmp")) && QFileInfo::exists(rig.file("b.xmp")));
    }
    void aHalfThatIsNotChosenKeepsItsPair() {
        Rig rig;
        const QString jpg = rig.photo("IMG.jpg"), raw = rig.photo("IMG.CR2"), other = rig.photo("other.jpg");
        rig.start();
        rig.open(jpg);
        QTRY_COMPARE_WITH_TIMEOUT(rig.culling->total(), 3, kWait);
        QCOMPARE(rig.culling->withoutOtherHalves({jpg, other}, {jpg, raw, rig.file("IMG.xmp"), other}), QStringList(other));
        QCOMPARE(rig.culling->withoutOtherHalves({jpg, raw}, {jpg, raw, rig.file("IMG.xmp")}), QStringList({jpg, raw}));
        QCOMPARE(rig.culling->withoutOtherHalves({other}, {other, rig.file("other.xmp"), rig.file("other.mov")}), QStringList(other));
    }
};
QTEST_GUILESS_MAIN(MarkFilterTests)
#include "mark_filter_tests.moc"
