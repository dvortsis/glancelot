// B1-FOLLOWUP: which file delete, rename, cut and copy act on: what the pane with the keys shows, by key and by command (F-113).
// Runs the shipped ui/Main.qml on generated files; nothing is confirmed, so nothing is moved.
#include "b1_followup_test_folder.hpp"
#include <functional>

using namespace glancelot;
namespace {
constexpr int kWait = 10000;
bool write(const QString& path) { QFile file(path); return file.open(QIODevice::WriteOnly) && file.write("not a photo") > 0; }
}

class B1FollowupTargetsUiTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
    // As a key or a click in the grid does: it tells the window that the user moved the cursor.
    static void pickRow(Harness& h, const QString& path, const QVariant& mode = {}) {
        QVERIFY(QMetaObject::invokeMethod(h.window->findChild<QQuickItem*>("photoGrid"), "select", Q_ARG(QVariant, h.fileGrid.rowOf(path)), Q_ARG(QVariant, mode)));
    }
    // The combined view with p1 and p4 selected in the grid, and the preview, which has the keys, stepped to p3.
    void stepThePreview(Harness& h, const Media& media) {
        h.window->resize(1180, 780);
        QVERIFY(openFolder(h, media) && activate(h));
        h.viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode") && h.fileGrid.count() == media.count && !named(h.window, "photoGrid")->property("placeCursor").toBool(), kWait);
        QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QString("grid"))));
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridScope"), kWait);
        pickRow(h, media.path(3));
        pickRow(h, media.path(0), DirectoryEntryModel::Toggle);
        const QStringList picked = h.fileGrid.selectedPaths();
        QCOMPARE(picked.size(), 2);
        QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QString("preview"))));
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "gridScope") && h.canvas()->hasActiveFocus(), kWait);
        for (int i = 1; i <= 2; ++i) {
            QVERIFY(QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, QString("next"))));
            QTRY_COMPARE_WITH_TIMEOUT(QDir::cleanPath(h.viewer.filePath()), QDir::cleanPath(media.path(i)), kWait);
        }
        QCOMPARE(h.fileGrid.selectedPaths(), picked); // what the old rule took
    }
    QStringList deletePlan(Harness& h) {
        QStringList paths;
        for (const QVariant& target : h.object("deleteFlow")->property("targets").toList()) paths << QDir::cleanPath(target.toMap()["path"].toString());
        return paths;
    }
    // What the four commands do in the pane that has the keys: `expected` is a file name, or empty for nothing at all. `focus` gives
    // that pane the keys again, because a dialog that closes may give them to another one.
    void checkTargets(Harness& h, const QString& expected, bool byKey, const std::function<void()>& focus) {
        QObject *transfer = h.object("transferFlow"), *remove = h.object("deleteFlow"), *rename = h.object("renameFlow");
        const auto run = [&](const char* command, int key, Qt::KeyboardModifiers modifiers) {
            focus();
            if (QTest::currentTestFailed() || !b1_followup::testFolder.allows(h)) return;
            if (!byKey) { h.viewer.trigger(command); return; }
            QTRY_VERIFY_WITH_TIMEOUT(flag(h, "keysLive"), kWait);
            QTest::keyClick(QGuiApplication::focusWindow() ? QGuiApplication::focusWindow() : h.window, Qt::Key(key), modifiers);
        };
        const QStringList wanted = expected.isEmpty() ? QStringList() : QStringList{expected};
        const auto marked = [&] { QStringList names; for (const QString& path : transfer->property("clipboardPaths").toStringList()) names << QFileInfo(path).fileName(); return names; };
        for (const char* command : {"cut-selection", "copy-selection"}) {
            transfer->setProperty("clipboardPaths", QStringList());
            if (byKey && qstrcmp(command, "copy-selection") == 0) continue; // it has no key of its own
            run(command, Qt::Key_X, Qt::ControlModifier);
            QCOMPARE(marked(), wanted);
        }
        run("rename", Qt::Key_F2, Qt::NoModifier);
        QCOMPARE(rename->property("modal").toBool(), !expected.isEmpty());
        if (!expected.isEmpty()) {
            QCOMPARE(QFileInfo(rename->property("renameTargetPath").toString()).fileName(), expected);
            h.window->requestActivate(); // the dialog is in the main window, also when the command came from a detached pane
            QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == h.window && h.window->activeFocusItem() && h.window->activeFocusItem()->property("selectedText").isValid(), kWait);
            QTest::keyClick(h.window, Qt::Key_Escape);
            QTRY_VERIFY_WITH_TIMEOUT(!rename->property("modal").toBool(), kWait);
        }
        run("delete-selection", Qt::Key_Delete, Qt::NoModifier);
        if (expected.isEmpty()) { QCOMPARE(remove->property("phase").toString(), QString()); return; }
        QTRY_COMPARE_WITH_TIMEOUT(remove->property("phase").toString(), QString("confirm"), kWait);
        const QStringList asked = remove->property("requestPaths").toStringList();
        QCOMPARE(asked.size(), 1);
        QCOMPARE(QFileInfo(asked.first()).fileName(), expected);
        QVERIFY(QMetaObject::invokeMethod(remove, "closeConfirm"));
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "modalOpen"), kWait);
    }
    // p1 to p3, another file, a folder and a photo that can't be opened; p2 is the open photo.
    void openMixedFolder(Harness& h, const Media& media) {
        QVERIFY(write(media.dir.filePath("notes.txt")) && write(media.dir.filePath("broken.png")) && QDir(media.dir.path()).mkdir("album"));
        h.window->resize(1180, 780);
        h.viewer.setFilmstripVisible(false);
        h.viewer.open(media.path(1));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady(), 15000);
        QVERIFY(activate(h));
    }
    QString shownName(Harness& h) { return QFileInfo(h.window->property("previewItem").toString()).fileName(); }
