// B2-SLIM-B: the window for files kept after an interruption, through the shipped Main.qml. Most cases use a stand-in for the report
// service, so that every row and answer can be shown; the last one uses the real service on a real journal. One window for all cases.
#include "operation_journal_internal.hpp"   // first: it brings the journal's header and, on Windows, windows.h without min and max
#include "ui_test_support.hpp"
#include "copy_safety_test_support.hpp"
#include "mutation_journal.hpp"
#include "restart_report.hpp"
#include <QAccessible>
#include <QMetaMethod>
#include <QPointer>
#include <QSignalSpy>
#include <QTranslator>
#include <qpa/qwindowsysteminterface.h>
#include <memory>

using namespace glancelot;
using cstest::entriesIn;
using cstest::writeBytes;
namespace {
constexpr int kWait = 10000;
const QSize kLarge(1280, 800), kSmall(540, 360);
}

class FakeReport : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state MEMBER state NOTIFY keptChanged)
    Q_PROPERTY(QVariantList kept MEMBER kept NOTIFY keptChanged)
    Q_PROPERTY(int filesNotListed MEMBER filesNotListed NOTIFY keptChanged)
    Q_PROPERTY(int versionsNotListed MEMBER versionsNotListed NOTIFY keptChanged)
    Q_PROPERTY(QVariantList unclear MEMBER unclear NOTIFY keptChanged)
    Q_PROPERTY(bool empty READ empty NOTIFY keptChanged)
    Q_PROPERTY(bool busy MEMBER busy NOTIFY busyChanged)
public:
    QString state{"ready"};
    QVariantList kept, unclear;
    int filesNotListed{}, versionsNotListed{};
    bool busy{};
    int checks{}, looks{}, seen{};
    QStringList calls;
    quint64 last{};
    bool refuses{};
    bool empty() const { return kept.isEmpty() && unclear.isEmpty(); }

    Q_INVOKABLE void check() { ++checks; }
    Q_INVOKABLE void refresh() { ++looks; }
    Q_INVOKABLE void announcementShown() { ++seen; }
    Q_INVOKABLE quint64 putBack(const QString& operation, int index, const QString& path, const QString& state) { return called({"putBack", operation, QString::number(index), path, state}); }
    Q_INVOKABLE quint64 moveToTrash(const QString& operation, int index, const QString& path, const QString& state) { return called({"trash", operation, QString::number(index), path, state}); }
    Q_INVOKABLE quint64 dontShowAgain(const QString& mark) { return called({"dontShowAgain", mark}); }
    Q_INVOKABLE quint64 saveCopy(const QString& operation, int index, const QUrl& target) { return called({"saveCopy", operation, QString::number(index), target.toLocalFile()}); }
    Q_INVOKABLE quint64 discard(const QString& operation, int copies, int openCopies, bool acceptUnreadable) {
        return called({"discard", operation, QString::number(copies), QString::number(openCopies), acceptUnreadable ? "accepted" : "safe"});
    }
    Q_INVOKABLE quint64 showInFolder(const QString& path) { return called({"show", path}); }
    Q_INVOKABLE QUrl suggestedCopy(const QString& original, const QString&, const QString&) const { return QUrl::fromLocalFile(original); }

    void set(const QVariantList& rows) { kept = rows; emit keptChanged(); }
    void setState(const QString& now) { state = now; emit keptChanged(); }
    void answer(QVariantMap result) {
        result.insert("action", calls.last().section('|', 0, 0));
        emit finished(last, result);
    }
    void setBusy(bool on) { busy = on; emit busyChanged(); }
signals:
    void keptChanged();
    void busyChanged();
    void announced(const QVariantMap& report);
    void finished(quint64 id, const QVariantMap& result);
    void shown(quint64 id, bool opened);
    void journalFull();
private:
    quint64 called(const QStringList& what) { calls << what.join('|'); return refuses ? 0 : ++last; }
};

namespace {
QStringList heard;
// What a screen reader is told while this exists.
struct Announcements {
    QAccessible::UpdateHandler before;
    Announcements() {
        heard.clear();
        QAccessible::setActive(true);
        before = QAccessible::installUpdateHandler([](QAccessibleEvent* event) {
            if (event->type() == QAccessible::Announcement) heard << static_cast<QAccessibleAnnouncementEvent*>(event)->message();
        });
    }
    ~Announcements() { QAccessible::installUpdateHandler(before); QAccessible::setActive(false); }
};
// Every text is longer, as en_XA and many languages have it.
struct Longer : QTranslator {
    bool isEmpty() const override { return false; }
    QString translate(const char*, const char* source, const char*, int) const override {
        const QString text = QString::fromUtf8(source);
        return "[" + text + " " + QString(text.size() * 2 / 5, QChar(0x2022)) + "]";
    }
};
int operations = 0;
QVariantMap row(const QString& type, const QString& state, const QString& name, const QVariantMap& more = {}) {
    QVariantMap r{{"operation", QString::number(++operations, 16)}, {"index", 3}, {"type", type}, {"state", state}, {"name", name}, {"path", "/photos/.held-" + name},
                  {"original", "/photos/" + name}, {"canPutBack", type == "file" && state == "free"}, {"canTrash", type == "file" && state != "damaged"},
                  {"canSaveCopy", type == "copy"}, {"copies", type == "copy" ? 1 : 0}, {"seen", false}, {"mark", "mark of " + name}, {"kind", "move"}};
    if (type == "copy") r["path"] = QString();
    r["otherDrive"] = false;
    r["temporaries"] = type == "record" ? -1 : 0;
    r["temporary"] = QString();
    for (auto it = more.begin(); it != more.end(); ++it) r[it.key()] = it.value();
    if (!more.contains("openCopies")) r["openCopies"] = state == "done" ? 0 : r["copies"].toInt();
    return r;
}
QVariantMap interrupted(int kept, int unclear = 0) {
    const QVariantMap move{{"kind", "move"}, {"folder", "/photos"}, {"done", 37}, {"failed", 0}, {"notStarted", 61}, {"unknown", 2}, {"unreachable", 0}, {"unknownPaths", QStringList{"/photos/x.jpg", "/photos/y.jpg"}}};
    return {{"operations", QVariantList{move}}, {"operationsNotListed", 0}, {"restored", QVariantList{QVariantMap{{"name", "back.jpg"}, {"path", "/photos/back.jpg"}}}}, {"restoredNotListed", 0},
            {"kept", kept}, {"unclear", unclear}, {"versions", 0}};
}
QRectF sceneRect(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
}

class RestartReportUiTests : public QObject {
    Q_OBJECT
    QTemporaryDir config, files;
    std::unique_ptr<Harness> h;
    std::unique_ptr<FakeReport> fake;
    ulong now = 10'000'000;

    QObject* object(const char* name) const { return h->object(name); }
    QObject* flow() const { return object("restartReport")->property("item").value<QObject*>(); }
    QQuickItem* item(const QString& name) const { return h->window->findChild<QQuickItem*>(name); }
    bool isOpen(const char* dialog = "restartReportDialog") const { auto* found = object(dialog); return found && found->property("visible").toBool(); }
    bool opened(const char* dialog = "restartReportDialog") const { auto* found = object(dialog); return found && found->property("opened").toBool(); }
    bool shown(const QString& name) const { return item(name) && item(name)->isVisible(); }
    bool focused(const QString& name) const { return shown(name) && item(name)->hasActiveFocus(); }
    QString text(const char* name) const { return item(name) ? item(name)->property("text").toString() : QString(); }
    QQuickItem* list() const { return item("restartList"); }
    QQuickItem* current() const { return list()->property("currentItem").value<QQuickItem*>(); }
    // Whether the first entry stands at the top. By index, because originY is only an estimate while the entries have different heights.
    bool atTop() const {
        QQuickItem* first = nullptr;
        QMetaObject::invokeMethod(list(), "itemAtIndex", Q_RETURN_ARG(QQuickItem*, first), Q_ARG(int, 0));
        return first && qAbs(sceneRect(first).top() - sceneRect(list()).top()) < 1;
    }
    void settle() { // the layout, and what was put off until after it
        for (int frame = 0; frame < 3; ++frame) { QCoreApplication::processEvents(); (void)h->window->grabWindow(); }
    }
    QVariantMap currentRow() const {
        const QVariant data = current() ? current()->property("modelData") : QVariant();
        return (data.canConvert<QJSValue>() ? data.value<QJSValue>().toVariant() : data).toMap().value("row").toMap();
    }
    QString currentName() const { return currentRow().value("name").toString(); }
    QStringList buttons() const {
        QStringList all;
        for (const char* id : {"putBack", "show", "trash", "save", "hide", "discard"}) if (button(id)) all << id;
        return all;
    }
    QQuickItem* button(const QString& id) const {
        for (auto* each : namedAll(h->window, "restart-" + id)) if (each->isVisible()) return each;
        return nullptr;
    }
    // Everything that the list says, from the top.
    QStringList said() const {
        QStringList all;
        const QVariant data = flow()->property("entries");
        for (const QVariant& each : (data.canConvert<QJSValue>() ? data.value<QJSValue>().toVariant() : data).toList()) {
            const QVariantMap entry = each.toMap();
            all << (entry.contains("row") ? entry["row"].toMap()["name"].toString() : QStringList{entry["title"].toString(), entry["text"].toString()}.join(' ').trimmed());
        }
        return all;
    }
    QVariant ask(const char* function, const char* id) const {
        QVariant answer;
        QMetaObject::invokeMethod(h->window, function, Q_RETURN_ARG(QVariant, answer), Q_ARG(QVariant, QVariant(QString(id))));
        return answer;
    }
    void key(Qt::Key which) { QTest::keyClick(h->window, which); }
    void press(const QString& name) {
        QQuickItem* target = name.startsWith("restart-") ? button(name.mid(8)) : item(name);
        QVERIFY2(target && target->isVisible() && target->isEnabled(), qPrintable(name));
        target->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(h->window, Qt::Key_Space);
    }
    void tap(QPoint at) { // with a time of its own, as a real mouse sends it
        const QPointF global = h->window->mapToGlobal(at);
        QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::SynchronousDelivery>(h->window, now, at, global, Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress);
        QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::SynchronousDelivery>(h->window, now + 40, at, global, Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease);
    }
    bool inTree(QQuickWindow* window = nullptr) const { // has the folder tree the keyboard?
        for (QQuickItem* at = (window ? window : h->window)->activeFocusItem(); at; at = at->parentItem()) if (at->objectName() == "folderTree") return true;
        return false;
    }
    void openByCommand() {
        h->viewer.trigger("kept-files");
        QTRY_VERIFY_WITH_TIMEOUT(opened() && focused("restartClose"), kWait);
    }
    void openWith(const QVariantList& rows) { fake->set(rows); openByCommand(); }
    // As a person does it after an interruption: the notice, and its button.
    void openByNotice(const QVariantMap& found) {
        emit fake->announced(found);
        QTRY_VERIFY_WITH_TIMEOUT(shown("deleteNoticeOffer"), kWait);
        press("deleteNoticeOffer");
        QTRY_VERIFY_WITH_TIMEOUT(opened() && focused("restartClose"), kWait);
    }
    void endNotices() {
        QObject* notices = object("deleteFlow");
        QMetaObject::invokeMethod(notices, "withdrawNotice", Q_ARG(QVariant, QVariant(QString("interrupted"))));
        notices->setProperty("noticeText", QString());
        for (int i = 0; i < 10 && !text("deleteNotice").isEmpty(); ++i) QMetaObject::invokeMethod(notices, "closeNotice");
    }
    void closeAll() {
        for (int round = 0; round < 3; ++round) {
            for (auto* dialog : h->window->findChildren<QObject*>())
                if (dialog->inherits("QQuickDialog") && dialog->property("visible").toBool()) QMetaObject::invokeMethod(dialog, "close");
            QCoreApplication::processEvents();
        }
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
        h = std::make_unique<Harness>();
        QVERIFY(h->window);
        h->window->show();
    }
    void init() {
        h->window->showNormal();
        h->window->resize(kLarge);
        QVERIFY(activate(*h));
        fake = std::make_unique<FakeReport>();
        h->viewer.setRestartReport(fake.get());
        if (flow()) for (const char* flag : {"fullSaid", "waiting", "announcing", "telling", "offered"}) flow()->setProperty(flag, false); // as in a new session
    }
    void cleanup() {
        closeAll();
        if (flow()) for (const char* flag : {"waiting", "telling"}) flow()->setProperty(flag, false);
        if (flow()) flow()->setProperty("pending", 0);
        endNotices();
        if (flag(*h, "combinedMode")) h->viewer.trigger("view-preview");
        h->viewer.setProperty("largeTargets", false);
        h->viewer.setRestartReport(nullptr);
        h->viewer.setProperty("textScale", 1.0);
        fake.reset();
    }
    void cleanupTestCase() { h.reset(); }

