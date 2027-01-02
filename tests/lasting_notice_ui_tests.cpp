// COPY-DURABLE: the notice that stays until it is closed, through the shipped ui/Main.qml: how it ends, where it is, and how the
// keyboard gets there. One window for all cases. Generated files only.
#include "copy_safety.hpp"
#include "glancelot/copy_move_service.hpp"
#include "ui_test_support.hpp"
#include <QAccessible>
#include <QSemaphore>
#include <memory>

using namespace glancelot;
namespace {
constexpr int kWait = 10000;
const QSize kLarge(1180, 780);
struct NoTrash final : TrashBackend { // nothing here deletes
    DeleteResult moveToTrash(const MutationTarget& target) override { return {target.path, DeleteOutcome::Failed, "not in this test"}; }
};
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
QRectF sceneRect(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
}

class LastingNoticeUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir config, files;
    std::unique_ptr<Media> media;
    std::unique_ptr<Harness> h;
    QObject *flow{}, *timer{};
    QQuickItem *notice{}, *close{}, *progress{};
    int cases{0};

    QString text() const { return notice->property("text").toString(); }
    bool call(const char* function, const QString& words, const char* kind) const {
        return QMetaObject::invokeMethod(flow, function, Q_ARG(QVariant, words), Q_ARG(QVariant, QString(kind)));
    }
    bool closeNotice() const { return QMetaObject::invokeMethod(flow, "closeNotice"); }
    // Copies one small file into a new folder. The slow-plan progress is out of the way, whatever else the machine does.
    void startPaste() {
        const QString from = files.filePath("a.bin"), to = files.filePath(QString("to%1").arg(++cases));
        QFile file(from);
        QVERIFY(QDir().mkpath(to) && file.open(QIODevice::WriteOnly) && file.write("generated") == 9);
        file.close();
        QObject* transfers = h->object("transferFlow");
        transfers->setProperty("progressDelay", 3600000);
        QVERIFY(QMetaObject::invokeMethod(transfers, "markCopy", Q_ARG(QVariant, QStringList{from})));
        QVERIFY(QMetaObject::invokeMethod(transfers, "paste", Q_ARG(QVariant, to)));
    }
    void show(const QString& view) {
        h->viewer.trigger(view);
        const bool both = view == "view-combined";
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "combinedMode") == both && (both || flag(*h, "gridMode") == (view == "view-grid")), kWait);
        QCoreApplication::processEvents();                                               // the view takes the focus a little later
    }
    static QString nameOf(QQuickItem* item) {
        QString name;
        for (QQuickItem* at = item; at && name.isEmpty(); at = at->parentItem()) name = at->objectName();
        return QString("%1 in %2").arg(item ? item->metaObject()->className() : "nothing", name);
    }
    // Real Tab keys until the close button has the keyboard. Every one has to move it, and then nothing on the way keeps it.
    void tabToClose() {
        QStringList way;
        for (int i = 0; i < 200 && !close->hasActiveFocus(); ++i) {
            QMetaObject::invokeMethod(h->window, "wakeHud");                             // what hides by itself is on screen
            QQuickItem* const before = h->window->activeFocusItem();
            way << nameOf(before);
            QTest::keyClick(h->window, Qt::Key_Tab);
            QTRY_VERIFY2_WITH_TIMEOUT(h->window->activeFocusItem() != before, qPrintable("Tab does nothing at the end of: " + way.join(", ")), kWait);
        }
        QVERIFY2(close->hasActiveFocus(), qPrintable(way.join(", ")));
    }
