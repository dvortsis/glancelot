// MARKS-AT-FORCED-EXIT: marks that wait longer than a moment are written down while the app goes on. The culling controller with the real
// sidecar service, journal and decoder, and a second copy of this program that ends at a chosen moment, without closing anything.
// Everything happens in folders of a QTemporaryDir.
#include <QtTest>
#include <QGuiApplication>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSemaphore>
#include <QTemporaryDir>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include "operation_journal_internal.hpp"   // first: it sets NOMINMAX before windows.h
#include "../src/core/read_target.hpp"
#include "../src/core/same_file.hpp"
#include "copy_safety_test_support.hpp"
#include "culling_controller.hpp"
#include "directory_scan.hpp"
#include "kept_marks.hpp"
#include "meta_roles_test_support.hpp"
#include "mutation_journal.hpp"
#include "sidecar_service.hpp"
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <unistd.h>
#endif

using namespace glancelot;
using cstest::writeBytes;
using journal::OperationJournal;
using journal::detail::Point;
using kept_marks::Mark;
using kept_marks::Verdict;

namespace {
constexpr int kWait = 30000;
constexpr int kEnded = 7;                       // what the second copy answers when it ended where it should
constexpr int kAll = 1000000;                   // writes that a drive may do

QByteArray contentOf(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); }
QByteArray photoBytes() { return jpeg(QSize(9, 9), exifSegment(Exif{})); }
SeenFile seenNow(const QString& path) {
    std::error_code error;
    const auto target = detail::readTarget(directory_scan::nativePath(path), error);
    return target ? detail::seenOf(*target) : SeenFile{};
}
QByteArray sidecarOf(int stars) {
    return "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><rdf:Description rdf:about=\"\" "
           "xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\" xmp:Rating=\"" + QByteArray::number(stars) + "\"/></rdf:RDF></x:xmpmeta>\n";
}
QStringList wordsOf(const std::vector<Mark>& marks) {
    QStringList all;
    for (const Mark& one : marks) all << QFileInfo(one.photo).fileName() + (one.edit.stars ? QString(" stars %1").arg(*one.edit.stars) : QString())
            + (one.edit.flag ? QString(" flag %1").arg(int(*one.edit.flag)) : QString()) + (one.edit.label ? " " + *one.edit.label : QString());
    return all;
}
// The program stops here. Nothing is closed, written or told to anybody.
[[noreturn]] void endHere(int code) {
#ifdef Q_OS_WIN
    TerminateProcess(GetCurrentProcess(), UINT(code));
#endif
    ::_exit(code);
}

// Photos in one folder, a journal and a settings folder beside it, and a drive that does as many writes as it may. start() and quit() are one
// run of the app.
struct Rig {
    std::atomic_bool held{false};               // each write of a sidecar waits for its turn, for `turnMs` at most
    std::atomic_int turnMs{4 * kWait}, began{0};
    QSemaphore turns{0};
    std::function<void()> atWrite;              // on the writing thread, when one begins. Set it while the drive is held
    std::atomic_bool fileHeld{false};           // the same for the file with the marks
    std::atomic_int fileMs{4 * kWait};          // for as long at most
    QSemaphore fileTurns{0};
    std::function<void()> atName;               // on the thread that saves that file
    std::atomic_int saves{0};                   // of that file
    int closeMs{60000};                         // what the writes get when it closes; set before start()
    std::function<void()> beforeRead;           // on the service's reading thread; set before start()
    std::function<void()> beforeLook;           // in start(), before the kept marks are read
    int listingMs{sidecar::Options{}.listingMs}; // how long a listing serves reads of a few photos; set before start()
    const QString root, journalName;
    QStringList photos, offers;                 // every offer that the person could see
    QString shown;
    std::vector<std::filesystem::path> none;
    std::unique_ptr<SidecarService> service;
    std::unique_ptr<CullingController> culling;

