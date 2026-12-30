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
    Q_INVOKABLE quint64 discard(const QString& operation, bool acceptUnreadable) { return called({"discard", operation, acceptUnreadable ? "accepted" : "safe"}); }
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
    void journalFull();
private:
    quint64 called(const QStringList& what) { calls << what.join('|'); return refuses ? 0 : ++last; }
};

namespace {
int operations = 0;
QVariantMap row(const QString& type, const QString& state, const QString& name, const QVariantMap& more = {}) {
    QVariantMap r{{"operation", QString::number(++operations, 16)}, {"index", 3}, {"type", type}, {"state", state}, {"name", name}, {"path", "/photos/.held-" + name},
                  {"original", "/photos/" + name}, {"canPutBack", type == "file" && state == "free"}, {"canTrash", type == "file" && state != "damaged"},
                  {"canSaveCopy", type == "copy"}, {"copies", type == "copy" ? 1 : 0}, {"seen", false}, {"mark", "mark of " + name}, {"kind", "move"}};
    if (type == "copy") r["path"] = QString();
    for (auto it = more.begin(); it != more.end(); ++it) r[it.key()] = it.value();
    return r;
}
QVariantMap interrupted(int kept) {
    const QVariantMap move{{"kind", "move"}, {"folder", "/photos"}, {"done", 37}, {"failed", 0}, {"notStarted", 61}, {"unknown", 2}, {"unreachable", 0}, {"unknownPaths", QStringList{"/photos/x.jpg", "/photos/y.jpg"}}};
    return {{"operations", QVariantList{move}}, {"operationsNotListed", 0}, {"restored", QVariantList{QVariantMap{{"name", "back.jpg"}, {"path", "/photos/back.jpg"}}}}, {"kept", kept}, {"versions", 0}};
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
    void openByCommand() {
        h->viewer.trigger("kept-files");
        QTRY_VERIFY_WITH_TIMEOUT(opened() && focused("restartClose"), kWait);
    }
    void openWith(const QVariantList& rows) { fake->set(rows); openByCommand(); }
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
        if (flow()) for (const char* flag : {"fullSaid", "waiting", "announcing"}) flow()->setProperty(flag, false); // as in a new session
    }
    void cleanup() {
        closeAll();
        if (flow()) { flow()->setProperty("pending", 0); flow()->setProperty("waiting", false); }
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

    // ---- when it opens by itself ----
    void itWaitsForAnotherDialog() {
        fake->set({row("file", "free", "a.jpg")});
        QObject* renames = object("renameFlow");
        QVERIFY(writeBytes(files.filePath("some.jpg"), "mine"));
        QVERIFY(QMetaObject::invokeMethod(renames, "openRename", Q_ARG(QVariant, files.filePath("some.jpg"))));
        QTRY_VERIFY_WITH_TIMEOUT(isOpen("renameDialog"), kWait);
        emit fake->announced(interrupted(1));
        QCoreApplication::processEvents();
        QVERIFY(!isOpen() && isOpen("renameDialog"));
        QCOMPARE(fake->seen, 0);
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(opened() && focused("restartClose"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(fake->seen, 1, kWait);
    }
    void aMinimizedWindowHasShownNothing() {
        h->window->showMinimized();
        QTRY_COMPARE_WITH_TIMEOUT(h->window->visibility(), QWindow::Minimized, kWait);
        fake->set({row("file", "free", "a.jpg")});
        emit fake->announced(interrupted(1));
        QCoreApplication::processEvents();
        QVERIFY(!isOpen());
        QCOMPARE(fake->seen, 0);
        h->window->showNormal();
        QTRY_VERIFY_WITH_TIMEOUT(opened(), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(fake->seen, 1, kWait);
    }
    void filesComeFirst() {
        const QVariantMap version = row("copy", "done", "old.xmp"), lost = row("file", "occupied", "lost.jpg"), last = row("copy", "open", "last.xmp");
        fake->unclear = {row("unclear", "", "gone.jpg")};
        fake->filesNotListed = 1200;
        fake->versionsNotListed = 7;
        fake->set({lost, last, version});
        emit fake->announced(interrupted(2));
        QTRY_VERIFY_WITH_TIMEOUT(opened(), kWait);
        const QStringList all = said();
        const auto at = [&](const QString& what) { for (int i = 0; i < all.size(); ++i) if (all[i].contains(what)) return i; return -1; };
        QVERIFY2(at("cut short") == 0, qPrintable(all.join('\n')));
        QVERIFY(at("lost.jpg") > 0 && at("last.xmp") > at("lost.jpg"));
        QVERIFY(at(QLocale().toString(1200) + " more") > at("last.xmp"));       // what isn't listed is counted
        QVERIFY(at("back.jpg") > at("last.xmp"));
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
        QVERIFY2(said().value(0).contains("its list of interrupted changes is full"), qPrintable(said().value(0)));
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
        emit fake->journalFull();
        QCoreApplication::processEvents();
        QVERIFY(!isOpen());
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
            QVERIFY(name.contains("can't be checked right now"));
            QVERIFY(!name.contains("when", Qt::CaseInsensitive) && !name.contains("later", Qt::CaseInsensitive));
        }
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
        QTest::newRow("changed") << "restart-putBack" << QVariantMap{{"ok", false}, {"code", "changed"}} << "has changed since it was listed, so nothing was done";
        QTest::newRow("no trash") << "restart-trash" << QVariantMap{{"ok", false}, {"code", "notTrashed"}} << "so it stays where it is";
        QTest::newRow("name taken meanwhile") << "restart-putBack" << QVariantMap{{"ok", false}, {"code", "conflict"}} << "couldn't be put back";
        QTest::newRow("in use") << "restart-putBack" << QVariantMap{{"ok", false}, {"code", "busy"}} << "in use";
        QTest::newRow("something new") << "restart-putBack" << QVariantMap{{"ok", false}, {"code", "whatever"}} << "That didn't work.";
        QTest::newRow("trashed") << "restart-trash" << QVariantMap{{"ok", true}, {"code", "ok"}} << "was moved to the";
    }
    void whatAnActionSays() {
        QFETCH(QString, button); QFETCH(QVariantMap, result); QFETCH(QString, says);
        openWith({row("file", "free", "a.jpg")});
        QTRY_VERIFY_WITH_TIMEOUT(this->button("putBack"), kWait);
        press(button);
        fake->answer(result);
        QTRY_VERIFY2_WITH_TIMEOUT(shown("restartStatus") && text("restartStatusText").contains(says), qPrintable(text("restartStatusText")), kWait);
        QVERIFY(this->button("putBack")->isEnabled());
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
        const QVariantMap copy = row("copy", "open", "a.xmp");
        openWith({copy});
        QVERIFY(flow()->setProperty("saving", copy));
        QVERIFY(QMetaObject::invokeMethod(flow(), "saveTo", Q_ARG(QVariant, QUrl::fromLocalFile(files.filePath("b.xmp")))));
        QCOMPARE(fake->calls, QStringList{QStringList({"saveCopy", copy["operation"].toString(), "3", QUrl::fromLocalFile(files.filePath("b.xmp")).toLocalFile()}).join('|')});
        fake->answer({{"ok", true}, {"code", "ok"}, {"verified", false}, {"path", "b.xmp"}});
        QTRY_VERIFY_WITH_TIMEOUT(text("restartStatusText").contains("couldn't be confirmed"), kWait);
    }

    // ---- discard ----
    void discardAsksFirst_data() {
        QTest::addColumn<int>("copies"); QTest::addColumn<QString>("says"); QTest::addColumn<QString>("warns");
        QTest::newRow("one copy") << 1 << "The kept copy of “a.xmp” is deleted for good." << "It may be the last one, so save a copy first if you aren't sure.";
        QTest::newRow("several copies") << 4 << "This change has 4 kept copies. All of them are deleted for good." << "They may be the last ones, so save a copy first if you aren't sure.";
    }
    void discardAsksFirst() {
        QFETCH(int, copies); QFETCH(QString, says); QFETCH(QString, warns);
        const QVariantMap copy = row("copy", "open", "a.xmp", {{"copies", copies}});
        openWith({copy});
        QTRY_VERIFY_WITH_TIMEOUT(button("discard"), kWait);
        press("restart-discard");
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog") && focused("restartDiscardCancel"), kWait);
        QVERIFY2(text("restartDiscardText").startsWith(says), qPrintable(text("restartDiscardText")));
        QVERIFY2(text("restartDiscardText").endsWith(warns), qPrintable(text("restartDiscardText")));
        key(Qt::Key_Return);                            // the safe button has the focus
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartDiscardDialog"), kWait);
        QVERIFY(fake->calls.isEmpty() && isOpen());
        QTRY_VERIFY_WITH_TIMEOUT(current()->hasActiveFocus(), kWait);
        press("restart-discard");
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog"), kWait);
        press("restartDiscardConfirm");
        QCOMPARE(fake->calls, QStringList{"discard|" + copy["operation"].toString() + "|safe"});
    }
    void whatCannotBeReadNeedsASecondYes() {
        const QVariantMap record = row("record", "damaged", "");
        openWith({record});
        QTRY_VERIFY_WITH_TIMEOUT(button("discard"), kWait);
        press("restart-discard");
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog"), kWait);
        QVERIFY(text("restartDiscardText").contains("Your files stay as they are"));
        press("restartDiscardConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartDiscardDialog"), kWait);
        fake->answer({{"ok", false}, {"code", "damaged"}, {"refused", "unreadable"}, {"found", QStringList()}});
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog") && focused("restartDiscardCancel"), kWait);
        QVERIFY(text("restartDiscardText").contains("all that says where a file was left"));
        QCOMPARE(fake->calls.size(), 1);
        press("restartDiscardConfirm");
        QCOMPARE(fake->calls.value(1), "discard|" + record["operation"].toString() + "|accepted");
    }
    // The list can change while a question is open. The answer is about the row that was asked about, both times.
    void theQuestionStaysWithItsRow() {
        const QVariantMap asked = row("copy", "open", "a.xmp"), other = row("copy", "open", "b.xmp");
        openWith({asked});
        QTRY_VERIFY_WITH_TIMEOUT(button("discard"), kWait);
        press("restart-discard");
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog"), kWait);
        fake->set({other});
        QVERIFY(text("restartDiscardText").contains("a.xmp"));
        press("restartDiscardConfirm");
        QCOMPARE(fake->calls, QStringList{"discard|" + asked["operation"].toString() + "|safe"});
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartDiscardDialog"), kWait);
        fake->set({row("copy", "open", "c.xmp"), other});
        fake->answer({{"ok", false}, {"code", "damaged"}, {"refused", "unreadable"}, {"found", QStringList()}});
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog"), kWait);
        fake->set({other});
        press("restartDiscardConfirm");
        QCOMPARE(fake->calls.value(1), "discard|" + asked["operation"].toString() + "|accepted");
    }
    void discardThatIsRefusedNamesThePlace_data() {
        QTest::addColumn<QString>("refused"); QTest::addColumn<QString>("says");
        QTest::newRow("away") << "away" << "can't be checked right now: /photos/x";
        QTest::newRow("found") << "found" << "is still there: /photos/x";
    }
    void discardThatIsRefusedNamesThePlace() {
        QFETCH(QString, refused); QFETCH(QString, says);
        openWith({row("copy", "open", "a.xmp")});
        QTRY_VERIFY_WITH_TIMEOUT(button("discard"), kWait);
        press("restart-discard");
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartDiscardDialog"), kWait);
        press("restartDiscardConfirm");
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartDiscardDialog"), kWait);
        fake->answer({{"ok", false}, {"code", "conflict"}, {"refused", refused}, {"found", QStringList{"/photos/x"}}});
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
        QTRY_VERIFY_WITH_TIMEOUT(list()->property("contentY").toReal() - list()->property("originY").toReal() < 1, kWait);
        for (int presses = 0; currentName() == "p00000.jpg" && presses < 10; ++presses) key(Qt::Key_Down);
        QCOMPARE(currentName(), QString("p00001.jpg"));
        key(Qt::Key_PageUp);
        QCOMPARE(currentName(), QString("p00000.jpg"));
    }
    void itFitsASmallWindowWithLargeText_data() {
        QTest::addColumn<qreal>("scale");
        QTest::newRow("100 %") << 1.0;
        QTest::newRow("200 %") << 2.0;
    }
    void itFitsASmallWindowWithLargeText() {
        QFETCH(qreal, scale);
        h->window->resize(kSmall);
        h->viewer.setProperty("textScale", scale);
        fake->set({row("file", "free", "a photo with quite a long name that has to go somewhere.jpg"), row("file", "occupied", "b.jpg")});
        emit fake->announced(interrupted(2));
        QTRY_VERIFY_WITH_TIMEOUT(opened() && focused("restartClose"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(h->window->size(), kSmall, kWait);
        (void)h->window->grabWindow();
        const QRectF window(QPointF{}, QSizeF(kSmall));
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
        QVERIFY(QMetaObject::invokeMethod(list(), "positionViewAtIndex", Q_ARG(int, 10), Q_ARG(int, 1)));  // 1: ListView.Center
        (void)h->window->grabWindow();                  // runs the pending layout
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
        QVERIFY(icon() && icon()->isVisible());
        QVERIFY(sceneRect(list()).contains(sceneRect(icon())));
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
