// B2-SLIM-B3: what the rename, new-folder, copy, move and trash dialogs of the shipped Main.qml do when the operation journal can't
// record a change, and how a rename or a new folder that runs on a worker ends. The journal and the trash are fakes, and every file
// and setting belongs to the test. One window for all cases, except the last ones, which close it.
#include "ui_test_support.hpp"
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "mutation_journal.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/mutation_service.hpp"
#include <QAccessible>
#include <QElapsedTimer>
#include <QPointer>
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>

using namespace glancelot;
using copy_safety::FaultPoint;
using cstest::entriesIn;
using cstest::writeBytes;
namespace {
constexpr int kWait = 10000;
const QSize kLarge(1280, 800), kSmall(540, 360);

struct FakeRecord final : mutation_journal::Record {
    std::shared_ptr<std::atomic_bool> stops;
    explicit FakeRecord(std::shared_ptr<std::atomic_bool> flag) : stops(std::move(flag)) {}
    journal::Status answer() const { return {*stops ? journal::Code::Unwritable : journal::Code::Ok, {}}; }
    journal::Status intents(const std::vector<journal::ItemIntent>&) override { return answer(); }
    journal::Status outcomes(const std::vector<journal::ItemOutcome>&) override { return answer(); }
    journal::Status finish(journal::State) override { return answer(); }
};
struct FakeJournal final : mutation_journal::Journal {
    // A worker waits here until the test lets it go.
    struct Gate {
        std::atomic_bool closed{false};
        std::atomic_int inside{0};
        QSemaphore go;
        void pass() { if (!closed) return; ++inside; go.tryAcquire(1, 60000); --inside; }
        void open() { closed = false; go.release(100); }
        void close() { go.tryAcquire(go.available()); closed = true; } // again, while nobody is inside
    };
    Gate probing, beginning;
    std::atomic_int recorded{0}, asked{0};
    std::shared_ptr<std::atomic_bool> stopsPartway = std::make_shared<std::atomic_bool>(false);
    void refuse(const QString& reason, bool seenAhead) { const std::lock_guard lock(mutex_); why_ = reason; ahead_ = seenAhead; }

