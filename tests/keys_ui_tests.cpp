// BUTTON-SPACE, BACK-STOPS-FOLDER-STEP and KEY-REPEAT-PAN: what Space, Back, a held key and the wheel do in the shipped Main.qml, with the
// real decoder on generated photos. One window for all cases.
#include "culling_ui_support.hpp"
#include "drive_look.hpp"
#include "folder_history_wiring.hpp"
#include "glancelot/animation_controller.hpp"
#include "main_thread_warnings.hpp"
#include <QThread>

class KeysUiTests : public QObject, private CullingWindow {
    Q_OBJECT
    struct Gate { std::atomic_bool closed{false}; std::atomic_int waiting{0}; }; // of the thread that steps and lists folders
    std::shared_ptr<Gate> gate = std::make_shared<Gate>();
    fs_watch::ControllerTestHooks hooks;

    // As the system reports a key: first whether it is a shortcut, and as a key press only if it isn't.
    void down(int key, bool repeat = false, Qt::KeyboardModifiers modifiers = {}, quint32 scanCode = 0, const QString& text = {}) const {
        static ulong time = 500000;
        if (QWindowSystemInterface::handleShortcutEvent(h->window, ++time, key, modifiers, scanCode, 0, 0, text, repeat)) return;
        QKeyEvent press(QEvent::KeyPress, key, modifiers, scanCode, 0, 0, text, repeat); QCoreApplication::sendEvent(h->window, &press);
    }
    void up(int key, Qt::KeyboardModifiers modifiers = {}, quint32 scanCode = 0) const {
        QKeyEvent release(QEvent::KeyRelease, key, modifiers, scanCode, 0, 0); QCoreApplication::sendEvent(h->window, &release);
    }
    bool settled() const { return QTest::qWaitFor([&] { return !h->viewer.navigating() && !h->viewer.loading(); }, kWait); }
    bool shows(const Media& media, int photo) const { return QTest::qWaitFor([&] { return h->viewer.isCurrentImage(media.path(photo)) && !h->viewer.navigating() && !h->viewer.loading(); }, kWait); }
    static QString leaf(const QString& folder) { return QFileInfo(QDir::fromNativeSeparators(folder)).fileName(); }
    void nothingMore() const { QTest::qWait(300); } // sleep-ok: nothing may come now
    QQuickItem* pane(int index) const { return named(h->window, QString("comparePane-%1").arg(index)); }
    // By key: after a step the pane names its photo as the folder's list does, on Windows with "\\".
    bool shows(int pane, const QString& photo) const { return fs_watch::key(candidate(pane)["path"].toString()) == fs_watch::key(photo); }
    QVariantMap candidate(int index) const { return h->viewer.compare()->property("candidates").toList().value(index).toMap(); }
    bool compared(const QStringList& photos) {
        QMetaObject::invokeMethod(h->object("compareFlow"), "begin", Q_ARG(QVariant, photos));
        return QTest::qWaitFor([&] {
            for (qsizetype i = 0; i < photos.size(); ++i) if (!shows(int(i), photos[i]) || candidate(int(i))["state"].toString() != "ready") return false;
            return flag(*h, "comparing") && pane(0)->hasActiveFocus();
        }, kWait);
    }
    // Two frames, beside a still photo.
    static bool writeAnimation(const QString& path) {
        QByteArray bytes("GIF89a\2\0\2\0\x80\0\0\0\xFF\0\0\0\xFF", 19);
        bytes += QByteArray("\x21\xFF\x0BNETSCAPE2.0\3\1\0\0\0", 19);
        for (const char* frame : {"\x44", "\x4C"}) bytes += QByteArray("\x21\xF9\4\0\x0A\0\0\0\x2C\0\0\0\0\2\0\2\0\0\2\2", 20) + frame + QByteArray("\1\0", 2);
        return writeAll(path, bytes + ';');
    }
    struct Animation : Media {
        QString gif = dir.filePath("moving.gif");
        Animation() : Media(1, kPhoto) { writeAnimation(gif); }
    };
    bool openAnimation(const Animation& media) {
        h->viewer.open(media.gif);
        auto* animation = h->viewer.animationController();
        if (!QTest::qWaitFor([&] { return h->viewer.imageReady() && animation->isActive() && animation->frameCount() == 2 && shownPath() == media.gif; }, kWait)) return false;
        animation->pause(); h->window->setProperty("hudVisible", true); focusCanvas(*h);
        return h->canvas()->hasActiveFocus();
    }
private slots:
    void initTestCase() {
        hooks.beforeNavigation = [gate = gate] { ++gate->waiting; while (gate->closed) QThread::msleep(1); --gate->waiting; }; // sleep-ok: a folder that takes its time, on its own thread
        hooks.orderSettleMs = 600000; // the folders here have just been made, and aren't listed once more for that
        fs_watch::controllerTestHooks = &hooks;
        openWindow(); if (QTest::currentTestFailed()) return;
        folder_history_wiring::follow(h->viewer, h->history); // as app/main.cpp joins them
        for (const char* key : {"Right", "Left", "Space", "R", "3"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
    }
    void init() {
        failOnMainThreadWarning(QRegularExpression("\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign)"));
        if (flag(*h, "gridMode")) h->viewer.trigger("grid");
        culling->setAdvance(false); h->viewer.setBoundaryMode("stop"); h->viewer.setWheelMode("navigate"); h->viewer.resetBindings();
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "gridMode") && !flag(*h, "comparing"), kWait);
        clearNotices(); QVERIFY(activate(*h));
    }
    void cleanup() { gate->closed = false; if (h) { QMetaObject::invokeMethod(h->viewer.compare(), "end"); keyUp(Qt::Key_Right, 0); } }
    void cleanupTestCase() { gate->closed = false; closeWindow(); fs_watch::controllerTestHooks = nullptr; }