    // Until something is to be shown, the window isn't even loaded. This one runs first.
    void theWindowLoadsOnlyWhenItIsNeeded() {
        QVERIFY(object("restartReport") && !flow());
        openWith({row("file", "free", "a.jpg")});
        QVERIFY(flow());
    }
    void theStandInHasWhatTheRealServiceHas() {
        const QMetaObject &real = RestartReport::staticMetaObject, &ours = FakeReport::staticMetaObject;
        for (int i = ours.propertyOffset(); i < ours.propertyCount(); ++i) {
            const int at = real.indexOfProperty(ours.property(i).name());
            QVERIFY2(at >= 0, ours.property(i).name());
            QCOMPARE(QByteArray(real.property(at).typeName()), QByteArray(ours.property(i).typeName()));
        }
        for (int i = ours.methodOffset(); i < ours.methodCount(); ++i)
            QVERIFY2(real.indexOfMethod(ours.method(i).methodSignature()) >= 0, ours.method(i).methodSignature());
    }
    void theCommandIsOffOnlyWhenNothingIsKept_data() {
        QTest::addColumn<QString>("state"); QTest::addColumn<int>("rows"); QTest::addColumn<bool>("on");
        QTest::newRow("nothing kept") << "ready" << 0 << false;
        QTest::newRow("a file is kept") << "ready" << 1 << true;
        QTest::newRow("a result is unclear") << "ready" << 2 << true;
        QTest::newRow("something couldn't be read") << "partly" << 0 << true;
        QTest::newRow("not checked yet") << "unchecked" << 0 << true;
        QTest::newRow("can't be read") << "unavailable" << 0 << true;
        QTest::newRow("no service") << "" << 0 << false;
    }
    void theCommandIsOffOnlyWhenNothingIsKept() {
        QFETCH(QString, state); QFETCH(int, rows); QFETCH(bool, on);
        if (state.isEmpty()) h->viewer.setRestartReport(nullptr);
        fake->state = state;
        if (rows == 2) fake->unclear = {row("unclear", "", "a.jpg")};
        fake->set(rows == 1 ? QVariantList{row("file", "free", "a.jpg")} : QVariantList{});
        QCOMPARE(ask("routeAllows", "kept-files").toBool(), on);
        QCOMPARE(ask("routeBlockedReason", "kept-files").toString(), on ? QString() : QString("There are no kept files."));
        QVERIFY(h->viewer.bindingFor("kept-files").isEmpty());
        h->viewer.trigger("kept-files"); // whatever asks for it, nothing may go wrong
        QCoreApplication::processEvents();
        if (state.isEmpty()) QVERIFY(!isOpen());
    }
    void keysDoNothingBehindTheWindow() {
        const QString shortcut = h->viewer.bindingFor("grid");
        QCOMPARE(shortcut, QString("G"));
        const bool before = flag(*h, "gridMode");
        openWith({row("file", "free", "a.jpg")});
        QVERIFY(flag(*h, "modalOpen"));
        key(Qt::Key_G);
        QCoreApplication::processEvents();
        QCOMPARE(flag(*h, "gridMode"), before);
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
        focusCanvas(*h);
        key(Qt::Key_G);                                 // the same key works without the window
        QTRY_COMPARE_WITH_TIMEOUT(flag(*h, "gridMode"), !before, kWait);
        h->viewer.trigger("grid");
        QTRY_COMPARE_WITH_TIMEOUT(flag(*h, "gridMode"), before, kWait);
    }
    void itSaysThatItIsChecking() {
        fake->setState("unchecked");
        fake->setBusy(true);
        openByCommand();
        QCOMPARE(fake->checks, 1);                      // opening it is how the person asks for the check in safe mode
        QTRY_COMPARE_WITH_TIMEOUT(text("restartStatusText"), QString("Checking what was kept…"), kWait);
        QVERIFY(shown("restartStatus") && item("restartClose")->isEnabled());
        fake->state = "ready";
        fake->set({row("file", "free", "a.jpg")});
        fake->setBusy(false);
        QTRY_VERIFY_WITH_TIMEOUT(!shown("restartStatus") && currentName() == "a.jpg", kWait);
        QVERIFY(focused("restartClose"));               // the list doesn't take the focus away
        QCOMPARE(fake->seen, 0);
    }
    void itCanBeClosedWhileADriveHangs() {
        openWith({row("file", "free", "a.jpg")});
        press("restart-putBack");
        fake->setBusy(true);
        QTRY_VERIFY_WITH_TIMEOUT(shown("restartStatus"), kWait);
        QVERIFY2(text("restartStatusText").contains("You can close this window"), qPrintable(text("restartStatusText")));
        QVERIFY(!button("putBack")->isEnabled() && item("restartClose")->isEnabled());
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
        fake->answer({{"ok", false}, {"code", "unwritable"}}); // the answer is still said
        QTRY_VERIFY_WITH_TIMEOUT(text("deleteNotice").contains("can't be written to"), kWait);
        QVERIFY2(text("deleteNotice").startsWith("“a.jpg” wasn't put back."), qPrintable(text("deleteNotice"))); // which file, and what was asked for
        QVERIFY(shown("deleteNoticeClose"));            // and it stays until it is closed
        // "Waiting" ends with what it waited for, also when the service is another one by then.
        auto next = std::make_unique<FakeReport>();
        next->kept = fake->kept;
        h->viewer.setRestartReport(next.get());
        fake = std::move(next);
        openByCommand();
        QVERIFY(!shown("restartStatus"));
    }
    void theListCannotBeRead() {
        fake->setState("unavailable");
        openByCommand();
        QVERIFY2(said().join('|').contains("folder with Glancelot's settings can't be used"), qPrintable(said().join('|')));
        QCOMPARE(fake->checks, 1);
        press("restartCheckAgain");
        QCOMPARE(fake->checks, 2);
    }

    void aListThatMayLackSomethingSaysSo() {
        fake->state = "partly";
        fake->set({});
        openByCommand();
        QVERIFY2(said().join('|').contains("couldn't be read just now"), qPrintable(said().join('|')));
        QVERIFY(!said().join('|').contains("There are no kept files"));
        QCOMPARE(fake->looks, 1);                       // it looks again, and doesn't start another check
        QCOMPARE(fake->checks, 0);
    }
    void whatIsSaidAfterTheWindowClosed_data() {
        QTest::addColumn<QVariantMap>("kept"); QTest::addColumn<QString>("action"); QTest::addColumn<QVariantMap>("result"); QTest::addColumn<QString>("says");
        QTest::addColumn<QString>("kind"); QTest::addColumn<bool>("stays");
        const QVariantMap file = row("file", "free", "a.jpg"), away = row("record", "away", "a.jpg");
        QTest::newRow("trashed") << file << "trash" << QVariantMap{{"ok", true}, {"code", "ok"}} << "“a.jpg” was moved to the" << "success" << false;
        QTest::newRow("not trashed") << file << "trash" << QVariantMap{{"ok", false}, {"code", "busy"}} << "“a.jpg” wasn't moved to the" << "alert" << true;
        QTest::newRow("no trash there") << file << "trash" << QVariantMap{{"ok", false}, {"code", "notTrashed"}} << "“a.jpg” couldn't be moved to the" << "alert" << true;
        QTest::newRow("a path too long for the trash") << file << "trash" << QVariantMap{{"ok", false}, {"code", "notTrashed"}, {"reason", "pathTooLong"}} << "“a.jpg” stays where it is, because its path" << "alert" << true;
        QTest::newRow("back, but not finished") << file << "putBack" << QVariantMap{{"ok", false}, {"code", "unconfirmed"}} << "“a.jpg” has its own name again, but" << "warning" << true;
        QTest::newRow("won't come up") << away << "hide" << QVariantMap{{"ok", true}, {"code", "ok"}} << "“a.jpg” won't come up by itself while" << "success" << false;
        const QVariantMap copy = row("copy", "open", "a.xmp");
        QTest::newRow("no copy saved") << copy << "save" << QVariantMap{{"ok", false}, {"code", "unwritable"}, {"verified", false}} << "No copy of “a.xmp” was saved." << "alert" << true;
        QTest::newRow("a copy saved, not confirmed") << copy << "save" << QVariantMap{{"ok", true}, {"code", "ok"}, {"verified", false}, {"path", "b.xmp"}} << "A copy was saved as “b.xmp”, but" << "warning" << true;
    }
    void whatIsSaidAfterTheWindowClosed() {
        QFETCH(QVariantMap, kept); QFETCH(QString, action); QFETCH(QVariantMap, result); QFETCH(QString, says); QFETCH(QString, kind); QFETCH(bool, stays);
        openWith({kept});
        QTRY_VERIFY_WITH_TIMEOUT(button(action), kWait);
        if (action == "save") {                         // as after the file dialog
            QVERIFY(flow()->setProperty("saving", kept));
            QVERIFY(QMetaObject::invokeMethod(flow(), "saveTo", Q_ARG(QVariant, QUrl::fromLocalFile(files.filePath("b.xmp")))));
        } else press("restart-" + action);
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
        fake->answer(result);
        QTRY_VERIFY2_WITH_TIMEOUT(text("deleteNotice").startsWith(says), qPrintable(text("deleteNotice")), kWait);
        QCOMPARE(object("deleteFlow")->property("shownKind").toString(), kind);
        QCOMPARE(shown("deleteNoticeClose"), stays);
    }

