// KEPT-FILES-CLEAR: the button that moves the earlier versions of a folder to the trash together, in the window for kept files and through the
// shipped Main.qml. Most cases use a stand-in for the report service; the last one uses the real service on a real journal with a fake trash.
#include "operation_journal_internal.hpp"   // first: it brings the journal's header and, on Windows, windows.h without min and max
#include "ui_test_support.hpp"
#include "copy_safety_test_support.hpp"
#include "mutation_journal.hpp"
#include "restart_report.hpp"
#include <QAccessible>
#include <QElapsedTimer>
#include <QMetaMethod>
#include <QPointer>
#include <QTranslator>
#include <algorithm>
#include <memory>

using namespace glancelot;
using cstest::entriesIn;
using cstest::writeBytes;
namespace {
constexpr int kWait = 10000;
const QSize kLarge(1280, 800), kSmall(540, 360);
}

class FakeClearReport : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state MEMBER state NOTIFY keptChanged)
    Q_PROPERTY(QVariantList kept MEMBER kept NOTIFY keptChanged)
    Q_PROPERTY(int filesNotListed MEMBER none NOTIFY keptChanged)
    Q_PROPERTY(int versionsNotListed MEMBER none NOTIFY keptChanged)
    Q_PROPERTY(QVariantList unclear MEMBER unclear NOTIFY keptChanged)
    Q_PROPERTY(bool empty READ empty NOTIFY keptChanged)
    Q_PROPERTY(bool busy MEMBER busy NOTIFY busyChanged)
    Q_PROPERTY(int movingTotal MEMBER movingTotal NOTIFY movingChanged)
    Q_PROPERTY(int movingDone MEMBER movingDone NOTIFY movingChanged)
    Q_PROPERTY(bool movingStops MEMBER movingStops NOTIFY movingChanged)
public:
    QString state{"ready"};
    QVariantList kept, unclear;
    int none{};
    bool busy{}, movingStops{}, refuses{};
    int movingTotal{}, movingDone{}, stops{};
    QList<QStringList> asked;
    QStringList single;
    quint64 last{};
    bool empty() const { return kept.isEmpty(); }

    Q_INVOKABLE void check() {}
    Q_INVOKABLE void refresh() {}
    Q_INVOKABLE void announcementShown() {}
    Q_INVOKABLE quint64 moveToTrash(const QString& operation, int, const QString&, const QString&) { single << operation; return ++last; }
    Q_INVOKABLE quint64 moveAllToTrash(const QStringList& marks) {
        asked << marks;
        if (refuses) return 0;
        movingTotal = int(marks.size()); movingDone = 0; movingStops = false; busy = true;
        emit movingChanged(); emit busyChanged();
        return ++last;
    }
    Q_INVOKABLE void stopMoving() { ++stops; movingStops = true; emit movingChanged(); }

    void set(const QVariantList& rows) { kept = rows; emit keptChanged(); }
    void step(int done) { movingDone = done; emit movingChanged(); }
    void answer(int moved, int notTried, const QVariantList& stayed = {}, const QString& code = {}) { // in the order of the real one
        movingTotal = movingDone = 0; movingStops = false;
        emit movingChanged();
        emit keptChanged();
        const bool ok = code.isEmpty() && notTried == 0 && stayed.isEmpty();
        QVariantMap result{{"action", "trashAll"}, {"ok", ok}, {"detail", ""}, {"code", !code.isEmpty() ? code : ok ? "ok" : notTried ? "cancelled" : "conflict"}};
        if (code.isEmpty()) { result["moved"] = moved; result["notTried"] = notTried; result["stayed"] = stayed; }
        emit finished(last, result);
        busy = false;
        emit busyChanged();
    }
signals:
    void keptChanged();
    void busyChanged();
    void movingChanged();
    void announced(const QVariantMap& report);
    void finished(quint64 id, const QVariantMap& result);
    void shown(quint64 id, bool opened);
    void journalFull();
};

