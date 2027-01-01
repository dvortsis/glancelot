// B1-FOLLOWUP: in the Both view, whatever opens a photo decides what the preview shows, and the grid's cursor goes to that photo.
// So the name shown and the file a command takes stay the same, whichever way the photo was opened.
// Runs the shipped ui/Main.qml on generated files; commands only mark or name files here, so nothing is moved. Two tests copy a file inside of their own folder.
#include "b1_followup_test_folder.hpp"
#include "directory_scan.hpp"
#include "glancelot/settings_file.hpp"
#include <QClipboard>
#include <QDropEvent>
#include <QMimeData>
#include <atomic>
#include <functional>
#include <thread>

using namespace glancelot;
using b1_followup::testFolder;
namespace {
constexpr int kWait = 10000;
// a/p1..p4.png and a/notes.txt; b/q1..q3.png, b/notes.txt and b/album/r1.png; c/readme.txt and c/second.txt; d/e/s1.png and nothing else in d.
// Photos are small, so they open quickly.
struct TwoFolders {
    QTemporaryDir root;
    TwoFolders() {
        for (const char* folder : {"a", "b", "b/album", "c", "d", "d/e"}) QDir(root.path()).mkdir(folder);
        for (const char* name : {"a/p1", "a/p2", "a/p3", "a/p4", "b/q1", "b/q2", "b/q3", "b/album/r1", "d/e/s1"}) paint(path(QString(name) + ".png"), 120);
        for (const char* name : {"a/notes.txt", "b/notes.txt", "c/readme.txt", "c/second.txt"}) { QFile file(path(name)); if (file.open(QIODevice::WriteOnly)) file.write("text"); }
    }
    static bool paint(const QString& to, int hue) {
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(QColor::fromHsv(hue, 110, 180));
        return image.save(to);
    }
    QString path(const QString& name) const {
        const QString path = root.filePath(name);
        if (testFolder.holds(path)) return path;
        QTest::qFail(qPrintable("Outside the test folder: " + path), __FILE__, __LINE__);
        return {};
    }
};
// The grid's own listing of one folder, row by row in reverse order, and only as far as the test allows. Other folders list at once.
// With `foldersFirst` the folder's subfolders are its first rows.
// For the harness constructed while it is alive.
struct HeldListing {
    std::shared_ptr<std::atomic_int> allowed = std::make_shared<std::atomic_int>(0);
    explicit HeldListing(const QString& folder, bool foldersFirst = false) {
        directory_scan::testSeam = {};
        auto& tuning = directory_scan::testSeam.tuning;
        tuning.patienceMs = 0; tuning.minArrivalRows = 1; tuning.batchRows = 1;
        directory_scan::testSeam.enumerator = [folder = QDir(folder).canonicalPath(), allowed = allowed, foldersFirst](const std::filesystem::path& directory, bool, std::stop_token cancel, std::size_t, const directory_scan::Sink& sink) {
            directory_scan::Outcome outcome;
            const QDir dir(directory_scan::displayPath(directory));
            auto names = dir.entryList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
            if (foldersFirst) std::stable_partition(names.begin(), names.end(), [&](const QString& name) { return QFileInfo(dir.filePath(name)).isDir(); });
            const bool held = dir.canonicalPath() == folder;
            for (int i = 0; i <= names.size(); ++i) {
                while (held && i >= allowed->load() && !cancel.stop_requested()) std::this_thread::yield();
                if (cancel.stop_requested()) { outcome = {}; outcome.cancelled = true; return outcome; }
                if (i == names.size()) break;
                DirectoryEntry entry;
                entry.path = directory / directory_scan::nativePath(names[i]);
                entry.kind = QFileInfo(dir.filePath(names[i])).isDir() ? EntryKind::Folder : names[i].endsWith(".png") ? EntryKind::Image : EntryKind::File;
                entry.meta = {std::int64_t(i + 1), std::uintmax_t(i + 1), true};
                if (!sink(std::move(entry))) { outcome = {}; outcome.cancelled = true; return outcome; }
            }
            return outcome;
        };
    }
    ~HeldListing() { release(); directory_scan::testSeam = {}; }
    void allow(int rows) { allowed->store(rows); }
    void release() { allowed->store(1000); }
};
}

