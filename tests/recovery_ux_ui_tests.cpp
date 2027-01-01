// E4 (F061, NAV-08): a photo, a folder or a drive that can't be opened, through the shipped Main.qml with the real decoder. The person
// sees what happened for as long as it's true, with the next step at hand, and the window never waits for a drive. Everything happens
// in folders that are made here. With GLANCELOT_RECOVERY_SHOTS set, pictures go to the log as text.
#include "ui_test_support.hpp"
#include "drive_look.hpp"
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
#include <memory>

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
// Holds every question to a drive until it is let go.
struct Hold {
    struct State { std::atomic_bool held{true}; std::atomic_int asked{0}, onGui{0}, inside{0}; };
    std::shared_ptr<State> state = std::make_shared<State>();
    Hold() {
        drive_look::testHook = [state = state, gui = QThread::currentThread()](const QString&) {
            if (QThread::currentThread() == gui) { ++state->onGui; return; } // it would never end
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
    App() { engine.rootContext()->setContextProperty("capabilities", &capabilities); }
    ~App() { engine.rootContext()->setContextProperty("capabilities", static_cast<QObject*>(nullptr)); }
};
QQuickItem* item(Harness& h, const QString& name) { return named(h.window, name); }
bool shown(Harness& h, const QString& name) { auto* found = item(h, name); return found && found->isVisible(); }
QString textOf(Harness& h, const QString& name) { auto* found = item(h, name); return found ? found->property("text").toString() : QString("(not there)"); }
void press(Harness& h, const QString& name) { QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, sceneCenter(item(h, name))); }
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
// Empty when all that is shown can be read and pressed: inside the photo pane, clear of the bars and of each other.
QString layoutProblem(Harness& h, bool both) {
    QList<std::pair<QString, QRectF>> places;
    const QRectF window(0, 0, h.window->width(), h.window->height());
    for (const char* name : {"previewStateTitle", "previewStateDetail", "recoveryRetry", "recoverySkip", "recoveryFolder", "recoveryOpen", "lostFolderNotice",
                             "tabUnavailableTitle", "emptyStateReason", "emptyStateAction", "emptyStateOpen", "emptyStateHint"}) {
        if (!shown(h, name)) continue;
        auto* what = item(h, name); const QRectF box = place(what);
        if (box.width() < 8 || box.height() < 8) return QString("%1 has no room").arg(name);
        if (!window.adjusted(-1, -1, 1, 1).contains(box)) return QString("%1 leaves the window").arg(name);
        if (what->property("contentHeight").isValid() && what->height() + 0.5 < what->property("contentHeight").toReal()) return QString("%1 is cut off").arg(name);
        for (const auto& [other, taken] : places) if (const QRectF shared = taken.intersected(box); shared.width() > 1 && shared.height() > 1) return QString("%1 lies over %2").arg(name, other);
        if (!both) for (const char* bar : {"topBar", "filmstripList"}) if (shown(h, bar)) if (const QRectF shared = place(item(h, bar)).intersected(box); shared.width() > 1 && shared.height() > 1) return QString("%1 is under %2").arg(name, bar);
        QList<QQuickItem*> pending{what};
        while (!pending.isEmpty()) {
            auto* at = pending.takeFirst(); pending << at->childItems();
            if (QString(name).contains("Title") || !at->isVisible()) continue; // a long name may be shortened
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
        fs_watch::controllerTestHooks = &hooks;
        app = std::make_unique<App>(); QVERIFY(app->window); QVERIFY(activate(*app));
        mode = app->theme.property("mode").toString();
    }
    void init() {
        QTest::failOnWarning(QRegularExpression("\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign)|(Main|RecoveryState)\\.qml:.*[Bb]inding loop"));
        App& h = *app; deferred = false; *away = false;
        h.window->resize(1180, 780); h.viewer.setTextScale(1); h.viewer.setHighContrast(false); h.theme.setMode(mode); h.viewer.setFilmstripVisible(true); h.viewer.setBoundaryMode("stop");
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
        QCOMPARE(hold.state->onGui.load(), 0); qInfo("longest gap %lld ms", static_cast<long long>(longest));
        QVERIFY2(longest < 50, qPrintable(QString("the window stood still for %1 ms").arg(longest)));
        QCOMPARE(textOf(h, "tabUnavailableTitle"), QString("Opening photos…")); QCOMPARE(textOf(h, "emptyStateReason"), QString("Glancelot is still waiting for its drive to answer."));
        QVERIFY(shown(h, "emptyStateAction")); shot(h, "waiting-540");
        // Another photo opens, with its folder, while the drive still hasn't answered.
        h.viewer.open(other.path("p1.png")); QVERIFY(opened(h, other.path("p1.png"))); QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        QVERIFY(hold.state->held); hold.release();
        h.viewer.next(); QVERIFY(failed(h, other.path("p2.png"))); QCOMPARE(h.viewer.fileCount(), 3); // the late answer changes nothing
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
        QTRY_VERIFY_WITH_TIMEOUT(!shown(h, "lostFolderNotice"), 45000); QVERIFY(h.viewer.isCurrentImage(folder.path("p1.png"))); QTRY_COMPARE_WITH_TIMEOUT(focused(h), QString("canvas"), 10000);
    }
    void anEmptyFolderSaysItsName() {
        App& h = *app; QVERIFY(shown(h, "emptyState")); // where each case begins
        QCOMPARE(textOf(h, "tabUnavailableTitle"), QString("Nothing yet")); QCOMPARE(textOf(h, "emptyStateReason"), QString("There are no photos in this folder."));
        QCOMPARE(buttons(h), QString("Open folder*, Open a photo")); QVERIFY(!shown(h, "emptyStateHint"));
        press(h, "emptyStateAction"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode"), 10000);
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
            Hold hold; QVERIFY(h.viewer.activateTab(0)); QVERIFY(opened(h, first.path("p1.png"))); // although the question hangs
            QCOMPARE(hold.state->onGui.load(), 0); QTRY_COMPARE_WITH_TIMEOUT(hold.state->asked.load(), 1, 10000); QVERIFY(!h.viewer.directoryPending());
        }
        QTRY_COMPARE_WITH_TIMEOUT(told.size(), 1, 10000); QVERIFY(h.viewer.closeTab(1)); QVERIFY(opened(h, first.path("p1.png"))); QVERIFY(h.viewer.tabs().isEmpty());
    }
    void backDoesNotWaitForTheDrive() {
        Folder a("a"), b("b"), c("c"), d("d"); FolderHistory history; QSignalSpy asked(&history, &FolderHistory::navigationRequested);
        for (const auto* folder : {&a, &b, &c}) history.recordVisit(folder->root);
        {
            Hold hold; QVERIFY(history.navigateBack()); QCOMPARE(asked.size(), 0); QCOMPARE(hold.state->onGui.load(), 0);
            QTRY_COMPARE_WITH_TIMEOUT(asked.size(), 1, 10000); QVERIFY(hold.state->held); QCOMPARE(asked.last().first().toString(), b.root); // it goes there without the answer
        }
        // The view doesn't get there, and then opens another folder: the order goes on from where it was.
        history.recordVisit(c.root, c.path("p1.png")); history.recordVisit(d.root);
        QCOMPARE(history.currentDirectory(), d.root); QCOMPARE(history.backDirectory(), c.root); QCOMPARE(history.backCount(), 3); QVERIFY(!history.canGoForward());
        // Two presses go two folders back, and one that is gone is passed over.
        QVERIFY(QDir(c.root).removeRecursively()); asked.clear();
        QVERIFY(history.navigateBack()); QVERIFY(history.navigateBack()); QTRY_COMPARE_WITH_TIMEOUT(asked.size(), 2, 10000);
        QCOMPARE(asked[0].first().toString(), b.root); QCOMPARE(asked[1].first().toString(), a.root);
        history.recordVisit(a.root); QCOMPARE(history.currentDirectory(), a.root); QCOMPARE(history.forwardDirectory(), b.root); QVERIFY(!history.canGoBack());
        QVERIFY(history.navigateForward()); QTRY_COMPARE_WITH_TIMEOUT(asked.size(), 3, 10000); history.recordVisit(b.root); QCOMPARE(history.forwardDirectory(), d.root); QCOMPARE(history.backDirectory(), a.root);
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
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join("; ")));
    }
};
QTEST_MAIN(RecoveryUxUiTests)
#include "recovery_ux_ui_tests.moc"
