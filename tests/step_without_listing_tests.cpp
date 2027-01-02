// STEP-WITHOUT-LISTING: Next and Previous go through the order that is known. A step looks at the photo it lands on and lists
// nothing; what changes in the folder is listed once, in the background, while steps go on.
#include <QtTest>
#include <QFutureWatcher>
#include <QImage>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <memory>
#include <new>
#include <thread>
#include "drive_look.hpp"
#include "fs_monitor.hpp"
#include "glancelot/directory_entry_model.hpp"
#include "glancelot/filmstrip_model.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/perf_trace.hpp"
#include "glancelot/viewer_controller.hpp"
#include "meta_roles_test_support.hpp"
#ifdef Q_OS_LINUX
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <sys/stat.h>
// Reading the folder with this number breaks off after a few entries, as on a drive whose connection drops.
static std::atomic<unsigned long long> brokenFolder{0};
static std::atomic_int entriesLeft{0};
static std::atomic<const char*> leftOut{nullptr}; // the name of a photo that it doesn't reach, wherever the file system has it
static std::atomic<const char*> unanswered{nullptr}; // the path of a file that can't be looked at any more once the reading broke off
static bool isLeftOut(const char* name) { const char* const wanted = leftOut; return wanted && !std::strcmp(name, wanted); }
template <class Entry> static Entry* nextEntry(DIR* dir, Entry* (*next)(DIR*)) {
    const auto wanted = brokenFolder.load();
    struct stat info {};
    if (!wanted || ::fstat(::dirfd(dir), &info) != 0 || static_cast<unsigned long long>(info.st_ino) != wanted) return next(dir);
    Entry* entry = nullptr;
    if (--entriesLeft >= 0) do entry = next(dir); while (entry && isLeftOut(entry->d_name));
    if (!entry) { entriesLeft = -1; errno = EIO; }
    return entry;
}
extern "C" __attribute__((visibility("default"))) struct dirent* readdir(DIR* dir) {
    static const auto next = reinterpret_cast<struct dirent* (*)(DIR*)>(::dlsym(RTLD_NEXT, "readdir"));
    return nextEntry(dir, next);
}
extern "C" __attribute__((visibility("default"))) struct dirent64* readdir64(DIR* dir) {
    static const auto next = reinterpret_cast<struct dirent64* (*)(DIR*)>(::dlsym(RTLD_NEXT, "readdir64"));
    return nextEntry(dir, next);
}
extern "C" __attribute__((visibility("default"))) int lstat(const char* path, struct stat* info) noexcept {
    static const auto next = reinterpret_cast<int (*)(const char*, struct stat*)>(::dlsym(RTLD_NEXT, "lstat"));
    const char* const wanted = unanswered;
    if (wanted && brokenFolder && entriesLeft < 0 && !std::strcmp(path, wanted)) { errno = EIO; return -1; }
    return next(path, info);
}
#endif

// Counts what each thread frees.
static thread_local long long freedHere = 0;
void* operator new(std::size_t size) { if (void* at = std::malloc(size ? size : 1)) return at; throw std::bad_alloc(); }
void operator delete(void* at) noexcept { ++freedHere; std::free(at); }
void operator delete(void* at, std::size_t) noexcept { ++freedHere; std::free(at); }

using namespace glancelot;
namespace fs = std::filesystem;

namespace {
constexpr int kWait = 20000;
QString text(const fs::path& path) { return fs_watch::display(path); }
QString name(int i) { return QStringLiteral("p%1.jpg").arg(i, 4, 10, QLatin1Char('0')); }
bool write(const QString& path, const QByteArray& bytes = "x") {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
bool setTime(const QString& path, const QDateTime& time) {
    QFile file(path);
    return file.open(QIODevice::ReadWrite) && file.setFileTime(time, QFileDevice::FileModificationTime);
}
// Nothing here is about pixels, so no photo is decoded: there is no such program.
struct Hooks : fs_watch::ControllerTestHooks {
    std::shared_ptr<std::atomic_int> reads = std::make_shared<std::atomic_int>(); // of a whole folder, by the watcher
    enum Watcher { Working, Silent, TooLarge };
    explicit Hooks(Watcher kind = Working) {
        decoderProgram = QStringLiteral("no-such-decoder");
        options.registerNative = kind != Silent;
        options.read = [kind, count = reads](const QString& path, std::stop_token stop) {
            ++*count;
            if (kind == Silent) { fs_watch::Snapshot nothing; nothing.directory = path; return nothing; }
            auto seen = fs_watch::snapshot(path, stop, kind == TooLarge ? 1 : 20000);
            return seen;
        };
        orderSettleMs = 600000; // the listing that follows a change by itself has tests of its own, and would disturb what others count
        before_ = fs_watch::controllerTestHooks;
        fs_watch::controllerTestHooks = this;
    }
    ~Hooks() { fs_watch::controllerTestHooks = before_; }
private:
    const fs_watch::ControllerTestHooks* before_{};
};
// Counts what core and the grid list, by the spans that every listing records.
struct Listings {
    Listings() { perf::Recorder::instance().setEnabled(true); perf::Recorder::instance().drain(); }
    ~Listings() { perf::Recorder::instance().setEnabled(false); perf::Recorder::instance().drain(); }
    int take() {
        int listings = 0;
        for (const auto& span : perf::Recorder::instance().drain()) listings += span.stage == perf::Stage::Enumerate;
        return listings;
    }
};
// The one reader of sort keys. While it is closed, a listing by date taken hangs, as one on a slow drive does.
struct SlowKeys {
    struct State { std::atomic_bool open{true}, deaf{}; std::atomic_int waiting{}, delayMs{}; fs::path only; }; // only: the folder that is slow; set it first
    std::shared_ptr<State> state = std::make_shared<State>();
    SlowKeys() {
        setDefaultSortKeyReader([state = state](const std::vector<fs::path>& files, std::vector<FileMeta>& meta, std::stop_token cancel) {
            const bool slow = state->only.empty() || (!files.empty() && files.front().parent_path() == state->only);
            ++state->waiting;
            while (slow && !state->open && (state->deaf || !cancel.stop_requested())) QThread::msleep(1); // sleep-ok: the hang itself
            if (slow && state->delayMs > 0) QThread::msleep(state->delayMs); // sleep-ok: the slow drive itself
            --state->waiting;
            for (std::size_t i = 0; i < files.size(); ++i) { meta[i].capturedKnown = true; meta[i].captured = -std::int64_t(i); } // the reverse of the names
            return true;
        });
    }
    ~SlowKeys() { state->open = true; setDefaultSortKeyReader({}); }
};
struct Folder {
    QTemporaryDir dir;
    explicit Folder(int photos) {
        for (int i = 0; i < photos; ++i) if (!write(path(i), QByteArray(1 + (i * 7) % 5, 'x'))) qFatal("cannot write");
    }
    QString path(int i) const { return dir.filePath(name(i)); }
    fs::path native(int i) const { return fs_watch::native(path(i)).make_preferred(); }
    fs::path root() const { return fs_watch::native(dir.path()).make_preferred(); }
};
// Gives the folder a time of change that no earlier listing has seen, however coarse the file system's clock is.
[[maybe_unused]] void changeLater(const Folder& folder) {
    std::error_code error; const auto time = fs::last_write_time(folder.root(), error);
    if (!error) fs::last_write_time(folder.root(), time + std::chrono::seconds(10), error);
    if (error) qFatal("cannot set the folder's time");
}
bool settled(const ViewerController& viewer) { return !viewer.navigating() && viewer.fileCount() > 0; }
QString shown(const ViewerController& viewer) { return QFileInfo(viewer.filePath()).fileName(); }
// Where the viewer is, in its own words: the photo, its number, and how many there are.
QString where(const ViewerController& viewer) { return QStringLiteral("%1 %2/%3").arg(shown(viewer)).arg(viewer.currentIndex()).arg(viewer.fileCount()); }
QString at(int photo, int number, int count) { return QStringLiteral("%1 %2/%3").arg(name(photo)).arg(number).arg(count); }
QStringList names(const SharedFiles& files) { QStringList all; for (const auto& file : files) all << text(file.filename()); return all; }
}
#define SETTLE(viewer) QTRY_VERIFY_WITH_TIMEOUT(settled(viewer), kWait)
#define STEP(viewer, direction) do { if ((direction) > 0) (viewer).next(); else (viewer).previous(); SETTLE(viewer); } while (false)

class StepWithoutListingTests : public QObject {
    Q_OBJECT
    QTemporaryDir config;
private slots:
    void initTestCase() { QVERIFY(config.isValid()); qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8()); }
    void init() { QDir(config.path()).removeRecursively(); QVERIFY(QDir().mkpath(config.path())); }

