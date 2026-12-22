// B1-FOLLOWUP: which files delete, rename, cut and copy act on, the destructive menu rows, closing the window during a batch,
// and renames that never replace anything. Service cases first, then the shipped ui/Main.qml. Generated files only.
// GLANCELOT_B1FU_EVIDENCE=<folder> also saves captures of the menus and the question.
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/mutation_service.hpp"
#include "ui_test_support.hpp"
#include <QSignalSpy>
#include <atomic>
#include <functional>
#include <filesystem>
#include <thread>

namespace fs = std::filesystem;
using namespace glancelot;
using copy_safety::FaultPoint;
namespace {
constexpr int kWait = 10000;
// Installs a fault hook for as long as it lives.
struct Hook {
    explicit Hook(copy_safety::FaultHook hook) { copy_safety::setFaultHookForTesting(std::move(hook)); }
    ~Hook() { copy_safety::setFaultHookForTesting({}); }
};
// Holds a worker at one point until released. Released on destruction too, so a failed check can't leave it waiting.
struct Gate {
    std::atomic<bool> open{false};
    std::atomic<bool> entered{false};
    void hold() {
        entered = true;
        while (!open) std::this_thread::sleep_for(std::chrono::milliseconds(5)); // sleep-ok: a worker held until the test releases it
    }
    ~Gate() { open = true; }
};
QString touch(const QTemporaryDir& dir, const QString& name, const QByteArray& bytes = "generated") {
    const QString path = dir.filePath(name);
    return cstest::writeBytes(path, bytes) ? path : QString();
}
QByteArray contents(const QString& path) { QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>"); }
struct Held : Gate { std::atomic<int> asked{0}; };
struct GatedTrash final : TrashBackend { // moves nothing: reports `outcome` for each item
    std::shared_ptr<Held> gate;
    DeleteOutcome outcome;
    explicit GatedTrash(std::shared_ptr<Held> held, DeleteOutcome says = DeleteOutcome::Trashed) : gate(std::move(held)), outcome(says) {}
    DeleteResult moveToTrash(const MutationTarget& target) override { ++gate->asked; gate->hold(); return {target.path, outcome, {}}; }
};
}

class B1FollowupUiTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
    bool open(Harness& h, const char* name) { QObject* d = h.object(name); return d && d->property("visible").toBool(); }
    QQuickItem* shown(Harness& h, const QString& name) {
        for (QQuickItem* candidate : namedAll(h.window, name)) if (candidate->isVisible()) return candidate;
        return nullptr;
    }
    void click(Harness& h, const QString& name) {
        QTRY_VERIFY2_WITH_TIMEOUT(shown(h, name), qPrintable(name), kWait);
        (void)h.window->grabWindow(); // runs the pending layout, so the click lands where the control is now
        QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, sceneCenter(shown(h, name)));
    }
    // The combined view with the grid's cursor on p1 and the preview, which has the keys, stepped to p3.
    void stepThePreview(Harness& h, const Media& media) {
        h.window->resize(1180, 780);
        QVERIFY(openFolder(h, media) && activate(h));
        h.viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode") && h.fileGrid.count() == media.count, kWait);
        QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QString("grid"))));
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridScope"), kWait);
        h.fileGrid.select(h.fileGrid.rowOf(media.path(0)));
        QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QString("preview"))));
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "gridScope") && h.canvas()->hasActiveFocus(), kWait);
        for (int i = 1; i <= 2; ++i) {
            QVERIFY(QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, QString("next"))));
            QTRY_COMPARE_WITH_TIMEOUT(QDir::cleanPath(h.viewer.filePath()), QDir::cleanPath(media.path(i)), kWait);
        }
        QCOMPARE(h.fileGrid.selectedPaths(), QStringList{h.fileGrid.pathAt(h.fileGrid.rowOf(media.path(0)))}); // what the old rule took
    }
    // What the four commands do in the pane that has the keys: `expected` is a file name, or empty for nothing at all. `focus` gives
    // that pane the keys again, because a dialog that closes may give them to another one.
    void checkTargets(Harness& h, const QString& expected, bool byKey, const std::function<void()>& focus) {
        QObject *transfer = h.object("transferFlow"), *remove = h.object("deleteFlow"), *rename = h.object("renameFlow");
        const auto run = [&](const char* command, int key, Qt::KeyboardModifiers modifiers) {
            focus();
            if (QTest::currentTestFailed()) return;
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
        QVERIFY(!touch(media.dir, "notes.txt").isEmpty() && !touch(media.dir, "broken.png", "not a photo").isEmpty() && QDir(media.dir.path()).mkdir("album"));
        h.window->resize(1180, 780);
        h.viewer.setFilmstripVisible(false);
        h.viewer.open(media.path(1));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.fileGrid.count() == media.count + 3, 15000);
        QVERIFY(activate(h));
    }
    QString shownName(Harness& h) { return QFileInfo(h.window->property("previewItem").toString()).fileName(); }
    void capture(Harness& h, const QString& name) {
        const QString folder = qEnvironmentVariable("GLANCELOT_B1FU_EVIDENCE");
        if (!folder.isEmpty()) QVERIFY(h.window->grabWindow().save(QDir(folder).filePath(QString("%1-%2.png").arg(name).arg(h.window->width()))));
    }
    QStringList deletePlan(Harness& h) {
        QStringList paths;
        for (const QVariant& target : h.object("deleteFlow")->property("targets").toList()) paths << QDir::cleanPath(target.toMap()["path"].toString());
        return paths;
    }
    // The row's drawn label: the verb and destination whole, nothing cut off, and a line before the row.
    void checkDestructiveRow(Harness& h, QObject* menu, const char* command, const QString& name) {
        QTRY_VERIFY_WITH_TIMEOUT(menuOpen(menu), kWait);
        (void)h.window->grabWindow();
        auto* row = menu->findChild<QQuickItem*>(QString("menuItem-") + command);
        QVERIFY(row && row->isVisible());
        QCOMPARE(row->property("text").toString(), QString("Move “%1” to the %2").arg(name, trashName())); // what a screen reader says
        QQuickItem* label = nullptr;
        QList<QQuickItem*> pending{row};
        while (!pending.isEmpty() && !label) {
            QQuickItem* at = pending.takeFirst();
            if (at->inherits("QQuickLabel") && at->property("text").toString().startsWith("Move")) label = at;
            pending << at->childItems();
        }
        QVERIFY(label);
        const QString drawn = label->property("text").toString();
        const QString facts = QString("%1 | %2 lines, %3 of %4 wide, window %5").arg(drawn).arg(label->property("lineCount").toInt())
            .arg(label->property("contentWidth").toReal()).arg(label->width()).arg(h.window->width());
        QVERIFY2(drawn.startsWith("Move “" + name.left(3)) && drawn.endsWith("” to the " + trashName()) && !label->property("truncated").toBool(), qPrintable(facts));
        QVERIFY2(name.size() > 20 || drawn.contains(name), qPrintable(facts));
        QVERIFY2(label->property("lineCount").toInt() <= 2 && label->property("contentWidth").toReal() <= label->width() + 1, qPrintable(facts));
        QVERIFY2(label->property("contentHeight").toReal() <= row->height(), qPrintable(facts));
        const QRectF drawnAt = row->mapRectToScene(row->boundingRect());
        QVERIFY2(drawnAt.left() >= 0 && drawnAt.right() <= h.window->width(), qPrintable(facts));
        QQuickItem* before = nullptr;
        for (int i = 1; i < menu->property("count").toInt(); ++i) {
            QQuickItem *item = nullptr, *previous = nullptr;
            QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, i));
            QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, previous), Q_ARG(int, i - 1));
            if (item == row) before = previous;
        }
        QVERIFY(before && before->inherits("QQuickMenuSeparator"));
        capture(h, QString("menu-%1-%2").arg(command).arg(qRound(h.viewer.textScale() * 100)));
        closeMenu(menu);
        QTRY_VERIFY_WITH_TIMEOUT(!menuOpen(menu), kWait);
    }
    void startPaste(Harness& h, const QString& path, const QString& destination, const char* mark) {
        QObject* flow = h.object("transferFlow");
        QVERIFY(QMetaObject::invokeMethod(flow, mark, Q_ARG(QVariant, QStringList{path})));
        QVERIFY(QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, destination)));
    }
    void closeIsRefusedWithTheQuestion(Harness& h) {
        h.window->close();
        QVERIFY(h.window->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(open(h, "closeWhileWorking") && shown(h, "closeKeepRunning")->hasActiveFocus(), kWait);
    }
private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = std::make_unique<QTemporaryDir>(); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { copy_safety::setFaultHookForTesting({}); qunsetenv("GLANCELOT_CONFIG_DIR"); config.reset(); }

    // ---- Services
    void destroyingTheServiceMidCopyLeavesNoPartialFile() {
        QTemporaryDir source, target;
        const QByteArray bytes = cstest::makeData(4 * 1024 * 1024, 7); // 64 chunks
        const QString a = touch(source, "a.jpg", bytes);
        std::atomic<int> chunks{0};
        Hook hook([&](FaultPoint point, const QString&, qint64) {
            if (point != FaultPoint::AfterChunk) return point == FaultPoint::BeforeRename; // the move copies, as to another drive
            ++chunks;
            std::this_thread::sleep_for(std::chrono::milliseconds(50)); // sleep-ok: a slow drive, so the copy is still running below
            return false;
        });
        auto service = std::make_unique<CopyMoveService>();
        service->enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_VERIFY_WITH_TIMEOUT(chunks > 0, kWait);
        QVERIFY(service->active());
        const int before = chunks;
        service.reset();
        QVERIFY2(chunks - before <= 2, qPrintable(QString::number(chunks - before))); // stopped at the next chunk, not at the end of the file
        QCOMPARE(cstest::entriesIn(target.path()), QStringList()); // at once: nothing is still writing
        QCOMPARE(contents(a), bytes);
    }
    void aStuckWorkerDoesNotHoldTheServiceForever() {
        QTemporaryDir source, target;
        const QString a = touch(source, "a.jpg", QByteArray(300000, 'x'));
        Gate gate;
        Hook hook([&](FaultPoint point, const QString&, qint64) { if (point == FaultPoint::AfterChunk) gate.hold(); return false; });
        auto service = std::make_unique<CopyMoveService>();
        service->enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_VERIFY_WITH_TIMEOUT(gate.entered.load(), kWait);
        QElapsedTimer waited;
        waited.start();
        service.reset();
        QVERIFY2(waited.elapsed() >= 4500 && waited.elapsed() < 9000, qPrintable(QString::number(waited.elapsed())));
        gate.open = true; // it wakes after its service has gone, and still cleans up
        QTRY_COMPARE_WITH_TIMEOUT(cstest::entriesIn(target.path()), QStringList(), kWait);
        QCOMPARE(contents(a).size(), 300000);
    }
    void aNameTakenAfterTheCheckIsNeverReplaced_data() {
        QTest::addColumn<bool>("folder");
        QTest::addColumn<bool>("unsupported");
        QTest::newRow("file") << false << false;
        QTest::newRow("folder") << true << false;
#ifdef Q_OS_LINUX
        QTest::newRow("file, no such rename here") << false << true;
        QTest::newRow("folder, no such rename here") << true << true;
#endif
    }
    void aNameTakenAfterTheCheckIsNeverReplaced() {
        QFETCH(bool, folder);
        QFETCH(bool, unsupported);
        QTemporaryDir dir;
        const QString from = dir.filePath("mine"), to = dir.filePath("other");
        const QString fromFile = folder ? from + "/in.txt" : from, toFile = folder ? to + "/in.txt" : to;
        if (folder) QVERIFY(QDir().mkdir(from));
        QVERIFY(cstest::writeBytes(fromFile, "mine"));
        Hook hook([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::BeforeRename && path == to && !QFileInfo::exists(to)) {
                if (folder) QDir().mkdir(to);
                cstest::writeBytes(toFile, "theirs");
            }
            return unsupported && point == FaultPoint::NoReplaceUnsupported;
        });
        MutationService service;
        const QVariantMap result = service.renamePath(from, "other");
        QCOMPARE(contents(fromFile), QByteArray("mine"));
        QCOMPARE(contents(toFile), QByteArray("theirs"));
        QVERIFY(!result["success"].toBool());
        QCOMPARE(result["error"].toString(), QString("An item with this name already exists."));
    }
    void aRefusedRenameIsNotTriedAnotherWay() { // only a change of case may go through a name in between
        QTemporaryDir dir;
        const QString from = touch(dir, "a.jpg", "mine");
        QStringList tried;
        Hook hook([&](FaultPoint point, const QString& path, qint64) {
            if (point != FaultPoint::BeforeRename) return false;
            tried << QFileInfo(path).fileName();
            return path == dir.filePath("b.jpg");
        });
        MutationService service;
        QVERIFY(!service.renamePath(from, "b.jpg")["success"].toBool());
        QCOMPARE(tried, QStringList{"b.jpg"});
        QCOMPARE(cstest::entriesIn(dir.path()), QStringList{"a.jpg"});
    }