namespace {
QStringList heard;
struct Announcements { // what a screen reader is told while this exists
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
struct Longer : QTranslator { // every text is longer, as in many languages
    bool isEmpty() const override { return false; }
    QString translate(const char*, const char* source, const char*, int) const override {
        const QString text = QString::fromUtf8(source);
        return "[" + text + " " + QString(text.size() * 2 / 5, QChar(0x2022)) + "]";
    }
};
QString markOf(const QString& name) { return "mark of " + name; }
QVariantMap row(const QString& name, const QString& folder, bool driveError = false) {
    return {{"operation", "1"}, {"index", 0}, {"type", "file"}, {"state", folder.isEmpty() ? "free" : "occupied"}, {"name", name}, {"path", folder + "/.held-" + name}, {"original", folder + "/" + name},
            {"canPutBack", folder.isEmpty()}, {"canTrash", true}, {"canSaveCopy", false}, {"copies", 1}, {"openCopies", 0}, {"otherDrive", false}, {"seen", false}, {"mark", markOf(name)},
            {"temporaries", 0}, {"temporary", ""}, {"folder", folder}, {"driveError", driveError}};
}
QVariantList rows(int count, const QString& folder, const QString& start, bool driveError = false) {
    QVariantList all;
    for (int i = 0; i < count; ++i) all << row(start + QString::number(i) + ".xmp", folder, driveError);
    return all;
}
QVariantMap stay(const QString& name, const QString& code, const QString& reason = {}) { return {{"mark", markOf(name)}, {"code", code}, {"reason", reason}}; }
QRectF sceneRect(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }

struct BinTrash final : TrashBackend {
    const QString bin;
    explicit BinTrash(const QString& folder) : bin(folder) { QDir().mkpath(bin); }
    DeleteResult moveToTrash(const MutationTarget& target) override {
        const QString path = assets::detail::displayPath(target.path);
        return {target.path, QFile::rename(path, bin + "/" + QFileInfo(path).fileName()) ? DeleteOutcome::Trashed : DeleteOutcome::Failed, {}, {}};
    }
};
}

class KeptFilesClearUiTests : public QObject {
    Q_OBJECT
    QTemporaryDir config;
    std::unique_ptr<Harness> h;
    std::unique_ptr<FakeClearReport> fake;

    QObject* object(const char* name) const { return h->object(name); }
    QObject* flow() const { return object("restartReport")->property("item").value<QObject*>(); }
    QQuickItem* item(const QString& name) const { return h->window->findChild<QQuickItem*>(name); }
    bool opened(const char* dialog = "restartReportDialog") const { auto* found = object(dialog); return found && found->property("opened").toBool(); }
    bool isOpen(const char* dialog = "restartReportDialog") const { auto* found = object(dialog); return found && found->property("visible").toBool(); }
    bool shown(const QString& name) const { return item(name) && item(name)->isVisible(); }
    bool focused(const QString& name) const { return shown(name) && item(name)->hasActiveFocus(); }
    QString text(const char* name) const { return item(name) ? item(name)->property("text").toString() : QString(); }
    QString bin() const { return flow()->property("trashName").toString(); }
    QQuickItem* list() const { return item("restartList"); }
    QQuickItem* current() const { return list()->property("currentItem").value<QQuickItem*>(); }
    QString spoken(QQuickItem* of) const { auto* at = QAccessible::queryAccessibleInterface(of); return at ? at->text(QAccessible::Name) : QString(); }
    QStringList titles() const { // of all entries, from the top; a row's is its name
        QStringList all;
        const QVariant data = flow()->property("entries");
        for (const QVariant& each : (data.canConvert<QJSValue>() ? data.value<QJSValue>().toVariant() : data).toList()) {
            const QVariantMap entry = each.toMap();
            all << entry["kind"].toString() + ":" + (entry.contains("row") ? entry["row"].toMap()["name"].toString() : entry.contains("folder") ? entry["folder"].toString() : entry["text"].toString());
        }
        return all;
    }
    // The entry above the files of a folder, and its button.
    QQuickItem* group(const QString& folder) const {
        for (auto* each : namedAll(h->window, "restartEntry")) if (each->isVisible() && each->property("isGroup").toBool() && each->property("text").toString().startsWith(folder)) return each;
        return nullptr;
    }
    QQuickItem* all(const QString& folder) const {
        QQuickItem* entry = group(folder);
        for (auto* each : entry ? namedAll(h->window, "restartMoveAll") : QList<QQuickItem*>{}) if (each->isVisible() && entry->isAncestorOf(each)) return each;
        return nullptr;
    }
    void key(Qt::Key which) { QTest::keyClick(h->window, which); }
    void click(QQuickItem* target) { QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneRect(target).center().toPoint()); }
    void press(QQuickItem* target) {
        QVERIFY(target && target->isVisible() && target->isEnabled());
        target->forceActiveFocus(Qt::TabFocusReason);
        key(Qt::Key_Space);
    }
    void openWith(const QVariantList& kept) {
        fake->set(kept);
        h->viewer.trigger("kept-files");
        QTRY_VERIFY_WITH_TIMEOUT(opened() && focused("restartClose"), kWait);
        (void)h->window->grabWindow();
    }
    // Asks for a folder and says yes, with the keyboard.
    void start(const QString& folder) {
        QTRY_VERIFY_WITH_TIMEOUT(all(folder), kWait);
        press(all(folder));
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartMoveAllDialog") && focused("restartMoveAllCancel"), kWait);
        press(item("restartMoveAllConfirm"));
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartMoveAllDialog"), kWait);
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
        QVERIFY(config.isValid());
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
        h->window->resize(kLarge);
        QVERIFY(activate(*h));
        fake = std::make_unique<FakeClearReport>();
        h->viewer.setRestartReport(fake.get());
    }
    void cleanup() {
        closeAll();
        if (flow()) {
            flow()->setProperty("pending", 0);
            flow()->setProperty("movingAll", QVariant::fromValue(nullptr));
        }
        QObject* notices = object("deleteFlow");
        for (int i = 0; i < 10 && !text("deleteNotice").isEmpty(); ++i) QMetaObject::invokeMethod(notices, "closeNotice");
        h->viewer.setProperty("largeTargets", false);
        h->viewer.setRestartReport(nullptr);
        h->viewer.setProperty("textScale", 1.0);
        fake.reset();
    }
    void cleanupTestCase() { h.reset(); }