class B1FollowupOpenedUiTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
    using Way = std::function<void(Harness&, TwoFolders&)>;
    static QString leaf(const QString& path) { return QFileInfo(path).fileName(); }
    static QString shown(Harness& h) { return leaf(h.window->property("previewItem").toString()); }
    static QString cursor(Harness& h) { return leaf(h.fileGrid.pathAt(h.fileGrid.cursorRow())); }
    static QString state(Harness& h) { return h.window->property("previewState").toString(); }
    static void call(Harness& h, const char* function, const QVariant& argument) { QVERIFY(QMetaObject::invokeMethod(h.window, function, Q_ARG(QVariant, argument))); }
    // What a command takes now, without waiting for anything.
    static QStringList taken(Harness& h) {
        if (!testFolder.allows(h)) return {"refused"};
        QObject* transfer = h.object("transferFlow");
        transfer->setProperty("clipboardPaths", QStringList());
        h.viewer.trigger("cut-selection");
        QStringList names;
        for (const QString& path : transfer->property("clipboardPaths").toStringList()) names << leaf(path);
        transfer->setProperty("clipboardPaths", QStringList());
        return names;
    }
    static void closeMenu(Harness& h) {
        QObject* menu = h.object("gridContextMenu");
        QTRY_VERIFY_WITH_TIMEOUT(menu->property("opened").toBool(), kWait);
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY_WITH_TIMEOUT(!menu->property("visible").toBool(), kWait);
    }
    // The grid has the keys, and no command or button there takes anything: each says so.
    static void nothingIsTaken(Harness& h) {
        QObject *notices = h.object("deleteFlow"), *rename = h.object("renameFlow"), *menu = h.object("gridContextMenu");
        const auto says = [&](const char* what, const std::function<void()>& act) {
            notices->setProperty("noticeText", QString());
            act();
            QVERIFY2(!notices->property("noticeText").toString().isEmpty(), what);
        };
        QVERIFY(flag(h, "gridScope"));
        const QString folder = h.viewer.directory(), photo = h.viewer.filePath();
        says("cut", [&] { QCOMPARE(taken(h), QStringList()); });
        if (QTest::currentTestFailed()) return;
        for (const char* command : {"copy-selection", "rename", "delete-selection", "grid-open"}) {
            says(command, [&] { h.viewer.trigger(command); });
            if (QTest::currentTestFailed()) return;
        }
        QVERIFY(h.object("transferFlow")->property("clipboardPaths").toStringList().isEmpty());
        QVERIFY(!rename->property("modal").toBool());
        if (QQuickItem* button = named(h.window, "gridMoveToTrash"); button && button->isVisible()) {
            says("delete button", [&] { QVERIFY(QMetaObject::invokeMethod(button, "clicked")); });
            if (QTest::currentTestFailed()) return;
        }
        QCOMPARE(notices->property("phase").toString(), QString());
        QCOMPARE(h.viewer.directory(), folder);
        QCOMPARE(h.viewer.filePath(), photo);
        h.viewer.trigger("copy-path"); // copying the path and export fall back to the photo that the preview names
        QCOMPARE(leaf(QDir::fromNativeSeparators(QGuiApplication::clipboard()->text())), leaf(photo));
        QVariant targets;
        QVERIFY(QMetaObject::invokeMethod(h.object("exportFlow"), "targets", Q_RETURN_ARG(QVariant, targets)));
        QCOMPARE(targets.toStringList(), QStringList{photo});
        QVERIFY(QMetaObject::invokeMethod(h.window->findChild<QQuickItem*>("photoGrid"), "contextAtCursor")); // the menu key
        QCOMPARE(menu->property("row").toInt(), -1);
        QVERIFY(menu->property("targets").toList().isEmpty());
        closeMenu(h);
    }
    static bool settled(Harness& h) { return !h.viewer.loading() && !h.viewer.navigating() && !h.fileGrid.loading() && !named(h.window, "photoGrid")->property("placeCursor").toBool(); }
    static void focusPane(Harness& h, const QString& pane) {
        call(h, "focusPane", pane);
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridScope") == (pane == "grid") && (pane == "grid" || h.canvas()->hasActiveFocus()), kWait);
    }
    // Real keys: only what the user does counts as a move by hand.
    static void moveByKeys(Harness& h, int row) {
        QTest::keyClick(h.window, Qt::Key_Home);
        for (int i = 0; i < row; ++i) QTest::keyClick(h.window, Qt::Key_Right);
        QCOMPARE(h.fileGrid.cursorRow(), row);
    }
    static QQuickItem* tileOf(Harness& h, int row) {
        for (QQuickItem* item : qvariant_cast<QQuickItem*>(named(h.window, "photoGridView")->property("contentItem"))->childItems())
            if (item->isVisible() && item->property("index").isValid() && item->property("index").toInt() == row) return item;
        return nullptr;
    }
    static void press(Harness& h, int row, Qt::MouseButton button, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QQuickItem* tile = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((tile = tileOf(h, row)) != nullptr, kWait);
        QTest::mouseClick(h.window, button, modifiers, sceneCenter(tile));
    }
    static void click(Harness& h, int row, Qt::KeyboardModifiers modifiers = Qt::NoModifier) { press(h, row, Qt::LeftButton, modifiers); }
    // Moves the grid's cursor by hand and waits for the preview to follow it.
    static void pickByHand(Harness& h, const QString& path) {
        focusPane(h, "grid");
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.fileGrid.rowOf(path) >= 0, kWait);
        moveByKeys(h, h.fileGrid.rowOf(path));
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(shown(h) == leaf(path) && settled(h) && state(h) != "loading", kWait);
        QCOMPARE(taken(h), QStringList{leaf(path)});
    }
    // The Both view with `photo` open and the cursor on it.
    static void startBoth(Harness& h, const QString& photo) {
        h.window->resize(1180, 780);
        h.viewer.setFilmstripVisible(false);
        h.viewer.open(photo);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady(), 15000);
        QVERIFY(activate(h));
        h.viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode") && settled(h) && cursor(h) == leaf(photo), kWait);
    }
    static void newTabWith(Harness& h, const QString& photo) {
        QVERIFY(h.viewer.newTab());
        h.viewer.open(photo);
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.viewer.imageReady() && h.fileGrid.rowOf(photo) >= 0, kWait);
    }
    static void drop(Harness& h, const QString& path) {
        QMimeData data;
        data.setUrls({QUrl::fromLocalFile(path)});
        const QPoint at = sceneCenter(h.canvas());
        QDragEnterEvent enter(at, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(h.window, &enter);
        QDropEvent dropped(at, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(h.window, &dropped);
    }
    // Every way a photo is opened. `before` is the item picked by hand first; `after` is what the preview must show, and commands take.
    struct Case { const char* name; Way prepare; const char* before; Way open; const char* after; };
    static QList<Case> cases() {
        const Way none = [](Harness&, TwoFolders&) {};
        const auto trigger = [](const char* id) -> Way { return [id](Harness& h, TwoFolders&) { h.viewer.trigger(id); }; };
        const auto invoke = [](const char* id) -> Way { return [id](Harness& h, TwoFolders&) { call(h, "invoke", QString(id)); }; };
        const auto tab = [](const char* photo) -> Way { return [photo](Harness& h, TwoFolders& f) { newTabWith(h, f.path(photo)); }; };
        const Way sameTab = [](Harness& h, TwoFolders&) { QVERIFY(h.viewer.newTab()); };
        const Way closeActive = [](Harness& h, TwoFolders&) { QVERIFY(h.viewer.closeTab(h.viewer.activeTab())); };
        const auto open = [](const char* photo) -> Way { return [photo](Harness& h, TwoFolders& f) { h.viewer.open(f.path(photo)); }; };
        const Way slideshow = [](Harness& h, TwoFolders&) { // what its timer calls
            QVERIFY(QMetaObject::invokeMethod(h.window, "startSlideshow"));
            QVERIFY(QMetaObject::invokeMethod(h.window, "slideshowStep"));
        };
        const Way wheel = [](Harness& h, TwoFolders&) { sendWheel(h, sceneCenter(h.canvas()), {}, QPoint(0, -120), Qt::NoModifier); };
        const Way rename = [](Harness& h, TwoFolders& f) {
            QVERIFY(QFile::rename(f.path("a/p2.png"), f.path("a/p2x.png")));
            h.viewer.reconcileRenamedPath(f.path("a/p2.png"), f.path("a/p2x.png"));
        };
        const Way remove = [](Harness& h, TwoFolders& f) { // what the wiring calls after a delete
            QVERIFY(QFile::remove(f.path("a/p2.png")));
            h.viewer.reconcileRemovedPaths({f.path("a/p2.png")});
        };
        const Way vanish = [](Harness& h, TwoFolders& f) { QVERIFY(QFile::remove(f.path("a/p2.png"))); h.viewer.trigger("refresh"); };
        const Way rewrite = [](Harness& h, TwoFolders& f) {
            QSignalSpy images(&h.viewer, &ViewerController::imageChanged);
            QVERIFY(TwoFolders::paint(f.path("a/p2.png"), 300));
            h.viewer.trigger("refresh");
            QTRY_VERIFY_WITH_TIMEOUT(!images.isEmpty(), kWait);
        };
        const auto address = [](const char* folder) -> Way { return [folder](Harness& h, TwoFolders& f) {
            h.viewer.setTreeVisible(true);
            QQuickItem* field = nullptr;
            QTRY_VERIFY_WITH_TIMEOUT((field = named(h.window, "folderAddress")) && field->isVisible(), kWait);
            field->forceActiveFocus();
            QTRY_VERIFY_WITH_TIMEOUT(field->hasActiveFocus(), kWait);
            field->setProperty("text", f.path(folder));
            QTest::keyClick(h.window, Qt::Key_Return);
        }; };
        const Way widerScope = [](Harness& h, TwoFolders& f) { // the folders above, so that there is a next folder
            h.viewer.openFolder(f.root.path());
            QTRY_VERIFY_WITH_TIMEOUT(settled(h) && leaf(h.viewer.filePath()) == "p1.png", kWait);
            h.viewer.next();
            QTRY_VERIFY_WITH_TIMEOUT(settled(h) && leaf(h.viewer.filePath()) == "p2.png", kWait);
        };
        return {
            {"tab, same folder", tab("a/p4.png"), "a/notes.txt", trigger("tab-previous"), "p2.png"},
            {"tab, same folder, from a photo", tab("a/p1.png"), "a/p4.png", trigger("tab-previous"), "p2.png"},
            {"tab, same photo", sameTab, "a/notes.txt", trigger("tab-previous"), "p2.png"},
            {"tab, other folder", tab("b/q2.png"), "b/notes.txt", trigger("tab-previous"), "p2.png"},
            {"tab, other folder, its photo gone", [tab](Harness& h, TwoFolders& f) { tab("b/q2.png")(h, f); QVERIFY(QFile::remove(f.path("a/p2.png"))); }, "b/notes.txt", trigger("tab-previous"), "p1.png"},
            {"new tab", none, "a/notes.txt", sameTab, "notes.txt"}, // a copy of where you are: nothing opens
            {"close tab, same folder", tab("a/p4.png"), "a/notes.txt", closeActive, "p2.png"},
            {"close tab, same photo", sameTab, "a/notes.txt", closeActive, "p2.png"},
            {"close tab, other folder", tab("b/q2.png"), "b/notes.txt", closeActive, "p2.png"},
            {"close another tab", tab("a/p4.png"), "a/notes.txt", [](Harness& h, TwoFolders&) { QVERIFY(h.viewer.closeTab(0)); }, "notes.txt"}, // nothing opens
            {"slideshow", none, "a/notes.txt", slideshow, "p3.png"},
            {"next", none, "a/notes.txt", invoke("next"), "p3.png"},
            {"previous", none, "a/notes.txt", invoke("previous"), "p1.png"},
            {"next folder", widerScope, "a/notes.txt", invoke("next-folder"), "q1.png"},
            {"wheel over the preview", none, "a/notes.txt", wheel, "p3.png"},
            {"folder tree", none, "a/notes.txt", [](Harness& h, TwoFolders& f) { h.viewer.openFolder(f.path("b")); }, "q1.png"}, // what a click on its row calls
            {"path bar", none, "a/notes.txt", address("b"), "q1.png"},
            {"path bar, folder without photos", none, "a/p4.png", address("c"), "readme.txt"}, // nothing opens: the grid's own item
            {"drop, same folder", none, "a/notes.txt", [](Harness& h, TwoFolders& f) { drop(h, f.path("a/p4.png")); }, "p4.png"},
            {"drop, same photo", none, "a/notes.txt", [](Harness& h, TwoFolders& f) { drop(h, f.path("a/p2.png")); }, "p2.png"},
            {"drop, other folder", none, "a/notes.txt", [](Harness& h, TwoFolders& f) { drop(h, f.path("b/q3.png")); }, "q3.png"},
            {"open, same folder", none, "a/notes.txt", open("a/p4.png"), "p4.png"}, // the file dialog, folder history and a start with a file call this
            {"open, other folder", none, "a/notes.txt", open("b/q3.png"), "q3.png"},
            {"reload after a change", none, "a/notes.txt", rewrite, "notes.txt"}, // the same photo behind it, so the cursor stays
            {"reload of the photo shown", none, "a/p2.png", rewrite, "p2.png"},
            {"gone from the disk", none, "a/p2.png", vanish, "p3.png"},
            {"rename of the open photo", none, "a/p2.png", rename, "p2x.png"},
            {"rename of the open photo, cursor elsewhere", none, "a/notes.txt", rename, "notes.txt"}, // the user put the cursor there
            {"delete, the next photo opens", none, "a/p2.png", remove, "p3.png"},
        };
    }
    static void addCases() {
        QTest::addColumn<int>("index");
        QTest::addColumn<int>("tabs");
        const auto all = cases();
        const int only = qEnvironmentVariableIntValue("GLANCELOT_B1FU_TABS"); // one CTest entry for each number of tabs
        for (int tabs : {1, 2}) if (only == 0 || only == tabs)
            for (int i = 0; i < all.size(); ++i) QTest::addRow("%s%s", all[i].name, tabs == 1 ? "" : ", one more tab") << i << tabs;
    }
    void openAndTake(const QString& pane) {
        QFETCH(int, index);
        const Case way = cases().at(index);
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        QFETCH(int, tabs);
        if (tabs == 2) QVERIFY(h.viewer.newTab()); // with two tabs the controller repeats tabsChanged after every change of state
        way.prepare(h, files);
        if (QTest::currentTestFailed()) return;
        pickByHand(h, files.path(way.before));
        if (QTest::currentTestFailed()) return;
        focusPane(h, pane);
        if (QTest::currentTestFailed()) return;
        // At every step on the way a command takes the item that is named, or nothing. Only while a folder is opening, when the
        // preview names nothing, the grid acts on its own item.
        QStringList wrong;
        const auto look = [&] {
            QVariant target;
            QMetaObject::invokeMethod(h.window, "actionTarget", Q_RETURN_ARG(QVariant, target));
            const QString current = leaf(target.toMap()["current"].toString());
            const bool opening = pane == "grid" && shown(h).isEmpty();
            if (!opening && !current.isEmpty() && h.window->property("focusRegion").toString() != "tree" && current != shown(h)) wrong << shown(h) + " shown, " + current + " taken";
        };
        way.open(h, files);
        if (QTest::currentTestFailed()) return;
        look();
        QTRY_VERIFY_WITH_TIMEOUT([&] { look(); return settled(h) && shown(h) == way.after; }(), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(cursor(h), QString(way.after), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(state(h), QString(QString(way.after).endsWith(".png") ? "" : "unsupported"), kWait);
        QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join("; ")));
        if (state(h).isEmpty()) QCOMPARE(leaf(h.viewer.filePath()), QString(way.after));
        focusPane(h, pane); // a drop and the path bar take the keys
        if (QTest::currentTestFailed()) return;
        QCOMPARE(taken(h), QStringList{way.after});
        QCOMPARE(shown(h), QString(way.after));
        // Moving the cursor by hand makes the preview follow it again.
        const QString other = h.fileGrid.pathAt(h.fileGrid.cursorRow() == 0 ? 1 : 0);
        focusPane(h, "grid");
        moveByKeys(h, h.fileGrid.rowOf(other));
        if (QTest::currentTestFailed()) return;
        QTRY_COMPARE_WITH_TIMEOUT(shown(h), leaf(other), kWait);
        QCOMPARE(taken(h), QStringList{leaf(other)});
    }
    // The folder tree in its own window, with the keys and its cursor on b, which isn't the folder that the main window shows. The main
    // window keeps `first` as its own focused item.
    static void treeInItsOwnWindow(Harness& h, TwoFolders& files, QQuickItem* first) {
        QVERIFY(first);
        h.viewer.setTreeVisible(true);
        h.viewer.setTreePinned(true);
        h.folders.browseComputer();
        h.folders.sync(h.viewer.snapshot());
        auto *tree = named(h.window, "folderTree"), *list = named(h.window, "folderList");
        QVERIFY(tree && list);
        int row = -1;
        const auto findRow = [&] {
            for (row = h.folders.rowCount() - 1; row >= 0; --row)
                if (const QString path = h.folders.rowInfo(row).value("path").toString(); !path.isEmpty() && QFileInfo(path) == QFileInfo(files.path("b"))) return true;
            return false;
        };
        QTRY_VERIFY_WITH_TIMEOUT(tree->isVisible() && findRow(), kWait);
        QVERIFY(h.monitor.detachPane("tree", h.viewer.displayManager()->displays().first().id));
        QTRY_VERIFY_WITH_TIMEOUT(tree->window() && tree->window() != h.window, kWait);
        mainHasTheKeys(h, first);
        if (QTest::currentTestFailed()) return;
        QVERIFY(QMetaObject::invokeMethod(tree, "focusList"));
        treeHasTheKeys(h, list);
        if (QTest::currentTestFailed()) return;
        QVERIFY(findRow());
        list->setProperty("currentIndex", row);
        QCOMPARE(taken(h), QStringList{"b"});
    }
    static void mainHasTheKeys(Harness& h, QQuickItem* first) {
        QTRY_VERIFY_WITH_TIMEOUT([&] { if (QGuiApplication::focusWindow() != h.window) h.window->requestActivate(); first->forceActiveFocus(Qt::TabFocusReason); return QGuiApplication::focusWindow() == h.window && first->hasActiveFocus(); }(), kWait);
        QCoreApplication::processEvents(); // whatever comes after the change of windows
    }
    static void treeHasTheKeys(Harness& h, QQuickItem* list) { // its window is made active, as a click on its title does
        QTRY_VERIFY_WITH_TIMEOUT([&] { if (QGuiApplication::focusWindow() != list->window()) list->window()->requestActivate(); return QGuiApplication::focusWindow() == list->window() && list->hasActiveFocus() && h.window->property("focusRegion").toString() == "tree"; }(), kWait);
    }
private slots:
    void initTestCase() {
        testFolder.use();
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = std::make_unique<QTemporaryDir>(); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); config.reset(); }

    void theOpenedPhotoIsShownAndTakenFromTheGrid_data() { addCases(); }
    void theOpenedPhotoIsShownAndTakenFromTheGrid() {
        if (qEnvironmentVariableIsSet("GLANCELOT_B1FU_SPLIT")) QSKIP("runs as its own tests, b1_followup_opened_grid_*");
        openAndTake("grid");
    }
    void theOpenedPhotoIsShownAndTakenFromThePreview_data() { addCases(); }
    void theOpenedPhotoIsShownAndTakenFromThePreview() {
        if (qEnvironmentVariableIsSet("GLANCELOT_B1FU_SPLIT")) QSKIP("runs as its own tests, b1_followup_opened_preview_*");
        openAndTake("preview");
    }
    // Start-up: a saved session, and a start with a file (each start of the program has its own window).
    void aStartInTheBothViewShowsItsPhoto_data() {
        QTest::addColumn<bool>("restored");
        QTest::newRow("saved session") << true;
        QTest::newRow("started with a file") << false;
    }
    void aStartInTheBothViewShowsItsPhoto() {
        QFETCH(bool, restored);
        TwoFolders files;
        QVERIFY(updateSettings([&](QJsonObject& s) { s["windows"] = QJsonObject{{"9", QJsonObject{{"folder", files.path("a")}, {"image", files.path("a/p3.png")}}}}; }).ok());
        Harness h;
        QVERIFY(h.window);
        h.window->resize(1180, 780);
        h.viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode"), kWait);
        if (restored) { h.viewer.setWindowSlot(9); h.viewer.restoreWindow(); } else h.viewer.open(files.path("a/p3.png"));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && settled(h) && cursor(h) == "p3.png", kWait);
        QVERIFY(activate(h));
        for (const char* pane : {"grid", "preview"}) {
            focusPane(h, pane);
            if (QTest::currentTestFailed()) return;
            QCOMPARE(state(h), QString());
            QCOMPARE(shown(h), QString("p3.png"));
            QCOMPARE(taken(h), QStringList{"p3.png"});
        }
    }
    void aTickedSelectionStaysWhenAPhotoOpens() {
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        newTabWith(h, files.path("a/p4.png"));
        if (QTest::currentTestFailed()) return;
        focusPane(h, "grid");
        click(h, h.fileGrid.rowOf(files.path("a/p1.png")));
        click(h, h.fileGrid.rowOf(files.path("a/p4.png")), Qt::ControlModifier);
        if (QTest::currentTestFailed()) return;
        const QStringList ticked = h.fileGrid.selectedPaths();
        QCOMPARE(ticked.size(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(shown(h) == "p4.png" && settled(h), kWait);
        h.viewer.trigger("view-preview");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "combinedMode") && h.fileGrid.count() == 0, kWait);
        h.viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode") && settled(h) && cursor(h) == "p4.png", kWait);
        QCOMPARE(h.fileGrid.selectedPaths(), ticked);
        h.viewer.trigger("tab-previous");
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && shown(h) == "p2.png" && state(h).isEmpty(), kWait);
        QCOMPARE(cursor(h), QString("p2.png"));
        QCOMPARE(h.fileGrid.selectedPaths(), ticked);
        QCOMPARE(taken(h), (QStringList{"p1.png", "p4.png"})); // the grid's own target
        focusPane(h, "preview");
        QCOMPARE(taken(h), QStringList{"p2.png"});
        call(h, "invoke", QString("next")); // onto p3, past the ticks
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && shown(h) == "p3.png", kWait);
        QCOMPARE(h.fileGrid.selectedPaths(), ticked);
        QCOMPARE(taken(h), QStringList{"p3.png"});
    }
    void theOpenedPhotoIsScrolledIntoView() {
        TwoFolders files;
        for (int i = 0; i < 90; ++i) QVERIFY(QFile::copy(files.path("a/p1.png"), files.path(QString("a/s%1.png").arg(i, 2, 10, QChar('0')))));
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        newTabWith(h, files.path("a/s89.png"));
        if (QTest::currentTestFailed()) return;
        QQuickItem* view = named(h.window, "photoGridView");
        QVERIFY(view->property("contentY").toDouble() > view->height());
        h.viewer.trigger("tab-previous");
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && cursor(h) == "p2.png", kWait);
        QTRY_VERIFY_WITH_TIMEOUT(view->property("contentY").toDouble() < view->height(), kWait);
    }
    void aPhotoTheFilterHidesIsStillShownAndTaken_data() {
        QTest::addColumn<bool>("otherFolder");
        QTest::newRow("same folder") << false;
        QTest::newRow("other folder") << true;
    }
    void aPhotoTheFilterHidesIsStillShownAndTaken() {
        QFETCH(bool, otherFolder);
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        newTabWith(h, files.path(otherFolder ? "b/q1.png" : "a/p4.png"));
        if (QTest::currentTestFailed()) return;
        focusPane(h, "grid");
        h.fileGrid.setFilter(otherFolder ? "notes" : "p4", true); // a kept filter, so it also applies to the tab's folder
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.count() == 1 && settled(h), kWait);
        const QString own = otherFolder ? "notes.txt" : "p4.png";
        pickByHand(h, h.fileGrid.pathAt(0));
        if (QTest::currentTestFailed()) return;
        h.viewer.trigger("tab-previous");
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.viewer.imageReady() && leaf(h.viewer.filePath()) == "p2.png" && cursor(h) == own, kWait);
        QCoreApplication::processEvents(); // the queued look at the cursor
        QCOMPARE(shown(h), QString("p2.png"));
        QCOMPARE(state(h), QString());
        nothingIsTaken(h); // the preview names p2, and nobody chose the item under the cursor since
        if (QTest::currentTestFailed()) return;
        focusPane(h, "preview");
        QCOMPARE(taken(h), QStringList{"p2.png"});
        focusPane(h, "grid");
        h.fileGrid.setFilter("no-such-name", true); // the grid's own item goes too, which is no move by hand
        QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.count(), 0, kWait);
        QCoreApplication::processEvents(); // the queued look at the cursor
        QCOMPARE(shown(h), QString("p2.png"));
        QCOMPARE(taken(h), QStringList());
        h.fileGrid.clearFilter(); // now it is listed, so the cursor goes to it
        QTRY_COMPARE_WITH_TIMEOUT(cursor(h), QString("p2.png"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(shown(h), QString("p2.png"), kWait);
        QCOMPARE(taken(h), QStringList{"p2.png"});
    }
    // The listing of the opened photo's folder starts with the folder that the user came from, and the grid selects it. Until the
    // photo's own row arrives nobody chose that folder, so the grid takes nothing. A click on it chooses it.
    void theFolderJustLeftIsNotTaken_data() {
        QTest::addColumn<int>("way");
        QTest::addColumn<QString>("then");
        const QStringList ways{"tab switch", "closing the tab", "drop", "open", "tree"};
        for (int i = 0; i < ways.size(); ++i) QTest::addRow("%s", qPrintable(ways[i])) << i << "listed";
        for (const char* then : {"click", "right-click"}) QTest::addRow("tab switch, then a %s", then) << 0 << then;
    }
    void theFolderJustLeftIsNotTaken() {
        QFETCH(int, way); QFETCH(QString, then);
        const QString target = way == 4 ? "q1.png" : "q2.png";
        TwoFolders files;
        HeldListing listing(files.path("b"), true);
        listing.release();
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("b/q2.png"));
        if (QTest::currentTestFailed()) return;
        newTabWith(h, files.path("b/album/r1.png"));
        if (QTest::currentTestFailed()) return;
        pickByHand(h, files.path("b/album/r1.png"));
        if (QTest::currentTestFailed()) return;
        listing.allow(1);
        if (way == 0) h.viewer.trigger("tab-previous");
        else if (way == 1) QVERIFY(h.viewer.closeTab(h.viewer.activeTab()));
        else if (way == 2) drop(h, files.path("b/q2.png"));
        else if (way == 3) h.viewer.open(files.path("b/q2.png"));
        else h.viewer.openFolder(files.path("b"));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && !h.viewer.navigating() && leaf(h.viewer.filePath()) == target && h.fileGrid.count() == 1 && cursor(h) == "album", kWait);
        QCoreApplication::processEvents(); // whatever the row queued
        QCOMPARE(shown(h), target);
        focusPane(h, "preview");
        if (QTest::currentTestFailed()) return;
        QCOMPARE(taken(h), QStringList{target});
        focusPane(h, "grid");
        if (QTest::currentTestFailed()) return;
        QCOMPARE(h.fileGrid.selectedPaths().size(), 1);
        if (then == "listed") {
            nothingIsTaken(h);
            if (QTest::currentTestFailed()) return;
        } else {
            press(h, 0, then == "click" ? Qt::LeftButton : Qt::RightButton);
            if (QTest::currentTestFailed()) return;
            if (then == "right-click") {
                QCOMPARE(h.object("gridContextMenu")->property("targets").toStringList(), QStringList{h.fileGrid.pathAt(0)});
                closeMenu(h);
                if (QTest::currentTestFailed()) return;
            }
            QTRY_COMPARE_WITH_TIMEOUT(shown(h), QString("album"), kWait);
            QCOMPARE(taken(h), QStringList{"album"});
        }
        listing.release();
        const QString after = then == "listed" ? target : QString("album");
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.fileGrid.count() == 5 && cursor(h) == after, kWait);
        QCoreApplication::processEvents(); // whatever the listing queued
        QCOMPARE(shown(h), after);
        QCOMPARE(cursor(h), after);
        QCOMPARE(taken(h), QStringList{after});
    }
    // A filter hides the opened photo. The item under the cursor is selected already, and choosing it again takes it.
    void choosingTheSelectedItemAgainTakesIt_data() {
        QTest::addColumn<QString>("way");
        for (const char* way : {"click", "right-click", "Ctrl+Space", "Home", "select-all", "invert-selection"}) QTest::newRow(way) << way;
    }
    void choosingTheSelectedItemAgainTakesIt() {
        QFETCH(QString, way);
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        newTabWith(h, files.path("a/p4.png"));
        if (QTest::currentTestFailed()) return;
        h.fileGrid.setFilter("p4", true);
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.count() == 1 && settled(h), kWait);
        pickByHand(h, files.path("a/p4.png"));
        if (QTest::currentTestFailed()) return;
        h.viewer.trigger("tab-previous");
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.viewer.imageReady() && shown(h) == "p2.png" && cursor(h) == "p4.png", kWait);
        QCoreApplication::processEvents(); // the queued look at the cursor
        QCOMPARE(h.fileGrid.selectedPaths().size(), 1);
        QCOMPARE(taken(h), QStringList());
        if (way == "click" || way == "right-click") press(h, 0, way == "click" ? Qt::LeftButton : Qt::RightButton);
        else if (way == "Home") QTest::keyClick(h.window, Qt::Key_Home);
        else if (way == "Ctrl+Space") QTest::keyClick(h.window, Qt::Key_Space, Qt::ControlModifier);
        else {
            if (way == "invert-selection") { h.fileGrid.clearSelection(); QCOMPARE(taken(h), QStringList()); }
            h.viewer.trigger(way);
        }
        if (QTest::currentTestFailed()) return;
        if (way == "right-click") closeMenu(h);
        QTRY_COMPARE_WITH_TIMEOUT(shown(h), QString("p4.png"), kWait);
        QCOMPARE(taken(h), QStringList{"p4.png"});
    }
    // The rule belongs to the Both view: alone, the grid has no photo beside it, and commands take its own item.
    void theGridAloneTakesItsOwnItem() {
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        h.viewer.trigger("view-grid");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode") && !flag(h, "combinedMode") && settled(h), kWait);
        QVERIFY(QMetaObject::invokeMethod(named(h.window, "photoGrid"), "focusGrid"));
        h.fileGrid.setFilter("notes", true);
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.count() == 1 && settled(h), kWait);
        click(h, 0);
        QCOMPARE(taken(h), QStringList{"notes.txt"});
        h.viewer.open(files.path("a/p3.png"));
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.viewer.imageReady() && leaf(h.viewer.filePath()) == "p3.png", kWait);
        QCoreApplication::processEvents(); // the queued look at the cursor
        QVERIFY(flag(h, "gridMode") && flag(h, "gridScope"));
        QCOMPARE(taken(h), QStringList{"notes.txt"});
    }
    void tickedFilesAreStillTakenWhileTheFilterHidesThePhoto_data() {
        QTest::addColumn<bool>("both");
        QTest::newRow("two ticked") << true;
        QTest::newRow("one ticked, the cursor on another") << false;
    }
    void tickedFilesAreStillTakenWhileTheFilterHidesThePhoto() {
        QFETCH(bool, both);
        TwoFolders files;
        QVERIFY(QFile::copy(files.path("a/notes.txt"), files.path("a/notes2.txt")));
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        newTabWith(h, files.path("a/p4.png"));
        if (QTest::currentTestFailed()) return;
        focusPane(h, "grid");
        h.fileGrid.setFilter("notes", true);
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.count() == 2 && settled(h), kWait);
        click(h, h.fileGrid.rowOf(files.path("a/notes.txt")));
        for (int i = 0; i < (both ? 1 : 2); ++i) click(h, h.fileGrid.rowOf(files.path("a/notes2.txt")), Qt::ControlModifier);
        if (QTest::currentTestFailed()) return;
        const QStringList ticked = both ? QStringList{"notes.txt", "notes2.txt"} : QStringList{"notes.txt"};
        QCOMPARE(h.fileGrid.selectedPaths().size(), ticked.size());
        QCOMPARE(cursor(h), QString("notes2.txt"));
        h.viewer.trigger("tab-previous");
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.viewer.imageReady() && shown(h) == "p2.png", kWait);
        QCoreApplication::processEvents(); // the queued look at the cursor
        QCOMPARE(taken(h), ticked);
        QObject* rename = h.object("renameFlow");
        h.viewer.trigger("rename"); // one item: the only one ticked, never the cursor's
        QCOMPARE(rename->property("modal").toBool(), !both);
        if (both) QVERIFY(!h.object("deleteFlow")->property("noticeText").toString().isEmpty());
        else QCOMPARE(leaf(rename->property("renameTargetPath").toString()), QString("notes.txt"));
    }
    // The open photo is deleted by another program while the user is on another file, and the photo that opens by itself is hidden.
    void aPhotoThatOpensByItselfBehindTheFilterTakesNothing() {
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        focusPane(h, "grid");
        h.fileGrid.setFilter("notes", true);
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.count() == 1 && settled(h), kWait);
        click(h, 0);
        if (QTest::currentTestFailed()) return;
        QTRY_COMPARE_WITH_TIMEOUT(shown(h), QString("notes.txt"), kWait);
        QCOMPARE(taken(h), QStringList{"notes.txt"});
        QVERIFY(QFile::remove(files.path("a/p2.png")));
        h.viewer.trigger("refresh");
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.viewer.imageReady() && shown(h) == "p3.png", kWait);
        QCoreApplication::processEvents(); // the queued look at the cursor
        QCOMPARE(cursor(h), QString("notes.txt"));
        nothingIsTaken(h);
        if (QTest::currentTestFailed()) return;
        focusPane(h, "preview");
        QCOMPARE(taken(h), QStringList{"p3.png"});
        focusPane(h, "grid");
        click(h, 0);
        QTRY_COMPARE_WITH_TIMEOUT(shown(h), QString("notes.txt"), kWait);
        QCOMPARE(taken(h), QStringList{"notes.txt"});
    }
    // Windows paths ignore case, and the preview keeps the spelling that the photo was opened with.
    void aPhotoOpenedInAnotherSpellingIsTaken() {
#ifndef Q_OS_WIN
        QSKIP("Here another spelling is another file.");
#endif
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        h.viewer.open(files.path("b/q3.png").toUpper());
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.viewer.imageReady() && cursor(h) == "q3.png", kWait);
        focusPane(h, "grid");
        if (QTest::currentTestFailed()) return;
        QCOMPARE(shown(h), QString("Q3.PNG"));
        QCOMPARE(taken(h), QStringList{"q3.png"});
    }
    // A right-click on a ticked file that isn't under the cursor: the ticks stay, and the cursor and the preview go to the file pressed.
    void aRightClickOnAnotherTickedFileShowsIt() {
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        focusPane(h, "grid");
        click(h, h.fileGrid.rowOf(files.path("a/p1.png")));
        click(h, h.fileGrid.rowOf(files.path("a/p4.png")), Qt::ControlModifier);
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && shown(h) == "p4.png", kWait);
        press(h, h.fileGrid.rowOf(files.path("a/p1.png")), Qt::RightButton);
        closeMenu(h);
        if (QTest::currentTestFailed()) return;
        QCOMPARE(cursor(h), QString("p1.png"));
        QTRY_COMPARE_WITH_TIMEOUT(shown(h), QString("p1.png"), kWait);
        QCOMPARE(taken(h), (QStringList{"p1.png", "p4.png"}));
    }
    // The grid is detached and has two files ticked. Keys that go to the "changed on disk" message in the main window belong to the photo.
    void theChangedMessageTakesTheKeysFromADetachedGrid() {
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        h.monitor.setControllerWindow(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        { QFile photo(files.path("a/p2.png")); QVERIFY(photo.open(QIODevice::WriteOnly | QIODevice::Truncate)); photo.write("not a photo any more"); }
        QQuickItem *notice = named(h.window, "changedPhotoNotice"), *scroller = named(h.window, "changedPhotoScroller"), *grid = named(h.window, "photoGrid");
        QVERIFY(notice && scroller && grid);
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), 20000);
        QVERIFY(h.monitor.detachPane("grid", h.viewer.displayManager()->displays().first().id));
        QTRY_VERIFY_WITH_TIMEOUT(grid->window() && grid->window() != h.window, kWait);
        h.viewer.setTextScale(2);
        int height = 340;
        const auto tooSmallForTheText = [&] { // so Tab reaches the message; how small that is depends on the font
            if (notice->property("overflows").toBool()) return notice->isVisible();
            if (height > 160) h.window->resize(480, height -= 20);
            return false;
        };
        const auto sizes = [&] { return QString("window %1x%2, visible %3, message %4 high, text %5 of %6").arg(h.window->width()).arg(h.window->height()).arg(notice->isVisible()).arg(notice->height()).arg(scroller->property("contentHeight").toReal()).arg(scroller->height()); };
        QTRY_VERIFY2_WITH_TIMEOUT(tooSmallForTheText(), qPrintable(sizes()), kWait);
        const auto tabToTheMessage = [&] { // again if the new window becomes active only now
            if (QGuiApplication::focusWindow() != h.window) { h.window->requestActivate(); return false; }
            if (!scroller->hasActiveFocus()) { focusCanvas(h); QTest::keyClick(h.window, Qt::Key_Tab); }
            return scroller->hasActiveFocus();
        };
        QTRY_VERIFY_WITH_TIMEOUT(tabToTheMessage(), kWait);
        grid->window()->requestActivate();
        QVERIFY(QMetaObject::invokeMethod(grid, "focusGrid"));
        QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == grid->window() && flag(h, "gridScope"), kWait);
        QVERIFY(QMetaObject::invokeMethod(grid, "select", Q_ARG(QVariant, h.fileGrid.rowOf(files.path("a/notes.txt"))), Q_ARG(QVariant, int(DirectoryEntryModel::Replace))));
        QVERIFY(QMetaObject::invokeMethod(grid, "select", Q_ARG(QVariant, h.fileGrid.rowOf(files.path("a/p2.png"))), Q_ARG(QVariant, int(DirectoryEntryModel::Toggle))));
        QCOMPARE(taken(h), (QStringList{"notes.txt", "p2.png"}));
        h.window->requestActivate(); // the message still has the focus of the main window
        QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == h.window && scroller->hasActiveFocus() && !flag(h, "gridScope"), kWait);
        QCOMPARE(taken(h), QStringList{"p2.png"});
    }
    void aCommandOutsideTheTestFolderIsRefused() {
        TwoFolders files;
        QVERIFY(testFolder.holds(files.path("a/p1.png")) && testFolder.holds(files.path("a/not there yet/x.png")));
        QVERIFY(testFolder.holds(QFileInfo(files.root.path()).path())); // one folder up is still inside
        const QString outside = QDir(files.root.path()).filePath("../../../x.png");
        QVERIFY(!testFolder.holds(outside) && !testFolder.holds(QDir::rootPath()) && !testFolder.holds(QString()));
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        QVERIFY(testFolder.allows(h));
    }
    // A folder entered or left in the grid is a move by hand: the grid places the cursor, and the preview follows it.
    void theGridPlacesItsOwnCursorWhenItChangesFolder_data() {
        QTest::addColumn<int>("tabs");
        QTest::newRow("one tab") << 1;
        QTest::newRow("two tabs") << 2;
    }
    void theGridPlacesItsOwnCursorWhenItChangesFolder() {
        QFETCH(int, tabs);
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("b/q2.png"));
        if (QTest::currentTestFailed()) return;
        if (tabs == 2) QVERIFY(h.viewer.newTab());
        focusPane(h, "grid");
        QTest::keyClick(h.window, Qt::Key_Backspace);
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && cursor(h) == "b", kWait);
        QTRY_COMPARE_WITH_TIMEOUT(shown(h), QString("b"), kWait);
        QCOMPARE(state(h), QString("folder"));
        QCOMPARE(taken(h), QStringList{"b"});
        QTest::keyClick(h.window, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && cursor(h) == "album" && leaf(h.viewer.filePath()) == "q1.png", kWait);
        QTRY_COMPARE_WITH_TIMEOUT(shown(h), QString("album"), kWait);
        QCOMPARE(taken(h), QStringList{"album"});
        call(h, "invoke", QString("next")); // a step after that opens a photo as always
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && shown(h) == "q2.png" && cursor(h) == "q2.png", kWait);
    }
    // Only the first photo of the folder that the user entered from the grid stays behind the grid's cursor. A photo that opens by
    // itself for another reason is shown like any other.
    void onlyTheEnteredFoldersFirstPhotoStaysBehindTheCursor_data() {
        QTest::addColumn<QString>("folder");
        QTest::addColumn<bool>("away");
        QTest::newRow("the tree opens the same folder") << "b" << false;
        QTest::newRow("path bar to another folder and back") << "b" << true;
        QTest::newRow("the entered folder is gone") << "b/empty" << false;
    }
    void onlyTheEnteredFoldersFirstPhotoStaysBehindTheCursor() {
        QFETCH(QString, folder); QFETCH(bool, away);
        TwoFolders files;
        QVERIFY(QDir(files.path("b")).mkdir("empty"));
        const QString path = files.path(folder);
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("b/q2.png"));
        if (QTest::currentTestFailed()) return;
        focusPane(h, "grid");
        if (folder == "b") {
            QTest::keyClick(h.window, Qt::Key_Backspace);
            QTRY_VERIFY_WITH_TIMEOUT(settled(h) && cursor(h) == "b", kWait);
        } else {
            moveByKeys(h, h.fileGrid.rowOf(path));
            if (QTest::currentTestFailed()) return;
        }
        QTest::keyClick(h.window, Qt::Key_Return);
        if (away) {
            QTRY_VERIFY_WITH_TIMEOUT(settled(h) && cursor(h) == "album" && leaf(h.viewer.filePath()) == "q1.png", kWait);
            h.viewer.navigateDirectory(files.path("a"));
            QTRY_VERIFY_WITH_TIMEOUT(settled(h) && leaf(h.viewer.filePath()) == "p1.png" && shown(h) == "p1.png", kWait);
            pickByHand(h, files.path("a/notes.txt")); // so that only the next opening can say "opened"
            if (QTest::currentTestFailed()) return;
            h.viewer.navigateDirectory(path);
        } else if (folder == "b") h.viewer.openFolder(path);
        else {
            QTRY_VERIFY_WITH_TIMEOUT(settled(h) && !h.viewer.directoryPending() && leaf(h.fileGrid.directory()) == "empty" && h.viewer.filePath().isEmpty(), kWait);
            QVERIFY(QDir().rmdir(path));
            h.viewer.reconcileRemovedPaths({path});
        }
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.viewer.imageReady() && leaf(h.viewer.filePath()) == "q1.png" && cursor(h) == "q1.png", kWait);
        QCOMPARE(shown(h), QString("q1.png"));
        QCOMPARE(h.window->property("previewSource").toString(), QString("opened"));
    }
    // The tab's photo wins over the cursor that the grid places itself, whenever the new folder's listing arrives: at once, or held
    // back until the photo is open, whole or with some of the other rows first.
    void aTabInAnotherFolderShowsItsPhoto_data() {
        QTest::addColumn<QString>("target");
        QTest::addColumn<QString>("from");
        QTest::addColumn<int>("held"); // -1: not held, else how many rows come before the rest
        for (int held : {-1, 0, 1}) {
            const char* order = held < 0 ? "listing at once" : held == 0 ? "listing held back" : "one row first";
            QTest::addRow("parent, %s", order) << "b/q2.png" << "b/album/r1.png" << held;
            QTest::addRow("child, %s", order) << "b/album/r1.png" << "b/q2.png" << held;
            QTest::addRow("sibling, %s", order) << "a/p2.png" << "b/q2.png" << held;
        }
    }
    void aTabInAnotherFolderShowsItsPhoto() {
        QFETCH(QString, target); QFETCH(QString, from); QFETCH(int, held);
        TwoFolders files;
        HeldListing listing(QFileInfo(files.path(target)).path());
        listing.release();
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path(target));
        if (QTest::currentTestFailed()) return;
        newTabWith(h, files.path(from));
        if (QTest::currentTestFailed()) return;
        pickByHand(h, files.path(from));
        if (QTest::currentTestFailed()) return;
        if (held >= 0) listing.allow(held);
        h.viewer.trigger("tab-previous");
        if (held >= 0) {
            QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && !h.viewer.navigating() && leaf(h.viewer.filePath()) == leaf(target) && h.fileGrid.directory() == h.viewer.directory(), kWait);
            QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.count(), held, kWait);
            QCoreApplication::processEvents(); // whatever the rows queued
            QCOMPARE(shown(h), leaf(target));
            listing.release();
        }
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.viewer.imageReady() && cursor(h) == leaf(target), kWait);
        QCoreApplication::processEvents(); // whatever the listing queued
        QCOMPARE(cursor(h), leaf(target));
        QCOMPARE(shown(h), leaf(target));
        QCOMPARE(state(h), QString());
        QCOMPARE(taken(h), QStringList{leaf(target)});
    }
    // Entering a folder from the grid leaves the cursor to the grid, but a photo that someone names there is still shown.
    void aPhotoNamedInAFolderJustEnteredIsShown_data() {
        QTest::addColumn<QString>("folder");
        QTest::addColumn<QString>("way");
        QTest::addColumn<QString>("after");
        QTest::newRow("dropped before the folder opened") << "b" << "at once" << "q3.png";
        QTest::newRow("dropped before the listing arrived") << "b" << "held" << "q3.png";
        QTest::newRow("only subfolders, a step to the next folder") << "d" << "next" << "s1.png";
        QTest::newRow("only subfolders, a drop from one") << "d" << "drop" << "s1.png";
        QTest::newRow("only subfolders, a drop of a photo the grid lacks") << "d" << "new" << "new.png";
    }
    void aPhotoNamedInAFolderJustEnteredIsShown() {
        QFETCH(QString, folder); QFETCH(QString, way); QFETCH(QString, after);
        TwoFolders files;
        HeldListing listing(files.path(folder));
        if (way != "at once" && way != "held") listing.release();
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        focusPane(h, "grid");
        QTest::keyClick(h.window, Qt::Key_Backspace);
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && cursor(h) == "a", kWait);
        moveByKeys(h, h.fileGrid.rowOf(files.path(folder)));
        if (QTest::currentTestFailed()) return;
        QTest::keyClick(h.window, Qt::Key_Return);
        const auto entered = [&] { return !h.viewer.directoryPending() && !h.viewer.navigating() && leaf(h.fileGrid.directory()) == folder; };
        if (way == "at once") {
            drop(h, files.path("b/q3.png"));
            listing.release();
        } else if (way == "held") {
            QTRY_VERIFY_WITH_TIMEOUT(entered() && leaf(h.viewer.filePath()) == "q1.png", kWait);
            drop(h, files.path("b/q3.png"));
            QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && !h.viewer.navigating() && shown(h) == after, kWait);
            QCOMPARE(h.fileGrid.count(), 0);
            listing.release();
        } else {
            QTRY_VERIFY_WITH_TIMEOUT(entered() && settled(h) && cursor(h) == "e" && shown(h) == "e", kWait);
            if (way == "next") { // the first finds no photo here and stays
                call(h, "invoke", QString("next"));
                call(h, "invoke", QString("next-folder"));
            }
            else if (way == "drop") drop(h, files.path("d/e/s1.png"));
            else {
                listing.allow(0); // the watcher reports the photo soon, but the grid's listing takes longer
                QVERIFY(TwoFolders::paint(files.path("d/new.png"), 40));
                drop(h, files.path("d/new.png"));
                // The grid doesn't have the photo yet. The preview does, and the cursor follows with the row.
                QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.navigating() && h.viewer.imageReady() && shown(h) == after, kWait);
                QCOMPARE(h.fileGrid.rowOf(files.path("d/new.png")), -1);
                focusPane(h, "preview");
                QCOMPARE(taken(h), QStringList{after});
                QCOMPARE(h.fileGrid.rowOf(files.path("d/new.png")), -1);
                listing.release();
                h.viewer.trigger("refresh");
            }
        }
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.viewer.imageReady() && shown(h) == after && cursor(h) == after, kWait);
        QCoreApplication::processEvents(); // whatever the listing queued
        QCOMPARE(shown(h), after);
        for (const char* pane : {"grid", "preview"}) {
            focusPane(h, pane);
            if (QTest::currentTestFailed()) return;
            QCOMPARE(taken(h), QStringList{after});
        }
    }
    // The controller says it once for every photo that someone opens, and never for one that is only read again or renamed.
    void theControllerSaysThatAPhotoWasOpened() {
        TwoFolders files;
        ViewerController viewer;
        QSignalSpy opened(&viewer, &ViewerController::photoOpened);
        const auto check = [&](const char* what, const QString& photo, bool automatic, const std::function<void()>& act) {
            opened.clear();
            act();
            const bool done = QTest::qWaitFor([&] { return !viewer.navigating() && !viewer.loading() && leaf(viewer.filePath()) == photo && viewer.imageReady(); }, kWait);
            QVERIFY2(done, what);
            QVERIFY2(opened.size() == 1, qPrintable(QString("%1: sent %2 times").arg(what).arg(opened.size())));
            QCOMPARE(leaf(opened[0][0].toString()), photo);
            QVERIFY2(opened[0][1].toBool() == automatic, what);
        };
        const auto quiet = [&](const char* what, const QString& photo, const std::function<void()>& act) {
            opened.clear();
            QSignalSpy images(&viewer, &ViewerController::imageChanged);
            act();
            const bool done = QTest::qWaitFor([&] { return !images.isEmpty() && !viewer.navigating() && !viewer.loading() && leaf(viewer.filePath()) == photo && viewer.imageReady(); }, kWait);
            QVERIFY2(done, what);
            QVERIFY2(opened.isEmpty(), what);
        };
#define STEP(...) __VA_ARGS__; if (QTest::currentTestFailed()) return
        STEP(check("open", "p2.png", false, [&] { viewer.open(files.path("a/p2.png")); }));
        STEP(check("open the same photo", "p2.png", false, [&] { viewer.open(files.path("a/p2.png")); }));
        STEP(check("next", "p3.png", false, [&] { viewer.next(); }));
        STEP(check("previous", "p2.png", false, [&] { viewer.previous(); }));
        for (int tabs : {1, 2}) {
            if (tabs == 2) { opened.clear(); QVERIFY(viewer.newTab()); QVERIFY(opened.isEmpty()); }
            STEP(quiet("F5", "p2.png", [&] { viewer.trigger("refresh"); }));
            STEP(quiet("changed on disk", "p2.png", [&] { QVERIFY(TwoFolders::paint(files.path("a/p2.png"), 200 + tabs * 40)); viewer.trigger("refresh"); }));
        }
        STEP(check("tab switch, same photo", "p2.png", false, [&] { QVERIFY(viewer.activateTab(0)); }));
        STEP(check("folder, by name", "q1.png", true, [&] { viewer.navigateDirectory(files.path("b")); }));
        STEP(check("tab switch", "p2.png", false, [&] { QVERIFY(viewer.activateTab(1)); }));
        STEP(check("close the tab", "q1.png", false, [&] { QVERIFY(viewer.closeTab(1)); }));
        STEP(check("folder, from the tree", "p1.png", true, [&] { viewer.openFolder(files.path("a")); }));
        STEP(quiet("renamed here", "p0.png", [&] { QVERIFY(QFile::rename(files.path("a/p1.png"), files.path("a/p0.png"))); viewer.reconcileRenamedPath(files.path("a/p1.png"), files.path("a/p0.png")); }));
        STEP(quiet("renamed by another program", "p00.png", [&] { QVERIFY(QFile::rename(files.path("a/p0.png"), files.path("a/p00.png"))); viewer.trigger("refresh"); }));
        STEP(check("deleted, so the next one opens", "p2.png", false, [&] { QVERIFY(QFile::remove(files.path("a/p00.png"))); viewer.reconcileRemovedPaths({files.path("a/p00.png")}); }));
    }
    void aRestoredWindowSaysThatItsPhotoWasOpened_data() {
        QTest::addColumn<QString>("image");
        QTest::addColumn<QString>("photo");
        QTest::addColumn<bool>("automatic");
        QTest::newRow("its photo") << "a/p3.png" << "p3.png" << false;
        QTest::newRow("its photo is gone") << "a/gone.png" << "p1.png" << true;
        QTest::newRow("only a folder") << "" << "p1.png" << true;
    }
    void aRestoredWindowSaysThatItsPhotoWasOpened() {
        QFETCH(QString, image); QFETCH(QString, photo); QFETCH(bool, automatic);
        TwoFolders files;
        QVERIFY(updateSettings([&](QJsonObject& s) { s["windows"] = QJsonObject{{"9", QJsonObject{{"folder", files.path("a")}, {"image", image.isEmpty() ? QString() : files.path(image)}}}}; }).ok());
        ViewerController viewer;
        QSignalSpy opened(&viewer, &ViewerController::photoOpened);
        viewer.setWindowSlot(9);
        viewer.restoreWindow();
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady() && !viewer.navigating(), kWait);
        QCOMPARE(opened.size(), 1);
        QCOMPARE(leaf(opened[0][0].toString()), photo);
        QCOMPARE(opened[0][1].toBool(), automatic);
    }
    // The grid says that the user moved the cursor, and stays quiet when it places the cursor itself.
    void theGridSaysThatTheUserMovedTheCursor() {
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("b/q2.png"));
        if (QTest::currentTestFailed()) return;
        focusPane(h, "grid");
        QSignalSpy moved(named(h.window, "photoGrid"), SIGNAL(cursorMoved()));
        QVERIFY(moved.isValid());
        const auto once = [&](const char* what, const std::function<void()>& act) {
            moved.clear();
            act();
            QVERIFY2(moved.size() == 1, qPrintable(QString("%1: sent %2 times").arg(what).arg(moved.size())));
        };
        for (Qt::Key key : {Qt::Key_Home, Qt::Key_Right, Qt::Key_Left, Qt::Key_End, Qt::Key_Up, Qt::Key_Down, Qt::Key_PageUp, Qt::Key_PageDown}) {
            STEP(once(qPrintable(QKeySequence(key).toString()), [&] { QTest::keyClick(h.window, key); }));
        }
        STEP(once("Shift+Left", [&] { QTest::keyClick(h.window, Qt::Key_Left, Qt::ShiftModifier); }));
        STEP(once("click", [&] { click(h, 1); }));
        STEP(once("Ctrl+click", [&] { click(h, 2, Qt::ControlModifier); }));
        STEP(once("type-ahead", [&] { QTest::keyClick(h.window, 'o'); }));
        QCOMPARE(cursor(h), QString("notes.txt"));
        QTest::keyClick(h.window, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(settled(h), kWait);
        moved.clear();
        QTest::keyClick(h.window, Qt::Key_A, Qt::ControlModifier);
        h.fileGrid.setFilter("q", false);
        h.fileGrid.clearFilter();
        QSignalSpy listed(&h.fileGrid, &DirectoryEntryModel::loadingChanged);
        h.viewer.trigger("refresh");
        QTRY_VERIFY_WITH_TIMEOUT(listed.size() >= 2 && settled(h), kWait);
        h.viewer.open(files.path("b/q3.png"));
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && cursor(h) == "q3.png", kWait);
        h.viewer.open(files.path("a/p4.png")); // another folder: the grid places the cursor itself
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && cursor(h) == "p4.png", kWait);
        h.viewer.trigger("view-preview"); // the grid, alone and beside the photo, starts on the photo in view
        h.viewer.open(files.path("a/p3.png"));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && !h.viewer.navigating() && h.fileGrid.count() == 0, kWait);
        h.viewer.trigger("view-grid");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode") && settled(h) && cursor(h) == "p3.png", kWait);
        h.viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode") && settled(h) && cursor(h) == "p3.png", kWait);
        QCOMPARE(moved.size(), 0);
        focusPane(h, "grid");
        STEP(once("up a folder", [&] { QTest::keyClick(h.window, Qt::Key_Backspace); QTRY_VERIFY_WITH_TIMEOUT(settled(h) && cursor(h) == "a", kWait); }));
        STEP(once("into a folder", [&] { QTest::keyClick(h.window, Qt::Key_Return); QTRY_VERIFY_WITH_TIMEOUT(settled(h) && leaf(h.fileGrid.directory()) == "a", kWait); }));