#ifdef Q_OS_LINUX
    void aFileIsRenamedWhereTheFilesystemHasNoSuchRename() {
        QTemporaryDir dir;
        const QString from = touch(dir, "mine.jpg", "mine");
        Hook hook([](FaultPoint point, const QString&, qint64) { return point == FaultPoint::NoReplaceUnsupported; });
        MutationService service;
        QVERIFY(service.renamePath(from, "new.jpg")["success"].toBool());
        QCOMPARE(contents(dir.filePath("new.jpg")), QByteArray("mine"));
        QCOMPARE(cstest::entriesIn(dir.path()), QStringList{"new.jpg"});
    }
    void aNameThatDiffersOnlyInCaseCanBeAnotherFile() {
        QTemporaryDir dir;
        const QString from = touch(dir, "a.jpg", "mine"), other = touch(dir, "A.jpg", "theirs");
        QStringList tried;
        Hook hook([&](FaultPoint point, const QString& path, qint64) { if (point == FaultPoint::BeforeRename) tried << path; return false; });
        MutationService service;
        const QVariantMap result = service.renamePath(from, "A.jpg");
        QCOMPARE(result["error"].toString(), QString("An item with this name already exists."));
        QCOMPARE(tried, QStringList{other}); // refused at once: the file never left its name on the way
        QCOMPARE(contents(from), QByteArray("mine"));
        QCOMPARE(contents(other), QByteArray("theirs"));
    }