    void theStandInHasWhatTheRealServiceHas() {
        const QMetaObject &real = RestartReport::staticMetaObject, &ours = FakeClearReport::staticMetaObject;
        for (int i = ours.propertyOffset(); i < ours.propertyCount(); ++i) QVERIFY2(real.indexOfProperty(ours.property(i).name()) >= 0, ours.property(i).name());
        for (int i = ours.methodOffset(); i < ours.methodCount(); ++i)
            QVERIFY2(real.indexOfMethod(ours.method(i).methodSignature()) >= 0, ours.method(i).methodSignature());
    }
    // Files that need a look come first. The earlier versions stand together by folder, each with its own entry, and more than one with a button.
    void eachFolderHasItsButton() {
        openWith(rows(1, "/photos/one", "x") + rows(3, "/photos/trip", "a") + QVariantList{row("held.jpg", "")} + rows(2, "/photos/home", "b"));
        QCOMPARE(titles(), (QStringList{"heading:Files to look at", "row:held.jpg", "heading:Earlier photo details", "group:/photos/one", "row:x0.xmp",
                                        "group:/photos/trip", "row:a0.xmp", "row:a1.xmp", "row:a2.xmp", "group:/photos/home", "row:b0.xmp", "row:b1.xmp"}));
        QTRY_VERIFY_WITH_TIMEOUT(group("/photos/one") && all("/photos/trip") && all("/photos/home"), kWait);
        QVERIFY(!all("/photos/one"));                   // there is nothing to put together
        QCOMPARE(group("/photos/one")->property("title").toString(), QString("1 earlier version in “one”"));
        QCOMPARE(group("/photos/trip")->property("title").toString(), QString("3 earlier versions in “trip”"));
        QCOMPARE(group("/photos/trip")->property("text").toString(), QString("/photos/trip"));
        QAccessible::setActive(true);
        const auto off = qScopeGuard([] { QAccessible::setActive(false); });
        QCOMPARE(spoken(group("/photos/trip")), QString("3 earlier versions in “trip”. /photos/trip"));
        QCOMPARE(spoken(all("/photos/trip")), "Move all to " + bin() + ": 3 earlier versions in “trip”");
    }
    // The arrow keys go to the folder's entry, and Tab from there to its button, past the buttons of the other folders.
    void theButtonIsReachedWithTheKeyboard() {
        openWith(rows(2, "/photos/trip", "a") + rows(2, "/photos/home", "b"));
        QTRY_VERIFY_WITH_TIMEOUT(all("/photos/trip") && all("/photos/home"), kWait);
        QCOMPARE(current(), group("/photos/trip"));     // it is the first thing that something can be done with
        current()->forceActiveFocus(Qt::TabFocusReason);
        key(Qt::Key_Tab);
        QVERIFY(all("/photos/trip")->hasActiveFocus());
        key(Qt::Key_Tab);
        QVERIFY(focused("restartClose"));
        all("/photos/trip")->forceActiveFocus(Qt::TabFocusReason);
        key(Qt::Key_Down);                              // from the button, to the first row
        QVERIFY(current() != group("/photos/trip") && current()->hasActiveFocus());
        QVERIFY(!all("/photos/trip")->activeFocusOnTab());
        for (int presses = 0; current() != group("/photos/home") && presses < 20; ++presses) key(Qt::Key_Down);
        QVERIFY(current() == group("/photos/home") && current()->hasActiveFocus());
        int stops = 0;                                  // Tab stops at the current entry, and at none that was it before
        for (auto* each : namedAll(h->window, "restartEntry")) stops += each->isVisible() && each->activeFocusOnTab();
        QCOMPARE(stops, 1);
        key(Qt::Key_Tab);
        QVERIFY(all("/photos/home")->hasActiveFocus());
        key(Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartMoveAllDialog"), kWait);
        QVERIFY2(text("restartMoveAllText").contains("/photos/home"), qPrintable(text("restartMoveAllText")));
    }
    // The button of a folder that isn't the current entry works with one click, and makes it the current one.
    void oneClickIsEnough() {
        openWith(rows(2, "/photos/trip", "a") + rows(2, "/photos/home", "b"));
        QTRY_VERIFY_WITH_TIMEOUT(all("/photos/home"), kWait);
        click(all("/photos/home"));
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartMoveAllDialog"), kWait);
        QVERIFY(text("restartMoveAllText").contains("/photos/home"));
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartMoveAllDialog") && current()->hasActiveFocus(), kWait);
        QCOMPARE(current(), group("/photos/home"));
        QVERIFY(opened() && fake->asked.isEmpty());
    }
    // The list is read again just after the window has opened, and that must not swallow a press that is on its way.
    void aPressOutlivesTheSameList_data() {
        QTest::addColumn<bool>("mouse"); QTest::addColumn<bool>("seen");
        QTest::newRow("key") << false << false;
        QTest::newRow("mouse") << true << false;
        QTest::newRow("key, and the rows count as seen now") << false << true;      // as after the window has opened on something new
        QTest::newRow("mouse, and the rows count as seen now") << true << true;
    }
    void aPressOutlivesTheSameList() {
        QFETCH(bool, mouse); QFETCH(bool, seen);
        openWith(rows(3, "/photos/trip", "a") + rows(2, "/photos/home", "b"));
        QTRY_VERIFY_WITH_TIMEOUT(all("/photos/home"), kWait);
        const QPointer<QQuickItem> button = all("/photos/home");
        const QPoint at = sceneRect(button).center().toPoint();
        button->forceActiveFocus(Qt::TabFocusReason);
        if (mouse) QTest::mousePress(h->window, Qt::LeftButton, {}, at); else QTest::keyPress(h->window, Qt::Key_Space);
        QVariantList again;
        for (const QVariant& each : std::as_const(fake->kept)) { QVariantMap one = each.toMap(); one["seen"] = seen; again << one; }
        fake->set(again);
        QCoreApplication::processEvents();
        QVERIFY(button && button->hasActiveFocus());
        if (mouse) QTest::mouseRelease(h->window, Qt::LeftButton, {}, at); else QTest::keyRelease(h->window, Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartMoveAllDialog") && focused("restartMoveAllCancel"), kWait);
        QVERIFY(text("restartMoveAllText").contains("/photos/home"));
    }
    // For a record whose place is away it does change something: there is nothing more to hide.
    void aSeenRecordChangesItsActions() {
        QVariantMap record = row("held.jpg", "");
        record["type"] = QString("record");
        record["state"] = QString("away");
        record["canPutBack"] = record["canTrash"] = false;
        // By the items on the screen: a button that a Repeater makes isn't found by its name from the window.
        const auto offered = [this] { const auto found = namedAll(h->window, "restart-hide"); return std::any_of(found.begin(), found.end(), [](const QQuickItem* each) { return each->isVisible(); }); };
        openWith({record});
        QTRY_VERIFY_WITH_TIMEOUT(offered(), kWait);
        record["seen"] = true;
        fake->set({record});
        QTRY_VERIFY_WITH_TIMEOUT(!offered(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(current() && current()->isVisible() && current()->property("open").toBool(), kWait);      // and its row is still there, and open
    }
    // The window compares the lists itself, so the time goes into the log. There is no tight limit, because the computer may be busy.
    void aVeryLongListIsReadAgain() {
        QVariantList many = rows(RestartReport::kMaxKept, "/photos/trip", "a");
        openWith(many);
        QTRY_VERIFY_WITH_TIMEOUT(all("/photos/trip"), kWait);
        const QPointer<QQuickItem> button = all("/photos/trip");
        QElapsedTimer clock;
        clock.start();
        fake->set(many);
        const qint64 same = clock.restart();
        QCoreApplication::processEvents();
        QVERIFY(button);
        QVariantMap last = many.last().toMap();
        last["state"] = QString("changed");
        many.last() = last;
        clock.restart();
        fake->set(many);
        const qint64 other = clock.elapsed();
        qInfo("%d rows: %lld ms for the same list, %lld ms when the last row is another", RestartReport::kMaxKept, static_cast<long long>(same), static_cast<long long>(other));
        QVERIFY(same < kWait && other < kWait);
    }
    // It names the number and the folder, and what comes into the list while it is open isn't moved with the others.
    void theQuestionNamesWhatItIsAbout() {
        openWith(rows(3, "/photos/trip", "a"));
        QTRY_VERIFY_WITH_TIMEOUT(all("/photos/trip"), kWait);
        press(all("/photos/trip"));
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartMoveAllDialog") && focused("restartMoveAllCancel"), kWait);
        QCOMPARE(object("restartMoveAllDialog")->property("title").toString(), "Move 3 earlier versions to the " + bin() + "?");
        QVERIFY2(text("restartMoveAllText").contains("in this folder: /photos/trip\n"), qPrintable(text("restartMoveAllText")));
        QVERIFY(flag(*h, "modalOpen"));
        fake->set(rows(5, "/photos/trip", "a"));
        QCoreApplication::processEvents();
        QVERIFY(focused("restartMoveAllCancel"));
        QCOMPARE(object("restartMoveAllDialog")->property("title").toString(), "Move 3 earlier versions to the " + bin() + "?");
        press(item("restartMoveAllCancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartMoveAllDialog"), kWait);
        QVERIFY(fake->asked.isEmpty());
        fake->set(rows(3, "/photos/trip", "a"));
        QTRY_VERIFY_WITH_TIMEOUT(all("/photos/trip"), kWait);
        press(all("/photos/trip"));
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartMoveAllDialog") && focused("restartMoveAllCancel"), kWait);
        fake->set(rows(5, "/photos/trip", "a"));
        press(item("restartMoveAllConfirm"));
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen("restartMoveAllDialog"), kWait);
        QCOMPARE(fake->asked, (QList<QStringList>{{markOf("a0.xmp"), markOf("a1.xmp"), markOf("a2.xmp")}}));
        QVERIFY(fake->single.isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(current()->hasActiveFocus(), kWait);
    }
    void progressAndCancel() {
        const Announcements listening;
        openWith(rows(300, "/photos/trip", "a") + rows(2, "/photos/home", "b"));
        QVERIFY(!shown("restartStop") && !shown("restartProgress"));
        start("/photos/trip");
        QTRY_VERIFY_WITH_TIMEOUT(heard.contains("Moving 300 files to the " + bin() + "."), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(shown("restartStop") && shown("restartProgress"), kWait);      // after a moment
        fake->step(120);
        QTRY_COMPARE_WITH_TIMEOUT(text("restartStatusText"), "Moving to the " + bin() + ": 120 of 300", kWait);
        QCOMPARE(item("restartProgress")->property("position").toReal(), 0.4);
        QVERIFY(heard.filter("120").isEmpty());                             // not each step
        QTRY_VERIFY_WITH_TIMEOUT(all("/photos/trip") && !all("/photos/trip")->isEnabled(), kWait);      // one thing at a time
        QVERIFY(item("restartClose")->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(current()->hasActiveFocus(), kWait);       // nobody is taken to the button
        key(Qt::Key_Tab);
        QVERIFY(focused("restartStop"));
        key(Qt::Key_Space);
        QCOMPARE(fake->stops, 1);
        QTRY_COMPARE_WITH_TIMEOUT(text("restartStatusText"), QString("Stopping after this file…"), kWait);
        QCOMPARE(heard.last(), QString("Stopping after this file…"));
        QVERIFY(!item("restartStop")->isEnabled() && current()->hasActiveFocus());
        fake->kept = rows(179, "/photos/trip", "a") + rows(2, "/photos/home", "b");
        fake->answer(121, 179);
        QTRY_COMPARE_WITH_TIMEOUT(text("restartStatusText"), "Stopped. Moved to the " + bin() + ": 121. Not moved: 179.", kWait);
        QCOMPARE(heard.last(), text("restartStatusText"));
        QVERIFY(!shown("restartStop") && !shown("restartProgress"));
        QTRY_VERIFY_WITH_TIMEOUT(all("/photos/trip") && all("/photos/trip")->isEnabled(), kWait);
        QVERIFY(current()->hasActiveFocus());
    }
    // The answer comes while the button to cancel has the keyboard: it goes to the list, and isn't lost.
    void theKeyboardStaysInTheWindow() {
        openWith(rows(2, "/photos/trip", "a") + rows(2, "/photos/home", "b"));
        start("/photos/trip");
        QTRY_VERIFY_WITH_TIMEOUT(shown("restartStop"), kWait);
        item("restartStop")->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(focused("restartStop"));
        fake->kept = rows(2, "/photos/home", "b");
        fake->answer(2, 0);
        QTRY_VERIFY_WITH_TIMEOUT(current() && current()->hasActiveFocus(), kWait);
        QCOMPARE(text("restartStatusText"), "2 earlier versions were moved to the " + bin() + ".");
    }
    // What stayed says why: at the folder for all with the same reason, and at each file.
    void whatStayedSaysWhy() {
        openWith(rows(5, "/photos/trip", "a"));
        start("/photos/trip");
        fake->kept = rows(3, "/photos/trip", "a");
        fake->answer(2, 0, {stay("a0.xmp", "stays", "noSidecar"), stay("a1.xmp", "stays", "noSidecar"), stay("a2.xmp", "notTrashed")});
        QTRY_COMPARE_WITH_TIMEOUT(text("restartStatusText"), "Moved to the " + bin() + ": 2. Not moved: 3. The list says why.", kWait);
        const QString needed = "The current file can't be read in full, so this earlier version may still be needed.", none = "The " + bin() + " didn't take it. Try again, or move it by itself.";  // two went, so there is one
        QTRY_VERIFY_WITH_TIMEOUT(group("/photos/trip"), kWait);
        QCOMPARE(group("/photos/trip")->property("text").toString(), "/photos/trip\nNot moved: 2. " + needed + "\nNot moved: 1. " + none);
        current()->forceActiveFocus(Qt::TabFocusReason);
        for (int presses = 0; text("restartStatusText").size() > 0 && !current()->property("isRow").toBool() && presses < 20; ++presses) key(Qt::Key_Down);
        QVERIFY(current()->property("open").toBool());
        QAccessible::setActive(true);
        const auto off = qScopeGuard([] { QAccessible::setActive(false); });
        QVERIFY2(spoken(current()).contains(needed), qPrintable(spoken(current())));
        for (const auto& [code, reason, said] : std::initializer_list<std::tuple<const char*, const char*, const char*>>{
                 {"stays", "driveError", "start Glancelot again"}, {"noTrash", "", "so the others weren't tried. The drive may not have one."}, {"notTrashed", "", "didn't take it. The drive may not have one."},
                 {"stays", "otherContent", "look at it first"}, {"changed", "", "has changed since"}, {"notTrashed", "pathTooLong", "too long"},
                 {"notTrashed", "link", "through a link"}, {"notTrashed", "unsupportedPath", "a dot or a space"}, {"notTrashed", "notChecked", "couldn't be checked"},
                 {"busy", "", "in use"}, {"unwritable", "", "can't be written to"}, {"conflict", "", "something has changed"}, {"damaged", "", "can't be read"}}) {
            start("/photos/trip");
            fake->answer(0, 0, {stay("a0.xmp", QString(code), QString(reason))});
            QTRY_VERIFY2_WITH_TIMEOUT(group("/photos/trip") && group("/photos/trip")->property("text").toString().contains(said), said, kWait);
            QCOMPARE(group("/photos/trip")->property("text").toString().count("Not moved"), 1);     // and what was said before is gone
        }
    }
    // A file that is gone by then has no row that could say why, so the result counts it by itself.
    void whatIsGoneIsCountedByItself_data() {
        QTest::addColumn<int>("listed"); QTest::addColumn<int>("notTried"); QTest::addColumn<QString>("said"); QTest::addColumn<bool>("partly");
        QTest::newRow("only-gone") << 0 << 0 << QString("Moved to the %1: 1. No longer in the list: 2.") << false;
        QTest::newRow("one-listed") << 1 << 0 << QString("Moved to the %1: 1. Not moved: 1. The list says why. No longer in the list: 2.") << false;
        QTest::newRow("stopped") << 1 << 3 << QString("Stopped. Moved to the %1: 1. Not moved: 4. No longer in the list: 2.") << false;
        QTest::newRow("not-known-now") << 0 << 0 << QString("Moved to the %1: 1. Not moved: 2. The list says why.") << true;
    }
    void whatIsGoneIsCountedByItself() {
        QFETCH(int, listed); QFETCH(int, notTried); QFETCH(QString, said); QFETCH(bool, partly);
        openWith(rows(7, "/photos/trip", "a") + rows(1, "/photos/home", "b"));
        start("/photos/trip");
        QVariantList stayed{stay("a5.xmp", "changed"), stay("a6.xmp", "conflict")};
        if (listed > 0) stayed << stay("a0.xmp", "notTrashed");
        fake->kept = rows(listed + notTried, "/photos/trip", "a") + rows(1, "/photos/home", "b");
        if (partly) fake->state = "partly";                     // a record is in use, so its files have no rows for the moment
        fake->answer(1, notTried, stayed);
        QTRY_COMPARE_WITH_TIMEOUT(text("restartStatusText"), said.arg(bin()), kWait);
        QVERIFY(flow()->property("statusBad").toBool());     // it isn't known why, so it doesn't look like a success
    }
    // The reason is there before anybody asks.
    void aFolderWithAnErrorOfItsDriveIsOff() {
        openWith(rows(3, "/photos/trip", "a", true) + rows(2, "/photos/home", "b"));
        QTRY_VERIFY_WITH_TIMEOUT(all("/photos/trip") && all("/photos/home"), kWait);
        QVERIFY(!all("/photos/trip")->isEnabled() && all("/photos/home")->isEnabled());
        QVERIFY(group("/photos/trip")->property("text").toString().contains("The drive reported an error for this folder"));
        QVERIFY(group("/photos/trip")->property("text").toString().contains("start Glancelot again"));
        QVERIFY(!group("/photos/home")->property("text").toString().contains("error"));
        fake->set(rows(3, "/photos/trip", "a"));
        QTRY_VERIFY_WITH_TIMEOUT(all("/photos/trip") && all("/photos/trip")->isEnabled(), kWait);
    }
    // Closed meanwhile: it goes on, a window that is opened again shows it, and the result comes as a notice.
    void itGoesOnWithoutTheWindow() {
        openWith(rows(4, "/photos/trip", "a"));
        start("/photos/trip");
        QTRY_VERIFY_WITH_TIMEOUT(shown("restartStop"), kWait);
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
        QCOMPARE(fake->stops, 0);
        fake->step(3);
        h->viewer.trigger("kept-files");
        QTRY_VERIFY_WITH_TIMEOUT(opened() && shown("restartStop"), kWait);
        QCOMPARE(text("restartStatusText"), "Moving to the " + bin() + ": 3 of 4");
        key(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(), kWait);
        fake->kept = rows(1, "/photos/trip", "a");
        fake->answer(3, 0, {stay("a0.xmp", "stays", "otherContent")});
        QTRY_COMPARE_WITH_TIMEOUT(text("deleteNotice"), "“trip”: Moved to the " + bin() + ": 3. Not moved: 1. The list says why.", kWait);
        h->viewer.trigger("kept-files");
        QTRY_VERIFY_WITH_TIMEOUT(opened() && group("/photos/trip"), kWait);
        QVERIFY(group("/photos/trip")->property("text").toString().contains("look at it first"));       // the list still says why
    }
    void itCannotStart() {
        openWith(rows(2, "/photos/trip", "a"));
        fake->refuses = true;
        start("/photos/trip");
        QTRY_COMPARE_WITH_TIMEOUT(text("restartStatusText"), QString("That can't be done right now."), kWait);
        fake->refuses = false;
        start("/photos/trip");
        fake->answer(0, 0, {}, "unavailable");
        QTRY_VERIFY_WITH_TIMEOUT(text("restartStatusText").contains("settings can't be used"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(all("/photos/trip")->isEnabled(), kWait);
    }
    void itFitsASmallWindowWithLargeText_data() {
        QTest::addColumn<qreal>("scale"); QTest::addColumn<bool>("large");
        QTest::newRow("normal") << 1.0 << false;
        QTest::newRow("double") << 2.0 << false;
        QTest::newRow("double-large-longer") << 2.0 << true;
    }
    void itFitsASmallWindowWithLargeText() {
        QFETCH(qreal, scale); QFETCH(bool, large);
        Longer longer;
        const auto back = qScopeGuard([&] { if (large) { QCoreApplication::removeTranslator(&longer); h->engine.retranslate(); } });
        if (large) { QVERIFY(QCoreApplication::installTranslator(&longer)); h->engine.retranslate(); }
        h->window->resize(kSmall);
        h->viewer.setProperty("textScale", scale);
        h->viewer.setProperty("largeTargets", large);
        QTRY_COMPARE_WITH_TIMEOUT(h->window->size(), kSmall, kWait);
        const QString folder = "/photos/a folder with quite a long name that has to go somewhere/2026-12-31 and a day";
        const QRectF window(QPointF{}, QSizeF(kSmall));
        const auto inside = [&](const QRectF& outer, QQuickItem* each) { (void)h->window->grabWindow(); return each && each->isVisible() && outer.adjusted(-1, -1, 1, 1).contains(sceneRect(each)); };
        openWith(rows(300, folder, "a"));
        QTRY_VERIFY_WITH_TIMEOUT(all(folder), kWait);
        all(folder)->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(inside(sceneRect(list()), all(folder)), kWait);
        key(Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(opened("restartMoveAllDialog"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(inside(window, item("restartMoveAllCancel")) && inside(window, item("restartMoveAllConfirm")), kWait);
        press(item("restartMoveAllConfirm"));
        QTRY_VERIFY_WITH_TIMEOUT(shown("restartStop"), kWait);
        fake->step(120);
        for (const bool stops : {false, true}) {
            if (stops) fake->stopMoving();
            for (const char* each : {"restartStop", "restartProgress", "restartStatusText", "restartClose"}) QTRY_VERIFY2_WITH_TIMEOUT(inside(window, item(each)), each, kWait);
            const QRectF stop = sceneRect(item("restartStop"));
            QVERIFY(!stop.intersects(sceneRect(item("restartProgress"))) && !stop.intersects(sceneRect(item("restartStatusText"))) && !stop.intersects(sceneRect(item("restartClose"))));
            QVERIFY2(list()->height() >= list()->property("closedHeight").toReal(),     // and the list is still of use
                     qPrintable(QString("%1 of %2, status %3").arg(list()->height()).arg(list()->property("closedHeight").toReal()).arg(item("restartStatusText")->height())));
            if (!large && !stops) QCOMPARE(text("restartStatusText"), scale > 1 ? QString("120 of 300") : "Moving to the " + bin() + ": 120 of 300");
        }
        fake->answer(300, 0);
        QTRY_VERIFY_WITH_TIMEOUT(!shown("restartStop"), kWait);
    }
    // With the real service: three go, the fourth has no sidecar that can be read, and a photo is never touched.
    void filesAreMovedThroughTheWindow() {
        QTemporaryDir temp;
        const QString photos = QDir::cleanPath(temp.filePath("photos")), folder = QDir::cleanPath(temp.filePath("profile/journal")), trash = temp.filePath("bin");
        QVERIFY(QDir().mkpath(photos));
        QVERIFY(writeBytes(photos + "/0.jpg", "a photo"));
        for (int n = 0; n < 4; ++n) {
            const auto journal = journal::OperationJournal::open(folder, nullptr);
            QVERIFY(journal);
            journal::OperationHeader header;
            header.kind = journal::Kind::SidecarWrite; header.itemCount = 1; header.totalPathBytes = 2000;
            const auto operation = journal->begin(header, nullptr);
            QVERIFY(operation);
            journal::ItemIntent i;
            std::error_code error;
            i.kind = header.kind;
            i.target = photos + QString("/%1.jpg.xmp").arg(n);
            QVERIFY(writeBytes(i.target, "<earlier/>"));
            i.source = mutation_journal::snapshotOf(*snapshotTarget(assets::detail::nativePath(i.target), error));
            i.partialPath = photos + QString("/.~gl0000000%1.tmp").arg(n);
            i.backupPath = photos + QString("/.~gb0000000%1.tmp").arg(n);
            i.preimagePath = operation->preimagePathFor(0);
            QVERIFY(operation->recordIntents({i}).code == journal::Code::Ok);
            QVERIFY(writeBytes(i.partialPath, n == 3 ? "" : "<now/>"));
            QVERIFY(operation->sealPreimage(0).code == journal::Code::Ok);
            QVERIFY(QFile::rename(i.target, i.backupPath) && QFile::rename(i.partialPath, i.target));
            journal::ItemOutcome outcome;
            QVERIFY(operation->recordOutcomes({outcome}).code == journal::Code::Ok);
            QVERIFY(operation->setState(journal::State::Completed).code == journal::Code::Ok);
        }
        RestartReport real;
        const auto nothing = qScopeGuard([&] { closeAll(); h->viewer.setRestartReport(fake.get()); }); // before the service goes
        real.install(folder, std::make_shared<BinTrash>(trash));
        h->viewer.setRestartReport(&real);
        real.check();
        QTRY_VERIFY_WITH_TIMEOUT(!real.busy() && !real.empty(), 30000);
        h->viewer.trigger("kept-files");
        QTRY_VERIFY_WITH_TIMEOUT(opened() && focused("restartClose") && !real.busy(), 30000);     // it reads the list again when it opens
        (void)h->window->grabWindow();
        const QString shownFolder = QDir::toNativeSeparators(photos);
        start(shownFolder);
        QTRY_COMPARE_WITH_TIMEOUT(text("restartStatusText"), "Moved to the " + bin() + ": 3. Not moved: 1. The list says why.", 30000);
        QCOMPARE(entriesIn(trash).size(), 3);
        QCOMPARE(entriesIn(photos), (QStringList{".~gb00000003.tmp", "0.jpg", "0.jpg.xmp", "1.jpg.xmp", "2.jpg.xmp", "3.jpg.xmp"}));
        QTRY_VERIFY_WITH_TIMEOUT(group(shownFolder) && !all(shownFolder), kWait);
        QVERIFY(group(shownFolder)->property("text").toString().contains("can't be read in full"));
        QTRY_VERIFY_WITH_TIMEOUT(!real.busy(), 30000);
    }
};

QTEST_MAIN(KeptFilesClearUiTests)
#include "kept_files_clear_ui_tests.moc"
