// E4 (F061, NAV-08): a photo, a folder or a drive that can't be opened, through the shipped Main.qml with the real decoder. The person
// sees what happened for as long as it's true, with the next step at hand, and the window never waits for a drive. Everything happens
// in folders that are made here. With GLANCELOT_RECOVERY_SHOTS set, pictures go to the log as text.
#include "main_thread_warnings.hpp"
#include "ui_test_support.hpp"
#include "culling_controller.hpp"
#include "drive_look.hpp"
#include "folder_history_wiring.hpp"
#include "fs_monitor.hpp"
#include "glancelot/capability_model.hpp"
#include "glancelot/folder_history.hpp"
#include "glancelot/settings_file.hpp"
#include "recovery_ux.hpp"
#include <QAccessible>
#include <QBuffer>
#include <QFile>
#include <QJsonObject>
#include <QSignalSpy>
#include <QThread>
#include <QTimer>
#include <atomic>
#include <cstdio>
#include <functional>
#include <memory>
#include <utility>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace glancelot;

namespace {
constexpr int kWait = 20000;

struct Folder { // p1.png and p3.png open, p2.png doesn't
    QTemporaryDir dir;
    QString root;
    explicit Folder(const QString& below = "photos") : root(dir.filePath(below)) {
        QDir().mkpath(root); good("p1.png", Qt::red); spoil("p2.png"); good("p3.png", Qt::blue);
    }
    QString path(const QString& name) const { return root + '/' + name; }
    bool good(const QString& name, Qt::GlobalColor color = Qt::green) const { QImage image(640, 480, QImage::Format_RGB32); image.fill(color); return image.save(path(name), "PNG"); }
    bool spoil(const QString& name) const { QFile file(path(name)); return file.open(QIODevice::WriteOnly) && file.write("this is no photo, whatever its name says") > 0; }
};
// Holds every question to a drive until it is let go, or only those about what is below `below`.
struct Hold {
    struct State { std::atomic_bool held{true}; std::atomic_int asked{0}, onGui{0}, inside{0}; };
    std::shared_ptr<State> state = std::make_shared<State>();
    explicit Hold(const QString& below = {}) {
        drive_look::testHook = [state = state, below, gui = QThread::currentThread()](const QString& path) {
            if (QThread::currentThread() == gui) { ++state->onGui; return; } // it would never end
            if (!QDir::fromNativeSeparators(path).startsWith(below)) return;
            ++state->inside; ++state->asked;
            while (state->held) QThread::msleep(2); // sleep-ok: a drive that doesn't answer, on its own thread
            --state->inside;
        };
    }
    void release() const { state->held = false; }
    ~Hold() { release(); (void)QTest::qWaitFor([&] { return state->inside == 0; }, kWait); drive_look::testHook = nullptr; }
};
struct App : Harness {
    CapabilityModel capabilities;
    App() { engine.rootContext()->setContextProperty("capabilities", &capabilities); folder_history_wiring::follow(viewer, history); } // as app/main.cpp joins them
    ~App() { engine.rootContext()->setContextProperty("capabilities", static_cast<QObject*>(nullptr)); }
};
QQuickItem* item(Harness& h, const QString& name) { return named(h.window, name); }
bool shown(Harness& h, const QString& name) { auto* found = item(h, name); return found && found->isVisible(); }
QString textOf(Harness& h, const QString& name) { auto* found = item(h, name); return found ? found->property("text").toString() : QString("(not there)"); }
// Where `place` says that something is, once the window has laid it out and it has come to rest. (-1, -1) if that doesn't happen.
QPoint atRest(Harness& h, const std::function<QPoint()>& place) {
    QPoint last(-1, -1);
    const bool still = QTest::qWaitFor([&] { h.window->grabWindow(); const QPoint now = place(); return std::exchange(last, now) == now && now.x() >= 0; }, kWait);
    return still ? last : QPoint(-1, -1);
}
void press(Harness& h, const QString& name) { QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, atRest(h, [&] { return sceneCenter(item(h, name)); })); }
// The grid has listed its folder and placed its cursor. Until then it would undo what a test picks.
bool gridAtRest(Harness& h) { return !h.viewer.loading() && !h.viewer.navigating() && !h.fileGrid.loading() && !item(h, "photoGrid")->property("placeCursor").toBool(); }
QString slashes(const QString& folder) { return QDir::fromNativeSeparators(folder); } // without a photo, a folder has the system's separators
bool opened(Harness& h, const QString& path) {
    return QTest::qWaitFor([&] { return h.viewer.isCurrentImage(path) && h.viewer.imageReady() && !h.viewer.loading() && !h.viewer.navigating(); }, kWait);
}
bool failed(Harness& h, const QString& path) {
    return QTest::qWaitFor([&] { return QFileInfo(h.viewer.filePath()) == QFileInfo(path) && !h.viewer.loading() && !h.viewer.imageReady() && !h.viewer.navigating() && shown(h, "previewState"); }, kWait);
}
QString buttons(Harness& h) { // what is offered, in order; the first choice has a star
    QStringList found;
    for (const char* name : {"recoveryRetry", "recoverySkip", "recoveryFolder", "recoveryOpen", "lostFolderRetry", "emptyStateAction", "emptyStateOpen"})
        if (shown(h, name)) found << textOf(h, name) + (item(h, name)->property("variant").toString() == "primary" ? "*" : "");
    return found.join(", ");
}
QString focused(Harness& h) { auto* at = h.window->activeFocusItem(); return at ? at->objectName() : QString(); }
QRectF place(QQuickItem* what) { return what->mapRectToScene(QRectF(0, 0, what->width(), what->height())); }
void shot(Harness& h, const QString& name) {
    if (qEnvironmentVariableIsEmpty("GLANCELOT_RECOVERY_SHOTS")) return;
    QTest::qWait(300); // sleep-ok: only for pictures, past the colour transitions
    QByteArray png; QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly); h.window->grabWindow().save(&buffer, "PNG");
    const QByteArray text = png.toBase64();
    std::printf("\nSHOT %s\n", qPrintable(name));
    for (qsizetype i = 0; i < text.size(); i += 3000) std::printf("PNG:%s\n", text.mid(i, 3000).constData());
    std::printf("SHOTEND\n"); std::fflush(stdout);
}
// Where the view stands, in every place that says so. They have to agree.
QString stands(Harness& h) {
    const auto leaf = [](const QString& folder) { return folder.isEmpty() ? QString("-") : QFileInfo(QDir::fromNativeSeparators(folder)).fileName(); };
    return QString("photo %1/%2, back %3 (%4), forward %5 (%6), history %7, path bar %8, tree %9, grid %10")
        .arg(leaf(h.viewer.directory()), h.viewer.fileName(), leaf(h.history.backDirectory())).arg(h.history.backCount()).arg(leaf(h.history.forwardDirectory())).arg(h.history.forwardCount())
        .arg(leaf(h.history.currentDirectory()), leaf(textOf(h, "folderAddress")), leaf(h.folders.pathAt(h.folders.currentRow())), leaf(h.fileGrid.directory()));
}
QString standing(const QString& folder, const QString& photo, const QString& back, int backs, const QString& forward, int forwards) {
    return QString("photo %1/%2, back %3 (%4), forward %5 (%6), history %1, path bar %1, tree %1, grid %1").arg(folder, photo, back).arg(backs).arg(forward).arg(forwards);
}
#define STANDS(...) do { const QString want = standing(__VA_ARGS__); QTRY_VERIFY2_WITH_TIMEOUT(stands(h) == want, qPrintable("is: " + stands(h) + "\nnot: " + want), kWait); } while (false)
// The drive answers at last. What comes of it must not change anything.
bool answersTooLate(const Hold& hold) {
    hold.release();
    if (!QTest::qWaitFor([&] { return hold.state->inside == 0; }, kWait)) return false;
    QTest::qWait(400); // sleep-ok: nothing may happen now
    return true;
}
// Two drives, `one` and `two` below `root`, and whether each of them answers. For as long as it lives.
struct Drives {
    struct State { std::atomic_bool held[2]{false, false}; std::atomic_int asked[2]{0, 0}, inside{0}; };
    std::shared_ptr<State> state = std::make_shared<State>();
    explicit Drives(const QString& root) {
        drive_look::testHook = [state = state, root](const QString& path) {
            const QString at = QDir::fromNativeSeparators(path);
            const int drive = at.startsWith(root + "/one/") ? 0 : at.startsWith(root + "/two/") ? 1 : -1;
            if (drive < 0) return;
            ++state->inside; ++state->asked[drive];
            while (state->held[drive]) QThread::msleep(1); // sleep-ok: a drive that doesn't answer, on its own thread
            --state->inside;
        };
    }
    void hold() const { for (int i : {0, 1}) { state->asked[i] = 0; state->held[i] = true; } }
    void answer(int drive) const { state->held[drive] = false; }
    bool quiet() const { answer(0); answer(1); return QTest::qWaitFor([&] { return state->inside == 0; }, kWait); }
    ~Drives() { (void)quiet(); drive_look::testHook = nullptr; }
};
// Empty when all that is shown can be read and pressed: inside the photo pane, clear of the bars and of each other.
QString layoutProblem(Harness& h, bool both) {
    QList<std::pair<QString, QRectF>> places;
    const QRectF window(0, 0, h.window->width(), h.window->height());
    for (const char* name : {"previewStateTitle", "previewStateDetail", "recoveryRetry", "recoverySkip", "recoveryFolder", "recoveryOpen", "lostFolderNotice", "lostFolderRetry",
                             "tabUnavailableTitle", "tabUnavailableFolder", "emptyStateReason", "emptyStateAction", "emptyStateOpen", "emptyStateHint"}) {
        if (!shown(h, name)) continue;
        auto* what = item(h, name); const QRectF box = place(what);
        if (box.width() < 8 || box.height() < 8) return QString("%1 has no room").arg(name);
        if (!window.adjusted(-1, -1, 1, 1).contains(box)) return QString("%1 leaves the window").arg(name);
        if (what->property("contentHeight").isValid() && what->height() + 0.5 < what->property("contentHeight").toReal()) return QString("%1 is cut off").arg(name);
        for (const auto& [other, taken] : places) if (other == "lostFolderNotice" && QString(name) == "lostFolderRetry") continue; else if (const QRectF shared = taken.intersected(box); shared.width() > 1 && shared.height() > 1) return QString("%1 lies over %2").arg(name, other);
        if (!both) for (const char* bar : {"topBar", "filmstripList", "cullingBar"}) if (shown(h, bar)) if (const QRectF shared = place(item(h, bar)).intersected(box); shared.width() > 1 && shared.height() > 1) return QString("%1 is under %2").arg(name, bar);
        QList<QQuickItem*> pending{what};
        while (!pending.isEmpty()) {
            auto* at = pending.takeFirst(); pending << at->childItems();
            if (QString(name).contains("Title") || QString(name) == "tabUnavailableFolder" || !at->isVisible()) continue; // a long name or path may be shortened
            if (at->property("truncated").toBool()) return QString("%1 is shortened: %2").arg(name, at->property("text").toString());
        }
        places.append({name, box});
    }
    return places.isEmpty() ? "nothing is shown" : QString();
}
} // namespace

class RecoveryUxUiTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config, rest;
    std::unique_ptr<App> app;
    fs_watch::ControllerTestHooks hooks;
    bool deferred{};                                                            // the watcher's news isn't acted on
    std::shared_ptr<std::atomic_bool> away = std::make_shared<std::atomic_bool>(false); // no folder can be read by the watcher
    std::shared_ptr<std::atomic_bool> listings = std::make_shared<std::atomic_bool>(false); // true: no folder is listed until it is false again
    QString mode;

    bool start(const Folder& folder, const QString& first = "p1.png") { app->viewer.open(folder.path(first)); return opened(*app, folder.path(first)) && QTest::qWaitFor([&] { return app->viewer.fileCount() >= 1; }, kWait); }