#endif
    void aCaseRenameThatFailsIsPutBackOrSaysWhereItIs_data() {
        QTest::addColumn<bool>("rollbackFails");
        QTest::newRow("put back") << false;
        QTest::newRow("not put back") << true;
    }
    void aCaseRenameThatFailsIsPutBackOrSaysWhereItIs() {
        QFETCH(bool, rollbackFails);
        QTemporaryDir dir;
        const QString from = touch(dir, "a.jpg", "mine");
        Hook hook([&](FaultPoint point, const QString& path, qint64) {
            return point == FaultPoint::BeforeRename && (path == dir.filePath("A.jpg") || (rollbackFails && path == from));
        });
        MutationService service;
        const QVariantMap result = service.renamePath(from, "A.jpg");
        QVERIFY(!result["success"].toBool());
        const QStringList left = cstest::entriesIn(dir.path());
        QCOMPARE(left.size(), 1);
        QCOMPARE(contents(dir.filePath(left.first())), QByteArray("mine"));
        const QString error = result["error"].toString();
        if (!rollbackFails) {
            QCOMPARE(left.first(), QString("a.jpg"));
            QVERIFY2(error.startsWith("It couldn't be renamed."), qPrintable(error));
        } else {
            QVERIFY2(left.first().startsWith(".tmp_rename_"), qPrintable(left.first()));
            QVERIFY2(error.contains(left.first()) && error.contains(QDir::toNativeSeparators(dir.path())), qPrintable(error));
        }
    }
