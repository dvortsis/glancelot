// MENU-TARGET through the shipped ui/Main.qml: what each row of the grid's menu acts on, also when files move, leave or are replaced
// while it is open, and what the same commands act on by key. Generated files in a folder of the test's own. No question is answered,
// and the trash is a fake that refuses, so the program itself moves nothing.
#include "glancelot/platform_integration.hpp"
#include "glancelot/seen_files.hpp"
#include "selection_export_service.hpp" // registers the QML type of the export dialog
#include "ui_test_support.hpp"
#include <QMimeData>
#include <QMutex>
#include <QSignalSpy>
#include <qpa/qwindowsysteminterface.h>

using namespace glancelot;
namespace {
constexpr int kWait = 20000;
struct RefusingTrash final : TrashBackend {
    DeleteResult moveToTrash(const MutationTarget& target) override { return {target.path, DeleteOutcome::Failed, {}, {}}; }
};
bool photo(const QString& path, int hue, QSize size = QSize(320, 200)) {
    QImage image(size, QImage::Format_RGB32);
    image.fill(QColor::fromHsv(hue, 120, 180));
    return image.save(path, "JPG");
}
struct Album {
    QTemporaryDir root;
    QString photos = root.filePath("photos"), away = root.filePath("away");
    QString file(const QString& name) const { return photos + '/' + name; }
    bool make() const {
        if (!root.isValid() || !QDir().mkpath(photos + "/sub") || !QDir().mkpath(away)) return false;
        for (int i = 1; i <= 5; ++i) if (!photo(file(QString("p%1.jpg").arg(i)), 50 * i)) return false;
        QFile notes(file("notes.txt"));
        return notes.open(QIODevice::WriteOnly) && notes.write("x") == 1;
    }
    bool leaves(const QString& name) const { return QFile::rename(file(name), away + '/' + name); }
    static constexpr int items = 7;
};
// The folder's names that the file manager was asked to show. It is asked on a thread of its own.
struct Asked {
    QMutex lock;
    QStringList names;
    QStringList all() { const QMutexLocker locker(&lock); return names; }
};
QStringList leaves(const QStringList& paths) {
    QStringList names;
    for (const QString& path : paths) names << QDir::fromNativeSeparators(path).section('/', -1);
    return names;
}
QStringList strings(const QVariant& value) { return value.canConvert<QJSValue>() ? value.value<QJSValue>().toVariant().toStringList() : value.toStringList(); }
QStringList copied() { return leaves(QGuiApplication::clipboard()->text().remove('\r').split('\n', Qt::SkipEmptyParts)); }
}

class MenuTargetUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir config;
    std::unique_ptr<Harness> h; // one window for all rows
    std::unique_ptr<Album> album;
    std::shared_ptr<Asked> asked = std::make_shared<Asked>();

    QQuickItem* part(const char* name) const { return named(h->window, name); }
    QObject* menu() const { return h->object("gridContextMenu"); }
    QQuickItem* entry(const QString& command) const { return menu()->findChild<QQuickItem*>("menuItem-" + command); }
    QString notice() const { return h->object("deleteFlow")->property("noticeText").toString(); }
    int row(const QString& name) const { return h->fileGrid.rowOf(album->file(name)); }
    bool listed(int count) const {
        return QTest::qWaitFor([&] { return !h->fileGrid.loading() && !h->fileGrid.arriving() && h->fileGrid.count() == count && !part("photoGrid")->property("placeCursor").toBool() && h->fileGrid.cursorRow() >= 0; }, kWait);
    }
    bool show(const QString& view) { // a fresh folder, with p1.jpg open
        album = std::make_unique<Album>();
        if (!album->make()) return false;
        h->viewer.trigger("view-preview");
        h->viewer.open(album->file("p1.jpg"));
        if (!QTest::qWaitFor([&] { return h->viewer.isCurrentImage(album->file("p1.jpg")) && h->viewer.imageReady() && !h->viewer.loading() && h->viewer.fileCount() == 5; }, kWait)) return false;
        h->viewer.trigger(view);
        if (!QTest::qWaitFor([&] { return flag(*h, view == "view-grid" ? "gridMode" : "combinedMode") && QDir(h->fileGrid.directory()) == QDir(album->photos); }, kWait) || !listed(Album::items)) return false;
        QMetaObject::invokeMethod(part("photoGrid"), "focusGrid");
        return QTest::qWaitFor([&] { return h->window->property("focusRegion").toString() == "grid"; }, kWait);
    }
    void pick(const QStringList& names) const {
        for (const QString& name : names) h->fileGrid.select(row(name), name == names.first() ? DirectoryEntryModel::Replace : DirectoryEntryModel::Toggle);
    }
    QQuickItem* tile(const QString& name) const {
        for (auto* cell : namedAll(h->window, "photoGridCell")) if (cell->isVisible() && cell->property("path").toString() == album->file(name)) return cell;
        return nullptr;
    }
    bool opened() const { return QTest::qWaitFor([&] { return menu()->property("opened").toBool(); }, kWait); }
    bool menuOn(const QString& name) const {
        if (!QTest::qWaitFor([&] { return tile(name) != nullptr; }, kWait)) return false;
        h->window->grabWindow(); // the layout is done
        QTest::mouseClick(h->window, Qt::RightButton, {}, sceneCenter(tile(name)));
        return opened();
    }
    bool choose(const QString& command) const {
        auto* item = entry(command);
        if (!item || !item->isVisible() || !item->isEnabled()) return false;
        h->window->grabWindow();
        QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneCenter(item));
        return QTest::qWaitFor([&] { return !menu()->property("visible").toBool(); }, kWait);
    }
    bool gone(const QString& name) const { // and the grid knows
        h->fileGrid.refresh();
        return QTest::qWaitFor([&] { return !h->fileGrid.loading() && row(name) < 0; }, kWait);
    }
    QStringList exported() const {
        QVariant paths;
        QMetaObject::invokeMethod(h->object("exportFlow"), "targets", Q_RETURN_ARG(QVariant, paths));
        return leaves(strings(paths));
    }
