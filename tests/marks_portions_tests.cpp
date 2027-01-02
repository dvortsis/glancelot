// C2B, portions: a folder is listed once for the .xmp files of all its photos, however many portions they are read in, and what comes or goes
// meanwhile isn't missed. The real sidecar service, controller and journal, on generated files inside a QTemporaryDir. The decoder's sidecar
// mode is the real one too, but this program runs it itself (--sidecar-server), so that it can count the listings.
#include <QtTest>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <stop_token>
#include <vector>
#include "operation_journal_internal.hpp"   // first: it sets NOMINMAX before windows.h
#include "../src/worker/sidecar_server.hpp"
#include "copy_safety_test_support.hpp"
#include "culling_controller.hpp"
#include "directory_scan.hpp"
#include "meta_roles_test_support.hpp"
#include "mutation_journal.hpp"
#include "sidecar_service.hpp"

using namespace glancelot;
using cstest::writeBytes;
using journal::OperationJournal;
using glancelot::sidecar::SidecarPass;
using glancelot::sidecar::PhotoMarks;

namespace {
constexpr int kWait = 60000;
constexpr char kLog[] = "GLANCELOT_PORTIONS_LOG", kHold[] = "GLANCELOT_PORTIONS_HOLD";
QByteArray contentOf(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); }
QByteArray sample(const char* name) { return contentOf(QStringLiteral(GLANCELOT_XMP_SAMPLES "/%1-handwritten.xmp").arg(QLatin1String(name))); }
QByteArray fourStars() { return sample("lightroom-attributes"); }
QByteArray rejection() { return sample("darktable-list"); }
QString numbered(int i) { return QStringLiteral("p%1").arg(i, 4, 10, QLatin1Char('0')); }

// ---- the helper process. It writes down each listing and each document that it reads. kHold has the numbers of the documents at which it
// waits, as in "3,4", until the test makes the file "<log>.go3", or "<log>.go" for all of them.
void noted(const char* what) {
    const QString path = qEnvironmentVariable(kLog);
    if (QFile log(path); log.open(QIODevice::WriteOnly | QIODevice::Append)) log.write(QByteArray(what) + '\n');
    static int reads = 0;
    if (QByteArray(what) != "read" || !qgetenv(kHold).split(',').contains(QByteArray::number(++reads))) return;
    const QDeadlineTimer most(4 * kWait);
    while (!QFile::exists(path + QStringLiteral(".go")) && !QFile::exists(path + QStringLiteral(".go%1").arg(reads)) && !most.hasExpired()) QThread::msleep(5); // sleep-ok: a process of its own, which has nothing to wait on
}

struct Rig {
    QTemporaryDir temp;
    std::shared_ptr<OperationJournal> journal;
    std::vector<std::filesystem::path> files;
    QString current, folder = temp.filePath("photos"), log = temp.filePath("helper-log");
    std::unique_ptr<SidecarService> service;
    std::unique_ptr<CullingController> culling;

    mutable int asked = 0;                          // whether a step is under way, which a reading asks before it starts