    journal::Status probe() override {
        probing.pass();
        const std::lock_guard lock(mutex_);
        return {ahead_ && !why_.isEmpty() ? journal::Code::Unwritable : journal::Code::Ok, {}};
    }
    std::unique_ptr<mutation_journal::Record> begin(const journal::OperationHeader&, journal::Status* status) override {
        ++asked;
        beginning.pass();
        const std::lock_guard lock(mutex_);
        if (status) *status = {why_.isEmpty() ? journal::Code::Ok : journal::Code::Unwritable, {}};
        if (!why_.isEmpty()) return nullptr;
        ++recorded;
        return std::make_unique<FakeRecord>(stopsPartway);
    }
    QString reason(const journal::Status&) const override { const std::lock_guard lock(mutex_); return why_; }
    copy_safety::Unnamed unnamedNow() const override { return {}; }

private:
    mutable std::mutex mutex_;
    QString why_;
    bool ahead_{};
};
struct FakeTrash final : TrashBackend { // moves nothing
    std::shared_ptr<std::atomic_int> calls;
    explicit FakeTrash(std::shared_ptr<std::atomic_int> counter) : calls(std::move(counter)) {}
    DeleteResult moveToTrash(const MutationTarget& target) override { ++*calls; return {target.path, DeleteOutcome::Trashed, {}}; }
};
struct Hook {
    explicit Hook(copy_safety::FaultHook hook) { copy_safety::setFaultHookForTesting(std::move(hook)); }
    ~Hook() { copy_safety::setFaultHookForTesting({}); }
};
QRectF sceneRect(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
QStringList announced;
// What a screen reader is told while this exists.
struct Announcements {
    QAccessible::UpdateHandler before;
    Announcements() {
        announced.clear();
        QAccessible::setActive(true);
        before = QAccessible::installUpdateHandler([](QAccessibleEvent* event) {
            if (event->type() == QAccessible::Announcement) announced << static_cast<QAccessibleAnnouncementEvent*>(event)->message();
        });
    }
    ~Announcements() { QAccessible::installUpdateHandler(before); QAccessible::setActive(false); }
};
QByteArray bytesOf(const QString& path) { QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>"); }
} // namespace

class OperationJournalUiTests : public QObject {
    Q_OBJECT
    QTemporaryDir config, files;
    std::shared_ptr<std::atomic_int> trashed = std::make_shared<std::atomic_int>(0);
    std::unique_ptr<Harness> h;
    std::shared_ptr<FakeJournal> fake;
    QString work;                                   // a new folder for each case
    int cases = 0;

    QObject* object(const char* name) const { return h->object(name); }
    QObject* renames() const { return object("renameFlow"); }
    QObject* transfers() const { return object("transferFlow"); }
    QObject* deletes() const { return object("deleteFlow"); }
    CopyMoveService& service() const { return *h->viewer.copyMoveService(); }
    QQuickItem* item(const char* name) const { return h->window->findChild<QQuickItem*>(name); }
    bool isOpen(const char* dialog) const { return object(dialog)->property("visible").toBool(); }
    bool focused(const char* name) const { return item(name) && item(name)->hasActiveFocus(); }
    bool shown(const char* name) const { return item(name) && item(name)->isVisible(); }
    QString text(const char* name) const { return item(name)->property("text").toString(); }
    QString notice() const { return text("deleteNotice"); }
    QString file(const QString& name) const { return work + '/' + name; }
    QString make(const QString& name, const QByteArray& bytes = "mine") const { return writeBytes(file(name), bytes) ? file(name) : QString(); }
    static QString textIn(QQuickItem* root) {
        QStringList all;
        for (auto* child : within(root)) if (child->inherits("QQuickText") && child->isVisible()) all << child->property("text").toString();
        return all.join(" | ");
    }
    static QList<QQuickItem*> within(QQuickItem* root) {
        QList<QQuickItem*> all, pending{root};
        while (!pending.isEmpty()) { auto* next = pending.takeFirst(); if (!next) continue; all << next; pending << next->childItems(); }
        return all;
    }
    void invoke(QObject* target, const char* method, const QVariant& a = {}, const QVariant& b = {}, const QVariant& c = {}) {
        QVERIFY(target);
        const bool ok = !a.isValid() ? QMetaObject::invokeMethod(target, method)
                      : !b.isValid() ? QMetaObject::invokeMethod(target, method, Q_ARG(QVariant, a))
                      : !c.isValid() ? QMetaObject::invokeMethod(target, method, Q_ARG(QVariant, a), Q_ARG(QVariant, b))
                                     : QMetaObject::invokeMethod(target, method, Q_ARG(QVariant, a), Q_ARG(QVariant, b), Q_ARG(QVariant, c));
        QVERIFY2(ok, method);
    }
    void press(const char* name) {
        QVERIFY(shown(name) && item(name)->isEnabled());
        item(name)->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(h->window, Qt::Key_Space);
    }
    void type(const QString& name) { for (const QChar c : name) QTest::keyClick(h->window, c.toLatin1()); }
    void enter() { QTest::keyClick(h->window, Qt::Key_Return); }
    void escape() { QTest::keyClick(h->window, Qt::Key_Escape); }
    void openRename(const QString& path) {
        invoke(renames(), "openRename", path);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("renameDialog") && focused("renameField"), kWait);
        QCoreApplication::processEvents();
        QTRY_VERIFY_WITH_TIMEOUT(item("renameField")->property("selectedText").toString().size() > 0, kWait);
    }
    void openNewFolder() {
        invoke(renames(), "openNewFolder", work);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("newFolderDialog") && focused("newFolderField"), kWait);
        QCoreApplication::processEvents();
        QTRY_VERIFY_WITH_TIMEOUT(item("newFolderField")->property("selectedText").toString().size() > 0, kWait);
    }
    void paste(const QString& path, bool move) {
        invoke(transfers(), move ? "markCut" : "markCopy", QStringList{path});
        invoke(transfers(), "paste", work + "/to");
    }
    void askToTrash(const QStringList& paths) {
        invoke(deletes(), "request", paths, QString("command"), QString());
        QTRY_COMPARE_WITH_TIMEOUT(deletes()->property("phase").toString(), QString("confirm"), kWait);
    }
    void trashEnds(const QList<std::pair<QString, QString>>& items) { // a batch with these results; nothing on the disk is touched
        QVariantList results;
        for (const auto& [name, outcome] : items) results << QVariantMap{{"path", file(name)}, {"outcome", outcome}, {"message", outcome == "failed" ? "It is in use." : ""}};
        constexpr quint64 id = 1'000'000;
        QVERIFY(deletes()->setProperty("executionId", double(id)));
        emit h->fileOperations.finished(id, results);
    }
    bool idle() const {
        return renames()->property("renameRunning").toDouble() == 0 && renames()->property("folderRunning").toDouble() == 0
            && !service().active() && !h->fileOperations.busy() && fake->probing.inside == 0;
    }
    void closeAll() {
        const auto open = [this] {
            QList<QPointer<QObject>> all;
            for (auto* dialog : h->window->findChildren<QObject*>()) if (dialog->inherits("QQuickDialog") && dialog->property("visible").toBool()) all << dialog;
            return all;
        };
        for (int round = 0; round < 3; ++round) {
            for (const auto& dialog : open()) if (dialog) QMetaObject::invokeMethod(dialog, "close");
            QCoreApplication::processEvents();
        }
        QTRY_VERIFY_WITH_TIMEOUT(open().isEmpty(), kWait);
    }
    static void reasons() {
        QTest::addColumn<QString>("reason");
        QTest::addColumn<QString>("says");
        QTest::newRow("full drive") << "disk-full" << "The drive with Glancelot's settings is full. Free up some space on it.";
        QTest::newRow("full journal") << "journal-full" << "Its list of interrupted changes is full. The command “Show files kept after an interruption” shows what you can clear.";
        QTest::newRow("too much at once") << "too-large" << "There are too many items for one step. Fewer items at a time can be recorded.";
        QTest::newRow("folder") << "folder" << "The folder with Glancelot's settings can't be written to. Check that its drive is connected and that you may write to it.";
    }
    static void aheadOrNot() {
        QTest::addColumn<bool>("ahead");
        QTest::newRow("known before the question") << true;
        QTest::newRow("only when it starts") << false;
    }

private slots:
    void initTestCase() {
        QVERIFY(config.isValid() && files.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() {
        if (!h || !h->window->isVisible()) {            // the first case, or the one before closed the window
            h.reset();
            h = std::make_unique<Harness>(std::make_unique<FakeTrash>(trashed));
            QVERIFY(h->window);
            h->window->show();
            h->window->resize(kLarge);
            QVERIFY(activate(*h));
            transfers()->setProperty("progressDelay", 3600000); // "no dialog" can't depend on how busy the machine is
        }
        work = files.filePath(QString("case%1").arg(++cases));
        QVERIFY(QDir().mkpath(work + "/to"));
        *trashed = 0;
        fake = std::make_shared<FakeJournal>();
        mutation_journal::install(fake);
        transfers()->setProperty("agreedMoveReason", QString()); // as in a new session
        transfers()->setProperty("toldCopyReason", QString());
        renames()->setProperty("agreedFolderReason", QString());
        deletes()->setProperty("noticeText", QString());
        deletes()->setProperty("keptNotices", QVariantList());
    }
    void cleanup() {
        fake->probing.open();
        fake->beginning.open();
        if (!h) { mutation_journal::install(nullptr); return; }
        QTRY_VERIFY_WITH_TIMEOUT(idle(), 30000);
        closeAll();
        QCoreApplication::processEvents();              // a report that waited for the dialogs opens now
        closeAll();
        service().clearClipboard();
        mutation_journal::install(nullptr);
        h->viewer.setProperty("textScale", 1.0);
        h->window->resize(kLarge);
    }
    void cleanupTestCase() { h.reset(); }

    // ---- renaming ----
    void renameSaysWhyItCannotBeRecorded_data() { reasons(); }
    void renameSaysWhyItCannotBeRecorded() {
        QFETCH(QString, reason); QFETCH(QString, says);
        fake->refuse(reason, true);
        const Announcements listening;
        const QString from = make("a.jpg");
        openRename(from);
        type("b");                                      // there is nothing to record before the name is another one
        QTRY_VERIFY_WITH_TIMEOUT(shown("renameUnrecorded"), kWait);
        const QString all = mutation_journal::unrecordedNotice() + ' ' + says;
        QCOMPARE(textIn(item("renameUnrecorded")), all);
        QVERIFY(object("renameDialog")->property("message").toString().endsWith(all)); // for a screen reader
        QVERIFY(!all.contains("undo", Qt::CaseInsensitive) && !all.contains("history", Qt::CaseInsensitive));
        QTRY_VERIFY_WITH_TIMEOUT(announced.contains(all), kWait); // it came up in an open dialog, and nobody has to look for it
        QVERIFY(focused("renameField"));
        QCOMPARE(text("renameConfirm"), QString("Rename anyway"));
        enter();                                        // Enter in the name never agrees to it, however long it has been there
        QTRY_VERIFY_WITH_TIMEOUT(focused("renameCancel"), kWait);
        QCOMPARE(textIn(item("renameUnrecorded")), "Not renamed yet. " + all);
        QTRY_VERIFY_WITH_TIMEOUT(announced.contains("Not renamed yet. " + all), kWait);
        QCOMPARE(entriesIn(work), (QStringList{"a.jpg", "to"}));
        QCOMPARE(fake->asked.load(), 0);
        announced.clear();
        item("renameField")->forceActiveFocus(Qt::TabFocusReason);
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(focused("renameCancel"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(announced.contains("Not renamed yet. " + all), kWait);
        press("renameConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        QCOMPARE(entriesIn(work), (QStringList{"b.jpg", "to"}));
        QCOMPARE(fake->recorded.load(), 0);
        QCOMPARE(notice(), QString());
    }
    void aPressThatBringsUpTheNoticeDoesNotRename_data() {
        QTest::addColumn<bool>("enterAgain");
        QTest::newRow("Rename again") << false;
        QTest::newRow("Enter twice") << true;
    }
    void aPressThatBringsUpTheNoticeDoesNotRename() {
        QFETCH(bool, enterAgain);
        fake->refuse("disk-full", false);
        const Announcements listening;
        openRename(make("a.jpg"));
        QVERIFY(!shown("renameUnrecorded"));
        type("b");
        enter();
        if (enterAgain) enter();                        // still the same double press: it is already running
        QTRY_VERIFY_WITH_TIMEOUT(shown("renameUnrecorded") && focused("renameCancel"), kWait);
        QCOMPARE(entriesIn(work), (QStringList{"a.jpg", "to"}));
        QCOMPARE(fake->asked.load(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(announced.contains("Not renamed yet. " + mutation_journal::unrecordedText("disk-full")), kWait);
        if (enterAgain) {
            enter();                                    // it answers Cancel, which has the focus
            QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
            QCOMPARE(entriesIn(work), (QStringList{"a.jpg", "to"}));
            return;
        }
        press("renameConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        QCOMPARE(entriesIn(work), (QStringList{"b.jpg", "to"}));
        QCOMPARE(fake->recorded.load(), 0);
    }
    void aRenameIsRecordedWithoutAWord() {
        openRename(make("a.jpg"));
        type("b");
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        QCOMPARE(entriesIn(work), (QStringList{"b.jpg", "to"}));
        QCOMPARE(fake->recorded.load(), 1);
        QCOMPARE(notice(), QString());
    }
    void aRenameGoesOnAfterEscape_data() {
        QTest::addColumn<QString>("ends");
        for (const char* ends : {"done", "taken", "unrecorded"}) QTest::newRow(ends) << QString(ends);
    }
    void aRenameGoesOnAfterEscape() {
        QFETCH(QString, ends);
        const Announcements listening;
        fake->beginning.closed = true;
        openRename(make("a.jpg"));
        type("b");
        enter();
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(shown("renameProgress"), kWait);   // it takes long, so the dialog says what closing does
        QTRY_VERIFY_WITH_TIMEOUT(!announced.filter("Still renaming.").isEmpty(), kWait);
        QCOMPARE(text("renameCancel"), QString("Close"));
        QVERIFY(!item("renameConfirm")->isEnabled());
        escape();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        if (ends == "taken") QVERIFY(!make("b.jpg", "somebody else's").isEmpty());
        if (ends == "unrecorded") fake->refuse("journal-full", false);
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(idle(), kWait);
        QVERIFY(!isOpen("renameDialog"));
        if (ends == "done") {
            QCOMPARE(entriesIn(work), (QStringList{"b.jpg", "to"}));
            QCOMPARE(notice(), QString());
            return;
        }
        QTRY_VERIFY_WITH_TIMEOUT(notice().contains("a.jpg") && notice().contains("wasn't renamed"), kWait);
        QVERIFY(notice().contains(ends == "taken" ? QString("already exists") : mutation_journal::unrecordedText("journal-full")));
        QCOMPARE(deletes()->property("shownKind").toString(), QString("alert"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("deleteNoticeClose"), kWait); // the only word about it, so it stays until it is closed
        QCOMPARE(bytesOf(file("a.jpg")), QByteArray("mine"));
        if (ends == "taken") QCOMPARE(bytesOf(file("b.jpg")), QByteArray("somebody else's"));
    }
    void escapeWhileItWaitsRenamesNothing() {
        openRename(make("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(renames()->property("renamePlanCurrent").toBool(), kWait);
        fake->probing.closed = true;
        type("b");
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(fake->probing.inside.load() > 0, kWait);
        QVERIFY(renames()->property("renameWaiting").toBool());
        escape();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        QVERIFY(!renames()->property("renameWaiting").toBool());
        fake->probing.open();
        QTRY_VERIFY_WITH_TIMEOUT(idle(), kWait);
        openRename(file("a.jpg"));                      // its first preview must not carry out what was asked before
        QTRY_VERIFY_WITH_TIMEOUT(renames()->property("renamePlanCurrent").toBool(), kWait);
        QVERIFY(isOpen("renameDialog") && !renames()->property("renameBusy").toBool() && !shown("renameError"));
        QCOMPARE(fake->asked.load(), 0);
        QCOMPARE(entriesIn(work), (QStringList{"a.jpg", "to"}));
    }
    void aLateFailureLeavesTheNextDialogAlone() {
        const Announcements listening;
        fake->beginning.closed = true;
        openRename(make("a.jpg"));
        type("b");
        enter();
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        escape();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        QVERIFY(!make("b.jpg", "somebody else's").isEmpty());
        openRename(make("c.jpg", "the next"));
        type("d");
        enter();                                        // waits for the first one
        QTRY_VERIFY_WITH_TIMEOUT(renames()->property("renamePlanCurrent").toBool() && renames()->property("renameWaiting").toBool(), kWait);
        QVERIFY(QFile::exists(file("c.jpg")));
        QCOMPARE(fake->asked.load(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(shown("renameProgress"), kWait);
        QVERIFY(textIn(item("renameProgress")).contains("Waiting to rename"));
        QTRY_VERIFY_WITH_TIMEOUT(!announced.filter("Waiting to rename").isEmpty(), kWait);
        announced.clear();
        QSignalSpy busy(renames(), SIGNAL(renameBusyChanged()));
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        QCOMPARE(busy.size(), 1);                       // from waiting to renaming without a gap
        QCOMPARE(announced.filter("Still renaming.").size(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(notice().contains("a.jpg"), kWait); // said once no dialog covers it
        QVERIFY(!notice().contains("c.jpg"));
        QCOMPARE(entriesIn(work), (QStringList{"a.jpg", "b.jpg", "d.jpg", "to"}));
        QCOMPARE(bytesOf(file("d.jpg")), QByteArray("the next"));
    }
    void theSameNameCanBeTriedAgain() {
        const Announcements listening;
        fake->beginning.closed = true;
        QVERIFY(!make("a.xmp").isEmpty());
        openRename(make("a.jpg"));
        type("b");
        enter();
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        QVERIFY(!make("b.jpg", "somebody else's").isEmpty());
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(shown("renameError") && text("renameError").contains("already exists"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(announced.contains(text("renameError")), kWait);
        QVERIFY(isOpen("renameDialog") && item("renameConfirm")->isEnabled() && !item("renameField")->property("readOnly").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(focused("renameField"), kWait);
        int lists = 0;                                  // of what keeps its name: it doesn't look as if another one were on its way
        for (auto* each : within(object("renameDialog")->property("contentItem").value<QQuickItem*>()))
            if (each->objectName() == "assetCompanionList" && each->isVisible()) { ++lists; QCOMPARE(each->parentItem()->opacity(), 1.0); }
        QCOMPARE(lists, 1);
        QVERIFY(QFile::remove(file("b.jpg")));
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        QCOMPARE(entriesIn(work), (QStringList{"a.xmp", "b.jpg", "to"}));
        QCOMPARE(bytesOf(file("b.jpg")), QByteArray("mine"));
    }
    // Only the text says where the file is, so after Escape it comes back and stays, once no other dialog is open.
    void aRenameThatStoppedHalfwayComesBack_data() {
        QTest::addColumn<bool>("another"); QTest::addColumn<bool>("folder");
        QTest::newRow("at once") << false << false;
        QTest::newRow("behind another dialog") << true << false;
        QTest::newRow("a folder") << false << true;
    }
    void aRenameThatStoppedHalfwayComesBack() {
        QFETCH(bool, another); QFETCH(bool, folder);
        const Hook hook([](FaultPoint point, const QString& path, qint64) { return point == FaultPoint::BeforeRename && !path.contains("/.tmp_rename_"); });
        fake->beginning.closed = true;
        if (folder) QVERIFY(QDir().mkpath(file("photo")));
        openRename(folder ? file("photo") : make("photo.jpg"));
        type("Photo");
        enter();
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        escape();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        if (another) openNewFolder();
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(idle(), kWait);
        if (another) {
            QCoreApplication::processEvents();
            QVERIFY(isOpen("newFolderDialog") && !isOpen("renameDialog"));
            escape();
        }
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("renameDialog") && shown("renameError"), kWait);
        const QString left = entriesIn(work).value(0);
        QVERIFY(left.startsWith(".tmp_rename_"));
        QVERIFY(text("renameError").contains(left));
        QVERIFY(object("renameDialog")->property("message").toString().contains(left));
        QVERIFY(!renames()->property("renameAllowed").toBool() && item("renameField")->property("readOnly").toBool());
        QCOMPARE(text("renameCancel"), QString("Close"));
        QCOMPARE(object("renameDialog")->property("title").toString(), QString(folder ? "Rename Folder" : "Rename File"));
        if (folder) QVERIFY(QFileInfo(file(left)).isDir());
        else QCOMPARE(bytesOf(file(left)), QByteArray("mine"));
        escape();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        QCoreApplication::processEvents();
        QVERIFY(!isOpen("renameDialog"));
    }

    // ---- a new folder ----
    // As for a move: the person agrees once per reason and session, by the button only. After that a small notice says it.
    void aNewFolderAsksOnceForAReason() {
        const QString said = mutation_journal::unrecordedText("folder"), held = "Not created yet. " + said;
        const Announcements listening;
        fake->refuse("folder", false);
        openNewFolder();
        type("Trip");
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(shown("newFolderUnrecorded") && focused("newFolderCancel"), kWait);
        QCOMPARE(textIn(item("newFolderUnrecorded")), held);
        QTRY_VERIFY_WITH_TIMEOUT(announced.contains(held), kWait);
        QVERIFY(!shown("newFolderError") && item("newFolderConfirm")->isEnabled());
        QCOMPARE(text("newFolderConfirm"), QString("Create anyway"));
        item("newFolderField")->forceActiveFocus(Qt::TabFocusReason);
        enter();                                        // Enter in the name never agrees
        QTRY_VERIFY_WITH_TIMEOUT(focused("newFolderCancel"), kWait);
        QCOMPARE(fake->asked.load(), 1);
        QCOMPARE(entriesIn(work), QStringList{"to"});
        press("newFolderCancel");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("newFolderDialog"), kWait);
        openNewFolder();                                // nobody agreed, so the same name is asked about again
        QVERIFY(!shown("newFolderUnrecorded"));
        type("Trip");
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(shown("newFolderUnrecorded") && focused("newFolderCancel"), kWait);
        QCOMPARE(entriesIn(work), QStringList{"to"});
        press("newFolderConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("newFolderDialog"), kWait);
        QCOMPARE(entriesIn(work), (QStringList{"Trip", "to"}));
        QCoreApplication::processEvents();
        QCOMPARE(notice(), QString());                  // it was in the dialog
        openNewFolder();
        type("Other");
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("newFolderDialog"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(notice(), said, kWait);
        QCOMPARE(deletes()->property("shownKind").toString(), QString("warning"));
        QVERIFY(!shown("deleteNoticeClose"));
        QCOMPARE(entriesIn(work), (QStringList{"Other", "Trip", "to"}));
        QCOMPARE(fake->recorded.load(), 0);
        fake->refuse("disk-full", false);               // another reason asks again
        openNewFolder();
        type("Third");
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(shown("newFolderUnrecorded") && focused("newFolderCancel"), kWait);
        QVERIFY(textIn(item("newFolderUnrecorded")).endsWith(mutation_journal::unrecordedText("disk-full")));
        QVERIFY(!QFile::exists(file("Third")));
    }
    void aNewReasonIsShownFirst() {
        fake->refuse("folder", false);
        openNewFolder();
        type("Trip");
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(shown("newFolderUnrecorded") && focused("newFolderCancel"), kWait);
        fake->refuse("disk-full", false);
        item("newFolderField")->forceActiveFocus(Qt::TabFocusReason);
        type("2");
        press("newFolderConfirm");                      // agrees to the other reason
        QTRY_COMPARE_WITH_TIMEOUT(textIn(item("newFolderUnrecorded")), "Not created yet. " + mutation_journal::unrecordedText("disk-full"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(focused("newFolderCancel"), kWait);
        QCOMPARE(entriesIn(work), QStringList{"to"});
    }
    void aNewFolderGoesOnAfterEscape_data() {
        QTest::addColumn<QString>("ends");
        for (const char* ends : {"done", "failed", "unrecorded", "unrecorded, agreed to before"}) QTest::newRow(ends) << QString(ends);
    }
    void aNewFolderGoesOnAfterEscape() {
        QFETCH(QString, ends);
        const bool agreed = ends.contains("agreed");
        if (agreed) renames()->setProperty("agreedFolderReason", "folder");
        fake->beginning.closed = true;
        openNewFolder();
        type("Trip");
        enter();
        enter();                                        // a double Enter makes one folder
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(shown("newFolderProgress"), kWait);
        escape();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("newFolderDialog"), kWait);
        if (ends == "failed") QVERIFY(!make("Trip").isEmpty());
        if (ends.startsWith("unrecorded")) fake->refuse("folder", false);
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(idle(), kWait);
        QCOMPARE(fake->asked.load(), agreed ? 2 : 1);
        QCOMPARE(QFileInfo(file("Trip")).isDir(), ends == "done" || agreed);
        if (ends == "done") { QCOMPARE(notice(), QString()); return; }
        if (agreed) { QTRY_COMPARE_WITH_TIMEOUT(notice(), mutation_journal::unrecordedText("folder"), kWait); return; }
        QTRY_VERIFY_WITH_TIMEOUT(notice().contains("Trip") && notice().contains("wasn't created"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(shown("deleteNoticeClose"), kWait); // it stays until it is closed
    }

    // ---- copying and moving ----
    void aCopyOnlySaysSo_data() {
        QTest::addColumn<bool>("ahead"); QTest::addColumn<bool>("slow");
        QTest::newRow("known before the question") << true << false;
        QTest::newRow("only when it starts") << false << false;
        QTest::newRow("after a slow check") << true << true;
    }
    void aCopyOnlySaysSo() {
        QFETCH(bool, ahead); QFETCH(bool, slow);
        fake->refuse("disk-full", ahead);
        const Announcements listening;
        const auto back = qScopeGuard([this] { transfers()->setProperty("progressDelay", 3600000); });
        if (slow) { fake->probing.closed = true; transfers()->setProperty("progressDelay", 1); }
        paste(make("a.jpg"), false);
        if (slow) {                                     // the dialog with "Checking" is open, and closes without having said it
            QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferConfirmation") && fake->probing.inside == 1, kWait);
            fake->probing.open();
        }
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(work + "/to/a.jpg") && idle(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->property("modalOpen").toBool(), kWait);
        const QString said = mutation_journal::unrecordedText("disk-full");
        QTRY_COMPARE_WITH_TIMEOUT(notice(), said, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(announced.contains(said), kWait);
        QCOMPARE(item("deleteNoticeIcon")->property("name").toString(), QString("alert")); // the sign that the dialogs have
        QVERIFY(object("deleteNoticeTimer")->property("interval").toInt() >= 50 * said.size()); // there is time to read it
        QVERIFY(!shown("deleteNoticeClose"));
        QCOMPARE(fake->recorded.load(), 0);
        QVERIFY(QFile::exists(file("a.jpg")));
        // The same reason again in this session: not a word (line 5 and test 23 of the decision). Another reason is said.
        transfers()->setProperty("progressDelay", 3600000);
        deletes()->setProperty("noticeText", QString());
        announced.clear();
        paste(make("b.jpg"), false);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(work + "/to/b.jpg") && idle(), kWait);
        QCoreApplication::processEvents();
        QCOMPARE(notice(), QString());
        QVERIFY(!announced.contains(said));
        fake->refuse("journal-full", ahead);
        paste(make("c.jpg"), false);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(work + "/to/c.jpg") && idle(), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(notice(), mutation_journal::unrecordedText("journal-full"), kWait);
    }
    void aMoveAsksOncePerReason_data() { aheadOrNot(); }
    void aMoveAsksOncePerReason() {
        QFETCH(bool, ahead);
        const QString said = mutation_journal::unrecordedText("journal-full");
        const QString asked = ahead ? said : "Not moved yet. " + said;
        fake->refuse("journal-full", ahead);
        paste(make("a.jpg"), true);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferConfirmation") && focused("transferCancel"), kWait);
        QVERIFY(shown("transferUnrecorded"));
        QCOMPARE(textIn(item("transferUnrecorded")), asked);
        QVERIFY(object("transferConfirmation")->property("message").toString().startsWith(asked));
        QCOMPARE(text("transferConfirm"), QString("Move anyway"));
        QVERIFY(QFile::exists(file("a.jpg")));
        enter();                                        // Cancel has the focus
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("transferConfirmation"), kWait);
        QVERIFY(QFile::exists(file("a.jpg")) && entriesIn(work + "/to").isEmpty());
        QCOMPARE(service().clipboardMode(), QString("cut")); // it can still be pasted
        QVERIFY(service().hasClipboardTargets());
        invoke(transfers(), "paste", work + "/to");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferConfirmation") && focused("transferCancel"), kWait); // not agreed to
        press("transferConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(work + "/to/a.jpg") && idle(), kWait);
        QVERIFY(!QFile::exists(file("a.jpg")) && !service().hasClipboardTargets());
        // The same reason again: only the small notice.
        deletes()->setProperty("noticeText", QString());
        paste(make("b.jpg"), true);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(work + "/to/b.jpg") && idle(), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(notice(), said, kWait);
        QVERIFY(!isOpen("transferConfirmation"));
        // Another reason asks again.
        fake->refuse("folder", ahead);
        paste(make("c.jpg"), true);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferConfirmation") && focused("transferCancel"), kWait);
        QVERIFY(textIn(item("transferUnrecorded")).endsWith(mutation_journal::unrecordedText("folder")));
        QVERIFY(QFile::exists(file("c.jpg")));
        QCOMPARE(fake->recorded.load(), 0);
    }
    void aNewerCutIsNotReplaced() {
        fake->refuse("folder", false);
        fake->beginning.closed = true;
        paste(make("a.jpg"), true);
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        invoke(transfers(), "markCopy", QStringList{make("b.jpg")});
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferConfirmation"), kWait);
        QCOMPARE(service().clipboardMode(), QString("copy"));
        QCOMPARE(transfers()->property("clipboardPaths").toList().value(0).toString(), file("b.jpg"));
    }
    void aMoveThatStopsPartwaySaysWhy() {
        *fake->stopsPartway = true;
        paste(make("a.jpg"), true);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferResults"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(textIn(item("transferFailures")).contains(mutation_journal::stoppedText()), kWait);
        QVERIFY(!textIn(item("transferFailures")).contains("NotRecorded"));
        QVERIFY(QFile::exists(file("a.jpg")));
    }

    // Some of its files are at the destination already, so "not moved" would be wrong, and so would "still where they were".
    void aFolderThatStopsPartwaySaysSo_data() {
        QTest::addColumn<bool>("move");
        QTest::newRow("move") << true;
        QTest::newRow("copy") << false;
    }
    void aFolderThatStopsPartwaySaysSo() {
        QFETCH(bool, move);
        const auto stops = fake->stopsPartway;
        const Hook hook([stops](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::Place && path.endsWith("p063.jpg")) *stops = true; // the last one of the first batch
            return point == FaultPoint::BeforeRename;   // as to another drive
        });
        QVERIFY(QDir().mkpath(file("Album")));
        for (int i = 0; i < 70; ++i) QVERIFY(!make(QStringLiteral("Album/p%1.jpg").arg(i, 3, 10, QLatin1Char('0'))).isEmpty());
        paste(file("Album"), move);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferResults"), 30000);
        QCOMPARE(entriesIn(work + "/to/Album").size(), 64);
        QCOMPARE(entriesIn(file("Album")).size(), move ? 6 : 70);
        const QString said = QString("Not everything in this folder was %1, because Glancelot could no longer record the change.").arg(move ? "moved" : "copied");
        QTRY_VERIFY2_WITH_TIMEOUT(textIn(item("transferFailures")).contains(said), qPrintable(textIn(item("transferFailures"))), kWait);
        QVERIFY(!textIn(item("transferFailures")).contains("still where they were"));
    }

    // ---- the trash ----
    void trashSaysWhyItCannotBeRecorded_data() {
        QTest::addColumn<bool>("ahead"); QTest::addColumn<int>("count");
        for (const bool ahead : {true, false}) for (const int count : {1, 2})
            QTest::addRow("%s, %d", ahead ? "known before the question" : "only when it starts", count) << ahead << count;
    }
    void trashSaysWhyItCannotBeRecorded() {
        QFETCH(bool, ahead); QFETCH(int, count);
        const QString said = (ahead ? QString() : QString("Not moved yet. ")) + mutation_journal::unrecordedText("folder");
        fake->refuse("folder", ahead);
        QStringList paths{make("a.jpg")};
        if (count == 2) paths << make("b.jpg");
        askToTrash(paths);
        QCOMPARE(shown("deleteUnrecorded"), ahead);
        if (!ahead) press("deleteConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("deleteConfirmation") && shown("deleteUnrecorded") && focused("deleteCancel"), kWait);
        QCOMPARE(trashed->load(), 0);
        QCOMPARE(textIn(item("deleteUnrecorded")), said);
        QVERIFY(object("deleteConfirmation")->property("message").toString().startsWith(said));
        QCOMPARE(text("deleteCancel"), QString("Cancel"));
        QCOMPARE(text("deleteConfirm"), QString("Move anyway"));
        press("deleteConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("deleteConfirmation") && idle(), kWait);
        QCOMPARE(trashed->load(), count);
    }
    void stopIsAnAnswerToo() {
        fake->refuse("folder", false);
        fake->beginning.closed = true;
        askToTrash({make("a.jpg"), make("b.jpg")});
        press("deleteConfirm");
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        press("deleteCancel");                          // now Stop
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("deleteConfirmation") && idle(), kWait);
        QCOMPARE(trashed->load(), 0);
        QVERIFY(!isOpen("deleteResults"));
    }
    // Cancel is on screen while the files are still being counted, before the journal is asked.
    void cancelWhileCountingIsAnAnswerToo_data() {
        QTest::addColumn<bool>("move"); QTest::addColumn<QString>("agreed");
        QTest::newRow("copy") << false << "";
        QTest::newRow("move") << true << "";
        QTest::newRow("move, agreed to before") << true << "folder";
    }
    void cancelWhileCountingIsAnAnswerToo() {
        QFETCH(bool, move); QFETCH(QString, agreed);
        transfers()->setProperty("agreedMoveReason", agreed);
        fake->refuse("folder", false);
        fake->beginning.closed = true;
        const QString photo = make("a.jpg");
        paste(photo, move);
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        service().cancel();
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(idle() && !transfers()->property("awaitingBatch").toBool(), kWait);
        QCoreApplication::processEvents();
        QCOMPARE(fake->asked.load(), 1);                // it didn't start again
        QVERIFY(!isOpen("transferConfirmation") && !isOpen("transferResults"));
        QCOMPARE(notice(), QString());
        QVERIFY(QFile::exists(photo) && entriesIn(work + "/to").isEmpty());
        QCOMPARE(service().clipboardMode(), QString(move ? "cut" : "copy"));
        QVERIFY(service().hasClipboardTargets());       // it can still be pasted
    }
    void trashThatStopsPartwaySaysWhy() {
        *fake->stopsPartway = true;
        askToTrash({make("a.jpg")});
        press("deleteConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("deleteResults"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(textIn(item("deleteFailures")).contains(mutation_journal::stoppedText()), kWait);
        QVERIFY(deletes()->property("needsAttention").toBool());
        QCOMPARE(trashed->load(), 0);
    }

    // A screen reader reads what a dialog says when it opens. What comes up later has to be spoken.
    void theNoticeIsSpokenInAnOpenDialog_data() {
        QTest::addColumn<QString>("what");
        for (const char* what : {"move", "trash", "trash, only when it starts"}) QTest::newRow(what) << QString(what);
    }
    void theNoticeIsSpokenInAnOpenDialog() {
        QFETCH(QString, what);
        const Announcements listening;
        const QString said = mutation_journal::unrecordedText("journal-full");
        const auto back = qScopeGuard([this] { transfers()->setProperty("progressDelay", 3600000); });
        const bool late = what.contains("only");
        fake->refuse("journal-full", !late);
        if (late) {
            askToTrash({make("a.jpg"), make("b.jpg")});
            press("deleteConfirm");
            QTRY_VERIFY_WITH_TIMEOUT(announced.contains("Not moved yet. " + said), kWait);
            return;
        }
        fake->probing.closed = true;
        if (what == "move") { transfers()->setProperty("progressDelay", 1); paste(make("a.jpg"), true); }
        else invoke(deletes(), "request", QStringList{make("a.jpg")}, QString("command"), QString());
        const char* dialog = what == "move" ? "transferConfirmation" : "deleteConfirmation";
        QTRY_VERIFY_WITH_TIMEOUT(object(dialog)->property("opened").toBool() && fake->probing.inside == 1, kWait);
        QVERIFY(!announced.contains(said));
        fake->probing.open();
        QTRY_VERIFY_WITH_TIMEOUT(announced.contains(said), kWait);
        QVERIFY(isOpen(dialog));
    }
    // Rename pressed before its check is done: the check brings the notice, and the press makes it "Not renamed yet.".
    void theNoticeIsSpokenOnce() {
        const Announcements listening;
        fake->refuse("folder", true);
        openRename(make("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(renames()->property("renamePlanCurrent").toBool(), kWait);
        fake->probing.closed = true;
        type("b");
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(fake->probing.inside.load() > 0, kWait);
        fake->probing.open();
        QTRY_VERIFY_WITH_TIMEOUT(announced.contains("Not renamed yet. " + mutation_journal::unrecordedText("folder")), kWait);
        QVERIFY(focused("renameCancel"));
        QCoreApplication::processEvents();
        QCOMPARE(announced.filter(mutation_journal::unrecordedNotice()).size(), 1);
    }
    // What comes back while another dialog is open waits for its end.
    void noDialogOpensOverAnother_data() {
        QTest::addColumn<bool>("trash");
        QTest::newRow("move") << false;
        QTest::newRow("trash") << true;
    }
    void noDialogOpensOverAnother() {
        QFETCH(bool, trash);
        fake->refuse("folder", false);
        const char* dialog = trash ? "deleteConfirmation" : "transferConfirmation";
        const QString photo = make("a.jpg");
        if (trash) askToTrash({photo});
        fake->beginning.closed = true;
        if (trash) press("deleteConfirm"); else paste(photo, true);
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        openNewFolder();
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(idle(), kWait);
        QCoreApplication::processEvents();
        QVERIFY(isOpen("newFolderDialog") && !isOpen(dialog));
        h->window->close();                             // nobody has read it yet, so the question says it
        QVERIFY(h->window->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking") && focused("closeKeepRunning"), kWait);
        QVERIFY2(text("closeWhileWorkingText").contains(trash ? "The last move to the " : "What you pasted last wasn't moved yet."), qPrintable(text("closeWhileWorkingText")));
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking"), kWait);
        QCoreApplication::processEvents();
        QVERIFY(isOpen("newFolderDialog") && !isOpen(dialog));
        invoke(object("newFolderDialog"), "close");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(dialog) && shown(trash ? "deleteUnrecorded" : "transferUnrecorded"), kWait);
        QVERIFY(QFile::exists(photo));
        QCOMPARE(trashed->load(), 0);
    }

    // ---- the smallest window with the largest text ----
    void theNoticeFitsTheSmallestWindow_data() {
        QTest::addColumn<QString>("dialog"); QTest::addColumn<QString>("notice"); QTest::addColumn<QStringList>("buttons");
        QTest::newRow("rename") << "renameDialog" << "renameUnrecorded" << QStringList{"renameCancel", "renameConfirm"};
        QTest::newRow("new folder") << "newFolderDialog" << "newFolderUnrecorded" << QStringList{"newFolderCancel", "newFolderConfirm"};
        QTest::newRow("move") << "transferConfirmation" << "transferUnrecorded" << QStringList{"transferCancel", "transferConfirm"};
        QTest::newRow("trash") << "deleteConfirmation" << "deleteUnrecorded" << QStringList{"deleteCancel", "deleteConfirm"};
    }
    void theNoticeFitsTheSmallestWindow() {
        QFETCH(QString, dialog); QFETCH(QString, notice); QFETCH(QStringList, buttons);
        const QByteArray name = notice.toUtf8();
        fake->refuse("folder", true);                   // the longest text
        h->window->resize(kSmall);
        QTRY_COMPARE_WITH_TIMEOUT(h->window->size(), kSmall, kWait);
        QVERIFY(h->viewer.setProperty("textScale", 2.0));
        const QString photo = make("a.jpg");
        if (dialog == "renameDialog") { openRename(photo); type("b"); }
        else if (dialog == "newFolderDialog") { openNewFolder(); type("Trip"); enter(); }
        else if (dialog == "transferConfirmation") paste(photo, true);
        else askToTrash({photo});
        QTRY_VERIFY_WITH_TIMEOUT(shown(name.constData()), kWait);
        (void)h->window->grabWindow();                  // runs the pending layout
        QQuickItem* row = item(name.constData());
        QQuickItem* flick = row;
        while (flick && !flick->inherits("QQuickFlickable")) flick = flick->parentItem();
        QVERIFY(flick);
        const QRectF window(QPointF(0, 0), QSizeF(kSmall));
        for (const QString& each : buttons) {
            QQuickItem* button = item(each.toUtf8().constData());
            QTRY_VERIFY2_WITH_TIMEOUT(button->isVisible() && window.contains(sceneRect(button)) && sceneRect(button).top() >= sceneRect(flick).bottom(), qPrintable(each), kWait);
        }
        const auto rowIn = [&] { return row->mapRectToItem(flick->property("contentItem").value<QQuickItem*>(), QRectF(0, 0, row->width(), row->height())); };
        QTRY_VERIFY_WITH_TIMEOUT(rowIn().bottom() <= flick->property("contentHeight").toReal() + 1 && rowIn().right() <= flick->width() + 1, kWait); // all of it can be scrolled to
        for (auto* child : within(row)) if (child->inherits("QQuickText")) QVERIFY(!child->property("truncated").toBool());
        if (dialog == "transferConfirmation" || dialog == "deleteConfirmation") // it is the first thing in sight
            QTRY_VERIFY_WITH_TIMEOUT(sceneRect(row).top() >= sceneRect(flick).top() - 1 && sceneRect(row).top() < sceneRect(flick).bottom(), kWait);
        // What it is about is in sight with it: the name that was typed, or the item and where it goes, which stay while the notice scrolls.
        if (dialog == "renameDialog" || dialog == "newFolderDialog") {
            QQuickItem* field = item(dialog == "renameDialog" ? "renameField" : "newFolderField");
            QTRY_VERIFY_WITH_TIMEOUT(sceneRect(flick).contains(sceneRect(field)) && sceneRect(row).top() + 40 <= sceneRect(flick).bottom(), kWait);
            return;
        }
        const bool move = dialog == "transferConfirmation";
        QQuickItem* subject = item(move ? "transferSubject" : "deleteSubject");
        const auto inSight = [&] { return subject->isVisible() && window.contains(sceneRect(subject)) && sceneRect(subject).bottom() <= sceneRect(flick).top(); };
        QTRY_VERIFY_WITH_TIMEOUT(inSight(), kWait);
        QVERIFY2(textIn(subject).contains("a.jpg") && textIn(subject).contains("To ") == move, qPrintable(textIn(subject)));
        const QRectF before = sceneRect(subject);
        item(move ? "transferCancel" : "deleteCancel")->forceActiveFocus(Qt::TabFocusReason);
        for (int i = 0; i < 20; ++i) QTest::keyClick(h->window, Qt::Key_PageDown);
        QTRY_VERIFY_WITH_TIMEOUT(sceneRect(row).bottom() <= sceneRect(flick).bottom() + 1, kWait);
        QVERIFY(inSight());
        QCOMPARE(sceneRect(subject), before);
    }

    // ---- closing the window; the last ones, because most of them close it ----
    void neverTwoQuestionsAtOnce() {
        fake->refuse("folder", false);
        fake->beginning.closed = true;
        paste(make("a.jpg"), true);
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferConfirmation") && !isOpen("closeWhileWorking"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(focused("transferCancel"), kWait);
        QVERIFY(h->window->isVisible() && QFile::exists(file("a.jpg")));
    }
    void theQuestionStaysWhileACopyGoesOn() {
        fake->refuse("folder", false);
        fake->beginning.closed = true;
        paste(make("a.jpg"), false);
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        const QSignalSpy visible(object("closeWhileWorking"), SIGNAL(visibleChanged()));
        fake->beginning.go.release(1);                  // it can't be recorded, and starts again without a record
        QTRY_VERIFY_WITH_TIMEOUT(fake->asked == 2 && fake->beginning.inside == 1, kWait);
        QCoreApplication::processEvents();
        QVERIFY(isOpen("closeWhileWorking"));
        QCOMPARE(visible.size(), 0);
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking") && idle(), kWait);
        QVERIFY(h->window->isVisible() && QFile::exists(work + "/to/a.jpg"));
    }
    // A trash that comes back, because it can't be recorded, waits behind the question and is said there.
    void nothingOpensOverTheQuestion() {
        const Announcements listening;
        askToTrash({make("c.jpg")});
        fake->beginning.closed = true;
        press("deleteConfirm");
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        openRename(make("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(renames()->property("renamePlanCurrent").toBool(), kWait);
        fake->probing.closed = true;
        type("b");
        enter();                                        // this one waits for its plan
        QTRY_VERIFY_WITH_TIMEOUT(fake->probing.inside.load() > 0, kWait);
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        fake->refuse("folder", false);
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(!h->fileOperations.busy(), kWait);
        QCoreApplication::processEvents();
        QVERIFY(isOpen("closeWhileWorking") && !isOpen("deleteConfirmation"));
        QVERIFY2(text("closeWhileWorkingText").contains("The last move to the"), qPrintable(text("closeWhileWorkingText")));
        QTRY_VERIFY_WITH_TIMEOUT(!announced.filter("The last move to the").isEmpty(), kWait); // the question was read before it said that
        fake->refuse({}, false);
        fake->probing.open();
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(file("b.jpg")) && !isOpen("closeWhileWorking"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("deleteConfirmation") && shown("deleteUnrecorded"), kWait);
        QVERIFY(h->window->isVisible());
        QCOMPARE(trashed->load(), 0);
    }
    // "Stop and close" needs no list of what Stop left undone. A folder that something else stopped halfway is no such thing.
    void whatStoppedByItselfIsShownBeforeTheWindowGoes_data() {
        QTest::addColumn<QString>("error"); QTest::addColumn<bool>("stays");
        QTest::newRow("stopped by the user") << "Incomplete: not everything in this folder was transferred." << false;
        QTest::newRow("no longer recorded") << "Incomplete: NotRecorded: not everything in this folder was transferred." << true;
    }
    void whatStoppedByItselfIsShownBeforeTheWindowGoes() {
        QFETCH(QString, error); QFETCH(bool, stays);
        askToTrash({make("c.jpg")});
        fake->beginning.closed = true;
        press("deleteConfirm");
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        const auto back = qScopeGuard([this] { if (h) { transfers()->setProperty("failures", QVariantList()); transfers()->setProperty("resultsWait", false); } });
        fake->probing.closed = true;                    // a paste that is still being checked goes with Stop
        paste(make("p.jpg"), false);
        QTRY_VERIFY_WITH_TIMEOUT(fake->probing.inside.load() > 0, kWait);
        // As a batch leaves it that ends behind the question.
        QVERIFY(transfers()->setProperty("failures", QVariantList{QVariantMap{{"name", "Album"}, {"path", file("Album")}, {"destination", work + "/to/Album"},
            {"error", error}, {"warning", false}, {"incomplete", true}}}) && transfers()->setProperty("batchTotal", 1) && transfers()->setProperty("resultsWait", true));
        press("closeStop");
        fake->probing.open();
        fake->beginning.open();
        if (!stays) { QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait); return; }
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferResults") && !isOpen("closeWhileWorking"), kWait);
        QVERIFY(h->window->isVisible());
        QVERIFY(textIn(item("transferFailures")).contains("could no longer record the change"));
        // The window stays, so there is also what Stop left in place, one after the other, and then the paste.
        QTRY_VERIFY_WITH_TIMEOUT(object("deleteFlow")->property("resultsWait").toBool(), kWait);
        QCoreApplication::processEvents();
        QVERIFY(!isOpen("deleteResults"));
        invoke(object("transferResults"), "close");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("deleteResults") && focused("deleteResultsClose"), kWait);
        QCOMPARE(notice(), QString());
        invoke(object("deleteResults"), "close");
        QTRY_COMPARE_WITH_TIMEOUT(notice(), QString("What you pasted last wasn't copied."), kWait);
        QVERIFY(entriesIn(work + "/to").isEmpty());
    }
    // Whichever comes second waits for the first. Closing the window meanwhile asks, because nobody has read the second one.
    void resultsAreShownOneAfterTheOther_data() {
        QTest::addColumn<QString>("first"); QTest::addColumn<QString>("second");
        QTest::newRow("the paste first") << "transferResults" << "deleteResults";
        QTest::newRow("the trash first") << "deleteResults" << "transferResults";
    }
    void resultsAreShownOneAfterTheOther() {
        QFETCH(QString, first); QFETCH(QString, second);
        const QByteArray one = first.toUtf8(), two = second.toUtf8();
        QObject* trash = object("deleteFlow");
        const auto back = qScopeGuard([&] {
            for (QObject* flow : {transfers(), trash}) { flow->setProperty("resultsWait", false); flow->setProperty("failures", QVariantList()); }
            transfers()->setProperty("batchTotal", 0);
        });
        QVERIFY(transfers()->setProperty("failures", QVariantList{QVariantMap{{"name", "a.jpg"}, {"path", file("a.jpg")}, {"destination", work + "/to/a.jpg"},
            {"error", "The drive is full."}, {"warning", false}, {"incomplete", false}}}) && transfers()->setProperty("batchTotal", 1));
        const auto end = [&](const QString& dialog) { // as its batch ends
            if (dialog == "transferResults") invoke(transfers(), "openResults"); else trashEnds({{"b.jpg", "failed"}});
        };
        end(first);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(one.constData()), kWait);
        end(second);
        QCoreApplication::processEvents();
        QVERIFY(isOpen(one.constData()) && !isOpen(two.constData()));
        h->window->close();
        QVERIFY(h->window->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking") && focused("closeKeepRunning"), kWait);
        const QString title = object(two.constData())->property("title").toString();
        QVERIFY2(!title.isEmpty() && text("closeWhileWorkingText").contains(title), qPrintable(text("closeWhileWorkingText")));
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking"), kWait);
        QCoreApplication::processEvents();
        QVERIFY(isOpen(one.constData()) && !isOpen(two.constData()));
        invoke(object(one.constData()), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(one.constData()) && isOpen(two.constData()), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(focused((two + "Close").constData()), kWait);
        invoke(object(two.constData()), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
    }
    // What ends while a list waits, or is open, joins it.
    void aLaterResultJoinsTheListBeforeIt() {
        QObject* trash = object("deleteFlow");
        const auto back = qScopeGuard([&] {
            for (QObject* flow : {transfers(), trash}) { flow->setProperty("resultsWait", false); flow->setProperty("failures", QVariantList()); }
            transfers()->setProperty("batchTotal", 0);
        });
        const auto names = [&] {
            QStringList all;
            for (const QVariant& entry : trash->property("failures").toList()) all << QFileInfo(entry.toMap().value("path").toString()).fileName();
            return all;
        };
        QVERIFY(transfers()->setProperty("failures", QVariantList{QVariantMap{{"name", "a.jpg"}, {"path", file("a.jpg")}, {"destination", work + "/to/a.jpg"},
            {"error", "The drive is full."}, {"warning", false}, {"incomplete", false}}}) && transfers()->setProperty("batchTotal", 1));
        invoke(transfers(), "openResults");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferResults"), kWait);
        trashEnds({{"b.jpg", "failed"}});
        trashEnds({{"c.jpg", "trashed"}});
        QCoreApplication::processEvents();
        QVERIFY(isOpen("transferResults") && !isOpen("deleteResults"));
        QCOMPARE(names(), QStringList{"b.jpg"});
        invoke(object("transferResults"), "close");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("deleteResults"), kWait);
        QVERIFY2(object("deleteResults")->property("title").toString().startsWith("Moved 1 of 2 items"), qPrintable(object("deleteResults")->property("title").toString()));
        const Announcements listening;
        trashEnds({{"d.jpg", "failed"}, {"e.jpg", "trashed"}});
        QVERIFY(isOpen("deleteResults"));
        QTRY_VERIFY_WITH_TIMEOUT(!announced.filter("These 2 items").filter("Moved 2 of 4 items").isEmpty(), kWait);
        QCOMPARE(names(), (QStringList{"b.jpg", "d.jpg"}));
        QVERIFY2(object("deleteResults")->property("title").toString().startsWith("Moved 2 of 4 items"), qPrintable(object("deleteResults")->property("title").toString()));
        invoke(object("deleteResults"), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
        trashEnds({{"f.jpg", "failed"}});               // the list was read, so this is a new one
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("deleteResults"), kWait);
        QCOMPARE(names(), QStringList{"f.jpg"});
        invoke(object("deleteResults"), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
    }
    // The question about a move comes back while the results of a paste are in front of it. They keep the keyboard until they are closed.
    void theResultsInFrontKeepTheKeyboard() {
        const auto back = qScopeGuard([&] { transfers()->setProperty("resultsWait", false); transfers()->setProperty("failures", QVariantList()); transfers()->setProperty("batchTotal", 0); });
        askToTrash({make("a.jpg")});
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("deleteConfirmation") && focused("deleteCancel"), kWait);
        QVERIFY(transfers()->setProperty("failures", QVariantList{QVariantMap{{"name", "b.jpg"}, {"path", file("b.jpg")}, {"destination", work + "/to/b.jpg"},
            {"error", "The drive is full."}, {"warning", false}, {"incomplete", false}}}) && transfers()->setProperty("batchTotal", 1));
        invoke(transfers(), "openResults");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferResults") && focused("transferResultsClose"), kWait);
        invoke(deletes(), "offerAgain", deletes()->property("planId"), deletes()->property("summary"));
        QCoreApplication::processEvents();
        QVERIFY(isOpen("transferResults") && focused("transferResultsClose"));
        invoke(object("transferResults"), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("transferResults") && isOpen("deleteConfirmation") && focused("deleteCancel"), kWait);
        press("deleteCancel");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
        QVERIFY(QFile::exists(file("a.jpg")));
    }
    void stopAndCloseAsksNothingMore() {
        fake->refuse("folder", false);
        fake->beginning.closed = true;
        paste(make("a.jpg"), true);
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        press("closeStop");
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
        QVERIFY(!isOpen("transferConfirmation"));
        QVERIFY(QFile::exists(file("a.jpg")) && entriesIn(work + "/to").isEmpty());
    }
    void closingWaitsForARename_data() {
        QTest::addColumn<bool>("folder"); QTest::addColumn<bool>("dialogOpen"); QTest::addColumn<QString>("ends");
        QTest::newRow("rename, done") << false << false << "done";
        QTest::newRow("rename, done, its dialog open") << false << true << "done";
        QTest::newRow("rename, failed") << false << false << "failed";
        QTest::newRow("rename, failed, its dialog open") << false << true << "failed";
        QTest::newRow("rename, can't be recorded, its dialog open") << false << true << "unrecorded";
        QTest::newRow("folder, done") << true << false << "done";
        QTest::newRow("folder, failed") << true << false << "failed";
    }
    void closingWaitsForARename() {
        QFETCH(bool, folder); QFETCH(bool, dialogOpen); QFETCH(QString, ends);
        fake->beginning.closed = true;
        if (folder) { openNewFolder(); type("Trip"); } else { openRename(make("a.jpg")); type("b"); }
        enter();
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        if (!dialogOpen) {
            escape();
            QTRY_VERIFY_WITH_TIMEOUT(!isOpen(folder ? "newFolderDialog" : "renameDialog"), kWait);
        }
        h->window->close();
        QVERIFY(h->window->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking") && focused("closeKeepRunning"), kWait);
        QVERIFY2(text("closeWhileWorkingText").contains(folder ? "Trip" : "a.jpg"), qPrintable(text("closeWhileWorkingText")));
        QCOMPARE(text("closeStop"), QString("Close anyway"));
        QCOMPARE(item("closeStop")->property("variant").toString(), QString("outline")); // waiting is the better answer
        QCOMPARE(object("closeWhileWorking")->property("title").toString(), QString(folder ? "Still creating a folder" : "Still renaming"));
        h->window->close();                             // a second close is no answer
        QVERIFY(h->window->isVisible() && isOpen("closeWhileWorking"));
        enter();                                        // the button that has the focus keeps the window
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking"), kWait);
        QVERIFY(h->window->isVisible() && !idle());
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        const QString target = folder ? "Trip" : "b.jpg";
        if (ends == "failed") QVERIFY(!make(target, "somebody else's").isEmpty());
        if (ends == "unrecorded") fake->refuse("folder", false);
        fake->beginning.open();
        if (ends == "done") {
            QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
            QVERIFY(QFileInfo::exists(file(target)));
            return;
        }
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking") && idle(), kWait); // what went wrong is shown before the window goes
        QCoreApplication::processEvents();
        QVERIFY(h->window->isVisible());
        if (ends == "unrecorded") QVERIFY(shown("renameUnrecorded"));
        else if (dialogOpen) QVERIFY(shown("renameError"));
        else QTRY_VERIFY_WITH_TIMEOUT(notice().contains(folder ? "Trip" : "a.jpg"), kWait); // once no dialog covers it
    }
    // A dialog below the question gets the focus only after it.
    void theQuestionKeepsTheFocus_data() {
        QTest::addColumn<QString>("what"); QTest::addColumn<QString>("shows"); QTest::addColumn<QString>("focus");
        QTest::newRow("a rename fails") << "failed" << "renameError" << "renameField";
        QTest::newRow("a rename can't be recorded") << "rename" << "renameUnrecorded" << "renameCancel";
        QTest::newRow("a new folder can't be recorded") << "folder" << "newFolderUnrecorded" << "newFolderCancel";
        QTest::newRow("a move to the trash can't be recorded") << "trash" << "deleteUnrecorded" << "deleteCancel";
    }
    void theQuestionKeepsTheFocus() {
        QFETCH(QString, what); QFETCH(QString, shows); QFETCH(QString, focus);
        const auto hold = std::make_shared<FakeJournal::Gate>();
        hold->closed = true;
        const auto let = qScopeGuard([hold] { hold->open(); });
        const Hook hook([hold](FaultPoint point, const QString&, qint64) { if (point == FaultPoint::BeforeOpen) hold->pass(); return false; });
        paste(make("c.jpg"), false);                    // it goes on, so the question stays
        QTRY_COMPARE_WITH_TIMEOUT(hold->inside.load(), 1, kWait);
        fake->beginning.closed = true;
        if (what == "trash") { askToTrash({make("a.jpg"), make("b.jpg")}); press("deleteConfirm"); }
        else {
            if (what == "folder") { openNewFolder(); type("Trip"); } else { openRename(make("a.jpg")); type("b"); }
            enter();
        }
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking") && focused("closeKeepRunning"), kWait);
        if (what == "failed") QVERIFY(!make("b.jpg", "somebody else's").isEmpty());
        else fake->refuse("folder", false);
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(shown(shows.toUtf8().constData()), kWait);
        QCoreApplication::processEvents();
        QVERIFY(isOpen("closeWhileWorking") && focused("closeKeepRunning"));
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking") && focused(focus.toUtf8().constData()), kWait);
        hold->open();
        QTRY_VERIFY_WITH_TIMEOUT(idle() && QFile::exists(work + "/to/c.jpg"), kWait);
        QVERIFY(h->window->isVisible());
    }
    // A paste that is still being checked. When it starts, the question becomes the one about a copy.
    void closingWaitsForAPasteThatIsBeingChecked_data() {
        QTest::addColumn<bool>("move");
        QTest::newRow("a copy, which starts") << false;
        QTest::newRow("a move, which asks first") << true;
    }
    void closingWaitsForAPasteThatIsBeingChecked() {
        QFETCH(bool, move);
        const auto hold = std::make_shared<FakeJournal::Gate>();
        hold->closed = true;
        const auto let = qScopeGuard([hold] { hold->open(); });
        const Hook hook([hold](FaultPoint point, const QString&, qint64) { if (point == FaultPoint::BeforeOpen) hold->pass(); return false; });
        fake->beginning.closed = true;
        openRename(make("a.jpg"));
        type("b");
        enter();
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        escape();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        fake->probing.closed = true;
        paste(make("c.jpg"), move);
        QTRY_VERIFY_WITH_TIMEOUT(fake->probing.inside.load() > 0, kWait);
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(renames()->property("renameRunning").toDouble() == 0, kWait);
        QCoreApplication::processEvents();
        QVERIFY(h->window->isVisible() && isOpen("closeWhileWorking"));
        QVERIFY2(text("closeWhileWorkingText").contains("still being checked"), qPrintable(text("closeWhileWorkingText")));
        if (move) fake->refuse("folder", true);
        fake->probing.open();
        if (move) {
            QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking") && isOpen("transferConfirmation") && shown("transferUnrecorded"), kWait);
            QVERIFY(h->window->isVisible() && QFile::exists(file("c.jpg")));
            return;
        }
        QTRY_COMPARE_WITH_TIMEOUT(hold->inside.load(), 1, kWait);
        QVERIFY(isOpen("closeWhileWorking"));
        QCOMPARE(text("closeStop"), QString("Stop and close"));
        QVERIFY2(text("closeWhileWorkingText").contains("still being copied"), qPrintable(text("closeWhileWorkingText")));
        hold->open();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking") && idle(), kWait);
        QCoreApplication::processEvents();
        QVERIFY(h->window->isVisible() && QFile::exists(work + "/to/c.jpg"));
    }
    // "Stop and close" doesn't take a dialog's content away while the window is still there, and may stay.
    void stopAndCloseLeavesAnOpenDialogAlone() {
        make("a.jpg");
        QVERIFY(writeBytes(work + "/to/a.jpg", "another one"));
        paste(file("a.jpg"), false);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferConfirmation") && shown("transferTargets"), kWait);
        fake->beginning.closed = true;
        askToTrash({make("c.jpg")});
        press("deleteConfirm");
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        press("closeStop");
        QCoreApplication::processEvents();
        QVERIFY(isOpen("transferConfirmation"));
        QCOMPARE(transfers()->property("phase").toString(), QString("confirm"));
        QVERIFY(shown("transferTargets"));
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
        QCOMPARE(entriesIn(work + "/to"), QStringList{"a.jpg"});
        QCOMPARE(trashed->load(), 0);
    }
    // The dialog that says where the item is can be under the question.
    void theQuestionSaysWhereTheItemIs() {
        const auto hold = std::make_shared<FakeJournal::Gate>();
        hold->closed = true;
        const auto let = qScopeGuard([hold] { hold->open(); });
        const Hook hook([hold](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::BeforeOpen) hold->pass();
            return point == FaultPoint::BeforeRename && !path.contains("/.tmp_rename_");
        });
        openRename(make("photo.jpg"));
        type("Photo");
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(shown("renameError") && idle(), kWait);
        const QString left = entriesIn(work).value(0);
        QVERIFY(left.startsWith(".tmp_rename_") && text("renameError").contains(left));
        paste(make("c.jpg"), false);
        QTRY_COMPARE_WITH_TIMEOUT(hold->inside.load(), 1, kWait);
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        QVERIFY2(text("closeWhileWorkingText").contains(left), qPrintable(text("closeWhileWorkingText")));
        hold->open();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking") && idle(), kWait);
        QVERIFY(h->window->isVisible() && isOpen("renameDialog"));
    }
    // One that still waits, for an earlier one or for its own plan, isn't dropped with the window.
    void closingWaitsForWhatHasNotStarted_data() {
        QTest::addColumn<bool>("folder"); QTest::addColumn<bool>("behind"); QTest::addColumn<QString>("ends");
        QTest::newRow("rename behind another, done") << false << true << "done";
        QTest::newRow("rename behind another, refused") << false << true << "refused";
        QTest::newRow("rename with a slow plan, done") << false << false << "done";
        QTest::newRow("rename with a slow plan, can't be recorded") << false << false << "unrecorded";
        QTest::newRow("folder behind another, done") << true << true << "done";
    }
    void closingWaitsForWhatHasNotStarted() {
        QFETCH(bool, folder); QFETCH(bool, behind); QFETCH(QString, ends);
        if (behind) {
            fake->beginning.closed = true;
            if (folder) { openNewFolder(); type("First"); } else { openRename(make("a.jpg")); type("b"); }
            enter();
            QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
            escape();
            QTRY_VERIFY_WITH_TIMEOUT(!isOpen(folder ? "newFolderDialog" : "renameDialog"), kWait);
        }
        if (folder) { openNewFolder(); type("Second"); }
        else {
            openRename(make("c.jpg", "the next"));
            QTRY_VERIFY_WITH_TIMEOUT(renames()->property("renamePlanCurrent").toBool(), kWait);
            if (!behind) fake->probing.closed = true;
            type("d");
        }
        enter();
        QVERIFY(renames()->property(folder ? "folderWaiting" : "renameWaiting").toBool());
        if (behind && !folder) QTRY_VERIFY_WITH_TIMEOUT(renames()->property("renamePlanCurrent").toBool(), kWait);
        if (!behind) QTRY_VERIFY_WITH_TIMEOUT(fake->probing.inside.load() > 0, kWait);
        h->window->close();
        QVERIFY(h->window->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        const QString asks = text("closeWhileWorkingText");
        QVERIFY2(asks.contains(folder ? "Second" : "c.jpg") && (!behind || asks.contains(folder ? "First" : "a.jpg")), qPrintable(asks));
        if (ends == "refused") h->viewer.mutationService()->planRename({}, {}, "file"); // its plan is gone, so it can't be confirmed
        if (ends == "unrecorded") fake->refuse("folder", true);
        fake->probing.open();
        fake->beginning.open();
        if (ends == "done") {
            QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
            QVERIFY(QFileInfo::exists(file(folder ? "Second" : "d.jpg")) && (!behind || QFileInfo::exists(file(folder ? "First" : "b.jpg"))));
            return;
        }
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking") && idle(), kWait);
        QCoreApplication::processEvents();
        QVERIFY(h->window->isVisible() && isOpen("renameDialog"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(ends == "refused" ? "renameError" : "renameUnrecorded"), kWait);
        QVERIFY(QFile::exists(file("c.jpg")));
    }
    // Only this text says where the item is. It waits for another dialog to close, and the window doesn't go before it was shown once.
    void whatWaitsIsReadBeforeTheWindowGoes_data() {
        QTest::addColumn<QString>("then");
        for (const char* then : {"close again", "keep it open", "a folder is being created"}) QTest::newRow(then) << QString(then);
    }
    void whatWaitsIsReadBeforeTheWindowGoes() {
        QFETCH(QString, then);
        const Hook hook([](FaultPoint point, const QString& path, qint64) { return point == FaultPoint::BeforeRename && !path.contains("/.tmp_rename_"); });
        fake->beginning.closed = true;
        openRename(make("photo.jpg"));
        type("Photo");                                  // only the case changes, so it goes through a name of its own
        enter();
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        escape();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        openNewFolder();
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(idle(), kWait);
        QCoreApplication::processEvents();
        QVERIFY(isOpen("newFolderDialog") && !isOpen("renameDialog"));
        const QString left = entriesIn(work).value(0);
        QVERIFY(left.startsWith(".tmp_rename_"));
        const bool creates = then.startsWith("a folder");
        if (creates) {
            fake->beginning.close();
            type("Trip");
            enter();
            QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        }
        h->window->close();
        QVERIFY(h->window->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking") && focused("closeKeepRunning"), kWait);
        QVERIFY2(text("closeWhileWorkingText").contains(left), qPrintable(text("closeWhileWorkingText")));
        QVERIFY(object("closeWhileWorking")->property("message").toString().contains(left)); // for a screen reader
        if (then == "close again") {
            h->window->close();                         // it was there to read, and the window can always be closed
            QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
            return;
        }
        if (creates) fake->beginning.open();            // all is done, and still the window stays for that text
        else {
            enter();
            QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking"), kWait);
            invoke(object("newFolderDialog"), "close");
        }
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("renameDialog") && shown("renameError") && !isOpen("closeWhileWorking"), kWait);
        QVERIFY(h->window->isVisible() && text("renameError").contains(left));
        if (creates) QVERIFY(QFileInfo(file("Trip")).isDir());
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
    }
    // What failed before the question came up, and waited for the dialogs to close, is still said.
    void aFailureThatStillWaitsKeepsTheWindow() {
        fake->beginning.closed = true;
        openNewFolder();
        type("Trip");
        enter();
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        invoke(renames(), "tellLater", QString("An earlier one failed."), true, false); // it belongs to no group
        QCOMPARE(notice(), QString());
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking") && idle(), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(notice(), QString("An earlier one failed."), kWait);
        QVERIFY(h->window->isVisible());
        QVERIFY(QFileInfo(file("Trip")).isDir());
    }
    void aWindowThatStaysIsNotClosedLater() {
        fake->beginning.closed = true;
        openRename(make("a.jpg"));
        type("b");
        enter();
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        escape();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        escape();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("closeWhileWorking"), kWait);
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(idle() && QFile::exists(file("b.jpg")), kWait);
        QCoreApplication::processEvents();
        QVERIFY(h->window->isVisible());
    }
    void closeAnywayEndsInTime() {
        fake->beginning.closed = true;
        openRename(make("a.jpg"));
        type("b");
        enter();
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("closeWhileWorking"), kWait);
        press("closeStop");
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
        QCOMPARE(fake->beginning.inside.load(), 1);     // the drive still hangs
        QElapsedTimer clock;
        clock.start();
        h.reset();
        QVERIFY2(clock.elapsed() < 30000, qPrintable(QString::number(clock.elapsed()))); // MutationService gives up after 5 seconds, and the drive hangs for 60
        QCOMPARE(fake->beginning.inside.load(), 1);
        fake->beginning.open();                         // the worker that was left behind ends without the window
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(file("b.jpg")) && !QFile::exists(file("a.jpg")), kWait);
    }
};

QTEST_MAIN(OperationJournalUiTests)
#include "operation_journal_ui_tests.moc"