    void aStepListsNothing_data() {
        QTest::addColumn<QString>("sort"); QTest::addColumn<bool>("descending"); QTest::addColumn<QString>("filter");
        for (const char* key : {"name", "modified", "size", "shuffle", "captured", "dimensions"})
            for (const bool descending : {false, true}) QTest::addRow("%s%s", key, descending ? "-reversed" : "") << key << descending << "";
        QTest::newRow("filtered") << "name" << false << "2.jpg";
    }
    void aStepListsNothing() {
        QFETCH(QString, sort); QFETCH(bool, descending); QFETCH(QString, filter);
        Folder folder(60); SlowKeys keys; Hooks hooks; ViewerController viewer;
        viewer.setBoundaryMode("stop");
        viewer.setSortKey(sort); viewer.setSortDescending(descending);
        viewer.open(folder.path(32)); SETTLE(viewer);
        QTRY_VERIFY_WITH_TIMEOUT(hooks.reads->load() >= 2, kWait); // the folder and the one above it, once
        if (!filter.isEmpty()) viewer.setFilter(filter);
        SETTLE(viewer);
        Listings listings; const int reads = hooks.reads->load();
        QElapsedTimer clock; clock.start();
        const auto start = where(viewer);
        QStringList there, back;
        const int away = viewer.currentIndex() + 2 <= viewer.fileCount() ? 1 : -1; // a shuffle can put the photo at the end
        for (int i = 0; i < 2; ++i) { there << where(viewer); STEP(viewer, away); }
        for (int i = 0; i < 2; ++i) { STEP(viewer, -away); back.prepend(where(viewer)); }
        QCOMPARE(there, back); QCOMPARE(where(viewer), start);
        QVERIFY(there[0] != there[1]);
        QCOMPARE(listings.take(), 0);
        // The watcher looks at its folder every two seconds, whatever the viewer does.
        QVERIFY2(hooks.reads->load() - reads <= 2 * int(1 + clock.elapsed() / 2000), qPrintable(QString::number(hooks.reads->load() - reads)));
    }
    void aFilterLimitsTheSteps() {
        Folder folder(35); Hooks hooks; ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(20)); SETTLE(viewer);
        viewer.setFilter("2.jpg");
        STEP(viewer, 1); QCOMPARE(where(viewer), at(2, 3, 35)); // from a photo that it hides to the first one
        QVERIFY(QFile::remove(folder.path(12)));
        STEP(viewer, 1); QCOMPARE(shown(viewer), name(22));
        STEP(viewer, 1); STEP(viewer, 1); QCOMPARE(shown(viewer), name(32));
        viewer.setBoundaryMode("loop"); STEP(viewer, 1); QCOMPARE(shown(viewer), name(2));
        viewer.setFilter("none"); STEP(viewer, 1); QCOMPARE(shown(viewer), name(2));
    }
    void aStepReadsNoFolderForTheWatcher() {
        Folder folder(200); Hooks hooks; ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(0)); SETTLE(viewer);
        QTRY_VERIFY_WITH_TIMEOUT(hooks.reads->load() >= 2, kWait);
        const int before = hooks.reads->load();
        QElapsedTimer clock; clock.start();
        for (int i = 0; i < 100; ++i) STEP(viewer, 1);
        QCOMPARE(where(viewer), at(100, 101, 200));
        QVERIFY2(hooks.reads->load() - before <= 2 * int(1 + clock.elapsed() / 2000), qPrintable(QString::number(hooks.reads->load() - before)));
    }

    void whatIsGoneIsPassedOver() {
        Folder folder(20); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(5)); SETTLE(viewer);
        QVERIFY(QFile::remove(folder.path(6))); QVERIFY(QFile::rename(folder.path(7), folder.dir.filePath("z.jpg")));
        STEP(viewer, 1);
        QCOMPARE(shown(viewer), name(8));
        // 6 and 7 are out of the order at once; z.jpg follows with the listing that the step asked for.
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(8, 7, 19), kWait);
        QVERIFY(QFile::remove(folder.path(5)));
        STEP(viewer, -1);
        QCOMPARE(shown(viewer), name(4));
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(4, 5, 18), kWait);
    }
    void manyGoneArePassedOver() {
        Folder folder(400); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(0)); SETTLE(viewer);
        for (int i = 1; i < 399; ++i) QVERIFY(QFile::remove(folder.path(i)));
        STEP(viewer, 1);
        QCOMPARE(where(viewer), at(399, 2, 2));
    }
    void aNeighbourThatWasWrittenToFindsItsNewPlace() {
        Folder folder(0); Hooks hooks(Hooks::Silent);
        for (int i = 0; i < 6; ++i) QVERIFY(write(folder.path(i), QByteArray(10 + i, 'x')));
        ViewerController viewer; viewer.setBoundaryMode("stop"); viewer.setSortKey("size");
        viewer.open(folder.path(1)); SETTLE(viewer);
        QVERIFY(write(folder.path(2), QByteArray(100, 'x'))); // the largest now
        STEP(viewer, 1); QCOMPARE(where(viewer), at(3, 3, 6));
        STEP(viewer, 1); STEP(viewer, 1); QCOMPARE(where(viewer), at(5, 5, 6));
        STEP(viewer, 1); QCOMPARE(where(viewer), at(2, 6, 6));
    }
    void aNeighbourThatBecameAFolderIsNoPhoto() {
        Folder folder(5); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(1)); SETTLE(viewer);
        QVERIFY(QFile::remove(folder.path(2))); QVERIFY(QDir().mkdir(folder.path(2)));
        STEP(viewer, 1); QCOMPARE(shown(viewer), name(3));
    }

    void whatTheWatcherReportsJoinsTheOrder() {
        Folder folder(10); Hooks hooks; ViewerController viewer; FilmstripModel strip;
        connect(&viewer, &ViewerController::stateChanged, &strip, [&] { strip.sync(viewer.snapshot()); });
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(4)); SETTLE(viewer);
        QTRY_VERIFY_WITH_TIMEOUT(hooks.reads->load() >= 2, kWait);
        STEP(viewer, 1);
        QVERIFY(write(folder.dir.filePath("p0005a.jpg")));
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(5, 6, 11), kWait);
        QCOMPARE(strip.count(), 11); QCOMPARE(strip.currentRow(), 5);
        STEP(viewer, 1); QCOMPARE(shown(viewer), QString("p0005a.jpg"));
        QVERIFY(QFile::remove(folder.path(0)));
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 10, kWait);
        QCOMPARE(viewer.currentIndex(), 6);
    }
    // The grid hears of a file that comes at the moment it is opened: the folder was being watched already.
    void aFileThatIsOpenedAsItComesIsReported() {
        Folder folder(5); Hooks hooks; ViewerController viewer; QSignalSpy changed(&viewer, &ViewerController::filesInvalidated);
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(1)); SETTLE(viewer);
        QTRY_VERIFY_WITH_TIMEOUT(hooks.reads->load() >= 2, kWait);
        QCoreApplication::processEvents(); changed.clear();
        QVERIFY(write(folder.path(5))); viewer.open(folder.path(5));
        QTRY_VERIFY_WITH_TIMEOUT(!changed.isEmpty(), kWait);
        SETTLE(viewer); QCOMPARE(where(viewer), at(5, 6, 6));
        // Nor is a photo that was there all the time reported as a change.
        QTRY_VERIFY_WITH_TIMEOUT(!viewer.navigating(), kWait); changed.clear();
        for (int i = 0; i < 4; ++i) STEP(viewer, -1);
        viewer.open(folder.path(3)); SETTLE(viewer); const int reads = hooks.reads->load();
        QTRY_VERIFY_WITH_TIMEOUT(hooks.reads->load() >= reads + 2, kWait); // the watcher has looked at the folder once more
        QCOMPARE(changed.size(), 0);
    }
    // A change right after a step is no part of what the watcher first sees for the new photo.
    void aChangeBetweenTwoStepsIsNotLost() {
        Folder folder(30); Hooks hooks; ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(0)); SETTLE(viewer);
        QTRY_VERIFY_WITH_TIMEOUT(hooks.reads->load() >= 2, kWait);
        for (int i = 0; i < 12; ++i) {
            if (i == 6) QVERIFY(write(folder.dir.filePath("p0020a.jpg")));
            STEP(viewer, 1);
        }
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 31, kWait);
        QCOMPARE(shown(viewer), name(12));
    }
    void aWatcherThatSeesNothingIsNoReasonToStayBehind_data() {
        QTest::addColumn<int>("watcher");
        QTest::newRow("silent") << int(Hooks::Silent);
        QTest::newRow("more files than it compares") << int(Hooks::TooLarge);
    }
    void aWatcherThatSeesNothingIsNoReasonToStayBehind() {
        QFETCH(int, watcher);
        Folder folder(10); Hooks hooks(static_cast<Hooks::Watcher>(watcher)); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(2)); SETTLE(viewer);
        QVERIFY(write(folder.dir.filePath("p0008a.jpg")));
        if (watcher == Hooks::Silent) { STEP(viewer, 1); QCOMPARE(shown(viewer), name(3)); } // the step sees that the folder has changed
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 11, kWait);
    }
    void theEndIsOnlyTheEndIfNothingCame() {
        Folder folder(4); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(3)); SETTLE(viewer);
        QVERIFY(write(folder.path(4)));
        STEP(viewer, 1); QCOMPARE(where(viewer), at(4, 5, 5));
        STEP(viewer, 1); QCOMPARE(where(viewer), at(4, 5, 5));
        viewer.setBoundaryMode("loop");
        QVERIFY(write(folder.path(5)));
        STEP(viewer, 1); QCOMPARE(where(viewer), at(5, 6, 6));
        Listings listings;
        STEP(viewer, 1); QCOMPARE(where(viewer), at(0, 1, 6));
        STEP(viewer, -1); QCOMPARE(where(viewer), at(5, 6, 6));
        QCOMPARE(listings.take(), 0);
    }
    void theNextFolderFollows() {
        Folder folder(0); Hooks hooks; ViewerController viewer;
        for (const char* sub : {"a", "b"}) { QVERIFY(QDir(folder.dir.path()).mkdir(sub)); for (int i = 0; i < 3; ++i) QVERIFY(write(folder.dir.filePath(QString("%1/%2").arg(sub, name(i))))); }
        viewer.setBoundaryMode("continue");
        viewer.open(folder.dir.filePath("a/" + name(1))); SETTLE(viewer);
        viewer.raiseRoot(); SETTLE(viewer);
        STEP(viewer, 1); STEP(viewer, 1);
        QCOMPARE(viewer.filePath(), QDir::cleanPath(folder.dir.filePath("b/" + name(0)))); QCOMPARE(where(viewer), at(0, 1, 3));
        STEP(viewer, -1);
        QCOMPARE(viewer.filePath(), QDir::cleanPath(folder.dir.filePath("a/" + name(2)))); QCOMPARE(where(viewer), at(2, 3, 3));
    }

    void stepsGoOnWhileTheFolderIsListed() {
        Folder folder(40); SlowKeys keys; Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.setSortKey("captured"); // the last name first
        viewer.open(folder.path(30)); SETTLE(viewer);
        QCOMPARE(where(viewer), at(30, 10, 40));
        keys.state->open = false;
        QVERIFY(write(folder.path(40)));
        STEP(viewer, 1); QCOMPARE(where(viewer), at(29, 11, 40));
        QTRY_VERIFY_WITH_TIMEOUT(keys.state->waiting > 0, kWait);
        for (int i = 0; i < 10; ++i) STEP(viewer, 1);
        QCOMPARE(where(viewer), at(19, 21, 40));
        QVERIFY(keys.state->waiting > 0);
        keys.state->open = true;
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(19, 22, 41), kWait); // the photo stays, its number follows
        STEP(viewer, 1); QCOMPARE(where(viewer), at(18, 23, 41));
    }
    void aListingOfAnotherOrderIsDropped() {
        Folder folder(12); SlowKeys keys; Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.setSortKey("captured");
        viewer.open(folder.path(6)); SETTLE(viewer);
        keys.state->open = false; keys.state->deaf = true;
        QVERIFY(write(folder.path(12)));
        STEP(viewer, 1); QCOMPARE(shown(viewer), name(5));
        QTRY_VERIFY_WITH_TIMEOUT(keys.state->waiting > 0, kWait);
        viewer.setSortKey("name");
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(5, 6, 13), kWait);
        keys.state->open = true;
        QTRY_VERIFY_WITH_TIMEOUT(keys.state->waiting == 0, kWait);
        STEP(viewer, 1); QCOMPARE(where(viewer), at(6, 7, 13));
        STEP(viewer, 1); QCOMPARE(where(viewer), at(7, 8, 13));
    }
    void anOrderChosenDuringAStepArrives() {
        Folder folder(12); Hooks hooks; ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(6)); SETTLE(viewer);
        viewer.next(); viewer.setSortDescending(true);
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(7, 5, 12), kWait);
        SETTLE(viewer);
        STEP(viewer, 1); QCOMPARE(where(viewer), at(6, 6, 12));
    }
    void noKeyIsLostAndNoneCountsTwice() {
        Folder folder(80); Hooks hooks; ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(0));
        for (int i = 0; i < 30; ++i) viewer.next(); // from the first on, before there is an order
        SETTLE(viewer); QCOMPARE(where(viewer), at(30, 31, 80));
        QVERIFY(write(folder.dir.filePath("p0070a.jpg")));
        for (int i = 0; i < 30; ++i) viewer.next();
        for (int i = 0; i < 2; ++i) viewer.previous();
        SETTLE(viewer); QCOMPARE(shown(viewer), name(58));
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(58, 59, 81), kWait);
    }
    void whatThisAppDeletesIsOutAtOnce() {
        Folder folder(10); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(4)); SETTLE(viewer);
        QVERIFY(QFile::remove(folder.path(8)));
        viewer.reconcileRemovedPaths({folder.path(8)}); // not the photo on screen
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(4, 5, 9), kWait);
        SETTLE(viewer);
        for (const int i : {4, 5}) QVERIFY(QFile::remove(folder.path(i)));
        viewer.reconcileRemovedPaths({folder.path(4), folder.path(5)});
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(6, 5, 7), kWait);
    }
    void aFileOfTheFolderOpensWithoutListing() {
        Folder folder(50); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(3)); SETTLE(viewer);
        { Listings listings;
          viewer.open(folder.path(40)); SETTLE(viewer);
          QCOMPARE(where(viewer), at(40, 41, 50)); QCOMPARE(listings.take(), 0); }
        QVERIFY(write(folder.dir.filePath("p0010a.jpg"))); // one that no listing has seen
        viewer.open(folder.dir.filePath("p0010a.jpg")); SETTLE(viewer);
        QCOMPARE(where(viewer), QString("p0010a.jpg 12/51"));
        STEP(viewer, 1); QCOMPARE(where(viewer), at(11, 13, 51));
        // The photo on screen gets another name.
        QVERIFY(QFile::rename(folder.path(11), folder.dir.filePath("p0045a.jpg")));
        viewer.reconcileRenamedPath(folder.path(11), folder.dir.filePath("p0045a.jpg")); SETTLE(viewer);
        QCOMPARE(where(viewer), QString("p0045a.jpg 47/51"));
    }
    // A listing that is ready must not get lost when another photo is opened at that moment.
    void aListingIsTakenAlsoIfAPhotoIsOpenedMeanwhile() {
        QTemporaryDir dir; QImage image(8, 8, QImage::Format_RGB32); image.fill(Qt::red);
        const auto file = [&](int i) { return dir.filePath(QStringLiteral("p%1.png").arg(i)); };
        for (int i = 1; i <= 3; ++i) QVERIFY(image.save(file(i)));
        // Closed once the photo shows: it holds up the thread that takes the order.
        struct Gate { std::atomic_bool entered{}, release{true}; }; const auto gate = std::make_shared<Gate>();
        Hooks hooks(Hooks::Silent); hooks.decoderProgram.clear();
        hooks.discover = [](int, std::stop_token) -> std::optional<fs::path> { return std::nullopt; };
        hooks.beforeNavigation = [gate] {
            while (!gate->release) { gate->entered = true; QThread::msleep(1); } // sleep-ok: the gate itself
        };
        glancelot::drive_look::testStuckMs = 60000; const auto asInTheApp = qScopeGuard([] { glancelot::drive_look::testStuckMs = 0; }); // a job that hangs isn't passed here
        ViewerController viewer; const auto open = qScopeGuard([gate] { gate->release = true; });
        viewer.setBoundaryMode("continue"); viewer.open(file(2));
        SETTLE(viewer);
        QVERIFY(!viewer.navigating()); QCOMPARE(viewer.fileCount(), 3); gate->release = false;
        QVERIFY(QFile::copy(file(1), file(4)));
        viewer.reconcileRemovedPaths({dir.filePath("other.png")}); // has the folder listed
        QTRY_VERIFY_WITH_TIMEOUT(gate->entered.load(), kWait);     // listed, and waiting to be taken
        viewer.open(file(3)); gate->release = true;
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 4, kWait);
        SETTLE(viewer); QCOMPARE(viewer.currentIndex(), 3);
    }
    void aListingThatFailedIsTriedAgain() {
        QTemporaryDir root; const auto here = root.filePath("here"), away = root.filePath("away");
        QVERIFY(QDir().mkdir(here)); for (int i = 0; i < 6; ++i) QVERIFY(write(here + '/' + name(i)));
        Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(here + '/' + name(1)); SETTLE(viewer);
        QVERIFY(QDir().rename(here, away));
        Listings listings; int seen = 0;
        viewer.reconcileRemovedPaths({here + "/other.jpg"});
        QTRY_VERIFY_WITH_TIMEOUT((seen += listings.take()) > 0, kWait);
        QVERIFY(write(away + '/' + name(6))); QVERIFY(QDir().rename(away, here));
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(1, 2, 7), kWait); // without a step
    }
    void thePhotoOnScreenFindsItsNewPlace_data() {
        QTest::addColumn<int>("watcher");
        QTest::newRow("working") << int(Hooks::Working);
        QTest::newRow("more files than it compares") << int(Hooks::TooLarge);
    }
    void thePhotoOnScreenFindsItsNewPlace() {
        QFETCH(int, watcher);
        Folder folder(0); for (int i = 0; i < 6; ++i) QVERIFY(write(folder.path(i), QByteArray(10 + i, 'x')));
        Hooks hooks(static_cast<Hooks::Watcher>(watcher)); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.setSortKey("size"); viewer.open(folder.path(1)); SETTLE(viewer);
        QTRY_VERIFY_WITH_TIMEOUT(hooks.reads->load() >= 2, kWait);
        QVERIFY(write(folder.path(1), QByteArray(100, 'x')));
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(1, 6, 6), kWait);
        SETTLE(viewer); STEP(viewer, -1); QCOMPARE(where(viewer), at(5, 5, 6));
    }
    void anotherOrderDoesNotWaitForASlowListing() {
        Folder folder(10); SlowKeys keys; Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.setSortKey("captured"); viewer.open(folder.path(6)); SETTLE(viewer);
        keys.state->open = false; keys.state->deaf = true;
        QVERIFY(write(folder.path(10))); STEP(viewer, 1); QCOMPARE(shown(viewer), name(5));
        QTRY_COMPARE_WITH_TIMEOUT(keys.state->waiting.load(), 1, kWait);
        viewer.setSortKey("dimensions");
        QTRY_COMPARE_WITH_TIMEOUT(keys.state->waiting.load(), 2, kWait); // it reads for the new order beside the one that hangs
        keys.state->open = true;
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 11, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(5, 6, 11), kWait); // no dimensions here, so by name
    }
    void eachTabHasItsFolder() {
        Folder one(8), two(5); SlowKeys keys; keys.state->only = fs_watch::native(one.path(0)).parent_path(); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.setSortKey("captured"); // the last name first
        viewer.open(one.path(5)); SETTLE(viewer); QCOMPARE(where(viewer), at(5, 3, 8));
        keys.state->open = false; keys.state->deaf = true;
        QVERIFY(write(one.path(8))); STEP(viewer, 1); QCOMPARE(where(viewer), at(4, 4, 8));
        QTRY_VERIFY_WITH_TIMEOUT(keys.state->waiting > 0, kWait); // the first folder is being listed when the tab changes
        QVERIFY(viewer.newTab()); viewer.open(two.path(2));
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(2, 3, 5), kWait); SETTLE(viewer);
        keys.state->open = true; QTRY_VERIFY_WITH_TIMEOUT(keys.state->waiting == 0, kWait);
        STEP(viewer, 1); QCOMPARE(where(viewer), at(1, 4, 5)); QCOMPARE(viewer.filePath(), QDir::cleanPath(two.path(1)));
        QVERIFY(viewer.activateTab(0));
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(4, 5, 9), kWait); SETTLE(viewer);
        STEP(viewer, 1); QCOMPARE(viewer.filePath(), QDir::cleanPath(one.path(3)));
        QVERIFY(viewer.activateTab(1));
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(1, 4, 5), kWait);
    }
    void aListingThatBreaksOffIsDoneAgain() {
#ifndef Q_OS_LINUX
        QSKIP("breaks the reading off on Linux only");
#else
        Folder folder(40); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(20)); SETTLE(viewer); QCOMPARE(viewer.fileCount(), 40);
        struct stat info {}; QCOMPARE(::stat(folder.root().c_str(), &info), 0);
        entriesLeft = 20; brokenFolder = static_cast<unsigned long long>(info.st_ino);
        const auto whole = qScopeGuard([] { brokenFolder = 0; });
        viewer.setSortKey("size"); // lists the folder, and the drive drops out halfway
        QTRY_VERIFY_WITH_TIMEOUT(entriesLeft < 0, kWait); SETTLE(viewer);
        QVERIFY2(viewer.fileCount() < 40, qPrintable(where(viewer))); // the case is there
        brokenFolder = 0;                                             // and the drive is back
        STEP(viewer, 1);
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 40, kWait);
#endif
    }
    void aNameThatChangesOnlyItsCaseKeepsItsPlace() {
#ifndef Q_OS_WIN
        QSKIP("names that differ in case are two names here");
#else
        Folder folder(5); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(2)); SETTLE(viewer);
        const auto renamed = folder.dir.filePath("P0002.JPG"); std::error_code error;
        fs::rename(folder.native(2), fs_watch::native(renamed), error); QVERIFY(!error);
        viewer.reconcileRenamedPath(folder.path(2), renamed);
        QTRY_VERIFY_WITH_TIMEOUT(names(viewer.snapshot().files).contains("P0002.JPG"), kWait); SETTLE(viewer);
        QCOMPARE(where(viewer), QString("P0002.JPG 3/5"));
        STEP(viewer, -1); QCOMPARE(where(viewer), at(1, 2, 5));
