// CLOSE-CLEAN-SLOW: the last save of a window that closes. A slow disk or another window's write doesn't make a normal close
// look like a crash; a write that never ends still does, and doesn't hold the process for good. No photos are needed: a
// folder is a position too.
#include "glancelot/recovery_checkpoint.hpp"
#include "glancelot/viewer_controller.hpp"
#include "glancelot/window_slot.hpp"
#include "file_lock.hpp"
#include "recovery_session.hpp"
#include "settings_transaction.hpp"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

using namespace glancelot::recovery;
using glancelot::settings_detail::Stage;

namespace {
constexpr int kWait = 15000;
constexpr auto kSlow = std::chrono::milliseconds(1500); // one write; longer than closing waited before
struct Hooks {
    const glancelot::settings_detail::TransactionHooks* old = glancelot::settings_detail::transactionHooks;
    explicit Hooks(const glancelot::settings_detail::TransactionHooks& hooks) { glancelot::settings_detail::transactionHooks = &hooks; }
    ~Hooks() { glancelot::settings_detail::transactionHooks = old; }
};
} // namespace

class CloseCleanSlowTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config, media;
    std::optional<WindowSlot> slot; // outlives the viewer and is given back after it, as in app/main.cpp
    std::unique_ptr<ViewerController> viewer;

    QJsonObject settings() const {
        QFile file(config->filePath("settings.json"));
        return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
    }
    QString state() const { return settings().value("recovery").toObject().value("windows").toObject().value("1").toObject().value("state").toString(); }
    QString folder() const { return QDir(QDir::fromNativeSeparators(settings().value("windows").toObject().value("1").toObject().value("folder").toString())).dirName(); }
    // A window that has its slot, with the start of its session on disk.
    bool openWindow() {
        slot.emplace(config->path(), 0);
        viewer = std::make_unique<ViewerController>();
        viewer->setWindowClaim(slot->claimIdentity());
        return slot->number() == 1 && QTest::qWaitFor([&] { return state() == "dirty"; }, kWait);
    }
    bool visit(const QString& name) {
        viewer->navigateDirectory(media->filePath(name));
        return QTest::qWaitFor([&] { return !viewer->directoryPending(); }, kWait) && viewer->directoryError().isEmpty();
    }
    qint64 closeWindow() { QElapsedTimer timer; timer.start(); viewer.reset(); const auto took = timer.elapsed(); slot.reset(); return took; }