    explicit Rig(const QString& folder, const QString& name = QStringLiteral("journal")) : root(folder), journalName(name) {
        QDir().mkpath(file({})); QDir().mkpath(config());
        qputenv("GLANCELOT_CONFIG_DIR", config().toUtf8());
        kept_marks::beforeSaveForTesting = [this] { ++saves; if (fileHeld) fileTurns.tryAcquire(1, fileMs); };
        kept_marks::beforeNameForTesting = [this] { if (atName) atName(); };
        journal::detail::setHookForTesting([this](Point point, const QString&) {
            if (point != Point::IntentsDurable) return false;
            if (atWrite) atWrite();
            ++began;                            // after that, so that whoever waits for it finds what atWrite has noted
            if (held) turns.tryAcquire(1, turnMs);
            return false;
        });
    }
    ~Rig() {
        letAllGo();
        culling.reset(); service.reset();
        install(false);
        journal::detail::setHookForTesting({});
        kept_marks::beforeSaveForTesting = {};
        kept_marks::beforeNameForTesting = {};
        qunsetenv("GLANCELOT_CONFIG_DIR");
    }
    void letAllGo() { held = false; fileHeld = false; turns.release(kAll); fileTurns.release(kAll); }
    QString config() const { return root + "/config"; }
    QString file(const QString& name) const { return root + "/photos/" + name; }
    bool make(int count) {
        photos.clear();
        for (int i = 0; i < count; ++i) {
            photos << file(QString("p%1.jpg").arg(i, 2, 10, QLatin1Char('0')));
            if (!QFileInfo::exists(photos.last()) && !writeBytes(photos.last(), photoBytes())) return false;
        }
        return true;
    }
    void install(bool works) {
        mutation_journal::install(nullptr);
        if (works) mutation_journal::install(mutation_journal::adapt(OperationJournal::open(root + "/" + journalName, nullptr), root + "/" + journalName));
    }
    // False if it didn't read what earlier runs have kept.
    bool start(bool journal = true) {
        culling.reset(); service.reset();
        install(journal);
        shown.clear(); offers.clear();
        sidecar::Options options{QStringLiteral(GLANCELOT_DECODER_PATH), 60000, 60000, 0, 30000, closeMs};
        options.beforeReadForTesting = beforeRead;
        options.listingMs = listingMs;
        service = std::make_unique<SidecarService>(nullptr, options);
        culling = std::make_unique<CullingController>(*service, CullingController::Viewer{
            [this] { return shown; }, [this] { return shown; }, [] { return true; }, [] {}, [this] { return root + "/photos"; },
            [this]() -> const std::vector<std::filesystem::path>& { return none; }, [](const QString&) { return true; }});
        culling->setPaceForTesting({2, 2, 2});
        culling->setSeen([] { return SeenFiles(seenNow); });
        QObject::connect(culling.get(), &CullingController::keptChanged, culling.get(), [this] {
            if (culling->keptOffered() && (offers.isEmpty() || offers.last() != culling->keptText())) offers << culling->keptText();
        });
        if (beforeLook) beforeLook();
        QSignalSpy read(culling.get(), &CullingController::keptChanged);
        culling->keepIn(config());
        return read.wait(kWait);
    }
    bool quit() {
        letAllGo();
        const bool done = QMetaObject::invokeMethod(QCoreApplication::instance(), "aboutToQuit", Qt::DirectConnection);
        culling.reset(); service.reset();
        return done;
    }
    bool look(const QString& photo) { // it comes onto the canvas, and its sidecars have been read
        shown = photo;
        culling->follow();
        return QTest::qWaitFor([&] { const auto marks = culling->marksOf(photo); return marks.value("noneInSidecars").toBool() || !marks.value("onlyInside").toBool(); }, kWait);
    }
    bool isQuiet() const { return !culling->saving() && culling->unsaved() == 0; }
    QStringList files() const { return QDir(config()).entryList({"marks-to-save-*.json"}, QDir::Files, QDir::Name); }
    std::vector<Mark> kept() const { // what the next start would find
        std::vector<Mark> all;
        for (const QString& name : files()) if (const auto found = kept_marks::decode(contentOf(config() + "/" + name))) all.insert(all.end(), found->marks.begin(), found->marks.end());
        return all;
    }
    QString says(const QString& photo) const { // all of its marks, as "4 none red"
        const auto all = service->reader()({photo}, {});
        if (all.size() != 1 || !all.front().known) return "unknown";
        const xmp::Marks& marks = all.front().marks;
        const QString flags[] = {"none", "pick", "reject"};
        return QString("%1 %2 %3").arg(std::max(marks.stars, marks.starsBeforeReject)).arg(flags[int(marks.flag)], marks.labelText.isEmpty() ? QString("-") : marks.labelText.toLower());
    }
};

// ---- the second copy of the app
// It marks the photos in this folder and ends at the moment that `where` names.
int secondCopy(const QString& root, const QString& where) {
    Rig rig(root, QStringLiteral("journal-of-the-other"));
    const bool naming = where.endsWith("file");
    if (!rig.make(naming ? 2 : 6) || !rig.start()) return 1;
    rig.held = true;
    const auto has = [&rig](std::size_t count) { return QTest::qWaitFor([&] { return rig.kept().size() == count; }, kWait); };
    if (naming) {
        const int last = where == "first file" ? 1 : 2; // it ends while it writes this one
        int files = 0;
        rig.atName = [&files, last] { if (++files == last) endHere(kEnded); };
        rig.culling->mark("rate-3", {rig.photos[0]});
        if (last == 2 && !has(1)) return 2;
        rig.culling->mark("rate-5", {rig.photos[1]});
        (void)QTest::qWaitFor([] { return false; }, kWait);
        return 3;
    }
    const QStringList marked = where == "all saved" ? rig.photos.mid(0, 2) : rig.photos;
    rig.culling->mark("rate-4", marked);
    if (where == "nothing saved" || where == "from outside") rig.culling->mark("label-red", {rig.photos[5]});
    if (!has(where == "all saved" ? 2 : where == "two saved" ? 6 : 7)) return 2;
    if (where == "nothing saved") endHere(kEnded);
    if (where == "from outside") { (void)QTest::qWaitFor([] { return false; }, 4 * kWait); return 3; }
    rig.fileHeld = true;                        // it ends before the file is brought up to date
    QObject::connect(rig.service.get(), &SidecarService::finished, rig.service.get(), [] { endHere(kEnded); });
    rig.turns.release(1);                       // one portion: two photos
    (void)QTest::qWaitFor([] { return false; }, kWait);
    return 3;
}
}

class MarksWaitingTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> temp;
    std::unique_ptr<QProcess> copy;
    void begin(const QString& where) {
        copy = std::make_unique<QProcess>();
        copy->setProcessChannelMode(QProcess::ForwardedChannels);
        copy->start(QCoreApplication::applicationFilePath(), {"--second-copy", temp->path(), where});
        QVERIFY2(copy->waitForStarted(kWait), qPrintable(copy->errorString()));
    }
    void runToItsEnd(const QString& where) {
        begin(where); if (QTest::currentTestFailed()) return;
        QVERIFY(copy->state() == QProcess::NotRunning || copy->waitForFinished(4 * kWait));
        QCOMPARE(copy->exitCode(), kEnded);
    }
private slots:
    void init() { temp = std::make_unique<QTemporaryDir>(); QVERIFY(temp->isValid()); }
    void cleanup() {
        if (copy && copy->state() != QProcess::NotRunning) { copy->kill(); copy->waitForFinished(kWait); } // this one, and no other
        copy.reset(); temp.reset();
    }

    // ---- how often the file is written
    // One key after the other for longer than a mark may wait. Something is being saved all the time, but nothing waits for so long.
    void aQuickDriveNeedsNoFile() {
        Rig rig(temp->path());
        QVERIFY(rig.make(12) && rig.start());
        qint64 longest = 0;
        for (int round = 0; round < 5; ++round) {       // a slow machine gets another chance
            longest = 0;
            rig.saves = 0;
            std::deque<qint64> open;
            QElapsedTimer time;
            time.start();
            for (int i = 0; i < 100 || time.elapsed() < 3000; ++i) {
                QCOMPARE(rig.culling->mark(QString("rate-%1").arg(1 + (i / 12) % 5), {rig.photos[i % 12]}), 1);
                open.push_back(time.elapsed());
                QTRY_VERIFY_WITH_TIMEOUT(rig.culling->unsaved() < 3, kWait);
                while (open.size() >= 3) { longest = std::max(longest, time.elapsed() - open.front()); open.pop_front(); }
            }
            QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet(), kWait);
            longest = std::max(longest, time.elapsed() - open.front());
            if (longest < 900) break;
        }
        QVERIFY2(longest < 900, qPrintable(QString("a mark waited for %1 ms, so this machine can't tell").arg(longest)));
        QCOMPARE(rig.saves.load(), 0); QCOMPARE(rig.files(), QStringList());
    }
    // A hundred keys in two seconds, and a drive that needs a tenth of a second for each.
    void aSlowDriveNeedsAFew() {
        Rig rig(temp->path());
        QVERIFY(rig.make(100) && rig.start());
        rig.turnMs = 100;
        rig.held = true;
        for (const QString& photo : std::as_const(rig.photos)) {
            QCOMPARE(rig.culling->mark("rate-4", {photo}), 1);
            QTest::qWait(20); // sleep-ok: the time between two keys
        }
        QTRY_VERIFY_WITH_TIMEOUT(rig.kept().size() > 10, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet() && rig.files().isEmpty(), 4 * kWait);
        qInfo("100 marks on a slow drive: the file was written or removed %d times", rig.saves.load());
        QVERIFY2(rig.saves >= 2 && rig.saves <= 25, qPrintable(QString::number(rig.saves.load())));
        for (const QString& photo : std::as_const(rig.photos)) QCOMPARE(rig.says(photo), QString("4 none -"));
    }
    // The photo stays the same, and the drive sleeps.
    void aHeldKeyNeedsAFew() {
        Rig rig(temp->path());
        QVERIFY(rig.make(1) && rig.start());
        rig.held = true;
        QElapsedTimer time;
        time.start();
        for (int i = 0; time.elapsed() < 5000; ++i) {
            QCOMPARE(rig.culling->mark(QString("rate-%1").arg(1 + i % 5), rig.photos), 1);
            QTest::qWait(30); // sleep-ok: a key that is held
        }
        QCOMPARE(rig.culling->mark("rate-2", rig.photos), 1);
        const int saves = rig.saves;
        QVERIFY2(saves >= 2 && saves <= 8, qPrintable(QString::number(saves)));
        const auto last = [&rig] { const QStringList all = wordsOf(rig.kept()); return all.isEmpty() ? QString() : all.last(); };
        QTRY_COMPARE_WITH_TIMEOUT(last(), QString("p00.jpg stars 2"), kWait);
        rig.letAllGo();
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet() && rig.files().isEmpty(), kWait);
        QCOMPARE(rig.says(rig.photos[0]), QString("2 none -"));
    }
    // What is saved goes from the file while the others still wait.
    void whatIsSavedLeavesTheFile() {
        Rig rig(temp->path());
        QVERIFY(rig.make(6) && rig.start());
        rig.held = true;
        QCOMPARE(rig.culling->mark("rate-4", rig.photos), 1);
        QTRY_COMPARE_WITH_TIMEOUT(rig.kept().size(), std::size_t(6), kWait);
        rig.turns.release(1);
        QTRY_COMPARE_WITH_TIMEOUT(wordsOf(rig.kept()), QStringList({"p02.jpg stars 4", "p03.jpg stars 4", "p04.jpg stars 4", "p05.jpg stars 4"}), kWait);
        QCOMPARE(rig.culling->unsaved(), 4);
        rig.letAllGo();
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet() && rig.files().isEmpty(), kWait);
    }
    // The file is there, and what is saved has some seconds to leave it. A new mark doesn't wait for that.
    void aNewMarkIsWrittenDownInTime() {
        Rig rig(temp->path());
        QVERIFY(rig.make(9) && rig.start());
        rig.held = true;
        QSignalSpy finished(rig.service.get(), &SidecarService::finished);
        QCOMPARE(rig.culling->mark("rate-4", rig.photos.mid(0, 6)), 1);
        QTRY_COMPARE_WITH_TIMEOUT(rig.kept().size(), std::size_t(6), kWait);
        qint64 best = kWait;
        for (int round = 0; round < 3 && best >= 2200; ++round) { // a slow machine gets another chance
            rig.turns.release(1);
            QTRY_COMPARE_WITH_TIMEOUT(finished.size(), round + 1, kWait);
            QTest::qWait(1500); // sleep-ok: by then the next save is set for what is saved, and that has seconds left
            const QString photo = rig.photos[6 + round], words = QFileInfo(photo).fileName() + " stars 3";
            QElapsedTimer time;
            time.start();
            QCOMPARE(rig.culling->mark("rate-3", {photo}), 1);
            QTRY_VERIFY_WITH_TIMEOUT(wordsOf(rig.kept()).contains(words), kWait);
            best = std::min(best, time.elapsed());
        }
        QVERIFY2(best < 2200, qPrintable(QString("%1 ms").arg(best)));
    }
    // A save with many marks takes long. Most of them are saved then, and the next save will be a short one: a new mark doesn't wait for long.
    void aLargeSaveDoesntHoldTheNextMarkUp() {
        qint64 best = kWait;
        for (int round = 0; round < 3 && best >= 3500; ++round) {        // a slow machine gets another chance
            Rig rig(temp->filePath(QString::number(round)));
            QVERIFY(rig.make(41) && rig.start());
            rig.held = true;
            rig.fileMs = 1000;
            rig.fileHeld = true;
            QSignalSpy finished(rig.service.get(), &SidecarService::finished);
            QCOMPARE(rig.culling->mark("rate-4", rig.photos.mid(0, 40)), 1);
            QTRY_COMPARE_WITH_TIMEOUT(rig.kept().size(), std::size_t(40), kWait);
            QTRY_VERIFY_WITH_TIMEOUT(rig.culling->unsavedKept(), kWait); // and the controller knows it
            rig.fileHeld = false;
            rig.turns.release(19);                                       // two photos each
            QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 19, kWait);
            QElapsedTimer time;
            time.start();
            QCOMPARE(rig.culling->mark("rate-3", {rig.photos[40]}), 1);
            QTRY_VERIFY_WITH_TIMEOUT(wordsOf(rig.kept()).contains("p40.jpg stars 3"), kWait);
            best = std::min(best, time.elapsed());
        }
        QVERIFY2(best < 3500, qPrintable(QString("%1 ms").arg(best)));
    }

    // ---- the last mark of a photo
    // The photo had 3 stars. 5 wait for a sleeping drive and are in the file. Then they are saved, and the person gives 3 again: what the
    // sidecar says then looks as if the 5 had never got there. So the file knows of the 3 before the sidecar does.
    void theFileHasTheLastMark_data() {
        QTest::addColumn<QString>("first"); QTest::addColumn<QString>("then"); QTest::addColumn<int>("fileMs"); QTest::addColumn<bool>("once");
        QTest::newRow("the same photo") << "IMG.jpg" << "IMG.jpg" << 0 << false;
        QTest::newRow("its RAW file, which has the same sidecar") << "IMG.jpg" << "IMG.CR2" << 0 << false;
        QTest::newRow("a file that takes long, as with very many marks") << "IMG.jpg" << "IMG.jpg" << 3000 << false;
        QTest::newRow("a file that took very long once") << "IMG.jpg" << "IMG.jpg" << 12500 << true; // longer than any sidecar waits for it
    }
    void theFileHasTheLastMark() {
        QFETCH(QString, first); QFETCH(QString, then); QFETCH(int, fileMs); QFETCH(bool, once);
        std::mutex mutex;                                                // these outlive the writes
        QByteArray atWrite;
        Rig rig(temp->path());
        const QString one = rig.file(first), again = rig.file(then);
        QVERIFY(rig.make(1) && writeBytes(rig.file("IMG.jpg"), photoBytes()) && writeBytes(rig.file("IMG.CR2"), tiffBlock({})) && writeBytes(rig.file("IMG.xmp"), sidecarOf(3)));
        QVERIFY(rig.start() && rig.look(one));
        rig.atWrite = [&] { const std::lock_guard lock(mutex); atWrite = contentOf(rig.config() + "/marks-to-save-1.json"); };
        rig.held = true;
        rig.fileMs = fileMs;
        rig.fileHeld = fileMs > 0;
        QSignalSpy finished(rig.service.get(), &SidecarService::finished);
        QCOMPARE(rig.culling->mark("rate-5", {one}), 1);
        QCOMPARE(rig.culling->mark("rate-4", rig.photos), 1);            // another photo is next, so the file stays
        QTRY_COMPARE_WITH_TIMEOUT(rig.kept().size(), std::size_t(2), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->unsavedKept(), kWait);     // and the controller knows it
        if (once) rig.fileHeld = false;
        rig.turns.release(1);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, kWait);
        QCOMPARE(rig.says(one), QString("5 none -"));
        QCOMPARE(rig.culling->mark("rate-3", {again}), 1);
        rig.turns.release(1);
        QTRY_COMPARE_WITH_TIMEOUT(rig.began.load(), 3, kWait);
        QByteArray file;
        { const std::lock_guard lock(mutex); file = atWrite; }
        const auto known = kept_marks::decode(file);
        QVERIFY(known && !known->marks.empty());
        QCOMPARE(wordsOf(known->marks).last(), then + " stars 3");
        QVERIFY(rig.quit());
        // As if it had ended right after that write.
        QVERIFY(writeBytes(rig.config() + "/marks-to-save-1.json", file));
        QVERIFY(rig.start());
        QTRY_COMPARE_WITH_TIMEOUT(rig.files(), QStringList(), kWait);
        QCOMPARE(rig.offers, QStringList()); QCOMPARE(rig.says(one), QString("3 none -"));
    }
    // Keys come faster than the file can be saved. Each mark waits for the save that has it and not for the last one, so the sidecars go on.
    void eachMarkWaitsForItsOwnSave_data() {
        QTest::addColumn<int>("count"); QTest::addColumn<int>("fileMs"); QTest::addColumn<int>("keysMs");
        QTest::newRow("one photo after the other") << 10 << 800 << 6000;
        QTest::newRow("the same photo") << 1 << 800 << 6000;
        QTest::newRow("the same photo, and a file that takes long") << 1 << 3000 << 9000;
    }
    void eachMarkWaitsForItsOwnSave() {
        QFETCH(int, count); QFETCH(int, fileMs); QFETCH(int, keysMs);
        std::mutex mutex;                                                // these outlive the writes
        std::vector<QStringList> files;                                  // what the file had at each write
        QStringList written;
        std::vector<int> saves;                                          // of the file, when a write had ended
        Rig rig(temp->path());
        QVERIFY(rig.make(count) && rig.start());
        rig.atWrite = [&] {
            const auto file = kept_marks::decode(contentOf(rig.config() + "/marks-to-save-1.json"));
            const std::lock_guard lock(mutex);
            files.push_back(file ? wordsOf(file->marks) : QStringList());
        };
        rig.fileMs = fileMs;
        rig.fileHeld = true;
        rig.held = true;
        QObject::connect(rig.service.get(), &SidecarService::finished, rig.service.get(), [&](const sidecar::WriteResult& result) {
            saves.push_back(rig.saves);
            for (const auto& one : result.photos) written << QFileInfo(one.photo).fileName() + QString(" stars %1").arg(one.marks ? one.marks->stars : -1);
        });
        for (const QString& photo : std::as_const(rig.photos)) QCOMPARE(rig.culling->mark("rate-1", {photo}), 1);
        QTRY_COMPARE_WITH_TIMEOUT(rig.kept().size(), std::size_t(count), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->unsavedKept(), kWait);     // and the controller knows it
        QCOMPARE(rig.saves.load(), 1);
        rig.held = false;
        rig.turns.release(kAll);
        QElapsedTimer time;
        time.start();
        for (int i = 0; time.elapsed() < keysMs; ++i) {                  // with ten photos, no photo gets the same stars twice
            QCOMPARE(rig.culling->mark(QString("rate-%1").arg(2 + (i / count) % 4), {rig.photos[i % count]}), 1);
            QTest::qWait(150); // sleep-ok: the time between two keys
        }
        const std::vector<int> during = saves;
        QVERIFY2(during.size() > std::size_t(count), "nothing went on while keys came");
        if (count == 1) for (std::size_t i = 1; i < during.size(); ++i)  // the first save was there before
            QVERIFY2(during[i] > int(i), qPrintable(QString("write %1 after %2 saves").arg(i).arg(during[i])));
        rig.letAllGo();
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet() && rig.files().isEmpty(), kWait);
        if (count == 1) return;
        const std::lock_guard lock(mutex);
        QCOMPARE(written.size(), qsizetype(files.size()));
        for (std::size_t i = std::size_t(count); i < during.size(); ++i)
            QVERIFY2(files[i].contains(written[qsizetype(i)]), qPrintable(written[qsizetype(i)] + " isn't in " + files[i].join(", ")));
    }
    // The same for a mark that an earlier run has kept, while the offer stands.
    void theFileKnowsThatAnEarlierMarkEnded_data() {
        QTest::addColumn<QString>("then"); QTest::addColumn<QStringList>("file");
        QTest::newRow("the same photo") << "IMG.jpg" << QStringList({"IMG.jpg stars 4"});
        QTest::newRow("its RAW file, which has the same sidecar") << "IMG.CR2" << QStringList({"IMG.jpg stars 5", "IMG.CR2 stars 4"});
    }
    void theFileKnowsThatAnEarlierMarkEnded() {
        QFETCH(QString, then); QFETCH(QStringList, file);
        std::mutex mutex;                                                // these outlive the writes
        QByteArray atWrite;
        Rig rig(temp->path());
        const QString photo = rig.file("IMG.jpg");
        QVERIFY(writeBytes(photo, photoBytes()) && writeBytes(rig.file("IMG.CR2"), tiffBlock({})) && writeBytes(rig.file("IMG.xmp"), sidecarOf(3)) && rig.start(false) && rig.look(photo));
        QCOMPARE(rig.culling->mark("rate-5", {photo}), 1);               // without a journal it isn't saved
        QVERIFY(rig.quit());
        QCOMPARE(wordsOf(rig.kept()), QStringList({"IMG.jpg stars 5"}));
        QVERIFY(rig.start());
        QCOMPARE(rig.offers.size(), 1);
        rig.atWrite = [&] { const std::lock_guard lock(mutex); atWrite = contentOf(rig.config() + "/marks-to-save-1.json"); };
        QCOMPARE(rig.culling->mark("rate-4", {rig.file(then)}), 1);      // not the 3 that the sidecar has: nothing would be written
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet() && (then != "IMG.jpg" || rig.files().isEmpty()), kWait);
        const std::lock_guard lock(mutex);
        const auto known = kept_marks::decode(atWrite);
        QVERIFY(known);
        QCOMPARE(wordsOf(known->marks), file);
    }
    // The drive with that file hangs. The marks are saved all the same.
    void aFileThatHangsHoldsNothingUp() {
        Rig rig(temp->path());
        QVERIFY(rig.make(2) && rig.start());
        rig.held = true;
        QCOMPARE(rig.culling->mark("rate-5", rig.photos), 1);
        QTRY_COMPARE_WITH_TIMEOUT(rig.kept().size(), std::size_t(2), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->unsavedKept(), kWait);     // and the controller knows it
        rig.fileHeld = true;
        QCOMPARE(rig.culling->mark("rate-3", {rig.photos[0]}), 1);
        rig.held = false;
        rig.turns.release(kAll);
        QTRY_COMPARE_WITH_TIMEOUT(rig.says(rig.photos[0]), QString("3 none -"), kWait);
        QCOMPARE(rig.saves.load(), 2);                                   // and the second save of the file still hangs
        QCOMPARE(rig.culling->mark("rate-1", {rig.photos[0]}), 1);
        QTRY_COMPARE_WITH_TIMEOUT(rig.says(rig.photos[0]), QString("1 none -"), kWait);
        QCOMPARE(rig.saves.load(), 2);                                   // nothing piles up behind it
        rig.letAllGo();
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet() && rig.files().isEmpty(), kWait);
    }

    // ---- what the next start finds
    void whatWaitedIsOffered_data() {
        QTest::addColumn<QString>("where");
        QTest::newRow("it ends by itself") << "nothing saved"; QTest::newRow("it is ended from outside") << "from outside";
    }
    void whatWaitedIsOffered() {
        QFETCH(QString, where);
        const bool outside = where == "from outside";
        if (outside) begin(where); else runToItsEnd(where);
        if (QTest::currentTestFailed()) return;
        Rig rig(temp->path());
        QTRY_COMPARE_WITH_TIMEOUT(rig.kept().size(), std::size_t(7), 2 * kWait);
        QVERIFY(rig.make(6));
        if (outside) {                                                   // as long as that copy runs, its marks are its own
            QVERIFY(rig.start(false));
            QVERIFY(!rig.culling->keptOffered()); QCOMPARE(rig.files(), QStringList({"marks-to-save-1.json"}));
            QCOMPARE(rig.culling->mark("flag-pick", {rig.photos[5]}), 1); // it can't be saved, and this copy has a file of its own
            QTRY_COMPARE_WITH_TIMEOUT(rig.files(), QStringList({"marks-to-save-1.json", "marks-to-save-2.json"}), kWait);
            QVERIFY(rig.quit());
            QCOMPARE(rig.kept().size(), std::size_t(8));
            QCOMPARE(copy->state(), QProcess::Running);
            copy->kill();
            QVERIFY(copy->waitForFinished(kWait));
        }
        QVERIFY(rig.start());
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->keptOffered(), kWait);
        QCOMPARE(rig.offers, QStringList({QString::fromUtf8("The marks for 6 photos in “photos” weren't saved when Glancelot closed.")}));
        rig.culling->saveKept();
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet() && !rig.culling->keptOffered() && rig.files().isEmpty(), kWait);
        for (int i = 0; i < 6; ++i) QCOMPARE(rig.says(rig.photos[i]), i < 5 ? QString("4 none -") : outside ? QString("4 pick red") : QString("4 none red"));
        for (const QString& photo : std::as_const(rig.photos)) QCOMPARE(contentOf(photo), photoBytes());
    }
    // The file has marks that were saved right after it was written. Nobody is asked about those.
    void whatWasSavedIsNotOffered_data() {
        QTest::addColumn<QString>("where"); QTest::addColumn<int>("inFile"); QTest::addColumn<QStringList>("offers"); QTest::addColumn<QStringList>("left");
        QTest::newRow("two of six") << "two saved" << 6 << QStringList({QString::fromUtf8("The marks for 4 photos in “photos” weren't saved when Glancelot closed.")})
                                    << QStringList({"p02.jpg stars 4", "p03.jpg stars 4", "p04.jpg stars 4", "p05.jpg stars 4"});
        QTest::newRow("all") << "all saved" << 2 << QStringList() << QStringList();
    }
    void whatWasSavedIsNotOffered() {
        QFETCH(QString, where); QFETCH(int, inFile); QFETCH(QStringList, offers); QFETCH(QStringList, left);
        runToItsEnd(where); if (QTest::currentTestFailed()) return;
        Rig rig(temp->path());
        QCOMPARE(rig.kept().size(), std::size_t(inFile));
        QVERIFY(rig.make(6) && rig.start());
        QTRY_COMPARE_WITH_TIMEOUT(wordsOf(rig.kept()), left, kWait);
        QCOMPARE(rig.offers, offers); QCOMPARE(rig.culling->keptOffered(), !offers.isEmpty());
        for (int i = 0; i < 6; ++i) QCOMPARE(rig.says(rig.photos[i]), i < 2 ? QString("4 none -") : QString("0 none -"));
    }
    // It ended while it was writing the file. What was there before is there as a whole, and nothing else is left in the folder.
    void aFileIsWholeOrNotThere_data() {
        QTest::addColumn<QString>("where"); QTest::addColumn<QStringList>("kept");
        QTest::newRow("the first one") << "first file" << QStringList(); QTest::newRow("a later one") << "later file" << QStringList({"p00.jpg stars 3"});
    }
    void aFileIsWholeOrNotThere() {
        QFETCH(QString, where); QFETCH(QStringList, kept);
        runToItsEnd(where); if (QTest::currentTestFailed()) return;
        Rig rig(temp->path());
        QCOMPARE(wordsOf(rig.kept()), kept); QCOMPARE(rig.files().size(), kept.size());
        QVERIFY(rig.make(2) && rig.start());
        QTRY_COMPARE_WITH_TIMEOUT(rig.culling->keptOffered(), !kept.isEmpty(), kWait);
        QCOMPARE(rig.culling->keptDamaged(), QString());
        QStringList names = QDir(rig.config()).entryList({"marks-to-save-*"}, QDir::Files | QDir::Hidden);
        // One of 64 leftovers has no capital letter in its name and stays. What goes is in whatIsHalfWrittenGoes().
        static const QRegularExpression small("\\.json\\.[a-z]{6}$");
        names.removeIf([](const QString& name) { return name.endsWith(".lock") || small.match(name).hasMatch(); });
        QCOMPARE(names, kept.isEmpty() ? QStringList() : QStringList({"marks-to-save-1.json"}));
    }
    // Only what a window has left that is gone, and nothing that a person has put there.
    void whatIsHalfWrittenGoes() {
        const QString folder = temp->filePath("config");
        kept_marks::Store open(folder);
        QVERIFY(open.save(nullptr, {Mark{temp->filePath("a.jpg"), {3, {}, {}}, 1}}));
        QCOMPARE(QDir(folder).entryList({"*.json"}, QDir::Files), QStringList({"marks-to-save-1.json"}));
        const QStringList stay{"marks-to-save-1.json.QwErTy", "marks-to-save-2.json.backup", "marks-to-save-2.json.AbCdEf1", "marks-to-save-0.json.AbCdEf", "settings.json.AbCdEf"}, go{"marks-to-save-2.json.AbCdEf"};
        for (const QString& name : stay + go) QVERIFY(writeBytes(folder + "/" + name, "{"));
        kept_marks::Store next(folder);
        QVERIFY(next.load().marks.empty());
        for (const QString& name : stay) QVERIFY2(QFileInfo::exists(folder + "/" + name), qPrintable(name));
        for (const QString& name : go) QVERIFY2(!QFileInfo::exists(folder + "/" + name), qPrintable(name));
    }
    // Without the last mark of a photo, an earlier one would seem to be the last. So they stay together, also in a RAW and JPEG pair.
    void marksOfOneSidecarStayTogether() {
        const auto mark = [this](const QString& name, int stars) { return Mark{temp->filePath(name), {stars, {}, {}}, 1}; };
        const std::vector<Mark> marks{mark("a.jpg", 5), mark("b.jpg", 1), mark("a.CR2", 3), mark("c.jpg", 2)};
        kept_marks::Answer answer;
        const Verdict verdicts[] = {Verdict::Unsure, Verdict::Saved, Verdict::Saved, Verdict::Later};
        for (std::size_t i = 0; i < marks.size(); ++i) answer.marks.push_back({marks[i], verdicts[i]});
        const auto stemOf = [](const QString& path) { return path.section('.', 0, -2); };
        QCOMPARE(wordsOf(kept_marks::withoutSaved(marks, answer, stemOf)), QStringList({"a.jpg stars 5", "a.CR2 stars 3", "c.jpg stars 2"}));
    }
    // IMG.xmp says 4 stars, as the mark does, and the folder is listed. Then there is an IMG.NEF as well, and nobody can tell whose IMG.xmp
    // is. So the mark isn't saved for sure, and by the earlier listing it would go from the file without a word.
    void theLookListsTheFolderItself() {
        Rig rig(temp->path());
        const QString raw = rig.file("IMG.CR2");
        QVERIFY(writeBytes(raw, tiffBlock({})) && writeBytes(rig.file("IMG.xmp"), sidecarOf(4)));
        QVERIFY(kept_marks::Store(rig.config()).save(nullptr, {Mark{raw, {4, {}, {}}, QDateTime::currentMSecsSinceEpoch() - 7200000, seenNow(raw), {0, xmp::Flag::None, QString()}}}, true));
        rig.listingMs = 4 * kWait;
        QStringList said;
        rig.beforeLook = [&] { said << rig.says(raw); if (writeBytes(rig.file("IMG.NEF"), tiffBlock({}))) said << rig.says(raw); };
        QVERIFY(rig.start());
        QCOMPARE(said, QStringList({"4 none -", "4 none -"}));           // whoever goes by the earlier listing still hears that
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->keptOffered() || rig.files().isEmpty(), kWait);
        QCOMPARE(wordsOf(rig.kept()), QStringList({"IMG.CR2 stars 4"}));
        QCOMPARE(rig.culling->keptText(), QString::fromUtf8("The mark for IMG.CR2 in “photos” wasn't saved when Glancelot closed."));
    }
    // The same mark is saved, in a sidecar that another program spelled in its own way.
    void theLookKnowsEverySpelling() {
        Rig rig(temp->path());
        const QString photo = rig.file("IMG.jpg");
        QVERIFY(writeBytes(photo, photoBytes()) && writeBytes(rig.file("IMG.Xmp"), sidecarOf(4)));
        QVERIFY(kept_marks::Store(rig.config()).save(nullptr, {Mark{photo, {4, {}, {}}, QDateTime::currentMSecsSinceEpoch() - 7200000, seenNow(photo), {0, xmp::Flag::None, QString()}}}, true));
        QVERIFY(rig.start());
        QTRY_COMPARE_WITH_TIMEOUT(rig.files(), QStringList(), kWait);
        QVERIFY(!rig.culling->keptOffered());
    }
    // The drive with the photos sleeps when the app starts. The offer comes all the same, and is put right once the drive answers.
    void aSlowDriveHidesNoOffer() {
        QSemaphore gate{0};                                              // these outlive the service
        std::atomic_bool asleep{true};
        Rig rig(temp->path());
        QVERIFY(rig.make(2) && writeBytes(rig.file("p00.xmp"), sidecarOf(4))); // the mark of the first one is saved
        std::vector<Mark> marks;
        for (const QString& photo : std::as_const(rig.photos)) marks.push_back({photo, {4, {}, {}}, QDateTime::currentMSecsSinceEpoch() - 7200000, seenNow(photo), {0, xmp::Flag::None, QString()}});
        QVERIFY(kept_marks::Store(rig.config()).save(nullptr, marks, true));
        rig.beforeRead = [&] { if (asleep) gate.tryAcquire(1, 4 * kWait); };
        const auto wake = qScopeGuard([&] { asleep = false; gate.release(kAll); });
        QVERIFY(rig.start());
        QVERIFY(!rig.culling->keptOffered());                            // nobody knows yet
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->keptOffered(), kWait);
        QVERIFY2(rig.culling->keptText().startsWith("The marks for 2 photos"), qPrintable(rig.culling->keptText()));
        asleep = false;
        gate.release(kAll);
        QTRY_COMPARE_WITH_TIMEOUT(rig.culling->keptText(), QString::fromUtf8("The mark for p01.jpg in “photos” wasn't saved when Glancelot closed."), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(wordsOf(rig.kept()), QStringList({"p01.jpg stars 4"}), kWait);
    }

    // The word in the file that says so. A file without it is offered at once, as before.
    void theFileSaysThatMarksWereWaiting() {
        const std::vector<Mark> marks{Mark{temp->filePath("a.jpg"), {3, {}, {}}, 1}};
        const QByteArray plain = kept_marks::encode({marks, 0, {}}), waiting = kept_marks::encode({marks, 0, {}, true});
        QVERIFY(!plain.contains("\"waiting\"")); /* the folder has the word in its name */ QVERIFY(waiting.endsWith(",\"waiting\":true}"));
        QVERIFY(!kept_marks::decode(plain)->waiting); QVERIFY(kept_marks::decode(waiting)->waiting);
    }

    // ---- what it costs. Numbers for the log; the machine decides them, so there is no limit
    void whatOneSaveCosts_data() { QTest::addColumn<int>("count"); for (const int count : {1, 100, 2000, 50000}) QTest::addRow("%d", count) << count; }
    void whatOneSaveCosts() {
        QFETCH(int, count);
        Rig rig(temp->path());
        rig.closeMs = 1;                                                 // the rest needn't be written
        QVERIFY(rig.make(std::min(count, 2000)));
        while (rig.photos.size() < count) rig.photos << rig.file(QString("q%1.jpg").arg(rig.photos.size())); // these aren't there, and their turn doesn't come
        QVERIFY(rig.start());
        rig.held = true;
        QCOMPARE(rig.culling->mark("rate-4", rig.photos), 1);
        QElapsedTimer time;
        time.start();
        rig.culling->keepUnsaved();
        const double here = double(time.nsecsElapsed()) / 1e6;
        QTRY_COMPARE_WITH_TIMEOUT(rig.kept().size(), std::size_t(count), kWait);
        const auto found = kept_marks::decode(contentOf(rig.config() + "/marks-to-save-1.json"));
        QVERIFY(found && found->waiting);
        kept_marks::Store other(temp->filePath("elsewhere"));
        time.restart();
        QVERIFY(other.save(nullptr, found->marks, true));
        qInfo("%d marks: %.2f ms on the interface thread, and a save of %lld bytes takes %.2f ms elsewhere", count, here,
              static_cast<long long>(QFileInfo(temp->filePath("elsewhere/marks-to-save-1.json")).size()), double(time.nsecsElapsed()) / 1e6);
    }
};

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    const QStringList arguments = QCoreApplication::arguments();
    if (arguments.size() == 4 && arguments[1] == "--second-copy") endHere(secondCopy(arguments[2], arguments[3]));
    MarksWaitingTests tests;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&tests, argc, argv);
}
#include "marks_waiting_tests.moc"