private slots:
    void initTestCase() {
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        QAccessible::setActive(true);
        config = std::make_unique<QTemporaryDir>(); rest = std::make_unique<QTemporaryDir>(); QVERIFY(config->isValid() && rest->isValid());
        QVERIFY(QDir(rest->path()).mkdir("Nothing yet"));
        qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8());
        hooks.deferReconciliation = [this] { return deferred; };
        hooks.options.read = [away = away](const QString& path, std::stop_token stop) {
            if (!*away) return fs_watch::snapshot(path, stop);
            fs_watch::Snapshot nothing; nothing.directory = path; return nothing;
        };
        hooks.beforeNavigation = [listings = listings] { while (*listings) QThread::msleep(1); }; // sleep-ok: a drive that takes its time, on its own thread
        fs_watch::controllerTestHooks = &hooks;
        app = std::make_unique<App>(); QVERIFY(app->window); QVERIFY(activate(*app));
        mode = app->theme.property("mode").toString();
    }
    void init() {
        failOnMainThreadWarning(QRegularExpression("\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign)|(Main|RecoveryState)\\.qml:.*[Bb]inding loop"));
        App& h = *app; deferred = false; *away = false;
        h.window->resize(1180, 780); h.viewer.setTextScale(1); h.viewer.setHighContrast(false); h.theme.setMode(mode); h.viewer.setFilmstripVisible(true); h.viewer.setBoundaryMode("stop");
        while (h.viewer.tabs().size() > 1) QVERIFY(h.viewer.closeTab(0));
        h.viewer.trigger("view-preview"); h.viewer.navigateDirectory(rest->filePath("Nothing yet"));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.filePath().isEmpty() && !h.viewer.navigating() && !h.viewer.directoryPending() && h.viewer.directory().endsWith("Nothing yet"), kWait);
        QVERIFY(activate(h)); focusCanvas(h);
    }
    void cleanupTestCase() { app.reset(); fs_watch::controllerTestHooks = nullptr; }

    void aFailedOpenStaysAndItsButtonsAct() {
        App& h = *app; Folder folder; QVERIFY(start(folder)); deferred = true;
        h.viewer.open(folder.path("p2.png")); QVERIFY(failed(h, folder.path("p2.png")));
        QTRY_COMPARE_WITH_TIMEOUT(buttons(h), QString("Try again, Skip*, Open folder"), kWait); // the file itself is damaged, so going on comes first
        const QString reason = textOf(h, "previewStateDetail"); QVERIFY(!reason.isEmpty());
        QTest::qWait(5000); // sleep-ok: the message has to last
        QVERIFY(shown(h, "previewState")); QCOMPARE(textOf(h, "previewStateTitle"), QString("p2.png")); QCOMPARE(textOf(h, "previewStateDetail"), reason);
        QCOMPARE(buttons(h), QString("Try again, Skip*, Open folder")); QCOMPARE(focused(h), QString("canvas"));
        // The screen reader hears the photo's name and the reason once.
        int said = 0;
        QList<QQuickItem*> pending{h.window->contentItem()};
        while (!pending.isEmpty()) {
            auto* at = pending.takeFirst(); if (!at->isVisible()) continue; pending << at->childItems();
            if (auto* access = QAccessible::queryAccessibleInterface(at); access && access->role() == QAccessible::AlertMessage && access->text(QAccessible::Name).contains(reason)) ++said;
        }
        QCOMPARE(said, 1);
        // Retry. The message stays while the photo is read again.
        press(h, "recoveryRetry"); QVERIFY(h.viewer.loading()); QVERIFY(shown(h, "previewState")); QCOMPARE(textOf(h, "recoveryRetry"), QString("Trying again…"));
        QVERIFY(failed(h, folder.path("p2.png"))); QCOMPARE(textOf(h, "previewStateDetail"), reason); QTRY_COMPARE_WITH_TIMEOUT(buttons(h), QString("Try again, Skip*, Open folder"), kWait);
        QVERIFY(folder.good("p2.png")); // what the watcher sees is held back, so only the button can find it
        press(h, "recoveryRetry"); QVERIFY(opened(h, folder.path("p2.png"))); QVERIFY(!shown(h, "recoveryRetry")); QVERIFY(!shown(h, "previewState"));
        QTRY_COMPARE_WITH_TIMEOUT(focused(h), QString("canvas"), 10000);
        // Skip.
        QVERIFY(folder.spoil("p2.png")); h.viewer.open(folder.path("p2.png")); QVERIFY(failed(h, folder.path("p2.png"))); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "recoverySkip"), kWait);
        press(h, "recoverySkip"); QVERIFY(opened(h, folder.path("p3.png")));
        // Open folder.
        h.viewer.open(folder.path("p2.png")); QVERIFY(failed(h, folder.path("p2.png"))); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "recoveryFolder"), kWait);
        press(h, "recoveryFolder"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode"), 10000); QVERIFY(!shown(h, "recoveryRetry"));
    }
    void skipGoesWhereAPhotoIs() {
        App& h = *app; Folder folder; QVERIFY(QFile::remove(folder.path("p3.png"))); QVERIFY(start(folder));
        h.viewer.open(folder.path("p2.png")); QVERIFY(failed(h, folder.path("p2.png")));
        QTRY_COMPARE_WITH_TIMEOUT(buttons(h), QString("Try again, Previous photo*, Open folder"), kWait);
        press(h, "recoverySkip"); QVERIFY(opened(h, folder.path("p1.png")));
        Folder alone; QVERIFY(QFile::remove(alone.path("p1.png")) && QFile::remove(alone.path("p3.png")));
        h.viewer.open(alone.path("p2.png")); QVERIFY(failed(h, alone.path("p2.png")));
        QTRY_COMPARE_WITH_TIMEOUT(buttons(h), QString("Try again*, Open folder"), kWait);
    }
    void aMissingDecoderNamesTheFormat() {
        App& h = *app; Folder folder; QVERIFY(QFile::rename(folder.path("p2.png"), folder.path("p2.webp"))); QVERIFY(start(folder));
        static quint64 revision = 0;
        const auto say = [&](Support support) {
            CapabilityItem webp; webp.id = "decoder.webp.still"; webp.support = support; webp.evidence = Evidence::RuntimeProbe; webp.label = "WebP";
            return h.capabilities.apply({CapabilitySection::Decoder, {}, ++revision, {webp}});
        };
        QVERIFY(say(Support::Supported));
        h.viewer.open(folder.path("p2.webp")); QVERIFY(failed(h, folder.path("p2.webp")));
        QVERIFY2(!textOf(h, "previewStateDetail").contains("WebP photos"), qPrintable(textOf(h, "previewStateDetail"))); // it can read them, so it's the file
        QVERIFY(say(Support::Unsupported));
        QTRY_VERIFY2_WITH_TIMEOUT(textOf(h, "previewStateDetail").startsWith("This copy of Glancelot can't open WebP photos"), qPrintable(textOf(h, "previewStateDetail")), 10000);
        QCOMPARE(buttons(h), QString("Try again, Skip*, Open folder")); shot(h, "missing-codec");
        h.viewer.open(folder.path("p1.png")); QVERIFY(opened(h, folder.path("p1.png"))); QVERIFY(say(Support::Supported));
    }
    void theStartNeverWaitsForTheDrive() {
        Folder folder, other; const QString image = folder.path("p1.png");
        QVERIFY(updateSettings([&](QJsonObject& root) { root["windows"] = QJsonObject{{"9", QJsonObject{{"folder", folder.root}, {"image", image}}}}; }).ok());
        App h; QVERIFY(h.window); h.window->resize(540, 360); QVERIFY(activate(h)); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "emptyState"), kWait);
        Hold hold;
        QElapsedTimer clock; qint64 last = 0, longest = 0; QTimer beat; beat.setTimerType(Qt::PreciseTimer);
        connect(&beat, &QTimer::timeout, this, [&] { const qint64 now = clock.elapsed(); longest = std::max(longest, now - last); last = now; });
        clock.start(); beat.start(1);
        h.viewer.setWindowSlot(9); h.viewer.restoreWindow();
        QTRY_COMPARE_WITH_TIMEOUT(hold.state->asked.load(), 1, kWait); // it has been asked, and doesn't answer
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "tabUnavailableTitle"), kWait);
        beat.stop();
        // No question to a drive came from the thread of the window, so none of them can hold it up. How long it took to draw says more
        // about the machine, so that is only noted.
        QCOMPARE(hold.state->onGui.load(), 0); qInfo("longest gap %lld ms", static_cast<long long>(longest));
        h.viewer.next(); h.viewer.previous(); QVERIFY(shown(h, "tabUnavailableTitle")); // there is nothing to step from yet
        QCOMPARE(textOf(h, "tabUnavailableTitle"), QString("Opening photos…")); QCOMPARE(textOf(h, "emptyStateReason"), QString("Glancelot is still waiting for its drive to answer."));
        QVERIFY(shown(h, "emptyStateAction")); shot(h, "waiting-540");
        // Another photo opens, with its folder, while the drive still hasn't answered.
        h.viewer.open(other.path("p1.png")); QVERIFY(opened(h, other.path("p1.png"))); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        QVERIFY(hold.state->held); QVERIFY(answersTooLate(hold));
        QVERIFY(h.viewer.isCurrentImage(other.path("p1.png"))); QVERIFY(h.viewer.imageReady()); QCOMPARE(h.viewer.fileCount(), 3); QVERIFY(!shown(h, "emptyState"));
        h.viewer.next(); QVERIFY(failed(h, other.path("p2.png")));
    }
    void theStartOpensThePhotoOnceTheDriveAnswers() {
        Folder folder;
        QVERIFY(updateSettings([&](QJsonObject& root) { root["windows"] = QJsonObject{{"9", QJsonObject{{"folder", folder.root}, {"image", folder.path("p3.png")}}}}; }).ok());
        App h; QVERIFY(h.window); QVERIFY(activate(h)); Hold hold; h.viewer.setWindowSlot(9); h.viewer.restoreWindow();
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "tabUnavailableTitle"), kWait); hold.release();
        QVERIFY(opened(h, folder.path("p3.png"))); QTRY_VERIFY_WITH_TIMEOUT(!shown(h, "emptyState"), 10000); QTRY_COMPARE_WITH_TIMEOUT(focused(h), QString("canvas"), 10000);
    }
    void aLastFolderThatIsGoneCanBeRetried() {
        Folder folder("share/photos");
        QVERIFY(updateSettings([&](QJsonObject& root) { root["windows"] = QJsonObject{{"9", QJsonObject{{"folder", folder.root}, {"image", folder.path("p1.png")}}}}; }).ok());
        QVERIFY(QDir(folder.dir.path()).rename("share", "share-away"));
        App h; QVERIFY(h.window); QVERIFY(activate(h)); h.viewer.setWindowSlot(9); h.viewer.restoreWindow();
        QTRY_COMPARE_WITH_TIMEOUT(buttons(h), QString("Retry*, Open a photo"), kWait); QCOMPARE(textOf(h, "tabUnavailableTitle"), QString("photos is unavailable")); shot(h, "last-folder-gone");
        press(h, "emptyStateAction"); QTRY_COMPARE_WITH_TIMEOUT(buttons(h), QString("Retry*, Open a photo"), kWait);
        QVERIFY(QDir(folder.dir.path()).rename("share-away", "share"));
        press(h, "emptyStateAction"); QVERIFY(opened(h, folder.path("p1.png")));
    }
    void aShareThatGoesAwayIsNotTheFilesFault_data() {
        QTest::addColumn<bool>("press"); QTest::newRow("Retry") << true; QTest::newRow("by itself") << false;
    }
    void aShareThatGoesAwayIsNotTheFilesFault() {
        QFETCH(bool, press); App& h = *app; Folder folder("share/photos"); QVERIFY(start(folder)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        if (!QDir(folder.dir.path()).rename("share", "share-away")) QSKIP("This system keeps a folder that is watched in its place");
        h.viewer.open(folder.path("p3.png")); QVERIFY(failed(h, folder.path("p3.png")));
        QTRY_VERIFY2_WITH_TIMEOUT(textOf(h, "previewStateDetail").startsWith("Glancelot can't reach the folder of this photo."), qPrintable(textOf(h, "previewStateDetail")), 40000);
        QTRY_COMPARE_WITH_TIMEOUT(buttons(h), QString("Try again*, Open a photo"), kWait);
        if (press) {
            ::press(h, "recoveryRetry"); QVERIFY(h.viewer.loading()); QVERIFY(failed(h, folder.path("p3.png"))); // still away
            QTRY_COMPARE_WITH_TIMEOUT(buttons(h), QString("Try again*, Open a photo"), 40000); shot(h, "share-away");
        }
        QVERIFY(QDir(folder.dir.path()).rename("share-away", "share"));
        if (press && !h.viewer.imageReady()) ::press(h, "recoveryRetry");
        QVERIFY(QTest::qWaitFor([&] { return h.viewer.imageReady() && h.viewer.isCurrentImage(folder.path("p3.png")); }, press ? kWait : 45000));
        QTRY_VERIFY_WITH_TIMEOUT(!shown(h, "recoveryRetry") && !shown(h, "previewState"), 10000);
    }
    void aPhotoStaysWhenItsFolderIsLost() {
        App& h = *app; Folder folder; QVERIFY(start(folder)); *away = true;
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "lostFolderNotice"), 45000);
        QVERIFY(h.viewer.imageReady()); QVERIFY(!h.canvas()->image().isNull()); QCOMPARE(buttons(h), QString("Try again")); QCOMPARE(focused(h), QString("canvas"));
        QVERIFY(textOf(h, "lostFolderText").startsWith("This folder can't be reached.")); shot(h, "lost-notice");
        QTest::keyClick(h.window, Qt::Key_Tab); QTRY_COMPARE_WITH_TIMEOUT(focused(h), QString("lostFolderRetry"), 10000);
        *away = false; sendKey(h.window, Qt::Key_Space, false);
        QTRY_VERIFY_WITH_TIMEOUT(!shown(h, "lostFolderNotice"), 45000); QVERIFY(opened(h, folder.path("p1.png"))); // which is read again, as with F5
        QTRY_COMPARE_WITH_TIMEOUT(focused(h), QString("canvas"), 10000);
    }
    // LOST-FOLDER-STATUS: a step finds no folder any more, so there is no list either, and the photo stays.
    void aPhotoWithoutItsListKeepsItsDetails() {
        App& h = *app; Folder folder("share/photos"); QVERIFY(start(folder)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        QMetaObject::invokeMethod(h.window, "wakeHud"); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "photoCounter"), 10000); // it has a place in the bar
        deferred = true; // only the step finds out, and not the watcher before it
        if (!QDir(folder.dir.path()).rename("share", "share-away")) QSKIP("This system keeps a folder that is watched in its place");
        h.viewer.next(); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 0, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "lostFolderNotice"), 45000); QVERIFY(h.viewer.imageReady()); QVERIFY(!h.canvas()->image().isNull());
        const auto inTheBar = [&] { QMetaObject::invokeMethod(h.window, "wakeHud"); return shown(h, "photoSize") && !shown(h, "photoCounter"); };
        QTRY_VERIFY_WITH_TIMEOUT(inTheBar(), 10000); shot(h, "lost-status");
        h.viewer.setMetadataVisible(true); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "metadataHud") && shown(h, "metadataOverview") && shown(h, "metadataAll"), 10000);
        h.viewer.setMetadataVisible(false); QTRY_VERIFY_WITH_TIMEOUT(!shown(h, "metadataHud"), 10000);
        QVERIFY(QDir(folder.dir.path()).rename("share-away", "share"));
    }
    void anEmptyFolderSaysItsName() {
        App& h = *app; QVERIFY(shown(h, "emptyState")); // where each case begins
        QCOMPARE(textOf(h, "tabUnavailableTitle"), QString("Nothing yet")); QCOMPARE(textOf(h, "emptyStateReason"), QString("There are no photos in this folder."));
        QCOMPARE(buttons(h), QString("Open folder*, Open a photo")); QVERIFY(!shown(h, "emptyStateHint"));
        item(h, "emptyStateAction")->forceActiveFocus(Qt::TabFocusReason); QCOMPARE(focused(h), QString("emptyStateAction"));
        for (int i = 0; i < 3; ++i) sendKey(h.window, Qt::Key_Space, true); // a held key presses nothing
        QCoreApplication::processEvents(); QVERIFY(!flag(h, "gridMode"));
        QTest::keyClick(h.window, Qt::Key_Space); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode"), 10000);
        h.viewer.trigger("view-preview"); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "emptyStateAction"), 10000);
        press(h, "emptyStateAction"); QTRY_VERIFY2_WITH_TIMEOUT(flag(h, "gridMode"), qPrintable(focused(h) + ' ' + buttons(h)), 10000);
    }
    void aFolderWithOnlyHiddenPhotosSaysSo() { // once, and where the folder's name is
        App& h = *app; QTemporaryDir dir; const QString folder = dir.filePath("Veiled"); QVERIFY(QDir().mkpath(folder));
        QImage image(64, 48, QImage::Format_RGB32); image.fill(Qt::red); const QString photo = folder + "/.p1.png"; QVERIFY(image.save(photo, "PNG"));
#ifdef Q_OS_WIN
        QVERIFY(SetFileAttributesW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(photo).utf16()), FILE_ATTRIBUTE_HIDDEN));
