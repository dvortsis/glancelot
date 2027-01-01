// EXPORT-QUESTION-TIMING: the Replace question of the export dialog comes up by itself, where "Cancel export" was. A press that was
// on its way to that button does nothing, and after a short moment the question's buttons work as usual.
// Through the shipped Main.qml, in one window. The engine is a script that the test holds back, so no export writes a file.
#include "ui_test_support.hpp"
#include "selection_export_service.hpp"
#include <QStyleHints>
#include <qpa/qwindowsysteminterface.h>
#include <atomic>
#include <memory>
#include <thread>

namespace {
constexpr int kWait = 10000;
// While a test presses inside the moment, the moment lasts this long, so a slow computer can't run past it.
constexpr int kLongMoment = 60'000;
// Between two presses that have nothing to do with each other: more than any double-click time in here.
constexpr ulong kApart = 100'000;
const QByteArray kEarlier("an earlier list");

QRectF sceneRect(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }

struct Script {
    std::atomic<bool> held{true};   // the check for an existing file is still running
    std::atomic<int> replaced{0};   // how often the user's answer was Replace
};
} // namespace

class ExportQuestionUiTests : public QObject {
    Q_OBJECT
    QTemporaryDir config, files;
    std::shared_ptr<Script> script = std::make_shared<Script>();
    std::unique_ptr<Harness> h;
    QString exported;
    int usualDoubleClick = 0;
    ulong now = 10'000'000; // the time stamp of the last press

    QObject* flow() const { auto* loader = h->object("exportFlow"); return loader ? loader->property("item").value<QObject*>() : nullptr; }
    QObject* dialog() const { return flow() ? flow()->findChild<QObject*>("exportDialog") : nullptr; }
    SelectionExportService* service() const { return flow() ? flow()->findChild<SelectionExportService*>("exportService") : nullptr; }
    QString phase() const { return flow() ? flow()->property("phase").toString() : QString(); }
    bool justAsked() const { return dialog()->property("justAsked").toBool(); }
    QQuickItem* item(const char* name) const { return named(h->window, QString::fromLatin1(name)); }

    // One half of a press, with a time stamp as a real mouse or touch screen sends it.
    void pointer(QPoint at, bool down, bool touch) {
        static QPointingDevice* screen = QTest::createTouchDevice();
        const QPointF global = h->window->mapToGlobal(at);
        const ulong stamp = down ? now : now + 40;
        if (touch) {
            QWindowSystemInterface::TouchPoint point;
            point.id = 1; point.pressure = 1; point.area = QRectF(global - QPointF(4, 4), QSizeF(8, 8));
            point.state = down ? QEventPoint::Pressed : QEventPoint::Released;
            QWindowSystemInterface::handleTouchEvent<QWindowSystemInterface::SynchronousDelivery>(h->window, stamp, screen, {point});
        } else {
            QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::SynchronousDelivery>(h->window, stamp, at, global, down ? Qt::LeftButton : Qt::NoButton,
                Qt::LeftButton, down ? QEvent::MouseButtonPress : QEvent::MouseButtonRelease);
        }
    }
    void tap(QPoint at, bool touch = false) { pointer(at, true, touch); pointer(at, false, touch); }
    void key(QEvent::Type type, int which) {
        QKeyEvent event(type, which, Qt::NoModifier);
        QGuiApplication::sendEvent(h->window, &event);
    }