#endif
    }
    // The file comes after the listing and before the watcher's first look, and the folder's time of change stays the same.
    void aChangeWithinOneTimeStepIsNotLost() {
        Folder folder(10); Hooks hooks; hooks.orderSettleMs = 0; const auto look = std::make_shared<std::atomic_bool>(false);
        hooks.options.read = [look, read = hooks.options.read](const QString& path, std::stop_token stop) {
            while (!*look && !stop.stop_requested()) QThread::msleep(1); // sleep-ok: the gate itself
            return read(path, stop);
        };
        ViewerController viewer; viewer.setBoundaryMode("stop"); viewer.open(folder.path(2)); SETTLE(viewer);
        QCOMPARE(viewer.fileCount(), 10); QCOMPARE(hooks.reads->load(), 0);
        std::error_code error; const auto time = fs::last_write_time(folder.root(), error); QVERIFY(!error);
        QVERIFY(write(folder.dir.filePath("p0008a.jpg")));
        fs::last_write_time(folder.root(), time, error); QVERIFY(!error);
        QCOMPARE(fs::last_write_time(folder.root(), error), time);
        *look = true;
        QTRY_VERIFY_WITH_TIMEOUT(hooks.reads->load() >= 2, kWait);
        STEP(viewer, 1); QCOMPARE(shown(viewer), name(3));
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 11, kWait);
    }
    // As at the system's limit of watches: no events, only the regular look.
    void withoutEventsTheRegularLookIsEnough() {
        Folder folder(10); Hooks hooks; hooks.options.registerNative = false; ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(2)); SETTLE(viewer);
        QTRY_VERIFY_WITH_TIMEOUT(hooks.reads->load() >= 2, kWait);
        QVERIFY(write(folder.dir.filePath("p0008a.jpg")));
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 11, 60000);
        QCOMPARE(where(viewer), at(2, 3, 11));
    }
    void twoWindowsOnOneFolder() {
        Folder folder(10); Hooks hooks; ViewerController one, two;
        for (auto* viewer : {&one, &two}) { viewer->setBoundaryMode("stop"); viewer->open(folder.path(4)); SETTLE(*viewer); }
        QTRY_VERIFY_WITH_TIMEOUT(hooks.reads->load() >= 4, kWait);
        QVERIFY(QFile::remove(folder.path(5))); one.reconcileRemovedPaths({folder.path(5)});
        STEP(two, 1); QCOMPARE(shown(two), name(6));
        QTRY_COMPARE_WITH_TIMEOUT(where(two), at(6, 6, 9), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(where(one), at(4, 5, 9), kWait);
    }
    void theLastPhotoIsDeletedInALoop() {
        Folder folder(4); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("loop"); viewer.open(folder.path(3)); SETTLE(viewer);
        QVERIFY(QFile::remove(folder.path(3))); viewer.reconcileRemovedPaths({folder.path(3)});
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(0, 1, 3), kWait);
    }
    // A folder that can't be read is tried again by itself, but not at every step.
    void aFolderThatCantBeReadIsNotListedAtEveryStep_data() {
        QTest::addColumn<QString>("boundary");
        QTest::newRow("stop") << "stop"; QTest::newRow("loop") << "loop";
    }
    void aFolderThatCantBeReadIsNotListedAtEveryStep() {
#ifndef Q_OS_LINUX
        QSKIP("breaks the reading off on Linux only");
#else
        QFETCH(QString, boundary);
        Folder folder(40); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(20)); SETTLE(viewer); QCOMPARE(viewer.fileCount(), 40);
        struct stat info {}; QCOMPARE(::stat(folder.root().c_str(), &info), 0);
        entriesLeft = 20; brokenFolder = static_cast<unsigned long long>(info.st_ino);
        const auto whole = qScopeGuard([] { brokenFolder = 0; });
        viewer.setSortKey("size"); QTRY_VERIFY_WITH_TIMEOUT(entriesLeft < 0, kWait); SETTLE(viewer);
        QVERIFY2(viewer.fileCount() < 40, qPrintable(where(viewer)));
        // To and fro first, and then on to the end and beyond.
        Listings listings; QElapsedTimer clock; clock.start();
        const int before = viewer.fileCount();
        for (int i = 0; i < 30; ++i) STEP(viewer, i % 2 ? 1 : -1);
        viewer.setBoundaryMode(boundary);
        for (int i = 0; i < 60; ++i) STEP(viewer, 1);
        // Two tries at once, one by a step at the end, and then one after each pause, which is half a second at least.
        const int tries = listings.take();
        QVERIFY2(tries <= 4 + clock.elapsed() / 500, qPrintable(QString("%1 in %2 ms").arg(tries).arg(clock.elapsed())));
        QCOMPARE(viewer.fileCount(), before); // a try that gets less far takes nothing away
        brokenFolder = 0;
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 40, kWait); // without a step
        QVERIFY(viewer.currentIndex() > 0);
