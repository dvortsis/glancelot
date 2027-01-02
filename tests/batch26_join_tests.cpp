// What two of the packets D3, CLOUD-FILES, E4, C2A and C3 do together, in one window of the shipped Main.qml: a photo whose content is
// only online and the moves of a person, marks and compared photos; and a graphics card that stopped while marks or compared photos
// are on screen. The sync program's part is played by the worker of cloud_files_test_support.hpp. The losses are played, too: the news
// is sent as the scene graph sends it. Nothing here looks at pixels; render_reuse draws with a graphics card.
#include "culling_ui_support.hpp"
#include "cloud_files_test_support.hpp"
#include "decoder_ahead.hpp"
#include "drive_look.hpp"
#include "folder_history_wiring.hpp"
#include "graphics_watch.hpp"
#include "online_fetch.hpp"

using glancelot::detail::OnlineFetch;
using glancelot::render::GraphicsCard;
using glancelot::render::GraphicsWatch;

class Batch26JoinTests final : public QObject, private CullingWindow {
    Q_OBJECT
    cloud_test::Place files{4};                     // p1.png to p4.png; its hooks are for the one window
    std::unique_ptr<cloud_test::HookScope> hooked;
    static QString leaf(const QString& path) { return path.section('/', -1); }
    QString now() const { return leaf(h->viewer.filePath()) + ": " + h->viewer.status() + " | downloads: " + files.fetches().join(' ') + " | notice: " + canvasNotice(); }
    bool shows(const QString& path) const {
        return QTest::qWaitFor([&] { return h->viewer.isCurrentImage(path) && h->viewer.imageReady() && !h->viewer.loading() && !h->viewer.navigating() && !h->viewer.directoryPending(); }, kWait);
    }
    bool offers(const QString& path) const {
        return QTest::qWaitFor([&] { return h->viewer.isOpenPhoto(path) && !h->viewer.imageReady() && !h->viewer.loading() && !h->viewer.navigating() && h->viewer.status().contains("only online"); }, kWait);
    }
#define VERIFY_SHOWS(path) QVERIFY2(shows(path), qPrintable(now()))
#define VERIFY_OFFERS(path) QVERIFY2(offers(path), qPrintable(now()))
    // Another picture of the same name, in a folder that this test made. Nothing that was kept of the one before it counts any more.
    static bool renew(const QTemporaryDir& folder, const QString& name) {
        static int width = 100;
        QImage image(QSize(++width, 60), QImage::Format_RGB32); image.fill(QColor::fromHsv(width * 7 % 360, 200, 200));
        return folder.isValid() && !name.contains('/') && image.save(folder.filePath(name));
    }
    // This photo has a new version, and its content is only online. The mark comes first, so that nothing reads it in between.
    bool goesOnline(int photo) const { files.away(photo); return renew(files.media, files.name(photo)); }
    bool photoView() {
        h->viewer.trigger("view-preview");
        h->window->requestActivate();
        if (!QTest::qWaitFor([&] { return !flag(*h, "combinedMode") && !flag(*h, "gridMode") && QGuiApplication::focusWindow() == h->window; }, kWait)) return false;
        focusCanvas(*h);
        return QTest::qWaitFor([&] { return h->canvas()->hasActiveFocus() && !flag(*h, "gridScope"); }, kWait);
    }
    // ---- compared photos ----
    QObject* compare() const { return h->viewer.compare(); }
    QVariantMap row(int pane) const { return compare()->property("candidates").toList().value(pane).toMap(); }
    QQuickItem* pane(int index) const { return named(h->window, QString("comparePane-%1").arg(index)); }
    bool ready(int index) const { return QTest::qWaitFor([&] { return row(index)["state"].toString() == "ready"; }, kWait); }
    bool compared(const QStringList& photos) const {
        QMetaObject::invokeMethod(h->object("compareFlow"), "begin", Q_ARG(QVariant, photos));
        return flag(*h, "comparing") && ready(0) && ready(1);
    }
    bool selectPane(int index) const {
        compare()->setProperty("activePane", index);
        return QTest::qWaitFor([&] { return pane(index) && pane(index)->hasActiveFocus(); }, kWait);
    }
    // ---- the graphics card ----
    static constexpr int kNever = 3600 * 1000;
    GraphicsWatch* watch() const { return GraphicsWatch::of(h->window); }
    bool lose() const { emit h->window->sceneGraphInvalidated(); return QTest::qWaitFor([&] { return watch()->lost(); }, kWait); }
    bool comeBack() const { emit h->window->sceneGraphInitialized(); return QTest::qWaitFor([&] { return !watch()->lost(); }, kWait); }
    static void playLosses() { GraphicsCard::testLost = true; GraphicsCard::testFirstWait = GraphicsCard::testHolds = kNever; GraphicsCard::testNow = std::max(GraphicsCard::testNow.load(), qint64(0)); }
    bool goBlind() const { // no more than one loss in this minute
        GraphicsCard::testNow = std::max(GraphicsCard::testNow.load(), qint64(0)) + GraphicsCard::kMinute + 1;
        playLosses();
        return lose() && watch()->blind() && !GraphicsCard::card().stopped();
    }
    // After too many losses and "Try again" nothing shows this photo until the card has held for a while, which it does in showAgain().
    void holdBack(int photo) {
        h->viewer.open(files.path(photo)); VERIFY_SHOWS(files.path(photo));
        QTRY_COMPARE_WITH_TIMEOUT(shownPath(), files.path(photo), kWait);
        GraphicsCard::testNow = std::max(GraphicsCard::testNow.load(), qint64(0)) + GraphicsCard::kMinute + 1;
        playLosses();
        for (int loss = 0; loss < 4; ++loss) { if (loss > 0) QVERIFY(comeBack()); QVERIFY(lose()); }
        QVERIFY(GraphicsCard::card().stopped());
        QTRY_VERIFY_WITH_TIMEOUT(GraphicsCard::message() && GraphicsCard::message()->isExposed(), kWait);
        GraphicsCard::testNow += GraphicsCard::kMinute + 1;
        QTest::keyClick(GraphicsCard::message(), Qt::Key_Return); QVERIFY(!GraphicsCard::card().stopped()); // Try again
        QVERIFY(comeBack()); QVERIFY(h->canvas()->photoHeldBack());
        GraphicsCard::testLost = false;             // a window that closes now loses nothing
        QVERIFY(photoView());
    }
    bool showAgain() const {
        GraphicsCard::testLost = false; GraphicsCard::testHolds = 20; emit h->window->sceneGraphInitialized();
        return QTest::qWaitFor([&] { return !h->canvas()->photoHeldBack() && !GraphicsCard::card().incident(); }, kWait);
    }
    static QString heldBackText() { return QStringLiteral("Wait until the photo is shown again."); }
    static constexpr int kReadable = 950; // the second in which closing again closes nothing, less what two clocks may differ by
    // The last line of the message of the card: what closing would stop or wait for.
    static QString closingSays() { const auto* message = GraphicsCard::message(); return message && message->isVisible() ? message->words().text.section('\n', -1) : QString(); }
private slots:
    void initTestCase() {
        QVERIFY(files.media.isValid() && files.control.isValid());
        hooked = std::make_unique<cloud_test::HookScope>(files.hooks);
        openWindow(); if (QTest::currentTestFailed()) return;
        folder_history_wiring::follow(h->viewer, h->history); // as app/main.cpp joins them
        for (const char* key : {"1", "2", "3", "5"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
    }
    void init() {
        OnlineFetch::restMs = 0;                    // what isn't downloaded here isn't just waiting for a rest
        files.mode({});
        QMetaObject::invokeMethod(compare(), "end");
        if (!h->window->isVisible()) { h->window->show(); QVERIFY(QTest::qWaitForWindowExposed(h->window)); } // a test closed it
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen") && h->object("transferFlow")->property("closePhase").toString().isEmpty(), kWait);
        h->viewer.open(files.path(1)); VERIFY_SHOWS(files.path(1));
        QVERIFY(photoView());
        clearNotices(); files.starts.clear();
    }
    void cleanupTestCase() {
        closeWindow(); hooked.reset();
        GraphicsCard::testForget();
    }

    // Back and Forward (E4) bring a photo that the person had open, so they download it, as opening it does.
    void backAndForwardDownload() {
        QTemporaryDir other; QVERIFY(other.isValid() && renew(other, "q1.png") && renew(other, "q2.png"));
        const QString before = other.filePath("q2.png");
        QVERIFY(cloud_test::put(files.control.filePath("q2.png.online"), "1"));
        h->history.clear(); h->history.recordVisit(other.path(), before); h->history.recordVisit(files.media.path(), files.path(1));
        QVERIFY(h->history.navigateBack()); VERIFY_SHOWS(before);
        QCOMPARE(files.fetches(), QStringList{"q2.png"});
        QVERIFY(goesOnline(1)); // it isn't in memory any more
        QVERIFY(h->history.navigateForward()); VERIFY_SHOWS(files.path(1));
        QCOMPARE(files.fetches(), (QStringList{"q2.png", "p1.png"}));
    }
    // F5, and the button that E4 shows for a photo that failed, on one that the app has opened and only offers.
    void tryingAgainDownloads_data() { QTest::addColumn<bool>("key"); QTest::newRow("F5") << true; QTest::newRow("the button") << false; }
    void tryingAgainDownloads() {
        QFETCH(bool, key);
        QVERIFY(goesOnline(2));
        h->viewer.preview(files.path(2), false); VERIFY_OFFERS(files.path(2));
        QCOMPARE(files.fetches(), QStringList());
        QVERIFY(h->viewer.recovery()->property("retryHelps").toBool());
        if (key) press(Qt::Key_F5);
        else {
            auto* button = part("recoveryRetry"); QVERIFY(button); QTRY_VERIFY_WITH_TIMEOUT(button->isVisible(), kWait);
            QTest::mouseClick(h->window, Qt::LeftButton, Qt::NoModifier, sceneCenter(button));
        }
        VERIFY_SHOWS(files.path(2)); QCOMPARE(files.fetches(), QStringList{"p2.png"});
    }
    // The folder that was asked for doesn't answer. A photo picked in the grid meanwhile opens when the person gives the folder up,
    // and it was the person who picked it.
    void aPickWhileAFolderIsWaitedForDownloads() {
        QTemporaryDir root; QVERIFY(root.isValid() && QDir(root.path()).mkdir("slow"));
        const QString slow = root.filePath("slow"); { QTemporaryDir made; QVERIFY(renew(made, "s1.png") && QFile::copy(made.filePath("s1.png"), slow + "/s1.png")); }
        QVERIFY(goesOnline(2));
        h->viewer.trigger("view-combined");
        auto* grid = part("photoGrid"); QVERIFY(grid);
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "combinedMode") && !h->fileGrid.loading() && h->fileGrid.count() >= 4 && !grid->property("placeCursor").toBool()
            && h->fileGrid.pathAt(h->fileGrid.cursorRow()) == files.path(1), kWait);
        QVERIFY(QMetaObject::invokeMethod(h->window, "focusPane", Q_ARG(QVariant, QVariant("grid"))));
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "gridScope"), kWait);
        const auto held = std::make_shared<std::atomic_bool>(true); const auto inside = std::make_shared<std::atomic_int>(0);
        drive_look::testHook = [held, inside, slow, gui = QThread::currentThread()](const QString& path) {
            if (QThread::currentThread() == gui || !QDir::fromNativeSeparators(path).startsWith(slow)) return;
            ++*inside; while (*held) QThread::msleep(2); --*inside; // sleep-ok: a drive that doesn't answer, on its own thread
        };
        const auto letGo = qScopeGuard([&] { *held = false; (void)QTest::qWaitFor([&] { return *inside == 0; }, kWait); drive_look::testHook = nullptr; });
        h->viewer.navigateDirectory(slow);
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.directoryPending() && *inside > 0, kWait);
        press(Qt::Key_Right);
        QTRY_COMPARE_WITH_TIMEOUT(leaf(h->fileGrid.pathAt(h->fileGrid.cursorRow())), QString("p2.png"), kWait);
        QCOMPARE(files.fetches(), QStringList()); QVERIFY(h->viewer.isCurrentImage(files.path(1)));
        h->viewer.cancelDirectoryNavigation();
        VERIFY_SHOWS(files.path(2)); QCOMPARE(files.fetches(), QStringList{"p2.png"});
    }
    // The app follows a file that gets another name. That is no wish for its content, and it takes none away.
    void aNewNameIsNoWish_data() { QTest::addColumn<bool>("wanted"); QTest::newRow("offered") << false; QTest::newRow("on its way") << true; }
    void aNewNameIsNoWish() {
        QFETCH(bool, wanted);
        QVERIFY(goesOnline(2));
        if (wanted) { files.mode("hold"); h->viewer.next(); QTRY_VERIFY2_WITH_TIMEOUT(h->viewer.isOpenPhoto(files.path(2)) && files.fetching(), qPrintable(now()), kWait); }
        else { h->viewer.preview(files.path(2), false); VERIFY_OFFERS(files.path(2)); }
        const QString other = files.media.filePath("p2b.png"); QVERIFY(cloud_test::put(files.control.filePath("p2b.png.online"), "1"));
        QVERIFY(files.media.isValid() && QFile::rename(files.path(2), other));
        const auto back = qScopeGuard([&] { QFile::rename(other, files.path(2)); });
        h->viewer.reconcileRenamedPath(files.path(2), other);
        if (wanted) { files.mode({}); VERIFY_SHOWS(other); QCOMPARE(files.fetches(), (QStringList{"p2.png", "p2b.png"})); }
        else { VERIFY_OFFERS(other); QCOMPARE(files.fetches(), QStringList()); }
    }
    // The box of the download says "Press Esc to stop", wherever the keys are.
    void escapeInTheTreeStopsTheDownload() {
        QVERIFY(goesOnline(2)); files.mode("hold");
        h->viewer.setTreeVisible(true);
        const auto hide = qScopeGuard([&] { h->viewer.setTreeVisible(false); });
        auto* tree = part("folderTree"); QVERIFY(tree); QTRY_VERIFY_WITH_TIMEOUT(tree->isVisible(), kWait);
        h->viewer.next(); QTRY_VERIFY2_WITH_TIMEOUT(flag(*h, "fetching") && files.fetching(), qPrintable(now()), kWait);
        QVERIFY(QMetaObject::invokeMethod(tree, "focusList"));
        QTRY_COMPARE_WITH_TIMEOUT(h->window->property("focusRegion").toString(), QString("tree"), kWait);
        press(Qt::Key_Escape);
        QTRY_VERIFY2_WITH_TIMEOUT(!h->viewer.loading() && h->viewer.status().contains("stopped the download"), qPrintable(now()), kWait);
        QCOMPARE(h->window->property("focusRegion").toString(), QString("tree")); // and that was all it did
    }
    // While a photo is downloaded, the one before it is covered. A mark is for the photo that the window names.
    void aMarkDuringADownloadIsForThatPhoto() {
        QVERIFY(goesOnline(2)); files.mode("hold");
        h->viewer.next();
        QTRY_VERIFY2_WITH_TIMEOUT(flag(*h, "fetching") && files.fetching(), qPrintable(now()), kWait);
        press(Qt::Key_3);
        QTRY_VERIFY2_WITH_TIMEOUT(isWritten(files.path(2)) && !culling->saving() && inFile(files.path(2)) == 3, qPrintable(now()), kWait);
        QCOMPARE(nameOf(askFile(files.path(1))), QString("no sidecar"));
        files.mode({}); VERIFY_SHOWS(files.path(2));
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 3, kWait); QCOMPARE(files.fetches(), QStringList{"p2.png"});
    }
    // A photo that the person puts beside another one is downloaded. What a pane reads again by itself is offered, and Enter takes it.
    void aPaneDownloadsWhatThePersonPutThere() {
        QVERIFY(goesOnline(3));
        QVERIFY2(compared({files.path(1), files.path(3)}), qPrintable(row(1)["state"].toString()));
        QCOMPARE(files.of("compare-fetch"), QStringList{"p3.png"});
        QVERIFY(selectPane(1));
        QVERIFY(goesOnline(3)); // the sync program brings a new version, without its content
        QTRY_VERIFY2_WITH_TIMEOUT(row(1)["offered"].toBool(), qPrintable(row(1)["state"].toString()), kWait);
        QCOMPARE(files.of("compare-fetch"), QStringList{"p3.png"});
        QVERIFY(selectPane(1)); press(Qt::Key_Return);
        QVERIFY(ready(1)); QCOMPARE(files.of("compare-fetch"), (QStringList{"p3.png", "p3.png"}));
        QVERIFY(flag(*h, "comparing")); QCOMPARE(row(0)["state"].toString(), QString("ready"));
    }
    // The download that the person asked for has ended, and the photo can't be shown, because it is damaged. When the sync program
    // changes it later, it is offered. Only a new press downloads it again.
    void aDownloadThatEndedIsNoWishAnyMore() {
        const QString photo = files.name(3);
        const auto whole = qScopeGuard([&] { (void)renew(files.media, photo); });
        files.away(3); QVERIFY(files.media.isValid() && cloud_test::put(files.path(3), "not a photo"));
        const auto about = [&] { return row(1)["state"].toString() + ", reads: " + files.of("compare").join(' ') + ", downloads: " + files.of("compare-fetch").join(' '); };
        const QStringList photos{files.path(1), files.path(3)};
        QVERIFY(QMetaObject::invokeMethod(h->object("compareFlow"), "begin", Q_ARG(QVariant, photos)));
        QTRY_VERIFY2_WITH_TIMEOUT(files.of("compare-fetch").size() == 1 && row(1)["state"].toString() == "failed" && !row(1)["offered"].toBool(), qPrintable(about()), kWait);
        const auto reads = files.of("compare").count(photo);
        QVERIFY(goesOnline(3)); // a new version, without its content
        QTRY_VERIFY2_WITH_TIMEOUT(files.of("compare").count(photo) > reads && row(1)["offered"].toBool(), qPrintable(about()), kWait);
        QCOMPARE(files.of("compare-fetch"), QStringList{photo});
        QVERIFY(selectPane(1)); press(Qt::Key_Return);
        QVERIFY2(ready(1), qPrintable(about())); QCOMPARE(files.of("compare-fetch"), (QStringList{photo, photo}));
    }
    // A decoder that was started before its photo was known (open-faster) takes the word that this version was opened (CLOUD-FILES).
    void aReadyDecoderTakesTheWord() {
        using glancelot::detail::DecoderAhead;
        QProcess worker; worker.start(cloud_test::realDecoder(), {"--ahead"}); QVERIFY(worker.waitForStarted(kWait));
        const auto stop = qScopeGuard([&] { if (worker.state() != QProcess::NotRunning) { worker.kill(); worker.waitForFinished(kWait); } });
        worker.write(DecoderAhead::requestLine({"--opened", "1:2", "--tier", "fit", "--edge", "1024", files.path(1)}));
        QTRY_VERIFY_WITH_TIMEOUT(worker.canReadLine(), kWait);
        const auto line = worker.readLine();
        QCOMPARE(QJsonDocument::fromJson(line).object().value("phase").toString(), QString("probe"));
    }

    // From here on the graphics card stops. A compared photo that was left out has its place and its way back in its own pane.
    void aComparedPhotoIsLeftOut() {
        QVERIFY(compared({files.path(1), files.path(4)})); QVERIFY(selectPane(1));
        auto* canvas = qobject_cast<ImageCanvas*>(within(pane(1), "compareCanvas")); auto* notice = within(pane(1), "compareLeftOut"); QVERIFY(canvas && notice);
        QVERIFY(!notice->isVisible());
        const QSize narrow(760, 480); h->window->resize(narrow); h->viewer.setTextScale(1.5);
        const auto asBefore = qScopeGuard([&] { h->viewer.setTextScale(1); h->window->resize(kLarge); });
        GraphicsCard::testHolds = 20;
        GraphicsCard::testLeaveOut(canvas->testGraphicsName());
        QTRY_VERIFY_WITH_TIMEOUT(canvas->photoLeftOut() && notice->isVisible(), kWait);
        QVERIFY(within(notice, "leftOutPhotoText")->property("text").toString().contains("p4.png"));
        QVERIFY(!within(pane(0), "compareLeftOut")->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(h->window->size() == narrow && pane(1)->mapRectToScene(QRectF(0, 0, pane(1)->width(), pane(1)->height())).contains(place(notice)), kWait);
        press(Qt::Key_Return);                      // not "open it on its own"
        QTRY_VERIFY_WITH_TIMEOUT(!canvas->photoLeftOut() && !notice->isVisible(), kWait); QVERIFY(flag(*h, "comparing"));
        QTRY_VERIFY_WITH_TIMEOUT(!GraphicsCard::card().incident(), kWait);
    }
    // After too many losses nothing is drawn until the card has held for a while. No mark goes to a photo that nobody sees meanwhile.
    void nobodyMarksAPhotoThatIsHeldBack() {
        const auto over = qScopeGuard([&] { (void)showAgain(); });
        holdBack(4); if (QTest::currentTestFailed()) return;
        QMetaObject::invokeMethod(h->window, "wakeHud");
        QTRY_VERIFY_WITH_TIMEOUT(part("cullingStar2")->isVisible(), kWait);
        using Input = QWindowSystemInterface;
        const auto down = [&](bool again) { Input::handleKeyEvent<Input::SynchronousDelivery>(h->window, QEvent::KeyPress, Qt::Key_2, Qt::NoModifier, "2", again); };
        for (const char* way : {"the key", "the button", "a key that copies"}) { // all of them say it, in the same place
            clearNotices(); QMetaObject::invokeMethod(h->window, "wakeHud");
            if (qstrcmp(way, "the key") == 0) down(false); else if (qstrcmp(way, "the button") == 0) click("cullingStar2"); else press(Qt::Key_C, Qt::ControlModifier);
            QTRY_VERIFY2_WITH_TIMEOUT(canvasNotice() == heldBackText(), way, kWait);
            QVERIFY2(!culling->saving() && shownStars() <= 0, way);
            if (qstrcmp(way, "the key") != 0) continue;
            clearNotices(); for (int i = 0; i < 3; ++i) down(true); // it stays down, and says it once
            QCOMPARE(canvasNotice(), QString());
            Input::handleKeyEvent<Input::SynchronousDelivery>(h->window, QEvent::KeyRelease, Qt::Key_2, Qt::NoModifier, "2");
        }
        for (const char* row : {"rate-2", "copy-path"}) QVERIFY2(!allowed(*h, row), row); // in a menu they stay grey
        QVERIFY(showAgain());
        press(Qt::Key_2); QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 2, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!culling->saving(), kWait); QCOMPARE(inFile(files.path(4)), 2);
    }
    // Only what acts on that photo waits. Files that were picked in the grid, or the folder in the tree, are in sight.
    void onlyCommandsForThePhotoThatIsHeldBackWait() {
        const auto over = qScopeGuard([&] { (void)showAgain(); h->viewer.setTreeVisible(false); });
        holdBack(4); if (QTest::currentTestFailed()) return;
        const QStringList always{"delete-current-file", "copy-image"}, picked{"copy-path", "copy-file", "delete-selection", "rename", "cut-selection", "copy-selection"};
        const auto waiting = [&] {
            QStringList ids;
            for (const QString& id : always + picked + QStringList{"rate-2"}) {
                QVariant held; QMetaObject::invokeMethod(h->window, "holdsBack", Q_RETURN_ARG(QVariant, held), Q_ARG(QVariant, id));
                if (held.toBool()) ids << id;
            }
            return ids;
        };
        const auto inPane = [&](const char* pane) {
            QMetaObject::invokeMethod(h->window, "focusPane", Q_ARG(QVariant, QVariant(pane)));
            return QTest::qWaitFor([&] { return flag(*h, "gridScope") == (qstrcmp(pane, "grid") == 0) && h->window->property("actionPane").toString() == pane; }, kWait);
        };
        QCOMPARE(waiting(), always + picked + QStringList{"rate-2"}); // the photo view
        h->viewer.trigger("view-combined");
        auto* grid = part("photoGrid"); QVERIFY(grid);
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "combinedMode") && !h->fileGrid.loading() && !grid->property("placeCursor").toBool() && h->fileGrid.pathAt(h->fileGrid.cursorRow()) == files.path(4), kWait);
        QVERIFY(inPane("grid")); QCOMPARE(waiting(), always);
        for (const QString& id : picked) QVERIFY2(allowed(*h, id), qPrintable(id));
        clearNotices(); QGuiApplication::clipboard()->setText("untouched");
        press(Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE_WITH_TIMEOUT(QGuiApplication::clipboard()->text(), QDir::toNativeSeparators(files.path(4)), kWait);
        QVERIFY2(canvasNotice() != heldBackText(), qPrintable(canvasNotice()));
        QVERIFY(inPane("preview")); QCOMPARE(waiting(), always + picked + QStringList{"rate-2"});
        h->viewer.setTreeVisible(true);
        auto* tree = part("folderTree"); QVERIFY(tree); QTRY_VERIFY_WITH_TIMEOUT(tree->isVisible(), kWait);
        QVERIFY(QMetaObject::invokeMethod(tree, "focusList"));
        QTRY_COMPARE_WITH_TIMEOUT(h->window->property("actionPane").toString(), QString("tree"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(waiting(), always + QStringList{"rate-2"}, kWait); // the folder under its cursor
        QVERIFY(h->canvas()->photoHeldBack());       // until now
    }
    // A key that is pressed in the window of a panel gets its answer there, and not as a notice of the main window.
    void aPanelsOwnWindowSaysThatAPhotoIsHeldBack() {
        const auto over = qScopeGuard([&] { (void)showAgain(); });
        holdBack(4); if (QTest::currentTestFailed()) return;
        const auto own = []() -> QQuickWindow* {
            for (auto* window : QGuiApplication::topLevelWindows()) if (window->objectName() == "detached-metadata" && window->isVisible()) return qobject_cast<QQuickWindow*>(window);
            return nullptr;
        };
        const auto back = qScopeGuard([&] { h->monitor.redockPane("metadata"); (void)QTest::qWaitFor([&] { return !own(); }, kWait); h->layout.setVisible("metadata", false); h->viewer.setMetadataVisible(false); });
        QVERIFY(h->monitor.detachPane("metadata", h->viewer.displayManager()->displays().first().id));
        QTRY_VERIFY_WITH_TIMEOUT(own() && own()->isExposed(), kWait);
        auto* panel = own(); panel->requestActivate();
        QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == panel && h->window->property("keysHost").toString() == "metadata", kWait);
        QVERIFY(h->canvas()->photoHeldBack());
        clearNotices();
        QTest::keyClick(panel, Qt::Key_2);
        const auto said = [&] { // what is drawn there
            QList<QQuickItem*> pending{panel->contentItem()};
            while (!pending.isEmpty()) { auto* item = pending.takeFirst(); if (item->isVisible() && item->property("text").toString() == heldBackText()) return true; pending << item->childItems(); }
            return false;
        };
        QTRY_VERIFY2_WITH_TIMEOUT(said(), qPrintable("in the main window: " + canvasNotice()), kWait);
        QCOMPARE(canvasNotice(), QString()); QVERIFY(!culling->saving());
    }
    // The window is asked to close while nothing can be drawn in it and a mark is still being written. The message of the card says so.
    // It closes when the mark is there, or when it is closed again after a moment, and a mark that failed keeps it open once. On a drive
    // that doesn't answer the moment is the same, and closing again also works when the card is back by then.
    void closingUnseenWaitsForTheMarks_data() {
        QTest::addColumn<QString>("end"); QTest::newRow("they are saved") << "saved"; QTest::newRow("closed again") << "again";
        QTest::newRow("no answer, closed again") << "stuck"; QTest::newRow("no answer, closed again when the card is back") << "stuck, back";
        QTest::newRow("they fail") << "fails"; // the last one, because its mark is lost
    }
    void closingUnseenWaitsForTheMarks() {
        QFETCH(QString, end);
        const bool stuck = end.startsWith("stuck");
        QSemaphore gate{0};
        const auto calm = qScopeGuard([this] { journal::detail::setHookForTesting({}); copy_safety::setFaultHookForTesting({}); culling->setStalledAfterForTesting(60000); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        holdWrites(gate);
        if (end == "fails") copy_safety::setFaultHookForTesting([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::Replace; });
        const int before = inFile(files.path(1)), stars = before == 5 ? 1 : 5;
        QTRY_COMPARE_WITH_TIMEOUT(std::max(0, shownStars()), std::max(0, before), kWait); // the marks of the photo have been read
        if (stuck) culling->setStalledAfterForTesting(20);
        press(stars == 5 ? Qt::Key_5 : Qt::Key_1);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), stars, kWait); QVERIFY(culling->saving());
        QTRY_COMPARE_WITH_TIMEOUT(culling->stalled(), stuck, kWait);
        const auto over = qScopeGuard([&] { GraphicsCard::testLost = false; GraphicsCard::testHolds = 20; (void)comeBack(); });
        QVERIFY(goBlind());
        QElapsedTimer since; since.start();
        h->window->close(); QVERIFY(h->window->isVisible());
        QVERIFY2(closingSays().startsWith("The marks of 1 photo aren't saved yet."), qPrintable(closingSays()));
        QCOMPARE(closingSays().contains("isn't answering"), stuck);
        if (end == "stuck, back") { QVERIFY(comeBack()); QVERIFY(!watch()->blind()); }
        if (end == "again" || stuck) {
            h->window->close(); QVERIFY(h->window->isVisible() || since.elapsed() >= kReadable); // a key that is pressed twice
            QTRY_VERIFY_WITH_TIMEOUT((h->window->close(), !h->window->isVisible()), kWait);
            QVERIFY(since.elapsed() >= kReadable); QVERIFY(culling->saving());
            gate.release(1000); QTRY_VERIFY_WITH_TIMEOUT(!culling->saving(), kWait);
        } else {
            since.restart();
            gate.release(1000); QTRY_VERIFY_WITH_TIMEOUT(!culling->saving(), kWait);
            if (end == "fails") {
                QTRY_VERIFY2_WITH_TIMEOUT(closingSays().startsWith("Some marks couldn't be saved."), qPrintable(closingSays()), kWait); QVERIFY(h->window->isVisible());
                h->window->close(); QVERIFY(h->window->isVisible() || since.elapsed() >= kReadable);
                QTRY_VERIFY_WITH_TIMEOUT((h->window->close(), !h->window->isVisible()), kWait);
            }
            QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
        }
        QCOMPARE(inFile(files.path(1)), end == "fails" ? before : stars);
    }
    // The same moment for what else closing waits for, and for what is still to be read: a second press that comes at once closes nothing.
    void closingUnseenCanBeReadFirst_data() {
        QTest::addColumn<QString>("what"); QTest::addColumn<QString>("says");
        QTest::newRow("a rename") << "rename" << "is still being renamed.";
        QTest::newRow("a new folder") << "folder" << "is still being created.";
        QTest::newRow("a paste that is being checked") << "paste" << "The items you pasted are still being checked.";
        QTest::newRow("a message that waits") << "message" << "A test has something to say. Close again to leave without it.";
        QTest::newRow("a rename that failed") << "failure" << "Something didn't work.";
    }
    void closingUnseenCanBeReadFirst() {
        QFETCH(QString, what); QFETCH(QString, says);
        const QTemporaryDir other; QVERIFY(other.isValid());
        const QString file = other.filePath("a.jpg"); QVERIFY(cloud_test::put(file, "mine"));
        auto* names = h->object("renameFlow"); auto* flow = h->object("transferFlow"); QVERIFY(names && flow);
        const auto call = [names](const char* function, const QVariant& with) { return QMetaObject::invokeMethod(names, function, Q_ARG(QVariant, with)); };
        const bool folder = what == "folder" || what == "message", runs = what != "message";
        const auto over = qScopeGuard([&] { GraphicsCard::testLost = false; GraphicsCard::testHolds = 20; (void)comeBack(); });
        QSemaphore gate{0};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); });
        const auto tidy = qScopeGuard([&] { // nothing of this is left for the next row
            gate.release(1000); flow->setProperty("phase", "");
            (void)QTest::qWaitFor([&] { return !names->property("running").toBool() && !flow->property("working").toBool(); }, kWait);
            for (const char* dialog : {"renameDialog", "newFolderDialog", "closeWhileWorking"}) QMetaObject::invokeMethod(h->object(dialog), "close");
            (void)QTest::qWaitFor([&] { return flow->property("closePhase").toString().isEmpty(); }, kWait);
        });
        holdWrites(gate);
        QVERIFY(call(folder ? "openNewFolder" : "openRename", folder ? other.path() : file));
        if (!folder) QVERIFY(h->object("renameField")->setProperty("text", "b.jpg"));
        if (runs) {
            QVERIFY(call(folder ? "executeCreateFolder" : "executeRename", false));
            QTRY_VERIFY_WITH_TIMEOUT(names->property(folder ? "folderRunning" : "renameRunning").toDouble() != 0, kWait);
        } else { // it waits for the dialog to close
            QVERIFY(QMetaObject::invokeMethod(names, "tellLater", Q_ARG(QVariant, QVariant("A test has something to say.")), Q_ARG(QVariant, QVariant(true)), Q_ARG(QVariant, QVariant())));
            QVERIFY(!names->property("waitingText").toString().isEmpty());
        }
        if (what == "paste") QVERIFY(flow->setProperty("phase", "planning")); // as while the paste is checked
        QVERIFY(goBlind());
        QElapsedTimer since; since.start();
        h->window->close(); QVERIFY(h->window->isVisible());
        if (what == "paste") { gate.release(1000); QTRY_VERIFY_WITH_TIMEOUT(!names->property("running").toBool(), kWait); } // the rename ends first
        if (what == "failure") { // and then the message comes by itself
            QVERIFY(QFile::remove(file));
            since.restart(); gate.release(1000);
        }
        QTRY_VERIFY2_WITH_TIMEOUT(closingSays().contains(says), qPrintable(closingSays()), kWait);
        h->window->close(); QVERIFY(h->window->isVisible() || since.elapsed() >= kReadable); // a key that is pressed twice
        QTRY_VERIFY_WITH_TIMEOUT((h->window->close(), !h->window->isVisible()), kWait);
        QVERIFY(since.elapsed() >= kReadable);
        QCOMPARE(names->property("running").toBool(), what == "rename" || what == "folder"); // it didn't just wait for the end
        gate.release(1000); QTRY_VERIFY_WITH_TIMEOUT(!names->property("running").toBool(), kWait);
        QCOMPARE(QFile::exists(other.filePath("b.jpg")), what == "rename" || what == "paste");
        QCOMPARE(QDir(other.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), qsizetype(what == "folder" ? 1 : 0));
    }
};

int main(int argc, char** argv) {
    CLOUD_WORKER(argc, argv);
    QGuiApplication app(argc, argv);
    Batch26JoinTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "batch26_join_tests.moc"
