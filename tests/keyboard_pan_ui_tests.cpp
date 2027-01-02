// KEYBOARD-PAN: what Shift and an arrow do to a zoomed photo in the shipped Main.qml, with the real decoder on generated photos. One window
// for all cases. Each expectation comes from the picture itself: what was a tenth of the view away from its middle is in the middle then.
#include "culling_ui_support.hpp"
#include "glancelot/animation_controller.hpp"
#include "main_thread_warnings.hpp"
#include <QPointer>
#include <QScopeGuard>
#include <QTemporaryDir>

namespace {
struct Way { int key; QPointF way; const char* name; }; // where the view goes
const Way kWays[] = {{Qt::Key_Right, {1, 0}, "right"}, {Qt::Key_Left, {-1, 0}, "left"}, {Qt::Key_Down, {0, 1}, "down"}, {Qt::Key_Up, {0, -1}, "up"}};
const QSize kBig(1200, 800); // at 200 % larger than the window, also when it is turned
constexpr quint32 kRightScan = 0x14d, kShiftScan = 0x2a;
constexpr int kLongHold = 60000;
}

class KeyboardPanUiTests : public QObject, private CullingWindow {
    Q_OBJECT
    // As the system reports a key: first whether it is a shortcut, and as a key press only if it isn't. No event loop runs in between.
    void down(int key, bool repeat = false, Qt::KeyboardModifiers modifiers = Qt::ShiftModifier, quint32 scanCode = 0) const {
        static ulong time = 700000;
        if (QWindowSystemInterface::handleShortcutEvent(h->window, ++time, key, modifiers, scanCode, 0, 0, {}, repeat)) return;
        QKeyEvent press(QEvent::KeyPress, key, modifiers, scanCode, 0, 0, {}, repeat); QCoreApplication::sendEvent(h->window, &press);
    }
    void up(int key, Qt::KeyboardModifiers modifiers = Qt::ShiftModifier, quint32 scanCode = 0) const {
        QKeyEvent release(QEvent::KeyRelease, key, modifiers, scanCode, 0, 0); QCoreApplication::sendEvent(h->window, &release);
    }
    void nothingMore() const { QTest::qWait(300); } // sleep-ok: nothing may come now
    bool moving() const { return h->object("keyboardPan")->property("rest").toReal() > 0; }
    bool stands() const { return QTest::qWaitFor([&] { return !moving(); }, kWait); }
    QVariant ask(QObject* object, const char* function, const QString& id) const {
        QVariant answer;
        return QMetaObject::invokeMethod(object, function, Q_RETURN_ARG(QVariant, answer), Q_ARG(QVariant, QVariant(id))) ? answer : QVariant("no such function");
    }
    // The point of the photo that lies there, seen from the middle of the view in tenths of its width and height.
    static QPointF point(ImageCanvas* picture, QPointF tenths = {}) {
        return picture->imagePointAt(picture->width() * (0.5 + tenths.x() / 10), picture->height() * (0.5 + tenths.y() / 10));
    }
    static bool same(QPointF a, QPointF b) { return (a - b).manhattanLength() < 0.01; }
    static QString told(QPointF is, QPointF expected) { return QString("%1, %2 instead of %3, %4").arg(is.x()).arg(is.y()).arg(expected.x()).arg(expected.y()); }
    QVariantMap candidate(int index) const { return h->viewer.compare()->property("candidates").toList().value(index).toMap(); }
    ImageCanvas* compared(int index) const {
        auto* pane = part(qPrintable(QString("comparePane-%1").arg(index)));
        return pane ? qobject_cast<ImageCanvas*>(within(pane, "compareCanvas")) : nullptr;
    }
    bool focusPane(const char* pane) {
        QMetaObject::invokeMethod(h->window, "focusPane", Q_ARG(QVariant, QString(pane)));
        auto* keys = QLatin1String(pane) == QLatin1String("grid") ? part("photoGridView") : static_cast<QQuickItem*>(h->canvas());
        return QTest::qWaitFor([&] { return flag(*h, "gridScope") == (keys != h->canvas()) && keys->hasActiveFocus(); }, kWait);
    }
    // The photo is open. Brings up the view and gives it the keys. Null: that failed.
    ImageCanvas* show(const QString& where, const Media& media) {
        if (where == "beside the grid") {
            h->viewer.trigger("view-combined");
            const bool there = QTest::qWaitFor([&] {
                return flag(*h, "combinedMode") && !h->fileGrid.loading() && h->fileGrid.count() == media.count && h->viewer.isCurrentImage(h->fileGrid.pathAt(h->fileGrid.cursorRow()));
            }, kWait);
            return there && focusPane("preview") ? h->canvas() : nullptr;
        }
        if (where != "a comparison") return h->canvas();
        QMetaObject::invokeMethod(h->object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({media.path(0), media.path(1)})));
        const bool there = QTest::qWaitFor([&] {
            return flag(*h, "comparing") && candidate(0)["state"].toString() == "ready" && candidate(1)["state"].toString() == "ready" && part("comparePane-0")->hasActiveFocus();
        }, kWait);
        return there ? compared(0) : nullptr;
    }
    static void views() { QTest::addColumn<QString>("where"); for (const char* where : {"the photo view", "beside the grid", "a comparison"}) QTest::newRow(where) << QString(where); }
    // Two pixels of the window for one of the photo, whatever the scale of the display is: zoom() counts the display's own pixels.
    bool zoomed(ImageCanvas* picture) const {
        const qreal zoom = 2 * h->window->devicePixelRatio();
        picture->zoomTo(zoom); return QTest::qWaitFor([&] { return qAbs(picture->zoom() - zoom) < 0.001; }, kWait);
    }
    // The row of the command in the list of commands, which has been opened once.
    QQuickItem* row(const QString& id) const {
        QList<QQuickItem*> pending{h->object("settingsDialog")->property("contentItem").value<QQuickItem*>()};
        while (!pending.isEmpty()) {
            auto* item = pending.takeFirst();
            if (!item) continue;
            if (item->property("commandId").toString() == id && item->property("reason").isValid()) return item;
            pending << item->childItems();
        }
        return nullptr;
    }