    explicit Rig(int photos, const QByteArray& hold = {}) {
        QDir().mkpath(folder);
        QDir().mkpath(temp.filePath("config"));
        qputenv("GLANCELOT_CONFIG_DIR", temp.filePath("config").toUtf8());
        qputenv(kLog, log.toUtf8());
        if (!hold.isEmpty()) qputenv(kHold, hold);
        MetadataKeyCache::instance().clear();
        journal = OperationJournal::open(temp.filePath("profile/journal"), nullptr);
        mutation_journal::install(mutation_journal::adapt(journal, temp.filePath("profile/journal")));
        const QByteArray bytes = jpeg(QSize(9, 9));
        for (int i = 0; i < photos; ++i) {
            put(numbered(i) + ".jpg", bytes);
            files.push_back(directory_scan::nativePath(photo(i)));
        }
        sidecar::Options options;
        options.program = QCoreApplication::applicationFilePath();
        options.deadlineMs = options.listMs = options.closeMs = 5 * kWait;
        options.settleMs = options.restMs = 0;
        options.listingMs = 0;                      // without a pass, each read of single photos lists the folder
        service = std::make_unique<SidecarService>(nullptr, options);
    }
    ~Rig() {
        go();
        setRatingOverlay({});
        culling.reset();
        service.reset();
        mutation_journal::install(nullptr);
        for (const char* name : {"GLANCELOT_CONFIG_DIR", kLog, kHold}) qunsetenv(name);
    }
    QString file(const QString& name) const { return folder + "/" + name; }
    QString photo(int i) const { return file(numbered(i) + ".jpg"); }
    QStringList photos(int from, int to) const {
        QStringList some;
        for (int i = from; i < to; ++i) some << photo(i);
        return some;
    }
    void put(const QString& name, const QByteArray& bytes) const { if (!writeBytes(file(name), bytes)) QTest::qFail(qPrintable("can't create " + name), __FILE__, __LINE__); }
    void go(const QString& number = {}) const { writeBytes(log + ".go" + number, "go"); }
    int count(const char* what) const { return int(contentOf(log).count(what)); }
    void startCulling(const QString& filter) {
        culling = std::make_unique<CullingController>(*service, CullingController::Viewer{
            [this] { return current; }, [this] { return current; }, [this] { ++asked; return true; }, [] {}, [this] { return folder; },
            [this]() -> const std::vector<std::filesystem::path>& { return files; }, [](const QString&) { return true; }, {}, {}, {}, {}, [] { return false; }});
        culling->installOverlay();
        current = photo(0);
        culling->follow();
        culling->setFilter(filter);
    }
    QStringList settled(const QStringList& paths) const { // as "Delete rejected photos" asks
        QSignalSpy answers(culling.get(), &CullingController::marksSettled);
        if (culling->settle(paths, "rejected", true) == 0 || !QTest::qWaitFor([&] { return answers.size() == 1; }, kWait)) return {"no answer"};
        QStringList left = answers[0][1].toMap().value("paths").toStringList();
        left.sort();
        return left;
    }
    bool filled() const { return QTest::qWaitFor([this] { return !culling->filling() && !culling->counting(); }, kWait); }
    QStringList shows() const {
        const auto pass = culling->pass();
        QStringList names;
        for (const auto& one : files) if (const QString path = directory_scan::displayPath(one); pass && pass->shows(path)) names << QFileInfo(path).completeBaseName();
        return names;
    }
};
}

