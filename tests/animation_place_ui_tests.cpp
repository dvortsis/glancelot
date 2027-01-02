// ANIMATION-PLACE: each picture of a playing animation is a new image for the canvas. In the shipped Main.qml with the real decoder, in one
// window: a zoomed, moved or turned animation stays as it is while it plays, and the next photo starts a view of its own.
#include "culling_ui_support.hpp"
#include "glancelot/animation_controller.hpp"
#include <QScopeGuard>

namespace {
const QSize kScreen(600, 400);

// Two small pictures on a large screen, for 50 ms each, for ever.
QByteArray animation() {
    const auto two = [](int value) { return QByteArray(1, char(value % 256)) + QByteArray(1, char(value / 256)); };
    QByteArray bytes = "GIF89a" + two(kScreen.width()) + two(kScreen.height()) + QByteArray("\x80\0\0", 3) + QByteArray("\0\xFF\0\0\0\xFF", 6);
    bytes += QByteArray("\x21\xFF\x0BNETSCAPE2.0\3\1\0\0\0", 19);
    // Four times the same colour: the code to begin, the four, and the code to end.
    for (const QByteArray& codes : {QByteArray("\x04\x00\x05", 3), QByteArray("\x4C\x12\x05", 3)})
        bytes += QByteArray("\x21\xF9\4\0\5\0\0\0", 8) + QByteArray("\x2C\0\0\0\0\2\0\2\0\0", 10) + QByteArray("\2\3", 2) + codes + QByteArray(1, '\0');
    return bytes + ';';
}

// The animation and, behind it in the folder, a still photo of the same size.
struct Folder : Media {
    QString gif = dir.filePath("a.gif");
    bool written = writeAll(gif, animation());
    Folder() : Media(1, kScreen) {}
};
}

class AnimationPlaceUiTests : public QObject, private CullingWindow {
    Q_OBJECT
    ImageCanvas* picture() const { return h->canvas(); }
    AnimationController* animationController() const { return h->viewer.animationController(); }
    // So many more pictures have come to the canvas.
    bool plays(int pictures = 4) const {
        QSignalSpy shown(picture(), &ImageCanvas::imageChanged);
        return QTest::qWaitFor([&] { return shown.count() >= pictures; }, kWait);
    }
    bool openAnimation(const Folder& folder) {
        h->viewer.open(folder.gif);
        h->window->requestActivate();
        const bool there = QTest::qWaitFor([&] {
            return h->viewer.imageReady() && h->viewer.fileCount() == 2 && shownPath() == folder.gif && animationController()->isPlaying() && QGuiApplication::focusWindow() == h->window;
        }, kWait);
        focusCanvas(*h);
        return there && plays();
    }
    // Where the view is, as text, so that a failed check prints both.
    QString place() const {
        const auto view = picture()->viewState();
        return QString("fit \"%1\", zoom %2, middle %3, %4, turned %5%6").arg(view["fit"].toString()).arg(view["zoom"].toDouble(), 0, 'f', 3)
            .arg(view["centerX"].toDouble(), 0, 'f', 2).arg(view["centerY"].toDouble(), 0, 'f', 2).arg(view["rotation"].toInt()).arg(picture()->loupeActive() ? ", loupe" : "");
    }
    bool stands() const { return QTest::qWaitFor([&] { return h->object("keyboardPan")->property("rest").toReal() <= 0; }, kWait); }
    // Shows the photo in the place that the row names, with the keyboard.
    bool showIn(const QString& where) {
        if (where == "the photo view") return true;
        if (where == "beside the grid") {
            h->viewer.trigger("view-combined");
            if (!QTest::qWaitFor([&] { return flag(*h, "combinedMode") && !h->fileGrid.loading() && h->fileGrid.count() == 2; }, kWait)) return false;
            QMetaObject::invokeMethod(h->window, "focusPane", Q_ARG(QVariant, QString("preview")));
            return QTest::qWaitFor([&] { return !flag(*h, "gridScope") && picture()->hasActiveFocus(); }, kWait);
        }
        h->monitor.setControllerWindow(h->window);
        if (!h->monitor.detachPane("preview", h->viewer.displayManager()->displays().first().id)) return false;
        const auto apart = [&] { auto* own = picture()->window(); return own && own != h->window && own->isExposed() && picture()->width() > 0 && !h->monitor.saving(); };
        if (!QTest::qWaitFor(apart, kWait)) return false;
        picture()->window()->requestActivate(); focusCanvas(*h);
        return QTest::qWaitFor([&] { return QGuiApplication::focusWindow() == picture()->window() && h->window->property("keysHost").toString() == "preview" && picture()->hasActiveFocus(); }, kWait);
    }
private slots:
    void initTestCase() {
        openWindow(); if (QTest::currentTestFailed()) return;
        for (const char* key : {"Shift+Right", "R"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
    }
    void init() {
        failOnMainThreadWarning(QRegularExpression("\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign|Binding loop)"));
        if (flag(*h, "gridMode") || flag(*h, "combinedMode")) h->viewer.trigger("view-preview");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "gridMode") && !flag(*h, "combinedMode") && !flag(*h, "comparing") && !flag(*h, "modalOpen"), kWait);
        clearNotices(); QVERIFY(activate(*h));
    }
    void cleanup() { if (h) QMetaObject::invokeMethod(h->viewer.compare(), "end"); }
    void cleanupTestCase() { closeWindow(); }