private slots:
    void initTestCase() {
        openWindow(); if (QTest::currentTestFailed()) return;
        if (qEnvironmentVariableIsSet("QT_SCALE_FACTOR")) QCOMPARE(h->window->devicePixelRatio(), qEnvironmentVariable("QT_SCALE_FACTOR").toDouble()); // keyboard_pan_scaled_ui
        for (const char* key : {"Shift+Left", "Shift+Right", "Shift+Up", "Shift+Down"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
    }
    void init() {
        failOnMainThreadWarning(QRegularExpression("\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign|Binding loop)"));
        h->viewer.setReducedMotion(false); h->viewer.resetBindings();
        if (flag(*h, "gridMode") || flag(*h, "combinedMode")) h->viewer.trigger("view-preview");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "gridMode") && !flag(*h, "combinedMode") && !flag(*h, "comparing") && !flag(*h, "modalOpen"), kWait);
        clearNotices(); QVERIFY(activate(*h));
    }
    void cleanup() { if (h) { up(Qt::Key_Right, Qt::NoModifier, kRightScan); QMetaObject::invokeMethod(h->viewer.compare(), "end"); } }
    void cleanupTestCase() { closeWindow(); }

    void withoutAPhotoTheListSaysSo() { // first: nothing has been opened yet
        QVERIFY(!ask(h->window, "routeAllows", "pan-left").toBool());
        QCOMPARE(ask(h->window, "routeBlockedReason", "pan-left").toString(), QString("No photo is shown"));
    }

    void aPressShowsATenthMore_data() {
        QTest::addColumn<QString>("where"); QTest::addColumn<bool>("turned");
        for (const char* where : {"the photo view", "beside the grid", "a comparison"}) for (const bool turned : {false, true})
            QTest::addRow("%s%s", where, turned ? ", turned" : "") << QString(where) << turned;
    }
    void aPressShowsATenthMore() {
        QFETCH(QString, where); QFETCH(bool, turned);
        Media media(3, kBig); QVERIFY(openPhotos(media));
        auto* picture = show(where, media); QVERIFY(picture);
        if (turned) picture->rotateClockwise();
        QCOMPARE(picture->rotation(), turned ? 90 : 0);
        QVERIFY(zoomed(picture));
        for (const Way& to : kWays) {
            const QPointF expected = point(picture, to.way);
            press(to.key, Qt::ShiftModifier); QVERIFY(stands());
            QVERIFY2(same(point(picture), expected), qPrintable(QString("%1: %2").arg(QString::fromLatin1(to.name), told(point(picture), expected)))));
            if (where == "a comparison") QVERIFY2(same(point(compared(1)), expected), to.name); // linked, as for the mouse
        }
        QVERIFY(h->viewer.isCurrentImage(media.path(0))); QCOMPARE(h->viewer.compare()->property("activePane").toInt(), 0); QCOMPARE(canvasNotice(), QString());
    }
    void unlinkedOnlyTheSelectedPhotoMoves() {
        Media media(2, kBig); QVERIFY(openPhotos(media));
        auto* picture = show("a comparison", media); QVERIFY(picture); QVERIFY(zoomed(picture));
        QTRY_COMPARE_WITH_TIMEOUT(compared(1)->zoom(), picture->zoom(), kWait);
        press(Qt::Key_L); QTRY_VERIFY_WITH_TIMEOUT(!h->viewer.compare()->property("linked").toBool(), kWait);
        const QPointF expected = point(picture, {1, 0}), other = point(compared(1));
        press(Qt::Key_Right, Qt::ShiftModifier); QVERIFY(stands());
        QVERIFY2(same(point(picture), expected), qPrintable(told(point(picture), expected))); QVERIFY(same(point(compared(1)), other));
        press(Qt::Key_L); QTRY_VERIFY_WITH_TIMEOUT(h->viewer.compare()->property("linked").toBool(), kWait); // the next comparison starts as this one did
    }

    void theEdgeOfThePhotoStopsAtTheEdgeOfTheView_data() { views(); }
    void theEdgeOfThePhotoStopsAtTheEdgeOfTheView() {
        QFETCH(QString, where);
        h->viewer.setReducedMotion(true);
        Media media(3, kBig); QVERIFY(openPhotos(media, 1));
        auto* picture = show(where, media); QVERIFY(picture); QVERIFY(zoomed(picture));
        const QString file = h->viewer.filePath();
        for (const Way& to : kWays) {
            QPointF before; int presses = 0;
            do { before = point(picture); press(to.key, Qt::ShiftModifier); } while (!same(point(picture), before) && ++presses < 200);
            const QPointF corner = point(picture, to.way * 5); // the middle of that side of the view
            const qreal at = to.way.x() != 0 ? corner.x() : corner.y(), edge = to.way.x() > 0 ? kBig.width() : to.way.y() > 0 ? kBig.height() : 0;
            QVERIFY2(qAbs(at - edge) < 0.01, qPrintable(QString("%1: %2 instead of %3").arg(to.name).arg(at).arg(edge)));
        }
        // The mouse can go further. The keys don't, and bring it back.
        picture->panBy(picture->width() / 4, 0); // it was at its left edge
        const QPointF before = point(picture), expected = point(picture, {1, 0});
        press(Qt::Key_Left, Qt::ShiftModifier); QVERIFY2(same(point(picture), before), qPrintable(told(point(picture), before)));
        press(Qt::Key_Right, Qt::ShiftModifier); QVERIFY2(same(point(picture), expected), qPrintable(told(point(picture), expected)));
        QCOMPARE(h->viewer.filePath(), file); QCOMPARE(canvasNotice(), QString());
    }

    void aPhotoThatFitsStaysAndSaysWhy_data() { views(); }
    void aPhotoThatFitsStaysAndSaysWhy() {
        QFETCH(QString, where);
        Media media(3, QSize(600, 400)); QVERIFY(openPhotos(media, 1));
        auto* picture = show(where, media); QVERIFY(picture);
        picture->fit("shrink");
        const QString file = h->viewer.filePath(); const QVariantMap view = picture->viewState(); const int cursor = h->fileGrid.cursorRow();
        QCOMPARE(view["fit"].toString(), QString("shrink"));
        for (const Way& to : kWays) {
            clearNotices();
            press(to.key, Qt::ShiftModifier);
            QTRY_VERIFY2_WITH_TIMEOUT(canvasNotice().contains("Zoom in"), to.name, kWait);
            QVERIFY(stands()); QCOMPARE(picture->viewState(), view);
        }
        nothingMore();
        QCOMPARE(h->viewer.filePath(), file); QCOMPARE(h->fileGrid.cursorRow(), cursor); QCOMPARE(h->viewer.compare()->property("activePane").toInt(), 0);
        // One that was dragged away comes back to its place, and no further.
        clearNotices(); h->viewer.setReducedMotion(true);
        picture->panBy(picture->width() / 20, 0);
        press(Qt::Key_Right, Qt::ShiftModifier);
        QVERIFY2(same(point(picture), QPointF(300, 200)), qPrintable(told(point(picture), {300, 200}))); QCOMPARE(canvasNotice(), QString());
    }
    void theListOfCommandsSaysWhenItWorks() {
        Media media(2, kBig); QVERIFY(openPhotos(media)); h->canvas()->fit("shrink");
        h->viewer.trigger("palette"); QTRY_VERIFY_WITH_TIMEOUT(h->object("settingsDialog")->property("opened").toBool(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(row("pan-left") != nullptr, kWait);
        const QPointer<QQuickItem> left(row("pan-left"));
        QCOMPARE(left->property("label").toString(), QString("Pan left"));
        QVERIFY2(left->property("reason").toString().contains("Zoom in"), qPrintable(left->property("reason").toString()));
        QMetaObject::invokeMethod(h->object("settingsDialog"), "close"); QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
        QVERIFY(zoomed(h->canvas()));
        QVERIFY(left); QTRY_COMPARE_WITH_TIMEOUT(left->property("reason").toString(), QString(), kWait);
        // Run from there, without a key: the same step.
        const QPointF expected = point(h->canvas(), {-1, 0});
        QMetaObject::invokeMethod(h->object("settingsDialog"), "run", Q_ARG(QVariant, QString("pan-left"))); QVERIFY(stands());
        QVERIFY2(same(point(h->canvas()), expected), qPrintable(told(point(h->canvas()), expected)));
        h->viewer.trigger("view-grid"); QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "gridMode"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(left->property("reason").toString(), QString("Not in grid view"), kWait);
    }

    // ---- a key that stays down
    void aHeldKeyGoesOnUntilItIsLetGo() {
        Media media(3, kBig); QVERIFY(openPhotos(media, 1)); auto* picture = h->canvas(); QVERIFY(zoomed(picture));
        const QPointF start = point(picture);
        const auto steps = [&] { return (point(picture).x() - start.x()) * 2 / picture->width() * 10; }; // 2: the zoom
        down(Qt::Key_Right, false, Qt::ShiftModifier, kRightScan);
        for (QDeadlineTimer limit(kLongHold); steps() < 3 && !limit.hasExpired();) { down(Qt::Key_Right, true, Qt::ShiftModifier, kRightScan); QCoreApplication::processEvents(QEventLoop::AllEvents, 5); }
        up(Qt::Key_Right, Qt::ShiftModifier, kRightScan);
        const QPointF there = point(picture);
        QVERIFY2(steps() >= 3, qPrintable(QString::number(steps())));
        QVERIFY(!moving()); nothingMore(); QVERIFY2(same(point(picture), there), qPrintable(told(point(picture), there)));
        down(Qt::Key_Right, true, Qt::ShiftModifier, kRightScan); nothingMore(); QVERIFY(same(point(picture), there)); // its press is over
        QVERIFY(h->viewer.isCurrentImage(media.path(1)));
    }
    // However many repeats come while the window is busy, and even if the release never comes.
    void repeatsMakeNoQueue() {
        Media media(2, kBig); QVERIFY(openPhotos(media)); auto* picture = h->canvas(); QVERIFY(zoomed(picture));
        const QPointF expected = point(picture, {1, 0});
        down(Qt::Key_Right); for (int i = 0; i < 20; ++i) down(Qt::Key_Right, true);
        QVERIFY(stands()); QVERIFY2(same(point(picture), expected), qPrintable(told(point(picture), expected)));
        up(Qt::Key_Right);
    }
    void quickPressesAllCount() {
        Media media(2, kBig); QVERIFY(openPhotos(media)); auto* picture = h->canvas(); QVERIFY(zoomed(picture));
        const QPointF expected = point(picture, {2, 1});
        for (const int key : {Qt::Key_Right, Qt::Key_Right, Qt::Key_Down}) { down(key); up(key); }
        QVERIFY(stands()); QVERIFY2(same(point(picture), expected), qPrintable(told(point(picture), expected)));
    }
    // Shift goes up first. Windows then reports the arrow as a new press, which alone is Next.
    void lettingGoOfShiftFirstChangesNoPhoto() {
        Media media(3, kBig); QVERIFY(openPhotos(media, 1)); auto* picture = h->canvas(); QVERIFY(zoomed(picture));
        down(Qt::Key_Shift, false, Qt::ShiftModifier, kShiftScan);
        down(Qt::Key_Right, false, Qt::ShiftModifier, kRightScan); down(Qt::Key_Right, true, Qt::ShiftModifier, kRightScan);
        up(Qt::Key_Shift, Qt::NoModifier, kShiftScan); QVERIFY(!moving());
        const QPointF there = point(picture);
        down(Qt::Key_Right, true, Qt::NoModifier, kRightScan); down(Qt::Key_Right, false, Qt::NoModifier, kRightScan);
        for (int i = 0; i < 3; ++i) down(Qt::Key_Right, true, Qt::NoModifier, kRightScan);
        up(Qt::Key_Right, Qt::NoModifier, kRightScan); nothingMore();
        QVERIFY(h->viewer.isCurrentImage(media.path(1))); QVERIFY2(same(point(picture), there), qPrintable(told(point(picture), there)));
    }
    void withReducedMotionEachStepIsAJumpAndTheMapFollows() {
        h->viewer.setReducedMotion(true);
        Media media(2, kBig); QVERIFY(openPhotos(media)); auto* picture = h->canvas(); QVERIFY(zoomed(picture));
        h->viewer.trigger("navigator"); const auto restore = qScopeGuard([&] { h->viewer.trigger("navigator"); });
        auto* seen = part("navigatorViewport"); QVERIFY(seen); QTRY_VERIFY_WITH_TIMEOUT(seen->isVisible(), kWait);
        const qreal before = seen->x();
        for (int i = 0; i < 3; ++i) {
            const QPointF expected = point(picture, {1, 0});
            down(Qt::Key_Right, i > 0);
            QVERIFY(!moving()); QVERIFY2(same(point(picture), expected), qPrintable(told(point(picture), expected))); // at once
        }
        up(Qt::Key_Right);
        QVERIFY2(seen->x() > before + 5, qPrintable(QString("%1, before %2").arg(seen->x()).arg(before)));
    }
    void anotherCommandEndsTheStep() {
        Media media(2, kBig); QVERIFY(openPhotos(media)); auto* picture = h->canvas(); QVERIFY(zoomed(picture));
        down(Qt::Key_Right); QVERIFY(moving());
        h->viewer.trigger("actual"); QVERIFY(!moving()); up(Qt::Key_Right); nothingMore();
        QCOMPARE(picture->fitMode(), QString("actual"));
    }

    // ---- who else has these keys
    void theGridKeepsThemForItsSelection_data() { QTest::addColumn<bool>("both"); QTest::newRow("the grid") << false; QTest::newRow("the grid beside the photo") << true; }
    void theGridKeepsThemForItsSelection() {
        QFETCH(bool, both);
        Media media(3, kBig);
        if (both) { QVERIFY(openPhotos(media)); QVERIFY(show("beside the grid", media)); QVERIFY(focusPane("grid")); } else QVERIFY(openGrid(media, 3));
        press(Qt::Key_Right, Qt::ShiftModifier);
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.selectedCount(), 2, kWait);
        QCOMPARE(h->fileGrid.cursorRow(), 1); QCOMPARE(canvasNotice(), QString());
    }
    void aTextFieldKeepsThem() {
        Media media(2, kBig); QVERIFY(openPhotos(media)); auto* picture = h->canvas(); QVERIFY(zoomed(picture));
        h->viewer.setTreeVisible(true); h->viewer.setTreePinned(true);
        const auto restore = qScopeGuard([&] { h->viewer.setTreePinned(false); h->viewer.setTreeVisible(false); });
        auto* address = part("folderAddress"); QVERIFY(address); QTRY_VERIFY_WITH_TIMEOUT(address->isVisible(), kWait);
        address->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(address->hasActiveFocus() && h->window->property("focusRegion").toString() == "tree", kWait);
        press(Qt::Key_End); const QPointF before = point(picture);
        press(Qt::Key_Left, Qt::ShiftModifier); press(Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(address->property("selectedText").toString().size(), 2); nothingMore(); QVERIFY(same(point(picture), before));
    }
    void aSliderKeepsThem() {
        QTemporaryDir dir; QVERIFY(dir.isValid()); const QString gif = dir.filePath("moving.gif");
        QByteArray bytes("GIF89a\2\0\2\0\x80\0\0\0\xFF\0\0\0\xFF", 19); // two frames
        bytes += QByteArray("\x21\xFF\x0BNETSCAPE2.0\3\1\0\0\0", 19);
        for (const char* frame : {"\x44", "\x4C"}) bytes += QByteArray("\x21\xF9\4\0\x0A\0\0\0\x2C\0\0\0\0\2\0\2\0\0\2\2", 20) + frame + QByteArray("\1\0", 2);
        QVERIFY(writeAll(gif, bytes + ';'));
        h->viewer.open(gif); auto* animation = h->viewer.animationController();
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageReady() && animation->isActive() && animation->frameCount() == 2 && shownPath() == gif, kWait);
        animation->pause(); animation->jumpToFrame(0); QTRY_COMPARE_WITH_TIMEOUT(animation->currentFrame(), 0, kWait);
        QQuickItem* slider = nullptr;
        QList<QQuickItem*> pending{h->window->contentItem()};
        while (!pending.isEmpty() && !slider) { auto* item = pending.takeFirst(); if (item->inherits("QQuickSlider") && item->isVisible()) slider = item; pending << item->childItems(); }
        QVERIFY(slider); slider->forceActiveFocus(Qt::TabFocusReason); QTRY_VERIFY_WITH_TIMEOUT(slider->hasActiveFocus(), kWait);
        clearNotices(); press(Qt::Key_Right, Qt::ShiftModifier);
        QTRY_COMPARE_WITH_TIMEOUT(animation->currentFrame(), 1, kWait);
        QCOMPARE(canvasNotice(), QString());
    }
    void anotherKeyTakesOver() {
        Media media(3, kBig); QVERIFY(openPhotos(media, 1)); auto* picture = h->canvas(); QVERIFY(zoomed(picture));
        QVERIFY(h->viewer.setBinding("pan-right", "J")); WAIT_FIRST_KEY(*h, "J");
        QTRY_VERIFY_WITH_TIMEOUT(!shortcutReady(*h, "firstKeys", "Shift+Right"), kWait);
        const QPointF expected = point(picture, {1, 0});
        press(Qt::Key_J); QVERIFY(stands()); QVERIFY2(same(point(picture), expected), qPrintable(told(point(picture), expected)));
        press(Qt::Key_Right, Qt::ShiftModifier); nothingMore();
        QVERIFY(same(point(picture), expected)); QVERIFY(h->viewer.isCurrentImage(media.path(1)));
    }
};

QTEST_MAIN(KeyboardPanUiTests)
#include "keyboard_pan_ui_tests.moc"