    // ---- BUTTON-SPACE
    void spacePressesTheButtonThatHasTheKeys_data() {
        QTest::addColumn<QString>("name");
        for (const char* name : {"settingsButton", "cullingPick", "cullingStar2", "deleteNoticeClose", "compareFit"}) QTest::newRow(name) << QString(name);
    }
    void spacePressesTheButtonThatHasTheKeys() {
        QFETCH(QString, name);
        Animation media; QVERIFY(openAnimation(media));
        if (name == "compareFit") QVERIFY(compared({media.gif, media.path(0)}));
        if (name.startsWith("culling")) { press(Qt::Key_3); QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 3, kWait); } // brings its bar
        if (name.startsWith("deleteNotice")) QMetaObject::invokeMethod(h->object("deleteFlow"), "keepNotice", Q_ARG(QVariant, QString("A message that stays.")), Q_ARG(QVariant, QString("warning")));
        QPointer<QQuickItem> button; QTRY_VERIFY_WITH_TIMEOUT((button = part(qPrintable(name))) && button->isVisible(), kWait);
        button->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(button->hasActiveFocus() && button->property("visualFocus").toBool(), kWait);
        QSignalSpy clicked(button.data(), SIGNAL(clicked())), played(h->viewer.animationController(), SIGNAL(playingChanged()));
        press(Qt::Key_Space);
        QCOMPARE(clicked.size(), 1); QCOMPARE(played.size(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(media.gif).exists() && isWritten(media.gif), kWait);
        if (name != "settingsButton") return;
        QTRY_VERIFY_WITH_TIMEOUT(h->object("settingsDialog")->property("opened").toBool(), kWait);
        QMetaObject::invokeMethod(h->object("settingsDialog"), "close"); QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
    }
    // Without a button that has the keys it plays, also after a click on one, and only once while it is held.
    void spacePlaysAtThePhoto() {
        Animation media; QVERIFY(openAnimation(media));
        QSignalSpy played(h->viewer.animationController(), SIGNAL(playingChanged()));
        down(Qt::Key_Space); for (int i = 0; i < 5; ++i) down(Qt::Key_Space, true); up(Qt::Key_Space);
        QCOMPARE(played.size(), 1); QVERIFY(h->viewer.animationController()->isPlaying());
        press(Qt::Key_3); QTRY_VERIFY_WITH_TIMEOUT(shownStars() == 3 && part("cullingPick")->isVisible(), kWait);
        click("cullingPick"); QTRY_VERIFY_WITH_TIMEOUT(culling->shown().value("picked").toBool(), kWait);
        press(Qt::Key_Space); QCOMPARE(played.size(), 2); QVERIFY(culling->shown().value("picked").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(isWritten(media.gif), kWait);
    }

    // ---- BACK-STOPS-FOLDER-STEP
    void backGoesBackWithoutTheNextFolder_data() { QTest::addColumn<bool>("back"); QTest::newRow("with Back") << true; QTest::newRow("without it the next folder comes") << false; }
    void backGoesBackWithoutTheNextFolder() {
        QFETCH(bool, back);
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto photo = [&](const char* folder, int i) { return root.filePath(QString("%1/p%2.png").arg(QLatin1String(folder)).arg(i)); };
        QImage image(kPhoto, QImage::Format_RGB32); image.fill(Qt::darkCyan);
        for (const char* folder : {"a", "b", "c"}) { QVERIFY(QDir(root.path()).mkdir(folder)); for (int i : {1, 2}) QVERIFY(image.save(photo(folder, i))); }
        h->viewer.setBoundaryMode("continue");
        for (const char* folder : {"a", "b"}) { h->viewer.open(photo(folder, 1)); QTRY_VERIFY_WITH_TIMEOUT(h->viewer.isCurrentImage(photo(folder, 1)) && h->viewer.imageReady() && h->viewer.fileCount() == 2, kWait); QVERIFY(settled()); }
        QTRY_COMPARE_WITH_TIMEOUT(leaf(h->history.backDirectory()), QString("a"), kWait);
        h->viewer.raiseRoot(); // an opened photo's own folder is all that steps cover at first
        QTRY_COMPARE_WITH_TIMEOUT(fs_watch::key(fs_watch::display(h->viewer.snapshot().root)), fs_watch::key(root.path()), kWait); QVERIFY(settled());
        QVERIFY(h->viewer.isCurrentImage(photo("b", 1)));
        int next = 0;
        const auto watch = connect(&h->viewer, &ViewerController::stateChanged, this, [&] { if (leaf(QFileInfo(h->viewer.filePath()).path()) == "c" || leaf(h->viewer.directory()) == "c") ++next; });
        // The drive is asked about the folder to go back to. It answers after the folder step has had its time.
        const auto answer = std::make_shared<std::atomic_bool>(false);
        drive_look::testHook = [answer, gui = QThread::currentThread()](const QString&) { while (!*answer && QThread::currentThread() != gui) QThread::msleep(1); }; // sleep-ok: a slow drive, on its own thread
        const auto over = qScopeGuard([&] { *answer = true; drive_look::testHook = nullptr; disconnect(watch); });
        gate->closed = true;
        h->viewer.nextFolder(); QTRY_COMPARE_WITH_TIMEOUT(gate->waiting.load(), 1, kWait);
        h->viewer.next();
        if (back) h->history.navigateBack(); else *answer = true;
        gate->closed = false; QTRY_COMPARE_WITH_TIMEOUT(gate->waiting.load(), 0, kWait);
        if (!back) { QTRY_VERIFY_WITH_TIMEOUT(next > 0 && leaf(h->viewer.directory()) == "c", kWait); QVERIFY(settled()); return; }
        nothingMore(); QCOMPARE(next, 0);
        *answer = true;
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.isCurrentImage(photo("a", 1)), kWait); QVERIFY(settled());
        QCOMPARE(next, 0); QCOMPARE(leaf(h->viewer.directory()), QString("a"));
    }