    void aPlayingAnimationStaysWhereItWasPut_data() {
        QTest::addColumn<QString>("where");
        for (const char* where : {"the photo view", "beside the grid", "a window of its own"}) QTest::newRow(where) << QString(where);
    }
    void aPlayingAnimationStaysWhereItWasPut() {
        QFETCH(QString, where);
        Folder folder; QVERIFY(folder.written); QVERIFY(openAnimation(folder));
        const auto back = qScopeGuard([&] {
            if (picture()->window() == h->window) return;
            h->monitor.redockPane("preview"); QTRY_VERIFY_WITH_TIMEOUT(picture()->window() == h->window, kWait);
        });
        QVERIFY(showIn(where)); QVERIFY(plays());
        auto* const window = picture()->window();
        // Each way to change the view, and then some more pictures.
        picture()->zoomTo(6 * window->devicePixelRatio());
        QString now = place(); QVERIFY2(now.startsWith("fit \"\""), qPrintable(now));
        QVERIFY(plays()); QCOMPARE(place(), now);

        QTest::keyClick(window, Qt::Key_Right, Qt::ShiftModifier); QVERIFY(stands());
        QVERIFY2(place() != now, "the key"); now = place();
        QVERIFY(plays()); QCOMPARE(place(), now);

        const QPoint middle = picture()->mapToScene(QPointF(picture()->width() / 2, picture()->height() / 2)).toPoint();
        QTest::mouseMove(window, middle); QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, middle);
        QTest::mouseMove(window, middle + QPoint(20, 15)); QTest::mouseMove(window, middle + QPoint(40, 30));
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, middle + QPoint(40, 30));
        QVERIFY2(place() != now, "the mouse"); now = place();
        QVERIFY(plays()); QCOMPARE(place(), now);

        QWheelEvent wheel(QPointF(middle), QPointF(window->mapToGlobal(middle)), {}, QPoint(0, 120), Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
        QVERIFY2(place() != now, "the wheel"); now = place();
        QVERIFY(plays()); QCOMPARE(place(), now);

        QTest::keyClick(window, Qt::Key_R); QTRY_COMPARE_WITH_TIMEOUT(picture()->rotation(), 90, kWait); now = place();
        QVERIFY(plays()); QCOMPARE(place(), now);

        picture()->actualSize(); const QString actual = place(); QVERIFY(plays()); QCOMPARE(place(), actual); // a fixed size stays as well
        picture()->beginLoupe(10, 10); now = place(); QVERIFY(picture()->loupeActive());
        QVERIFY(plays()); QCOMPARE(place(), now);
        picture()->endLoupe(); QCOMPARE(place(), actual);
    }
    void theNextPhotoStartsItsOwnView() {
        Folder folder; QVERIFY(folder.written); QVERIFY(openAnimation(folder));
        const QString fitted = place(); QVERIFY2(fitted.startsWith("fit \"shrink\""), qPrintable(fitted));
        const auto turn = [&] { picture()->rotateClockwise(); picture()->zoomTo(6); picture()->panBy(50, 20); };
        turn(); QVERIFY(plays()); QVERIFY(place() != fitted);
        h->viewer.next(); // as large as the animation
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageReady() && h->viewer.isCurrentImage(folder.path(0)) && !animationController()->isActive(), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(place(), fitted, kWait);
        turn(); QVERIFY(place() != fitted);
        h->viewer.previous();
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.isCurrentImage(folder.gif) && animationController()->isPlaying(), kWait);
        QVERIFY(plays()); QCOMPARE(place(), fitted);
    }
    void aComparisonGivesItBackAsItWas() {
        Folder folder; QVERIFY(folder.written); QVERIFY(openAnimation(folder));
        picture()->zoomTo(6); picture()->panBy(50, 20);
        const QString before = place();
        QMetaObject::invokeMethod(h->object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({folder.gif, folder.path(0)})));
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "comparing") && picture()->image().isNull(), kWait);
        QMetaObject::invokeMethod(h->viewer.compare(), "end");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "comparing") && !picture()->image().isNull(), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(place(), before, kWait);
        QVERIFY(plays()); QCOMPARE(place(), before);
    }
};

QTEST_MAIN(AnimationPlaceUiTests)
#include "animation_place_ui_tests.moc"