    // ---- what the check at the start found ----
    void whatIsLeftIsSaidInANotice_data() {
        QTest::addColumn<int>("kept"); QTest::addColumn<int>("unclear"); QTest::addColumn<QString>("says");
        QTest::newRow("one file") << 1 << 0 << "An interruption left something that needs a look.";
        QTest::newRow("files") << 3 << 0 << "An interruption left 3 things that need a look.";
        QTest::newRow("one change") << 0 << 1 << "An interruption left a change with an unclear result.";
        QTest::newRow("changes") << 0 << 2 << "An interruption left 2 changes with an unclear result.";
        QTest::newRow("both") << 3 << 2 << "An interruption left 5 things that need a look.";
    }
    // Nobody is stopped in front of the first photo, and no key that was meant for it ends the message.
    void whatIsLeftIsSaidInANotice() {
        QFETCH(int, kept); QFETCH(int, unclear); QFETCH(QString, says);
        fake->set({row("file", "free", "a.jpg")});
        focusCanvas(*h);
        QQuickItem* const before = h->window->activeFocusItem();
        const Announcements listening;
        emit fake->announced(interrupted(kept, unclear));
        QTRY_COMPARE_WITH_TIMEOUT(text("deleteNotice"), says, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(heard.contains(says), kWait);
        QVERIFY(shown("deleteNoticeOffer") && shown("deleteNoticeClose"));
        QCOMPARE(item("deleteNoticeOffer")->property("text").toString(), QString("Show"));
        QVERIFY(!isOpen() && h->window->activeFocusItem() == before);
        for (const Qt::Key each : {Qt::Key_Escape, Qt::Key_Return, Qt::Key_Space}) key(each);
        QVERIFY(QMetaObject::invokeMethod(object("deleteFlow"), "showNotice", Q_ARG(QVariant, QString("A short one.")), Q_ARG(QVariant, QString("info"))));
        QVERIFY(!shown("deleteNoticeOffer"));           // the button belongs to the other text
        object("deleteFlow")->setProperty("noticeText", QString());
        QCOMPARE(text("deleteNotice"), says);
        QVERIFY(shown("deleteNoticeOffer") && !isOpen());
        QCOMPARE(fake->seen, 0);
        press("deleteNoticeOffer");
        QTRY_VERIFY_WITH_TIMEOUT(opened() && focused("restartClose"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(fake->seen, 1, kWait);
        QCOMPARE(text("deleteNotice"), QString());
        QVERIFY(said().join('|').contains("37 done"));
        QVERIFY(said().value(0).contains("the command “Show files kept after an interruption”"));
    }
    void closingTheNoticeCountsAsSeen_data() {
        QTest::addColumn<QString>("from"); QTest::addColumn<int>("which");
        QTest::newRow("its button") << "deleteNoticeClose" << int(Qt::Key_Space);
        QTest::newRow("Escape on it") << "deleteNoticeClose" << int(Qt::Key_Escape);
        QTest::newRow("Escape on Show") << "deleteNoticeOffer" << int(Qt::Key_Escape);
    }
    void closingTheNoticeCountsAsSeen() {
        QFETCH(QString, from); QFETCH(int, which);
        fake->set({row("file", "free", "a.jpg")});
        emit fake->announced(interrupted(1));
        QTRY_VERIFY_WITH_TIMEOUT(shown(from), kWait);
        item(from)->forceActiveFocus(Qt::TabFocusReason);
        key(Qt::Key(which));
        QTRY_COMPARE_WITH_TIMEOUT(text("deleteNotice"), QString(), kWait);
        QCOMPARE(fake->seen, 1);
        QVERIFY(!isOpen());
        openByCommand();                                // it is in the list all the same
        QCOMPARE(currentName(), QString("a.jpg"));
        QCOMPARE(fake->seen, 1);
    }
    void theCommandTakesTheNoticeAway() {
        fake->set({row("file", "free", "a.jpg")});
        emit fake->announced(interrupted(1));
        QTRY_VERIFY_WITH_TIMEOUT(shown("deleteNoticeOffer"), kWait);
        openByCommand();
        QTRY_COMPARE_WITH_TIMEOUT(fake->seen, 1, kWait);
        QCOMPARE(text("deleteNotice"), QString());
        QVERIFY(said().join('|').contains("37 done"));
    }
    void nothingLeftIsSaidOnce_data() {
        QTest::addColumn<QVariantMap>("found"); QTest::addColumn<QString>("says");
        const auto change = [](int done, int open, int unknown = 0, bool withFolders = false) {
            return QVariantMap{{"kind", "move"}, {"folder", "/photos"}, {"done", done}, {"failed", 0}, {"notStarted", open}, {"unknown", unknown}, {"unreachable", 0},
                               {"unknownPaths", QStringList()}, {"withFolders", withFolders}};
        };
        const auto report = [](const QVariantList& operations, const QStringList& back, int more = 0) {
            QVariantList restored;
            for (const QString& name : back) restored << QVariantMap{{"name", name}, {"path", "/photos/" + name}};
            return QVariantMap{{"operations", operations}, {"operationsNotListed", more}, {"restored", restored}, {"restoredNotListed", 0}, {"kept", 0}, {"unclear", 0}, {"versions", 2}};
        };
        QTest::newRow("all done") << report({change(4, 0)}, {}) << "A change to your files was cut short, but everything was done.";
        QTest::newRow("in part") << report({change(37, 61)}, {}) << "A change to your files was cut short. Done: 37. Not done: 61.";
        QTest::newRow("a folder, in part") << report({change(1, 1000, 0, true)}, {}) << "A change to your files was cut short. Done: 1. Some of it may not have been done.";
        QTest::newRow("a folder, nothing yet") << report({change(0, 5, 0, true)}, {}) << "A change to your files was cut short. Done: 0. Not done: 5.";
        QTest::newRow("a folder, all done") << report({change(4, 0, 0, true)}, {}) << "A change to your files was cut short, but everything was done.";
        QTest::newRow("not all is known") << report({change(3, 0, 2)}, {}) << "A change to your files was cut short.";
        QTest::newRow("very many") << report({change(1, 1)}, {}, 7) << "Several changes to your files were cut short.";
        QTest::newRow("a file is back") << report({}, {"a.jpg"}) << "“a.jpg” has its own name again after an interruption.";
        QTest::newRow("files are back") << report({}, {"a.jpg", "b.jpg"}) << "Files that have their own names again after an interruption: 2.";
    }
    void nothingLeftIsSaidOnce() {
        QFETCH(QVariantMap, found); QFETCH(QString, says);
        emit fake->announced(found);
        QTRY_COMPARE_WITH_TIMEOUT(text("deleteNotice"), says, kWait);
        QVERIFY(!shown("deleteNoticeOffer") && !shown("deleteNoticeClose") && !isOpen()); // an ordinary one, which goes by itself
        QCOMPARE(fake->seen, 1);
    }
    // Nobody sees an .xmp file in the grid. So both names and the place are said until the person closes the notice, and a button shows the file.
    void ratingsThatStayedBehind_data() {
        QTest::addColumn<QVariantMap>("change"); QTest::addColumn<QString>("says");
        const auto apart = [](const QString& photo, const QString& photoFolder, const QStringList& ratings) {
            return QVariantMap{{"photo", photo}, {"photoFolder", photoFolder}, {"ratings", ratings}, {"folder", "/photos"}, {"path", "/photos/" + ratings.at(0)}};
        };
        const auto change = [](const QString& kind, int done, int open, const QVariantList& rows, int more = 0) {
            return QVariantMap{{"kind", kind}, {"folder", "/photos"}, {"done", done}, {"failed", 0}, {"notStarted", open}, {"unknown", 0}, {"unreachable", 0},
                               {"unknownPaths", QStringList()}, {"withFolders", false}, {"apart", rows}, {"apartNotListed", more}};
        };
        const QString cut = "A change to your files was cut short. ";
        QTest::newRow("a rename") << change("rename", 1, 1, {apart("b.jpg", "/photos", {"a.xmp"})})
            << cut + QStringLiteral("“b.jpg” has its new name, but its ratings are still in “a.xmp”. Both are in /photos.");
        QTest::newRow("a rename, both styles") << change("rename", 1, 2, {apart("b.jpg", "/photos", {"a.jpg.xmp", "a.xmp"})})
            << cut + QStringLiteral("“b.jpg” has its new name, but its ratings are still in “a.jpg.xmp”, “a.xmp”. Both are in /photos.");
        QTest::newRow("a move") << change("move", 37, 61, {apart("b.jpg", "/there", {"b.xmp"})})
            << cut + QStringLiteral("Done: 37. Not done: 61. “b.jpg” was moved to /there, but its ratings are still in “b.xmp”, in /photos.");
        QTest::newRow("a move, two photos") << change("move", 37, 61, {apart("b.jpg", "/there", {"b.xmp"}), apart("c.jpg", "/there", {"c.xmp"})})
            << cut + QStringLiteral("Done: 37. Not done: 61. “b.jpg” was moved to /there, but its ratings are still in “b.xmp”, in /photos. The same happened to 1 more photo.");
        QTest::newRow("a move, many photos") << change("move", 37, 61, {apart("b.jpg", "/there", {"b.xmp"})}, 4)
            << cut + QStringLiteral("Done: 37. Not done: 61. “b.jpg” was moved to /there, but its ratings are still in “b.xmp”, in /photos. The same happened to 4 more photos.");
    }
    void ratingsThatStayedBehind() {
        QFETCH(QVariantMap, change); QFETCH(QString, says);
        const QVariantMap first = change["apart"].toList().at(0).toMap();
        const QString name = first["ratings"].toStringList().at(0);
        QVariantMap found{{"operations", QVariantList{change}}, {"operationsNotListed", 0}, {"restored", QVariantList()}, {"restoredNotListed", 0}, {"kept", 0}, {"unclear", 0}, {"versions", 0}};
        emit fake->announced(found);
        QTRY_COMPARE_WITH_TIMEOUT(text("deleteNotice"), says, kWait);
        QVERIFY(shown("deleteNoticeOffer") && shown("deleteNoticeClose") && !isOpen());
        QCOMPARE(fake->seen, 0);
        press("deleteNoticeOffer"); if (QTest::currentTestFailed()) return;
        QCOMPARE(fake->calls, QStringList{"show|/photos/" + name});
        QCOMPARE(text("deleteNotice"), says);           // still there, to be read beside the folder
        emit fake->shown(fake->last, false);
        QTRY_COMPARE_WITH_TIMEOUT(text("deleteNotice"), QStringLiteral("“%1” couldn't be shown. It may be gone, or its folder can't be opened.").arg(name), kWait);
        QMetaObject::invokeMethod(object("deleteFlow"), "closeNotice");
        QTRY_COMPARE_WITH_TIMEOUT(text("deleteNotice"), says, kWait);
        press("deleteNoticeClose"); if (QTest::currentTestFailed()) return;
        QTRY_COMPARE_WITH_TIMEOUT(text("deleteNotice"), QString(), kWait);
        QCOMPARE(fake->seen, 1);
        // With something that is kept there are two notices, and the window says it as well.
        fake->set({row("file", "free", "x.jpg")});
        found["kept"] = 1;
        emit fake->announced(found);
        const QString only = says.mid(says.indexOf(QStringLiteral("“")));
        QTRY_COMPARE_WITH_TIMEOUT(text("deleteNotice"), only, kWait);
        QMetaObject::invokeMethod(object("deleteFlow"), "closeNotice");
        QTRY_COMPARE_WITH_TIMEOUT(text("deleteNotice"), QString("An interruption left something that needs a look."), kWait);
        QCOMPARE(fake->seen, 1);                        // the other one hasn't been closed
        press("deleteNoticeOffer"); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(opened(), kWait);
        QVERIFY2(said().join('|').contains(only), qPrintable(said().join('|')));
    }
    // The number that was recorded for a folder counts everything in it, so the window doesn't name it either.
    void aFolderThatWasDoneInPart() {
        fake->set({row("file", "free", "a.jpg")});
        QVariantMap found = interrupted(1);
        found["operations"] = QVariantList{QVariantMap{{"kind", "move"}, {"folder", "/photos"}, {"done", 1}, {"failed", 0}, {"notStarted", 1000}, {"unknown", 0}, {"unreachable", 0},
                                                       {"unknownPaths", QStringList()}, {"withFolders", true}}};
        found["restored"] = QVariantList();             // so many are back that none of them is named
        found["restoredNotListed"] = 5;
        openByNotice(found);
        const QString all = said().join('|');
        QVERIFY2(all.contains("Interrupted: 1 done") && all.contains("Some of it may not have been done."), qPrintable(all));
        QVERIFY2(!all.contains("not started") && !all.contains("Everything was done"), qPrintable(all));
        QVERIFY2(all.contains("Files that have their own names again after an interruption: 5."), qPrintable(all));
    }
    // Another notice that stays, before or after this one. The keyboard is always on a button that is there.
    void escapeGoesOnToTheNextNotice_data() {
        QTest::addColumn<bool>("first");
        QTest::newRow("this one comes first") << true;
        QTest::newRow("the other one comes first") << false;
    }
    void escapeGoesOnToTheNextNotice() {
        QFETCH(bool, first);
        fake->set({row("file", "free", "a.jpg")});
        const QString ours = "An interruption left something that needs a look.", other = "Something else.";
        const auto keep = [&] { return QMetaObject::invokeMethod(object("deleteFlow"), "keepNotice", Q_ARG(QVariant, other), Q_ARG(QVariant, QString("alert"))); };
        if (!first) QVERIFY(keep());
        emit fake->announced(interrupted(1));
        QTRY_VERIFY_WITH_TIMEOUT(flow() && flow()->property("offered").toBool(), kWait);
        if (first) QVERIFY(keep());
        QCOMPARE(text("deleteNotice"), first ? ours : other);
        QCOMPARE(shown("deleteNoticeOffer"), first);
        item(first ? "deleteNoticeOffer" : "deleteNoticeClose")->forceActiveFocus(Qt::TabFocusReason);
        key(Qt::Key_Escape);
        QCOMPARE(text("deleteNotice"), first ? other : ours);
        QCoreApplication::processEvents();
        QVERIFY(focused("deleteNoticeClose"));
        QCOMPARE(shown("deleteNoticeOffer"), !first);
        QCOMPARE(fake->seen, first ? 1 : 0);
        key(Qt::Key_Space);
        QTRY_COMPARE_WITH_TIMEOUT(text("deleteNotice"), QString(), kWait);
        QCOMPARE(fake->seen, 1);
    }
    // In the Both view Tab goes from the photo to "Show", to the button that closes the notice, and on to the grid.
    void tabGoesThroughTheNotice() {
        fake->set({row("file", "free", "a.jpg")});
        h->viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "combinedMode"), kWait);
        QCoreApplication::processEvents();              // the view takes the focus a little later
        emit fake->announced(interrupted(1));
        QTRY_VERIFY_WITH_TIMEOUT(shown("deleteNoticeOffer"), kWait);
        QObject* notices = object("deleteFlow");
        QVERIFY(QMetaObject::invokeMethod(notices, "focusNotice", Q_ARG(QVariant, int(Qt::TabFocusReason))));
        QVERIFY(focused("deleteNoticeOffer"));
        key(Qt::Key_Tab);
        QVERIFY(focused("deleteNoticeClose"));
        QTest::keyClick(h->window, Qt::Key_Backtab, Qt::ShiftModifier);
        QVERIFY(focused("deleteNoticeOffer"));
        QTest::keyClick(h->window, Qt::Key_Backtab, Qt::ShiftModifier);
        QTRY_VERIFY_WITH_TIMEOUT(!focused("deleteNoticeOffer") && !focused("deleteNoticeClose"), kWait);
        QVERIFY(QMetaObject::invokeMethod(notices, "focusNotice", Q_ARG(QVariant, int(Qt::BacktabFocusReason))));
        QVERIFY(focused("deleteNoticeClose"));
        QCOMPARE(fake->seen, 0);
    }
    void itWaitsForAnotherDialog() {
        fake->set({row("file", "free", "a.jpg")});
        QObject* renames = object("renameFlow");
        QVERIFY(writeBytes(files.filePath("some.jpg"), "mine"));
        QVERIFY(QMetaObject::invokeMethod(renames, "openRename", Q_ARG(QVariant, files.filePath("some.jpg"))));
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("renameDialog"), kWait);
        emit fake->announced(interrupted(1));
        QCoreApplication::processEvents();
        QVERIFY(!isOpen() && isOpen("renameDialog"));
        QCOMPARE(text("deleteNotice"), QString());
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(shown("deleteNoticeOffer") && !isOpen("renameDialog"), kWait);
        QCOMPARE(fake->seen, 0);
    }
    void aMinimizedWindowHasShownNothing() {
        h->window->showMinimized();
        QTRY_COMPARE_WITH_TIMEOUT(h->window->visibility(), QWindow::Minimized, kWait);
        fake->set({row("file", "free", "a.jpg")});
        emit fake->announced(interrupted(1));
        QCoreApplication::processEvents();
        QCOMPARE(text("deleteNotice"), QString());
        QCOMPARE(fake->seen, 0);
        h->window->showNormal();
        QTRY_VERIFY_WITH_TIMEOUT(shown("deleteNoticeOffer"), kWait);
        QCOMPARE(fake->seen, 0);
    }
    void filesComeFirst() {
        const QVariantMap version = row("copy", "done", "old.xmp"), lost = row("file", "occupied", "lost.jpg"), last = row("copy", "open", "last.xmp");
        fake->unclear = {row("unclear", "", "gone.jpg")};
        fake->filesNotListed = 1200;
        fake->versionsNotListed = 7;
        fake->set({lost, last, version});
        QVariantMap found = interrupted(2, 1);
        found["restoredNotListed"] = 5;
        openByNotice(found);
        const QStringList all = said();
        const auto at = [&](const QString& what) { for (int i = 0; i < all.size(); ++i) if (all[i].contains(what)) return i; return -1; };
        QVERIFY2(at("cut short") == 0, qPrintable(all.join('\n')));
        QVERIFY(at("lost.jpg") > 0 && at("last.xmp") > at("lost.jpg"));
        QVERIFY(at(QLocale().toString(1200) + " more") > at("last.xmp"));       // what isn't listed is counted
        QVERIFY(at("back.jpg") > at("last.xmp"));
        QVERIFY(at("and 5 more") == at("back.jpg") + 1);
        QVERIFY(at("37 done, 61 not started, 2 unknown") > at("back.jpg"));
        QVERIFY(all[at("37 done")].contains("y.jpg"));
        QVERIFY(at("gone.jpg") > at("37 done"));
        QVERIFY(at("old.xmp") > at("gone.jpg"));
        QVERIFY(at("aren't listed here: 7") > at("old.xmp"));
        for (const char* never : {"undo", "history"}) QVERIFY(!all.join(' ').contains(never, Qt::CaseInsensitive));
        QCOMPARE(currentName(), QString("lost.jpg"));
        // The second time, by the command, there is only what is still kept.
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
        openByCommand();
        QVERIFY(!said().join('|').contains("37 done"));
        QCOMPARE(fake->seen, 1);
    }
    void aFullJournalOpensItOnce() {
        fake->set({row("file", "free", "a.jpg")});
        emit fake->journalFull();
        QTRY_VERIFY_WITH_TIMEOUT(opened(), kWait);
        QVERIFY2(said().value(0).startsWith("A change couldn't be recorded, because Glancelot's list of interrupted changes is full."), qPrintable(said().value(0)));
        QVERIFY(said().value(0).endsWith("Deal with some of these to make room."));
        fake->set({row("record", "away", "b.jpg")});    // nothing here can make room by itself
        QTRY_VERIFY2_WITH_TIMEOUT(said().value(0).endsWith("Connecting their drives may make room."), qPrintable(said().value(0)), kWait);
        fake->set({});
        QTRY_VERIFY2_WITH_TIMEOUT(said().value(0).endsWith("There is room again now."), qPrintable(said().value(0)), kWait);
        QVERIFY(!said().value(0).contains("Deal with some"));
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
        emit fake->journalFull();
        QCoreApplication::processEvents();
        QVERIFY(!isOpen());
    }