private slots:
    void initTestCase() {
        b1_followup::testFolder.use();
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = std::make_unique<QTemporaryDir>(); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); config.reset(); }

    void thePhotoInTheFocusedPreviewIsTheTarget() {
        Media media(4, QSize(64, 48));
        Harness h;
        QVERIFY(h.window);
        stepThePreview(h, media);
        if (QTest::currentTestFailed()) return;
        const QString third = QDir::cleanPath(media.path(2));
        QVERIFY(b1_followup::testFolder.allows(h));
        h.viewer.trigger("delete-selection");
        QTRY_COMPARE_WITH_TIMEOUT(h.object("deleteFlow")->property("phase").toString(), QString("confirm"), kWait);
        QCOMPARE(deletePlan(h), QStringList{third});
        QVERIFY(QMetaObject::invokeMethod(h.object("deleteFlow"), "closeConfirm"));
        QVERIFY(b1_followup::testFolder.allows(h));
        h.viewer.trigger("rename");
        QCOMPARE(QDir::cleanPath(h.object("renameFlow")->property("renameTargetPath").toString()), third);
        QTest::keyClick(h.window, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!h.object("renameFlow")->property("modal").toBool(), kWait);
        for (const char* command : {"cut-selection", "copy-selection"}) {
            h.object("transferFlow")->setProperty("clipboardPaths", QStringList());
            h.viewer.trigger(command);
            QCOMPARE(h.object("transferFlow")->property("clipboardPaths").toStringList(), QStringList{h.viewer.filePath()});
        }
    }
    void theGridsSelectionIsTheTargetWhileTheGridHasTheKeys() {
        Media media(4, QSize(64, 48));
        Harness h;
        QVERIFY(h.window);
        stepThePreview(h, media);
        if (QTest::currentTestFailed()) return;
        QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QString("grid"))));
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridScope"), kWait);
        h.fileGrid.selectAll();
        h.viewer.trigger("copy-selection");
        QCOMPARE(h.object("transferFlow")->property("clipboardPaths").toStringList().size(), 4);
        QVERIFY(b1_followup::testFolder.allows(h));
        h.viewer.trigger("delete-selection");
        QTRY_COMPARE_WITH_TIMEOUT(h.object("deleteFlow")->property("phase").toString(), QString("confirm"), kWait);
        QCOMPARE(deletePlan(h).size(), 4);
    }
    void aDriveInTheTreeIsNoTargetForAnyCommand() {
        Media media(2, QSize(64, 48));
        Harness h;
        QVERIFY(h.window);
        h.window->resize(1180, 780);
        QVERIFY(openFolder(h, media) && activate(h));
        h.viewer.setTreeVisible(true);
        h.viewer.setTreePinned(true);
        h.folders.browseComputer();
        h.folders.sync(h.viewer.snapshot());
        auto* tree = named(h.window, "folderTree");
        QTRY_VERIFY_WITH_TIMEOUT(tree && tree->isVisible() && h.folders.currentRow() >= 0, kWait);
        QVERIFY(QMetaObject::invokeMethod(tree, "focusList"));
        auto* list = named(h.window, "folderList");
        QTRY_VERIFY_WITH_TIMEOUT(list->hasActiveFocus(), kWait);
        list->setProperty("currentIndex", h.folders.currentRow());
        h.viewer.trigger("copy-selection"); // the folder under the tree's cursor, not the photo beside it
        QCOMPARE(QDir::cleanPath(h.object("transferFlow")->property("clipboardPaths").toStringList().value(0)), QDir::cleanPath(media.dir.path()));
        h.object("transferFlow")->setProperty("clipboardPaths", QStringList());
        list->setProperty("currentIndex", 0);
        QVERIFY(b1_followup::testFolder.allows(h));
        h.viewer.trigger("cut-selection");
        QVERIFY(b1_followup::testFolder.allows(h));
        h.viewer.trigger("rename");
        QVERIFY(h.object("transferFlow")->property("clipboardPaths").toStringList().isEmpty());
        QVERIFY(!h.object("renameFlow")->property("modal").toBool());
    }

    void commandsActOnWhatTheFocusedPaneShows_data() {
        QTest::addColumn<QString>("view");
        QTest::addColumn<QString>("subject"); // the grid's cursor is on it
        QTest::addColumn<QString>("expected");
        const auto add = [](const char* view, const char* subject, const char* expected) {
            QTest::newRow(qPrintable(QString("%1, %2").arg(view, subject))) << view << subject << expected;
        };
        for (const char* view : {"grid", "details", "both, grid", "both, preview", "both, preview, all selected", "detached grid", "detached preview"})
            for (const char* subject : {"p1.png", "notes.txt", "album"}) add(view, subject, subject);
        for (const char* view : {"viewer", "filmstrip", "both, preview", "detached preview"}) // broken.png: after a failed open
            add(view, "broken.png", "broken.png");
        for (const char* view : {"viewer", "filmstrip"}) add(view, "p1.png", "p1.png");
        add("both, preview, not opened yet", "p3.png", "p3.png");
        add("both, preview, nothing under the cursor", "", "");
    }
    void commandsActOnWhatTheFocusedPaneShows() {
        QFETCH(QString, view);
        QFETCH(QString, subject);
        QFETCH(QString, expected);
        Media media(3, QSize(64, 48));
        Harness h;
        QVERIFY(h.window);
        h.monitor.setControllerWindow(h.window);
        openMixedFolder(h, media);
        if (QTest::currentTestFailed()) return;
        const auto pane = [&](const char* name) { QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QString(name)))); };
        const QString display = h.viewer.displayManager()->displays().first().id;
        QQuickItem *grid = named(h.window, "photoGrid"), *canvas = h.canvas();
        const auto pick = [&] {
            QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.count(), media.count + 3, kWait); // the grid lists its folder once it is on screen,
            QTRY_VERIFY_WITH_TIMEOUT(!grid->property("placeCursor").toBool() && h.fileGrid.cursorRow() == h.fileGrid.rowOf(media.path(1)), kWait); // then puts its cursor on the open photo
            if (!subject.isEmpty()) pickRow(h, media.dir.filePath(subject));
        };
        std::function<void()> focus;
        if (view == "grid" || view == "details") {
            h.viewer.trigger("view-grid");
            if (view == "details") h.viewer.trigger("view-details");
            QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode") && grid->isVisible(), kWait);
            QCOMPARE(grid->property("details").toBool(), view == "details");
            focus = [&] { QVERIFY(QMetaObject::invokeMethod(grid, "focusGrid")); };
            focus();
            pick();
        } else if (view == "viewer" || view == "filmstrip") {
            h.viewer.open(media.dir.filePath(subject));
            QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.loading() && h.viewer.fileName() == subject && h.viewer.imageReady() == (subject != "broken.png"), kWait);
            if (view == "filmstrip") h.viewer.setFilmstripVisible(true);
            focus = [&] {
                if (view == "viewer") focusCanvas(h);
                else {
                    QObject* strip = h.object("filmstrip");
                    QTRY_VERIFY_WITH_TIMEOUT(strip->property("visible").toBool(), kWait);
                    QVERIFY(QMetaObject::invokeMethod(strip, "focusCurrent"));
                    QTRY_VERIFY_WITH_TIMEOUT(strip->property("focusedCells").toInt() > 0, kWait);
                }
            };
        } else {
            if (view != "detached grid") h.viewer.trigger("view-combined");
            if (view == "detached grid") {
                QVERIFY(h.monitor.detachPane("grid", display));
                QTRY_VERIFY_WITH_TIMEOUT(grid->window() && grid->window() != h.window, kWait);
                focus = [&] {
                    grid->window()->requestActivate();
                    QVERIFY(QMetaObject::invokeMethod(grid, "focusGrid"));
                    QTRY_VERIFY_WITH_TIMEOUT(grid->window()->isActive() && flag(h, "gridScope"), kWait);
                };
                focus();
                if (QTest::currentTestFailed()) return;
                pick();
            } else {
                QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode"), kWait);
                if (view == "both, preview, not opened yet") h.object("previewDebounce")->setProperty("interval", 600000); // it never opens
                pane("grid");
                QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridScope") && grid->isVisible(), kWait);
                pick();
                if (view == "both, preview, nothing under the cursor") { // a filter that leaves nothing, set while the preview follows
                    pickRow(h, media.dir.filePath("notes.txt")); // a photo would stay in the preview
                    QTRY_COMPARE_WITH_TIMEOUT(shownName(h), QString("notes.txt"), kWait);
                    h.fileGrid.setFilter("no-such-name", false);
                    QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.count(), 0, kWait);
                } else {
                    QTRY_COMPARE_WITH_TIMEOUT(shownName(h), subject, kWait); // the preview follows the cursor
                    const QString state = h.window->property("previewState").toString();
                    if (subject == "notes.txt") QCOMPARE(state, QString("unsupported"));
                    if (subject == "album") QCOMPARE(state, QString("folder"));
                    if (view.endsWith("opened yet")) { QCOMPARE(state, QString("loading")); QCOMPARE(h.viewer.fileName(), QString("p2.png")); }
                    if (subject == "broken.png") QTRY_COMPARE_WITH_TIMEOUT(h.window->property("previewState").toString(), QString("failed"), kWait);
                    if (subject == "p1.png") QTRY_VERIFY_WITH_TIMEOUT(h.window->property("previewState").toString().isEmpty() && h.viewer.imageReady(), kWait);
                }
                if (view.endsWith("all selected")) {
                    h.fileGrid.selectAll();
                    QCOMPARE(h.fileGrid.selectedCount(), h.fileGrid.count());
                    QTRY_COMPARE_WITH_TIMEOUT(shownName(h), subject, kWait);
                }
                if (view == "detached preview") {
                    QVERIFY(h.monitor.detachPane("preview", display));
                    QTRY_VERIFY_WITH_TIMEOUT(canvas->window() && canvas->window() != h.window, kWait);
                    focus = [&] {
                        canvas->window()->requestActivate();
                        canvas->forceActiveFocus(Qt::TabFocusReason);
                        QTRY_VERIFY_WITH_TIMEOUT(canvas->window()->isActive() && !flag(h, "gridScope"), kWait);
                    };
                } else {
                    focus = [&, name = QByteArray(view == "both, grid" ? "grid" : "preview")] {
                        pane(name.constData());
                        QTRY_COMPARE_WITH_TIMEOUT(flag(h, "gridScope"), name == "grid", kWait);
                    };
                }
            }
        }
        for (const bool byKey : {false, true}) {
            checkTargets(h, expected, byKey, focus);
            if (QTest::currentTestFailed()) { qWarning("%s", byKey ? "by key" : "by command"); return; }
        }
        if (view == "both, preview" || view == "viewer") { // the preview's own command names and takes the same item
            focus();
            auto* row = h.object("canvasContextMenu")->findChild<QQuickItem*>("menuItem-delete-current-file");
            QVERIFY(row->property("text").toString().contains(expected));
            QVERIFY(b1_followup::testFolder.allows(h));
            h.viewer.trigger("delete-current-file");
            QTRY_COMPARE_WITH_TIMEOUT(h.object("deleteFlow")->property("phase").toString(), QString("confirm"), kWait);
            QCOMPARE(QFileInfo(h.object("deleteFlow")->property("requestPaths").toStringList().value(0)).fileName(), expected);
        }
        if (expected.isEmpty()) {
            QVERIFY(!h.object("canvasContextMenu")->findChild<QQuickItem*>("menuItem-delete-current-file")->isEnabled());
            QVERIFY(b1_followup::testFolder.allows(h));
            h.viewer.trigger("delete-current-file");
            QCOMPARE(h.object("deleteFlow")->property("phase").toString(), QString());
        }
    }
    // Whatever takes the place of an item that has gone, the commands act on what the preview names now, or on nothing.
    void anItemRemovedMeanwhileIsNeverReplacedByTheOpenPhoto_data() {
        QTest::addColumn<QString>("subject");
        for (const char* subject : {"notes.txt", "album", "p1.png"}) QTest::newRow(subject) << subject;
    }
    void anItemRemovedMeanwhileIsNeverReplacedByTheOpenPhoto() {
        QFETCH(QString, subject);
        Media media(3, QSize(64, 48));
        Harness h;
        QVERIFY(h.window);
        openMixedFolder(h, media);
        if (QTest::currentTestFailed()) return;
        h.viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode"), kWait);
        QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QString("grid"))));
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridScope"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.count() == media.count + 3 && !named(h.window, "photoGrid")->property("placeCursor").toBool() && h.fileGrid.cursorRow() == h.fileGrid.rowOf(media.path(1)), kWait);
        const QString path = media.dir.filePath(subject);
        pickRow(h, path);
        QTRY_COMPARE_WITH_TIMEOUT(shownName(h), subject, kWait);
        const std::function<void()> focus = [&] {
            QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QString("preview"))));
            QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "gridScope"), kWait);
        };
        focus();
        QVERIFY(subject == "album" ? QDir().rmdir(path) : QFile::remove(path));
        h.fileGrid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.rowOf(path) < 0 && !h.fileGrid.loading(), kWait);
        const QString now = shownName(h);
        QObject* title = named(h.window, "previewStateTitle");
        const QString state = h.window->property("previewState").toString();
        if (state == "folder" || state == "unsupported") QVERIFY2(title->property("text").toString().contains(now), qPrintable(title->property("text").toString()));
        if (state.isEmpty()) QCOMPARE(h.viewer.fileName(), now);
        checkTargets(h, now, false, focus);
    }
    void aCommandChosenOverTheTreeActsOnItsFolder() {
        Media media(2, QSize(64, 48));
        QVERIFY(QDir(media.dir.path()).mkdir("album"));
        Harness h;
        QVERIFY(h.window);
        h.window->resize(1180, 780);
        QVERIFY(openFolder(h, media) && activate(h));
        h.viewer.setTreeVisible(true);
        h.viewer.setTreePinned(true);
        h.folders.browseComputer();
        h.folders.sync(h.viewer.snapshot());
        auto* tree = named(h.window, "folderTree");
        QTRY_VERIFY_WITH_TIMEOUT(tree && tree->isVisible() && h.folders.currentRow() > 0, kWait);
        QVERIFY(QMetaObject::invokeMethod(tree, "focusList"));
        auto* list = named(h.window, "folderList");
        QTRY_VERIFY_WITH_TIMEOUT(list->hasActiveFocus(), kWait);
        list->setProperty("currentIndex", h.folders.currentRow());
        QObject* settings = h.object("settingsDialog");
        QVERIFY(settings);
        QVERIFY(QMetaObject::invokeMethod(settings, "open"));
        QTRY_VERIFY_WITH_TIMEOUT(settings->property("opened").toBool() && !list->hasActiveFocus(), kWait);
        QVERIFY(QMetaObject::invokeMethod(settings, "run", Q_ARG(QVariant, QString("cut-selection"))));
        QCOMPARE(QDir::cleanPath(h.object("transferFlow")->property("clipboardPaths").toStringList().value(0)), QDir::cleanPath(media.dir.path()));
    }
};

QTEST_MAIN(B1FollowupTargetsUiTests)
#include "b1_followup_targets_ui_tests.moc"