#ifdef Q_OS_WIN
    void aFileOpenElsewhereIsSaidToBeOpen() {
        QTemporaryDir dir;
        const QString from = touch(dir, "a.jpg", "mine");
        const HANDLE held = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(from).utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(held != INVALID_HANDLE_VALUE);
        MutationService service;
        const QString error = service.renamePath(from, "b.jpg")["error"].toString();
        CloseHandle(held);
        QCOMPARE(error, QString("It's open in another app. Close it there and try again."));
        QCOMPARE(cstest::entriesIn(dir.path()), QStringList{"a.jpg"});
    }
#endif

    // ---- What a command acts on (F-113)
    void thePhotoInTheFocusedPreviewIsTheTarget() {
        Media media(4, QSize(64, 48));
        Harness h;
        QVERIFY(h.window);
        stepThePreview(h, media);
        if (QTest::currentTestFailed()) return;
        const QString third = QDir::cleanPath(media.path(2));
        h.viewer.trigger("delete-selection");
        QTRY_COMPARE_WITH_TIMEOUT(h.object("deleteFlow")->property("phase").toString(), QString("confirm"), kWait);
        QCOMPARE(deletePlan(h), QStringList{third});
        QVERIFY(QMetaObject::invokeMethod(h.object("deleteFlow"), "closeConfirm"));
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
        h.viewer.trigger("cut-selection");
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
            for (const char* subject : {"p1.png", "notes.txt", "album", "broken.png"}) add(view, subject, subject);
        for (const char* view : {"viewer", "filmstrip"})
            for (const char* subject : {"p1.png", "broken.png"}) add(view, subject, subject);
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
        const auto pick = [&] { if (!subject.isEmpty()) h.fileGrid.select(h.fileGrid.rowOf(media.dir.filePath(subject))); };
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
                    h.fileGrid.select(h.fileGrid.rowOf(media.path(0)));
                    QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileName(), QString("p1.png"), kWait);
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
            h.viewer.trigger("delete-current-file");
            QTRY_COMPARE_WITH_TIMEOUT(h.object("deleteFlow")->property("phase").toString(), QString("confirm"), kWait);
            QCOMPARE(QFileInfo(h.object("deleteFlow")->property("requestPaths").toStringList().value(0)).fileName(), expected);
        }
        if (expected.isEmpty()) {
            QVERIFY(!h.object("canvasContextMenu")->findChild<QQuickItem*>("menuItem-delete-current-file")->isEnabled());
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
        const QString path = media.dir.filePath(subject);
        h.fileGrid.select(h.fileGrid.rowOf(path));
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

    // ---- The destructive rows
    void destructiveRowsKeepTheirVerbAndDestination_data() {
        QTest::addColumn<int>("percent");
        QTest::addColumn<QString>("longName");
        const QString longName = QString("a").repeated(20) + "-" + QString("m").repeated(30) + "-end.png";
        for (const int percent : {100, 125, 150, 175, 200}) QTest::newRow(qPrintable(QString("%1%").arg(percent))) << percent << longName;
        QTest::newRow("name with markers") << 100 << "a%2 $& %1.png";
    }
    void destructiveRowsKeepTheirVerbAndDestination() {
        QTemporaryDir dir;
        QFETCH(int, percent);
        QFETCH(QString, longName);
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QVERIFY(image.save(dir.filePath(longName)));
        QVERIFY(QDir(dir.path()).mkdir("album") && image.save(dir.filePath("album/p.png")));
        Harness h;
        QVERIFY(h.window);
        h.viewer.setTextScale(percent / 100.0);
        for (const int width : {1180, 540}) {
            h.window->resize(width, 780);
            h.viewer.open(dir.filePath(longName));
            QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.fileName() == longName, kWait);
            QVERIFY(activate(h));
            focusCanvas(h);
            QVERIFY(QMetaObject::invokeMethod(h.window, "openCanvasMenu", Q_ARG(QVariant, 40), Q_ARG(QVariant, 40)));
            checkDestructiveRow(h, h.object("canvasContextMenu"), "delete-current-file", longName);
            if (QTest::currentTestFailed()) return;
            h.viewer.open(dir.filePath("album/p.png"));
            QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.fileName() == "p.png", kWait);
            h.viewer.setTreeVisible(true);
            h.viewer.setTreePinned(true);
            h.folders.browseComputer();
            h.folders.sync(h.viewer.snapshot());
            auto* tree = named(h.window, "folderTree");
            QTRY_VERIFY_WITH_TIMEOUT(tree && tree->isVisible() && h.folders.currentRow() > 0, kWait);
            QVERIFY(QMetaObject::invokeMethod(tree, "focusList"));
            named(h.window, "folderList")->setProperty("currentIndex", h.folders.currentRow());
            QTest::keyClick(h.window, Qt::Key_Menu);
            checkDestructiveRow(h, h.object("folderRowMenu"), "delete-selection", "album");
            if (QTest::currentTestFailed()) return;
        }
    }

    // ---- Closing the window (F-114)
    void closingDuringATransferAsksFirst_data() {
        QTest::addColumn<QByteArray>("mark");
        QTest::addColumn<QString>("says");
        QTest::newRow("copy") << QByteArray("markCopy") << "still being copied";
        QTest::newRow("move") << QByteArray("markCut") << "still being moved";
    }
    void closingDuringATransferAsksFirst() {
        QFETCH(QByteArray, mark);
        QFETCH(QString, says);
        QTemporaryDir source, target;
        const QByteArray bytes = cstest::makeData(300000, 3);
        const QString a = touch(source, "a.jpg", bytes);
        Gate gate;
        Hook hook([&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::AfterChunk) gate.hold();
            return point == FaultPoint::BeforeRename; // so that a move copies, as to another drive
        });
        Harness h;
        QVERIFY(h.window && activate(h));
        startPaste(h, a, target.path(), mark.constData());
        QTRY_VERIFY_WITH_TIMEOUT(gate.entered.load(), kWait);
        closeIsRefusedWithTheQuestion(h);
        h.window->close(); // a second close is no answer
        QVERIFY(h.window->isVisible() && open(h, "closeWhileWorking") && h.viewer.copyMoveService()->active());
        QVERIFY(shown(h, "closeWhileWorkingText")->property("text").toString().contains(says));
        capture(h, "close-" + QString(mark));
        click(h, "closeKeepRunning");
        QTRY_VERIFY_WITH_TIMEOUT(!open(h, "closeWhileWorking"), kWait);
        QVERIFY(h.viewer.copyMoveService()->active() && h.window->isVisible());
        closeIsRefusedWithTheQuestion(h);
        click(h, "closeStop");
        QTRY_COMPARE_WITH_TIMEOUT(h.object("transferFlow")->property("closePhase").toString(), QString("stopping"), kWait);
        h.window->close(); // pressing X again changes nothing while it is still stopping
        QVERIFY(h.window->isVisible());
        gate.open = true;
        QTRY_VERIFY_WITH_TIMEOUT(!h.window->isVisible(), kWait);
        QCOMPARE(cstest::entriesIn(target.path()), QStringList());
        QCOMPARE(contents(a), bytes);
    }
    void closingDuringARecycleBinBatchAsksFirst_data() {
        QTest::addColumn<bool>("fails");
        QTest::newRow("moved") << false;
        QTest::newRow("refused") << true;
    }
    void closingDuringARecycleBinBatchAsksFirst() {
        QTemporaryDir source;
        QFETCH(bool, fails);
        const QStringList files{touch(source, "a.jpg"), touch(source, "b.jpg"), touch(source, "c.jpg")};
        auto gate = std::make_shared<Held>();
        Harness h(std::make_unique<GatedTrash>(gate, fails ? DeleteOutcome::Denied : DeleteOutcome::Trashed));
        QVERIFY(h.window && activate(h));
        QObject* flow = h.object("deleteFlow");
        QVERIFY(QMetaObject::invokeMethod(flow, "request", Q_ARG(QVariant, files), Q_ARG(QVariant, QString("grid")), Q_ARG(QVariant, source.path())));
        QTRY_COMPARE_WITH_TIMEOUT(flow->property("phase").toString(), QString("confirm"), kWait);
        QVERIFY(QMetaObject::invokeMethod(flow, "confirmPlan"));
        QTRY_VERIFY_WITH_TIMEOUT(gate->entered.load(), kWait);
        closeIsRefusedWithTheQuestion(h);
        QVERIFY(shown(h, "closeWhileWorkingText")->property("text").toString().contains(trashName()));
        h.window->close();
        QVERIFY(h.window->isVisible() && open(h, "closeWhileWorking") && h.fileOperations.busy());
        click(h, "closeStop");
        QTRY_COMPARE_WITH_TIMEOUT(h.object("transferFlow")->property("closePhase").toString(), QString("stopping"), kWait);
        gate->open = true;
        if (fails) { // an item that couldn't be moved is shown before the window goes
            QTRY_VERIFY_WITH_TIMEOUT(open(h, "deleteResults") && !open(h, "closeWhileWorking"), kWait);
            QVERIFY(h.window->isVisible());
            h.window->close();
        }
        QTRY_VERIFY_WITH_TIMEOUT(!h.window->isVisible(), kWait);
        QCOMPARE(gate->asked.load(), 1); // the two that were waiting were left alone
    }
    void aMinimizedWindowComesBackAsItWasToAsk() {
        QTemporaryDir source, target;
        const QString a = touch(source, "a.jpg", QByteArray(300000, 'x'));
        Gate gate;
        Hook hook([&](FaultPoint point, const QString&, qint64) { if (point == FaultPoint::AfterChunk) gate.hold(); return false; });
        Harness h;
        QVERIFY(h.window && activate(h));
        h.window->showMaximized();
        QTRY_COMPARE_WITH_TIMEOUT(h.window->visibility(), QWindow::Maximized, kWait);
        startPaste(h, a, target.path(), "markCopy");
        QTRY_VERIFY_WITH_TIMEOUT(gate.entered.load(), kWait);
        h.window->showMinimized();
        QTRY_COMPARE_WITH_TIMEOUT(h.window->visibility(), QWindow::Minimized, kWait);
        h.window->close();
        QTRY_COMPARE_WITH_TIMEOUT(h.window->visibility(), QWindow::Maximized, kWait);
        QVERIFY(open(h, "closeWhileWorking"));
        gate.open = true;
        QTRY_VERIFY_WITH_TIMEOUT(!open(h, "closeWhileWorking"), kWait);
    }
    void aBatchThatEndsByItselfTakesTheQuestionWithIt() {
        QTemporaryDir source, target;
        const QString a = touch(source, "a.jpg");
        Gate gate;
        Hook hook([&](FaultPoint point, const QString&, qint64) { if (point == FaultPoint::AfterChunk) gate.hold(); return false; });
        Harness h;
        QVERIFY(h.window && activate(h));
        startPaste(h, a, target.path(), "markCopy");
        QTRY_VERIFY_WITH_TIMEOUT(gate.entered.load(), kWait);
        closeIsRefusedWithTheQuestion(h);
        gate.open = true;
        QTRY_VERIFY_WITH_TIMEOUT(!open(h, "closeWhileWorking"), kWait);
        QVERIFY(h.window->isVisible() && QFile::exists(target.filePath("a.jpg")));
        h.window->close();
        QVERIFY(!h.window->isVisible());
    }
    // Stop leaves a partial copy that can't be removed: that is shown, so the window stays for it.
    void whatStoppingCouldNotCleanUpIsShownFirst() {
        QTemporaryDir source, target;
        const QString a = touch(source, "a.jpg", QByteArray(300000, 'x')), copy = target.filePath("a.jpg");
        Gate gate;
        Hook hook([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::AfterChunk) gate.hold();
            return point == FaultPoint::ReadState && path == copy && gate.entered;
        });
        Harness h;
        QVERIFY(h.window && activate(h));
        startPaste(h, a, target.path(), "markCopy");
        QTRY_VERIFY_WITH_TIMEOUT(gate.entered.load(), kWait);
        closeIsRefusedWithTheQuestion(h);
        click(h, "closeStop");
        gate.open = true;
        QTRY_VERIFY_WITH_TIMEOUT(open(h, "transferResults") && !open(h, "closeWhileWorking"), kWait);
        QVERIFY(h.window->isVisible() && QFile::exists(copy));
        h.window->close(); // seen: now it closes
        QVERIFY(!h.window->isVisible());
    }
    void aDriveThatDoesNotAnswerCanBeLeft() {
        QTemporaryDir source, target;
        const QString a = touch(source, "a.jpg", QByteArray(300000, 'x'));
        Gate gate;
        Hook hook([&](FaultPoint point, const QString&, qint64) { if (point == FaultPoint::AfterChunk) gate.hold(); return false; });
        Harness h;
        QVERIFY(h.window && activate(h));
        startPaste(h, a, target.path(), "markCopy");
        QTRY_VERIFY_WITH_TIMEOUT(gate.entered.load(), kWait);
        closeIsRefusedWithTheQuestion(h);
        click(h, "closeStop");
        QTRY_VERIFY_WITH_TIMEOUT(h.object("transferFlow")->property("stopIsSlow").toBool(), 15000);
        QVERIFY(shown(h, "closeWhileWorkingText")->property("text").toString().contains("isn't answering"));
        capture(h, "close-slow");
        click(h, "closeStop");
        QTRY_VERIFY_WITH_TIMEOUT(!h.window->isVisible(), kWait);
        gate.open = true; // or the harness would wait for it
    }

    // ---- The rename dialog
    void theRenameDialogKnowsAFolderFromAFile_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("folder");
        QTest::addColumn<QString>("selected");
        QTest::newRow("folder with a dot") << "2024.06 trip" << true << "2024.06 trip";
        QTest::newRow("file without one") << "README" << false << "README";
        QTest::newRow("file") << "a.jpg" << false << "a";
    }
    void theRenameDialogKnowsAFolderFromAFile() {
        QFETCH(QString, name);
        QFETCH(bool, folder);
        QFETCH(QString, selected);
        QTemporaryDir dir;
        if (folder) QVERIFY(QDir(dir.path()).mkdir(name)); else QVERIFY(!touch(dir, name).isEmpty());
        Harness h;
        QVERIFY(h.window && activate(h));
        QObject* flow = h.object("renameFlow");
        QVERIFY(QMetaObject::invokeMethod(flow, "openRename", Q_ARG(QVariant, dir.filePath(name))));
        QCOMPARE(flow->property("renameIsFolder").toBool(), folder);
        QTRY_VERIFY_WITH_TIMEOUT(h.window->activeFocusItem() && h.window->activeFocusItem()->property("selectedText").toString() == selected, kWait);
    }
    void aRenameThatStoppedHalfwayStaysOnScreen() {
        QTemporaryDir dir;
        const QString from = touch(dir, "a.jpg", "mine");
        Hook hook([&](FaultPoint point, const QString& path, qint64) { return point == FaultPoint::BeforeRename && (path == dir.filePath("A.jpg") || path == from); });
        Harness h;
        QVERIFY(h.window && activate(h));
        QObject* flow = h.object("renameFlow");
        QVERIFY(QMetaObject::invokeMethod(flow, "openRename", Q_ARG(QVariant, from)));
        QTRY_VERIFY_WITH_TIMEOUT(h.window->activeFocusItem() && h.window->activeFocusItem()->property("selectedText").toString() == "a", kWait);
        QTest::keyClick(h.window, 'A', Qt::ShiftModifier);
        QTest::keyClick(h.window, Qt::Key_Return);
        const QString left = cstest::entriesIn(dir.path()).value(0);
        QVERIFY(left.startsWith(".tmp_rename_"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "renameError") && shown(h, "renameError")->property("text").toString().contains(left), kWait);
        QTest::keyClick(h.window, 'b'); // typing no longer clears it, because the message is all that says where the file is
        QVERIFY(shown(h, "renameError") && shown(h, "renameError")->property("text").toString().contains(left));
        QVERIFY(!flow->property("renameAllowed").toBool());
    }
};

QTEST_MAIN(B1FollowupUiTests)
#include "b1_followup_ui_tests.moc"