private slots:
    void init() {
        config = std::make_unique<QTemporaryDir>(); media = std::make_unique<QTemporaryDir>();
        QVERIFY(config->isValid() && media->isValid());
        for (const auto* name : {"first", "second"}) QVERIFY(QDir(media->path()).mkdir(name));
        qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8());
    }
    void cleanup() { viewer.reset(); slot.reset(); qunsetenv("GLANCELOT_CONFIG_DIR"); }

    // Three writes are due: the one that runs, the newest position, and the mark of a normal close.
    void slowWritesStillEndClean() {
        const auto slow = std::make_shared<std::atomic_bool>(false), writing = std::make_shared<std::atomic_bool>(false);
        glancelot::settings_detail::TransactionHooks hooks;
        hooks.observe = [slow, writing](Stage stage) {
            if (stage != Stage::BeforeReplace || !*slow) return;
            *writing = true; std::this_thread::sleep_for(kSlow); // sleep-ok: a slow disk
        };
        Hooks installed(hooks);
        QVERIFY(openWindow()); *slow = true;
        QVERIFY(visit("first")); viewer->flushWindowPosition();
        QTRY_VERIFY_WITH_TIMEOUT(writing->load(), kWait);
        QVERIFY(visit("second"));
        closeWindow();
        QCOMPARE(state(), QString("clean")); QCOMPARE(folder(), QString("second"));
    }
    // Another window writes the same file while this one closes.
    void anotherWindowsWriteIsWaitedFor() {
        QVERIFY(openWindow()); QVERIFY(visit("first"));
        std::mutex mutex; std::condition_variable changed; bool ready = false, held = false;
        std::jthread other([&] {
            FileLock lock(config->filePath("settings.json.lock")); const bool got = lock.acquire(kWait);
            { std::lock_guard guard(mutex); held = got; ready = true; changed.notify_all(); }
            std::this_thread::sleep_for(kSlow); // sleep-ok: the other window's write takes this long
        });
        { std::unique_lock guard(mutex); changed.wait(guard, [&] { return ready; }); QVERIFY(held); }
        closeWindow();
        QCOMPARE(state(), QString("clean")); QCOMPARE(folder(), QString("first"));
    }
    // A position that could not be saved while the window was open gets one more chance when it closes.
    void aRefusedPositionIsSavedOnClose() {
        QVERIFY(openWindow());
        {
            FileLock lock(config->filePath("settings.json.lock")); QVERIFY(lock.acquire(kWait));
            QVERIFY(visit("first")); viewer->flushWindowPosition();
            QTRY_VERIFY_WITH_TIMEOUT(viewer->status().startsWith("This browsing position could not be saved"), kWait);
        }
        closeWindow();
        QCOMPARE(state(), QString("clean")); QCOMPARE(folder(), QString("first"));
    }
    // A write that hangs: closing ends all the same, and the next start is told. The write that comes back later, when the
    // slot is no longer this window's, doesn't turn that into a normal close.
    void aHangingWriteEndsTheWaitAndStaysACrash() {
        struct Gate { std::mutex mutex; std::condition_variable changed; bool open = false; std::atomic_bool armed{false}, entered{false}; };
        const auto gate = std::make_shared<Gate>();
        glancelot::settings_detail::TransactionHooks hooks;
        hooks.observe = [gate](Stage stage) {
            if (stage != Stage::BeforeReplace || !gate->armed) return;
            std::unique_lock lock(gate->mutex); gate->entered = true; gate->changed.wait(lock, [&] { return gate->open; });
        };
        const auto release = [&gate] { std::lock_guard lock(gate->mutex); gate->open = true; gate->changed.notify_all(); };
        const auto releaseAnyway = qScopeGuard(release);
        qint64 took = 0;
        {
            Hooks installed(hooks);
            QVERIFY(openWindow()); gate->armed = true;
            QVERIFY(visit("first")); viewer->flushWindowPosition();
            QTRY_VERIFY_WITH_TIMEOUT(gate->entered.load(), kWait);
            took = closeWindow();
        }
        QVERIFY2(took < Session::FinalCloseMs + 10000, qPrintable(QString("closing took %1 ms").arg(took)));
        hooks.observe = nullptr; release();
        QTRY_VERIFY_WITH_TIMEOUT(gate.use_count() == 1, kWait); // the save's thread has ended and dropped its hooks
        // The hanging write kept the list of windows locked, so this window is still on it. The next start drops a window whose
        // process is gone; this process is still here, so take it off by hand.
        QVERIFY(QFile::remove(config->filePath("sessions.json")));
        WindowSlot next(config->path(), 0); QCOMPARE(next.number(), 1);
        const auto begun = beginWindow(next.claimIdentity());
        QCOMPARE(begun.status.code, Code::Committed); QVERIFY(begun.previous.priorDirty);
    }
    // A full disk: a second of attempts, more than while the window is open, and not the whole time that closing may take.
    void failingWritesAreGivenUpBeforeTheLimit() {
        const auto failing = std::make_shared<std::atomic_bool>(false); const auto attempts = std::make_shared<std::atomic_int>(0);
        glancelot::settings_detail::TransactionHooks hooks;
        hooks.fail = [failing, attempts](Stage stage) { if (stage != Stage::BeforeReplace || !*failing) return false; ++*attempts; return true; };
        Hooks installed(hooks);
        QVERIFY(openWindow()); *failing = true;
        QVERIFY(visit("first"));
        const auto took = closeWindow();
        // 21 in one go, or 9 more when the save began while the window was still open.
        QVERIFY2(*attempts > 9 && *attempts <= 30, qPrintable(QString("%1 attempts").arg(attempts->load())));
        QVERIFY2(took < Session::FinalCloseMs, qPrintable(QString("closing took %1 ms").arg(took)));
    }
};
QTEST_MAIN(CloseCleanSlowTests)
#include "close_clean_slow_tests.moc"