#endif
    }
    // The drive is back, but the background hasn't tried again yet: the step doesn't leave for the next folder.
    void aFolderThatCanBeReadAgainIsNotLeftTooEarly() {
#ifndef Q_OS_LINUX
        QSKIP("breaks the reading off on Linux only");
#else
        Folder folder(40); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(20)); SETTLE(viewer); QCOMPARE(viewer.fileCount(), 40);
        struct stat info {}; QCOMPARE(::stat(folder.root().c_str(), &info), 0);
        entriesLeft = 20; brokenFolder = static_cast<unsigned long long>(info.st_ino);
        const auto whole = qScopeGuard([] { brokenFolder = 0; });
        viewer.setSortKey("size"); QTRY_VERIFY_WITH_TIMEOUT(entriesLeft < 0, kWait); SETTLE(viewer);
        for (int i = 0; i < 40; ++i) STEP(viewer, 1); // to the end, which has been tried in vain then
        QVERIFY2(viewer.fileCount() < 40, qPrintable(where(viewer)));
        QVERIFY(write(folder.path(40), QByteArray(9, 'x'))); // the largest, so there is a next photo wherever the reading broke off
        viewer.setBoundaryMode("continue"); const auto before = shown(viewer);
        brokenFolder = 0;
        STEP(viewer, 1);
        QCOMPARE(viewer.fileCount(), 41);
        const auto all = names(viewer.snapshot().files); QVERIFY(all.contains(before));
        QCOMPARE(shown(viewer), all.value(all.indexOf(before) + 1));