    // Starts an export onto a file that exists, and stops where "Cancel export" shows. `where` is a place on that button.
    QPoint where;
    void startExport() {
        script->held = true;
        h->viewer.trigger("export-selection");
        QTRY_COMPARE_WITH_TIMEOUT(phase(), QString("ready"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(dialog()->property("opened").toBool(), kWait);
        service()->setEngine([script = script](const glancelot::ExportRequest& request, std::stop_token cancel, const SelectionExportService::Progress&) {
            glancelot::ExportResult result;
            result.generation = request.generation;
            if (request.overwrite) {
                ++script->replaced;
                result.status = glancelot::ExportStatus::Written;
                result.written = request.items.size();
                return result;
            }
            while (script->held.load() && !cancel.stop_requested()) std::this_thread::yield(); // sleep-ok: a held worker, released by the test
            result.status = cancel.stop_requested() ? glancelot::ExportStatus::Cancelled : glancelot::ExportStatus::DestinationExists;
            return result;
        });
        QVERIFY(item("exportDestination")->setProperty("text", exported));
        pressExport();
    }
    void pressExport() {
        (void)h->window->grabWindow(); // runs the pending layout
        now += kApart;
        tap(sceneCenter(item("exportStart")));
        QTRY_COMPARE_WITH_TIMEOUT(phase(), QString("running"), kWait);
        (void)h->window->grabWindow();
        const QRectF stop = sceneRect(item("exportStop"));
        where = QPointF(stop.right() - 12, stop.center().y()).toPoint();
    }
    // The question comes up. Its moment lasts until endTheMoment().
    void ask() {
        QGuiApplication::styleHints()->setMouseDoubleClickInterval(kLongMoment);
        script->held = false;
        QTRY_COMPARE_WITH_TIMEOUT(phase(), QString("replace"), kWait);
        (void)h->window->grabWindow();
        QVERIFY(sceneRect(item("exportReplace")).contains(where)); // or a press there shows nothing
        QVERIFY(item("exportKeep")->hasActiveFocus());
    }
    void endTheMoment() {
        QGuiApplication::styleHints()->setMouseDoubleClickInterval(usualDoubleClick);
        QTRY_VERIFY_WITH_TIMEOUT(!justAsked(), kWait);
    }
    // The question is still there, and nobody has answered it.
    void stillAsked() {
        QCoreApplication::processEvents();
        QCOMPARE(phase(), QString("replace"));
        QCOMPARE(script->replaced.load(), 0);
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
        usualDoubleClick = QGuiApplication::styleHints()->mouseDoubleClickInterval();
        exported = files.filePath("list.csv");
        QFile list(exported);
        QVERIFY(list.open(QIODevice::WriteOnly) && list.write(kEarlier) == kEarlier.size());
        list.close();
        const QString photo = files.filePath("photo.png");
        QImage image(320, 240, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QVERIFY(image.save(photo));
        h = std::make_unique<Harness>();
        QVERIFY(h->window);
        h->window->show();
        h->window->resize(540, 360); // where the question doesn't make the dialog taller, so its buttons come up under the pointer
        h->viewer.setFilmstripVisible(false);
        h->viewer.open(photo);
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageReady(), kWait);
        QVERIFY(activate(*h));
    }
    void init() { script->replaced = 0; }
    void cleanup() {
        script->held = false;
        QGuiApplication::styleHints()->setMouseDoubleClickInterval(usualDoubleClick);
        if (!h || !dialog()) return;
        QMetaObject::invokeMethod(dialog(), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!dialog()->property("visible").toBool() && !service()->busy(), kWait);
        QFile list(exported);
        QVERIFY(list.open(QIODevice::ReadOnly));
        QCOMPARE(list.readAll(), kEarlier);
    }
    void cleanupTestCase() { h.reset(); }

    void aPressForTheButtonBeforeDoesNothing_data() {
        QTest::addColumn<int>("with"); // a key; 0 for the pointer
        QTest::addColumn<bool>("touch");
        QTest::addColumn<bool>("onReplace");
        QTest::newRow("mouse") << 0 << false << true;
        QTest::newRow("touch") << 0 << true << true;
        QTest::newRow("Enter") << int(Qt::Key_Return) << false << false;
        QTest::newRow("Enter of the number pad") << int(Qt::Key_Enter) << false << false;
        QTest::newRow("Space") << int(Qt::Key_Space) << false << false;
        QTest::newRow("Enter on Replace") << int(Qt::Key_Return) << false << true;
        QTest::newRow("Space on Replace") << int(Qt::Key_Space) << false << true;
    }
    void aPressForTheButtonBeforeDoesNothing() {
        QFETCH(int, with); QFETCH(bool, touch); QFETCH(bool, onReplace);
        startExport();
        if (QTest::currentTestFailed()) return;
        ask();
        if (QTest::currentTestFailed()) return;
        if (with && onReplace) item("exportReplace")->forceActiveFocus(Qt::TabFocusReason);
        const auto press = [&] {
            now += kApart; // no double-click, whatever came before
            if (with) { key(QEvent::KeyPress, with); key(QEvent::KeyRelease, with); }
            else tap(where, touch);
        };
        press();
        stillAsked();
        if (QTest::currentTestFailed()) return;
        QVERIFY2(justAsked(), "the press came after the moment, so it showed nothing");
        endTheMoment();
        stillAsked();
        if (QTest::currentTestFailed()) return;
        press(); // the same press, later: an answer
        QTRY_COMPARE_WITH_TIMEOUT(phase(), QString(onReplace ? "done" : "ready"), kWait);
        QCOMPARE(script->replaced.load(), onReplace ? 1 : 0);
    }

    // What goes down in the moment answers nothing when it is let go of after it, however long it was held.
    void whatIsHeldPastTheMomentDoesNothing_data() {
        QTest::addColumn<int>("with"); QTest::addColumn<bool>("touch");
        QTest::newRow("mouse") << 0 << false;
        QTest::newRow("touch") << 0 << true;
        QTest::newRow("Enter") << int(Qt::Key_Return) << false;
        QTest::newRow("Space") << int(Qt::Key_Space) << false;
    }
    void whatIsHeldPastTheMomentDoesNothing() {
        QFETCH(int, with); QFETCH(bool, touch);
        startExport();
        if (QTest::currentTestFailed()) return;
        ask();
        if (QTest::currentTestFailed()) return;
        const auto repeats = [&] { if (with) for (int i = 0; i < 5; ++i) sendKey(h->window, with, true); };
        now += kApart;
        if (with) key(QEvent::KeyPress, with); else pointer(where, true, touch);
        repeats();
        stillAsked();
        if (QTest::currentTestFailed()) return;
        QVERIFY2(justAsked(), "the press came after the moment, so it showed nothing");
        endTheMoment();
        repeats();
        if (with) key(QEvent::KeyRelease, with); else pointer(where, false, touch);
        stillAsked();
        if (QTest::currentTestFailed()) return;
        now += kApart; // and the next press is an answer
        if (with) { key(QEvent::KeyPress, with); key(QEvent::KeyRelease, with); } else tap(where, touch);
        QTRY_COMPARE_WITH_TIMEOUT(phase(), QString(with ? "ready" : "done"), kWait);
    }

    // A double-click on "Cancel export" whose first half falls into the moment: the second half comes after it, and is no answer either.
    void theRestOfADoubleClickDoesNothing_data() {
        QTest::addColumn<bool>("touch");
        QTest::newRow("mouse") << false;
        QTest::newRow("touch") << true;
    }
    void theRestOfADoubleClickDoesNothing() {
        QFETCH(bool, touch);
        startExport();
        if (QTest::currentTestFailed()) return;
        ask();
        if (QTest::currentTestFailed()) return;
        now += kApart;
        tap(where, touch);
        stillAsked();
        if (QTest::currentTestFailed()) return;
        endTheMoment();
        now += usualDoubleClick / 2;
        tap(where, touch);
        stillAsked();
        if (QTest::currentTestFailed()) return;
        now += kApart;
        tap(where, touch);
        QTRY_COMPARE_WITH_TIMEOUT(phase(), QString("done"), kWait);
        QCOMPARE(script->replaced.load(), 1);
    }

    // Escape is the safe answer at any time. It ends the moment, so the form that comes back takes a press at once.
    void escapeKeepsTheFileAtOnce() {
        startExport();
        if (QTest::currentTestFailed()) return;
        ask();
        if (QTest::currentTestFailed()) return;
        QTest::keyClick(h->window, Qt::Key_Escape);
        QTRY_COMPARE_WITH_TIMEOUT(phase(), QString("ready"), kWait);
        QVERIFY(dialog()->property("opened").toBool());
        QCOMPARE(script->replaced.load(), 0);
        script->held = true;
        pressExport(); // with the long moment still set
    }

    // Short enough to go unnoticed by someone who reads the question first, and never shorter than this person's double-click.
    void theMomentIsShortAndLeavesTheOtherKeysAlone() {
        startExport();
        if (QTest::currentTestFailed()) return;
        ask();
        if (QTest::currentTestFailed()) return;
        auto* moment = dialog()->property("firstMoment").value<QObject*>();
        QVERIFY(moment && justAsked());
        QTest::keyClick(h->window, Qt::Key_Tab);
        QVERIFY(item("exportReplace")->hasActiveFocus());
        QVERIFY(item("exportKeep")->isEnabled() && item("exportReplace")->isEnabled()); // nothing flashes
        QGuiApplication::styleHints()->setMouseDoubleClickInterval(900);
        QCOMPARE(moment->property("interval").toInt(), 900);
        QGuiApplication::styleHints()->setMouseDoubleClickInterval(400);
        QCOMPARE(moment->property("interval").toInt(), 500);
        QTRY_VERIFY_WITH_TIMEOUT(!justAsked(), kWait); // by itself
        stillAsked();
    }
};

QTEST_MAIN(ExportQuestionUiTests)
#include "export_question_ui_tests.moc"