#undef STEP
    }
    // A click takes the photo that was pressed, wherever its row has gone by the release, and that is the user's move. Rows that arrive
    // never are, not even when the cursor then goes to the opened photo.
    void aClickWhileRowsArriveTakesThePressedPhoto() {
        TwoFolders files;
        HeldListing listing(files.path("b"));
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        QSignalSpy moved(named(h.window, "photoGrid"), SIGNAL(cursorMoved()));
        QVERIFY(moved.isValid());
        listing.allow(2); // q3 and q2, then q1, notes.txt and the folder album, which goes above them
        h.viewer.open(files.path("b/q1.png"));
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.count() == 2 && h.fileGrid.arriving() && h.viewer.imageReady() && !h.viewer.navigating(), kWait);
        QCOMPARE(shown(h), QString("q1.png"));
        QCOMPARE(moved.size(), 0);
        const int row = h.fileGrid.rowOf(files.path("b/q3.png"));
        QQuickItem* tile = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((tile = tileOf(h, row)) != nullptr, kWait);
        const QPoint at = sceneCenter(tile);
        QTest::mousePress(h.window, Qt::LeftButton, Qt::NoModifier, at);
        listing.allow(5);
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.count() == 5 && named(h.window, "photoGridView")->property("count").toInt() == 5, kWait);
        QVERIFY(QMetaObject::invokeMethod(named(h.window, "photoGridView"), "forceLayout"));
        QVERIFY(h.fileGrid.rowOf(files.path("b/q3.png")) != row);
        QCoreApplication::processEvents(); // whatever the rows queued
        QCOMPARE(cursor(h), QString("q1.png")); // the opened photo's row has arrived
        QCOMPARE(moved.size(), 0);
        QTest::mouseRelease(h.window, Qt::LeftButton, Qt::NoModifier, at);
        QCOMPARE(moved.size(), 1);
        QCOMPARE(cursor(h), QString("q3.png"));
        QCOMPARE(h.window->property("previewSource").toString(), QString("cursor"));
        QCOMPARE(shown(h), QString("q3.png"));
        QCOMPARE(taken(h), QStringList{"q3.png"});
        listing.release();
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && !h.fileGrid.arriving() && h.viewer.imageReady() && leaf(h.viewer.filePath()) == "q3.png", kWait);
        QCoreApplication::processEvents(); // whatever the listing queued
        QCOMPARE(cursor(h), QString("q3.png"));
        QCOMPARE(shown(h), QString("q3.png"));
        QCOMPARE(moved.size(), 1);
    }
    void theBothViewStartsFromWhatWasShown() {
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        pickByHand(h, files.path("a/notes.txt"));
        if (QTest::currentTestFailed()) return;
        h.viewer.trigger("view-preview"); // the photo view shows p2, so coming back shows p2
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "combinedMode") && h.fileGrid.count() == 0, kWait);
        QCOMPARE(shown(h), QString("p2.png"));
        h.viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode") && settled(h) && cursor(h) == "p2.png" && shown(h) == "p2.png", kWait);
        QCOMPARE(state(h), QString());
        for (const char* pane : {"grid", "preview"}) {
            focusPane(h, pane);
            if (QTest::currentTestFailed()) return;
            QCOMPARE(taken(h), QStringList{"p2.png"});
        }
        h.viewer.trigger("view-grid");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode") && settled(h) && h.fileGrid.count() == 5, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(named(h.window, "photoGridView")->hasActiveFocus(), kWait);
        moveByKeys(h, h.fileGrid.rowOf(files.path("a/p4.png")));
        if (QTest::currentTestFailed()) return;
        h.viewer.trigger("view-combined"); // from the grid: the item under its cursor
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode") && settled(h) && shown(h) == "p4.png" && state(h).isEmpty(), kWait);
        focusPane(h, "grid");
        QCOMPARE(taken(h), QStringList{"p4.png"});
    }
    // The grid can stay on another monitor after the Both view ends; the photo view then shows only the viewer's photo. A command
    // takes what the window with the keys shows, although Qt calls a detached window active as long as the main one is.
    void theDetachedGridsCursorIsNoTargetForThePhotoView() {
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        h.monitor.setControllerWindow(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        pickByHand(h, files.path("a/notes.txt"));
        if (QTest::currentTestFailed()) return;
        QQuickItem* grid = named(h.window, "photoGrid");
        QVERIFY(h.monitor.detachPane("grid", h.viewer.displayManager()->displays().first().id));
        QTRY_VERIFY_WITH_TIMEOUT(grid->window() && grid->window() != h.window, kWait);
        h.viewer.trigger("view-preview");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "combinedMode") && !flag(h, "gridMode"), kWait);
        // The main window counts as active together with its detached pane, so ask which one has the keys.
        QTRY_VERIFY_WITH_TIMEOUT([&] { if (QGuiApplication::focusWindow() != h.window) h.window->requestActivate(); return QGuiApplication::focusWindow() == h.window && !flag(h, "gridScope"); }(), kWait);
        focusCanvas(h);
        QCOMPARE(cursor(h), QString("notes.txt"));
        QCOMPARE(taken(h), QStringList{"p2.png"});
        grid->window()->requestActivate();
        QVERIFY(QMetaObject::invokeMethod(grid, "focusGrid"));
        QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == grid->window() && flag(h, "gridScope"), kWait);
        QCOMPARE(taken(h), QStringList{"notes.txt"});
        // Command search opens in the main window, but the command it runs is still for the pane that had the keys.
        QObject* settings = h.object("settingsDialog");
        QVERIFY(QMetaObject::invokeMethod(settings, "open"));
        h.window->requestActivate();
        QTRY_VERIFY_WITH_TIMEOUT(settings->property("opened").toBool() && QGuiApplication::focusWindow() == h.window, kWait);
        QVERIFY(flag(h, "gridScope"));
        QVERIFY(QMetaObject::invokeMethod(settings, "run", Q_ARG(QVariant, QString("cut-selection"))));
        QCOMPARE(leaf(h.object("transferFlow")->property("clipboardPaths").toStringList().value(0)), QString("notes.txt"));
    }
    // With the folder tree in its own window, the window that has the keys decides which item a command takes.
    void theWindowWithTheKeysGivesTheTarget_data() {
        QTest::addColumn<QString>("focused");
        QTest::newRow("grid") << "photoGridView";
        QTest::newRow("divider") << "contentSplitHandle"; // belongs to no pane
        QTest::newRow("photo") << "canvas";
    }
    void theWindowWithTheKeysGivesTheTarget() {
        QFETCH(QString, focused);
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        h.monitor.setControllerWindow(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        QQuickItem *first = named(h.window, focused), *list = named(h.window, "folderList");
        QVERIFY(list);
        treeInItsOwnWindow(h, files, first);
        if (QTest::currentTestFailed()) return;
        for (int round = 0; round < 2; ++round) { // there, back, and there again
            mainHasTheKeys(h, first);
            if (QTest::currentTestFailed()) return;
            QCOMPARE(taken(h), QStringList{"p2.png"});
            if (round > 0) break;
            treeHasTheKeys(h, list);
            if (QTest::currentTestFailed()) return;
            QCOMPARE(taken(h), QStringList{"b"});
        }
        // The question after the menu's "Move to" names what the menu named. Nobody answers it.
        QObject *menu = h.object("gridContextMenu"), *trash = h.object("deleteFlow");
        QVERIFY(QMetaObject::invokeMethod(h.window->findChild<QQuickItem*>("photoGrid"), "contextAtCursor")); // the menu key
        QTRY_VERIFY_WITH_TIMEOUT(menu->property("opened").toBool(), kWait);
        QObject* row = menu->findChild<QObject*>("menuItem-delete-selection");
        QVERIFY(row);
        QVERIFY2(row->property("text").toString().contains("p2.png"), qPrintable(row->property("text").toString()));
        QVERIFY(testFolder.allows(h));
        QVERIFY(QMetaObject::invokeMethod(row, "triggered"));
        QTRY_COMPARE_WITH_TIMEOUT(trash->property("phase").toString(), QString("confirm"), kWait);
        const QStringList asked = trash->property("requestPaths").toStringList();
        QCOMPARE(asked.size(), 1);
        QCOMPARE(leaf(asked.first()), QString("p2.png"));
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QVERIFY(QMetaObject::invokeMethod(trash, "closeConfirm"));
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "modalOpen") && !menu->property("visible").toBool(), kWait);
        // Paste goes into the folder that the main window shows.
        treeHasTheKeys(h, list);
        if (QTest::currentTestFailed()) return;
        mainHasTheKeys(h, first);
        if (QTest::currentTestFailed()) return;
        QObject* transfer = h.object("transferFlow");
        QVERIFY(QMetaObject::invokeMethod(transfer, "markCopy", Q_ARG(QVariant, QStringList{files.path("c/readme.txt")})));
        QVERIFY(testFolder.allows(h));
        h.viewer.trigger("paste");
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(files.path("a/readme.txt")) && !transfer->property("awaitingBatch").toBool(), kWait);
        QVERIFY(!QFile::exists(files.path("b/readme.txt")));
        QVERIFY(QFile::exists(files.path("a/p2.png")));
    }
    // A command from the command search keeps its target, also with the folder tree in its own window.
    void aCommandFromTheCommandSearchKeepsItsTarget_data() {
        QTest::addColumn<QString>("command");
        for (const char* command : {"cut-selection", "copy-selection", "rename", "new-folder", "paste"}) QTest::newRow(command) << command;
    }
    void aCommandFromTheCommandSearchKeepsItsTarget() {
        QFETCH(QString, command);
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        h.monitor.setControllerWindow(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        treeInItsOwnWindow(h, files, named(h.window, "photoGridView"));
        if (QTest::currentTestFailed()) return;
        auto *transfer = h.object("transferFlow"), *rename = h.object("renameFlow");
        if (command == "paste") QVERIFY(QMetaObject::invokeMethod(transfer, "markCopy", Q_ARG(QVariant, QStringList{files.path("a/p2.png")})));
        QObject* settings = h.object("settingsDialog");
        QVERIFY(QMetaObject::invokeMethod(settings, "open"));
        h.window->requestActivate();
        QTRY_VERIFY_WITH_TIMEOUT(settings->property("opened").toBool() && QGuiApplication::focusWindow() == h.window, kWait);
        QVERIFY(testFolder.allows(h));
        QVERIFY(QMetaObject::invokeMethod(settings, "run", Q_ARG(QVariant, command)));
        if (command == "paste") {
            QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(files.path("b/p2.png")) && !transfer->property("awaitingBatch").toBool(), kWait);
            QCOMPARE(QDir(files.path("a")).entryList(QStringList{"p2*"}, QDir::Files), QStringList{"p2.png"});
        } else if (command == "rename") QCOMPARE(leaf(rename->property("renameTargetPath").toString()), QString("b"));
        else if (command == "new-folder") QCOMPARE(leaf(rename->property("newFolderParentDir").toString()), QString("b"));
        else {
            const QStringList paths = transfer->property("clipboardPaths").toStringList();
            QCOMPARE(paths.size(), 1);
            QCOMPARE(leaf(paths.first()), QString("b"));
        }
    }
    void theDetachedPhotoIsNoTargetForTheGrid() {
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        h.monitor.setControllerWindow(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        QVERIFY(h.monitor.detachPane("preview", h.viewer.displayManager()->displays().first().id));
        QTRY_VERIFY_WITH_TIMEOUT(h.canvas()->window() && h.canvas()->window() != h.window, kWait);
        h.canvas()->window()->requestActivate();
        focusCanvas(h);
        QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == h.canvas()->window() && !flag(h, "gridScope"), kWait);
        h.window->requestActivate();
        QVERIFY(QMetaObject::invokeMethod(named(h.window, "photoGrid"), "focusGrid"));
        QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == h.window && flag(h, "gridScope"), kWait);
        h.fileGrid.selectAll();
        QCOMPARE(taken(h).size(), 5); // the grid's selection, not the photo beside it
        // The main window can show the grid alone while the photo stays detached: the window with the keys still decides.
        h.viewer.trigger("view-grid");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode") && settled(h) && h.canvas()->window() != h.window, kWait);
        QTRY_VERIFY_WITH_TIMEOUT([&] { if (QGuiApplication::focusWindow() != h.canvas()->window()) h.canvas()->window()->requestActivate(); focusCanvas(h); return QGuiApplication::focusWindow() == h.canvas()->window() && !flag(h, "gridScope"); }(), kWait);
        QCOMPARE(taken(h), QStringList{"p2.png"});
    }
    // The tree gives up the commands once the keys go to the photo's details, and when focus mode hides it.
    void theTreeGivesUpTheCommands_data() {
        QTest::addColumn<bool>("hidden");
        QTest::newRow("keys in the details") << false;
        QTest::newRow("hidden by focus mode") << true;
    }
    void theTreeGivesUpTheCommands() {
        QFETCH(bool, hidden);
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        h.window->resize(1180, 780);
        h.viewer.setFilmstripVisible(false);
        h.viewer.open(files.path("a/p2.png"));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && !h.viewer.navigating(), 15000);
        QVERIFY(activate(h));
        h.layout.setVisible("metadata", true);
        h.viewer.setMetadataVisible(true);
        h.viewer.setTreeVisible(true);
        h.viewer.setTreePinned(true);
        h.folders.browseComputer();
        h.folders.sync(h.viewer.snapshot());
        auto *tree = named(h.window, "folderTree"), *list = named(h.window, "folderList"), *details = named(h.window, "metadataHud");
        QTRY_VERIFY_WITH_TIMEOUT(tree->isVisible() && h.folders.currentRow() > 0, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(details->isVisible(), kWait);
        QVERIFY(QMetaObject::invokeMethod(tree, "focusList"));
        QTRY_VERIFY_WITH_TIMEOUT(list->hasActiveFocus(), kWait);
        list->setProperty("currentIndex", h.folders.currentRow());
        QCOMPARE(taken(h), QStringList{"a"});
        if (hidden) h.viewer.trigger("focus-mode"); else details->forceActiveFocus(Qt::MouseFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(hidden ? !tree->isVisible() : details->hasActiveFocus(), kWait);
        QCOMPARE(taken(h), QStringList{"p2.png"});
    }
};

QTEST_MAIN(B1FollowupOpenedUiTests)
#include "b1_followup_opened_ui_tests.moc"