    void aFullJournalWaitsForAnOpenMenu() {
        fake->set({row("file", "free", "a.jpg")});
        QObject* menu = object("canvasContextMenu");
        QVERIFY(menu && QMetaObject::invokeMethod(h->window, "openCanvasMenu", Q_ARG(QVariant, 80), Q_ARG(QVariant, 80)));
        QTRY_VERIFY_WITH_TIMEOUT(menu->property("opened").toBool(), kWait);
        emit fake->journalFull();
        QCoreApplication::processEvents();
        QVERIFY(!isOpen() && menu->property("visible").toBool());
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(opened() && !menu->property("visible").toBool(), kWait);
    }

    // ---- the rows ----
    void eachRowOffersWhatIsPossible_data() {
        QTest::addColumn<QVariantMap>("kept"); QTest::addColumn<QStringList>("offers");
        QTest::newRow("name is free") << row("file", "free", "a.jpg") << QStringList{"putBack", "show", "trash"};
        QTest::newRow("name is taken") << row("file", "occupied", "a.jpg") << QStringList{"show", "trash"};
        QTest::newRow("another file") << row("file", "changed", "a.jpg") << QStringList{"show", "trash"};
        QTest::newRow("damaged record of a file") << row("file", "damaged", "a.jpg") << QStringList{"show"};
        QTest::newRow("unfinished copy") << row("partial", "", "a.jpg") << QStringList{"show"};
        QTest::newRow("last copy") << row("copy", "open", "a.xmp") << QStringList{"save", "discard"};
        QTest::newRow("earlier version") << row("copy", "done", "a.xmp") << QStringList{"save", "discard"};
        QTest::newRow("damaged record") << row("record", "damaged", "") << QStringList{"discard"};
        QTest::newRow("drive is away") << row("record", "away", "a.jpg") << QStringList{"hide"};
        QTest::newRow("drive is away, seen") << row("record", "away", "a.jpg", {{"seen", true}}) << QStringList{};
        QTest::newRow("another drive is there") << row("record", "away", "a.jpg", {{"otherDrive", true}}) << QStringList{"hide"};
        QTest::newRow("copies not known") << row("copy", "open", "a.xmp", {{"copies", -1}}) << QStringList{"save"};
        QTest::newRow("damaged record, copies not known") << row("record", "damaged", "", {{"copies", -1}}) << QStringList{};
        QTest::newRow("in use") << row("record", "busy", "") << QStringList{};
        QTest::newRow("unclear") << row("unclear", "", "a.jpg") << QStringList{"discard"};
        QTest::newRow("unclear, not checked") << row("unclear", "later", "a.jpg") << QStringList{};
    }
    void eachRowOffersWhatIsPossible() {
        QFETCH(QVariantMap, kept); QFETCH(QStringList, offers);
        const bool unclear = kept["type"] == "unclear";
        if (unclear) fake->unclear = {kept};
        openWith(unclear ? QVariantList{} : QVariantList{kept});
        QTRY_COMPARE_WITH_TIMEOUT(buttons(), offers, kWait);
        auto* spoken = QAccessible::queryAccessibleInterface(current());
        QVERIFY(spoken);
        const QString name = spoken->text(QAccessible::Name);
        QVERIFY2(name.contains(kept["name"].toString().isEmpty() ? QString("without a file name") : kept["name"].toString()), qPrintable(name));
        QVERIFY(!name.contains("undefined") && name.size() > 20);
        if (kept["state"] == "away") { // no promise about later
            QVERIFY(name.contains(kept["otherDrive"].toBool() ? "The drive has to be back as it was." : "can't be checked right now"));
            QVERIFY(!name.contains("when", Qt::CaseInsensitive) && !name.contains("later", Qt::CaseInsensitive));
        }
#ifndef Q_OS_WIN
        if (kept["type"] == "partial") QVERIFY(name.contains("starts with a dot"));  // most file managers hide it
#endif
    }
    // Discard takes the whole record, so it isn't offered while another row shows that the record is needed.
    void discardIsNotOfferedWhileTheRecordIsNeeded() {
        const QVariantMap file = row("file", "free", "a.jpg");
        openWith({file, row("copy", "open", "a.xmp", {{"operation", file["operation"]}})});
        list()->forceActiveFocus(Qt::TabFocusReason);
        key(Qt::Key_Down);
        QTRY_COMPARE_WITH_TIMEOUT(currentName(), QString("a.xmp"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(buttons(), QStringList{"save"}, kWait);
    }
    void discardWaitsWithTheRestOfItsChange() {
        const QVariantMap version = row("copy", "done", "a.xmp");
        fake->unclear = {row("unclear", "later", "b.jpg", {{"operation", version["operation"]}})};
        openWith({version});
        list()->forceActiveFocus(Qt::TabFocusReason);
        key(Qt::Key_End);
        QTRY_COMPARE_WITH_TIMEOUT(currentName(), QString("a.xmp"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(buttons(), QStringList{"save"}, kWait);
    }
    // The viewer isn't asked, because its message would stand behind this window.
    void aFileThatCannotBeShownIsNamed_data() {
        QTest::addColumn<bool>("gone");
        QTest::newRow("the row is still there") << false;
        QTest::newRow("the row is gone meanwhile") << true;
    }
    void aFileThatCannotBeShownIsNamed() {
        QFETCH(bool, gone);
        const QVariantMap first = row("file", "free", "a.jpg"), second = row("file", "free", "b.jpg");
        openWith({first, second});
        QTRY_VERIFY_WITH_TIMEOUT(button("show"), kWait);
        press("restart-show");
        QCOMPARE(fake->calls, QStringList({"show|/photos/.held-a.jpg"}));
        const QString before = h->viewer.status();
        QVERIFY2(text("restartStatusText").isEmpty(), qPrintable(text("restartStatusText")));
        QVERIFY(button("putBack") && button("putBack")->isEnabled());   // nothing waits for the answer
        if (gone) {
            fake->set({second});
            QTRY_COMPARE_WITH_TIMEOUT(currentName(), QString("b.jpg"), kWait);
        }
        const Announcements listening;
        emit fake->shown(fake->last, false);
        const QString says = "“.held-a.jpg” couldn't be shown. It may be gone, or its folder can't be opened.";
        QTRY_COMPARE_WITH_TIMEOUT(text("restartStatusText"), says, kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(heard.contains(says), qPrintable(heard.join('|')), kWait);
        QCOMPARE(h->viewer.status(), before);
    }
    void aLateAnswerFromTheFileManagerIsNoNews_data() {
        QTest::addColumn<QString>("then");
        for (const char* then : {"shown", "closed", "reopened", "repeated", "acted"}) QTest::newRow(then) << QString(then);
    }
    void aLateAnswerFromTheFileManagerIsNoNews() {
        QFETCH(QString, then);
        openWith({row("file", "free", "a.jpg"), row("file", "free", "b.jpg")});
        QTRY_VERIFY_WITH_TIMEOUT(button("show"), kWait);
        press("restart-show");
        QCOMPARE(fake->calls.size(), 1);
        const quint64 asked = fake->last;
        if (then == "closed" || then == "reopened") {
            press("restartClose");
            QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
            if (then == "reopened") openByCommand();
        } else if (then == "repeated") {
            press("restart-show");
            QCOMPARE(fake->calls.size(), 2);
        } else if (then == "acted") {
            press("restart-putBack");
            fake->answer({{"ok", true}, {"code", "ok"}});
            QTRY_VERIFY2_WITH_TIMEOUT(text("restartStatusText").contains("has its own name again"), qPrintable(text("restartStatusText")), kWait);
        }
        const QString said = text("restartStatusText"), notice = text("deleteNotice");
        const Announcements listening;
        emit fake->shown(asked, then == "shown");
        QCoreApplication::processEvents();
        QCOMPARE(text("restartStatusText"), said);
        QCOMPARE(text("deleteNotice"), notice);
        QVERIFY2(heard.filter("couldn't be shown").isEmpty(), qPrintable(heard.join('|')));
        if (then == "repeated") {                       // the newest one's answer is
            emit fake->shown(fake->last, false);
            QTRY_VERIFY2_WITH_TIMEOUT(text("restartStatusText").contains("couldn't be shown"), qPrintable(text("restartStatusText")), kWait);
        }
    }
    void theActionNamesTheRow() {
        const QVariantMap first = row("file", "free", "a.jpg"), second = row("file", "occupied", "b.jpg");
        openWith({first, second});
        QTRY_VERIFY_WITH_TIMEOUT(button("putBack"), kWait);
        press("restart-putBack");
        QCOMPARE(fake->calls.value(0), QStringList({"putBack", first["operation"].toString(), "3", first["path"].toString(), "free"}).join('|'));
        press("restartClose");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
    }
    // The next row takes the place of the one that is gone. The focus is on that row, not on its button, so a second press does nothing.
    void theFocusGoesToTheRowThatFollows() {
        const QVariantMap first = row("file", "free", "a.jpg"), second = row("file", "free", "b.jpg");
        openWith({first, second});
        QTRY_VERIFY_WITH_TIMEOUT(button("putBack"), kWait);
        press("restart-putBack");
        QCOMPARE(fake->calls.size(), 1);
        fake->set({second});
        fake->answer({{"ok", true}, {"code", "ok"}});
        QTRY_COMPARE_WITH_TIMEOUT(currentName(), QString("b.jpg"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(current()->hasActiveFocus(), kWait);
        key(Qt::Key_Space);
        key(Qt::Key_Return);
        QCOMPARE(fake->calls.size(), 1);
        QCOMPARE(text("restartStatusText"), QString("“a.jpg” has its own name again."));
        fake->set({});
        QTRY_VERIFY_WITH_TIMEOUT(said().contains("There are no kept files."), kWait);
        key(Qt::Key_Escape);                            // Escape still reaches the window
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
    }
    void aDoubleClickActsOnOneRow() {
        QVariantList rows;                              // so many that the window has its full height, and nothing moves
        for (int i = 0; i < 60; ++i) rows << row("file", "free", "a.jpg");
        openWith(rows);
        QTRY_VERIFY_WITH_TIMEOUT(button("putBack"), kWait);
        (void)h->window->grabWindow();
        now += 60'000;
        const QPoint where = sceneCenter(button("putBack"));
        tap(where);
        QCOMPARE(fake->calls.size(), 1);
        fake->set(rows.mid(1));
        fake->answer({{"ok", true}, {"code", "ok"}});
        (void)h->window->grabWindow();
        QTRY_VERIFY_WITH_TIMEOUT(button("putBack") && button("putBack")->isEnabled(), kWait);
        QVERIFY(sceneRect(button("putBack")).contains(where)); // or the taps below show nothing
        now += 150;
        tap(where);
        QCOMPARE(fake->calls.size(), 1);
        now += 5'000;
        tap(where);
        QCOMPARE(fake->calls.size(), 2);
    }
    // The second press of a double-click on a row keeps its distance to the first one. That is no reason to ignore the keyboard.
    void keysWorkAfterADoubleClickOnARow() {
        openWith({row("file", "free", "a.jpg"), row("file", "free", "b.jpg")});
        QTRY_VERIFY_WITH_TIMEOUT(button("putBack"), kWait);
        (void)h->window->grabWindow();
        QQuickItem* other = nullptr;
        for (auto* each : namedAll(h->window, "restartEntry")) if (each->isVisible() && each != current() && each->property("isRow").toBool()) other = each;
        QVERIFY(other);
        const QPoint where = other->mapToScene(QPointF(other->width() / 2, 6)).toPoint();
        now += 60'000;
        tap(where);
        QTRY_COMPARE_WITH_TIMEOUT(currentName(), QString("b.jpg"), kWait);
        now += 150;
        tap(where);
        QVERIFY(fake->calls.isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(button("putBack"), kWait);
        press("restart-putBack");
        QCOMPARE(fake->calls.size(), 1);
        QVERIFY(fake->calls.at(0).contains("b.jpg"));
    }
    void whatAnActionSays_data() {
        QTest::addColumn<QString>("button"); QTest::addColumn<QVariantMap>("result"); QTest::addColumn<QString>("says");
        QTest::newRow("don't show again") << "restart-hide" << QVariantMap{{"ok", true}, {"code", "ok"}} << "won't come up by itself while its place can't be checked";
        QTest::newRow("not finished") << "restart-putBack" << QVariantMap{{"ok", false}, {"code", "unconfirmed"}} << "looks at it again when it next starts";
        QTest::newRow("changed") << "restart-putBack" << QVariantMap{{"ok", false}, {"code", "changed"}} << "has changed since it was listed, so nothing was done";
        QTest::newRow("no trash") << "restart-trash" << QVariantMap{{"ok", false}, {"code", "notTrashed"}} << "so it stays where it is. Its drive may not have one.";
        for (const auto& [reason, says] : std::initializer_list<std::pair<const char*, const char*>>{{"pathTooLong", "stays where it is, because its path is too long"},
                 {"pathInsideTooLong", "because a path in it is too long"}, {"link", "because its folder can't be read, or is reached through a link"},
                 {"unsupportedPath", "ends in a dot or a space"}, {"notChecked", "because not all of it could be checked. If it's a folder, make sure you can open every folder in it"}})
            QTest::addRow("no trash, %s", reason) << "restart-trash" << QVariantMap{{"ok", false}, {"code", "notTrashed"}, {"reason", QString(reason)}} << says;
        QTest::newRow("name taken meanwhile") << "restart-putBack" << QVariantMap{{"ok", false}, {"code", "conflict"}} << "couldn't be put back";
        QTest::newRow("in use") << "restart-putBack" << QVariantMap{{"ok", false}, {"code", "busy"}} << "in use";
        QTest::newRow("something new") << "restart-putBack" << QVariantMap{{"ok", false}, {"code", "whatever"}} << "That didn't work.";
        QTest::newRow("trashed") << "restart-trash" << QVariantMap{{"ok", true}, {"code", "ok"}} << "was moved to the";
    }
    void whatAnActionSays() {
        QFETCH(QString, button); QFETCH(QVariantMap, result); QFETCH(QString, says);
        const QString id = button.mid(8);
        openWith({id == "hide" ? row("record", "away", "a.jpg") : row("file", "free", "a.jpg")});
        QTRY_VERIFY_WITH_TIMEOUT(this->button(id), kWait);
        const Announcements listening;
        press(button);
        fake->answer(result);
        QTRY_VERIFY2_WITH_TIMEOUT(shown("restartStatus") && text("restartStatusText").contains(says), qPrintable(text("restartStatusText")), kWait);
        QVERIFY(this->button(id)->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(heard.contains(text("restartStatusText")), kWait);
    }
    void anActionThatCannotStartSaysSo() {
        fake->refuses = true;
        openWith({row("file", "free", "a.jpg")});
        QTRY_VERIFY_WITH_TIMEOUT(button("putBack"), kWait);
        press("restart-putBack");
        QTRY_COMPARE_WITH_TIMEOUT(text("restartStatusText"), QString("That can't be done right now."), kWait);
        QVERIFY(button("putBack")->isEnabled());
    }
    void savingACopy() {
        const QVariantMap copy = row("copy", "open", "a.xmp", {{"original", files.filePath("a.xmp")}});
        openWith({copy});
        QObject* save = object("restartSaveDialog");
        QVERIFY(save && save->setProperty("options", 0x8 | 0x4));      // Qt's own dialog on every system, which can be closed from here
        QTRY_VERIFY_WITH_TIMEOUT(button("save"), kWait);
        press("restart-save");
        QTRY_VERIFY_WITH_TIMEOUT(save->property("visible").toBool(), kWait);
        QCOMPARE(save->property("selectedFile").toUrl(), QUrl::fromLocalFile(files.filePath("a.xmp")));
        QVERIFY(QMetaObject::invokeMethod(save, "reject"));
        QTRY_VERIFY_WITH_TIMEOUT(!save->property("visible").toBool(), kWait);
        QVERIFY(fake->calls.isEmpty());
        QVERIFY(flow()->setProperty("saving", copy));
        QVERIFY(QMetaObject::invokeMethod(flow(), "saveTo", Q_ARG(QVariant, QUrl::fromLocalFile(files.filePath("b.xmp")))));
        QCOMPARE(fake->calls, QStringList{QStringList({"saveCopy", copy["operation"].toString(), "3", QUrl::fromLocalFile(files.filePath("b.xmp")).toLocalFile()}).join('|')});
        fake->answer({{"ok", true}, {"code", "ok"}, {"verified", false}, {"path", "b.xmp"}});
        QTRY_VERIFY_WITH_TIMEOUT(text("restartStatusText").contains("couldn't be confirmed"), kWait);
    }

    // ---- discard ----
    void discardAsksFirst_data() {
        QTest::addColumn<QString>("state"); QTest::addColumn<int>("copies"); QTest::addColumn<int>("open"); QTest::addColumn<QString>("says"); QTest::addColumn<QString>("warns");
        QTest::newRow("an earlier version") << "done" << 1 << 0 << "The kept copy of “a.xmp” is deleted for good." << "It doesn't go to the ";
        QTest::newRow("an earlier version, and an open copy") << "done" << 3 << 1 << "This change has 3 kept copies." << "Some of them may be the last ones, so save a copy first if you aren't sure.";
        QTest::newRow("one copy") << "open" << 1 << 1 << "The kept copy of “a.xmp” is deleted for good." << "It may be the last one, so save a copy first if you aren't sure.";
        QTest::newRow("several copies") << "open" << 4 << 4 << "This change has 4 kept copies. All of them are deleted for good." << "They may be the last ones, so save a copy first if you aren't sure.";
    }
    void discardAsksFirst() {
        QFETCH(QString, state); QFETCH(int, copies); QFETCH(int, open); QFETCH(QString, says); QFETCH(QString, warns);
        const QVariantMap copy = row("copy", state, "a.xmp", {{"copies", copies}, {"openCopies", open}});
        openWith({copy});
        QTRY_VERIFY_WITH_TIMEOUT(button("discard"), kWait);
        press("restart-discard");
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog") && focused("restartDiscardCancel"), kWait);
        QVERIFY2(text("restartDiscardText").startsWith(says), qPrintable(text("restartDiscardText")));
        QVERIFY2(open > 0 ? text("restartDiscardText").endsWith(warns) : text("restartDiscardText").contains(warns), qPrintable(text("restartDiscardText")));
        QCOMPARE(text("restartDiscardText").contains("the last one"), open > 0);
        key(Qt::Key_Return);                            // the safe button has the focus
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartDiscardDialog"), kWait);
        QVERIFY(fake->calls.isEmpty() && isOpen());
        QTRY_VERIFY_WITH_TIMEOUT(current()->hasActiveFocus(), kWait);
        press("restart-discard");
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog"), kWait);
        press("restartDiscardConfirm");
        QCOMPARE(fake->calls, QStringList{QString("discard|%1|%2|%3|safe").arg(copy["operation"].toString()).arg(copies).arg(open)});
    }
    void discardPromisesNothingAboutAFileItForgets_data() {
        QTest::addColumn<QString>("kind"); QTest::addColumn<int>("temporaries"); QTest::addColumn<QString>("says");
        const QString one = "If the file is still somewhere as “.tmp_copy_1”, nothing will say any more which file it is, and Glancelot may remove an unfinished copy later.",
                      several = "If files of this change are still somewhere under temporary names, such as “.tmp_copy_1”, nothing will say any more which files they are, and Glancelot may remove unfinished copies later.",
                      unknown = "If a file was left under another name, nothing will say any more where it is.";
        QTest::newRow("no name") << "unclear" << 0 << "Your files stay as they are.";
        for (const char* kind : {"unclear", "open", "done"}) {
            QTest::addRow("%s, a name", kind) << kind << 1 << one;
            QTest::addRow("%s, several names", kind) << kind << 2 << several;
            QTest::addRow("%s, not all could be looked at", kind) << kind << -1 << unknown;
        }
    }
    void discardPromisesNothingAboutAFileItForgets() {
        QFETCH(QString, kind); QFETCH(int, temporaries); QFETCH(QString, says);
        const QVariantMap names{{"temporaries", temporaries}, {"temporary", temporaries > 0 ? "/photos/.tmp_copy_1" : ""}};
        if (kind == "unclear") fake->unclear = {row("unclear", "", "b.jpg", names)};
        openWith(kind == "unclear" ? QVariantList{} : QVariantList{row("copy", kind, "a.xmp", names)});
        QTRY_VERIFY_WITH_TIMEOUT(button("discard"), kWait);
        press("restart-discard");
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog"), kWait);
        const QString question = text("restartDiscardText");
        QVERIFY2(question.contains("Glancelot forgets this change."), qPrintable(question));
        QVERIFY2(question.endsWith(says), qPrintable(question));
        QCOMPARE(question.contains("Your files stay as they are"), temporaries == 0);
    }
    void whatCannotBeReadNeedsASecondYes() {
        const QVariantMap record = row("record", "damaged", "", {{"path", ""}});
        openWith({record});
        QTRY_VERIFY_WITH_TIMEOUT(button("discard"), kWait);
        press("restart-discard");
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog"), kWait);
        QVERIFY(text("restartDiscardText").contains("nothing will say any more where it is"));
        QVERIFY(!text("restartDiscardText").contains("Your files stay as they are"));
        press("restartDiscardConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartDiscardDialog"), kWait);
        fake->answer({{"ok", false}, {"code", "damaged"}, {"refused", "unreadable"}, {"found", QStringList()}});
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog") && focused("restartDiscardCancel"), kWait);
        QVERIFY(text("restartDiscardText").contains("all that says where a file was left"));
        QCOMPARE(fake->calls.size(), 1);
        press("restartDiscardConfirm");
        QCOMPARE(fake->calls.value(1), "discard|" + record["operation"].toString() + "|0|0|accepted");
    }
    // The list can change while a question is open. The answer is about the row that was asked about. The second question names what is
    // true by then, and there is none when the row is gone.
    void theQuestionStaysWithItsRow() {
        const QVariantMap asked = row("copy", "open", "a.xmp"), other = row("copy", "open", "b.xmp");
        openWith({asked});
        QTRY_VERIFY_WITH_TIMEOUT(button("discard"), kWait);
        press("restart-discard");
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog"), kWait);
        fake->set({other});
        QVERIFY(text("restartDiscardText").contains("a.xmp"));
        press("restartDiscardConfirm");
        QCOMPARE(fake->calls, QStringList{"discard|" + asked["operation"].toString() + "|1|1|safe"});
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartDiscardDialog"), kWait);
        QVariantMap changed = asked;
        changed["copies"] = 3;
        changed["openCopies"] = 2;
        fake->set({row("copy", "open", "c.xmp"), changed, other});
        const QVariantMap unreadable{{"ok", false}, {"code", "damaged"}, {"refused", "unreadable"}, {"found", QStringList()}};
        fake->answer(unreadable);
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog"), kWait);
        QVERIFY2(text("restartDiscardText").contains("This change has 3 kept copies."), qPrintable(text("restartDiscardText")));
        fake->set({other});
        press("restartDiscardConfirm");
        QCOMPARE(fake->calls.value(1), "discard|" + asked["operation"].toString() + "|3|2|accepted");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartDiscardDialog"), kWait);
        fake->answer(unreadable);
        QTRY_VERIFY2_WITH_TIMEOUT(text("restartStatusText").contains("has changed since it was listed"), qPrintable(text("restartStatusText")), kWait);
        QVERIFY(!isOpen("restartDiscardDialog"));
    }
    void discardThatIsRefusedNamesThePlace_data() {
        QTest::addColumn<QString>("refused"); QTest::addColumn<bool>("other"); QTest::addColumn<QString>("says");
        QTest::newRow("away") << "away" << false << "can't be checked right now: /photos/x";
        QTest::newRow("another drive") << "away" << true << "another drive is at this place now, or the drive has another number: /photos/x";
        QTest::newRow("found") << "found" << false << "is still there: /photos/x";
    }
    void discardThatIsRefusedNamesThePlace() {
        QFETCH(QString, refused); QFETCH(bool, other); QFETCH(QString, says);
        openWith({row("copy", "open", "a.xmp")});
        QTRY_VERIFY_WITH_TIMEOUT(button("discard"), kWait);
        press("restart-discard");
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog"), kWait);
        press("restartDiscardConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartDiscardDialog"), kWait);
        fake->answer({{"ok", false}, {"code", "conflict"}, {"refused", refused}, {"otherDrive", other}, {"found", QStringList{"/photos/x"}}});
        QTRY_VERIFY2_WITH_TIMEOUT(text("restartStatusText").contains(says), qPrintable(text("restartStatusText")), kWait);
        QVERIFY(!isOpen("restartDiscardDialog"));
    }

    // ---- size ----
    void everyRowOfALongListIsInReach() {
        QVariantList rows;
        for (int i = 0; i < 10000; ++i) rows << row("file", i % 2 ? "free" : "occupied", QString("p%1.jpg").arg(i, 5, 10, QLatin1Char('0')));
        openWith(rows);
        list()->forceActiveFocus(Qt::TabFocusReason);
        for (int i = 1; i <= 30; ++i) {
            // A press can first show the rest of the open row. No row is left out.
            const QString last = currentName();
            for (int presses = 0; currentName() == last && presses < 10; ++presses) key(Qt::Key_Down);
            QCOMPARE(currentName(), QString("p%1.jpg").arg(i, 5, 10, QLatin1Char('0')));
            QVERIFY(current()->hasActiveFocus());
        }
        key(Qt::Key_End);
        QTRY_COMPARE_WITH_TIMEOUT(currentName(), QString("p09999.jpg"), kWait);
        (void)h->window->grabWindow();
        QTRY_VERIFY_WITH_TIMEOUT(sceneRect(list()).adjusted(-1, -1, 1, 1).contains(sceneRect(current())), kWait);
        QVERIFY(namedAll(h->window, "restartEntry").size() < 200);      // only what is in sight exists
        // The rows that aren't open have the same height, so the bar doesn't jump.
        QSet<qreal> heights;
        for (auto* each : namedAll(h->window, "restartEntry")) if (each != current() && each->isVisible() && each->property("isRow").toBool()) heights << each->height();
        QCOMPARE(heights.size(), 1);
        key(Qt::Key_PageUp);
        QVERIFY(currentName() < QString("p09999.jpg") && currentName() > QString("p09900.jpg"));
        key(Qt::Key_Home);
        QCOMPARE(currentName(), QString("p00000.jpg"));  // the heading above it can't be chosen, but is in sight
        QTRY_VERIFY_WITH_TIMEOUT(atTop(), kWait);
        for (int presses = 0; currentName() == "p00000.jpg" && presses < 10; ++presses) key(Qt::Key_Down);
        QCOMPARE(currentName(), QString("p00001.jpg"));
        key(Qt::Key_PageUp);
        QCOMPARE(currentName(), QString("p00000.jpg"));
    }
    // The dialog gives the focus to where it was the last time before it gives it to its button. That is nobody's move in the list.
    void itOpensAtItsBeginning() {
        h->window->resize(kSmall);
        QTRY_COMPARE_WITH_TIMEOUT(h->window->size(), kSmall, kWait);
        openWith({row("file", "free", "a photo with quite a long name that has to go somewhere.jpg"), row("file", "occupied", "b.jpg")});
        current()->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(current()->hasActiveFocus());
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
        openByNotice(interrupted(2));
        settle();
        QVERIFY(atTop());
        current()->forceActiveFocus(Qt::TabFocusReason);        // now it is the person, and the row comes into sight
        settle();
        QVERIFY(!atTop());
    }
    void itFitsASmallWindowWithLargeText_data() {
        QTest::addColumn<qreal>("scale"); QTest::addColumn<bool>("large");
        QTest::newRow("100 %") << 1.0 << false;
        QTest::newRow("200 %") << 2.0 << false;
        QTest::newRow("200 %, large targets and longer texts") << 2.0 << true;
    }
    void itFitsASmallWindowWithLargeText() {
        QFETCH(qreal, scale); QFETCH(bool, large);
        Longer longer;
        const auto back = qScopeGuard([&] { if (large) { QCoreApplication::removeTranslator(&longer); h->engine.retranslate(); } });
        if (large) { QVERIFY(QCoreApplication::installTranslator(&longer)); h->engine.retranslate(); }
        h->window->resize(kSmall);
        h->viewer.setProperty("textScale", scale);
        h->viewer.setProperty("largeTargets", large);
        fake->set({row("file", "free", "a photo with quite a long name that has to go somewhere.jpg"), row("file", "occupied", "b.jpg")});
        QTRY_COMPARE_WITH_TIMEOUT(h->window->size(), kSmall, kWait);
        const QRectF window(QPointF{}, QSizeF(kSmall));
        emit fake->announced(interrupted(2));
        QTRY_VERIFY_WITH_TIMEOUT(shown("deleteNoticeOffer"), kWait);
        (void)h->window->grabWindow();
        for (const char* each : {"deleteNotice", "deleteNoticeOffer", "deleteNoticeClose"})
            QTRY_VERIFY2_WITH_TIMEOUT(window.contains(sceneRect(item(each))) && sceneRect(item("deleteNotice")).contains(sceneRect(item(each))), each, kWait);
        press("deleteNoticeOffer");
        QTRY_VERIFY_WITH_TIMEOUT(opened() && focused("restartClose"), kWait);
        // It begins with what happened, also after the list was read again, until the person moves.
        settle();
        QVERIFY(atTop());
        QVariantList again = fake->kept;
        QVariantMap second = again.at(1).toMap();
        second["state"] = QString("changed");                    // or else the list isn't built again
        again[1] = second;
        fake->set(again);
        settle();
        QVERIFY(atTop());
        QTRY_VERIFY_WITH_TIMEOUT(window.contains(sceneRect(item("restartClose"))), kWait);
        QVERIFY(list()->height() >= list()->property("closedHeight").toReal());
        QTRY_VERIFY_WITH_TIMEOUT(button("putBack") && button("trash"), kWait);
        for (const char* id : {"putBack", "show", "trash"}) {   // whoever gets the focus is in sight, and wide enough for its text
            button(id)->forceActiveFocus(Qt::TabFocusReason);
            (void)h->window->grabWindow();
            QTRY_VERIFY2_WITH_TIMEOUT(sceneRect(list()).adjusted(-1, -1, 1, 1).contains(sceneRect(button(id))), id, kWait);
        }
        list()->property("currentItem").value<QQuickItem*>()->forceActiveFocus(Qt::TabFocusReason);
        QString first = currentName();
        int presses = 0;
        while (currentName() == first && ++presses < 40) key(Qt::Key_Down);     // through the open row, then to the next one
        QCOMPARE(currentName(), QString("b.jpg"));
        fake->state = "unavailable";                                            // a second button and the longest note
        fake->set({});
        (void)h->window->grabWindow();
        QTRY_VERIFY_WITH_TIMEOUT(shown("restartCheckAgain"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(window.contains(sceneRect(item("restartClose"))) && window.contains(sceneRect(item("restartCheckAgain"))), kWait);
    }
    // The list only estimates the place of a row that is far outside of it. Shift+Tab goes to the last button of such a row, and then to the others.
    void aButtonComesIntoSightWithTheFocus_data() {
        QTest::addColumn<QString>("how");
        QTest::newRow("right after the window opened") << QString("opened");     // the first row is below the notes
        QTest::newRow("after the list was read again") << QString("again");
        QTest::newRow("scrolled far down") << QString("down");
        QTest::newRow("scrolled far up") << QString("up");
    }
    void aButtonComesIntoSightWithTheFocus() {
        QFETCH(QString, how);
        const bool large = how == "opened" || how == "again";
        Longer longer;
        const auto back = qScopeGuard([&] { if (large) { QCoreApplication::removeTranslator(&longer); h->engine.retranslate(); } });
        h->window->resize(kSmall);
        QTRY_COMPARE_WITH_TIMEOUT(h->window->size(), kSmall, kWait);
        if (large) {
            QVERIFY(QCoreApplication::installTranslator(&longer));
            h->engine.retranslate();
            h->viewer.setProperty("textScale", 2.0);
            h->viewer.setProperty("largeTargets", true);
            fake->state = "partly";                                         // one more long note above the row
            fake->set({row("file", "free", "a photo with quite a long name that has to go somewhere.jpg"), row("file", "occupied", "b.jpg")});
            openByNotice(interrupted(2));
            settle();
            if (how == "again") {
                QVariantList rows = fake->kept;
                QVariantMap second = rows.at(1).toMap();
                second["state"] = QString("changed");                       // or else the list isn't built again
                rows[1] = second;
                fake->set(rows);
                settle();
            }
            QVERIFY(atTop());
        } else {
            QVariantList rows;
            for (int i = 0; i < 300; ++i) {                                 // folders of three files with a long path, and of thirty with a short one
                const bool early = i < 120;
                const QString folder = early ? "/photos/" + QString("a folder with a long name/").repeated(12) + QString::number(i / 3) : "/photos/" + QString::number(i / 30);
                rows << row("file", "free", QString("p%1.jpg").arg(i, 5, 10, QLatin1Char('0')), {{"folder", folder}, {"driveError", false}});
            }
            openWith(rows);
            list()->forceActiveFocus(Qt::TabFocusReason);
            for (int presses = 0; currentName() < QString("p00150.jpg") && presses < 1000; ++presses) key(Qt::Key_PageDown);
            settle();
            item("restartClose")->forceActiveFocus(Qt::TabFocusReason);
            list()->setProperty("toReveal", -1);                            // as the scroll bar does it
            const qreal top = list()->property("originY").toReal(), end = top + list()->property("contentHeight").toReal() - list()->height();
            list()->setProperty("contentY", how == "down" ? end : top);
            settle();
        }
        QVERIFY(!sceneRect(list()).intersects(sceneRect(current())));
        QQuickItem* known = nullptr;                                        // Qt also makes the entries that are less than 320 pixels away
        QMetaObject::invokeMethod(list(), "itemAtIndex", Q_RETURN_ARG(QQuickItem*, known), Q_ARG(int, list()->property("currentIndex").toInt()));
        qInfo("the list %s the row", known ? "has" : "doesn't have");
        QVERIFY(large || !known);
        const qreal estimate = current()->y();
        const auto inSight = [&](const QString& id) { return sceneRect(list()).adjusted(-1, -1, 1, 1).contains(sceneRect(button(id))); };
        for (int i = 0; i < 10 && !(button("trash") && button("trash")->hasActiveFocus()); ++i) QTest::keyClick(h->window, Qt::Key_Backtab, Qt::ShiftModifier);
        for (const char* id : {"trash", "show", "putBack"}) {
            QTRY_VERIFY2_WITH_TIMEOUT(button(id) && button(id)->hasActiveFocus(), id, kWait);
            settle();
            qInfo("%s: the row was at %.0f and is at %.0f, the list shows %.0f to %.0f", id, estimate, current()->y(), list()->property("contentY").toReal(), list()->property("contentY").toReal() + list()->height());
            QVERIFY2(inSight(id), id);
            QTest::keyClick(h->window, Qt::Key_Backtab, Qt::ShiftModifier);
        }
        QTRY_VERIFY_WITH_TIMEOUT(current()->hasActiveFocus(), kWait);       // and then the row, from its beginning
        settle();
        QVERIFY(!large || current()->height() > list()->height());
        QVERIFY(qAbs(sceneRect(current()).top() - sceneRect(list()).top()) < 1 || (!large && sceneRect(list()).adjusted(-1, -1, 1, 1).contains(sceneRect(current()))));
    }
    // To show a row with the heading above it, a low list moves up and down again. That must not go on by itself.
    void aListComesToRestWithTheFocusOnARow() {
        h->viewer.setProperty("textScale", 2.0);
        QVariantList rows;
        for (int i = 0; i < 100; ++i) rows << row("file", "occupied", QString("p%1.jpg").arg(i, 5, 10, QLatin1Char('0')));
        h->window->resize(kSmall);
        openWith(rows);
        list()->forceActiveFocus(Qt::TabFocusReason);
        key(Qt::Key_Home);
        QCOMPARE(currentName(), QString("p00000.jpg"));
        for (int more = 0; more <= 60; more += 12) {                        // so that another part of an entry is at the edge of what Qt makes in advance
            const QSize size = kSmall + QSize(0, more);
            h->window->resize(size);
            QTRY_COMPARE_WITH_TIMEOUT(h->window->size(), size, kWait);
            current()->forceActiveFocus(Qt::TabFocusReason);
            key(Qt::Key_Home);
            settle();
            QVERIFY(current()->hasActiveFocus());
            QSignalSpy moves(list(), SIGNAL(contentYChanged()));
            bool rests = false;
            for (int round = 0; round < 30 && !rests; ++round) {
                moves.clear();
                settle();
                settle();
                rests = moves.isEmpty();
            }
            QVERIFY2(rests, qPrintable(QString("%1 more pixels: it still moves, %2 times in the last round").arg(more).arg(moves.size())));
        }
    }
    // What an action says comes below the list and takes some of its height. What has the focus stays in sight.
    void aResultLeavesTheFocusInSight_data() {
        QTest::addColumn<QString>("id");
        QTest::newRow("a button") << QString("show");
        QTest::newRow("the row") << QString("trash");
    }
    void aResultLeavesTheFocusInSight() {
        QFETCH(QString, id);
        h->window->resize(kSmall);
        QTRY_COMPARE_WITH_TIMEOUT(h->window->size(), kSmall, kWait);
        openWith({row("file", "occupied", "a.jpg", {{"path", "/photos/" + QString("a folder with a long name/").repeated(40) + "a.jpg"}}), row("file", "occupied", "b.jpg")});
        press("restart-" + id);
        QVERIFY(fake->calls.last().startsWith(id));
        settle();
        const qreal before = list()->height();
        QVERIFY(current()->height() > before);
        if (id == "show") emit fake->shown(fake->last, false);
        else fake->answer({{"ok", false}, {"code", "notTrashed"}});
        QTRY_VERIFY_WITH_TIMEOUT(shown("restartStatus") && list()->height() < before, kWait);
        settle();
        if (id == "show") {
            QVERIFY(button("show")->hasActiveFocus());
            QVERIFY(sceneRect(list()).adjusted(-1, -1, 1, 1).contains(sceneRect(button("show"))));
        } else {
            QVERIFY(current()->hasActiveFocus());
            QVERIFY(qAbs(sceneRect(current()).top() - sceneRect(list()).top()) < 1);
        }
    }
    // Beside an open panel only a narrow part of a small window is free. The text gets all of it, with the buttons below, and can be scrolled.
    void theNoticeFitsBesideAPanel_data() {
        QTest::addColumn<bool>("information"); QTest::addColumn<qreal>("scale"); QTest::addColumn<bool>("large");
        for (const bool information : {true, false}) {
            const char* panel = information ? "the information" : "the folder tree";
            QTest::addRow("%s, 100 %%", panel) << information << 1.0 << false;
            QTest::addRow("%s, 200 %%", panel) << information << 2.0 << false;
            QTest::addRow("%s, 200 %%, large targets and longer texts", panel) << information << 2.0 << true;
        }
    }
    void theNoticeFitsBesideAPanel() {
        QFETCH(bool, information); QFETCH(qreal, scale); QFETCH(bool, large);
        const bool treeBefore = h->viewer.property("treeVisible").toBool();
        Longer longer;
        const auto back = qScopeGuard([&] {
            if (large) { QCoreApplication::removeTranslator(&longer); h->engine.retranslate(); }
            h->viewer.setProperty("metadataVisible", false);
            h->viewer.setTreeVisible(treeBefore);
        });
        if (large) { QVERIFY(QCoreApplication::installTranslator(&longer)); h->engine.retranslate(); }
        h->window->resize(kSmall);
        h->viewer.setProperty("textScale", scale);
        h->viewer.setProperty("largeTargets", large);
        h->viewer.setTreeVisible(!information);
        h->viewer.setProperty("metadataVisible", information);
        // The tree takes the keyboard in the next turn of the event loop. That must not come between the press and the release of a key below.
        if (!information) QTRY_VERIFY_WITH_TIMEOUT(inTree(), kWait);
        const auto area = [&] { // the part of the window that is free
            const QVariant data = h->window->property("workspace");
            const QVariantMap clear = (data.canConvert<QJSValue>() ? data.value<QJSValue>().toVariant() : data).toMap()["_clear"].toMap();
            return QRectF(clear["x"].toReal(), clear["y"].toReal(), clear["width"].toReal(), clear["height"].toReal());
        };
        QTRY_VERIFY2_WITH_TIMEOUT(h->window->size() == kSmall && area().width() > 0 && area().width() < 400, qPrintable(QString::number(area().width())), kWait);
        fake->set({row("file", "free", "a.jpg")});
        emit fake->announced(interrupted(2));
        QTRY_VERIFY_WITH_TIMEOUT(shown("deleteNoticeOffer"), kWait);
        (void)h->window->grabWindow();
        QQuickItem* words = item("deleteNoticeScroller");
        for (const char* each : {"deleteNotice", "deleteNoticeScroller", "deleteNoticeOffer", "deleteNoticeClose"}) {
            const auto where = [&] { const QRectF r = sceneRect(item(each)), a = area(); return QString("%1: %2,%3 %4x%5 in %6,%7 %8x%9").arg(each).arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()).arg(a.x()).arg(a.y()).arg(a.width()).arg(a.height()); };
            QTRY_VERIFY2_WITH_TIMEOUT(area().contains(sceneRect(item(each))) && sceneRect(item("deleteNotice")).contains(sceneRect(item(each))), qPrintable(where()), kWait);
        }
        QVERIFY(sceneRect(item("deleteNoticeOffer")).top() >= sceneRect(words).bottom());
        QVERIFY2(words->width() >= 7 * 12 * scale && words->height() >= 2 * 12 * scale, qPrintable(QString("%1x%2").arg(words->width()).arg(words->height())));
        // The keyboard gets to the end of it.
        const auto rest = [&] { return words->property("contentHeight").toReal() - words->property("contentY").toReal() - words->height(); };
        item("deleteNoticeClose")->forceActiveFocus(Qt::TabFocusReason);
        for (int presses = 0; rest() > 0.5 && presses < 60; ++presses) key(Qt::Key_Down);
        QVERIFY2(rest() <= 0.5, qPrintable(QString::number(rest())));
        press("deleteNoticeOffer");
        const auto keys = [&] { // where they are instead
            QStringList all{isOpen() ? opened() ? "opened" : "opening" : "closed"};
            for (QQuickItem* at = h->window->activeFocusItem(); at; at = at->parentItem()) all << (at->objectName().isEmpty() ? QString(at->metaObject()->className()) : at->objectName());
            return all.join(" < ");
        };
        QTRY_VERIFY2_WITH_TIMEOUT(opened() && focused("restartClose"), qPrintable(keys()), kWait);
    }
    // Whatever had the keyboard: the window takes it, and gives it back.
    void theKeyboardGoesBackToWhereItWas_data() {
        QTest::addColumn<bool>("tree"); QTest::addColumn<bool>("notice");
        QTest::newRow("from the folder tree, by the notice") << true << true;
        QTest::newRow("from the folder tree, by the command") << true << false;
        QTest::newRow("from the photo, by the notice") << false << true;
    }
    void theKeyboardGoesBackToWhereItWas() {
        QFETCH(bool, tree); QFETCH(bool, notice);
        const bool treeBefore = h->viewer.property("treeVisible").toBool();
        const auto back = qScopeGuard([&] { h->viewer.setTreeVisible(treeBefore); });
        h->viewer.setTreeVisible(true);
        QCoreApplication::processEvents();              // the tree takes the keyboard when it appears
        QMetaObject::invokeMethod(object("folderTree"), "focusList");
        QTRY_VERIFY_WITH_TIMEOUT(inTree(), kWait);
        if (!tree) focusCanvas(*h);
        QCOMPARE(inTree(), tree);
        fake->set({row("file", "free", "a.jpg")});
        if (notice) openByNotice(interrupted(1)); else openByCommand();
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
        if (tree) QTRY_VERIFY_WITH_TIMEOUT(inTree(), kWait);
        else QTRY_VERIFY_WITH_TIMEOUT(h->canvas()->hasActiveFocus(), kWait);
    }
    void theKeyboardGoesBackToATreeInItsOwnWindow() {
        const auto displays = h->viewer.displayManager()->displays();
        QVERIFY(!displays.isEmpty());
        const bool treeBefore = h->viewer.property("treeVisible").toBool();
        const auto back = qScopeGuard([&] { h->monitor.redockPane("tree"); h->viewer.setTreeVisible(treeBefore); });
        h->viewer.setTreeVisible(true);
        QVERIFY(h->monitor.detachPane("tree", displays.first().id));
        const auto host = [&]() -> QQuickWindow* {
            for (auto* window : QGuiApplication::topLevelWindows()) if (window->objectName() == "detached-tree" && window->isVisible()) return qobject_cast<QQuickWindow*>(window);
            return nullptr;
        };
        QTRY_VERIFY_WITH_TIMEOUT(host(), kWait);
        host()->requestActivate();
        QTRY_VERIFY_WITH_TIMEOUT(host()->isActive(), kWait);
        QMetaObject::invokeMethod(object("folderTree"), "focusList");
        QTRY_VERIFY_WITH_TIMEOUT(inTree(host()) && h->window->property("focusRegion").toString() == "tree", kWait);
        fake->set({row("file", "free", "a.jpg")});
        openByCommand();
        QTRY_COMPARE_WITH_TIMEOUT(QGuiApplication::focusWindow(), h->window, kWait);
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen() && QGuiApplication::focusWindow() == host() && inTree(host()), kWait);
    }
    // In a small window a row is often only partly in view. What has left the list isn't drawn beside or above it. The pixels are looked at,
    // from an icon that is just inside to one that is well outside, because Qt draws an item differently once its clip is empty.
    void nothingIsDrawnOutsideOfTheList_data() {
        QTest::addColumn<QString>("type"); QTest::addColumn<bool>("below");     // the two icons don't fill their square in the same way
        QTest::newRow("file, above the list") << "file" << false;
        QTest::newRow("file, below the list") << "file" << true;
        QTest::newRow("record, above the list") << "record" << false;
        QTest::newRow("record, below the list") << "record" << true;
    }
    void nothingIsDrawnOutsideOfTheList() {
        QFETCH(QString, type); QFETCH(bool, below);
        h->window->resize(kSmall);
        QTRY_COMPARE_WITH_TIMEOUT(h->window->size(), kSmall, kWait);
        QVariantList rows;
        for (int i = 0; i < 20; ++i) rows << row(type, type == "file" ? "free" : "away", QString("p%1.jpg").arg(i, 2, 10, QLatin1Char('0')));
        openWith(rows);
        // Looked up again for each step, because the list makes and removes its rows as it moves.
        const auto icon = [&]() -> QQuickItem* {
            for (auto* entry : namedAll(h->window, "restartEntry")) {
                if (entry->property("index").toInt() != 10) continue;
                QList<QQuickItem*> pending{entry};
                while (!pending.isEmpty()) {
                    QQuickItem* each = pending.takeFirst();
                    if (each->objectName() == "restartEntryIcon") return each;
                    pending << each->childItems();
                }
            }
            return nullptr;
        };
        // Whether there is only one colour in this part of the window.
        const auto plain = [&](const QRectF& area) {
            const QImage image = h->window->grabWindow().convertToFormat(QImage::Format_RGB32);
            const qreal scale = qreal(image.width()) / h->window->width();
            const QRect part = QRectF(area.topLeft() * scale, area.size() * scale).toRect().intersected(image.rect());
            if (part.isEmpty()) return false;
            for (int y = part.top(); y <= part.bottom(); ++y)
                for (int x = part.left(); x <= part.right(); ++x)
                    if (image.pixel(x, y) != image.pixel(part.topLeft())) return false;
            return true;
        };
        // By index, and until it stays there: the heights of the list and of the open row above change with the layout.
        const auto centred = [&] {
            QMetaObject::invokeMethod(list(), "positionViewAtIndex", Q_ARG(int, 10), Q_ARG(int, 1));    // 1: ListView.Center
            if (!icon()) return false;
            const qreal at = sceneRect(icon()).top();
            (void)h->window->grabWindow();              // runs the pending layout
            return icon() && icon()->isVisible() && qAbs(sceneRect(icon()).top() - at) < 1 && sceneRect(list()).contains(sceneRect(icon()));
        };
        QTRY_VERIFY_WITH_TIMEOUT(centred(), kWait);
        QVERIFY(!plain(sceneRect(icon())));             // in the list it is drawn, and it can be told from the background
        for (int out = 1; out <= 24; ++out) {           // pixels of the icon that are outside: 1 to 16, and then all of them
            QVERIFY2(icon(), qPrintable(QString::number(out)));
            const QRectF view = sceneRect(list()), before = sceneRect(icon());
            const qreal by = below ? before.bottom() - (view.bottom() + out) : before.top() - (view.top() - out);
            list()->setProperty("contentY", list()->property("contentY").toReal() + by);
            (void)h->window->grabWindow();
            QVERIFY2(icon(), qPrintable(QString::number(out)));     // a part of the row is still in the list
            const QRectF now = sceneRect(icon());
            QVERIFY(qAbs((below ? now.bottom() - view.bottom() : view.top() - now.top()) - out) < 0.01);
            // Below the list is the empty end of the footer, above it the gap under the title.
            const QRectF strip = below ? QRectF(now.left(), view.bottom() + 1, now.width(), 20) : QRectF(now.left(), view.top() - 8, now.width(), 7);
            QVERIFY2(plain(strip), qPrintable(QString("%1 of 16 pixels outside").arg(out)));
        }
    }

    // ---- with the real service ----
    void aPhotoIsPutBackThroughTheWindow() {
        QTemporaryDir temp;
        const QString photos = QDir::cleanPath(temp.filePath("photos")), folder = QDir::cleanPath(temp.filePath("profile/journal"));
        QVERIFY(QDir().mkpath(photos));
        const QString original = photos + "/a.jpg", away = photos + "/.tmp_rename_0a";
        QVERIFY(writeBytes(original, "the photo"));
        {   // a rename that stops halfway, and then its program is gone
            const auto journal = journal::OperationJournal::open(folder, nullptr);
            QVERIFY(journal);
            journal::ItemIntent intent;
            std::error_code error;
            intent.kind = journal::Kind::Rename;
            intent.source = mutation_journal::snapshotOf(*snapshotTarget(assets::detail::nativePath(original), error));
            intent.target = photos + "/A.jpg";
            intent.backupPath = away;
            journal::OperationHeader header;
            header.kind = journal::Kind::Rename; header.itemCount = 1; header.totalPathBytes = 2000;
            const auto operation = journal->begin(header, nullptr);
            QVERIFY(operation);
            QVERIFY(operation->recordIntents({intent}).code == journal::Code::Ok);
            QVERIFY(QFile::rename(original, away));
            QVERIFY(writeBytes(original, "somebody else's"));
        }
        const auto nothing = qScopeGuard([&] { h->viewer.setRestartReport(fake.get()); });
        RestartReport real;
        real.install(folder);
        h->viewer.setRestartReport(&real);
        QCOMPARE(ask("routeAllows", "kept-files").toBool(), true);
        real.check();
        QTRY_COMPARE_WITH_TIMEOUT(text("deleteNotice"), QString("An interruption left something that needs a look."), 30000);
        press("deleteNoticeOffer");
        QTRY_VERIFY_WITH_TIMEOUT(opened(), 30000);
        QTRY_COMPARE_WITH_TIMEOUT(currentName(), QString("a.jpg"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(button("show") && !button("putBack"), kWait);
        QVERIFY(QFile::remove(original));               // the other file goes, so the name is free
        press("restartClose");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen() && !real.busy(), 30000);
        openByCommand();
        QTRY_VERIFY_WITH_TIMEOUT(button("putBack"), 30000);
        press("restart-putBack");
        QTRY_COMPARE_WITH_TIMEOUT(text("restartStatusText"), QString("“a.jpg” has its own name again."), 30000);
        QCOMPARE(entriesIn(photos), QStringList{"a.jpg"});
        QFile back(original);
        QVERIFY(back.open(QIODevice::ReadOnly));
        QCOMPARE(back.readAll(), QByteArray("the photo"));
        QTRY_VERIFY_WITH_TIMEOUT(!real.busy(), 30000);
        QCOMPARE(ask("routeAllows", "kept-files").toBool(), !real.empty());
        closeAll();
        // The next start has nothing to say.
        RestartReport again;
        mutation_journal::install(nullptr);
        again.install(folder);
        QSignalSpy announced(&again, &RestartReport::announced);
        again.check();
        QTRY_VERIFY_WITH_TIMEOUT(!again.busy() && again.state() == "ready", 30000);
        QVERIFY(announced.isEmpty());
    }
};

QTEST_MAIN(RestartReportUiTests)
#include "restart_report_ui_tests.moc"
