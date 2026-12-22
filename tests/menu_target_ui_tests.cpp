// MENU-TARGET: what each command of the grid's context menu acts on, through the shipped Main.qml. A command on one file
// takes the file under the pointer, a command on many takes the whole selection, and the menu's text says which. The menu
// keeps its files while it is open. Commands that have no row in the menu can still reach it by their keys, so they are
// fired with the menu open. Nothing is ever confirmed for deletion, and revealing a file is only run where it must not start.
#include "glancelot/copy_move_service.hpp"
#include "ui_test_support.hpp"
#include <QMimeData>
#include <QSignalSpy>

namespace {
// Five photos, p1.png to p5.png, with the grid open on them and the menu closed.
struct Grid {
    Media media{5, QSize(320, 240)};
    Harness h;
    QObject *menu{}, *grid{}, *rename{}, *remove{};
    bool open() {
        if (!h.window) return false;
        h.window->resize(1180, 780);
        if (!openFolder(h, media) || !activate(h)) return false;
        h.viewer.trigger("grid");
        menu = h.object("gridContextMenu"); grid = h.object("photoGrid"); rename = h.object("renameFlow"); remove = h.object("deleteFlow");
        return menu && grid && rename && remove && settled(5);
    }
    bool settled(int count) {
        return QTest::qWaitFor([&] {
            if (!flag(h, "gridMode") || h.fileGrid.count() != count || h.fileGrid.loading() || h.fileGrid.arriving()) return false;
            for (int row = 0; row < count; ++row) { auto* c = cell(name(h.fileGrid.pathAt(row))); if (!c || c->property("index").toInt() != row) return false; }
            return true;
        }, 15000);
    }
    static QString name(const QString& path) { return QFileInfo(path).fileName(); }
    static QStringList names(const QStringList& paths) { QStringList out; for (const auto& path : paths) out << name(path); return out; }
    QStringList selected() const { return names(h.fileGrid.selectedPaths()); }
    QString cursor() const { return name(h.fileGrid.pathAt(h.fileGrid.cursorRow())); }
    QQuickItem* cell(const QString& file) const {
        for (auto* c : namedAll(h.window, "photoGridCell")) if (c->isVisible() && c->property("name").toString() == file) return c;
        return nullptr;
    }
    void click(const QString& file, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(h.window, Qt::LeftButton, mods, sceneCenter(cell(file))); }
    bool isOpen() const { return menu->property("opened").toBool(); }
    bool rightClick(const QString& file) {
        QTest::mouseClick(h.window, Qt::RightButton, {}, sceneCenter(cell(file)));
        return QTest::qWaitFor([&] { return isOpen(); }, 10000);
    }
    // p2 to p4 selected with the cursor on p4, and the menu open on p3.
    bool openInSelection() {
        click("p2.png"); click("p4.png", Qt::ShiftModifier);
        return selected() == QStringList{"p2.png", "p3.png", "p4.png"} && cursor() == "p4.png" && rightClick("p3.png");
    }
    QQuickItem* row(const char* id) const { return menu->findChild<QQuickItem*>(QString("menuItem-") + id); }
    QString text(const char* id) const { return row(id)->property("text").toString(); }
    void choose(const char* id) { QTest::mouseClick(h.window, Qt::LeftButton, {}, sceneCenter(row(id))); }
    QString notice() const { return grid->property("noticeText").toString(); }
    bool modal() const { return flag(h, "modalOpen"); }
};
QString clipboardText() { return QGuiApplication::clipboard()->text(); }
QStringList clipboardNames() {
    QStringList out;
    if (const auto* mime = QGuiApplication::clipboard()->mimeData()) for (const auto& url : mime->urls()) out << Grid::name(url.toLocalFile());
    return out;
}
}

class MenuTargetUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir* config{};
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = new QTemporaryDir; qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); delete config; config = nullptr; }

    // ---- The rows of the menu
    void openTakesTheFileUnderThePointer_data() {
        QTest::addColumn<bool>("keyboard");
        QTest::newRow("clicked") << false;
        QTest::newRow("Down, Enter") << true;
    }
    void openTakesTheFileUnderThePointer() {
        QFETCH(bool, keyboard);
        Grid g; QVERIFY(g.open()); QVERIFY(g.openInSelection());
        QSignalSpy opened(g.grid, SIGNAL(itemActivated(QString)));
        QCOMPARE(g.selected(), QStringList({"p2.png", "p3.png", "p4.png"}));
        QCOMPARE(g.text("grid-open"), QString("Open “p3.png”"));
        QCOMPARE(g.text("delete-selection"), QString("Move 3 items to the %1").arg(trashName()));
        if (keyboard) { QTest::keyClick(g.h.window, Qt::Key_Down); QTest::keyClick(g.h.window, Qt::Key_Return); }
        else g.choose("grid-open");
        QTRY_COMPARE_WITH_TIMEOUT(opened.size(), 1, 10000);
        QCOMPARE(Grid::name(opened.first().first().toString()), QString("p3.png"));
        QTRY_COMPARE_WITH_TIMEOUT(g.h.viewer.fileName(), QString("p3.png"), 10000);
    }
    void deleteTakesTheWholeSelection() {
        Grid g; QVERIFY(g.open()); QVERIFY(g.openInSelection());
        g.choose("delete-selection");
        QTRY_COMPARE_WITH_TIMEOUT(g.remove->property("phase").toString(), QString("confirm"), 10000);
        QCOMPARE(g.remove->property("targets").toList().size(), 3);
    }
    void aClickOutsideTheSelectionSelectsThatFile() {
        Grid g; QVERIFY(g.open());
        g.click("p2.png"); g.click("p4.png", Qt::ShiftModifier);
        QVERIFY(g.rightClick("p5.png"));
        QCOMPARE(g.selected(), QStringList{"p5.png"});
        QCOMPARE(g.text("grid-open"), QString("Open “p5.png”"));
        QCOMPARE(g.text("delete-selection"), QString("Move “p5.png” to the %1").arg(trashName()));
    }
    void aMenuOnTheEmptyAreaHasNoRowForTheSelection() {
        Grid g; QVERIFY(g.open());
        g.click("p2.png"); g.click("p4.png", Qt::ShiftModifier);
        auto* view = named(g.h.window, "photoGridView"); QVERIFY(view);
        QTest::mouseClick(g.h.window, Qt::RightButton, {}, view->mapToScene(QPointF(view->width() - 6, view->height() - 6)).toPoint());
        QTRY_VERIFY_WITH_TIMEOUT(g.isOpen(), 10000);
        QCOMPARE(g.selected(), QStringList({"p2.png", "p3.png", "p4.png"}));
        for (const char* id : {"grid-open", "delete-selection"}) QVERIFY2(!g.row(id)->isVisible(), id);
        for (const char* id : {"grid-up", "grid-select-all"}) QVERIFY2(g.row(id)->isVisible(), id);
    }
    // The menu key and Shift+F10 use the focused file, also when Ctrl took it out of the selection.
    void theMenuKeysUseTheFocusedFile_data() {
        QTest::addColumn<int>("key"); QTest::addColumn<int>("modifiers"); QTest::addColumn<bool>("deselected");
        QTest::newRow("Menu") << int(Qt::Key_Menu) << int(Qt::NoModifier) << false;
        QTest::newRow("Shift+F10") << int(Qt::Key_F10) << int(Qt::ShiftModifier) << false;
        QTest::newRow("Menu, focused file not selected") << int(Qt::Key_Menu) << int(Qt::NoModifier) << true;
    }
    void theMenuKeysUseTheFocusedFile() {
        QFETCH(int, key); QFETCH(int, modifiers); QFETCH(bool, deselected);
        Grid g; QVERIFY(g.open());
        g.click("p2.png"); g.click("p4.png", Qt::ShiftModifier);
        if (deselected) g.click("p3.png", Qt::ControlModifier);
        const QString focused = deselected ? "p3.png" : "p4.png";
        QCOMPARE(g.cursor(), focused);
        QTest::keyClick(g.h.window, Qt::Key(key), Qt::KeyboardModifiers(modifiers));
        QTRY_VERIFY_WITH_TIMEOUT(g.isOpen(), 10000);
        QCOMPARE(g.text("grid-open"), QString("Open “%1”").arg(focused));
        QCOMPARE(g.text("delete-selection"), deselected ? QString("Move “p3.png” to the %1").arg(trashName()) : QString("Move 3 items to the %1").arg(trashName()));
    }

    // ---- Commands that reach the open menu by key
    void renameTakesTheFileUnderThePointer_data() {
        QTest::addColumn<bool>("deselected");
        QTest::newRow("cursor on another selected file") << false;
        QTest::newRow("cursor on a file Ctrl deselected") << true;
    }
    void renameTakesTheFileUnderThePointer() {
        QFETCH(bool, deselected);
        Grid g; QVERIFY(g.open());
        if (deselected) {
            g.click("p2.png"); g.click("p4.png", Qt::ShiftModifier); g.click("p4.png", Qt::ControlModifier);
            QCOMPARE(g.cursor(), QString("p4.png")); QCOMPARE(g.selected(), QStringList({"p2.png", "p3.png"}));
            QVERIFY(g.rightClick("p3.png"));
        } else QVERIFY(g.openInSelection());
        g.h.viewer.trigger("rename");
        QCOMPARE(Grid::name(g.rename->property("renameTargetPath").toString()), QString("p3.png"));
    }
    void copyPathTakesTheFileUnderThePointer() {
        Grid g; QVERIFY(g.open()); QVERIFY(g.openInSelection());
        QGuiApplication::clipboard()->setText("sentinel");
        g.h.viewer.trigger("copy-path");
        QTRY_VERIFY_WITH_TIMEOUT(clipboardText() != "sentinel", 10000);
        QVERIFY2(clipboardText().trimmed().endsWith("p3.png") && !clipboardText().contains("p2.png"), qPrintable(clipboardText()));
    }
    void copyTakesTheWholeSelection() {
        Grid g; QVERIFY(g.open()); QVERIFY(g.openInSelection());
        // Something else is selected by the time the command runs: the menu still has its files.
        g.h.fileGrid.select(g.h.fileGrid.rowOf(g.media.path(4)), DirectoryEntryModel::Replace);
        g.h.viewer.trigger("copy-file");
        QTRY_COMPARE_WITH_TIMEOUT(clipboardNames(), QStringList({"p2.png", "p3.png", "p4.png"}), 10000);
        QCOMPARE(g.grid->property("menuTarget").isNull(), false);
    }
    // Once the menu is closed, keys go back to the focused file and the selection.
    void aClosedMenuLeavesNothingBehind() {
        Grid g; QVERIFY(g.open()); QVERIFY(g.openInSelection());
        QMetaObject::invokeMethod(g.menu, "close");
        QTRY_VERIFY_WITH_TIMEOUT(!g.grid->property("menuHasFile").toBool(), 10000);
        g.h.viewer.trigger("rename");
        QCOMPARE(Grid::name(g.rename->property("renameTargetPath").toString()), QString("p4.png"));
    }
    void aSecondMenuTakesItsOwnFile() {
        Grid g; QVERIFY(g.open()); QVERIFY(g.openInSelection());
        QMetaObject::invokeMethod(g.menu, "close");
        QVERIFY(g.rightClick("p5.png")); // before the first one's clean-up has run
        QCoreApplication::processEvents();
        QCOMPARE(g.text("grid-open"), QString("Open “p5.png”"));
        QCOMPARE(g.text("delete-selection"), QString("Move “p5.png” to the %1").arg(trashName()));
        QSignalSpy opened(g.grid, SIGNAL(itemActivated(QString)));
        g.choose("grid-open");
        QTRY_COMPARE_WITH_TIMEOUT(opened.size(), 1, 10000);
        QCOMPARE(Grid::name(opened.first().first().toString()), QString("p5.png"));
    }

    // ---- Rows that move or go while the menu is open
    void movedRowsKeepTheMenusFiles_data() {
        QTest::addColumn<QString>("command");
        for (const char* id : {"grid-open", "delete-selection", "rename"}) QTest::newRow(id) << QString(id);
    }
    void movedRowsKeepTheMenusFiles() {
        QFETCH(QString, command);
        Grid g; QVERIFY(g.open()); QVERIFY(g.openInSelection());
        for (int i = 0; i < 3; ++i) QVERIFY(QDir(g.media.dir.path()).mkdir(QString("a%1").arg(i)));
        g.h.fileGrid.refresh();
        QVERIFY(g.settled(8));
        QCOMPARE(g.h.fileGrid.rowOf(g.media.path(2)), 5); // it was at 2
        QVERIFY(g.isOpen());
        QSignalSpy opened(g.grid, SIGNAL(itemActivated(QString)));
        if (command == "rename") {
            g.h.viewer.trigger("rename");
            QCOMPARE(Grid::name(g.rename->property("renameTargetPath").toString()), QString("p3.png"));
        } else if (command == "grid-open") {
            g.choose("grid-open");
            QTRY_COMPARE_WITH_TIMEOUT(opened.size(), 1, 10000);
            QCOMPARE(Grid::name(opened.first().first().toString()), QString("p3.png"));
        } else {
            g.h.fileGrid.select(0, DirectoryEntryModel::Replace);
            QCOMPARE(g.text("delete-selection"), QString("Move 3 items to the %1").arg(trashName()));
            g.choose("delete-selection");
            QTRY_COMPARE_WITH_TIMEOUT(g.remove->property("phase").toString(), QString("confirm"), 10000);
            QStringList named; for (const auto& t : g.remove->property("targets").toList()) named << Grid::name(t.toMap().value("path").toString());
            QCOMPARE(named, QStringList({"p2.png", "p3.png", "p4.png"}));
        }
    }
    void aCommandWhoseFileHasGoneSaysSo_data() {
        QTest::addColumn<QString>("command");
        for (const char* id : {"grid-open", "rename", "copy-path", "reveal-in-file-manager"}) QTest::newRow(id) << QString(id);
    }
    void aCommandWhoseFileHasGoneSaysSo() {
        QFETCH(QString, command);
        Grid g; QVERIFY(g.open()); QVERIFY(g.openInSelection());
        QVERIFY(QFile::remove(g.media.path(2)));
        g.h.fileGrid.refresh();
        QVERIFY(g.settled(4));
        QVERIFY(g.isOpen());
        QSignalSpy opened(g.grid, SIGNAL(itemActivated(QString)));
        QGuiApplication::clipboard()->setText("sentinel");
        if (command == "grid-open") g.choose("grid-open"); else g.h.viewer.trigger(command);
        QTRY_COMPARE_WITH_TIMEOUT(g.notice(), QString("“p3.png” is no longer in this folder."), 10000);
        QCOMPARE(opened.size(), 0);
        QVERIFY(!g.modal());
        QCOMPARE(clipboardText(), QString("sentinel"));
    }
    void copyLeavesOutTheFilesThatHaveGone_data() {
        QTest::addColumn<QList<int>>("gone"); QTest::addColumn<QString>("notice"); QTest::addColumn<QStringList>("copied");
        QTest::newRow("one") << QList<int>{2} << "1 selected item is no longer in this folder." << QStringList{"p2.png", "p4.png"};
        QTest::newRow("all") << QList<int>{1, 2, 3} << "3 selected items are no longer in this folder." << QStringList{};
    }
    void copyLeavesOutTheFilesThatHaveGone() {
        QFETCH(QList<int>, gone); QFETCH(QString, notice); QFETCH(QStringList, copied);
        Grid g; QVERIFY(g.open()); QVERIFY(g.openInSelection());
        for (const int i : gone) QVERIFY(QFile::remove(g.media.path(i)));
        g.h.fileGrid.refresh();
        QVERIFY(g.settled(5 - int(gone.size())));
        QGuiApplication::clipboard()->setText("sentinel");
        g.h.viewer.trigger("copy-file");
        QTRY_COMPARE_WITH_TIMEOUT(g.notice(), notice, 10000);
        QCOMPARE(clipboardNames(), copied);
    }
    void deleteNamesTheFilesThatHaveGone() {
        Grid g; QVERIFY(g.open()); QVERIFY(g.openInSelection());
        QVERIFY(QFile::remove(g.media.path(2)));
        g.h.fileGrid.refresh();
        QVERIFY(g.settled(4));
        g.choose("delete-selection");
        QTRY_COMPARE_WITH_TIMEOUT(g.remove->property("phase").toString(), QString("confirm"), 10000);
        QCOMPARE(g.remove->property("targets").toList().size(), 2);
        const QVariantList rejected = g.remove->property("rejected").toList();
        QCOMPARE(rejected.size(), 1);
        QCOMPARE(rejected.first().toMap().value("reason").toString(), QString("missing"));
    }
};
QTEST_MAIN(MenuTargetUiTests)
#include "menu_target_ui_tests.moc"