    // ---- KEY-REPEAT-PAN
    void aHeldKeyGoesOnUntilItIsLetGo_data() {
        QTest::addColumn<QString>("binding"); QTest::addColumn<int>("key"); QTest::addColumn<int>("later"); QTest::addColumn<Qt::KeyboardModifiers>("modifiers"); QTest::addColumn<int>("scanCode");
        const auto none = Qt::KeyboardModifiers();
        QTest::newRow("as it comes") << QString() << int(Qt::Key_Right) << int(Qt::Key_Right) << none << 0x14d;
        QTest::newRow("without a scan code") << QString() << int(Qt::Key_Right) << int(Qt::Key_Right) << none << 0;
        QTest::newRow("another shortcut") << "J" << int(Qt::Key_J) << int(Qt::Key_J) << none << 0x24;
        QTest::newRow("with Shift") << "Shift+J" << int(Qt::Key_J) << int(Qt::Key_J) << Qt::KeyboardModifiers(Qt::ShiftModifier) << 0x24;
        QTest::newRow("with Ctrl") << "Ctrl+J" << int(Qt::Key_J) << int(Qt::Key_J) << Qt::KeyboardModifiers(Qt::ControlModifier) << 0x24;
        QTest::newRow("the layout changes meanwhile") << "J" << int(Qt::Key_J) << 0x041e << none << 0x24; // the same key
    }
    void aHeldKeyGoesOnUntilItIsLetGo() {
        QFETCH(QString, binding); QFETCH(int, key); QFETCH(int, later); QFETCH(Qt::KeyboardModifiers, modifiers); QFETCH(int, scanCode);
        if (!binding.isEmpty()) { QVERIFY(h->viewer.setBinding("next", binding)); WAIT_FIRST_KEY(*h, binding); }
        Media media(6, kPhoto); QVERIFY(openPhotos(media));
        down(key, false, modifiers, quint32(scanCode)); QVERIFY(shows(media, 1));
        for (int photo = 2; photo <= 4; ++photo) { down(later, true, modifiers, quint32(scanCode)); QVERIFY(shows(media, photo)); }
        up(later, modifiers, quint32(scanCode));
        nothingMore(); QVERIFY(shows(media, 4));
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageFinal(), kWait); // the last one in full
        down(later, true, modifiers, quint32(scanCode)); nothingMore(); QVERIFY(shows(media, 4)); // its press is over
        up(later, modifiers, quint32(scanCode));
    }
    // However many repeats come while a photo takes its time: one wish is kept, and letting go drops it.
    void repeatsMakeNoQueue_data() { QTest::addColumn<bool>("letGo"); QTest::newRow("still held") << false; QTest::newRow("let go") << true; }
    void repeatsMakeNoQueue() {
        QFETCH(bool, letGo);
        Media media(8, kPhoto); QVERIFY(openPhotos(media)); QVERIFY(settled());
        gate->closed = true;
        down(Qt::Key_Right); QTRY_COMPARE_WITH_TIMEOUT(gate->waiting.load(), 1, kWait);
        for (int i = 0; i < 20; ++i) { down(Qt::Key_Right, true); QCoreApplication::processEvents(); }
        if (letGo) up(Qt::Key_Right);
        gate->closed = false;
        QVERIFY(shows(media, letGo ? 1 : 2)); nothingMore(); QVERIFY(shows(media, letGo ? 1 : 2));
        up(Qt::Key_Right);
    }
    // Each photo is seen: the next step waits until the one before it shows.
    void noPhotoIsPassedUnseen() {
        Media media(9); QVERIFY(openPhotos(media));
        QString last = h->viewer.filePath(); bool seen = true; int passed = 0;
        const auto watch = connect(&h->viewer, &ViewerController::stateChanged, this, [&] {
            if (h->viewer.filePath() != last) { passed += !seen; last = h->viewer.filePath(); seen = false; }
            seen = seen || (!h->viewer.loading() && h->viewer.imageReady());
        });
        const auto over = qScopeGuard([&] { disconnect(watch); });
        down(Qt::Key_Right);
        for (QDeadlineTimer limit(60000); !h->viewer.isCurrentImage(media.path(8)) && !limit.hasExpired();) { down(Qt::Key_Right, true); QCoreApplication::processEvents(); }
        up(Qt::Key_Right); QVERIFY(shows(media, 8)); QCOMPARE(passed, 0);
    }
    void theEndOfTheFolderIsSaidOnce() {
        Media media(3, kPhoto); QVERIFY(openPhotos(media, 1)); QVERIFY(settled());
        down(Qt::Key_Right); QVERIFY(shows(media, 2));
        const auto following = [&] { return h->object("heldStep")->property("command").toString(); };
        QCOMPARE(following(), QString("next"));
        down(Qt::Key_Right, true); QTRY_VERIFY_WITH_TIMEOUT(h->viewer.status().contains("Folder boundary reached"), kWait); QVERIFY(settled());
        for (int i = 0; i < 3; ++i) { down(Qt::Key_Right, true); QCoreApplication::processEvents(); QVERIFY(settled()); }
        QTRY_COMPARE_WITH_TIMEOUT(following(), QString(), kWait); QVERIFY(shows(media, 2)); // the repeats of this press ask for nothing more
        up(Qt::Key_Right);
        down(Qt::Key_Right); QCOMPARE(following(), QString("next")); up(Qt::Key_Right); QCOMPARE(following(), QString()); // a new press says it again
        QVERIFY(settled());
    }
    void anotherWindowEndsIt() {
        Media media(6, kPhoto); QVERIFY(openPhotos(media));
        down(Qt::Key_Right); QVERIFY(shows(media, 1));
        QWindow other; other.resize(200, 100); other.show(); other.requestActivate();
        QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == &other, kWait);
        h->window->requestActivate(); QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == h->window, kWait);
        for (int i = 0; i < 5; ++i) down(Qt::Key_Right, true);
        nothingMore(); QVERIFY(shows(media, 1));
        up(Qt::Key_Right);
    }
    void aDialogEndsIt() {
        Media media(6, kPhoto); QVERIFY(openPhotos(media));
        down(Qt::Key_Right); QVERIFY(shows(media, 1));
        const auto repeat = [&] { for (int i = 0; i < 5; ++i) { down(Qt::Key_Right, true); QCoreApplication::processEvents(); } nothingMore(); };
        h->viewer.trigger("shortcuts-help"); QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "modalOpen"), kWait);
        repeat(); QVERIFY(shows(media, 1));
        press(Qt::Key_Escape); QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
        repeat(); QVERIFY(shows(media, 1)); // it takes a new press
        up(Qt::Key_Right);
    }
    void nothingElseRepeats() {
        Photos media(4); QVERIFY(openPhotos(media)); culling->setAdvance(true);
        const int turned = h->canvas()->rotation();
        down(Qt::Key_R); for (int i = 0; i < 5; ++i) { down(Qt::Key_R, true); QCoreApplication::processEvents(); } up(Qt::Key_R);
        QCOMPARE((h->canvas()->rotation() - turned + 360) % 360, 90);
        down(Qt::Key_3); for (int i = 0; i < 5; ++i) { down(Qt::Key_3, true); QCoreApplication::processEvents(); } QVERIFY(shows(media, 1));
        for (int i = 0; i < 5; ++i) down(Qt::Key_3, true);
        up(Qt::Key_3); nothingMore();
        QVERIFY(shows(media, 1)); QCOMPARE(marks(media.path(0), "rating").toInt(), 3); QCOMPARE(marks(media.path(1), "rating").toInt(), 0);
        QVERIFY(allWritten(media)); culling->setAdvance(false);
        // Nor a button under a held key.
        h->window->setProperty("hudVisible", true);
        auto* button = part("cullingPick"); press(Qt::Key_3); QTRY_VERIFY_WITH_TIMEOUT(button->isVisible(), kWait);
        button->forceActiveFocus(Qt::TabFocusReason); QTRY_VERIFY_WITH_TIMEOUT(button->hasActiveFocus(), kWait);
        QSignalSpy clicked(button, SIGNAL(clicked()));
        for (const int key : {Qt::Key_Return, Qt::Key_Space}) { down(key); for (int i = 0; i < 5; ++i) down(key, true); up(key); }
        QCOMPARE(clicked.size(), 2);
        QVERIFY(allWritten(media));
    }
    void itGoesOnInAComparison() {
        Media media(5, kPhoto); QVERIFY(openPhotos(media)); QVERIFY(compared({media.path(0), media.path(1)}));
        const auto stands = [&](int photo) { return QTest::qWaitFor([&] { return shows(0, media.path(photo)) && candidate(0)["state"].toString() == "ready"; }, kWait); };
        down(Qt::Key_PageDown); QVERIFY(stands(2)); // the second pane has the one between
        down(Qt::Key_PageDown, true); QVERIFY(stands(3));
        down(Qt::Key_PageDown, true); QVERIFY(stands(4));
        down(Qt::Key_PageDown, true); QTRY_VERIFY_WITH_TIMEOUT(canvasNotice().contains("no later photo"), kWait);
        clearNotices(); for (int i = 0; i < 5; ++i) { down(Qt::Key_PageDown, true); QCoreApplication::processEvents(); }
        nothingMore(); QCOMPARE(canvasNotice(), QString()); QVERIFY(stands(4));
        up(Qt::Key_PageDown);
    }
    // In Pan mode the photo follows the fingers, sideways as well.
    void aSidewaysSwipeMovesThePhotoSideways_data() {
        QTest::addColumn<bool>("compare"); QTest::addColumn<QPoint>("pixels"); QTest::addColumn<QPoint>("angle"); QTest::addColumn<bool>("shift"); QTest::addColumn<QPointF>("moved");
        for (const bool compare : {false, true}) {
            const char* where = compare ? "comparing" : "one photo";
            QTest::addRow("%s, a trackpad sideways", where) << compare << QPoint(30, 0) << QPoint(60, 0) << false << QPointF(30, 0);
            QTest::addRow("%s, a trackpad slanting", where) << compare << QPoint(30, 12) << QPoint(60, 24) << false << QPointF(30, 12);
            QTest::addRow("%s, a wheel sideways", where) << compare << QPoint() << QPoint(120, 0) << false << QPointF(40, 0);
            QTest::addRow("%s, a wheel", where) << compare << QPoint() << QPoint(0, 120) << false << QPointF(0, 40);
            QTest::addRow("%s, Shift and a wheel", where) << compare << QPoint() << QPoint(0, 120) << true << QPointF(40, 0);
        }
    }
    void aSidewaysSwipeMovesThePhotoSideways() {
        QFETCH(bool, compare); QFETCH(QPoint, pixels); QFETCH(QPoint, angle); QFETCH(bool, shift); QFETCH(QPointF, moved);
        Media media(2); QVERIFY(openPhotos(media)); h->viewer.setWheelMode("pan");
        if (compare) QVERIFY(compared({media.path(0), media.path(1)}));
        auto* picture = compare ? qobject_cast<ImageCanvas*>(within(pane(0), "compareCanvas")) : h->canvas(); QVERIFY(picture);
        picture->zoomTo(2); QTRY_COMPARE_WITH_TIMEOUT(picture->zoom(), 2.0, kWait);
        const QPointF middle(picture->width() / 2, picture->height() / 2);
        const QPointF before = picture->imagePointAt(middle.x(), middle.y());
        sendWheel(*h, picture->mapToScene(middle).toPoint(), pixels, angle, shift ? Qt::ShiftModifier : Qt::NoModifier);
        const QPointF by = (before - picture->imagePointAt(middle.x(), middle.y())) * 2;
        QVERIFY2((by - moved).manhattanLength() < 0.5, qPrintable(QString("%1, %2").arg(by.x()).arg(by.y())));
    }
};

QTEST_MAIN(KeysUiTests)
#include "keys_ui_tests.moc"
