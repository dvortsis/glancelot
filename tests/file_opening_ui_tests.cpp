// B8A: what a window does with files that other processes hand over, and Settings > Browsing > Opening photos, through the shipped
// Main.qml. Handing over between processes is in single_instance_tests.cpp; here the other process is a thread.
// With GLANCELOT_FILE_OPENING_SHOTS set, pictures go to the log as text.
#include "ui_test_support.hpp"
#include "association_scratch.hpp"
#include "drive_look.hpp"
#include "file_associations.hpp"
#include "file_opening.hpp"
#include "glancelot/settings_file.hpp"
#include "instance_router.hpp"
#include "open_requests.hpp"
#include "recovery_ux.hpp"
#include <QBuffer>
#include <QQmlProperty>
#include <QJSValue>
#include <QSemaphore>
#include <atomic>
#include <cstdio>
#include <thread>

using glancelot::FileAssociations;
using glancelot::FileOpening;
using glancelot::InstanceRouter;
using glancelot::OpenRequests;
using glancelot::RecoveryUx;

namespace {
constexpr int kWait = 20000;
QSemaphore drive; // gives the answers of a drive one by one, while `driveHolds`
std::atomic_bool driveHolds{false};
void holdDrive() { drive.tryAcquire(drive.available()); driveHolds = true; }
void letDriveGo(int answers) { driveHolds = false; drive.release(answers); }
// What the window says until the person closes it, oldest first.
QStringList notices(Harness& h) {
    QVariant kept = h.object("deleteFlow")->property("keptNotices");
    if (kept.metaType() == QMetaType::fromType<QJSValue>()) kept = kept.value<QJSValue>().toVariant();
    QStringList texts;
    for (const QVariant& one : kept.toList()) texts << one.toMap().value("text").toString();
    return texts;
}
bool says(Harness& h, const QString& part) {
    return QTest::qWaitFor([&] { return !notices(h).filter(part).isEmpty(); }, kWait);
}

QQuickItem* item(Harness& h, const QString& name) { return named(h.window, name); }
bool shown(Harness& h, const QString& name) { auto* found = item(h, name); return found && found->isVisible(); }
bool checked(Harness& h) { auto* found = item(h, "openInNewWindow"); return found && found->property("checked").toBool(); }
QQuickItem* scroller(QQuickItem* from) {
    for (QQuickItem* at = from->parentItem(); at; at = at->parentItem()) if (at->property("contentY").isValid()) return at;
    return nullptr;
}
bool inView(QQuickItem* what) {
    const QRectF box = what->mapRectToItem(scroller(what), QRectF(0, 0, what->width(), what->height()));
    return box.top() >= -0.5 && box.bottom() <= scroller(what)->height() + 0.5;
}
bool reveal(Harness& h, const QString& name) {
    auto* what = item(h, name);
    if (!what || !what->isVisible()) return false;
    QMetaObject::invokeMethod(h.object("settingsDialog"), "revealItem", Q_ARG(QVariant, QVariant::fromValue(what)));
    return QTest::qWaitFor([&] { return inView(what); }, kWait);
}
bool click(Harness& h, const QString& name) {
    if (!reveal(h, name)) return false;
    QTest::mouseClick(h.window, Qt::LeftButton, {}, sceneCenter(item(h, name)));
    return true;
}
// Settings > Browsing with `opening` behind the rows, as app/main.cpp gives it to the window.
bool openSettings(Harness& h, FileOpening& opening, FileAssociations* associations = nullptr) {
    QMetaObject::invokeMethod(h.object("settingsDialog"), "openSection", Q_ARG(QVariant, QString("browsing")), Q_ARG(QVariant, false));
    if (!QTest::qWaitFor([&] { return h.object("settingsDialog")->property("opened").toBool() && item(h, "fileOpeningSettings"); }, kWait)) return false;
    item(h, "fileOpeningSettings")->setProperty("opening", QVariant::fromValue<QObject*>(&opening));
    if (associations) { item(h, "fileOpeningSettings")->setProperty("associations", QVariant::fromValue<QObject*>(associations)); associations->refresh(); }
    return QTest::qWaitFor([&] { return shown(h, "openInNewWindow") && item(h, "openInNewWindow")->width() > 100; }, kWait);
}
// Texts of the section that can't be read to their end: cut with an ellipsis, larger than their place, or past the edge.
QStringList cutOff(Harness& h) {
    QStringList problems;
    auto* page = item(h, "fileOpeningSettings");
    const qreal room = scroller(page)->width();
    QList<QQuickItem*> pending{page};
    while (!pending.isEmpty()) {
        auto* at = pending.takeFirst();
        if (!at->isVisible()) continue;
        pending << at->childItems();
        const QString text = at->property("text").toString();
        if (!at->inherits("QQuickText") || text.isEmpty()) continue;
        if (at->property("truncated").toBool()) problems << "cut: " + text;
        if (at->property("contentWidth").toReal() > at->width() + 1) problems << "wider than its place: " + text;
        if (at->property("contentHeight").toReal() > at->height() + 1) problems << "higher than its place: " + text;
        const QRectF box = at->mapRectToItem(scroller(page), QRectF(0, 0, at->width(), at->height()));
        if (box.left() < -0.5 || box.right() > room + 0.5) problems << "past the edge: " + text;
    }
    return problems;
}
void shot(Harness& h, const QString& name) {
    if (qEnvironmentVariableIsEmpty("GLANCELOT_FILE_OPENING_SHOTS")) return;
    QTest::qWait(300); // sleep-ok: only for pictures, past the colour transitions
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    h.window->grabWindow().save(&buffer, "PNG");
    const QByteArray text = png.toBase64();
    std::printf("\nSHOT %s\n", qPrintable(name));
    for (qsizetype i = 0; i < text.size(); i += 3000) std::printf("PNG:%s\n", text.mid(i, 3000).constData());
    std::printf("SHOTEND\n");
    std::fflush(stdout);
}
}

class FileOpeningUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir* config{};
    InstanceRouter::Options options() const {
        InstanceRouter::Options options{.settingsDirectory = config->path(), .answerMs = 60000, .startMs = 60000};
        options.messageMs = 60000;
        return options;
    }
    // Another process: hands `files` over and says whether they were taken.
    struct Sender {
        std::atomic_int answer{-1};
        std::thread thread;
        Sender(const InstanceRouter::Options& options, const QStringList& files)
            : thread([this, options, files] { InstanceRouter router(options); answer = router.handOver(files, false) ? 1 : 0; }) {}
        ~Sender() { thread.join(); }
        bool answered(int wanted) { return QTest::qWaitFor([this] { return answer >= 0; }, kWait) && answer == wanted; }
    };
    static bool showing(Harness& h, const QString& path) {
        return QTest::qWaitFor([&] { return h.viewer.filePath() == path && h.viewer.imageReady(); }, kWait);
    }
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        OpenRequests::testBeforeAnswer = [] { if (driveHolds) drive.acquire(); };
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() {
        config = new QTemporaryDir(QDir::tempPath() + "/gfo-XXXXXX"); // short: a socket's path may have about 100 characters
        QVERIFY(config->isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8());
        qputenv("XDG_RUNTIME_DIR", config->path().toUtf8());
    }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); delete config; config = nullptr; }

    void aHandedPhotoOpensLikeADroppedOne() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        const Media here(3), there(4);
        QVERIFY(openFolder(h, here));
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode"), kWait);
        const auto tabs = h.viewer.tabs().size();
        InstanceRouter router(options());
        router.listen(false);
        OpenRequests requests(h.viewer);
        QVERIFY(!requests.follow(router, h.window)); // nothing to open yet
        h.window->showMinimized();
        QVERIFY(h.window->windowStates() & Qt::WindowMinimized);
        Sender sender(options(), {there.path(1), there.path(2)});
        QVERIFY(sender.answered(1));
        QVERIFY(showing(h, there.path(1))); // the first one
        QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 4, kWait); // the others are its neighbours
        QVERIFY(!flag(h, "gridMode"));
        QVERIFY(!(h.window->windowStates() & Qt::WindowMinimized));
        QCOMPARE(h.viewer.tabs().size(), tabs); // in the current tab
    }
    // C3: the photo is shown, and not behind the others. Also the one that is open already.
    void aHandedPhotoEndsAComparison_data() { QTest::addColumn<bool>("open"); QTest::newRow("another one") << false; QTest::newRow("the open one") << true; }
    void aHandedPhotoEndsAComparison() {
        QFETCH(bool, open);
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        const Media here(3, QSize(600, 400)), there(2, QSize(600, 400));
        QVERIFY(openFolder(h, here));
        InstanceRouter router(options());
        router.listen(false);
        OpenRequests requests(h.viewer);
        QVERIFY(!requests.follow(router, h.window));
        QMetaObject::invokeMethod(h.object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({here.path(1), here.path(2)})));
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "comparing") && !h.viewer.compare()->property("activePath").toString().isEmpty(), kWait);
        const QString asked = open ? h.viewer.filePath() : there.path(1);
        Sender sender(options(), {asked});
        QVERIFY(sender.answered(1));
        QVERIFY(showing(h, asked));
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "comparing") && !h.viewer.compare()->property("open").toBool() && h.canvas()->isVisible(), kWait);
    }
    // One that came before the comparison is the older wish, even if nobody knows yet that it is a folder. The window says so.
    void aFolderHandedBeforeAComparisonDoesNotEndIt() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        const Media here(3, QSize(600, 400)), there(2, QSize(600, 400));
        QVERIFY(openFolder(h, here));
        QVERIFY(showing(h, here.path(0)));
        QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.navigating(), kWait);
        InstanceRouter router(options());
        holdDrive();
        OpenRequests requests(h.viewer);
        QVERIFY(!requests.follow(router, h.window));
        requests.open({there.dir.path()});
        QMetaObject::invokeMethod(h.object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({here.path(0), here.path(1)})));
        const bool began = flag(h, "comparing");
        letDriveGo(1);
        QVERIFY(began);
        QVERIFY(says(h, QFileInfo(there.dir.path()).fileName()));
        QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.navigating(), kWait);
        QCOMPARE(h.viewer.filePath(), here.path(0));
        QVERIFY(flag(h, "comparing") && h.viewer.compare()->property("open").toBool());
    }
    void whatCameDuringTheStartOpens() {
        Harness h; QVERIFY(h.window); QVERIFY(activate(h));
        const Media there(2);
        InstanceRouter router(options());
        router.listen(false);
        auto sending = options();
        std::atomic_bool sent{false};
        sending.startMs = 59000; // the second wait: the message is on its way
        sending.waits = [&](int ms) { if (ms == 59000) sent = true; };
        Sender sender(sending, {there.path(1)});
        QTRY_VERIFY_WITH_TIMEOUT(sent, kWait);
        OpenRequests requests(h.viewer);
        requests.follow(router, h.window); // as in app/main.cpp
        QVERIFY(sender.answered(1));
        QVERIFY(showing(h, there.path(1)));
    }
    // The lead's decision: one of them is shown, and what the arrow keys don't reach is counted. Never twenty windows.
    void filesFromOtherFoldersAreCounted() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        const Media one(2), two(2), three(1);
        auto together = options();
        together.togetherMs = together.mostTogetherMs = -1; // whatever comes here is one selection
        InstanceRouter router(together);
        router.listen(false);
        OpenRequests requests(h.viewer);
        QVERIFY(!requests.follow(router, h.window));
        { Sender sender(options(), {one.path(0)}); QVERIFY(sender.answered(1)); }
        QVERIFY(showing(h, one.path(0)));
        { Sender sender(options(), {two.path(0)}); QVERIFY(sender.answered(1)); }
        QVERIFY2(says(h, "1 photo from another folder wasn't opened."), qPrintable(notices(h).join('\n')));
        { Sender sender(options(), {one.path(1), two.path(0), two.path(1), three.path(0)}); QVERIFY(sender.answered(1)); } // the first one is a neighbour
        QVERIFY2(says(h, "3 photos from other folders weren't opened."), qPrintable(notices(h).join('\n')));
        shot(h, "other-folders");
        { Sender sender(options(), {three.dir.path(), two.path(0)}); QVERIFY(sender.answered(1)); }
        QVERIFY2(says(h, "2 more items weren't opened."), qPrintable(notices(h).join('\n')));
        QCOMPARE(notices(h).size(), 3); // none took the place of another
        QCOMPARE(h.viewer.filePath(), one.path(0));
    }
    // An answer of the drive that comes after the person has gone on, and the end of the wait for it.
    void aLateAnswerUndoesNothing_data() {
        QTest::addColumn<bool>("answers");
        QTest::newRow("the answer") << true;
        QTest::newRow("the end of the wait") << false;
    }
    void aLateAnswerUndoesNothing() {
        QFETCH(bool, answers);
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        const Media here(3), there(2);
        QVERIFY(openFolder(h, here));
        QVERIFY(showing(h, here.path(0)));
        QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.navigating(), kWait);
        InstanceRouter router(options());
        holdDrive();
        OpenRequests requests(h.viewer);
        QVERIFY(!requests.follow(router, h.window));
        requests.open({there.dir.path()});
        h.viewer.open(here.path(1)); // the person goes on
        if (answers) drive.release();
        const QString name = QFileInfo(there.dir.path()).fileName();
        const bool told = says(h, name);
        letDriveGo(answers ? 0 : 1);
        QVERIFY(told);
        QCOMPARE(h.viewer.filePath(), here.path(1));
    }
    // A move of the person that was under way when the folder came from outside doesn't count against it, whenever it arrives. What they
    // open after that does.
    void anOlderMoveMayStillArrive_data() {
        QTest::addColumn<QString>("older");
        QTest::addColumn<bool>("goesOn");
        QTest::newRow("a folder") << "folder" << false;
        QTest::newRow("a tab") << "tab" << false;
        QTest::newRow("a folder, and then a photo") << "folder" << true;
    }
    void anOlderMoveMayStillArrive() {
        QFETCH(QString, older);
        QFETCH(bool, goesOn);
        const Media here(3), slow(2), there(2);
        struct Held { std::atomic_bool on{false}; std::atomic_int inside{0}, asked{0}; };
        const auto held = std::make_shared<Held>();
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        if (older == "tab") { // the slow folder is another tab's
            QVERIFY(openFolder(h, slow));
            QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.navigating(), kWait);
            h.viewer.newTab();
            QCOMPARE(h.viewer.tabs().size(), 2);
        }
        QVERIFY(openFolder(h, here));
        QVERIFY(showing(h, here.path(0)));
        QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.navigating(), kWait);
        glancelot::drive_look::testHook = [held, below = slow.dir.path(), gui = QThread::currentThread()](const QString& path) {
            if (QThread::currentThread() == gui || !QDir::fromNativeSeparators(path).startsWith(below)) return;
            ++held->inside; ++held->asked;
            while (held->on) QThread::msleep(2); // sleep-ok: a drive that doesn't answer, on its own thread
            --held->inside;
        };
        const auto calm = qScopeGuard([&] {
            held->on = false;
            (void)QTest::qWaitFor([&] { return held->inside == 0; }, kWait);
            glancelot::drive_look::testHook = nullptr;
        });
        InstanceRouter router(options());
        OpenRequests requests(h.viewer);
        QVERIFY(!requests.follow(router, h.window));
        held->on = true;
        if (older == "tab") h.viewer.activateTab(0); else h.viewer.navigateDirectory(slow.dir.path());
        QTRY_VERIFY_WITH_TIMEOUT(held->asked > 0, kWait);
        holdDrive();
        requests.open({there.dir.path()});
        if (goesOn) h.viewer.open(here.path(1));
        held->on = false;
        const QString meanwhile = goesOn ? here.path(1) : slow.path(0);
        const bool arrived = QTest::qWaitFor([&] { return h.viewer.filePath() == meanwhile && h.viewer.imageReady() && !h.viewer.navigating(); }, 900); // sleep-ok: less than OpenRequests::kPatienceMs; on a slow machine it arrives after that
        letDriveGo(1);
        if (goesOn) {
            QVERIFY(arrived || showing(h, meanwhile));
            QVERIFY(says(h, QFileInfo(there.dir.path()).fileName()));
            QCOMPARE(h.viewer.filePath(), meanwhile);
        } else {
            QVERIFY2(showing(h, there.path(0)), qPrintable(h.viewer.filePath()));
            QCOMPARE(notices(h), QStringList());
        }
    }
    // Nor does the last folder, when the start goes back to it only after the request.
    void theLastFolderIsNotThePersons() {
        const Media last(2), there(2);
        QVERIFY(glancelot::updateSettings([&](QJsonObject& root) { root["windows"] = QJsonObject{{"9", QJsonObject{{"folder", last.dir.path()}, {"image", last.path(1)}}}}; }).ok());
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        InstanceRouter router(options());
        OpenRequests requests(h.viewer);
        QVERIFY(!requests.follow(router, h.window));
        const auto* moves = qobject_cast<RecoveryUx*>(h.viewer.recovery()); QVERIFY(moves);
        holdDrive();
        requests.open({there.dir.path()});
        h.viewer.setWindowSlot(9); h.viewer.restoreWindow();
        const auto began = moves->newest().kind;
        letDriveGo(1);
        QVERIFY(began == RecoveryUx::Move::Kind::LastFolder);
        QVERIFY2(showing(h, there.path(0)), qPrintable(h.viewer.filePath()));
        QCOMPARE(notices(h), QStringList());
    }
    void aNewerRequestNamesTheOneThatLost() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        const Media there(2);
        InstanceRouter router(options());
        OpenRequests requests(h.viewer);
        QVERIFY(!requests.follow(router, h.window));
        holdDrive();
        const QString folder = there.dir.path(), root = QDir::rootPath();
        requests.open({folder});
        requests.open({folder}); // the same one again is no news
        const QStringList early = notices(h);
        requests.open({root});
        requests.open({there.path(1)});
        const QStringList late = notices(h);
        letDriveGo(4);
        QCOMPARE(early, QStringList());
        QCOMPARE(late.size(), 2);
        QVERIFY(late[0].contains("“" + QFileInfo(folder).fileName() + "”"));
        QVERIFY(late[1].contains("“" + QDir::toNativeSeparators(root) + "”")); // which has no name
        QVERIFY(showing(h, there.path(1)));
    }
    void aSlideshowStepIsNotThePersons() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        const Media here(3), there(2);
        QVERIFY(openFolder(h, here));
        QVERIFY(showing(h, here.path(0)));
        QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.navigating(), kWait);
        InstanceRouter router(options());
        OpenRequests requests(h.viewer);
        QVERIFY(!requests.follow(router, h.window));
        h.window->setProperty("slideshowSeconds", 60); // its steps come from here
        QVERIFY(QMetaObject::invokeMethod(h.window, "startSlideshow"));
        holdDrive();
        requests.open({there.dir.path()});
        QSignalSpy opened(&h.viewer, &ViewerController::photoOpened);
        const bool asked = QMetaObject::invokeMethod(h.window, "slideshowStep");
        const bool stepped = QTest::qWaitFor([&] { return !opened.isEmpty(); }, kWait);
        letDriveGo(1);
        QVERIFY(asked && stepped);
        QVERIFY(showing(h, there.path(0)));
        QCOMPARE(notices(h), QStringList());
    }
    void aFolderOpensAsAFolder() {
        Harness h; QVERIFY(h.window);
        const Media media(3);
        OpenRequests requests(h.viewer);
        requests.open({media.dir.path()});
        QVERIFY(showing(h, media.path(0)));
        QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        // Also one that is called like a photo.
        QVERIFY(QDir(media.dir.path()).mkdir("trip.png"));
        QVERIFY(QFile::copy(media.path(1), media.dir.filePath("trip.png/inside.png")));
        requests.open({media.dir.filePath("trip.png")});
        QVERIFY(showing(h, media.dir.filePath("trip.png/inside.png")));
    }
    void whatCannotBeOpenedSaysSo() {
        Harness h; QVERIFY(h.window);
        const Media media(1);
        OpenRequests requests(h.viewer);
        requests.open({media.dir.filePath("gone")});
        QTRY_COMPARE_WITH_TIMEOUT(h.viewer.filePath(), media.dir.filePath("gone"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.loading(), kWait);
        QVERIFY(!h.viewer.imageReady() && !h.viewer.status().isEmpty());
        requests.open({media.path(0)}); // and the next one opens
        QVERIFY(showing(h, media.path(0)));
    }
    void aQuestionOnScreenIsLeftAlone() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        const Media here(2), there(2);
        QVERIFY(openFolder(h, here));
        InstanceRouter router(options());
        router.listen(false);
        OpenRequests requests(h.viewer);
        requests.follow(router, h.window);
        FileOpening opening(h.viewer);
        QVERIFY(openSettings(h, opening));
        QVERIFY(flag(h, "modalOpen"));
        {
            Sender sender(options(), {there.path(0)});
            QVERIFY(sender.answered(0)); // it opens a window of its own
        }
        QCOMPARE(h.viewer.filePath(), here.path(0));
        QMetaObject::invokeMethod(h.object("settingsDialog"), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "modalOpen"), kWait);
        Sender sender(options(), {there.path(0)});
        QVERIFY(sender.answered(1));
        QVERIFY(showing(h, there.path(0)));
    }
    void aWindowThatIsGoingTakesNothing() {
        Harness h; QVERIFY(h.window); QVERIFY(activate(h));
        const Media there(1);
        InstanceRouter router(options());
        router.listen(false);
        OpenRequests requests(h.viewer);
        QVERIFY(!requests.follow(router, h.window));
        h.window->hide(); // closed, and the app hasn't ended yet
        Sender sender(options(), {there.path(0)});
        QVERIFY(sender.answered(0)); // it opens a window of its own
        QVERIFY(h.viewer.filePath().isEmpty());
    }

    void theSwitchIsKept() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        FileOpening opening(h.viewer);
        QVERIFY(openSettings(h, opening));
        QVERIFY(!checked(h)); // off until somebody asks for it
        QVERIFY(!FileOpening::newWindowWanted());
        QVERIFY(click(h, "openInNewWindow"));
        QTRY_VERIFY_WITH_TIMEOUT(checked(h) && FileOpening::newWindowWanted(), kWait); // what the next process reads
        QVERIFY(!shown(h, "openInNewWindowNotSaved"));
        QVERIFY(h.viewer.resetSection("browsing"));
        QTRY_VERIFY_WITH_TIMEOUT(!checked(h), kWait);
        QVERIFY(!FileOpening::newWindowWanted());
        // Another window changes it while this one runs.
        QVERIFY(glancelot::updateSettings([](QJsonObject& settings) { settings["openInNewWindow"] = true; }).ok());
        QMetaObject::invokeMethod(h.object("settingsDialog"), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!h.object("settingsDialog")->property("visible").toBool(), kWait);
        QVERIFY(openSettings(h, opening));
        QTRY_VERIFY_WITH_TIMEOUT(checked(h), kWait);
    }
    void aChangeThatCannotBeSavedGoesBack() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        FileOpening opening(h.viewer);
        QVERIFY(openSettings(h, opening));
        // The settings of a newer version are never written to.
        QFile file(config->filePath("settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("{\"schema\":99}") > 0);
        file.close();
        QVERIFY(click(h, "openInNewWindow"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "openInNewWindowNotSaved"), kWait);
        QVERIFY(!checked(h));
        shot(h, "not-saved");
        QVERIFY(QFile::remove(file.fileName()));
        QVERIFY(click(h, "openInNewWindow"));
        QTRY_VERIFY_WITH_TIMEOUT(checked(h) && !shown(h, "openInNewWindowNotSaved"), kWait);
        QVERIFY(FileOpening::newWindowWanted());
    }
    void theEntryFollowsItsSwitch() {
        namespace entry = glancelot::shell_associations;
        const AssociationScratch scratch;
        if (!scratch.valid()) QSKIP(qPrintable("UNVERIFIED: " + scratch.problem()));
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        FileOpening opening(h.viewer);
        const QString program = QDir::toNativeSeparators(config->filePath("glancelot"));
        FileAssociations associations(scratch.place(), program);
        QVERIFY(openSettings(h, opening, &associations));
        const auto on = [&] { return item(h, "offerInFileManager")->property("checked").toBool(); };
        const auto known = [&] { return item(h, "offerInFileManager")->isEnabled(); };
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "offerInFileManager") && known(), kWait);
        QVERIFY(!on() && scratch.contents().size() <= 1); // looking changes nothing
        QVERIFY(!shown(h, "chooseDefaultApps") && !shown(h, "updateFileManagerEntry"));
        QVERIFY(click(h, "offerInFileManager"));
        QTRY_COMPARE_WITH_TIMEOUT(associations.state(), QString("on"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(on() && known(), kWait);
        QCOMPARE(entry::state(scratch.place(), program), entry::State::On);
        QVERIFY(!shown(h, "fileManagerEntryFailed"));
        QCOMPARE(shown(h, "chooseDefaultApps"), QSysInfo::productType() == "windows");
        shot(h, "entry-on");
        // The page of Windows is only opened, and only by a click.
        QList<QUrl> pages;
        FileAssociations::opener() = [&](const QUrl& page) { pages << page; return true; };
        const auto restores = qScopeGuard([] { FileAssociations::opener() = nullptr; });
        if (shown(h, "chooseDefaultApps")) {
            QVERIFY(click(h, "chooseDefaultApps"));
            QTRY_COMPARE_WITH_TIMEOUT(pages.size(), 1, kWait);
            QVERIFY(pages.first().toString().startsWith("ms-settings:defaultapps"));
        }
        QVERIFY(click(h, "offerInFileManager"));
        QTRY_COMPARE_WITH_TIMEOUT(associations.state(), QString("off"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!on(), kWait);
        QVERIFY(scratch.contents().size() <= 1); // on Windows the key that the test has made itself
    }
    void anEntryOfAnotherPlaceIsBroughtUpToDate() {
        namespace entry = glancelot::shell_associations;
        const AssociationScratch scratch;
        if (!scratch.valid()) QSKIP(qPrintable("UNVERIFIED: " + scratch.problem()));
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        FileOpening opening(h.viewer);
        const QString program = QDir::toNativeSeparators(config->filePath("glancelot"));
        QVERIFY(entry::add(scratch.place(), QDir::toNativeSeparators(config->filePath("moved/glancelot"))));
        FileAssociations associations(scratch.place(), program);
        QVERIFY(openSettings(h, opening, &associations));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "updateFileManagerEntry") && shown(h, "fileManagerEntryNote"), kWait);
        QCOMPARE(associations.state(), QString("outdated"));
        shot(h, "entry-outdated");
        QVERIFY(click(h, "updateFileManagerEntry"));
        QTRY_COMPARE_WITH_TIMEOUT(associations.state(), QString("on"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!shown(h, "updateFileManagerEntry") && !shown(h, "fileManagerEntryNote"), kWait);
        QCOMPARE(entry::state(scratch.place(), program), entry::State::On);
    }
#ifndef Q_OS_WIN
    void somebodysOwnEntryIsLeftAlone() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        FileOpening opening(h.viewer);
        const AssociationScratch scratch;
        QVERIFY(scratch.valid() && QDir(scratch.place().base).mkdir("applications"));
        QFile theirs(scratch.place().base + "/applications/io.github.dvortsis.glancelot.desktop");
        QVERIFY(theirs.open(QIODevice::WriteOnly) && theirs.write("[Desktop Entry]\nName=Mine\n") > 0);
        theirs.close();
        FileAssociations associations(scratch.place(), config->filePath("glancelot"));
        QVERIFY(openSettings(h, opening, &associations));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "fileManagerEntryNote"), kWait);
        QVERIFY(!item(h, "offerInFileManager")->isEnabled() && !item(h, "offerInFileManager")->property("checked").toBool());
        QVERIFY(!shown(h, "updateFileManagerEntry")); // there is nothing to try
    }