#endif
        h.viewer.navigateDirectory(folder);
        QTRY_VERIFY2_WITH_TIMEOUT(textOf(h, "emptyStateReason").startsWith("There are only hidden photos in this folder."), qPrintable(textOf(h, "emptyStateReason") + " / " + h.viewer.status()), kWait);
        QCOMPARE(textOf(h, "tabUnavailableTitle"), QString("Veiled")); QMetaObject::invokeMethod(h.window, "wakeHud"); QVERIFY(flag(h, "hudVisible")); QVERIFY(!shown(h, "statusToast"));
        // Also when something else has been said since. Another empty folder has none.
        h.viewer.setSortDescending(!h.viewer.sortDescending()); const auto back = qScopeGuard([&] { h.viewer.setSortDescending(!h.viewer.sortDescending()); });
        QVERIFY2(h.viewer.status().startsWith("File order updated"), qPrintable(h.viewer.status())); QVERIFY(textOf(h, "emptyStateReason").startsWith("There are only hidden photos in this folder."));
        h.viewer.navigateDirectory(rest->filePath("Nothing yet")); QTRY_COMPARE_WITH_TIMEOUT(textOf(h, "emptyStateReason"), QString("There are no photos in this folder."), kWait);
    }
    void theKeyboardReachesEveryButton_data() {
        QTest::addColumn<bool>("strip"); QTest::addColumn<bool>("both");
        QTest::newRow("photo") << false << false; QTest::newRow("photo with the filmstrip") << true << false; QTest::newRow("both") << true << true;
    }
    void theKeyboardReachesEveryButton() {
        QFETCH(bool, strip); QFETCH(bool, both); App& h = *app; Folder folder; h.viewer.setFilmstripVisible(strip); QVERIFY(start(folder)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        if (both) { h.viewer.trigger("view-combined"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode"), 10000); }
        h.viewer.open(folder.path("p2.png")); QVERIFY(failed(h, folder.path("p2.png"))); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "recoverySkip"), kWait);
        const QStringList stops = both ? QStringList{"recoveryRetry", "recoverySkip"} : QStringList{"recoveryRetry", "recoverySkip", "recoveryFolder"};
        QCOMPARE(shown(h, "recoveryFolder"), !both); // the folder is beside it there
        focusCanvas(h);
        for (const QString& stop : stops) { QTest::keyClick(h.window, Qt::Key_Tab); QTRY_COMPARE_WITH_TIMEOUT(focused(h), stop, 10000); }
        QTest::keyClick(h.window, Qt::Key_Tab); QTRY_VERIFY_WITH_TIMEOUT(!stops.contains(focused(h)) && h.window->activeFocusItem() && h.window->activeFocusItem()->isVisible(), 10000);
        if (both) { item(h, "recoverySkip")->forceActiveFocus(Qt::TabFocusReason); QCOMPARE(focused(h), QString("recoverySkip")); }
        else item(h, "recoveryFolder")->forceActiveFocus(Qt::TabFocusReason);
        for (qsizetype i = stops.size() - 2; i >= 0; --i) { QTest::keyClick(h.window, Qt::Key_Backtab, Qt::ShiftModifier); QTRY_COMPARE_WITH_TIMEOUT(focused(h), stops[i], 10000); }
        QTest::keyClick(h.window, Qt::Key_Backtab, Qt::ShiftModifier); QTRY_COMPARE_WITH_TIMEOUT(focused(h), QString("canvas"), 10000);
        // A held key doesn't press a button; a press of its own does, and the photo has the keys again.
        item(h, "recoverySkip")->forceActiveFocus(Qt::TabFocusReason);
        for (const int key : {Qt::Key_Return, Qt::Key_Space}) for (int i = 0; i < 3; ++i) sendKey(h.window, key, true);
        QCoreApplication::processEvents(); QCOMPARE(h.viewer.fileName(), QString("p2.png"));
        QTest::keyClick(h.window, strip ? Qt::Key_Space : Qt::Key_Return);
        QVERIFY(opened(h, folder.path("p3.png"))); QTRY_COMPARE_WITH_TIMEOUT(focused(h), QString("canvas"), 10000);
        // And from the error the arrow keys go on, both ways.
        QTest::keyClick(h.window, Qt::Key_Left); QVERIFY(failed(h, folder.path("p2.png"))); QTest::keyClick(h.window, Qt::Key_Left); QVERIFY(opened(h, folder.path("p1.png")));
        QTest::keyClick(h.window, Qt::Key_Right); QVERIFY(failed(h, folder.path("p2.png"))); QTest::keyClick(h.window, Qt::Key_Right); QVERIFY(opened(h, folder.path("p3.png")));
    }
    void aTabSwitchDoesNotWaitForTheDrive() {
        App& h = *app; Folder first, second; QVERIFY(start(first)); QVERIFY(h.viewer.newTab()); QVERIFY(start(second, "p3.png")); QCOMPARE(h.viewer.tabs().size(), 2);
        QSignalSpy told(&h.viewer, &ViewerController::photoOpened);
        {
            Hold hold; QVERIFY(h.viewer.activateTab(0));
            QVERIFY(h.viewer.directoryPending()); QCOMPARE(textOf(h, "folderAddressFeedback"), QString()); // a switch that is quick moves nothing in the folder panel
            QVERIFY(opened(h, first.path("p1.png"))); // although the question hangs
            QCOMPARE(hold.state->onGui.load(), 0); QTRY_COMPARE_WITH_TIMEOUT(hold.state->asked.load(), 1, 10000); QVERIFY(!h.viewer.directoryPending());
        }
        QTRY_COMPARE_WITH_TIMEOUT(told.size(), 1, 10000); QVERIFY(h.viewer.closeTab(1)); QVERIFY(opened(h, first.path("p1.png"))); QVERIFY(h.viewer.tabs().isEmpty());
    }
    void aQuickNextAfterATabSwitchCounts() {
        App& h = *app; Folder first, second; QVERIFY(first.good("p2.png")); QVERIFY(start(first)); QVERIFY(h.viewer.newTab()); QVERIFY(start(second, "p3.png"));
        QVERIFY(h.viewer.activateTab(0)); h.viewer.next(); QVERIFY(opened(h, first.path("p2.png")));
        QTRY_COMPARE_WITH_TIMEOUT(h.viewer.tabs().first().toMap()["image"].toString(), first.path("p2.png"), 10000); QCOMPARE(h.viewer.tabs().last().toMap()["image"].toString(), second.path("p3.png"));
    }
    // The damaged photo of a tab, tried again before the drive has answered anything: neither the button nor Next is dead after that.
    void tryAgainOnTheWayIsNoDeadEnd() {
        drive_look::testStuckMs = 60000; const auto asInTheApp = qScopeGuard([] { drive_look::testStuckMs = 0; }); // folder work that hangs isn't passed
        App h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        Folder first, second, slow;
        const auto failedOnTheWay = [&] { // and its folder isn't listed yet, or there would be a photo to skip to
            return QTest::qWaitFor([&] { return h.viewer.filePath() == first.path("p2.png") && !h.viewer.loading() && !h.viewer.imageReady() && textOf(h, "recoveryRetry") == "Try again" && shown(h, "recoveryRetry"); }, kWait)
                && h.viewer.directoryPending() && !shown(h, "recoverySkip");
        };
        for (const bool button : {true, false}) {
            h.viewer.open(first.path("p2.png")); QVERIFY(failed(h, first.path("p2.png"))); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "recoverySkip"), kWait);
            QVERIFY(h.viewer.newTab()); h.viewer.open(second.path("p1.png")); QVERIFY(opened(h, second.path("p1.png")));
            {
                Hold hold; h.viewer.navigateDirectory(slow.root); QTRY_VERIFY_WITH_TIMEOUT(hold.state->asked > 0, kWait);
                QVERIFY(h.viewer.activateTab(0)); QVERIFY(failedOnTheWay());
                press(h, "recoveryRetry"); QVERIFY(failedOnTheWay()); QVERIFY(hold.state->held);
                if (!button) h.viewer.next(); // it is remembered
            }
            if (button) { QTRY_VERIFY_WITH_TIMEOUT(shown(h, "recoverySkip"), kWait); press(h, "recoverySkip"); }
            QVERIFY2(opened(h, first.path("p3.png")), qPrintable(h.viewer.filePath()));
            QTRY_COMPARE_WITH_TIMEOUT(h.viewer.tabs().first().toMap()["image"].toString(), first.path("p3.png"), 10000); QCOMPARE(h.viewer.tabs().last().toMap()["image"].toString(), second.path("p1.png"));
            QVERIFY(h.viewer.closeTab(1));
        }
    }
    // While the folder of a tab is waited for, the failed photo of the tab before is still on screen. F5 asks for the folder again.
    void tryAgainOnTheWayMeansTheTab() {
        App& h = *app; Folder folder; QVERIFY(h.viewer.newTab()); QVERIFY(start(folder)); h.viewer.open(folder.path("p2.png")); QVERIFY(failed(h, folder.path("p2.png")));
        Hold hold(rest->filePath("Nothing yet")); QVERIFY(h.viewer.activateTab(0)); QTRY_VERIFY_WITH_TIMEOUT(hold.state->asked > 0, kWait);
        QCOMPARE(h.viewer.filePath(), folder.path("p2.png")); h.viewer.trigger("refresh");
        QVERIFY(h.viewer.directoryPending()); QVERIFY(!h.viewer.loading()); hold.release();
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.filePath().isEmpty() && !h.viewer.directoryPending() && !h.viewer.navigating(), kWait); QCOMPARE(slashes(h.viewer.directory()), rest->filePath("Nothing yet"));
        QCOMPARE(h.viewer.tabs().last().toMap()["image"].toString(), folder.path("p2.png"));
    }
    void backDoesNotWaitForTheDrive() {
        Folder a("a"), b("b"), c("c"), d("d"); FolderHistory history; QSignalSpy asked(&history, &FolderHistory::navigationRequested);
        for (const auto* folder : {&a, &b, &c}) history.recordVisit(folder->root);
        {
            Hold hold; QVERIFY(history.navigateBack()); QCOMPARE(asked.size(), 0); QCOMPARE(hold.state->onGui.load(), 0);
            QTRY_COMPARE_WITH_TIMEOUT(asked.size(), 1, 10000); QVERIFY(hold.state->held); QCOMPARE(asked.last().first().toString(), b.root); // it goes there without the answer
            // The view isn't there yet. What it says about the photo that is still shown changes nothing about the request.
            history.updateCurrent(c.path("p3.png"));
            QCOMPARE(history.currentDirectory(), c.root); QCOMPARE(history.backDirectory(), b.root); QCOMPARE(history.backCount(), 2); QCOMPARE(history.forwardCount(), 0);
            QVERIFY(history.canGoForward()); // it takes the Back back
        }
        // It doesn't get there. The same folder can be tried again.
        history.recordVisit(c.root, c.path("p1.png")); QCOMPARE(history.currentDirectory(), c.root); QCOMPARE(history.backDirectory(), b.root); QVERIFY(!history.canGoForward());
        QVERIFY(history.navigateBack()); QVERIFY(history.navigateForward()); QVERIFY(!history.canGoForward()); QCOMPARE(history.backCount(), 2);
        // And then another folder is opened: the order goes on from where it was.
        history.recordVisit(d.root); QCOMPARE(history.currentDirectory(), d.root); QCOMPARE(history.backDirectory(), c.root); QCOMPARE(history.backCount(), 3);
        // Two presses go two folders back, and one that is gone is passed over.
        QVERIFY(QDir(c.root).removeRecursively()); asked.clear();
        QVERIFY(history.navigateBack()); QVERIFY(history.navigateBack());
        QTRY_VERIFY_WITH_TIMEOUT(!asked.isEmpty() && asked.last().first().toString() == a.root, 10000);
        QCOMPARE(history.currentDirectory(), d.root); QCOMPARE(history.backCount(), 3);
        history.recordVisit(a.root); QCOMPARE(history.currentDirectory(), a.root); QCOMPARE(history.forwardDirectory(), b.root); QCOMPARE(history.forwardCount(), 2); QVERIFY(!history.canGoBack());
        asked.clear(); QVERIFY(history.navigateForward()); QTRY_COMPARE_WITH_TIMEOUT(asked.size(), 1, 10000); history.recordVisit(b.root);
        QCOMPARE(history.forwardDirectory(), d.root); QCOMPARE(history.backDirectory(), a.root);
    }
    // Every move is a request, and the newest one wins. The view and the history are joined as in the app, and the drive of the folder
    // that is asked for doesn't answer until the test lets it.
    void aMoveThatWaitsLeavesEverythingAsItWas_data() {
        QTest::addColumn<bool>("click"); QTest::addColumn<QString>("end");
        for (const char* end : {"arrives", "fails", "cancelled", "taken back", "overtaken by Next", "overtaken by a click", "overtaken by a second Back"}) QTest::addRow("Back, %s", end) << false << end;
        for (const char* end : {"arrives", "fails", "cancelled", "overtaken by Next", "overtaken by a click", "overtaken by a second Back"}) QTest::addRow("a click, %s", end) << true << end;
    }
    void aMoveThatWaitsLeavesEverythingAsItWas() {
        QFETCH(bool, click); QFETCH(QString, end); App& h = *app;
        Folder a("a"), b("share/b"), c("c"), d("d"), e("share/e"); QVERIFY(c.good("p2.png", Qt::yellow)); const Folder& target = click ? e : b;
        QVERIFY(start(a, "p3.png")); h.history.clear(); h.history.recordVisit(a.root, a.path("p3.png"));
        QVERIFY(start(b, "p3.png")); QVERIFY(start(c)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        STANDS("c", "p1.png", "b", 2, "-", 0);
        focusCanvas(h); QTRY_COMPARE_WITH_TIMEOUT(focused(h), QString("canvas"), 10000);
        Hold hold(target.root);
        if (click) h.viewer.navigateDirectory(e.root); else QVERIFY(h.history.navigateBack());
        const QString name = click ? "e" : "b", waiting = QString("Opening %1… Press Esc to cancel.").arg(name);
        QTRY_VERIFY2_WITH_TIMEOUT(shown(h, "statusToast") && textOf(h, "statusText") == waiting, qPrintable(textOf(h, "statusText")), kWait);
        QVERIFY(h.viewer.directoryPending()); QVERIFY(h.viewer.imageReady()); QVERIFY(!h.canvas()->image().isNull()); STANDS("c", "p1.png", "b", 2, "-", 0);
        if (!click) shot(h, "waiting-over-a-photo");
        const auto atRest = [&] { return !h.viewer.directoryPending() && !h.viewer.navigating() && !h.viewer.loading(); };
        const auto away = [&](bool there) { return QDir(target.dir.path()).rename(there ? "share-away" : "share", there ? "share" : "share-away"); };
        if (end == "arrives") { // however long it took, the remembered photo is still the one that opens
            hold.release(); QVERIFY(opened(h, target.path(click ? "p1.png" : "p3.png")));
            if (click) STANDS("e", "p1.png", "c", 3, "-", 0); else STANDS("b", "p3.png", "a", 1, "c", 1);
            return;
        }
        if (end == "overtaken by Next") {
            h.viewer.next(); QVERIFY(opened(h, c.path("p2.png"))); QVERIFY(hold.state->held); STANDS("c", "p2.png", "b", 2, "-", 0);
            QVERIFY(answersTooLate(hold)); STANDS("c", "p2.png", "b", 2, "-", 0); QVERIFY(atRest()); return;
        }
        if (end == "overtaken by a click") {
            h.viewer.navigateDirectory(d.root); QVERIFY(opened(h, d.path("p1.png"))); QVERIFY(hold.state->held); STANDS("d", "p1.png", "c", 3, "-", 0);
            QVERIFY(answersTooLate(hold)); STANDS("d", "p1.png", "c", 3, "-", 0); QVERIFY(atRest()); return;
        }
        if (end == "overtaken by a second Back") { // two steps from c, or the first one
            QVERIFY(h.history.navigateBack()); QVERIFY(opened(h, (click ? b : a).path("p3.png"))); QVERIFY(hold.state->held);
            const auto there = [&] { if (click) STANDS("b", "p3.png", "a", 1, "c", 1); else STANDS("a", "p3.png", "-", 0, "b", 2); };
            there(); if (QTest::currentTestFailed()) return;
            QVERIFY(answersTooLate(hold)); there(); QVERIFY(atRest()); return;
        }
        if (end == "fails") {
            QVERIFY(away(false)); hold.release(); QTRY_VERIFY_WITH_TIMEOUT(atRest(), kWait);
            QCOMPARE(h.viewer.status(), QString("Glancelot can't reach %1. Check that its drive or network share is connected, then try again.").arg(name));
            QVERIFY(!textOf(h, "statusText").contains("Opening"));
        } else {
            // Esc also works from the folder list, where a click leaves the keys.
            const bool tree = h.viewer.treeVisible(); const auto back = qScopeGuard([&] { h.viewer.setTreeVisible(tree); });
            if (click) {
                h.viewer.setTreeVisible(true); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "folderList"), 10000);
                QCoreApplication::processEvents(); item(h, "folderList")->forceActiveFocus(Qt::MouseFocusReason);
                QTRY_VERIFY_WITH_TIMEOUT(item(h, "folderList")->hasActiveFocus(), 10000); // the list, or the row under its cursor
            }
            if (end == "cancelled") QTest::keyClick(h.window, Qt::Key_Escape);
            else { // the Forward button takes the Back back
                h.viewer.setTreeVisible(true); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "historyForward") && item(h, "historyForward")->isEnabled(), 10000);
                QCoreApplication::processEvents(); press(h, "historyForward");
            }
            QTRY_VERIFY_WITH_TIMEOUT(atRest(), kWait); QVERIFY(hold.state->held); QVERIFY(textOf(h, "statusText") != waiting); QVERIFY(answersTooLate(hold));
        }
        QVERIFY(h.viewer.imageReady()); STANDS("c", "p1.png", "b", 2, "-", 0);
        // And nothing is lost: the same way is open again.
        if (end == "fails") QVERIFY(away(true));
        QVERIFY(h.history.navigateBack()); QVERIFY(opened(h, b.path("p3.png"))); STANDS("b", "p3.png", "a", 1, "c", 1);
        QVERIFY(h.history.navigateForward()); QVERIFY(opened(h, c.path("p1.png"))); STANDS("c", "p1.png", "b", 2, "-", 0);
    }
    // C3: the person's newest wish counts. A comparison overtakes a folder that was asked for before it. One that is asked for meanwhile
    // ends it on arrival, and changes no pane until then.
    void aFolderAndAComparison_data() {
        QTest::addColumn<QString>("end"); QTest::newRow("asked for before") << "overtaken";
        for (const char* end : {"arrives", "fails", "cancelled"}) QTest::addRow("asked for meanwhile, %s", end) << end;
    }
    void aFolderAndAComparison() {
        QFETCH(QString, end); const bool before = end == "overtaken"; App& h = *app; Folder a("a"), b("share/b"); QVERIFY(a.good("p2.png")); QVERIFY(start(a)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        const auto panes = [&] { QStringList all; for (const auto& one : h.viewer.compare()->property("candidates").toList()) if (const auto pane = one.toMap(); pane["state"] != "empty") all << pane["name"].toString() + ' ' + pane["state"].toString(); return all; };
        const QStringList both{"p1.png ready", "p2.png ready"};
        Hold hold(b.root); const auto ask = [&] { h.viewer.navigateDirectory(b.root); return QTest::qWaitFor([&] { return hold.state->asked > 0; }, kWait) && h.viewer.directoryPending(); };
        if (before) QVERIFY(ask());
        QMetaObject::invokeMethod(h.object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({a.path("p1.png"), a.path("p2.png")})));
        QTRY_COMPARE_WITH_TIMEOUT(panes(), both, kWait); QVERIFY(flag(h, "comparing"));
        if (before) {
            QVERIFY(!h.viewer.directoryPending()); QVERIFY(!shown(h, "statusToast")); QVERIFY(answersTooLate(hold));
            QVERIFY(flag(h, "comparing")); QCOMPARE(panes(), both);
            QTest::keyClick(h.window, Qt::Key_Escape); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "comparing"), kWait);
            QVERIFY(opened(h, a.path("p1.png"))); QCOMPARE(h.viewer.fileCount(), 3); return;
        }
        QVERIFY(ask()); // it is still waited for, and the window says so and how to stop that
        QTRY_VERIFY2_WITH_TIMEOUT(shown(h, "statusToast") && textOf(h, "statusText") == "Opening b… Press Esc to cancel.", qPrintable(textOf(h, "statusText")), kWait);
        if (end == "arrives") { // then that folder is what the person wanted to see
            hold.release(); QVERIFY(opened(h, b.path("p1.png"))); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "comparing"), kWait); return;
        }
        if (end == "fails") {
            h.object("deleteFlow")->setProperty("noticeText", ""); QVERIFY(QDir(b.dir.path()).rename("share", "share-away")); hold.release();
            QTRY_VERIFY2_WITH_TIMEOUT(h.object("deleteFlow")->property("noticeText").toString().contains("can't reach b"), qPrintable(h.viewer.status()), kWait);
        } else {
            QTest::keyClick(h.window, Qt::Key_Escape); QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.directoryPending(), kWait); QVERIFY(answersTooLate(hold));
        }
        QVERIFY(flag(h, "comparing")); QCOMPARE(panes(), both); QVERIFY(!shown(h, "statusToast"));
        QTest::keyClick(h.window, Qt::Key_Escape); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "comparing"), kWait);
        QVERIFY(h.viewer.isCurrentImage(a.path("p1.png")) && h.viewer.imageReady());
    }
    // A step before the comparison is older too, whether it waits for the list, runs, or waits behind one that runs.
    void aStepAndAComparison_data() {
        QTest::addColumn<QString>("step"); for (const char* step : {"waits", "runs", "waits behind another"}) QTest::newRow(step) << step;
    }
    void aStepAndAComparison() {
        QFETCH(QString, step); App& h = *app; Folder a("a"); QVERIFY(a.good("p2.png")); QVERIFY(QDir(a.root).mkdir("sub") && a.good("sub/p1.png"));
        QVERIFY(start(a)); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.fileCount() == 3 && !h.viewer.navigating(), kWait);
        const auto ready = [&] { int found = 0; for (const auto& one : h.viewer.compare()->property("candidates").toList()) found += one.toMap()["state"] == "ready"; return found; };
        // No events from here to the comparison, so nothing can arrive before it.
        if (step == "waits") { h.viewer.open(a.path("p1.png")); h.viewer.next(); } else h.viewer.nextFolder();
        if (step == "waits behind another") h.viewer.next();
        QVERIFY(h.viewer.navigating() && h.viewer.filePath() == a.path("p1.png"));
        QMetaObject::invokeMethod(h.object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({a.path("p1.png"), a.path("p3.png")})));
        QVERIFY(flag(h, "comparing"));
        QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.navigating(), kWait);
        QTest::qWait(400); // sleep-ok: nothing may happen now
        QCOMPARE(h.viewer.filePath(), a.path("p1.png")); QVERIFY(flag(h, "comparing")); QTRY_COMPARE_WITH_TIMEOUT(ready(), 2, kWait);
        QTest::keyClick(h.window, Qt::Key_Escape); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "comparing"), kWait); QVERIFY(opened(h, a.path("p1.png")));
        if (step == "waits") h.viewer.next(); else h.viewer.nextFolder(); // and the same press goes there now
        QVERIFY(opened(h, a.path(step == "waits" ? "p2.png" : "sub/p1.png")));
    }
    // A tab on its way has nothing on screen yet, so there is nothing to compare, as there is nothing to step from. A press that waits for it still counts.
    void aTabOnItsWayIsNotHeldUpByAComparison_data() { QTest::addColumn<bool>("pressed"); QTest::newRow("the tab") << false; QTest::newRow("and a press") << true; }
    void aTabOnItsWayIsNotHeldUpByAComparison() {
        QFETCH(bool, pressed); App& h = *app; Folder a("a"), b("b"); QVERIFY(a.good("p2.png")); QVERIFY(start(a)); QVERIFY(h.viewer.newTab()); h.viewer.open(b.path("p1.png")); QVERIFY(opened(h, b.path("p1.png")));
        h.object("deleteFlow")->setProperty("noticeText", "");
        QVERIFY(h.viewer.activateTab(0)); QVERIFY(h.viewer.directoryPending()); // no events from here on, so it can't arrive
        if (pressed) h.viewer.next();
        QMetaObject::invokeMethod(h.object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({b.path("p1.png"), b.path("p3.png")})));
        QVERIFY(!flag(h, "comparing")); QVERIFY2(h.object("deleteFlow")->property("noticeText").toString().contains("can't be compared now"), qPrintable(h.object("deleteFlow")->property("noticeText").toString()));
        QVERIFY(opened(h, a.path(pressed ? "p2.png" : "p1.png"))); QCOMPARE(h.viewer.activeTab(), 0); QVERIFY(!flag(h, "comparing"));
    }
    // What is wrong with the open photo is no matter of those that are compared. It is said again when they go.
    void nothingIsSaidOfTheOpenPhotoBesideOthers_data() { QTest::addColumn<bool>("changed"); QTest::newRow("it didn't open") << false; QTest::newRow("it can't be read again") << true; }
    void nothingIsSaidOfTheOpenPhotoBesideOthers() {
        QFETCH(bool, changed); App& h = *app; Folder a("a"); QVERIFY(a.good("p4.png")); QVERIFY(start(a)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 4, kWait);
        if (changed) QVERIFY(a.spoil("p1.png")); else h.viewer.open(a.path("p2.png"));
        const auto said = [&] { return changed ? shown(h, "changedPhotoNotice") : !buttons(h).isEmpty(); }; QTRY_VERIFY_WITH_TIMEOUT(said(), kWait);
        QMetaObject::invokeMethod(h.object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({a.path("p3.png"), a.path("p4.png")})));
        const auto ready = [&] { int found = 0; for (const auto& one : h.viewer.compare()->property("candidates").toList()) found += one.toMap()["state"] == "ready"; return found == 2; };
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "comparing") && ready(), kWait); QVERIFY(!said()); QVERIFY(!shown(h, "statusToast"));
        QTest::keyClick(h.window, Qt::Key_Escape); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "comparing") && said(), kWait);
    }
    void twoQuickPressesOfBackGoTwoSteps() {
        App& h = *app; Folder a("a"), b("b"), c("c"); QVERIFY(start(a, "p3.png")); h.history.clear(); h.history.recordVisit(a.root, a.path("p3.png"));
        QVERIFY(start(b, "p3.png")); QVERIFY(start(c)); STANDS("c", "p1.png", "b", 2, "-", 0);
        QVERIFY(h.history.navigateBack()); QVERIFY(h.history.navigateBack()); QVERIFY(opened(h, a.path("p3.png"))); STANDS("a", "p3.png", "-", 0, "b", 2);
        QVERIFY(h.history.navigateForward()); QVERIFY(h.history.navigateForward()); QVERIFY(opened(h, c.path("p1.png"))); STANDS("c", "p1.png", "b", 2, "-", 0);
        // Back, and Next before the history even knows whether the folder is there.
        Hold hold; QVERIFY(h.history.navigateBack()); QVERIFY(h.viewer.directoryPending()); h.viewer.next(); QVERIFY(failed(h, c.path("p2.png"))); QVERIFY(hold.state->held);
        QVERIFY(answersTooLate(hold)); STANDS("c", "p2.png", "b", 2, "-", 0);
    }
    // The first of them goes to a share that is away. It is a step all the same.
    void aQuickBackPassesAShareThatIsAway() {
        App& h = *app; Folder a("a"), c("c"); QVERIFY(start(a, "p3.png")); h.history.clear(); h.history.recordVisit(a.root, a.path("p3.png"));
        h.history.recordVisit(a.dir.filePath("away/b"), a.dir.filePath("away/b/p1.png")); QVERIFY(start(c)); STANDS("c", "p1.png", "b", 2, "-", 0);
        QVERIFY(h.history.navigateBack()); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.status().startsWith("Glancelot can't reach b.") && !h.viewer.directoryPending() && !h.viewer.navigating(), kWait);
        STANDS("c", "p1.png", "b", 2, "-", 0);
        QVERIFY(h.history.navigateBack()); QVERIFY(h.history.navigateBack()); QVERIFY(opened(h, a.path("p3.png"))); STANDS("a", "p3.png", "-", 0, "b", 2);
    }
    // Every kind of move while another one of every kind is waiting for its drive, and every way that the newer one can end. What has to
    // come of it follows from one rule: the newest move that arrives decides, and otherwise nothing has happened. A tab that hasn't
    // arrived has nothing to show, and says so.
    void everyMoveAfterEveryOther() {
        if (!QCoreApplication::arguments().contains("everyMoveAfterEveryOther")) QSKIP("It takes its time, so it is a test of its own: recovery_moves");
        drive_look::testStuckMs = 60; drive_look::testPatienceMs = 30;
        const auto asInTheApp = qScopeGuard([] { drive_look::testStuckMs = drive_look::testPatienceMs = 0; });
        QTemporaryDir made; QVERIFY(made.isValid()); const QString root = QDir::cleanPath(made.filePath("all"));
        const auto fill = [](const QString& folder) {
            static const QByteArray photo = [] { QImage image(64, 48, QImage::Format_RGB32); image.fill(Qt::darkCyan); QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly); image.save(&buffer, "PNG"); return bytes; }();
            bool good = QDir().mkpath(folder);
            for (const char* name : {"p1.png", "p2.png"}) { QFile file(folder + '/' + name); good = good && file.open(QIODevice::WriteOnly) && file.write(photo) == photo.size(); }
            return good;
        };
        const QString origin = root + "/c", start = origin + "/p1.png";
        for (const QString& folder : {origin, root + "/photo"}) QVERIFY(fill(folder));
        for (const char* drive : {"/one/", "/two/"}) for (const char* name : {"click", "address", "back", "forward"}) QVERIFY(fill(root + drive + name));
        Drives drives(root); App h; QVERIFY(h.window); QVERIFY(activate(h));
        auto* moves = qobject_cast<RecoveryUx*>(h.viewer.recovery()); QVERIFY(moves);

        struct Target { QString kind, folder, photo; int tab{-1}; bool tabs() const { return kind.startsWith("tab"); } };
        struct Want { bool open{}, unavailable{}, anyPhoto{}; int tab{}; QString photo; QStringList visits, saved; int at{}; }; // `photo`: the whole path
        const auto leaf = [](const QString& path) { return path.isEmpty() ? QString("-") : QFileInfo(QDir::fromNativeSeparators(path)).fileName(); };
        const auto wanted = [&](const Want& want) {
            QStringList parts{want.open ? "open" : "over", QString("tab %1 of %2").arg(want.tab).arg(want.saved.size())};
            if (want.saved.size() > 1) parts << want.saved.join(", ");
            parts << QString("history %1, back %2 (%3), forward %4 (%5)").arg(leaf(want.visits[want.at])).arg(want.at ? leaf(want.visits[want.at - 1]) : "-").arg(want.at).arg(want.at + 1 < want.visits.size() ? leaf(want.visits[want.at + 1]) : "-").arg(want.visits.size() - want.at - 1);
            if (want.unavailable) parts << "Retry*, Open a photo" << "grid -";
            else if (!want.anyPhoto) parts << want.photo << QString("path bar, tree, grid: %1 %1 %1").arg(leaf(QFileInfo(want.photo).path()));
            return parts.join("\n  ");
        };
        const auto found = [&](const Want& want) {
            QStringList saved; for (const auto& row : h.viewer.tabs()) { const auto tab = row.toMap(); saved << leaf(tab["folder"].toString()) + '/' + QFileInfo(tab["image"].toString()).fileName(); }
            const int count = std::max(1, int(saved.size()));
            QStringList parts{h.viewer.directoryPending() ? "open" : "over", QString("tab %1 of %2").arg(h.viewer.activeTab()).arg(count)};
            if (count > 1) parts << saved.join(", ");
            parts << QString("history %1, back %2 (%3), forward %4 (%5)").arg(leaf(h.history.currentDirectory()), leaf(h.history.backDirectory())).arg(h.history.backCount()).arg(leaf(h.history.forwardDirectory())).arg(h.history.forwardCount());
            if (want.unavailable) parts << buttons(h) << "grid " + leaf(h.fileGrid.directory());
            else if (!want.anyPhoto) parts << QDir::fromNativeSeparators(h.viewer.filePath()) + (h.viewer.imageReady() && !h.viewer.loading() ? "" : " (not shown)")
                << QString("path bar, tree, grid: %1 %2 %3").arg(leaf(textOf(h, "folderAddress")), leaf(h.folders.pathAt(h.folders.currentRow())), leaf(h.fileGrid.directory()));
            return parts.join("\n  ");
        };
        const auto comes = [&](const Want& want) { return QTest::qWaitFor([&] { return found(want) == wanted(want); }, kWait) ? QString() : "is: " + found(want) + "\n not: " + wanted(want); };

        int cell = 0, cells = 0; QStringList problems;
        // A tab that has been somewhere. Its folder is filled, or gone with its share, while another tab is shown.
        const auto makeTab = [&](const QString& kind, const QString& drive, bool gone) {
            const QString share = QString("%1/%2/%3%4").arg(root, drive, gone ? "away" : "share").arg(++cell), folder = share + "/tab" + QString::number(cell);
            Target target{kind, folder, folder + "/p1.png", 1};
            const QString photo = kind == "tab, photo" ? folder + "/p9.png" : QString();
            bool good = QDir().mkpath(folder) && (photo.isEmpty() || QFile::copy(start, photo)) && h.viewer.newTab();
            if (photo.isEmpty()) { h.viewer.navigateDirectory(folder); good = good && QTest::qWaitFor([&] { return !h.viewer.directoryPending() && !h.viewer.navigating() && h.viewer.filePath().isEmpty() && leaf(h.viewer.directory()) == leaf(folder); }, kWait); }
            else { h.viewer.open(photo); good = good && opened(h, photo); }
            good = good && h.viewer.activateTab(0) && opened(h, start) && QTest::qWaitFor([&] { return !h.viewer.directoryPending(); }, kWait);
            if (gone) good = good && share.startsWith(root + '/') && QTest::qWaitFor([&] { return !QFileInfo::exists(share) || QDir(share).removeRecursively(); }, kWait);
            else good = good && fill(folder) && (photo.isEmpty() || QFile::remove(photo));
            return good ? target : Target{};
        };
        const auto begin = [&](const Target& target) {
            if (target.kind == "click") h.viewer.openFolder(target.folder);
            else if (target.kind == "address") h.viewer.navigateDirectory(target.folder);
            else if (target.kind == "Back") h.history.navigateBack();
            else if (target.kind == "Forward") h.history.navigateForward();
            else if (target.tabs()) h.viewer.activateTab(target.tab);
            else if (target.kind == "a photo") h.viewer.open(target.photo);
            else if (target.kind == "Next") h.viewer.next();
            else if (target.kind == "the app itself") h.viewer.reconcileRenamedPath(start, start); // the photo is opened again
        };
        const QStringList firsts{"click", "address", "Back", "Forward", "tab, photo", "tab, folder", "click from a tab that is away"};
        const QStringList seconds{"", "the app itself", "click", "address", "Back", "Forward", "tab, folder", "a photo", "Next"};
        const auto run = [&](const QString& one, const QString& two, const QString& end) {
            const bool away = one.endsWith("away"), alone = two.isEmpty() || two == "the app itself" || (two == "Next" && (away || one.startsWith("tab"))); // nothing in that tab to step from
            const bool undone = (one == "Back" && two == "Forward") || (one == "Forward" && two == "Back"), atOnce = two == "a photo" || (two == "Next" && !alone);
            if (((undone || atOnce) && end != "arrives") || problems.size() > 4) return; // there is only one end
            const QString name = QString("%1, then %2: %3").arg(one, two.isEmpty() ? "nothing" : two, end);
            const auto wrong = [&](const QString& when, const QString& what) { if (!what.isEmpty()) problems << name + ", " + when + "\n " + what; return !what.isEmpty(); };
            ++cells;
            // Everything is where it began: one tab at c/p1.png, two folders before it in the history and two after it.
            if (!drives.quiet()) { problems << name + ": the drives are still asked"; return; }
            h.viewer.open(start); bool ready = opened(h, start) && !h.viewer.directoryPending();
            while (h.viewer.tabs().size() > 1) ready = h.viewer.closeTab(h.viewer.activeTab() ? 0 : 1) && ready;
            const auto folderOf = [&](const QString& kind, const QString& drive, bool bad) { return QString("%1/%2/%3%4").arg(root, drive, bad ? "away/" : "", kind.toLower()); };
            const bool bad = end == "fails";
            Target first{one, folderOf(one, "one", bad && alone)}, second{two, folderOf(two, "two", bad)}, lost;
            if (away) first = {"click", folderOf("click", "one", bad && alone)};
            first.photo = first.folder + (one == "Back" ? "/p2.png" : "/p1.png"); second.photo = second.folder + (two == "Back" ? "/p2.png" : "/p1.png"); // Back remembers a photo
            if (two == "a photo") second.photo = (second.folder = root + "/photo") + "/p1.png";
            if (two == "Next") second.photo = (second.folder = origin) + "/p2.png";
            if (ready && second.tabs()) { second = makeTab(two, "two", bad); ready = second.tabs(); }
            if (ready && first.tabs()) { first = makeTab(one, "one", bad && alone); ready = first.tabs(); if (second.tabs()) second.tab = 2; }
            if (ready && away) {
                lost = makeTab("tab, folder", "three", true); if (second.tabs()) second.tab = 2;
                ready = lost.tabs() && h.viewer.activateTab(1) && QTest::qWaitFor([&] { return !h.viewer.directoryPending() && buttons(h) == "Retry*, Open a photo"; }, kWait);
            }
            if (!ready) { problems << name + ": it can't begin. " + h.viewer.status(); return; }
            Want want; want.at = 2;
            const auto visit = [&](const Target& target, const char* kind, const char* drive) { return target.kind == kind ? target.folder : QString("%1/%2/%3").arg(root, drive, QString(kind).toLower()); };
            // The nearest one is the first move's, and the one behind it the second's.
            const bool nearBack = one == "Back" || two != "Back", nearForward = one == "Forward" || two != "Forward";
            want.visits = {visit(nearBack ? second : first, "Back", nearBack ? "two" : "one"), visit(nearBack ? first : second, "Back", nearBack ? "one" : "two"), origin,
                           visit(nearForward ? first : second, "Forward", nearForward ? "one" : "two"), visit(nearForward ? second : first, "Forward", nearForward ? "two" : "one")};
            h.history.clear();
            for (const QString& folder : std::as_const(want.visits)) h.history.recordVisit(folder, folder == origin ? start : folder.endsWith("back") ? folder + "/p2.png" : QString());
            h.history.goBack(); h.history.goBack();
            want.photo = start; want.unavailable = away; want.tab = away ? 1 : 0; want.saved = {"c/p1.png"};
            const auto keeps = [&](const Target& target) { if (target.tabs()) want.saved << leaf(target.folder) + (target.kind == "tab, photo" ? "/p9.png" : "/"); };
            keeps(away ? lost : first); keeps(second);
            if (wrong("before it", comes(want))) { return; }
            drives.hold();
            const auto asked = [&](const Target& target, int drive) {
                begin(target);
                return QTest::qWaitFor([&] { return drives.state->asked[drive] > 0 && moves->newest().phase != RecoveryUx::Move::Phase::Press && (!target.tabs() || h.viewer.activeTab() == target.tab); }, kWait);
            };
            bool waits = true, unarrived = away; // the tab has nothing of its own to show
            if (!asked(first, 0)) { problems << name + ": the first one doesn't ask"; return; }
            if (first.tabs()) { want.tab = 1; unarrived = true; want.anyPhoto = first.kind == "tab, photo"; } // that photo is tried at once
            want.open = true; want.unavailable = false; want.anyPhoto = want.anyPhoto || away;
            if (wrong("while the first waits", comes(want))) return;
            Target newest = first; int drive = 0;
            if (alone) begin(second);
            else if (undone || atOnce) { begin(second); newest = second; waits = false; }
            else if (!asked(second, 1)) { problems << name + ": the second one doesn't ask"; return; }
            else { newest = second; drive = 1; if (second.tabs()) { want.tab = second.tab; unarrived = true; } }
            if (waits && wrong("while it waits", comes(want))) return;
            const bool never = waits && end == "never answers";
            if (never) h.viewer.open(start); // and the person goes on with something else
            else if (waits && end == "cancelled") h.viewer.cancelDirectoryNavigation();
            else if (waits) drives.answer(drive);
            want.open = want.anyPhoto = false;
            if (never) { unarrived = false; if (want.saved.size() > 1) want.saved[want.tab] = "c/p1.png"; }
            else if (!undone && end == "arrives") {
                want.photo = newest.photo; unarrived = false;
                if (want.saved.size() > 1) want.saved[want.tab] = leaf(newest.folder) + "/p1.png";
                if (newest.kind == "Back") want.at -= one == "Back" && two == "Back" ? 2 : 1;
                else if (newest.kind == "Forward") want.at += one == "Forward" && two == "Forward" ? 2 : 1;
                else if (newest.kind != "Next") { want.visits = want.visits.mid(0, want.at + 1) << newest.folder; ++want.at; }
                if (want.saved.size() > 1 && newest.kind == "Back") want.saved[want.tab] = "back/p2.png";
            }
            want.unavailable = unarrived;
            if (wrong("at the end", comes(want))) return;
            // The other drive answers now, and nobody wants to know.
            if (!drives.quiet()) { problems << name + ": the drives are still asked"; return; }
            QTest::qWait(20); // sleep-ok: nothing may happen now
            if (wrong("after the late answer", comes(want))) return;
            if (!want.unavailable || end != "cancelled" || (away && !second.tabs())) return;
            // It is no dead end: Retry goes to the tab's own place.
            const Target& own = second.tabs() ? second : first;
            h.viewer.trigger("refresh"); want.unavailable = false; want.photo = own.photo; want.saved[want.tab] = leaf(own.folder) + "/p1.png";
            want.visits = want.visits.mid(0, want.at + 1) << own.folder; ++want.at;
            (void)wrong("after Retry", comes(want));
        };
        QElapsedTimer clock; clock.start();
        for (const QString& one : firsts) for (const QString& two : seconds) for (const QString& end : QStringList{"arrives", "fails", "cancelled", "never answers"}) run(one, two, end);
        qInfo("%d cases in %lld ms", cells, static_cast<long long>(clock.elapsed()));
        QVERIFY2(problems.isEmpty(), qPrintable(QString("%1 of %2\n").arg(problems.size()).arg(cells) + problems.join('\n')));
        QCOMPARE(cells, 213);
    }
    // A tab, or the last folder at the start, that hasn't arrived keeps its place and its Retry, whatever else is tried and doesn't arrive.
    // That is also what is saved.
    void aPlaceThatHasNotArrivedIsKept_data() { QTest::addColumn<bool>("start"); QTest::newRow("a tab") << false; QTest::newRow("the last folder") << true; }
    void aPlaceThatHasNotArrivedIsKept() {
        QFETCH(bool, start); Folder a("a"), later("later"); for (const char* name : {"p1.png", "p2.png", "p3.png"}) QVERIFY(QFile::remove(later.path(name)));
        QVERIFY(updateSettings([&](QJsonObject& root) { root["windows"] = QJsonObject{{"9", QJsonObject{{"folder", later.root}, {"image", QString()}}}}; }).ok());
        {
            App h; QVERIFY(h.window); QVERIFY(activate(h)); h.viewer.setWindowSlot(9);
            if (!start) {
                h.viewer.open(a.path("p1.png")); QVERIFY(opened(h, a.path("p1.png"))); QVERIFY(h.viewer.newTab()); h.viewer.navigateDirectory(later.root);
                QTRY_VERIFY_WITH_TIMEOUT(h.viewer.filePath().isEmpty() && !h.viewer.directoryPending() && !h.viewer.navigating(), kWait);
                QVERIFY(h.viewer.activateTab(0)); QVERIFY(opened(h, a.path("p1.png")));
            }
            QVERIFY(later.good("p1.png")); Hold hold(later.root);
            if (start) h.viewer.restoreWindow(); else QVERIFY(h.viewer.activateTab(1));
            QTRY_VERIFY_WITH_TIMEOUT(hold.state->asked > 0, kWait);
            h.viewer.navigateDirectory(a.dir.filePath("away/x")); // it takes over, and there is no such drive
            QTRY_COMPARE_WITH_TIMEOUT(buttons(h), QString("Retry*, Open a photo"), kWait); QCOMPARE(textOf(h, "tabUnavailableTitle"), QString("later is unavailable"));
            QVERIFY(h.viewer.filePath().isEmpty()); QVERIFY(hold.state->held);
            h.viewer.next(); h.viewer.nextFolder(); h.viewer.openFolder(a.dir.filePath("away/y"));
            QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.directoryPending() && h.viewer.status().contains("can't reach y"), kWait);
            QCOMPARE(buttons(h), QString("Retry*, Open a photo")); QCOMPARE(slashes(h.viewer.tabs().last().toMap()["folder"].toString()), later.root);
        }
        QJsonObject settings; QVERIFY(readSettings(settings).ok()); const auto saved = settings["windows"].toObject()["9"].toObject();
        QCOMPARE(slashes(saved["folder"].toString()), later.root); QCOMPARE(saved["image"].toString(), QString());
        App h; QVERIFY(h.window); QVERIFY(activate(h)); h.viewer.setWindowSlot(9); h.viewer.restoreWindow(); QVERIFY(opened(h, later.path("p1.png")));
    }
    // The photo on screen gets another name, or is deleted, while the person is on the way to another folder. They still get there, and
    // the way back leads to the photo as it is then.
    void aPhotoThatChangesMeanwhile_data() {
        QTest::addColumn<bool>("back"); QTest::addColumn<bool>("deleted");
        QTest::newRow("renamed while Back waits") << true << false; QTest::newRow("deleted while Back waits") << true << true;
        QTest::newRow("renamed while a click waits") << false << false; QTest::newRow("deleted while a click waits") << false << true;
    }
    void aPhotoThatChangesMeanwhile() {
        QFETCH(bool, back); QFETCH(bool, deleted); App& h = *app; Folder a("a"), b("b"), c("c"); QVERIFY(c.good("p2.png"));
        QVERIFY(start(a, "p3.png")); h.history.clear(); h.history.recordVisit(a.root, a.path("p3.png")); QVERIFY(start(c)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        STANDS("c", "p1.png", "a", 1, "-", 0);
        Hold hold(back ? a.root : b.root);
        if (back) QVERIFY(h.history.navigateBack()); else h.viewer.openFolder(b.root);
        QTRY_VERIFY_WITH_TIMEOUT(hold.state->asked > 0, kWait);
        const QString now = deleted ? "p2.png" : "q1.png"; // the next one, or the new name
        if (deleted) { QVERIFY(QFile::remove(c.path("p1.png"))); h.viewer.reconcileRemovedPaths({c.path("p1.png")}); }
        else { QVERIFY(QFile::rename(c.path("p1.png"), c.path(now))); h.viewer.reconcileRenamedPath(c.path("p1.png"), c.path(now)); }
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.isCurrentImage(c.path(now)), kWait);
        STANDS("c", now, "a", 1, "-", 0);
        QVERIFY(h.viewer.directoryPending()); QVERIFY(hold.state->held);
        hold.release();
        if (back) { QVERIFY(opened(h, a.path("p3.png"))); STANDS("a", "p3.png", "-", 0, "c", 1); QVERIFY(h.history.navigateForward()); }
        else { QVERIFY(opened(h, b.path("p1.png"))); STANDS("b", "p1.png", "c", 2, "-", 0); QVERIFY(h.history.navigateBack()); }
        QVERIFY(opened(h, c.path(now)));
    }
    // A real click on a folder in the tree and in the favourites is a move like every other.
    void aClickInTheSidePanelIsAMove_data() { QTest::addColumn<QString>("row"); QTest::newRow("tree") << "folderRow"; QTest::newRow("favourites") << "favoriteRow"; }
    void aClickInTheSidePanelIsAMove() {
        QFETCH(QString, row); App& h = *app; Folder c("c"); const QDir parent(c.dir.path()); const QString b = c.dir.filePath("b");
        QVERIFY(parent.mkdir("b")); QVERIFY(QFile::copy(c.path("p1.png"), b + "/p1.png"));
        QVERIFY(start(c)); h.history.clear(); h.history.recordVisit(c.root, c.path("p1.png")); STANDS("c", "p1.png", "-", 0, "-", 0);
        const bool tree = h.viewer.treeVisible(), pinned = h.viewer.treePinned();
        const auto asBefore = qScopeGuard([&] { h.favorites.removeFavorite(b); h.viewer.setTreePinned(pinned); h.viewer.setTreeVisible(tree); });
        if (row == "favoriteRow") QVERIFY(h.favorites.addFavorite(b));
        else { // the tree begins at the folder of the photo; one further up it has both
            h.viewer.raiseRoot(); QTRY_COMPARE_WITH_TIMEOUT(fs_watch::key(fs_watch::display(h.viewer.snapshot().root)), fs_watch::key(c.dir.path()), kWait);
            QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.navigating(), kWait);
        }
        h.viewer.setTreeVisible(true); h.viewer.setTreePinned(true); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "folderList"), 10000);
        int clicks = 0; // each at another place, or two of them would be a double-click
        const auto click = [&]() -> QString { // "": it is a move now
            const QPoint at = atRest(h, [&] {
                if (row == "folderRow") for (int i = 0; i < h.folders.rowCount(); ++i) if (QFileInfo(h.folders.pathAt(i)) == QFileInfo(b)) QMetaObject::invokeMethod(item(h, "folderList"), "positionViewAtIndex", Q_ARG(int, i), Q_ARG(int, 1)); // ListView.Center
                for (auto* found : namedAll(h.window, row)) if (found->isVisible() && QFileInfo(found->property("path").toString()) == QFileInfo(b)) return found->mapToScene(QPointF(found->width() - 24 - 30 * clicks, found->height() / 2)).toPoint();
                return QPoint(-1, -1);
            });
            if (at.x() < 0) { QStringList rows; for (int i = 0; i < h.folders.rowCount(); ++i) rows << h.folders.pathAt(i); return "b isn't in sight, the tree has " + rows.join(", "); }
            ++clicks; QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, at);
            return h.viewer.directoryPending() ? QString() : QString("the click at %1, %2 began nothing: %3").arg(at.x()).arg(at.y()).arg(h.viewer.status());
        };
        const auto waits = [&] { return h.viewer.recovery()->property("waitingFolder").toString().endsWith("/b"); };
        {
            Hold hold(b); QCOMPARE(click(), QString()); QTRY_VERIFY_WITH_TIMEOUT(waits(), kWait);
            STANDS("c", "p1.png", "-", 0, "-", 0);
            QTest::keyClick(h.window, Qt::Key_Escape); QVERIFY(!h.viewer.directoryPending()); QVERIFY(hold.state->held); QVERIFY(answersTooLate(hold)); STANDS("c", "p1.png", "-", 0, "-", 0);
        }
        {
            Hold hold(b); QCOMPARE(click(), QString()); QTRY_VERIFY_WITH_TIMEOUT(hold.state->asked > 0, kWait); hold.release();
            QVERIFY(opened(h, b + "/p1.png")); STANDS("b", "p1.png", "c", 1, "-", 0);
            QVERIFY(h.history.navigateBack()); QVERIFY(opened(h, c.path("p1.png"))); STANDS("c", "p1.png", "-", 0, "b", 1);
        }
        Hold hold(b); QCOMPARE(click(), QString()); QTRY_VERIFY_WITH_TIMEOUT(hold.state->asked > 0, kWait);
        QVERIFY(QDir(c.dir.path()).rename("b", "b-away")); hold.release(); QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.directoryPending() && !h.viewer.navigating(), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(h.viewer.status().startsWith("b cannot be read."), qPrintable(h.viewer.status()), kWait);
        STANDS("c", "p1.png", "-", 0, "b", 1);
    }
    void theSlideshowWaitsForAMove() {
        App& h = *app; Folder a("a"), c("c"); QVERIFY(c.good("p2.png")); QVERIFY(start(a, "p3.png")); h.history.clear(); h.history.recordVisit(a.root, a.path("p3.png")); QVERIFY(start(c));
        STANDS("c", "p1.png", "a", 1, "-", 0); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        const auto pace = h.window->property("slideshowSeconds"); const auto back = qScopeGuard([&] { QMetaObject::invokeMethod(h.window, "stopSlideshow"); h.window->setProperty("slideshowSeconds", pace); });
        h.window->setProperty("slideshowSeconds", 60); QVERIFY(QMetaObject::invokeMethod(h.window, "startSlideshow")); QVERIFY(flag(h, "slideshowOn"));
        QVERIFY(QMetaObject::invokeMethod(h.window, "slideshowStep")); QVERIFY(opened(h, c.path("p2.png"))); // its tick
        QTRY_VERIFY_WITH_TIMEOUT(h.window->property("slideshowStepFrom").toString().isEmpty(), 10000); QVERIFY(flag(h, "slideshowOn"));
        Hold hold(a.root); QVERIFY(h.history.navigateBack()); QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.recovery()->property("waitingFolder").toString().isEmpty(), kWait);
        for (int i = 0; i < 3; ++i) { QVERIFY(QMetaObject::invokeMethod(h.window, "slideshowStep")); QCoreApplication::processEvents(); }
        QVERIFY(h.viewer.directoryPending()); STANDS("c", "p2.png", "a", 1, "-", 0);
        hold.release(); QVERIFY(opened(h, a.path("p3.png"))); STANDS("a", "p3.png", "-", 0, "c", 1);
    }
    // In the Both view the cursor goes on while a folder is asked for, but the photo beside it stays, and is the one that is named.
    void theCursorWaitsForAMove() {
        App& h = *app; Folder a("a"), c("c"); QVERIFY(c.good("p2.png")); QVERIFY(start(a, "p3.png")); h.history.clear(); h.history.recordVisit(a.root, a.path("p3.png")); QVERIFY(start(c));
        h.viewer.trigger("view-combined"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode") && gridAtRest(h) && h.fileGrid.pathAt(h.fileGrid.cursorRow()) == c.path("p1.png"), kWait);
        const auto cursorTo = [&](const QString& name) { return QMetaObject::invokeMethod(item(h, "photoGrid"), "select", Q_ARG(QVariant, h.fileGrid.rowOf(c.path(name))), Q_ARG(QVariant, int(DirectoryEntryModel::Replace))); };
        QVERIFY(cursorTo("p2.png")); QVERIFY(opened(h, c.path("p2.png"))); // as it is without a move
        Hold hold(a.root); QVERIFY(h.history.navigateBack()); QTRY_VERIFY_WITH_TIMEOUT(hold.state->asked > 0, kWait);
        QVERIFY(cursorTo("p3.png")); QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.pathAt(h.fileGrid.cursorRow()), c.path("p3.png"), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.recovery()->property("waitingFolder").toString().isEmpty(), kWait); // well past the time that the cursor takes
        QVERIFY(h.viewer.isCurrentImage(c.path("p2.png"))); QVERIFY(h.viewer.directoryPending());
        QCOMPARE(h.window->property("previewState").toString(), QString()); QCOMPARE(h.window->property("previewItem").toString(), h.viewer.filePath());
        QTest::keyClick(h.window, Qt::Key_Escape); QVERIFY(opened(h, c.path("p3.png"))); QVERIFY(hold.state->held); // now it follows the cursor again
        QCOMPARE(h.window->property("previewItem").toString(), h.viewer.filePath()); QCOMPARE(h.history.currentDirectory(), c.root);
    }
    // In the grid Escape also ends a filter, a search and a selection. The folder that is waited for goes first, as the message says.
    void escapeInTheGridCancelsTheMoveFirst_data() { QTest::addColumn<QString>("what"); for (const char* what : {"filter", "search"}) QTest::newRow(what) << what; }
    void escapeInTheGridCancelsTheMoveFirst() {
        QFETCH(QString, what); App& h = *app; Folder a("a"), c("c"); QVERIFY(start(c));
        h.viewer.trigger("view-grid"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode") && h.fileGrid.rowOf(c.path("p3.png")) >= 0, kWait);
        QMetaObject::invokeMethod(item(h, "photoGrid"), "focusGrid"); QTRY_COMPARE_WITH_TIMEOUT(focused(h), QString("photoGridView"), 10000);
        if (what == "filter") h.fileGrid.setFilter("p", false); else item(h, "photoGrid")->setProperty("searchQuery", "p");
        const auto there = [&] { return what == "filter" ? h.fileGrid.hasFilter() : !item(h, "photoGrid")->property("searchQuery").toString().isEmpty(); };
        QVERIFY(there()); Hold hold(a.root); h.viewer.openFolder(a.root); // as a click in the folder tree
        QTRY_COMPARE_WITH_TIMEOUT(textOf(h, "gridSummary"), QString("Opening a… Press Esc to cancel."), kWait);
        QTest::keyClick(h.window, Qt::Key_Escape); QVERIFY(!h.viewer.directoryPending()); QVERIFY(there()); QVERIFY(hold.state->held);
        QTest::keyClick(h.window, Qt::Key_Escape); QVERIFY(!there()); QVERIFY(flag(h, "gridMode")); QCOMPARE(h.viewer.directory(), c.root);
    }
    // In these views the status bar says what is waited for. Where it has no room or is hidden, a message over the view does, and it is
    // never said twice.
    void theWaitingMessageIsNeverMissing_data() { QTest::addColumn<QString>("flagName"); QTest::newRow("grid") << "gridMode"; QTest::newRow("both") << "combinedMode"; }
    void theWaitingMessageIsNeverMissing() {
        QFETCH(QString, flagName); App& h = *app; const QString view = QTest::currentDataTag(), says = "Opening a… Press Esc to cancel."; Folder a("a"), c("c"); QVERIFY(start(c));
        const auto back = qScopeGuard([&] { h.window->setProperty("focusMode", false); });
        h.viewer.trigger(view == "grid" ? "view-grid" : "view-combined"); QTRY_VERIFY_WITH_TIMEOUT(h.window->property(qPrintable(flagName)).toBool() && gridAtRest(h), kWait);
        QMetaObject::invokeMethod(item(h, "photoGrid"), "focusGrid"); QTRY_COMPARE_WITH_TIMEOUT(focused(h), QString("photoGridView"), 10000);
        const auto bar = [&] { return shown(h, "gridSummary") && textOf(h, "gridSummary") == says && !item(h, "gridSummary")->property("truncated").toBool(); };
        const auto message = [&] {
            if (!shown(h, "statusToast") || textOf(h, "statusText") != says) return false;
            const QRectF box = place(item(h, "statusToast")), text = place(item(h, "statusText"));
            return QRectF(0, 0, h.window->width(), h.window->height()).contains(box) && box.contains(text) && !(shown(h, "topBar") && place(item(h, "topBar")).intersects(box))
                && item(h, "statusText")->height() + 0.5 >= item(h, "statusText")->property("contentHeight").toReal();
        };
        const auto where = [&] { return QString("bar %1, message %2, toast '%3'").arg(bar()).arg(message()).arg(shown(h, "statusToast") ? textOf(h, "statusText") : QString()); };
        const auto once = [&] { return shown(h, "statusToast") ? message() && !bar() : bar(); };
        QVERIFY(!shown(h, "statusToast"));
        Hold hold(a.root); h.viewer.navigateDirectory(a.root);
        QTRY_VERIFY2_WITH_TIMEOUT(once(), qPrintable(where()), kWait); if (view == "grid") QTRY_VERIFY2_WITH_TIMEOUT(bar(), qPrintable(where()), 10000); // the bar has room, once it has laid its text out
        h.window->setProperty("focusMode", true); QTRY_VERIFY2_WITH_TIMEOUT(message() && !shown(h, "gridSummary"), qPrintable(where()), 10000); shot(h, "waiting-" + view + "-no-bars");
        h.window->setProperty("focusMode", false); QTRY_VERIFY2_WITH_TIMEOUT(once(), qPrintable(where()), 10000);
        for (const QSize size : {QSize(680, 600), QSize(540, 360)}) for (const qreal scale : {1.0, 2.0}) {
            h.viewer.setTextScale(scale); h.window->resize(size);
            QTRY_VERIFY2_WITH_TIMEOUT(h.window->size() == size && message() && !shown(h, "gridSummary"), qPrintable(QString("%1 at %2: ").arg(size.width()).arg(scale) + where()), 10000);
            shot(h, QString("waiting-%1-%2-%3").arg(view).arg(size.width()).arg(int(scale * 100)));
        }
        QVERIFY(h.viewer.directoryPending()); QVERIFY(h.viewer.isCurrentImage(c.path("p1.png")));
        QTest::keyClick(h.window, Qt::Key_Escape); QVERIFY(!h.viewer.directoryPending()); QTRY_VERIFY_WITH_TIMEOUT(!shown(h, "statusToast"), 10000);
        QVERIFY(hold.state->held); QVERIFY(h.window->property(qPrintable(flagName)).toBool()); QVERIFY(h.viewer.isCurrentImage(c.path("p1.png")));
    }
    // C2A: the marks bar and a notice are at the same end of the photo. The message about the folder stays, and lies under neither.
    void theWaitingMessageHasItsPlaceBesideTheMarks_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<qreal>("scale"); QTest::addColumn<bool>("notice");
        QTest::newRow("large") << QSize(1180, 780) << 1.0 << false; QTest::newRow("large, with a notice") << QSize(1180, 780) << 1.0 << true;
        QTest::newRow("small, large text") << QSize(540, 360) << 2.0 << false;
    }
    void theWaitingMessageHasItsPlaceBesideTheMarks() {
        QFETCH(QSize, size); QFETCH(qreal, scale); QFETCH(bool, notice); App& h = *app; Folder a("a"), c("c"); h.viewer.setFilmstripVisible(false); QVERIFY(start(c));
        h.viewer.setTextScale(scale); h.window->resize(size); QTRY_COMPARE_WITH_TIMEOUT(h.window->size(), size, 10000);
        auto* flow = h.object("deleteFlow"); const auto close = qScopeGuard([&] { QMetaObject::invokeMethod(flow, "closeNotice"); });
        if (size.width() > 1000) { QMetaObject::invokeMethod(h.window, "wakeHud"); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "cullingBar"), 10000); }
        if (notice) { QMetaObject::invokeMethod(flow, "keepNotice", Q_ARG(QVariant, QString("Something to read.")), Q_ARG(QVariant, QString("warning"))); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "deleteNotice"), 10000); }
        Hold hold(a.root); h.viewer.navigateDirectory(a.root);
        QTRY_COMPARE_WITH_TIMEOUT(textOf(h, "statusText"), QString("Opening a… Press Esc to cancel."), kWait);
        QMetaObject::invokeMethod(h.window, "wakeHud");
        const auto apart = [&] {
            if (!shown(h, "statusToast") || (notice && !shown(h, "deleteNotice"))) return false;
            const QRectF message = place(item(h, "statusToast"));
            for (const char* other : {"cullingBar", "deleteNotice", "topBar"}) if (shown(h, other) && place(item(h, other)).intersects(message)) return false;
            return QRectF(0, 0, h.window->width(), h.window->height()).contains(message);
        };
        QTRY_VERIFY_WITH_TIMEOUT(apart(), 10000); shot(h, QString("waiting-marks-%1-%2").arg(size.width()).arg(notice));
        if (size.width() > 1000) QVERIFY(shown(h, "cullingBar"));
        QTest::keyClick(h.window, Qt::Key_Escape); QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.directoryPending(), 10000); QVERIFY(h.viewer.isCurrentImage(c.path("p1.png")));
    }
    // C2A: where the help for a photo needs the room of the marks bar, the bar goes, and its button doesn't keep the keyboard unseen.
    void aMarksBarThatGoesGivesTheKeyboardBack() {
        App& h = *app; Folder folder; h.viewer.setFilmstripVisible(false); QVERIFY(start(folder)); h.viewer.open(folder.path("p2.png")); QVERIFY(failed(h, folder.path("p2.png")));
        QMetaObject::invokeMethod(h.window, "wakeHud"); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "cullingBar") && shown(h, "cullingNextUnreviewed"), 10000);
        item(h, "cullingNextUnreviewed")->forceActiveFocus(Qt::TabFocusReason); QCOMPARE(focused(h), QString("cullingNextUnreviewed"));
        h.viewer.setTextScale(2.0); h.window->resize(540, 360);
        QTRY_VERIFY_WITH_TIMEOUT(h.window->size() == QSize(540, 360) && !shown(h, "cullingBar"), 10000); QVERIFY(shown(h, "previewState"));
        QTRY_COMPARE_WITH_TIMEOUT(focused(h), QString("canvas"), 10000);
    }
    // C2A: "next unreviewed" goes on from the photo on screen like Next, so the folder that is waited for isn't wanted any more.
    void theNextUnreviewedPhotoOvertakesAFolder() {
        App& h = *app; Folder a("a"), c("c"); QVERIFY(c.good("p2.png")); QVERIFY(start(c)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        Hold hold(a.root); h.viewer.navigateDirectory(a.root); QTRY_VERIFY_WITH_TIMEOUT(hold.state->asked > 0, 10000); QVERIFY(h.viewer.directoryPending());
        h.viewer.trigger("next-unreviewed"); QVERIFY(!h.viewer.directoryPending());
        QVERIFY(opened(h, c.path("p2.png"))); QVERIFY(answersTooLate(hold));
        QVERIFY(h.viewer.isCurrentImage(c.path("p2.png"))); QCOMPARE(h.viewer.directory(), c.root); QCOMPARE(h.viewer.fileCount(), 3);
    }
    // C2A: until the folder of a tab is listed, the controller holds the list of the tab before. Nothing of that is opened here.
    void theNextUnreviewedPhotoIsNotAnotherTabs_data() {
        QTest::addColumn<bool>("photo"); QTest::newRow("a tab with a folder") << false; QTest::newRow("a tab with a photo") << true;
    }
    void theNextUnreviewedPhotoIsNotAnotherTabs() {
        QFETCH(bool, photo); App& h = *app; Folder there("there"), here("here"); QVERIFY(there.good("p2.png")); QVERIFY(here.good("p2.png"));
        if (photo) { QVERIFY(start(there)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait); } // otherwise it is the folder of init(), without photos
        QVERIFY(h.viewer.newTab()); QVERIFY(start(here)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        auto* culling = qobject_cast<CullingController*>(h.viewer.culling()); QVERIFY(culling);
        QSignalSpy none(culling, &CullingController::noneUnreviewed), found(culling, &CullingController::unreviewedFound);
        *listings = true; const auto go = qScopeGuard([&] { *listings = false; });
        QVERIFY(h.viewer.activateTab(0));
        if (photo) QTRY_VERIFY_WITH_TIMEOUT(h.viewer.isCurrentImage(there.path("p1.png")) && h.viewer.imageReady() && !h.viewer.directoryPending(), kWait); // its drive has answered
        else { QVERIFY(h.viewer.directoryPending()); QVERIFY(h.viewer.isCurrentImage(here.path("p1.png"))); }
        const QVariantList tabs = h.viewer.tabs(); QCOMPARE(tabs.size(), 2);
        h.viewer.trigger("next-unreviewed");
        QCOMPARE(none.size(), 1); QCOMPARE(none[0][0].toString(), photo ? QString("Opening folder there…") : QString("Opening folder Nothing yet…"));
        QCOMPARE(h.object("deleteFlow")->property("shownNotice").toString(), none[0][0].toString());
        QCOMPARE(h.viewer.tabs(), tabs); QCOMPARE(h.viewer.directoryPending(), !photo);
        *listings = false;
        if (photo) QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.navigating() && !h.viewer.directoryPending() && h.viewer.directory().endsWith(photo ? "there" : "Nothing yet"), kWait);
        QCOMPARE(found.size(), 0); QCOMPARE(h.viewer.tabs(), tabs);
        h.viewer.trigger("next-unreviewed"); // and now it is this folder's
        if (photo) { QVERIFY(opened(h, there.path("p2.png"))); QCOMPARE(none.size(), 1); }
        else { QCOMPARE(none.size(), 2); QCOMPARE(none[1][0].toString(), QString("There are no photos in this folder.")); }
    }
    // The same with one tab, while the folder of a photo that has been opened isn't listed yet.
    void theNextUnreviewedPhotoNeedsItsFolder_data() {
        QTest::addColumn<bool>("grid"); QTest::newRow("canvas, on the way to another folder") << false; QTest::newRow("grid") << true;
    }
    void theNextUnreviewedPhotoNeedsItsFolder() {
        QFETCH(bool, grid); App& h = *app; Folder here("here"), there("there"), slow("slow"); QVERIFY(there.good("p2.png")); QVERIFY(start(here)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        auto* culling = qobject_cast<CullingController*>(h.viewer.culling()); QVERIFY(culling);
        QSignalSpy none(culling, &CullingController::noneUnreviewed), found(culling, &CullingController::unreviewedFound);
        *listings = true; const auto go = qScopeGuard([&] { *listings = false; });
        h.viewer.open(there.path("p1.png")); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.isCurrentImage(there.path("p1.png")) && h.viewer.imageReady(), kWait);
        if (grid) { h.viewer.trigger("view-grid"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode") && flag(h, "gridScope") && !h.fileGrid.loading() && h.fileGrid.rowOf(there.path("p1.png")) >= 0, kWait); }
        else { h.viewer.navigateDirectory(slow.root); QVERIFY(h.viewer.directoryPending()); }
        h.viewer.trigger("next-unreviewed");
        QCOMPARE(none.size(), 1); QCOMPARE(none[0][0].toString(), QString("Opening folder there…")); QVERIFY(!h.viewer.directoryPending());
        *listings = false;
        QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.navigating() && h.viewer.directory().endsWith("there") && h.viewer.fileCount() == 3, kWait);
        QVERIFY(h.viewer.isCurrentImage(there.path("p1.png"))); QCOMPARE(found.size(), 0);
        if (grid) QTRY_VERIFY_WITH_TIMEOUT(gridAtRest(h) && h.fileGrid.pathAt(h.fileGrid.cursorRow()) == there.path("p1.png"), kWait);
        h.viewer.trigger("next-unreviewed"); // and now it is this folder's
        if (grid) QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.pathAt(h.fileGrid.cursorRow()), there.path("p2.png"), kWait); else QVERIFY(opened(h, there.path("p2.png")));
        QCOMPARE(none.size(), 1);
    }
    void theNextUnreviewedPhotoInATabThatIsGone() {
        App& h = *app; Folder gone("share/photos"), here("here"); QVERIFY(start(gone)); QVERIFY(h.viewer.newTab()); QVERIFY(start(here)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        if (!QDir(gone.dir.path()).rename("share", "share-away")) QSKIP("This system keeps the folder in its place");
        QVERIFY(h.viewer.activateTab(0)); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "tabUnavailableTitle") && !h.viewer.directoryPending() && !h.viewer.navigating(), kWait);
        QCOMPARE(textOf(h, "tabUnavailableTitle"), QString("photos is unavailable"));
        auto* culling = qobject_cast<CullingController*>(h.viewer.culling()); QVERIFY(culling); QSignalSpy none(culling, &CullingController::noneUnreviewed), found(culling, &CullingController::unreviewedFound);
        const QVariantList tabs = h.viewer.tabs(); h.viewer.trigger("next-unreviewed");
        QCOMPARE(none.size(), 1); QVERIFY2(none[0][0].toString().startsWith("This tab's folder is unavailable: "), qPrintable(none[0][0].toString()));
        QCOMPARE(found.size(), 0); QCOMPARE(h.viewer.tabs(), tabs); QVERIFY(shown(h, "tabUnavailableTitle"));
    }
    // A photo whose share is back opens by itself, but not over somebody who is on the way to another folder.
    void aShareThatComesBackWaitsForTheNewerMove_data() {
        QTest::addColumn<bool>("arrives"); QTest::newRow("who gets there") << true; QTest::newRow("who cancels") << false;
    }
    void aShareThatComesBackWaitsForTheNewerMove() {
        QFETCH(bool, arrives); App& h = *app; Folder folder("share/photos"), other("other"); QVERIFY(start(folder)); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        if (!QDir(folder.dir.path()).rename("share", "share-away")) QSKIP("This system keeps a folder that is watched in its place");
        auto* recovery = qobject_cast<RecoveryUx*>(h.viewer.recovery()); QVERIFY(recovery);
        h.viewer.open(folder.path("p3.png")); QVERIFY(failed(h, folder.path("p3.png"))); QTRY_VERIFY_WITH_TIMEOUT(recovery->folderLost(), 40000);
        QTRY_VERIFY2_WITH_TIMEOUT(textOf(h, "previewStateDetail").startsWith("Glancelot can't reach the folder of this photo."), qPrintable(textOf(h, "previewStateDetail")), 40000);
        Hold hold(other.root); h.viewer.navigateDirectory(other.root); QTRY_COMPARE_WITH_TIMEOUT(hold.state->asked.load(), 1, 10000);
        QVERIFY(QDir(folder.dir.path()).rename("share-away", "share")); QTRY_VERIFY_WITH_TIMEOUT(!recovery->folderLost(), 45000); // the watcher has seen it
        QCoreApplication::processEvents(); QVERIFY(h.viewer.directoryPending()); QVERIFY(!h.viewer.loading()); QVERIFY(!h.viewer.imageReady());
        if (arrives) { hold.release(); QVERIFY(opened(h, other.path("p1.png"))); }
        else { h.viewer.cancelDirectoryNavigation(); QVERIFY(opened(h, folder.path("p3.png"))); } // now nobody is in its way
    }
    // Next at the end of a folder that is away: one message, over the photo.
    void aLostFolderIsSaidOnce() {
        App& h = *app; Folder folder("share/photos"); QVERIFY(start(folder, "p3.png")); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        if (!QDir(folder.dir.path()).rename("share", "share-away")) QSKIP("This system keeps a folder that is watched in its place");
        QMetaObject::invokeMethod(h.window, "wakeHud"); h.viewer.next(); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.status(), RecoveryUx::lostFolderText(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "lostFolderNotice"), 10000); QVERIFY(h.viewer.imageReady()); QVERIFY(!shown(h, "emptyState"));
        // While the bars show, or the toast would be away for another reason.
        QMetaObject::invokeMethod(h.window, "wakeHud"); QVERIFY(flag(h, "hudVisible")); QCOMPARE(h.viewer.status(), RecoveryUx::lostFolderText());
        QVERIFY(!shown(h, "statusToast"));
        QVERIFY(QDir(folder.dir.path()).rename("share-away", "share"));
    }
    // It is there but may not be read. That is no matter of a drive, also after Retry.
    void aFolderThatMayNotBeReadSaysSo() {
        Folder folder; const auto normal = QFile::permissions(folder.root); const auto back = qScopeGuard([&] { QFile::setPermissions(folder.root, normal); });
        QVERIFY(updateSettings([&](QJsonObject& root) { root["windows"] = QJsonObject{{"9", QJsonObject{{"folder", folder.root}, {"image", folder.path("p1.png")}}}}; }).ok());
        QFile::setPermissions(folder.root, QFileDevice::Permissions{});
        if (!QDir(folder.root).entryList(QDir::Files).isEmpty()) QSKIP("This system, or this user, reads it all the same");
        App h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h)); h.viewer.setWindowSlot(9); h.viewer.restoreWindow();
        const QString hint = "Glancelot isn't allowed to read this folder, or it is a link. Check its permissions, then retry.";
        QTRY_COMPARE_WITH_TIMEOUT(buttons(h), QString("Retry*, Open a photo"), kWait); QCOMPARE(textOf(h, "emptyStateHint"), hint); shot(h, "not-allowed");
        press(h, "emptyStateAction"); QVERIFY(h.viewer.directoryPending()); QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.directoryPending() && !h.viewer.navigating(), kWait);
        QCOMPARE(buttons(h), QString("Retry*, Open a photo")); QCOMPARE(textOf(h, "emptyStateHint"), hint);
        QVERIFY(QFile::setPermissions(folder.root, normal)); press(h, "emptyStateAction"); QVERIFY(opened(h, folder.path("p1.png")));
    }
    void fitsEveryThemeAndSize_data() {
        QTest::addColumn<QString>("mode"); QTest::addColumn<bool>("contrast"); QTest::addColumn<qreal>("scale"); QTest::addColumn<QSize>("size"); QTest::addColumn<bool>("rtl");
        for (const char* mode : {"light", "dark"}) for (const bool contrast : {false, true}) for (const qreal scale : {1.0, 2.0}) for (const QSize size : {QSize(1180, 780), QSize(540, 360)})
            for (const bool rtl : {false, true}) if (!rtl || (!contrast && mode == QLatin1String("light")))
                QTest::addRow("%s%s-%d-%d%s", mode, contrast ? "-contrast" : "", int(scale * 100), size.width(), rtl ? "-rtl" : "") << mode << contrast << scale << size << rtl;
    }
    void fitsEveryThemeAndSize() {
        QFETCH(QString, mode); QFETCH(bool, contrast); QFETCH(qreal, scale); QFETCH(QSize, size); QFETCH(bool, rtl);
        App& h = *app; const QString row = QTest::currentDataTag(); QStringList problems;
        QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight); const auto back = qScopeGuard([] { QGuiApplication::setLayoutDirection(Qt::LeftToRight); });
        h.theme.setMode(mode); h.viewer.setHighContrast(contrast); h.viewer.setTextScale(scale); h.window->resize(size);
        const auto check = [&](const QString& what, bool both) {
            QMetaObject::invokeMethod(h.window, "wakeHud");
            if (!QTest::qWaitFor([&] { return h.window->size() == size && layoutProblem(h, both).isEmpty(); }, 10000)) problems << what + ": " + layoutProblem(h, both);
            shot(h, what + '-' + row);
        };
        check("empty", false);
        Folder folder; QVERIFY(start(folder)); h.viewer.open(folder.path("p2.png")); QVERIFY(failed(h, folder.path("p2.png"))); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "recoverySkip"), kWait);
        check("failed", false);
        h.viewer.trigger("view-combined"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode"), 10000); check("failed-both", true);
        h.viewer.trigger("view-preview"); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "combinedMode"), 10000);
        // A tab whose folder is away has the most to say, and so has the notice over a photo whose folder went away.
        Folder gone("Holiday in the mountains"), lost("share/photos"); QVERIFY(start(gone)); QVERIFY(h.viewer.newTab()); QVERIFY(start(lost, "p3.png")); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        QVERIFY(QDir(gone.root).removeRecursively()); QVERIFY(h.viewer.activateTab(0)); QTRY_COMPARE_WITH_TIMEOUT(buttons(h), QString("Retry*, Open a photo"), kWait);
        check("unavailable", false);
        QVERIFY(h.viewer.closeTab(0)); QVERIFY(opened(h, lost.path("p3.png"))); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        if (QDir(lost.dir.path()).rename("share", "share-away")) { // not every system moves a folder that is watched
            h.viewer.next(); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "lostFolderNotice"), kWait); check("lost", false); QVERIFY(QDir(lost.dir.path()).rename("share-away", "share"));
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join("; ")));
    }
};
QTEST_MAIN(RecoveryUxUiTests)
#include "recovery_ux_ui_tests.moc"