class MarksPortionsTests : public QObject {
    Q_OBJECT
private slots:
    // As many photos as two portions have, and as four. One listing for the filter, and two for "Delete rejected photos", which asks the
    // drive again on purpose, before the question and when it is confirmed, also for a few photos. The reads of single photos that follow
    // have none of their own.
    void aFolderIsListedOnce_data() {
        QTest::addColumn<int>("photos"); QTest::addColumn<int>("every");
        QTest::newRow("700 photos") << 700 << 20;
        QTest::newRow("700 photos, 10 of them rejected") << 700 << 70;
        QTest::newRow("3,000 photos") << 3000 << 20;
    }
    void aFolderIsListedOnce() {
        QFETCH(int, photos); QFETCH(int, every);
        Rig rig(photos);
        QStringList rejected, names;
        for (int i = 10; i < photos; i += every) { rig.put(numbered(i) + ".xmp", rejection()); rejected << rig.photo(i); names << numbered(i); }
        rig.startCulling("rejected");
        QVERIFY(rig.filled());
        QCOMPARE(rig.shows(), names);
        QCOMPARE(rig.count("list"), 1);
        QCOMPARE(rig.count("read"), int(rejected.size()));

        QCOMPARE(rig.settled(rejected), rejected);
        QVERIFY(rig.count("read") > 2 * int(rejected.size())); // all of them for the command, and then one by one
        QCOMPARE(rig.count("list"), 2);
        QCOMPARE(rig.settled(rejected), rejected);
        QCOMPARE(rig.count("list"), 3);
    }
    // IMG.xmp rejects IMG.CR2, until there is an IMG.NEF as well: then nobody can tell whose it is. No watcher tells of that file, and the
    // names of the sidecars are as they were.
    void aSecondRawFileKeepsThePhotoWhereItIs() {
        Rig rig(20);
        const QString raw = rig.file("IMG.CR2");
        rig.put("IMG.CR2", tiffBlock({}));
        rig.put("IMG.xmp", rejection());
        rig.files.push_back(directory_scan::nativePath(raw));
        rig.startCulling("rejected");
        QVERIFY(rig.filled());
        QCOMPARE(rig.shows(), QStringList("IMG"));
        QCOMPARE(rig.settled({raw}), QStringList(raw));         // the question
        rig.put("IMG.NEF", tiffBlock({}));
        QCOMPARE(rig.settled({raw}), QStringList());            // and when it is confirmed
    }
    // The same for a worker thread: the check of kept marks.
    void aStrictReaderListsTheFolderItself() {
        Rig rig(20);
        rig.put("IMG.CR2", tiffBlock({}));
        rig.put("IMG.xmp", fourStars());
        const auto stars = [&](const SidecarService::Reader& read) { const auto marks = read({rig.file("IMG.CR2")}, {}); return marks.size() == 1 ? int(marks[0].rating().value_or(-1)) : -9; };
        const auto pass = rig.service->reader(std::make_shared<SidecarPass>());
        QCOMPARE(pass(rig.photos(0, 20), {}).size(), std::size_t(20));
        rig.put("IMG.NEF", tiffBlock({}));
        QCOMPARE(stars(rig.service->reader()), 4);              // a row of the grid goes by the listing of the pass
        QCOMPARE(rig.count("list"), 1);
        QCOMPARE(stars(rig.service->reader({}, true)), -1);
        QCOMPARE(rig.count("list"), 2);
    }
    // Also for a few photos of which none seems to have a sidecar: where capital letters count, only a listing knows of IMG.Xmp.
    void aStrictReaderKnowsEverySpelling_data() {
        QTest::addColumn<QString>("sidecar"); QTest::addColumn<int>("stars");
        QTest::newRow("none") << "" << -1;
        for (const char* name : {"IMG.Xmp", "IMG.jpg.Xmp"}) QTest::newRow(name) << name << 4;
    }
    void aStrictReaderKnowsEverySpelling() {
        QFETCH(QString, sidecar); QFETCH(int, stars);
        Rig rig(1);
        rig.put("IMG.jpg", jpeg(QSize(9, 9)));
        if (!sidecar.isEmpty()) rig.put(sidecar, fourStars());
        const auto marks = rig.service->reader({}, true)({rig.file("IMG.jpg")}, {});
        QCOMPARE(marks.size(), std::size_t(1));
        QVERIFY(marks[0].known);
        QCOMPARE(int(marks[0].rating().value_or(-1)), stars);
        QCOMPARE(rig.count("list"), 1);
    }
    // Between two portions. `listings`: of both helper processes, the one that writes and the one that reads.
    void whatChangesBetweenTwoPortionsIsSeen_data() {
        QTest::addColumn<QString>("what"); QTest::addColumn<int>("stars"); QTest::addColumn<int>("listings");
        QTest::newRow("nothing") << "" << -1 << 1;
        QTest::newRow("this app writes a new sidecar") << "write" << 3 << 3;
        QTest::newRow("somebody else does, and the pass hears of it") << "told" << 4 << 2;
        QTest::newRow("a sidecar goes, and nobody says so") << "gone" << -1 << 2;
        QTest::newRow("another folder is listed, with photos of the same names") << "elsewhere" << 4 << 3;
    }
    void whatChangesBetweenTwoPortionsIsSeen() {
        QFETCH(QString, what); QFETCH(int, stars); QFETCH(int, listings);
        Rig rig(40);
        if (what == "gone" || what == "elsewhere") rig.put("p0030.xmp", fourStars());
        const auto pass = std::make_shared<SidecarPass>();
        const auto read = rig.service->reader(pass);
        QCOMPARE(read(rig.photos(0, 20), {}).size(), std::size_t(20));
        if (what == "write") {
            QSignalSpy finished(rig.service.get(), &SidecarService::finished);
            xmp::Edit edit;
            edit.stars = 3;
            QVERIFY(rig.service->write({rig.photo(30)}, edit) != 0);
            QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, kWait);
        } else if (what == "told") {
            rig.put("p0030.xmp", fourStars());
            pass->changed();
        } else if (what == "gone") {
            QVERIFY(QFile::remove(rig.file("p0030.xmp")));
        } else if (what == "elsewhere") {
            QVERIFY(QDir().mkpath(rig.temp.filePath("other")));
            QStringList others;
            for (int i = 20; i < 40; ++i) { others << rig.temp.filePath("other/" + numbered(i) + ".jpg"); QVERIFY(writeBytes(others.back(), "x")); }
            QCOMPARE(rig.service->reader()(others, {}).size(), std::size_t(20));
        }
        const auto marks = read(rig.photos(20, 40), {});
        QCOMPARE(marks.size(), std::size_t(20));
        for (const PhotoMarks& one : marks) QVERIFY2(one.known, qPrintable(one.photo));
        QCOMPARE(int(marks[10].rating().value_or(-1)), stars);
        QCOMPARE(rig.count("list"), listings);
    }
    // Nobody watches another folder, so a listing of it gets old there, also while a pass goes on here.
    void aPassIsAboutItsOwnFolder() {
        Rig rig(20);
        rig.put("p0003.xmp", fourStars());
        QVERIFY(QDir().mkpath(rig.temp.filePath("other")));
        const QString other = rig.temp.filePath("other/a.jpg");
        QVERIFY(writeBytes(other, "x") && writeBytes(rig.temp.filePath("other/a.xmp"), fourStars()));
        const auto read = rig.service->reader(std::make_shared<SidecarPass>()), single = rig.service->reader();
        const auto stars = [&](const QString& photo) { const auto marks = single({photo}, {}); return marks.size() == 1 ? int(marks[0].rating().value_or(-1)) : -9; };
        QCOMPARE(read(rig.photos(0, 20), {}).size(), std::size_t(20));
        QCOMPARE(stars(rig.photo(3)), 4);
        QCOMPARE(rig.count("list"), 1);
        QCOMPARE(stars(other), 4);
        QCOMPARE(stars(other), 4);
        QCOMPARE(rig.count("list"), 3);
    }
    // The watcher tells of a file while the first portion is being read, and its photo is in the second one. The first look at it, by itself,
    // doesn't know every spelling; a listing does.
    void theWatcherIsHeardDuringThePass_data() {
        QTest::addColumn<QString>("file"); QTest::addColumn<bool>("there");
        QTest::newRow("a new file") << "p0600.xmp" << true;
        QTest::newRow("a new file, spelled in another way") << "p0600.Xmp" << true;
        QTest::newRow("a file that goes") << "p0600.xmp" << false;
    }
    void theWatcherIsHeardDuringThePass() {
        QFETCH(QString, file); QFETCH(bool, there);
        Rig rig(700, "1");
        rig.put("p0010.xmp", fourStars());
        if (!there) rig.put(file, fourStars());
        rig.startCulling("stars-3");
        QTRY_COMPARE_WITH_TIMEOUT(rig.count("read"), 1, kWait);   // the folder is listed, and the first portion waits
        QTRY_COMPARE_WITH_TIMEOUT(rig.culling->total(), 700, kWait);
        if (there) rig.put(file, fourStars()); else QVERIFY(QFile::remove(rig.file(file)));
        rig.culling->sidecarsChanged({rig.file(file)});
        rig.go();
        QVERIFY(rig.filled());
        QCOMPARE(rig.shows(), there ? QStringList({"p0010", "p0600"}) : QStringList("p0010"));
        QCOMPARE(rig.culling->unclear(), 0);
    }
    // It came after the folder was listed for the marks, and before the watcher looked at it for the first time. So it is in both of the
    // watcher's lists, and nobody tells of it by name.
    void whatCameBeforeTheWatcherIsFound() {
        Rig rig(700, "1");
        rig.put("p0010.xmp", fourStars());
        rig.startCulling("stars-3");
        QTRY_COMPARE_WITH_TIMEOUT(rig.count("read"), 1, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(rig.culling->total(), 700, kWait);
        rig.put("p0600.xmp", fourStars());
        rig.culling->watchBegan();
        rig.go();
        QVERIFY(rig.filled());
        QCOMPARE(rig.shows(), QStringList({"p0010", "p0600"}));
        QCOMPARE(rig.count("list"), 2);
    }
    // The folder changes in the middle of the third portion, and the watcher can't say how. What is read already counts, the photos after it
    // come next, and only then is the rest looked at again. Of that, only what has changed is opened.
    void aReadingGoesOnAfterAChange_data() {
        QTest::addColumn<bool>("more");
        QTest::newRow("the same photos") << false;
        QTest::newRow("one more") << true;
    }
    void aReadingGoesOnAfterAChange() {
        QFETCH(bool, more);
        Rig rig(3000, "3,5");
        for (const int i : {10, 20, 1500, 2000, 2900}) rig.put(numbered(i) + ".xmp", fourStars());
        rig.startCulling("stars-3");
        QTRY_COMPARE_WITH_TIMEOUT(rig.count("read"), 3, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(rig.shows(), QStringList({"p0010", "p0020"}), kWait);

        rig.put("p0020.xmp", rejection());                      // read already
        rig.put("p0700.xmp", fourStars());                      // the same, and it had none
        rig.put("p2950.xmp", fourStars());                      // still to come
        if (more) {
            rig.put("p3000.jpg", jpeg(QSize(9, 9)));
            rig.put("p3000.xmp", fourStars());
            rig.files.push_back(directory_scan::nativePath(rig.photo(3000)));
        }
        const int asked = rig.asked;
        rig.culling->folderChanged();
        QTRY_VERIFY_WITH_TIMEOUT(rig.asked > asked, kWait);
        rig.go("3");
        QTRY_COMPARE_WITH_TIMEOUT(rig.count("read"), 5, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(rig.shows(), QStringList({"p0010", "p0020", "p1500", "p2000"}), kWait);
        QVERIFY(rig.culling->pass()->isOpen(rig.photo(2900)));  // so this is the one that it reads now
        rig.go("5");
        QStringList names{"p0010", "p0700", "p1500", "p2000", "p2900", "p2950"};
        if (more) names << "p3000";
        QTRY_COMPARE_WITH_TIMEOUT(rig.shows(), names, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->progressKnown() && !rig.culling->counting(), kWait);
        // Five until now, then p2950, and p0020 and p0700 in the second look. p0010 and p1500 are as they were, so they aren't opened. p0700 is
        // opened once more before that: its header is read then, which also gets the grid the rating that it shows, and nobody knew of its
        // .xmp file. Only the second look can tell, and the headers don't wait for that (aChangeDoesntHoldUpTheFilter).
        QCOMPARE(rig.count("read"), more ? 10 : 9);
        QCOMPARE(rig.count("list"), 2);
    }
    // Every photo is known once before any is looked at again, its header as well. Or a folder in which something changes all the time, as
    // while photos are copied into it, would never be filtered to its end.
    void aChangeDoesntHoldUpTheFilter_data() {
        QTest::addColumn<bool>("headers");
        QTest::newRow("while the sidecars are read") << false;
        QTest::newRow("while the headers are read") << true;
    }
    void aChangeDoesntHoldUpTheFilter() {
        QFETCH(bool, headers);
        Rig rig(3000, headers ? "3" : "2,3");
        for (const int i : {10, 1500}) rig.put(numbered(i) + ".xmp", fourStars());
        rig.startCulling("stars-3");
        if (headers) QTRY_VERIFY_WITH_TIMEOUT(rig.culling->progressKnown(), kWait);
        else QTRY_COMPARE_WITH_TIMEOUT(rig.count("read"), 2, kWait);
        rig.put("p0010.xmp", rejection());
        rig.culling->folderChanged();
        rig.culling->setFilter("stars-4");                      // doesn't wait for more changes
        rig.go("2");
        QTRY_COMPARE_WITH_TIMEOUT(rig.count("read"), 3, kWait); // it looks at the first one again, and waits
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->filling(), kWait);
        QCOMPARE(rig.shows(), QStringList({"p0010", "p1500"}));
        rig.go("3");
        QTRY_COMPARE_WITH_TIMEOUT(rig.shows(), QStringList("p1500"), kWait);
    }
    // "Delete rejected photos" doesn't wait until the reading has come round to them again. It reads the marks itself.
    void aMarkThatChangedJustBeforeTheReportDecides() {
        Rig rig(700, "21");
        QStringList rejected;
        for (int i = 5; i < 200; i += 10) rejected << rig.photo(i);
        for (int i = 300; i < 350; i += 10) rejected << rig.photo(i);
        for (const QString& photo : std::as_const(rejected)) rig.put(QFileInfo(photo).completeBaseName() + ".xmp", rejection());
        rig.startCulling("rejected");
        QTRY_COMPARE_WITH_TIMEOUT(rig.count("read"), 21, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(rig.shows().size(), 20, kWait);
        rig.put("p0005.xmp", fourStars());
        rig.culling->folderChanged();
        rig.go();
        QCOMPARE(rig.settled(rejected), rejected.mid(1));
        QVERIFY(rig.filled());
        QTRY_COMPARE_WITH_TIMEOUT(rig.shows().size(), 24, kWait);
    }
    // The person goes to another folder in the middle of a portion. The rest of it isn't read, and the next photo is.
    void aPortionThatNobodyWaitsForEnds() {
        Rig rig(40, "1");
        for (int i = 0; i < 40; ++i) rig.put(numbered(i) + ".xmp", fourStars());
        std::stop_source left;
        std::vector<PhotoMarks> marks(1);
        const auto read = rig.service->reader(std::make_shared<SidecarPass>());
        const std::unique_ptr<QThread> thread(QThread::create([&] { marks = read(rig.photos(0, 40), left.get_token()); }));
        thread->start();
        const bool began = QTest::qWaitFor([&] { return rig.count("read") == 1; }, kWait);
        left.request_stop();
        const bool ended = thread->wait(QDeadlineTimer(kWait));
        rig.go();
        if (!ended) thread->wait();
        QVERIFY(began && ended);
        QVERIFY(marks.empty());
        const auto one = rig.service->reader()({rig.photo(39)}, {});
        QVERIFY(one.size() == 1 && one[0].known);
        QCOMPARE(int(one[0].rating().value_or(-1)), 4);
        QCOMPARE(rig.count("read"), 2);
    }
    // In a pass the listing says what is an ordinary file, and nobody asks the drive about each photo. Before a write it is asked.
    void onlyAPassGoesByTheListing() {
        Rig rig(3);
        rig.put("p0001.xmp", fourStars());
        sidecar_server::Listing listing;
        const auto ask = [&](bool again, bool pass, bool halves) {
            const QJsonArray photos{"p0000.jpg", "p0001.jpg", "p0002.jpg"};
            return sidecar_server::resolveAll({{"folder", rig.folder}, {"photos", photos}, {"again", again}, {"pass", pass}, {"halves", halves}}, listing).value("photos").toArray();
        };
        const QJsonArray first = ask(false, true, false);
        QCOMPARE(first.size(), 3);
        QVERIFY(first[0].toObject().value("none").toBool());
        QCOMPARE(first[1].toObject().value("existing").toArray(), QJsonArray{"p0001.xmp"});
        QVERIFY(QFile::remove(rig.photo(0)));
        QVERIFY(ask(true, true, false)[0].toObject().value("none").toBool());      // so nobody looked
        QVERIFY(ask(true, false, false)[0].toObject().value("missing").toBool());
        QVERIFY(ask(true, true, true)[0].toObject().value("missing").toBool());    // a write never goes by it
#ifndef Q_OS_WIN
        // A link says nothing about what it leads to, so that is looked at also in a pass.
        QVERIFY(QFile::link(rig.photo(1), rig.photo(0)));
        QVERIFY(QFile::remove(rig.photo(2)) && QFile::link(rig.file("nowhere"), rig.photo(2)));
        const QJsonArray links = ask(false, true, false);
        QVERIFY(links[0].toObject().value("none").toBool());
        QVERIFY(links[2].toObject().value("missing").toBool());
#endif
    }
};

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (argc == 2 && QByteArray(argv[1]) == sidecar_server::protocol::kArgument) {
        sidecar_server::noteForTesting = noted;
        return sidecar_server::run();
    }
    MarksPortionsTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "marks_portions_tests.moc"