#endif
    }
    // The listing breaks off before it reaches the photo that is opened. The viewer still goes on in that photo's folder.
    void aPhotoThatABrokenListingMissedOpensInItsFolder() {
#ifndef Q_OS_LINUX
        QSKIP("breaks the reading off on Linux only");
#else
        Folder earlier(5), folder(40); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(earlier.path(1)); SETTLE(viewer); QCOMPARE(where(viewer), at(1, 2, 5));
        struct stat info {}; QCOMPARE(::stat(folder.root().c_str(), &info), 0);
        entriesLeft = 0; brokenFolder = static_cast<unsigned long long>(info.st_ino); // not one entry
        const auto whole = qScopeGuard([] { brokenFolder = 0; });
        viewer.open(folder.path(20));
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(20, 1, 1), kWait); SETTLE(viewer);
        STEP(viewer, 1); QCOMPARE(where(viewer), at(20, 1, 1)); // no photo of the earlier folder
        brokenFolder = 0;
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(20, 21, 40), kWait); // without a step
        STEP(viewer, 1); QCOMPARE(where(viewer), at(21, 22, 40));
#endif
    }
    // The same when another order is chosen: the photo on screen stays in the order.
    void aPhotoThatABrokenListingMissedKeepsItsPlace() {
#ifndef Q_OS_LINUX
        QSKIP("breaks the reading off on Linux only");
#else
        Folder folder(40); Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(20)); SETTLE(viewer); QCOMPARE(viewer.fileCount(), 40);
        struct stat info {}; QCOMPARE(::stat(folder.root().c_str(), &info), 0);
        entriesLeft = 0; brokenFolder = static_cast<unsigned long long>(info.st_ino);
        const auto whole = qScopeGuard([] { brokenFolder = 0; });
        viewer.setSortKey("size");
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(20, 1, 1), kWait);
        brokenFolder = 0;
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(20, 5, 40), kWait); // 0, 5, 10, 15 and 20 are the smallest
#endif
    }
    // A step finds the folder broken during the long pause after a listing that succeeded. The rest doesn't wait for that pause.
    void aBrokenFolderDoesNotWaitForTheLongPause() {
#ifndef Q_OS_LINUX
        QSKIP("breaks the reading off on Linux only");
#else
        Folder folder(40); Hooks hooks(Hooks::Silent); hooks.orderRestMs = 600000; ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(39)); SETTLE(viewer); QCOMPARE(where(viewer), at(39, 40, 40));
        QVERIFY(write(folder.path(40)));
        viewer.reconcileRemovedPaths({folder.dir.filePath("other.jpg")}); // has the folder listed, and the pause begins
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 41, kWait); SETTLE(viewer);
        STEP(viewer, 1); QCOMPARE(where(viewer), at(40, 41, 41));
        QVERIFY(write(folder.path(41))); changeLater(folder);
        struct stat info {}; QCOMPARE(::stat(folder.root().c_str(), &info), 0);
        entriesLeft = 0; brokenFolder = static_cast<unsigned long long>(info.st_ino);
        const auto whole = qScopeGuard([] { brokenFolder = 0; });
        STEP(viewer, 1); QCOMPARE(where(viewer), at(40, 1, 1)); // the step has listed the folder, in vain
        brokenFolder = 0;
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(40, 41, 42), kWait);
#endif
    }
    // The same while a listing runs that began before the step. It succeeds, but it is older than what the step has found.
    void aBrokenFolderDoesNotWaitAfterAnOlderListing() {
#ifndef Q_OS_LINUX
        QSKIP("breaks the reading off on Linux only");
#else
        Folder folder(5); SlowKeys keys; Hooks hooks(Hooks::Silent); hooks.orderRestMs = 600000; ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.setSortKey("captured"); viewer.open(folder.path(0)); SETTLE(viewer);
        QCOMPARE(where(viewer), at(0, 5, 5));
        keys.state->open = false; const auto open = qScopeGuard([state = keys.state] { state->open = true; });
        viewer.reconcileRemovedPaths({folder.dir.filePath("other.jpg")}); // has the folder listed
        QTRY_COMPARE_WITH_TIMEOUT(keys.state->waiting.load(), 1, kWait);  // it has read the names
        QVERIFY(write(folder.path(5))); changeLater(folder);
        struct stat info {}; QCOMPARE(::stat(folder.root().c_str(), &info), 0);
        entriesLeft = 0; brokenFolder = static_cast<unsigned long long>(info.st_ino);
        const auto whole = qScopeGuard([] { brokenFolder = 0; });
        STEP(viewer, 1); QCOMPARE(where(viewer), at(0, 1, 1));
        brokenFolder = 0; keys.state->open = true;
        QTRY_COMPARE_WITH_TIMEOUT(where(viewer), at(0, 6, 6), kWait);
#endif
    }
    // A step sees a change while a listing from before it runs, and that listing brings the same photos as before.
    void aChangeDuringAListingNeedsNoFurtherStep() {
        Folder folder(5); SlowKeys keys; Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.setSortKey("captured"); viewer.open(folder.path(2)); SETTLE(viewer);
        keys.state->open = false; const auto open = qScopeGuard([state = keys.state] { state->open = true; });
        viewer.reconcileRemovedPaths({folder.dir.filePath("other.jpg")}); // has the folder listed
        QTRY_COMPARE_WITH_TIMEOUT(keys.state->waiting.load(), 1, kWait);  // it has read the names
        QVERIFY(write(folder.path(5)));
        std::error_code error; // a later time in any case
        fs::last_write_time(folder.root(), fs::last_write_time(folder.root(), error) + std::chrono::seconds(10), error); QVERIFY(!error);
        STEP(viewer, 1);
        keys.state->open = true;
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 6, kWait);
    }
    // A folder that is being filled is listed with pauses, and in the end everything is there.
    void aFolderThatIsBeingFilledIsListedWithPauses() {
        Folder folder(5); SlowKeys keys; Hooks hooks(Hooks::Silent); ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.setSortKey("captured"); viewer.open(folder.path(2)); SETTLE(viewer);
        keys.state->delayMs = 400; // what each listing takes now
        Listings listings; QElapsedTimer clock; clock.start(); int come = 5;
        while (clock.elapsed() < 4000) {
            QVERIFY(write(folder.path(come++)));
            STEP(viewer, come % 2 ? 1 : -1); // sees that the folder has changed
            const auto next = clock.elapsed() + 20;
            QTRY_VERIFY_WITH_TIMEOUT(clock.elapsed() >= next, kWait); // sleep-ok: the pace at which the photos come
        }
        const int count = listings.take(); const auto time = clock.elapsed();
        // Each takes 400 ms and is followed by a pause of the same length. Without the pause there would be twice as many.
        QVERIFY2(count >= 2 && count <= 2 + time / 780, qPrintable(QString("%1 in %2 ms").arg(count).arg(time)));
        keys.state->delayMs = 0;
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), come, kWait);
    }
    // One more listing for a folder that has just changed, and no further one while nothing happens.
    void aFolderThatHasJustChangedIsListedOnceMore() {
        Folder folder(10); Hooks hooks(Hooks::Silent); hooks.orderSettleMs = 0; ViewerController viewer;
        std::error_code error; fs::last_write_time(folder.root(), fs::file_time_type::clock::now(), error); QVERIFY(!error);
        Listings listings; int seen = 0;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(2)); SETTLE(viewer); QCOMPARE(viewer.fileCount(), 10);
        const auto files = viewer.snapshot().files;
        QTRY_VERIFY_WITH_TIMEOUT((seen += listings.take()) >= 2, kWait);
        QVERIFY(!viewer.navigating()); // the same photos: no step has to wait for it
        QElapsedTimer clock; clock.start();
        // Twice the time after which one more would come.
        QTRY_VERIFY_WITH_TIMEOUT(clock.elapsed() > 7000, kWait); // sleep-ok: nothing may happen meanwhile
        QCOMPARE(seen + listings.take(), 2);
        QVERIFY(viewer.snapshot().files.same(files)); QCOMPARE(where(viewer), at(2, 3, 10));
    }
    void closingWaitsOnceForADriveThatHangs() {
        SlowKeys keys; Hooks hooks(Hooks::Silent); qint64 fastest = 1000000;
        // One second for both, not each. A busy machine only makes it longer, so the fastest of a few counts.
        for (int i = 0; i < 4 && fastest >= 1900; ++i) {
            Folder folder(10); QTemporaryDir other; QVERIFY(write(other.filePath("o.jpg")));
            auto viewer = std::make_unique<ViewerController>();
            viewer->setBoundaryMode("stop"); viewer->setSortKey("captured");
            viewer->open(folder.path(6)); SETTLE(*viewer);
            keys.state->open = false; keys.state->deaf = true;
            const auto open = qScopeGuard([state = keys.state] { state->open = true; });
            QVERIFY(write(folder.path(10)));
            STEP(*viewer, 1);
            QTRY_COMPARE_WITH_TIMEOUT(keys.state->waiting.load(), 1, kWait); // the listing in the background
            viewer->open(other.filePath("o.jpg"));
            QTRY_COMPARE_WITH_TIMEOUT(keys.state->waiting.load(), 2, kWait); // and the one of the next folder
            QElapsedTimer clock; clock.start();
            viewer.reset();
            fastest = std::min(fastest, clock.elapsed());
            keys.state->open = true;
            QTRY_COMPARE_WITH_TIMEOUT(keys.state->waiting.load(), 0, kWait);
        }
        QVERIFY2(fastest < 1900, qPrintable(QString::number(fastest)));
    }

    // STEP-ONLY-HERE: from here on, what the base doesn't have.
    void everyOrderIsTheOneAFreshListingGives() {
        QRandomGenerator random(7);
        Folder folder(0);
        const auto base = QDateTime::currentDateTime().addDays(-10);
        for (int i = 0; i < 120; ++i) {
            QVERIFY(write(folder.path(i), QByteArray(1 + random.bounded(6), 'x')));
            QVERIFY(setTime(folder.path(i), base.addSecs(random.bounded(8))));
        }
        SlowKeys keys;
        std::error_code error;
        std::vector<Navigator> known, fresh;
        for (const auto key : {SortKey::Name, SortKey::Modified, SortKey::Size, SortKey::Shuffle, SortKey::Captured, SortKey::Dimensions})
            for (const bool descending : {false, true}) for (const auto boundary : {BoundaryMode::Stop, BoundaryMode::LoopFolder}) {
                Navigator nav; nav.setSort({key, descending, 5}); nav.setBoundary(boundary);
                QVERIFY(nav.open(folder.native(60), error));
                known.push_back(nav); fresh.push_back(nav);
            }
        int left = 120;
        for (int round = 0; round < 80; ++round) {
            const int direction = random.bounded(3) ? 1 : -1;
            for (std::size_t i = 0; i < known.size(); ++i) {
                const auto a = known[i].stepKnown(direction), b = fresh[i].step(direction);
                QCOMPARE(a ? text(*a) : QString("end"), b ? text(*b) : QString("end"));
                QCOMPARE(known[i].snapshot().current, fresh[i].snapshot().current);
            }
            for (int gone = 0; gone < 2 && left > 20; ++gone) if (QFile::remove(folder.path(random.bounded(120)))) --left;
        }
        for (auto& nav : known) {
            nav.dropMissingCurrent();
            QVERIFY(nav.adopt(listFolder(nav.snapshot().directory, nav.sort())));
            QCOMPARE(names(nav.snapshot().files), names(SharedFiles(sortedImageFiles(folder.root(), nav.sort()))));
            const int row = nav.snapshot().row;
            if (row >= 0) QCOMPARE(nav.snapshot().files.list()[std::size_t(row)], nav.snapshot().current);
            else QVERIFY(!fs::exists(nav.snapshot().current));
        }
    }
    void theGridHasTheSameOrder() {
        Folder folder(30); Hooks hooks; ViewerController viewer; DirectoryEntryModel grid;
        viewer.setBoundaryMode("stop"); viewer.setSortKey("size"); viewer.open(folder.path(5)); SETTLE(viewer);
        connect(&viewer, &ViewerController::filesInvalidated, &grid, &DirectoryEntryModel::refresh);
        grid.setActive(true); grid.setSort("size", false); grid.setDirectory(folder.dir.path());
        QTRY_COMPARE_WITH_TIMEOUT(grid.rowCount(), 30, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(hooks.reads->load() >= 2, kWait);
        QVERIFY(write(folder.path(30), "xxx")); QVERIFY(QFile::remove(folder.path(2)));
        QVERIFY(write(folder.path(3), QByteArray(50, 'x')));
        const auto rows = [&] { QStringList all; for (int i = 0; i < grid.rowCount(); ++i) all << grid.data(grid.index(i), DirectoryEntryModel::NameRole).toString(); return all; };
        const auto wanted = names(SharedFiles(sortedImageFiles(folder.root(), {SortKey::Size})));
        QTRY_COMPARE_WITH_TIMEOUT(rows(), wanted, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(names(viewer.snapshot().files), wanted, kWait);
    }
    void olderResultsReplaceNothing() {
        Folder folder(5); std::error_code error; Navigator nav; QVERIFY(nav.open(folder.native(2), error));
        const auto early = listFolder(folder.root(), {});
        QVERIFY(QFile::remove(folder.path(3)));
        nav.refresh(); QCOMPARE(nav.snapshot().files.size(), std::size_t(4));
        QVERIFY(!nav.adopt(early)); QCOMPARE(nav.snapshot().files.size(), std::size_t(4));
        QVERIFY(!nav.adopt(listFolder(folder.root(), {SortKey::Size})));               // another order
        QVERIFY(!nav.adopt(listFolder(folder.root() / "none", {})));                   // another folder, and none
        const auto files = nav.snapshot().files;
        QVERIFY(nav.adopt(listFolder(folder.root(), {})));
        QVERIFY(nav.snapshot().files.same(files)); // nothing has changed, so whoever shows the list keeps it
        std::stop_source stop; stop.request_stop();
        QVERIFY(!listFolder(folder.root(), {}, stop.get_token()));
        QVERIFY(listFolder(folder.root() / "none", {})->failed);
    }
    void manyGoneAreOneListing() {
        Folder folder(200); std::error_code error; Navigator nav; nav.setBoundary(BoundaryMode::Stop); QVERIFY(nav.open(folder.native(0), error));
        for (int i = 1; i < 150; ++i) QVERIFY(QFile::remove(folder.path(i)));
        Listings listings;
        QCOMPARE(nav.stepKnown(1), std::optional(folder.native(150)));
        QCOMPARE(listings.take(), 1); QCOMPARE(nav.snapshot().files.size(), std::size_t(51)); QVERIFY(!nav.orderStale());
    }
    void theDeletedPhotoIsOutAndKeepsItsPlace() {
        Folder folder(5); std::error_code error; Navigator nav; nav.setBoundary(BoundaryMode::Stop); QVERIFY(nav.open(folder.native(2), error));
        nav.dropMissingCurrent(); QCOMPARE(nav.snapshot().row, 2);
        QVERIFY(QFile::remove(folder.path(2)));
        nav.dropMissingCurrent(); QCOMPARE(nav.snapshot().row, -1); QCOMPARE(nav.snapshot().files.size(), std::size_t(4)); QVERIFY(nav.orderStale());
        auto back = nav;
        QCOMPARE(nav.stepKnown(1), std::optional(folder.native(3))); QCOMPARE(nav.snapshot().row, 2);
        QCOMPARE(back.stepKnown(-1), std::optional(folder.native(1))); QCOMPARE(back.snapshot().row, 1);
    }
    // A listing returns the other photos, but not the one on screen. That one stays where it was, in every order.
    void aBrokenListingLeavesThePhotoAtItsPlace_data() {
        QTest::addColumn<int>("key"); QTest::addColumn<bool>("descending");
        const std::pair<const char*, SortKey> keys[] = {{"date taken", SortKey::Captured}, {"dimensions", SortKey::Dimensions}, {"size", SortKey::Size}, {"name", SortKey::Name}};
        for (const auto& [text, key] : keys)
            for (const bool descending : {false, true}) QTest::addRow("%s%s", text, descending ? ", reversed" : "") << int(key) << descending;
    }
    void aBrokenListingLeavesThePhotoAtItsPlace() {
#ifndef Q_OS_LINUX
        QSKIP("breaks the reading off on Linux only");
#else
        QFETCH(int, key); QFETCH(bool, descending);
        SortSpec order; order.key = SortKey(key); order.descending = descending;
        SortSpec reversed = order; reversed.descending = !descending;
        // Every key is the photo's number, so all four orders are the same: 1 to 10, or 10 to 1.
        setDefaultSortKeyReader([](const std::vector<fs::path>& files, std::vector<FileMeta>& meta, std::stop_token) {
            for (std::size_t i = 0; i < files.size(); ++i) {
                const int number = std::atoi(files[i].filename().c_str() + 1);
                meta[i].captured = number; meta[i].pixelWidth = std::uint32_t(number + 1); meta[i].pixelHeight = 1;
                meta[i].capturedKnown = meta[i].dimensionsKnown = true;
            }
            return true;
        });
        const auto noReader = qScopeGuard([] { setDefaultSortKeyReader({}); });
        Folder folder(0);
        for (int i = 1; i <= 10; ++i) QVERIFY(write(folder.path(i), QByteArray(i + 1, 'x')));
        const int first = descending ? 10 : 1, before = descending ? 6 : 4, after = descending ? 4 : 6;
        std::error_code error; Navigator start; start.setBoundary(BoundaryMode::Stop); start.setSort(order);
        QVERIFY(start.open(folder.native(first), error)); QCOMPARE(start.snapshot().row, 0);
        Navigator middle = start;
        QVERIFY(middle.open(folder.native(5), error)); QCOMPARE(middle.snapshot().row, descending ? 5 : 4);

        const int added = descending ? 0 : 11; // at the other end
        QVERIFY(write(folder.path(added), QByteArray(added + 1, 'x'))); changeLater(folder);
        struct stat info {}; QCOMPARE(::stat(folder.root().c_str(), &info), 0);
        const auto breakOff = [&](const QByteArray& name) { leftOut = name.constData(); entriesLeft = 1000; brokenFolder = static_cast<unsigned long long>(info.st_ino); };
        const auto whole = qScopeGuard([] { brokenFolder = 0; leftOut = nullptr; });

        const auto firstName = name(first).toLatin1(), fifthName = name(5).toLatin1();
        breakOff(firstName);
        QCOMPARE(start.stepKnown(-1), std::optional<fs::path>()); // the folder still begins here
        QVERIFY(start.order()->failed); QCOMPARE(start.snapshot().files.size(), std::size_t(11));
        QCOMPARE(start.snapshot().current, folder.native(first)); QCOMPARE(start.snapshot().row, 0);

        breakOff(fifthName);
        Navigator other = middle;
        middle.refresh();
        QVERIFY(middle.order()->failed); QCOMPARE(middle.snapshot().files.size(), std::size_t(11));
        QCOMPARE(middle.snapshot().row, descending ? 5 : 4);
        Navigator back = middle;
        QCOMPARE(middle.stepKnown(1), std::optional(folder.native(after))); QCOMPARE(back.stepKnown(-1), std::optional(folder.native(before)));
        // The same when the order is reversed at that moment.
        breakOff(fifthName);
        other.setSort(reversed);
        QVERIFY(other.order()->failed); QCOMPARE(other.snapshot().files.size(), std::size_t(11));
        QCOMPARE(other.snapshot().row, descending ? 5 : 6);
        back = other;
        QCOMPARE(other.stepKnown(1), std::optional(folder.native(before))); QCOMPARE(back.stepKnown(-1), std::optional(folder.native(after)));
#endif
    }
    // The photo could be opened, and then the drive stops answering.
    void aPhotoThatCanNoLongerBeLookedAtOpensInItsFolder() {
#ifndef Q_OS_LINUX
        QSKIP("breaks the reading off on Linux only");
#else
        Folder folder(5); std::error_code error; const auto path = folder.native(3);
        struct stat info {}; QCOMPARE(::stat(folder.root().c_str(), &info), 0);
        entriesLeft = 0; unanswered = path.c_str(); brokenFolder = static_cast<unsigned long long>(info.st_ino);
        const auto whole = qScopeGuard([] { brokenFolder = 0; unanswered = nullptr; });
        Navigator nav; QVERIFY(nav.open(path, error));
        QCOMPARE(nav.snapshot().current, path); QCOMPARE(nav.snapshot().directory, folder.root()); QCOMPARE(nav.snapshot().row, 0);
        QVERIFY(nav.orderStale()); // the rest is still to come
        brokenFolder = 0;
        QVERIFY(nav.adopt(listFolder(folder.root(), {}))); QCOMPARE(nav.snapshot().row, 3); QCOMPARE(nav.snapshot().files.size(), std::size_t(5));
#endif
    }
    void thePauseBeforeTheNextListing() {
        const auto pause = [](int failures, int took) { return int(relistPause(failures, took)); };
        QCOMPARE(pause(0, 0), 0); QCOMPARE(pause(0, 400), 400); QCOMPARE(pause(0, 45000), 45000); // half of the time
        QCOMPARE(pause(0, 300000), 60000);
        const int pauses[] = {500, 1000, 2000, 4000, 8000, 10000, 10000};
        for (int i = 0; i < 7; ++i) QCOMPARE(pause(i + 1, 3), pauses[i]);
        QCOMPARE(pause(1000, 3), 10000);
        QCOMPARE(pause(1, 3000), 3000); QCOMPARE(pause(4, 3000), 4000); // a try that took long counts
        QCOMPARE(pause(1, 45000), 10000); // but the folder is tried again soon
    }
    void aSharedListIsNotCopiedForReading() {
        Folder folder(5); std::error_code error; Navigator nav; QVERIFY(nav.open(folder.native(2), error));
        auto mine = nav.snapshot(); const auto files = mine.files;
        QCOMPARE(mine.files[1], folder.native(1)); QVERIFY(mine.files.same(files)); // also through a snapshot that isn't const
    }
    void aLargeListIsFreedElsewhere() {
        SharedFiles::List many;
        for (int i = 0; i < 20000; ++i) many.emplace_back("a name that is too long to be kept in place " + std::to_string(i));
        auto files = std::make_unique<SharedFiles>(std::move(many));
        const auto before = freedHere;
        files.reset();
        QVERIFY2(freedHere - before < 1000, qPrintable(QString::number(freedHere - before)));
    }
    void copiesShareOneList() {
        std::vector<fs::path> many;
        for (int i = 0; i < 10000; ++i) many.emplace_back("p" + std::to_string(i) + ".jpg");
        NavigationSnapshot first; first.directory = "photos"; first.files = many; first.current = many[7]; first.row = 7;
        const NavigationSnapshot second = first;
        QVERIFY(second.files.same(first.files)); QCOMPARE(&second.files.list(), &std::as_const(first).files.list());
        FilmstripModel strip; QSignalSpy resets(&strip, &QAbstractItemModel::modelReset);
        strip.sync(first); QCOMPARE(strip.count(), 10000); QCOMPARE(strip.currentRow(), 7); QCOMPARE(resets.size(), 1);
        first.current = many[8]; first.row = 8; strip.sync(first);
        QCOMPARE(strip.currentRow(), 8); QCOMPARE(resets.size(), 1);
        NavigationSnapshot equal = first; equal.files = many; equal.row = -1; // the same files in a list of their own
        QVERIFY(!equal.files.same(first.files)); strip.sync(equal);
        QCOMPARE(resets.size(), 1); QCOMPARE(strip.currentRow(), 8);
        first.files.push_back("q.jpg"); // changes only the one that asks
        QCOMPARE(second.files.size(), std::size_t(10000)); QCOMPARE(first.files.size(), std::size_t(10001)); QVERIFY(!second.files.same(first.files));
        // When the list does change, the strip keeps its row and says so again, which has the view centre the photo.
        QSignalSpy centred(&strip, &FilmstripModel::currentRowChanged);
        strip.sync(first); QCOMPARE(resets.size(), 2); QCOMPARE(strip.count(), 10001); QCOMPARE(strip.currentRow(), 8); QCOMPARE(centred.size(), 1);
        // Read from several threads while others come and go.
        std::atomic_int wrong{}; std::vector<std::thread> readers;
        for (int t = 0; t < 4; ++t) readers.emplace_back([&wrong, files = second.files, &many] {
            for (int i = 0; i < 200; ++i) { const SharedFiles mine = files; if (mine.size() != many.size() || mine[std::size_t(i)] != many[std::size_t(i)]) ++wrong; }
        });
        for (auto& reader : readers) reader.join();
        QCOMPARE(wrong.load(), 0);
    }
    void theNavigatorHandsOutOneList() {
        Folder folder(20); Hooks hooks; ViewerController viewer;
        viewer.setBoundaryMode("stop"); viewer.open(folder.path(3)); SETTLE(viewer);
        const auto files = viewer.snapshot().files;
        for (int i = 0; i < 5; ++i) STEP(viewer, 1);
        QVERIFY(viewer.snapshot().files.same(files)); QCOMPARE(viewer.snapshot().row, 8);
    }
    // Note 1 of A2-REVIEW-R3: the last photo that was missing is read before anybody shows the folder.
    void aPartialOrderIsCompletedForWhoeverComesLater() {
        detail::forgetSortKeys(); MetadataKeyCache::instance().clear();
        QTemporaryDir dir; std::vector<fs::path> files; std::vector<FileMeta> meta;
        for (int i = 0; i < 3; ++i) {
            const auto path = dir.filePath(name(i));
            QVERIFY(writeFile(path, jpeg({10 + i, 10}))); files.push_back(fs_watch::native(path));
            const QFileInfo info(path); std::error_code error;
            meta.push_back({std::int64_t(fs::last_write_time(files.back(), error).time_since_epoch().count()), std::uintmax_t(info.size()), true});
        }
        ReadGate gate(false, kFolderKeyFiles, kWait);
        gate.allow(2);
        // The third is still being read when a key press ends the wait. Had it not begun by then, nobody would read it.
        auto first = std::async(std::launch::async, [&] { const SortKeyScope landing; return readSortKeys(files, meta, {}); });
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 3, kWait);
        endSortKeyWait();
        QVERIFY(!first.get());
        gate.open();
        const auto key = fs_watch::key(fs_watch::display(files[2]));
        QTRY_VERIFY_WITH_TIMEOUT(MetadataKeyCache::instance().find(key, meta[2].size, meta[2].modified).has_value(), kWait);
        QThread::msleep(100); // sleep-ok: nothing tells that the reader has ended; without this the test may only miss the case
        int complete = 0;
        SortKeyLease lease(dir.path(), [&] { ++complete; });
        QTRY_COMPARE_WITH_TIMEOUT(complete, 1, kWait);
        QVERIFY(readSortKeys(files, meta, {}));
        QVERIFY(meta[2].dimensionsKnown);
    }
    // STEP-ONLY-HERE: end.

    // For the handoff: GLANCELOT_STEP_MEASURE=<photos>, GLANCELOT_STEP_FOLDER=<where they are or go>, and GLANCELOT_STEP_SLOW=<ms>
    // for a drive that takes that much longer for each listing.
    void measure() {
        const int photos = qEnvironmentVariableIntValue("GLANCELOT_STEP_MEASURE");
        if (!photos) QSKIP("only when asked for");
        const QString folder = qEnvironmentVariable("GLANCELOT_STEP_FOLDER");
        QVERIFY(QDir().mkpath(folder));
        const QDir dir(folder);
        const auto file = [&](int i) { return dir.filePath(QStringLiteral("p%1.jpg").arg(i, 6, 10, QLatin1Char('0'))); };
        if (!QFile::exists(file(photos - 1))) for (int i = 0; i < photos; ++i) QVERIFY(write(file(i)));
        const int slow = qEnvironmentVariableIntValue("GLANCELOT_STEP_SLOW");
        const auto fast = qScopeGuard([] { setDefaultSortKeyReader({}); });
        if (slow) setDefaultSortKeyReader([slow](const auto&, auto&, std::stop_token) { QThread::msleep(slow); return true; }); // sleep-ok: the drive
        Hooks hooks; ViewerController viewer; FilmstripModel strip;
        connect(&viewer, &ViewerController::stateChanged, &strip, [&] { strip.sync(viewer.snapshot()); (void)viewer.currentIndex(); });
        if (slow) viewer.setSortKey("captured");
        viewer.setBoundaryMode("stop"); viewer.open(file(photos / 2));
        QTRY_VERIFY_WITH_TIMEOUT(settled(viewer), 120000);
        const auto idle = [&] { const int before = hooks.reads->load(); return QTest::qWaitFor([&] { return hooks.reads->load() != before; }, 10000); };
        while (idle() && hooks.reads->load() < 4) {}
        QTRY_VERIFY_WITH_TIMEOUT(settled(viewer), 120000);
        Listings listings; std::vector<double> steps; double gui = 0;
        const int reads = hooks.reads->load();
        QElapsedTimer total; total.start();
        for (int i = 0; i < 100 && total.elapsed() < 40000; ++i) {
            QElapsedTimer clock; clock.start();
            if (i / 40 % 2) viewer.previous(); else viewer.next(); // to and fro, so that a small folder never ends
            while (viewer.navigating()) {
                QElapsedTimer turn; turn.start();
                QCoreApplication::processEvents(QEventLoop::AllEvents);
                gui = std::max(gui, turn.nsecsElapsed() / 1e6);
            }
            steps.push_back(clock.nsecsElapsed() / 1e6);
        }
        std::sort(steps.begin(), steps.end());
        qInfo("%d photos, each listing %d ms slower, %d steps: median %.2f ms, p95 %.2f ms, longest %.2f ms; longest turn of the GUI thread %.2f ms; listings %d, folder reads of the watcher %d, at %d of %d",
              photos, slow, int(steps.size()), steps[steps.size() / 2], steps[steps.size() * 95 / 100], steps.back(), gui, listings.take(), hooks.reads->load() - reads,
              viewer.currentIndex(), viewer.fileCount());
    }
};
QTEST_MAIN(StepWithoutListingTests)
#include "step_without_listing_tests.moc"