private slots:
    void initTestCase() {
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        PlatformIntegration::setRevealer([asked = asked](const QString& path) { const QMutexLocker locker(&asked->lock); asked->names << leaves({path}); return true; });
        h = std::make_unique<Harness>(std::make_unique<RefusingTrash>());
        QVERIFY(h->window);
        h->window->resize(1180, 780);
        h->viewer.setFilmstripVisible(false);
        QVERIFY(activate(*h));
    }
    void init() {
        { const QMutexLocker locker(&asked->lock); asked->names.clear(); }
        h->object("deleteFlow")->setProperty("noticeText", QString());
        QGuiApplication::clipboard()->setText("nothing");
    }
    void cleanup() { // no question stays open
        QMetaObject::invokeMethod(menu(), "close");
        QMetaObject::invokeMethod(h->object("deleteFlow"), "closeConfirm");
        if (auto* dialog = h->object("renameDialog")) QMetaObject::invokeMethod(dialog, "close");
        if (auto* dialog = h->object("exportDialog")) QMetaObject::invokeMethod(dialog, "close");
        h->viewer.setTreeVisible(false); h->viewer.setTreePinned(false);
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen") && !menu()->property("visible").toBool(), kWait);
    }
    void cleanupTestCase() { h.reset(); PlatformIntegration::setRevealer({}); qunsetenv("GLANCELOT_CONFIG_DIR"); }

    void theRowsSayWhatTheyTake() {
        QVERIFY(show("view-grid"));
        const auto text = [&](const char* command) { auto* item = entry(command); return item && item->isVisible() ? item->property("text").toString() : QString("hidden"); };
        QVERIFY(menuOn("p2.jpg"));
        QCOMPARE(text("grid-open"), QString("Open")); QCOMPARE(text("rename"), QString("Rename…")); QCOMPARE(text("reveal-in-file-manager"), QString("Show in folder"));
        QCOMPARE(text("copy-path"), QString("Copy path")); QCOMPARE(text("delete-selection"), QString("Move “p2.jpg” to the %1").arg(trashName()));
        QCOMPARE(text("compare"), QString("hidden"));
        QMetaObject::invokeMethod(menu(), "close"); QTRY_VERIFY_WITH_TIMEOUT(!menu()->property("visible").toBool(), kWait);
        pick({"p1.jpg", "p2.jpg", "p3.jpg", "notes.txt"});
        QVERIFY(menuOn("p2.jpg"));
        QCOMPARE(h->fileGrid.selectedCount(), 4);
        QCOMPARE(text("grid-open"), QString("Open “p2.jpg”")); QCOMPARE(text("rename"), QString("Rename “p2.jpg”…")); QCOMPARE(text("reveal-in-file-manager"), QString("Show “p2.jpg” in its folder"));
        QCOMPARE(text("copy-path"), QString("Copy 4 paths")); QCOMPARE(text("delete-selection"), QString("Move 4 items to the %1").arg(trashName()));
        QCOMPARE(text("compare"), QString("Compare 3 photos"));
        QMetaObject::invokeMethod(menu(), "close"); QTRY_VERIFY_WITH_TIMEOUT(!menu()->property("visible").toBool(), kWait);
        // On empty space nothing acts on the four, which stay selected.
        auto* view = part("photoGridView"); QVERIFY(view);
        QTest::mouseClick(h->window, Qt::RightButton, {}, view->mapToScene(QPointF(view->width() - 20, view->height() - 20)).toPoint());
        QVERIFY(opened());
        QStringList offered;
        for (auto* item : menuRows(menu())) if (item->isVisible()) offered << item->objectName();
        offered.sort();
        QCOMPARE(offered, QStringList({"menuItem-grid-select-all", "menuItem-grid-up"}));
        QCOMPARE(h->fileGrid.selectedCount(), 4);
    }

    // p1 to p3 are selected and the menu is opened on p2. While it is open the selection becomes another one.
    void theSelectionChangesUnderTheMenu_data() {
        QTest::addColumn<QString>("command"); QTest::addColumn<QStringList>("takes");
        const QStringList three{"p1.jpg", "p2.jpg", "p3.jpg"};
        for (const char* one : {"grid-open", "rename", "reveal-in-file-manager"}) QTest::newRow(one) << one << QStringList{"p2.jpg"};
        for (const char* all : {"copy-path", "delete-selection"}) QTest::newRow(all) << all << three;
    }
    void theSelectionChangesUnderTheMenu() {
        QFETCH(QString, command); QFETCH(QStringList, takes);
        QVERIFY(show("view-grid"));
        pick({"p1.jpg", "p2.jpg", "p3.jpg"});
        QVERIFY(menuOn("p2.jpg"));
        pick({"p5.jpg"});
        QVERIFY(choose(command));
        const auto took = [&]() -> QStringList {
            if (command == "grid-open") return h->viewer.isCurrentImage(album->file("p2.jpg")) ? QStringList{"p2.jpg"} : QStringList();
            if (command == "rename") return leaves({h->object("renameFlow")->property("renameTargetPath").toString()});
            if (command == "reveal-in-file-manager") return asked->all();
            if (command == "copy-path") return copied();
            return leaves(strings(h->object("deleteFlow")->property("requestPaths")));
        };
        QTRY_COMPARE_WITH_TIMEOUT(took(), takes, kWait);
        if (command == "grid-open") return; // the photo has the keys now
        pick({"p4.jpg"}); // and the next command by key takes what is selected then
        h->viewer.trigger("copy-path");
        QCOMPARE(copied(), QStringList{"p4.jpg"});
    }

    void thePhotoLeavesUnderTheMenu_data() {
        QTest::addColumn<QString>("command");
        for (const char* command : {"grid-open", "rename", "reveal-in-file-manager", "copy-path", "delete-selection"}) QTest::newRow(command) << command;
    }
    void thePhotoLeavesUnderTheMenu() {
        QFETCH(QString, command);
        QVERIFY(show("view-combined")); // where the preview names another photo then
        pick({"p2.jpg"});
        QVERIFY(menuOn("p2.jpg"));
        QVERIFY(album->leaves("p2.jpg")); QVERIFY(gone("p2.jpg"));
        QVERIFY(choose(command));
        QVERIFY2(notice().contains("p2.jpg"), qPrintable(notice()));
        QVERIFY(!flag(*h, "modalOpen"));
        QCOMPARE(h->object("deleteFlow")->property("phase").toString(), QString());
        QCOMPARE(copied(), QStringList{"nothing"}); QCOMPARE(asked->all(), QStringList());
        QCOMPARE(flag(*h, "combinedMode"), true);
    }
    void oneOfSeveralLeavesUnderTheMenu() {
        QVERIFY(show("view-grid"));
        pick({"p1.jpg", "p2.jpg", "p3.jpg"});
        QVERIFY(menuOn("p3.jpg"));
        QVERIFY(album->leaves("p2.jpg")); QVERIFY(gone("p2.jpg"));
        QVERIFY(choose("copy-path"));
        QCOMPARE(copied(), QStringList({"p1.jpg", "p3.jpg"}));
        QVERIFY2(notice().contains("Some of these items"), qPrintable(notice()));
    }
    // Another file takes the name while the menu is open, and the grid has already listed it. The menu meant the one before.
    void anotherPhotoTakesTheNameUnderTheMenu() {
        QVERIFY(show("view-grid"));
        QTRY_VERIFY_WITH_TIMEOUT(SeenFiles::from(h->fileGrid.seenFiles()).find(album->file("p2.jpg")).known, kWait);
        QVERIFY(menuOn("p2.jpg"));
        QVERIFY(album->leaves("p2.jpg")); QVERIFY(gone("p2.jpg"));
        QVERIFY(photo(album->file("p2.jpg"), 300, QSize(500, 400)));
        h->fileGrid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!h->fileGrid.loading() && row("p2.jpg") >= 0, kWait);
        QVERIFY(choose("delete-selection"));
        auto* flow = h->object("deleteFlow");
        QTRY_COMPARE_WITH_TIMEOUT(flow->property("phase").toString(), QString("confirm"), kWait);
        const QVariantMap plan = flow->property("summary").toMap();
        QCOMPARE(plan["targets"].toList().size(), 0);
        QCOMPARE(plan["rejected"].toList().size(), 1);
    }

    // By key and by command: what the pane with the keys shows. p1 and p3 are selected in the grid, and the preview shows p1.
    void aCommandTakesWhatItsPaneShows_data() {
        QTest::addColumn<QString>("pane"); QTest::addColumn<QStringList>("takes"); QTest::addColumn<QString>("shows");
        QTest::newRow("the grid") << "grid" << QStringList({"p1.jpg", "p3.jpg"}) << "p1.jpg";
        QTest::newRow("the preview") << "preview" << QStringList{"p1.jpg"} << "p1.jpg";
        QTest::newRow("the folder tree") << "tree" << QStringList{"sub"} << "sub";
    }
    void aCommandTakesWhatItsPaneShows() {
        QFETCH(QString, pane); QFETCH(QStringList, takes); QFETCH(QString, shows);
        QVERIFY(show("view-combined"));
        pick({"p3.jpg", "p1.jpg"});
        QTRY_COMPARE_WITH_TIMEOUT(leaves({h->window->property("previewItem").toString()}), QStringList{"p1.jpg"}, kWait);
        if (pane == "tree") {
            h->viewer.setTreePinned(true); h->viewer.setTreeVisible(true);
            auto* list = part("folderList"); QVERIFY(list);
            int at = -1;
            QTRY_VERIFY_WITH_TIMEOUT(([&] {
                if (h->folders.count() == 1) h->folders.expand(0);
                for (at = 0; at < h->folders.count(); ++at) if (QDir::cleanPath(h->folders.rowInfo(at).value("path").toString()) == album->photos + "/sub") return h->folders.pendingLoads() == 0;
                return false;
            }()), kWait);
            list->forceActiveFocus(Qt::TabFocusReason); list->setProperty("currentIndex", at);
            QTRY_COMPARE_WITH_TIMEOUT(h->window->property("focusRegion").toString(), QString("tree"), kWait);
        } else {
            QVERIFY(QMetaObject::invokeMethod(h->window, "focusPane", Q_ARG(QVariant, pane)));
            QTRY_COMPARE_WITH_TIMEOUT(flag(*h, "gridScope"), pane == "grid", kWait);
        }
        h->viewer.trigger("copy-path"); QCOMPARE(copied(), takes);
        QGuiApplication::clipboard()->clear();
        h->viewer.trigger("copy-file");
        QStringList files;
        for (const QUrl& url : QGuiApplication::clipboard()->mimeData()->urls()) files << url.toLocalFile();
        QCOMPARE(leaves(files), takes);
        QCOMPARE(exported(), takes);
        h->viewer.trigger("reveal-in-file-manager"); QTRY_COMPARE_WITH_TIMEOUT(asked->all(), QStringList{shows}, kWait);
        // The dialog has the keys itself once it is open, and asks again what it is about.
        h->viewer.trigger("export-selection");
        QTRY_VERIFY_WITH_TIMEOUT(h->object("exportDialog") && h->object("exportDialog")->property("opened").toBool(), kWait);
        QCOMPARE(exported(), takes);
    }

    // A finger that rests in the window keeps the presses from being counted.
    void aDoubleClickWorksBesideARestingFinger() {
        QVERIFY(show("view-grid"));
        QTRY_VERIFY_WITH_TIMEOUT(tile("p4.jpg"), kWait);
        h->window->grabWindow();
        const QPoint at = sceneCenter(tile("p4.jpg")), edge(2, h->window->height() / 2);
        static QPointingDevice* finger = QTest::createTouchDevice();
        ulong clock = 100000; // of its own: QTest's keeps two presses too far apart for a double-click
        const auto touch = [&](QEventPoint::State state) {
            QWindowSystemInterface::TouchPoint point;
            point.id = 1; point.state = state; point.pressure = 1;
            point.area = QRectF(h->window->mapToGlobal(edge) - QPoint(1, 1), QSizeF(2, 2));
            QWindowSystemInterface::handleTouchEvent<QWindowSystemInterface::SynchronousDelivery>(h->window, clock += 20, finger, {point});
        };
        const auto mouse = [&](QEvent::Type type, Qt::MouseButtons down) {
            QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::SynchronousDelivery>(h->window, clock += 20, QPointF(at), QPointF(h->window->mapToGlobal(at)), down, Qt::LeftButton, type);
        };
        QSignalSpy activated(part("photoGrid"), SIGNAL(itemActivated(QString)));
        touch(QEventPoint::Pressed);
        const auto lift = qScopeGuard([&] { touch(QEventPoint::Released); });
        for (int i = 0; i < 2; ++i) { mouse(QEvent::MouseButtonPress, Qt::LeftButton); mouse(QEvent::MouseButtonRelease, Qt::NoButton); }
        QCOMPARE(activated.size(), 1);
        QCOMPARE(leaves({activated.first().first().toString()}), QStringList{"p4.jpg"});
    }
};
QTEST_MAIN(MenuTargetUiTests)
#include "menu_target_ui_tests.moc"