private slots:
    void initTestCase() {
        QVERIFY(config.isValid() && files.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        media = std::make_unique<Media>(2, QSize(320, 200));
        h = std::make_unique<Harness>(std::make_unique<NoTrash>());
        QVERIFY(h->window);
        h->window->resize(kLarge);
        QVERIFY(openFolder(*h, *media) && activate(*h));
        flow = h->object("deleteFlow");
        timer = h->object("deleteNoticeTimer");
        notice = named(h->window, "deleteNotice");
        close = named(h->window, "deleteNoticeClose");
        progress = named(h->window, "transferHud");
        QVERIFY(flow && timer && notice && close && progress);
    }
    void cleanup() {
        copy_safety::setFaultHookForTesting({});
        if (!progress) return;
        QTRY_VERIFY_WITH_TIMEOUT(!h->object("transferFlow")->property("awaitingBatch").toBool() && !progress->isVisible(), kWait);
        flow->setProperty("noticeText", QString());
        for (int i = 0; i < 10 && !text().isEmpty(); ++i) QVERIFY(closeNotice());
        QCOMPARE(text(), QString());
        timer->setProperty("interval", 6000);
        QGuiApplication::setLayoutDirection(Qt::LeftToRight);
        h->viewer.setTextScale(1);
        h->viewer.setTreeVisible(true);
        h->viewer.setFilmstripVisible(false);
        if (h->window->visibility() == QWindow::FullScreen) h->viewer.trigger("fullscreen");
        QTRY_VERIFY_WITH_TIMEOUT(h->window->visibility() != QWindow::FullScreen, kWait);
        h->window->resize(kLarge);
    }
    void cleanupTestCase() { h.reset(); }

    // It asks for something, so it stays until it is closed, by mouse or keyboard. A short one in between doesn't end it.
    void aNoticeThatAsksForSomethingStays_data() {
        QTest::addColumn<QString>("view");
        QTest::addColumn<bool>("filmstrip");
        QTest::newRow("photo") << "view-preview" << false;
        QTest::newRow("photo with the filmstrip") << "view-preview" << true;
        QTest::newRow("grid") << "view-grid" << false;
        QTest::newRow("both") << "view-combined" << false;
    }
    void aNoticeThatAsksForSomethingStays() {
        QFETCH(QString, view);
        QFETCH(bool, filmstrip);
        h->viewer.setTreeVisible(true);                                                  // Tab goes through it as well
        h->viewer.setFilmstripVisible(filmstrip);
        show(view);
        if (QTest::currentTestFailed()) return;
        const QString brief = "A short one.";
        timer->setProperty("interval", 1);
        QVERIFY(call("showNotice", brief, "info"));                                      // alone, it goes
        QTRY_VERIFY_WITH_TIMEOUT(!notice->isVisible(), kWait);
        copy_safety::setFaultHookForTesting([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::SyncUnsupported; });
        const Announcements listening;
        startPaste();
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), kWait);
        const QString kept = text();
        QVERIFY2(kept.contains("couldn't confirm that every file is saved"), qPrintable(kept));
        QVERIFY(announced.contains(kept));
        QVERIFY(!timer->property("running").toBool());
        QVERIFY(close->isVisible() && !close->hasActiveFocus());
        timer->setProperty("interval", 3600000);
        QVERIFY(call("showNotice", brief, "info"));
        QCOMPARE(text(), brief);
        QVERIFY(close->isVisible());
        timer->setProperty("interval", 1);                                               // its time is over
        QTRY_COMPARE_WITH_TIMEOUT(text(), kept, kWait);
        QVERIFY(notice->isVisible());
        // Tab reaches the button, and goes on from it.
        if (view == "view-combined") {
            focusCanvas(*h);
            QCoreApplication::processEvents();
            QVERIFY(h->canvas()->hasActiveFocus());
            QTest::keyClick(h->window, Qt::Key_Tab);
            QVERIFY(close->hasActiveFocus());
            QTest::keyClick(h->window, Qt::Key_Tab);
            QVERIFY(!close->hasActiveFocus() && !h->canvas()->hasActiveFocus());
            QTest::keyClick(h->window, Qt::Key_Backtab, Qt::ShiftModifier);
            QVERIFY(close->hasActiveFocus());
            QTest::keyClick(h->window, Qt::Key_Backtab, Qt::ShiftModifier);
            QCoreApplication::processEvents();                                           // the window sets that focus once more, a little later
            QVERIFY(h->canvas()->hasActiveFocus());
            QTest::keyClick(h->window, Qt::Key_Tab);
            QVERIFY(close->hasActiveFocus());
        } else {
            QVERIFY(QMetaObject::invokeMethod(h->window, "focusContent"));
            QCoreApplication::processEvents();
            QVERIFY(!close->hasActiveFocus());
            tabToClose();
            if (QTest::currentTestFailed()) return;
        }
        QCOMPARE(close->property("text").toString(), QString("Close this message"));
        QTest::keyClick(h->window, Qt::Key_Return);
        QVERIFY(!notice->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(!close->hasActiveFocus(), kWait);                       // the keyboard is back at the photos
        QVERIFY(call("showNotice", brief, "info"));                                      // and the text doesn't come again
        QTRY_VERIFY_WITH_TIMEOUT(!notice->isVisible(), kWait);
        QCOMPARE(text(), QString());
    }
    // After an error a restart helps, so the notice says it.
    void afterAnErrorTheNoticeSaysWhatToDo() {
        show("view-grid");
        if (QTest::currentTestFailed()) return;
        copy_safety::askAboutFolder(files.path(), [](bool) { return true; });
        startPaste();
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), kWait);
        QCOMPARE(text(), QString("Copied, but Glancelot couldn't confirm that every file is saved, because the drive reported an error. Check the copies before you delete the originals. Free some space if the drive is full, then restart Glancelot."));
        QVERIFY(close->isVisible());
    }
    // Escape on its close button closes the notice and does nothing else: the grid stays, and so does full screen.
    void escapeClosesTheNoticeOnly_data() {
        QTest::addColumn<bool>("fullScreen");
        QTest::newRow("in the grid") << false;
        QTest::newRow("in full screen") << true;
    }
    void escapeClosesTheNoticeOnly() {
        QFETCH(bool, fullScreen);
        show("view-grid");
        if (QTest::currentTestFailed()) return;
        if (fullScreen) {
            h->viewer.trigger("fullscreen");
            QTRY_COMPARE_WITH_TIMEOUT(h->window->visibility(), QWindow::FullScreen, kWait);
        }
        const Announcements listening;
        const auto icon = [&] { return named(h->window, "deleteNoticeIcon")->property("name").toString(); };
        QVERIFY(call("keepNotice", "The first one.", "alert") && call("keepNotice", "Another one.", "info"));
        QVERIFY(call("keepNotice", "The first one.", "alert") && call("keepNotice", "A third one.", "info"));
        QCOMPARE(text(), QString("The first one."));                                     // nobody has read it yet, so the others wait
        QCOMPARE(icon(), QString("alert"));
        QTRY_VERIFY_WITH_TIMEOUT(announced.contains("A third one."), kWait);             // each is spoken when it comes
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), kWait);
        close->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(close->hasActiveFocus());
        announced.clear();
        QTest::keyClick(h->window, Qt::Key_Escape);
        QCOMPARE(text(), QString("Another one."));
        QCOMPARE(icon(), QString("info"));
        QTRY_VERIFY_WITH_TIMEOUT(announced.contains("Another one."), kWait);
        QVERIFY(notice->isVisible() && close->hasActiveFocus());                         // the keyboard is at the next one
        for (const int key : {int(Qt::Key_Escape), int(Qt::Key_Return)}) {               // a key that is still down closes no other one
            QKeyEvent held(QEvent::KeyPress, key, Qt::NoModifier, QString(), true);
            QCoreApplication::sendEvent(h->window, &held);
        }
        QCOMPARE(text(), QString("Another one."));
        QTest::keyClick(h->window, Qt::Key_Return);
        QCOMPARE(text(), QString("A third one."));                                       // each once
        QVERIFY(notice->isVisible() && close->hasActiveFocus());
        QTest::keyClick(h->window, Qt::Key_Escape);
        QVERIFY(!notice->isVisible());
        QCOMPARE(text(), QString());
        QTRY_VERIFY_WITH_TIMEOUT(!close->hasActiveFocus(), kWait);
        QVERIFY(flag(*h, "gridMode"));
        QCOMPARE(h->window->visibility() == QWindow::FullScreen, fullScreen);
    }
    // A held Space closes one as well. Some systems send a release with each repeat, which would press the button again and again.
    // At a photo Space is a shortcut as well. The button that has the keyboard comes first.
    void aHeldSpaceClosesOne_data() {
        QTest::addColumn<QString>("view");
        QTest::newRow("in the grid") << "view-grid";
        QTest::newRow("at a photo") << "view-preview";
    }
    void aHeldSpaceClosesOne() {
        QFETCH(QString, view);
        show(view);
        if (QTest::currentTestFailed()) return;
        for (const char* words : {"One.", "Two.", "Three.", "Four."}) QVERIFY(call("keepNotice", words, "info"));
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), kWait);
        close->forceActiveFocus(Qt::TabFocusReason);
        const auto send = [&](QEvent::Type type, bool repeat) {
            QKeyEvent event(type, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "), repeat);
            QCoreApplication::sendEvent(h->window, &event);
        };
        send(QEvent::KeyPress, false);
        for (int i = 0; i < 3; ++i) { send(QEvent::KeyRelease, true); send(QEvent::KeyPress, true); }
        QCOMPARE(text(), QString("One."));
        send(QEvent::KeyRelease, false);
        QCOMPARE(text(), QString("Two."));
        QTest::keyClick(h->window, Qt::Key_Space);
        QCOMPARE(text(), QString("Three."));
    }
    // Ten new folders in a place with an error: one notice, which counts them and names the first ones.
    void noticesOfOneKindShareOne() {
        QObject* const names = h->object("renameFlow");
        const QVariantMap result{{"success", true}, {"unconfirmed", true}};
        const auto folder = [&](const QString& name) {
            QVERIFY(names->setProperty("folderRunningName", name));
            QVERIFY(QMetaObject::invokeMethod(names, "folderEnded", Q_ARG(QVariant, result)));
        };
        const Announcements listening;
        QVERIFY(call("keepNotice", "Something else.", "alert"));
        folder("Rome");
        QVERIFY(closeNotice());
        const QString one = "The folder “Rome” was created, but Glancelot couldn't confirm that it is saved, because the drive reported an error earlier. Free some space if the drive is full, then restart Glancelot.";
        QCOMPARE(text(), one);
        for (const char* name : {"Bern", "100%1", "Oslo", "Bonn"}) folder(name);
        QCOMPARE(text(), QString("5 new folders may not be saved yet: Rome, Bern, 100%1, and 2 more. The drive reported an error earlier. Free some space if the drive is full, then restart Glancelot."));
        QCOMPARE(named(h->window, "deleteNoticeIcon")->property("name").toString(), QString("alert"));
        QTRY_VERIFY_WITH_TIMEOUT(!announced.filter("“Bonn”").isEmpty(), kWait);
        QVERIFY(closeNotice());
        QCOMPARE(text(), QString());
        folder("Rome");                                                                  // a new one starts anew
        QCOMPARE(text(), one);
    }
    // Three names as long as a name can be: the notice shortens them, so its button stays in a small window with large text. A screen reader
    // still gets the whole ones.
    void longNamesLeaveTheButtonInSight() {
        show("view-grid");
        if (QTest::currentTestFailed()) return;
        h->window->resize(540, 360);
        h->viewer.setTreeVisible(false);
        h->viewer.setTextScale(2);
        QObject* const names = h->object("renameFlow");
        const QVariantMap result{{"success", true}, {"unconfirmed", true}};
        const Announcements listening;
        QStringList whole;
        for (const QChar letter : {QLatin1Char('a'), QLatin1Char('b'), QLatin1Char('c')}) {
            whole << QString("Begin ") + QString(180, letter) + " end";
            QVERIFY(names->setProperty("folderRunningName", whole.last()));
            QVERIFY(QMetaObject::invokeMethod(names, "folderEnded", Q_ARG(QVariant, result)));
            QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), kWait);
            QVERIFY2(!text().contains(whole.last()) && text().contains(QString("Begin ") + QString(14, letter) + QChar(0x2026) + QString(15, letter) + " end"), qPrintable(text()));
            QTRY_VERIFY_WITH_TIMEOUT(!announced.filter(whole.last()).isEmpty(), kWait);
            const auto inside = [&] { return sceneRect(notice).top() >= 0 && sceneRect(close).bottom() <= h->window->height() && sceneRect(close).right() <= h->window->width(); };
            QTRY_VERIFY2_WITH_TIMEOUT(close->isVisible() && inside(), qPrintable(QString("notice %1 to %2, button to %3").arg(sceneRect(notice).top()).arg(sceneRect(notice).bottom()).arg(sceneRect(close).bottom())), kWait);
        }
        QVERIFY(text().startsWith("3 new folders"));
        for (const QString& name : whole) QVERIFY(flow->property("spokenNotice").toString().contains(name));
    }
    // It never covers Pause and Cancel of the next transfer, or the bar at the top. Where they don't all fit, it waits for the end of that.
    void aNoticeThatStaysLeavesTheProgressFree_data() {
        QTest::addColumn<bool>("rightToLeft");
        QTest::newRow("left to right") << false;
        QTest::newRow("right to left") << true;
    }
    void aNoticeThatStaysLeavesTheProgressFree() {
        QFETCH(bool, rightToLeft);
        QGuiApplication::setLayoutDirection(rightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
        show("view-grid");                                                               // the bars don't hide by themselves there
        if (QTest::currentTestFailed()) return;
        h->window->resize(540, 360);
        h->viewer.setTreeVisible(false);
        h->viewer.setTextScale(2);
        struct Gate { QSemaphore reached{0}, go{0}; };
        const auto gate = std::make_shared<Gate>();
        const auto open = qScopeGuard([gate] { gate->go.release(); });
        copy_safety::setFaultHookForTesting([gate](copy_safety::FaultPoint point, const QString&, qint64) {
            if (point == copy_safety::FaultPoint::AfterChunk) { gate->reached.release(); gate->go.tryAcquire(1, 60000); }
            return false;
        });
        const QString real = h->object("transferFlow")->property("unconfirmedText").toString();
        const auto keep = [&](const QString& words) { return call("keepNotice", words, "info"); };
        QVERIFY(!real.isEmpty() && keep("Look."));
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), kWait);
        startPaste();
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(gate->reached.available() > 0, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(progress->isVisible(), kWait);
        QQuickItem *bar = named(h->window, "topBar"), *icon = named(h->window, "deleteNoticeIcon");
        QVERIFY(bar && icon);
        const auto fits = [&] { return sceneRect(notice).top() >= sceneRect(bar).bottom() && sceneRect(notice).bottom() <= sceneRect(progress).top(); };
        const auto where = [&] {
            return QString("notice %1 to %2, bar to %3, progress from %4").arg(sceneRect(notice).top()).arg(sceneRect(notice).bottom()).arg(sceneRect(bar).bottom()).arg(sceneRect(progress).top());
        };
        QTRY_VERIFY2_WITH_TIMEOUT(bar->isVisible() && notice->isVisible() && fits(), qPrintable(where()), kWait);
        QVERIFY(sceneRect(close).left() >= 0 && sceneRect(close).right() <= h->window->width());
        QTRY_COMPARE_WITH_TIMEOUT(sceneRect(close).center().x() < sceneRect(icon).center().x(), rightToLeft, kWait);
        for (int words = 6; words <= 60; words += 6) {                                   // a line more each time. Which of them fit depends on the font
            QVERIFY(closeNotice() && keep(QString("Look. ").repeated(words)));
            QTRY_VERIFY2_WITH_TIMEOUT(!notice->isVisible() || fits(), qPrintable(where()), kWait);
        }
        QVERIFY(closeNotice() && keep(real + " " + real + " " + real + " " + real));
        QTRY_VERIFY_WITH_TIMEOUT(!notice->isVisible(), kWait);
        gate->go.release();
        QTRY_VERIFY_WITH_TIMEOUT(!progress->isVisible(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), kWait);
    }
};

QTEST_MAIN(LastingNoticeUiTests)
#include "lasting_notice_ui_tests.moc"
