// B1-FOLLOWUP: in the Both view, whatever opens a photo decides what the preview shows, and the grid's cursor goes to that photo.
// So the name shown and the file a command takes stay the same, whichever way the photo was opened.
// Runs the shipped ui/Main.qml on generated files; commands only mark or name files here, so nothing is moved.
#include "ui_test_support.hpp"
#include "glancelot/settings_file.hpp"
#include <QDropEvent>
#include <QMimeData>
#include <functional>

using namespace glancelot;
namespace {
constexpr int kWait = 10000;
// a/p1..p4.png and a/notes.txt; b/q1..q3.png, b/notes.txt and the folder b/album; c/readme.txt and c/second.txt. Photos are small, so they open quickly.
struct TwoFolders {
    QTemporaryDir root;
    TwoFolders() {
        for (const char* folder : {"a", "b", "b/album", "c"}) QDir(root.path()).mkdir(folder);
        for (const char* name : {"a/p1", "a/p2", "a/p3", "a/p4", "b/q1", "b/q2", "b/q3"}) paint(path(QString(name) + ".png"), 120);
        for (const char* name : {"a/notes.txt", "b/notes.txt", "c/readme.txt", "c/second.txt"}) { QFile file(path(name)); if (file.open(QIODevice::WriteOnly)) file.write("text"); }
    }
    static bool paint(const QString& to, int hue) {
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(QColor::fromHsv(hue, 110, 180));
        return image.save(to);
    }
    QString path(const QString& name) const { return root.filePath(name); }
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
        QObject* transfer = h.object("transferFlow");
        transfer->setProperty("clipboardPaths", QStringList());
        h.viewer.trigger("cut-selection");
        QStringList names;
        for (const QString& path : transfer->property("clipboardPaths").toStringList()) names << leaf(path);
        transfer->setProperty("clipboardPaths", QStringList());
        return names;
    }
    static bool settled(Harness& h) { return !h.viewer.loading() && !h.viewer.navigating() && !h.fileGrid.loading() && !named(h.window, "photoGrid")->property("placeCursor").toBool(); }
    static void focusPane(Harness& h, const QString& pane) {
        call(h, "focusPane", pane);
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridScope") == (pane == "grid") && (pane == "grid" || h.canvas()->hasActiveFocus()), kWait);
    }
    // Moves the grid's cursor by hand and waits for the preview to follow it.
    static void pickByHand(Harness& h, const QString& path) {
        focusPane(h, "grid");
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.fileGrid.rowOf(path) >= 0, kWait);
        h.fileGrid.select(h.fileGrid.rowOf(path));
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
            {"rename of the open photo, cursor elsewhere", none, "a/notes.txt", rename, "p2x.png"},
            {"delete, the next photo opens", none, "a/p2.png", remove, "p3.png"},
        };
    }
    static void addCases() {
        QTest::addColumn<int>("index");
        const auto all = cases();
        for (int i = 0; i < all.size(); ++i) QTest::newRow(all[i].name) << i;
    }
    void openAndTake(const QString& pane) {
        QFETCH(int, index);
        const Case way = cases().at(index);
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        way.prepare(h, files);
        if (QTest::currentTestFailed()) return;
        pickByHand(h, files.path(way.before));
        if (QTest::currentTestFailed()) return;
        focusPane(h, pane);
        if (QTest::currentTestFailed()) return;
        // At every step on the way a command takes the item that is named. While the grid doesn't list the opened photo yet, it
        // acts on its own item, and while a folder is opening the preview names nothing.
        QStringList wrong;
        const auto look = [&] {
            QVariant target;
            QMetaObject::invokeMethod(h.window, "actionTarget", Q_RETURN_ARG(QVariant, target));
            const QString current = leaf(target.toMap()["current"].toString());
            const bool ownItem = pane == "grid" && (shown(h).isEmpty() || h.fileGrid.rowOf(h.viewer.filePath()) < 0);
            if (!ownItem && !current.isEmpty() && h.window->property("focusRegion").toString() != "tree" && current != shown(h)) wrong << shown(h) + " shown, " + current + " taken";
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
        h.fileGrid.select(h.fileGrid.rowOf(other));
        QTRY_COMPARE_WITH_TIMEOUT(shown(h), leaf(other), kWait);
        QCOMPARE(taken(h), QStringList{leaf(other)});
    }
private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = std::make_unique<QTemporaryDir>(); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); config.reset(); }

    void theOpenedPhotoIsShownAndTakenFromTheGrid_data() { addCases(); }
    void theOpenedPhotoIsShownAndTakenFromTheGrid() {
        if (qEnvironmentVariableIsSet("GLANCELOT_B1FU_SPLIT")) QSKIP("runs as its own test, b1_followup_opened_grid_ui");
        openAndTake("grid");
    }
    void theOpenedPhotoIsShownAndTakenFromThePreview_data() { addCases(); }
    void theOpenedPhotoIsShownAndTakenFromThePreview() {
        if (qEnvironmentVariableIsSet("GLANCELOT_B1FU_SPLIT")) QSKIP("runs as its own test, b1_followup_opened_preview_ui");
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
        h.fileGrid.select(h.fileGrid.rowOf(files.path("a/p1.png")));
        h.fileGrid.select(h.fileGrid.rowOf(files.path("a/p4.png")), DirectoryEntryModel::Toggle);
        const QStringList ticked = h.fileGrid.selectedPaths();
        QCOMPARE(ticked.size(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(shown(h) == "p4.png" && settled(h), kWait);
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
        QCOMPARE(taken(h), QStringList{own}); // the grid's own target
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
    // A folder entered or left in the grid is a move by hand: the grid places the cursor, and the preview follows it.
    void theGridPlacesItsOwnCursorWhenItChangesFolder() {
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("b/q2.png"));
        if (QTest::currentTestFailed()) return;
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
        h.viewer.trigger("view-grid");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode") && settled(h) && h.fileGrid.count() == 5, kWait);
        h.fileGrid.select(h.fileGrid.rowOf(files.path("a/p4.png")));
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
