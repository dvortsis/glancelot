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
    void invoke(QObject* target, const char* method, const QVariant& a, const QVariant& b = {}, const QVariant& c = {}) {
        QVERIFY(target);
        const bool ok = !b.isValid() ? QMetaObject::invokeMethod(target, method, Q_ARG(QVariant, a))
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
        deletes()->setProperty("noticeText", QString());
        QVERIFY(renames()->setProperty("folderNotice", QVariant::fromValue(nullptr)));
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
        const QString from = make("a.jpg");
        openRename(from);
        type("b");                                      // there is nothing to record before the name is another one
        QTRY_VERIFY_WITH_TIMEOUT(shown("renameUnrecorded"), kWait);
        const QString all = mutation_journal::unrecordedNotice() + ' ' + says;
        QCOMPARE(textIn(item("renameUnrecorded")), all);
        QVERIFY(object("renameDialog")->property("message").toString().endsWith(all)); // for a screen reader
        QVERIFY(!all.contains("undo", Qt::CaseInsensitive) && !all.contains("history", Qt::CaseInsensitive));
        QVERIFY(focused("renameField"));
        enter();                                        // the notice was on screen, so this is the answer to it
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
        openRename(make("a.jpg"));
        QVERIFY(!shown("renameUnrecorded"));
        type("b");
        enter();
        if (enterAgain) enter();                        // still the same double press: it is already running
        QTRY_VERIFY_WITH_TIMEOUT(shown("renameUnrecorded") && focused("renameCancel"), kWait);
        QCOMPARE(entriesIn(work), (QStringList{"a.jpg", "to"}));
        QCOMPARE(fake->asked.load(), 1);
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
        QCOMPARE(deletes()->property("noticeKind").toString(), QString("alert"));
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
        QVERIFY(QFile::remove(file("b.jpg")));
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        QCOMPARE(entriesIn(work), (QStringList{"b.jpg", "to"}));
        QCOMPARE(bytesOf(file("b.jpg")), QByteArray("mine"));
    }
    // Only the text says where the file is, so after Escape it comes back and stays, once no other dialog is open.
    void aRenameThatStoppedHalfwayComesBack_data() {
        QTest::addColumn<bool>("another");
        QTest::newRow("at once") << false;
        QTest::newRow("behind another dialog") << true;
    }
    void aRenameThatStoppedHalfwayComesBack() {
        QFETCH(bool, another);
        const Hook hook([](FaultPoint point, const QString& path, qint64) { return point == FaultPoint::BeforeRename && !path.contains("/.tmp_rename_"); });
        fake->beginning.closed = true;
        openRename(make("photo.jpg"));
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
        QCOMPARE(bytesOf(file(left)), QByteArray("mine"));
        escape();
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("renameDialog"), kWait);
        QCoreApplication::processEvents();
        QVERIFY(!isOpen("renameDialog"));
    }

    // ---- a new folder ----
    void aNewFolderAsksOnceForAReason() {
        fake->refuse("folder", false);
        openNewFolder();
        type("Trip");
        enter();
        QTRY_VERIFY_WITH_TIMEOUT(shown("newFolderUnrecorded") && focused("newFolderCancel"), kWait);
        QCOMPARE(textIn(item("newFolderUnrecorded")), mutation_journal::unrecordedText("folder"));
        QVERIFY(!shown("newFolderError") && item("newFolderConfirm")->isEnabled());
        QCOMPARE(entriesIn(work), QStringList{"to"});
        press("newFolderCancel");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("newFolderDialog"), kWait);
        openNewFolder();                                // the service would make "Trip" now, so the reason is still there
        QVERIFY(shown("newFolderUnrecorded"));
        type("Other");
        enter();                                        // another name, and the same reason on screen
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("newFolderDialog"), kWait);
        QCOMPARE(entriesIn(work), (QStringList{"Other", "to"}));
        QCOMPARE(fake->recorded.load(), 0);
        openNewFolder();
        QVERIFY(!shown("newFolderUnrecorded"));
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
        enter();
        QTRY_COMPARE_WITH_TIMEOUT(textIn(item("newFolderUnrecorded")), mutation_journal::unrecordedText("disk-full"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(focused("newFolderCancel"), kWait);
        QCOMPARE(entriesIn(work), QStringList{"to"});
    }
    void aNewFolderGoesOnAfterEscape_data() {
        QTest::addColumn<QString>("ends");
        for (const char* ends : {"done", "failed", "unrecorded"}) QTest::newRow(ends) << QString(ends);
    }
    void aNewFolderGoesOnAfterEscape() {
        QFETCH(QString, ends);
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
        if (ends == "unrecorded") fake->refuse("folder", false);
        fake->beginning.open();
        QTRY_VERIFY_WITH_TIMEOUT(idle(), kWait);
        QCOMPARE(fake->asked.load(), 1);
        QCOMPARE(QFileInfo(file("Trip")).isDir(), ends == "done");
        if (ends == "done") QCOMPARE(notice(), QString());
        else QTRY_VERIFY_WITH_TIMEOUT(notice().contains("Trip") && notice().contains("wasn't created"), kWait);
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
        const auto back = qScopeGuard([this] { transfers()->setProperty("progressDelay", 3600000); });
        if (slow) { fake->probing.closed = true; transfers()->setProperty("progressDelay", 1); }
        paste(make("a.jpg"), false);
        if (slow) {                                     // the dialog with "Checking" is open, and closes without having said it
            QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferConfirmation") && fake->probing.inside == 1, kWait);
            fake->probing.open();
        }
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(work + "/to/a.jpg") && idle(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->property("modalOpen").toBool(), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(notice(), mutation_journal::unrecordedText("disk-full"), kWait);
        QCOMPARE(fake->recorded.load(), 0);
        QVERIFY(QFile::exists(file("a.jpg")));
    }
    void aMoveAsksOncePerReason_data() { aheadOrNot(); }
    void aMoveAsksOncePerReason() {
        QFETCH(bool, ahead);
        const QString said = mutation_journal::unrecordedText("journal-full");
        fake->refuse("journal-full", ahead);
        paste(make("a.jpg"), true);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("transferConfirmation") && focused("transferCancel"), kWait);
        QVERIFY(shown("transferUnrecorded"));
        QCOMPARE(textIn(item("transferUnrecorded")), said);
        QVERIFY(object("transferConfirmation")->property("message").toString().startsWith(said));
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
        QCOMPARE(textIn(item("transferUnrecorded")), mutation_journal::unrecordedText("folder"));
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

    // ---- the trash ----
    void trashSaysWhyItCannotBeRecorded_data() {
        QTest::addColumn<bool>("ahead"); QTest::addColumn<int>("count");
        for (const bool ahead : {true, false}) for (const int count : {1, 2})
            QTest::addRow("%s, %d", ahead ? "known before the question" : "only when it starts", count) << ahead << count;
    }
    void trashSaysWhyItCannotBeRecorded() {
        QFETCH(bool, ahead); QFETCH(int, count);
        const QString said = mutation_journal::unrecordedText("folder");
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
    void trashThatStopsPartwaySaysWhy() {
        *fake->stopsPartway = true;
        askToTrash({make("a.jpg")});
        press("deleteConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("deleteResults"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(textIn(item("deleteFailures")).contains(mutation_journal::stoppedText()), kWait);
        QVERIFY(deletes()->property("needsAttention").toBool());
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
    // What failed before the question came up, and waited for the dialogs to close, is still said.
    void aFailureThatStillWaitsKeepsTheWindow() {
        fake->beginning.closed = true;
        openNewFolder();
        type("Trip");
        enter();
        QTRY_COMPARE_WITH_TIMEOUT(fake->beginning.inside.load(), 1, kWait);
        invoke(renames(), "tellLater", QString("An earlier one failed."), false);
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
        QVERIFY2(clock.elapsed() < 10000, qPrintable(QString::number(clock.elapsed()))); // MutationService gives up after 5 seconds
        QCOMPARE(fake->beginning.inside.load(), 1);
        fake->beginning.open();                         // the worker that was left behind ends without the window
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(file("b.jpg")) && !QFile::exists(file("a.jpg")), kWait);
    }
};

QTEST_MAIN(OperationJournalUiTests)
#include "operation_journal_ui_tests.moc"
