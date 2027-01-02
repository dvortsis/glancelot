// SHOWN-FILE-IDENTITY through the shipped ui/Main.qml, with the real decoder: each command carries the files that its pane showed when
// it began, and says so when a name belongs to another one by now. Generated photos in a folder of the test's own, and a fake trash.
#include "fs_monitor.hpp"
#include "glancelot/seen_files.hpp"
#include "selection_export_service.hpp" // registers the QML type of the export dialog
#include "ui_test_support.hpp"
#include <QSignalSpy>

using namespace glancelot;
namespace {
constexpr int kWait = 20000;
struct FakeTrash final : TrashBackend {
    QString bin;
    explicit FakeTrash(QString folder) : bin(std::move(folder)) {}
    DeleteResult moveToTrash(const MutationTarget& target) override {
        const QString path = fs_watch::display(target.path), to = bin + '/' + QFileInfo(path).fileName();
        return {target.path, QFile::rename(path, to) ? DeleteOutcome::Trashed : DeleteOutcome::Failed, {}, {}};
    }
};
bool photo(const QString& path, int hue) {
    QImage image(320, 200, QImage::Format_RGB32);
    image.fill(QColor::fromHsv(hue, 120, 180));
    if (!image.save(path, "JPG")) return false;
    QFile file(path); // a modified time of its own: two of them can be equally long, and made within one tick of the clock
    return file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime::currentDateTime().addSecs(-3600 - 60 * hue), QFileDevice::FileModificationTime);
}
struct Album {
    QTemporaryDir root;
    QString photos{root.filePath("photos")}, away{root.filePath("away")}, to{root.filePath("to")};
    QString file(const QString& name) const { return photos + '/' + name; }
    bool make(int more = 0) const {
        return root.isValid() && QDir().mkpath(photos) && QDir().mkpath(away) && QDir().mkpath(to) && photo(file("a.jpg"), 10) && photo(file("b.jpg"), 80)
            && photo(file("c.jpg"), 150) && photo(away + "/other.jpg", 220) && copies(more);
    }
    bool copies(int count) const {
        for (int i = 0; i < count; ++i) if (!QFile::copy(file("c.jpg"), file(QString("d%1.jpg").arg(i, 3, 10, QLatin1Char('0'))))) return false;
        return true;
    }
    bool anotherTakesTheName() const { return QFile::rename(file("b.jpg"), away + "/b.jpg") && QFile::rename(away + "/other.jpg", file("b.jpg")); }
};
// One window for all rows. While `deferred`, nothing that happens in a folder reaches it, as between two looks of the watcher.
struct Window {
    QTemporaryDir config, bin;
    bool deferred{};
    fs_watch::ControllerTestHooks hooks;
    std::unique_ptr<Harness> h;
    Window() {
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        hooks.deferReconciliation = [this] { return deferred; };
        fs_watch::controllerTestHooks = &hooks;
        h = std::make_unique<Harness>(std::make_unique<FakeTrash>(bin.path()));
        fs_watch::controllerTestHooks = nullptr;
    }
    ~Window() { h.reset(); qunsetenv("GLANCELOT_CONFIG_DIR"); }
};
QStringList names(const QVariant& rows) {
    QStringList all;
    for (const auto& row : rows.toList()) all << row.toMap()["name"].toString();
    all.sort();
    return all;
}
QString reasonOf(const QVariant& rows) { return rows.toList().value(0).toMap()["reason"].toString(); }
QStringList entries(const QString& folder) { return QDir(folder).entryList(QDir::Files, QDir::Name); }
QQuickItem* tileOf(QQuickItem* view, const QString& path) {
    QList<QQuickItem*> pending{view};
    while (view && !pending.isEmpty()) {
        QQuickItem* item = pending.takeFirst();
        if (item->objectName() == "photoGridCell" && item->property("path").toString() == path) return item;
        pending << item->childItems();
    }
    return nullptr;
}
QString textIn(QQuickItem* root) {
    QStringList texts;
    QList<QQuickItem*> pending{root};
    while (root && !pending.isEmpty()) {
        QQuickItem* item = pending.takeFirst();
        const QVariant text = item->property("text");
        if (text.isValid() && item->isVisible()) texts << text.toString();
        pending << item->childItems();
    }
    return texts.join(" | ");
}
}

class ShownFileIdentityUiTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<Window> window;
    Harness& h() { return *window->h; }
    bool show(const Album& album, bool grid, int count = 3) { // b.jpg, as the photo on screen or as the one selected tile
        window->deferred = false;
        h().viewer.trigger("view-preview");
        h().viewer.open(album.file("b.jpg"));
        const auto listed = [&] { return !h().fileGrid.loading() && h().fileGrid.count() == count && SeenFiles::from(h().fileGrid.seenFiles()).find(album.file("b.jpg")).known; };
        if (!QTest::qWaitFor([&] { return h().viewer.isCurrentImage(album.file("b.jpg")) && h().viewer.imageReady() && !h().viewer.loading() && h().viewer.fileCount() == count; }, kWait)) return false;
        if (grid) {
            h().viewer.trigger("grid");
            if (!QTest::qWaitFor([&] { return flag(h(), "gridMode") && listed(); }, kWait)) return false;
            h().fileGrid.select(h().fileGrid.rowOf(album.file("b.jpg")));
        }
        window->deferred = true;
        return grid || (!flag(h(), "gridMode") && SeenFiles::from(h().viewer.seenFiles()).find(album.file("b.jpg")).known);
    }
    static QVariantMap summaryOf(QObject* flow) { return flow->property("summary").toMap(); }
    bool inPhase(QObject* flow, const char* phase) { return QTest::qWaitFor([&] { return flow->property("phase").toString() == phase; }, kWait); }
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        window = std::make_unique<Window>();
        QVERIFY(h().window);
        h().window->resize(1180, 780);
        QVERIFY(activate(h()));
    }
    void cleanupTestCase() { window.reset(); }

    void eachCommand_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<bool>("grid");
        QTest::addColumn<bool>("another");
        for (const char* command : {"delete-selection", "copy-selection", "cut-selection", "rename", "export-selection"})
            for (const bool grid : {false, true}) for (const bool another : {false, true})
                QTest::addRow("%s, %s, %s", command, grid ? "grid" : "photo", another ? "another photo" : "the same") << command << grid << another;
    }
    void eachCommand() {
        QFETCH(QString, command);
        QFETCH(bool, grid);
        QFETCH(bool, another);
        Album album;
        QVERIFY(album.make());
        QVERIFY(show(album, grid));
        const QStringList none, one{"b.jpg"};
        // The photo on screen has the record of its picture. This grid has no thumbnails, so there size and time decide.
        const QString reason = grid ? "changedSinceSeen" : "anotherFile";
        const bool marks = command == "cut-selection" || command == "copy-selection";
        if (marks) h().viewer.trigger(command); // what was shown then counts, however much later it is pasted
        if (another) QVERIFY(album.anotherTakesTheName());
        if (marks) {
            QObject* flow = h().object("transferFlow");
            QVERIFY(QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, album.to)));
            if (another) {
                QVERIFY(inPhase(flow, "confirm"));
                QCOMPARE(names(summaryOf(flow)["targets"]), none);
                QCOMPARE(reasonOf(summaryOf(flow)["rejected"]), reason);
                QTRY_VERIFY_WITH_TIMEOUT(textIn(named(h().window, "transferRejected")).contains(grid ? "It changed after you copied or cut it." : "It's another file by now."), kWait);
                QVERIFY(QMetaObject::invokeMethod(h().object("transferConfirmation"), "close"));
                QCOMPARE(entries(album.to), none);
            } else {
                QTRY_COMPARE_WITH_TIMEOUT(entries(album.to), one, kWait);
                QTRY_VERIFY_WITH_TIMEOUT(flow->property("phase").toString().isEmpty() && !flow->property("awaitingBatch").toBool(), kWait);
            }
        } else if (command == "delete-selection") {
            QObject* flow = h().object("deleteFlow");
            h().viewer.trigger(command);
            QVERIFY(inPhase(flow, "confirm"));
            QCOMPARE(names(summaryOf(flow)["targets"]), another ? none : one);
            QCOMPARE(reasonOf(summaryOf(flow)["rejected"]), another ? reason : QString());
            if (another) QTRY_VERIFY_WITH_TIMEOUT(textIn(named(h().window, "deleteRejected")).contains(grid ? "It changed after it was shown here, so it stays in place." : "It's another file by now, so it stays in place."), kWait);
            QVERIFY(QMetaObject::invokeMethod(flow, "closeConfirm"));
        } else if (command == "rename") {
            QObject* flow = h().object("renameFlow");
            h().viewer.trigger(command);
            QTRY_VERIFY_WITH_TIMEOUT(h().object("renameDialog")->property("opened").toBool(), kWait);
            named(h().window, "renameField")->setProperty("text", "new.jpg");
            QVERIFY(QMetaObject::invokeMethod(flow, "executeRename", Q_ARG(QVariant, true)));
            if (another) {
                QTRY_VERIFY_WITH_TIMEOUT(flow->property("renameFailure").toString().startsWith(grid ? "It changed after" : "It's another file by now"), kWait);
                QVERIFY(QMetaObject::invokeMethod(h().object("renameDialog"), "close"));
                QVERIFY(QFileInfo::exists(album.file("b.jpg")) && !QFileInfo::exists(album.file("new.jpg")));
            } else {
                QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(album.file("new.jpg")) && !h().object("renameDialog")->property("visible").toBool(), kWait);
            }
        } else {
            h().viewer.trigger(command);
            QObject* flow = h().object("exportFlow")->property("item").value<QObject*>();
            QVERIFY(flow);
            QTRY_VERIFY_WITH_TIMEOUT(flow->property("phase").toString() != "checking" && !summaryOf(flow).isEmpty(), kWait);
            QCOMPARE(summaryOf(flow)["files"].toInt(), another ? 0 : 1);
            QCOMPARE(summaryOf(flow)["notSeen"].toInt(), another ? 1 : 0);
            QQuickItem* note = named(h().window, "exportNotSeen");
            QVERIFY(note);
            QTRY_COMPARE_WITH_TIMEOUT(note->isVisible(), another, kWait);
            QVERIFY(QMetaObject::invokeMethod(flow->findChild<QObject*>("exportDialog"), "close"));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h(), "modalOpen"), kWait);
    }
    void theOthersOfASelectionGoOn() {
        Album album;
        QVERIFY(album.make());
        QVERIFY(show(album, true));
        h().fileGrid.selectAll();
        QVERIFY(album.anotherTakesTheName());
        QFile other(album.file("b.jpg"));
        QVERIFY(other.open(QIODevice::ReadOnly));
        const QByteArray bytes = other.readAll();
        other.close();
        QObject* flow = h().object("deleteFlow");
        h().viewer.trigger("delete-selection");
        QVERIFY(inPhase(flow, "confirm"));
        QCOMPARE(names(summaryOf(flow)["targets"]), (QStringList{"a.jpg", "c.jpg"}));
        QCOMPARE(names(summaryOf(flow)["rejected"]), QStringList{"b.jpg"});
        QVERIFY(QMetaObject::invokeMethod(flow, "confirmPlan"));
        QTRY_COMPARE_WITH_TIMEOUT(entries(window->bin.path()), (QStringList{"a.jpg", "c.jpg"}), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!h().fileOperations.busy() && !flag(h(), "modalOpen"), kWait);
        QVERIFY(other.open(QIODevice::ReadOnly));
        QCOMPARE(other.readAll(), bytes);
    }
    // A selected tile keeps its selection when another file takes the name. It means that file once the tile has shown its picture.
    // The list view shows no pictures, so there the row has to be selected again.
    void aSelectedTileAndItsNewPicture_data() {
        QTest::addColumn<bool>("list");
        QTest::addColumn<bool>("nameOnly");
        QTest::newRow("tiles") << false << false;
        QTest::newRow("list") << true << false;
        QTest::newRow("only the name in view") << false << true;
    }
    void aSelectedTileAndItsNewPicture() {
        QFETCH(bool, list);
        QFETCH(bool, nameOnly);
        constexpr int kMore = 120; // enough for the tiles to scroll
        Album album;
        QVERIFY(album.make(nameOnly ? kMore : 0));
        QVERIFY(show(album, true, nameOnly ? 3 + kMore : 3));
        QQuickItem* pane = named(h().window, "photoGrid");
        const auto tiles = qScopeGuard([&] { pane->setProperty("details", false); });
        pane->setProperty("details", list);
        QTRY_COMPARE_WITH_TIMEOUT(pane->property("detailsLayout").toBool(), list, kWait);
        QVERIFY(album.anotherTakesTheName());
        h().fileGrid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!h().fileGrid.loading() && h().fileGrid.ticksBehind() != 0, kWait);
        QObject* flow = h().object("deleteFlow");
        const auto ask = [&] { h().viewer.trigger("delete-selection"); return inPhase(flow, "confirm"); };
        QVERIFY(ask());
        QCOMPARE(names(summaryOf(flow)["rejected"]), QStringList{"b.jpg"});
        QVERIFY(QMetaObject::invokeMethod(flow, "closeConfirm"));
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h(), "modalOpen"), kWait);
        QQuickItem* view = named(h().window, "photoGridView");
        const auto tile = [&] { return tileOf(view, album.file("b.jpg")); };
        const auto source = [&] { return named(h().window, "gridThumb" + QString::number(h().fileGrid.rowOf(album.file("b.jpg"))))->property("source").toUrl(); };
        QUrl earlier;
        qreal top = 0, strip = 0;
        if (nameOnly) { // the tile's lower edge, where its name is, at the upper edge of the view
            QTRY_VERIFY_WITH_TIMEOUT(tile() && tile()->property("pictureShown").toBool(), kWait);
            top = view->property("contentY").toReal();
            strip = tile()->y() + tile()->height() - 12;
            view->setProperty("contentY", strip);
            QCOMPARE(view->property("contentY").toReal(), strip);
            earlier = source();
        }
        h().model.invalidate();
        h().fileGrid.pictureRead(album.file("b.jpg"), h().fileGrid.epoch(), {}); // as the thumbnail service does before the picture comes
        if (nameOnly) {
            QTRY_VERIFY_WITH_TIMEOUT(tile() && source() != earlier && tile()->property("pictureShown").toBool(), kWait);
            QCOMPARE(view->property("contentY").toReal(), strip);
            QVERIFY(h().fileGrid.ticksBehind() != 0);
            QVERIFY(ask());
            QCOMPARE(names(summaryOf(flow)["rejected"]), QStringList{"b.jpg"});
            QVERIFY(QMetaObject::invokeMethod(flow, "closeConfirm"));
            QTRY_VERIFY_WITH_TIMEOUT(!flag(h(), "modalOpen"), kWait);
            view->setProperty("contentY", top);
        }
        if (list) {
            QVERIFY(ask());
            QCOMPARE(names(summaryOf(flow)["rejected"]), QStringList{"b.jpg"});
            QVERIFY(QMetaObject::invokeMethod(flow, "closeConfirm"));
            QTRY_VERIFY_WITH_TIMEOUT(!flag(h(), "modalOpen"), kWait);
            h().fileGrid.select(h().fileGrid.rowOf(album.file("b.jpg")));
        }
        QTRY_COMPARE_WITH_TIMEOUT(h().fileGrid.ticksBehind(), 0, kWait);
        QVERIFY(ask());
        QCOMPARE(names(summaryOf(flow)["targets"]), QStringList{"b.jpg"});
        QVERIFY(QMetaObject::invokeMethod(flow, "closeConfirm"));
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h(), "modalOpen"), kWait);
    }
    // Where no picture can show what has the name now, the text says what helps.
    void itHasToBeSelectedAgain_data() {
        QTest::addColumn<QString>("command");
        for (const char* command : {"delete-selection", "cut-selection", "rename"}) QTest::newRow(command) << command;
    }
    void itHasToBeSelectedAgain() {
        QFETCH(QString, command);
        Album album;
        QVERIFY(album.make());
        QVERIFY(show(album, true));
        QQuickItem* pane = named(h().window, "photoGrid");
        const auto tiles = qScopeGuard([&] { pane->setProperty("details", false); });
        pane->setProperty("details", true);
        QTRY_VERIFY_WITH_TIMEOUT(pane->property("detailsLayout").toBool(), kWait);
        QVERIFY(album.anotherTakesTheName());
        h().fileGrid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!h().fileGrid.loading() && h().fileGrid.ticksBehind() != 0, kWait);
        const QString text = "It was replaced or changed after you selected it";
        h().viewer.trigger(command);
        if (command == "delete-selection") {
            QObject* flow = h().object("deleteFlow");
            QVERIFY(inPhase(flow, "confirm"));
            QTRY_VERIFY_WITH_TIMEOUT(textIn(named(h().window, "deleteRejected")).contains(text), kWait);
            QVERIFY(QMetaObject::invokeMethod(flow, "closeConfirm"));
        } else if (command == "cut-selection") {
            QObject* flow = h().object("transferFlow");
            QVERIFY(QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, album.to)));
            QVERIFY(inPhase(flow, "confirm"));
            QTRY_VERIFY_WITH_TIMEOUT(textIn(named(h().window, "transferRejected")).contains(text), kWait);
            QVERIFY(QMetaObject::invokeMethod(h().object("transferConfirmation"), "close"));
        } else {
            QObject* flow = h().object("renameFlow");
            QTRY_VERIFY_WITH_TIMEOUT(h().object("renameDialog")->property("opened").toBool(), kWait);
            named(h().window, "renameField")->setProperty("text", "new.jpg");
            QVERIFY(QMetaObject::invokeMethod(flow, "executeRename", Q_ARG(QVariant, true)));
            QTRY_VERIFY_WITH_TIMEOUT(flow->property("renameFailure").toString().startsWith(text), kWait);
            QVERIFY(QMetaObject::invokeMethod(h().object("renameDialog"), "close"));
            QVERIFY(QFileInfo::exists(album.file("b.jpg")) && !QFileInfo::exists(album.file("new.jpg")));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h(), "modalOpen"), kWait);
    }
    // Both view: the preview still shows the earlier file, though the folder has been listed again. Delete in either pane means the one
    // in the preview. The other tiles go by the grid.
    void thePreviewBesideTheGrid_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<QString>("photo");
        for (const char* command : {"delete-selection", "delete-current-file", "export-selection"}) QTest::addRow("%s, the one in the preview", command) << command << "b.jpg";
        QTest::newRow("delete-selection, another tile") << "delete-selection" << "c.jpg";
    }
    void thePreviewBesideTheGrid() {
        QFETCH(QString, command);
        QFETCH(QString, photo);
        Album album;
        QVERIFY(album.make());
        QVERIFY(show(album, false));
        h().viewer.trigger("view-combined");
        const auto settled = [&] { return !h().fileGrid.loading() && h().fileGrid.count() == 3 && !named(h().window, "photoGrid")->property("placeCursor").toBool(); };
        QTRY_VERIFY_WITH_TIMEOUT(flag(h(), "combinedMode") && settled() && h().viewer.isCurrentImage(album.file("b.jpg")), kWait);
        QVERIFY(album.anotherTakesTheName());
        QVERIFY(QFile::rename(album.file("c.jpg"), album.away + "/c.jpg") && ::photo(album.file("c.jpg"), 200)); // with a time of its own: on Windows a copy keeps the old one
        h().fileGrid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(settled(), kWait);
        QVERIFY(QMetaObject::invokeMethod(h().window, "focusPane", Q_ARG(QVariant, QString("grid"))));
        const bool refused = photo == "b.jpg";
        const int row = h().fileGrid.rowOf(album.file(photo));
        // Another tile is chosen as a click does it. What only the model selects is nobody's choice while the preview has an opened photo.
        if (refused) h().fileGrid.select(row);
        else QVERIFY(QMetaObject::invokeMethod(named(h().window, "photoGrid"), "select", Q_ARG(QVariant, row), Q_ARG(QVariant, QVariant())));
        QTRY_VERIFY_WITH_TIMEOUT(flag(h(), "gridScope"), kWait);
        h().viewer.trigger(command);
        if (command == "export-selection") {
            QObject* flow = h().object("exportFlow")->property("item").value<QObject*>();
            QVERIFY(flow);
            QTRY_VERIFY_WITH_TIMEOUT(flow->property("phase").toString() != "checking" && !summaryOf(flow).isEmpty(), kWait);
            QCOMPARE(summaryOf(flow)["notSeen"].toInt(), 1);
            QVERIFY(QMetaObject::invokeMethod(flow->findChild<QObject*>("exportDialog"), "close"));
        } else {
            QObject* flow = h().object("deleteFlow");
            QVERIFY(inPhase(flow, "confirm"));
            QCOMPARE(names(summaryOf(flow)["targets"]), refused ? QStringList() : QStringList{photo});
            QCOMPARE(reasonOf(summaryOf(flow)["rejected"]), refused ? QString("anotherFile") : QString());
            QVERIFY(QMetaObject::invokeMethod(flow, "closeConfirm"));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h(), "modalOpen"), kWait);
    }
    // The question is open, and then another set of files is chosen in it: what was shown when it was asked still counts. The sidecar
    // that stays with its photo is named below it.
    void anotherChoiceInTheSameQuestion_data() {
        QTest::addColumn<bool>("move");
        QTest::newRow("delete") << false;
        QTest::newRow("move") << true;
    }
    void anotherChoiceInTheSameQuestion() {
        QFETCH(bool, move);
        Album album;
        QVERIFY(album.make());
        QVERIFY(show(album, true));
        for (const char* name : {"b.xmp", "b.mov"}) { // with the .xmp file alone a move would ask nothing
            QFile beside(album.file(name));
            QVERIFY(beside.open(QIODevice::WriteOnly) && beside.write("generated") == 9);
        }
        QObject* flow = h().object(move ? "transferFlow" : "deleteFlow");
        h().viewer.trigger(move ? "cut-selection" : "delete-selection");
        if (move) QVERIFY(QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, album.to)));
        QVERIFY(inPhase(flow, "confirm"));
        QCOMPARE(names(summaryOf(flow)["targets"]), (QStringList{"b.jpg", "b.xmp"}));
        QVERIFY(album.anotherTakesTheName());
        QVERIFY(QMetaObject::invokeMethod(flow, "setScope", Q_ARG(QVariant, QString("asset"))));
        QTRY_COMPARE_WITH_TIMEOUT(summaryOf(flow)["scope"].toString(), QString("asset"), kWait);
        QCOMPARE(names(summaryOf(flow)["targets"]), QStringList());
        QCOMPARE(names(summaryOf(flow)["rejected"]), QStringList{"b.jpg"});
        QTRY_VERIFY_WITH_TIMEOUT(textIn(named(h().window, move ? "transferRejected" : "deleteRejected")).contains("Its ratings stay with it: b.xmp."), kWait);
        QVERIFY(!named(h().window, move ? "transferConfirm" : "deleteConfirm")->isEnabled());
        QVERIFY(move ? QMetaObject::invokeMethod(h().object("transferConfirmation"), "close") : QMetaObject::invokeMethod(flow, "closeConfirm"));
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h(), "modalOpen"), kWait);
    }
};

QTEST_MAIN(ShownFileIdentityUiTests)
#include "shown_file_identity_ui_tests.moc"
