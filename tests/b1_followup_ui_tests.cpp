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
struct GatedTrash final : TrashBackend { // reports success and moves nothing
    std::shared_ptr<Gate> gate;
    explicit GatedTrash(std::shared_ptr<Gate> held) : gate(std::move(held)) {}
    DeleteResult moveToTrash(const MutationTarget& target) override { gate->hold(); return {target.path, DeleteOutcome::Trashed, {}}; }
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
        QVERIFY2(drawn.startsWith("Move “" + name.left(3)) && drawn.endsWith("” to the " + trashName()) && !label->property("truncated").toBool(), qPrintable(drawn));
        QVERIFY(name.size() > 20 || drawn.contains(name));
        QQuickItem* before = nullptr;
        for (int i = 1; i < menu->property("count").toInt(); ++i) {
            QQuickItem *item = nullptr, *previous = nullptr;
            QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, i));
            QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, previous), Q_ARG(int, i - 1));
            if (item == row) before = previous;
        }
        QVERIFY(before && before->inherits("QQuickMenuSeparator"));
        capture(h, QString("menu-") + command);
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
        const QByteArray bytes = cstest::makeData(4 * 1024 * 1024, 7);
        const QString a = touch(source, "a.jpg", bytes);
        std::atomic<bool> started{false};
        Hook hook([&](FaultPoint point, const QString&, qint64) {
            if (point != FaultPoint::AfterChunk) return point == FaultPoint::BeforeRename; // the move copies, as to another drive
            started = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(50)); // sleep-ok: a slow drive, so the copy is still running below
            return false;
        });
        auto service = std::make_unique<CopyMoveService>();
        service->enqueueTransfer({a}, target.path(), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_VERIFY_WITH_TIMEOUT(started.load(), kWait);
        QVERIFY(service->active());
        service.reset();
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

    // ---- The destructive rows
    void destructiveRowsKeepTheirVerbAndDestination() {
        QTemporaryDir dir;
        const QString longName = QString("a").repeated(20) + "-" + QString("m").repeated(30) + "-end.png";
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QVERIFY(image.save(dir.filePath(longName)));
        QVERIFY(QDir(dir.path()).mkdir("album") && image.save(dir.filePath("album/p.png")));
        Harness h;
        QVERIFY(h.window);
        for (const int width : {1180, 560}) {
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
    void closingDuringARecycleBinBatchAsksFirst() {
        QTemporaryDir source;
        const QString a = touch(source, "a.jpg"), b = touch(source, "b.jpg");
        auto gate = std::make_shared<Gate>();
        Harness h(std::make_unique<GatedTrash>(gate));
        QVERIFY(h.window && activate(h));
        QObject* flow = h.object("deleteFlow");
        QVERIFY(QMetaObject::invokeMethod(flow, "request", Q_ARG(QVariant, (QStringList{a, b})), Q_ARG(QVariant, QString("grid")), Q_ARG(QVariant, source.path())));
        QTRY_COMPARE_WITH_TIMEOUT(flow->property("phase").toString(), QString("confirm"), kWait);
        QVERIFY(QMetaObject::invokeMethod(flow, "confirmPlan"));
        QTRY_VERIFY_WITH_TIMEOUT(gate->entered.load(), kWait);
        closeIsRefusedWithTheQuestion(h);
        QVERIFY(shown(h, "closeWhileWorkingText")->property("text").toString().contains(trashName()));
        click(h, "closeStop");
        gate->open = true;
        QTRY_VERIFY_WITH_TIMEOUT(!h.window->isVisible(), kWait);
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