#endif
    void aFailedEntrySaysSo() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        FileOpening opening(h.viewer);
        const AssociationScratch scratch;
        if (!scratch.valid()) QSKIP(qPrintable("UNVERIFIED: " + scratch.problem()));
        auto place = scratch.place();
#ifdef Q_OS_WIN
        place.base += '\\' + QString(300, 'x'); // a name that Windows doesn't allow
#else
        QFile file(config->filePath("data")); // a file where the folder should be
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        place.base = file.fileName();
#endif
        FileAssociations associations(place, QDir::toNativeSeparators(config->filePath("glancelot")));
        QVERIFY(openSettings(h, opening, &associations));
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "offerInFileManager")->isEnabled(), kWait);
        QVERIFY(click(h, "offerInFileManager"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "fileManagerEntryFailed"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!item(h, "offerInFileManager")->property("checked").toBool(), kWait);
    }
    void theSearchFindsIt() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        FileOpening opening(h.viewer);
        QVERIFY(openSettings(h, opening));
        item(h, "settingsSearch")->setProperty("text", "new window");
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "openInNewWindow"), kWait);
        QVariant found;
        QVERIFY(QMetaObject::invokeMethod(h.object("settingsDialog"), "sectionMatches", Q_RETURN_ARG(QVariant, found), Q_ARG(QVariant, QString("browsing"))));
        QVERIFY(found.toBool());
        item(h, "settingsSearch")->setProperty("text", "filmstrip");
        QTRY_VERIFY_WITH_TIMEOUT(!shown(h, "openInNewWindow"), kWait);
    }
    void itFitsEveryWindow_data() {
        QTest::addColumn<int>("width");
        QTest::addColumn<QString>("mode");
        QTest::addColumn<qreal>("scale");
        QTest::addColumn<bool>("mirrored");
        QTest::newRow("wide-dark") << 1280 << "dark" << 1.0 << false;
        QTest::newRow("narrow-light") << 560 << "light" << 1.0 << false;
        QTest::newRow("narrow-largest-dark") << 560 << "dark" << 1.5 << false;
        QTest::newRow("narrow-largest-right-to-left") << 560 << "light" << 1.5 << true;
    }
    void itFitsEveryWindow() {
        QFETCH(int, width);
        QFETCH(QString, mode);
        QFETCH(qreal, scale);
        QFETCH(bool, mirrored);
        namespace entry = glancelot::shell_associations;
        const AssociationScratch scratch;
        if (!scratch.valid()) QSKIP(qPrintable("UNVERIFIED: " + scratch.problem()));
        Harness h; QVERIFY(h.window);
        h.theme.setMode(mode);
        h.viewer.setTextScale(scale);
        h.window->resize(width, 800); QVERIFY(activate(h));
        FileOpening opening(h.viewer);
        // With the note and the button of an entry that is out of date, and then with the button of one that isn't.
        const QString program = QDir::toNativeSeparators(config->filePath("glancelot"));
        QVERIFY(entry::add(scratch.place(), QDir::toNativeSeparators(config->filePath("moved/glancelot"))));
        FileAssociations associations(scratch.place(), program);
        QVERIFY(openSettings(h, opening, &associations));
        if (mirrored) for (const char* name : {"LayoutMirroring.enabled", "LayoutMirroring.childrenInherit"})
            QVERIFY(QQmlProperty::write(item(h, "fileOpeningSettings"), name, true, qmlContext(item(h, "fileOpeningSettings"))));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "updateFileManagerEntry") && shown(h, "fileManagerEntryNote"), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(cutOff(h).isEmpty(), qPrintable(cutOff(h).join('\n')), kWait);
        QVERIFY(click(h, "updateFileManagerEntry"));
        QTRY_COMPARE_WITH_TIMEOUT(associations.state(), QString("on"), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(cutOff(h).isEmpty(), qPrintable(cutOff(h).join('\n')), kWait);
#ifndef Q_OS_WIN
        // And with the note about a file that somebody else has made.
        QTRY_VERIFY_WITH_TIMEOUT(!associations.busy(), kWait);
        QFile theirs(scratch.place().base + "/applications/io.github.dvortsis.glancelot.desktop");
        QVERIFY(theirs.open(QIODevice::WriteOnly | QIODevice::Truncate) && theirs.write("[Desktop Entry]\nName=Mine\n") > 0);
        theirs.close();
        associations.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(associations.state() == "foreign" && shown(h, "fileManagerEntryNote"), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(cutOff(h).isEmpty(), qPrintable(cutOff(h).join('\n')), kWait);
        shot(h, "foreign-" + QString::fromLatin1(QTest::currentDataTag()));
#endif
        QVERIFY(reveal(h, "openInNewWindow"));
        auto* row = item(h, "openInNewWindow");
        QTRY_VERIFY_WITH_TIMEOUT(row->mapToItem(scroller(row), QPointF(row->width(), 0)).x() <= scroller(row)->width() + 0.5, kWait);
        QVERIFY(row->height() >= row->property("contentItem").value<QQuickItem*>()->implicitHeight());
        shot(h, "opening-" + QString::fromLatin1(QTest::currentDataTag()));
    }
};

QTEST_MAIN(FileOpeningUiTests)
#include "file_opening_ui_tests.moc"
