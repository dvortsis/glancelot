// SMALL-JAN4 through the shipped ui/Main.qml: a command chosen in the command list acts on what the pane shows that had the keys before
// the list opened, for the folder tree, the grid and the preview, by key and by mouse, also with a pane in a window of its own. One window
// and one folder of generated photos for all rows. Nothing is pasted, renamed or confirmed, and the trash is a fake that refuses.
#include "glancelot/platform_integration.hpp"
#include "main_thread_warnings.hpp"
#include "selection_export_service.hpp" // registers the QML type of the export dialog
#include "ui_test_support.hpp"
#include <utility>

using namespace glancelot;
namespace {
constexpr int kWait = 10000;
constexpr int kItems = 7; // five photos, notes.txt and sub
struct RefusingTrash final : TrashBackend {
    DeleteResult moveToTrash(const MutationTarget& target) override { return {target.path, DeleteOutcome::Failed, {}, {}}; }
};
QStringList leaves(const QStringList& paths) {
    QStringList names;
    for (const QString& path : paths) names << QDir::fromNativeSeparators(path).section('/', -1);
    names.sort();
    return names;
}
QStringList strings(const QVariant& value) { return value.canConvert<QJSValue>() ? value.value<QJSValue>().toVariant().toStringList() : value.toStringList(); }
}

class CommandFromListUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir config, root;
    const QString photos = root.filePath("photos");
    std::unique_ptr<Harness> h;

    QString file(const QString& name) const { return photos + '/' + name; }
    QQuickItem* part(const QString& name) const { // also in a window of its own
        auto* item = named(h->window, name);
        return item ? item : h->window->findChild<QQuickItem*>(name);
    }
    QString text(const char* property) const { return h->window->property(property).toString(); }
    QObject* settings() const { return h->object("settingsDialog"); }
    bool detached(const char* pane) const { return part(pane)->window() != h->window; }
    bool listed() const {
        return QTest::qWaitFor([&] { return !h->fileGrid.loading() && !h->fileGrid.arriving() && h->fileGrid.count() == kItems && !part("photoGrid")->property("placeCursor").toBool() && h->fileGrid.cursorRow() >= 0; }, kWait);
    }
    bool view(const char* command, const char* mode) const {
        h->viewer.trigger(command);
        const bool there = QTest::qWaitFor([&] { return flag(*h, "gridMode") == (QLatin1String(mode) == "gridMode") && flag(*h, "combinedMode") == (QLatin1String(mode) == "combinedMode"); }, kWait);
        QCoreApplication::processEvents(); // the view gives the focus a moment later
        return there;
    }
    bool openP1() const {
        h->viewer.open(file("p1.jpg"));
        return QTest::qWaitFor([&] { return h->viewer.isCurrentImage(file("p1.jpg")) && h->viewer.imageReady() && !h->viewer.loading() && !h->viewer.navigating() && h->viewer.fileCount() == 5; }, kWait);
    }
    QQuickItem* tile(const QString& name) const {
        QList<QQuickItem*> pending{part("photoGrid")};
        while (!pending.isEmpty()) {
            auto* item = pending.takeFirst();
            if (item->objectName() == "photoGridCell" && item->isVisible() && item->property("path").toString() == file(name)) return item;
            pending << item->childItems();
        }
        return nullptr;
    }
    // p2 and p3 are selected as a person does it, and the cursor is on p3.
    bool pickTwo() const {
        for (const char* name : {"p2.jpg", "p3.jpg"}) {
            if (!QTest::qWaitFor([&] { return tile(name) != nullptr; }, kWait) || !stays(tile(name))) return false;
            QTest::mouseClick(tile(name)->window(), Qt::LeftButton, qstrcmp(name, "p3.jpg") == 0 ? Qt::ControlModifier : Qt::NoModifier, sceneCenter(tile(name)));
        }
        return QTest::qWaitFor([&] { return h->fileGrid.selectedCount() == 2 && h->fileGrid.cursorRow() == h->fileGrid.rowOf(file("p3.jpg")); }, kWait);
    }
    int treeRow() const {
        if (h->folders.count() == 1) h->folders.expand(0);
        if (h->folders.pendingLoads() != 0) return -1;
        for (int row = 0; row < h->folders.count(); ++row)
            if (const QString path = h->folders.rowInfo(row).value("path").toString(); !path.isEmpty() && QFileInfo(path) == QFileInfo(file("sub"))) return row;
        return -1;
    }
    // Gives the keys to a pane, in whatever window it is.
    bool keysTo(const QString& pane) const {
        auto* item = pane == "tree" ? part("folderList") : pane == "grid" ? part("photoGrid") : static_cast<QQuickItem*>(h->canvas());
        QQuickWindow* window = item->window();
        const bool own = window != h->window;
        int row = -1;
        if (pane == "tree" && !QTest::qWaitFor([&] { return (row = treeRow()) >= 0; }, kWait)) return false;
        return QTest::qWaitFor([&] {
            if (QGuiApplication::focusWindow() != window) { window->requestActivate(); return false; }
            if (pane == "tree") { item->forceActiveFocus(Qt::TabFocusReason); item->setProperty("currentIndex", row); return item->hasActiveFocus() && text("focusRegion") == "tree"; }
            if (pane == "grid") QMetaObject::invokeMethod(item, "focusGrid"); else focusCanvas(*h);
            return flag(*h, "gridScope") == (pane == "grid") && text("focusRegion") == (pane == "grid" ? "grid" : "canvas") && text("keysHost") == (own ? pane : QString());
        }, kWait);
    }
    bool listOpen() const {
        return QTest::qWaitFor([&] { return settings()->property("opened").toBool() && QGuiApplication::focusWindow() == h->window && part("commandSearch")->hasActiveFocus(); }, kWait);
    }
    bool stays(QQuickItem* item) const { // in one place, so that a click finds it
        QPoint before(-1, -1);
        return QTest::qWaitFor([&] {
            item->window()->grabWindow(); // the layout is done
            const QPoint now = sceneCenter(item);
            return item->isVisible() && std::exchange(before, now) == now;
        }, kWait);
    }
    bool openByButton() const {
        settings()->setProperty("section", "controls");
        auto* button = part("settingsButton");
        if (!button || !stays(button)) return false;
        QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneCenter(button));
        if (!QTest::qWaitFor([&] { return settings()->property("opened").toBool() && !button->hasActiveFocus(); }, kWait) || !stays(part("commandSearch"))) return false;
        QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneCenter(part("commandSearch")));
        return listOpen();
    }
    QQuickItem* entry(const QString& command) const { // the button that runs it, beside the recorder named after it
        auto* recorder = part("shortcutRecorder-" + command);
        if (!recorder || !recorder->isVisible()) return nullptr;
        for (QQuickItem* sibling : recorder->parentItem()->childItems()) if (sibling != recorder && sibling->property("variant").isValid()) return sibling;
        return nullptr;
    }
    QString label(const QString& command) const {
        for (const QVariant& one : h->viewer.commands()) if (one.toMap().value("id").toString() == command) return one.toMap().value("label").toString();
        return {};
    }
    bool choose(const QString& command, bool byMouse) const {
        part("commandSearch")->setProperty("text", label(command));
        if (!QTest::qWaitFor([&] { auto* button = entry(command); return button && button->property("selected").toBool(); }, kWait)) return false;
        if (byMouse) {
            if (!stays(entry(command))) return false;
            QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneCenter(entry(command)));
        } else QTest::keyClick(h->window, Qt::Key_Return);
        return QTest::qWaitFor([&] { return !settings()->property("visible").toBool(); }, kWait);
    }
    QStringList took(const QString& command) const {
        if (command == "rename") { const QString path = h->object("renameFlow")->property("renameTargetPath").toString(); return path.isEmpty() ? QStringList() : leaves({path}); }
        if (command == "delete-selection") return leaves(strings(h->object("deleteFlow")->property("requestPaths")));
        return leaves(strings(h->object("transferFlow")->property("clipboardPaths")));
    }
    void forget() const { // closes what a command has opened
        auto *flow = h->object("deleteFlow"), *rename = h->object("renameFlow");
        QMetaObject::invokeMethod(settings(), "close");
        QMetaObject::invokeMethod(flow, "closeConfirm");
        if (auto* dialog = h->object("renameDialog")) QMetaObject::invokeMethod(dialog, "close");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen") && !h->fileOperations.property("busy").toBool(), kWait);
        QMetaObject::invokeMethod(h->object("transferFlow"), "letGo");
        flow->setProperty("requestPaths", QStringList()); flow->setProperty("noticeText", QString());
        rename->setProperty("renameTargetPath", QString());
        QCOMPARE(took("rename") + took("delete-selection") + took("copy-selection"), QStringList());
    }
    // Each of the four commands, chosen with the keys in `pane` before. Every difference is printed.
    void check(const QString& pane, const QString& opening, bool byMouse, const QStringList& takes, const QString& one) {
        QStringList problems;
        for (const QString command : {"copy-selection", "cut-selection", "rename", "delete-selection"}) {
            forget(); if (QTest::currentTestFailed()) return;
            QVERIFY2(keysTo(pane), qPrintable(QString("%1: region %2, host \"%3\", grid %4").arg(command, text("focusRegion"), text("keysHost")).arg(int(flag(*h, "gridScope")))));
            if (opening == "button") QVERIFY(openByButton());
            else {
                if (opening == "key") QTest::keyClick(h->window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier); else h->viewer.trigger("palette");
                QVERIFY(listOpen());
            }
            // What the list says about a command comes from these two.
            QVariant spoken, reason;
            QVERIFY(QMetaObject::invokeMethod(h->window, "namingPane", Q_RETURN_ARG(QVariant, spoken)));
            QVERIFY(QMetaObject::invokeMethod(settings(), "unavailableReason", Q_RETURN_ARG(QVariant, reason), Q_ARG(QVariant, command)));
            if (spoken.toString() != pane) problems << QString("%1: the list speaks of the %2").arg(command, spoken.toString());
            if (!reason.toString().isEmpty()) problems << QString("%1: %2").arg(command, reason.toString());
            QVERIFY(choose(command, byMouse));
            if (!QTest::qWaitFor([&] { return !took(command).isEmpty() || !h->object("deleteFlow")->property("noticeText").toString().isEmpty(); }, kWait))
                problems << command + ": nothing came of it";
            const QStringList expected = command == "rename" ? QStringList{one} : takes;
            if (const QStringList got = took(command); got != expected) problems << QString("%1 took [%2], not [%3]").arg(command, got.join(", "), expected.join(", "));
        }
        forget(); if (QTest::currentTestFailed()) return;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }
private slots:
    void initTestCase() {
        QVERIFY(config.isValid() && root.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QVERIFY(QDir().mkpath(file("sub")));
        for (int i = 1; i <= 5; ++i) {
            QImage image(320, 200, QImage::Format_RGB32); image.fill(QColor::fromHsv(50 * i, 120, 180));
            QVERIFY(image.save(file(QString("p%1.jpg").arg(i)), "JPG"));
        }
        QFile notes(file("notes.txt")); QVERIFY(notes.open(QIODevice::WriteOnly) && notes.write("x") == 1); notes.close();
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        h = std::make_unique<Harness>(std::make_unique<RefusingTrash>());
        QVERIFY(h->window);
        h->monitor.setControllerWindow(h->window);
        h->window->resize(1180, 780);
        h->viewer.setFilmstripVisible(false); h->viewer.setTreePinned(true); h->viewer.setTreeVisible(true);
        QVERIFY(activate(*h)); QVERIFY(openP1());
    }
    void init() { failOnMainThreadWarning(QRegularExpression("\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign)")); }
    void cleanup() {
        for (const auto& [id, item] : {std::pair{"preview", "canvas"}, std::pair{"grid", "photoGrid"}}) {
            if (!detached(item)) continue;
            h->monitor.redockPane(id);
            QTRY_VERIFY_WITH_TIMEOUT(!detached(item), kWait);
        }
    }
    void cleanupTestCase() { h.reset(); qunsetenv("GLANCELOT_CONFIG_DIR"); }

    void itActsOnThePaneThatHadTheKeys_data() {
        QTest::addColumn<QString>("pane"); QTest::addColumn<QString>("opening"); QTest::addColumn<bool>("byMouse");
        for (const char* pane : {"tree", "grid", "preview"}) for (const char* opening : {"key", "button"}) for (const bool byMouse : {false, true})
            QTest::addRow("the %s, opened by %s, chosen by %s", pane, opening, byMouse ? "mouse" : "key") << pane << opening << byMouse;
    }
    void itActsOnThePaneThatHadTheKeys() {
        QFETCH(QString, pane); QFETCH(QString, opening); QFETCH(bool, byMouse);
        QVERIFY(view("view-combined", "combinedMode")); QVERIFY(listed());
        QVERIFY(keysTo("grid")); QVERIFY(pickTwo());
        QTRY_COMPARE_WITH_TIMEOUT(leaves({text("previewItem")}), QStringList{"p3.jpg"}, kWait);
        check(pane, opening, byMouse, pane == "tree" ? QStringList{"sub"} : pane == "grid" ? QStringList{"p2.jpg", "p3.jpg"} : QStringList{"p3.jpg"}, pane == "tree" ? "sub" : "p3.jpg");
    }
    // A pane in its own window, while the main window shows the other one and its folder tree had the keys last in there. In the Both view
    // the preview follows the grid's cursor, so there the preview has p3.
    void itActsOnAPaneInItsOwnWindow_data() {
        QTest::addColumn<QString>("pane"); QTest::addColumn<bool>("both"); QTest::addColumn<bool>("byMouse");
        for (const char* pane : {"preview", "grid"}) for (const bool both : {false, true}) for (const bool byMouse : {false, true})
            QTest::addRow("the %s, %s, chosen by %s", pane, both ? "Both view" : "single view", byMouse ? "mouse" : "key") << pane << both << byMouse;
    }
    void itActsOnAPaneInItsOwnWindow() {
        QFETCH(QString, pane); QFETCH(bool, both); QFETCH(bool, byMouse);
        const bool preview = pane == "preview";
        QVERIFY(view("view-preview", "")); QVERIFY(openP1());
        const QString display = h->viewer.displayManager()->displays().first().id;
        QVERIFY(QTest::qWaitFor([&] { return h->monitor.detachPane(pane, display); }, kWait));
        QTRY_VERIFY_WITH_TIMEOUT(detached(preview ? "canvas" : "photoGrid"), kWait);
        if (both) QVERIFY(view("view-combined", "combinedMode")); else if (preview) QVERIFY(view("view-grid", "gridMode"));
        QVERIFY(listed()); QVERIFY(pickTwo());
        const QString shown = both ? "p3.jpg" : "p1.jpg";
        QTRY_COMPARE_WITH_TIMEOUT(leaves({text("previewItem")}), QStringList{shown}, kWait);
        QVERIFY(keysTo("tree"));
        check(pane, "command", byMouse, preview ? QStringList{shown} : QStringList{"p2.jpg", "p3.jpg"}, preview ? shown : "p3.jpg");
    }
    // Closing Settings without a command gives the keys back too, and a click on its button didn't take them.
    void escapeGivesTheKeysBack() {
        QVERIFY(view("view-combined", "combinedMode")); QVERIFY(listed());
        for (const bool byButton : {false, true}) {
            QVERIFY(keysTo("tree"));
            if (byButton) QVERIFY(openByButton()); else { h->viewer.trigger("palette"); QVERIFY(listOpen()); }
            QTest::keyClick(h->window, Qt::Key_Escape);
            QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen") && part("folderList")->hasActiveFocus() && text("focusRegion") == "tree", kWait);
        }
    }
};

QTEST_MAIN(CommandFromListUiTests)
#include "command_from_list_ui_tests.moc"
