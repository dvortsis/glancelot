// What the packets of batch 27 (held keys and the clipboard, marks that are kept, sidecars, clear words) do together and with those of
// batch 26 (photos that are only online, a graphics card that stopped), in one window of the shipped Main.qml with the real journal. The
// sync program's part is played by the worker of cloud_files_test_support.hpp or, for a sidecar, by the hook of link_policy.hpp.
#include "culling_ui_support.hpp"
#include "cloud_files_test_support.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/mutation_service.hpp"
#include "graphics_watch.hpp"
#include "kept_marks.hpp"
#include "../src/core/link_policy.hpp"
#include "../src/core/read_target.hpp"
#include "../src/core/same_file.hpp"
#include "online_fetch.hpp"

using glancelot::detail::OnlineFetch;
using glancelot::render::GraphicsCard;
using glancelot::render::GraphicsWatch;

// What the window for an interruption asks its service for, without one.
class FoundReport final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state MEMBER state NOTIFY keptChanged)
    Q_PROPERTY(QVariantList kept MEMBER rows NOTIFY keptChanged)
    Q_PROPERTY(QVariantList unclear MEMBER rows NOTIFY keptChanged)
    Q_PROPERTY(int filesNotListed MEMBER none NOTIFY keptChanged)
    Q_PROPERTY(int versionsNotListed MEMBER none NOTIFY keptChanged)
    Q_PROPERTY(bool empty MEMBER no NOTIFY keptChanged)
    Q_PROPERTY(bool busy MEMBER no NOTIFY busyChanged)
    QString state{"ready"};
    QVariantList rows;
    int none{};
    bool no{};
public:
    int seen{};
    Q_INVOKABLE void check() {}
    Q_INVOKABLE void refresh() {}
    Q_INVOKABLE void announcementShown() { ++seen; }
signals:
    void keptChanged();
    void busyChanged();
    void announced(const QVariantMap& report);
    void finished(quint64 id, const QVariantMap& result);
    void shown(quint64 id, bool opened);
    void journalFull();
};

class Batch27JoinTests final : public QObject, private CullingWindow {
    Q_OBJECT
    cloud_test::Place files{6};                     // p1.png to p6.png; its hooks are for the one window
    std::unique_ptr<cloud_test::HookScope> hooked;
    QTemporaryDir root;                             // each test has a folder of its own in it
    int number{};
    static constexpr int kNever = 3600 * 1000;
    static constexpr QChar kTurns{0x202E};          // what follows it reads from right to left; a text shows kMark for it
    static constexpr QChar kMark{QChar::ReplacementCharacter};

    bool shows(const QString& path) const {
        return QTest::qWaitFor([&] { return h->viewer.isCurrentImage(path) && h->viewer.imageReady() && !h->viewer.loading() && !h->viewer.navigating() && !h->viewer.directoryPending(); }, kWait);
    }
    QString now() const { return h->viewer.filePath() + ": " + h->viewer.status() + " | downloads: " + files.fetches().join(' ') + " | notice: " + canvasNotice(); }
#define VERIFY_SHOWS(path) QVERIFY2(shows(path), qPrintable(now()))
    QString folder(const QString& name) {
        const QString path = root.filePath(QString("case%1/%2").arg(++number).arg(name));
        if (!QDir().mkpath(path)) qFatal("could not make a folder for a test");
        return path;
    }
    static QStringList entries(const QString& folder) { return QDir(folder).entryList(QDir::Files | QDir::Hidden, QDir::Name); }
    static bool photo(const QString& path) { QImage image(QSize(96, 64), QImage::Format_RGB32); image.fill(Qt::darkCyan); return image.save(path); }
    static QString text(QQuickItem* item) { return item && item->isVisible() ? item->property("text").toString() : QString(); }
    // ---- a key that is held, as the system reports it ----
    void down(int key, bool repeat) const {
        static ulong time = 500000;
        if (QWindowSystemInterface::handleShortcutEvent(h->window, ++time, key, Qt::NoModifier, 0, 0, 0, {}, repeat)) return;
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, 0, 0, 0, {}, repeat); QCoreApplication::sendEvent(h->window, &press);
    }
    QObject* compare() const { return h->viewer.compare(); }
    QVariantMap pane(int index) const { return compare()->property("candidates").toList().value(index).toMap(); }
    // ---- marks that a run before this one couldn't write ----
    QStringList keptFiles(const QString& folder) const { return QDir(folder).entryList({"marks-to-save-*.json"}, QDir::Files); }
    void leave(const QString& folder, const QString& path, int stars) const {
        std::error_code error;
        const auto target = glancelot::detail::readTarget(directory_scan::nativePath(path), error); QVERIFY(target);
        kept_marks::Mark mark{path, {}, QDateTime::currentMSecsSinceEpoch(), glancelot::detail::seenOf(*target), {}};
        mark.edit.stars = stars;
        const auto said = askFile(path); QVERIFY(said.size() == 1 && said.front().known);
        const xmp::Marks& marked = said.front().marks;
        mark.before = {std::max(marked.stars, marked.starsBeforeReject), marked.flag, marked.labelText};
        QVERIFY(kept_marks::Store(folder).save(nullptr, {mark}));
    }
    void begin(const QString& folder) const { // as the start of the app does
        h->object("keptMarks")->setProperty("asked", false);
        QSignalSpy read(culling, &CullingController::keptChanged);
        culling->keepIn(folder);
        QVERIFY(read.wait(kWait));
    }
    // ---- the graphics card ----
    GraphicsWatch* watch() const { return GraphicsWatch::of(h->window); }
    bool comeBack() const { emit h->window->sceneGraphInitialized(); return QTest::qWaitFor([&] { return !watch()->lost(); }, kWait); }
    bool goBlind() const {
        GraphicsCard::testNow = std::max(GraphicsCard::testNow.load(), qint64(0)) + GraphicsCard::kMinute + 1;
        GraphicsCard::testLost = true; GraphicsCard::testFirstWait = GraphicsCard::testHolds = kNever;
        emit h->window->sceneGraphInvalidated();
        return QTest::qWaitFor([&] { return watch()->lost(); }, kWait) && watch()->blind();
    }
    static QString closingSays() { const auto* message = GraphicsCard::message(); return message && message->isVisible() ? message->words().text.section('\n', -1) : QString(); }
    bool leftOver{}; // a failed test may leave a dialog or a transfer behind: the next one gets a new window
    void makeWindow() {
        openWindow(); if (QTest::currentTestFailed()) return;
        for (const char* key : {"Right", "PgDown", "2", "3"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
    }
private slots:
    void initTestCase() {
        QVERIFY(files.media.isValid() && files.control.isValid() && root.isValid());
        hooked = std::make_unique<cloud_test::HookScope>(files.hooks);
        makeWindow();
    }
    void cleanup() { leftOver = QTest::currentTestFailed(); }
    void init() {
        if (std::exchange(leftOver, false)) { closeWindow(); GraphicsCard::testForget(); makeWindow(); if (QTest::currentTestFailed()) return; }
        OnlineFetch::restMs = 0;
        QMetaObject::invokeMethod(compare(), "end");
        if (!h->window->isVisible()) { h->window->show(); QVERIFY(QTest::qWaitForWindowExposed(h->window)); } // a test closed it
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen") && !h->viewer.copyMoveService()->active(), kWait);
        h->viewer.open(files.path(1)); VERIFY_SHOWS(files.path(1));
        h->viewer.trigger("view-preview"); h->window->requestActivate();
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "gridMode") && QGuiApplication::focusWindow() == h->window, kWait);
        focusCanvas(*h); QTRY_VERIFY_WITH_TIMEOUT(h->canvas()->hasActiveFocus() && !flag(*h, "gridScope"), kWait);
        clearNotices(); files.starts.clear();
    }
    void cleanupTestCase() { closeWindow(); hooked.reset(); GraphicsCard::testForget(); }

    // KEY-REPEAT-PAN and CLOUD-FILES. The key stays down: the photos that are only online go by, and none of them is downloaded.
    void aHeldKeyPassesPhotosThatAreOnlyOnline_data() { QTest::addColumn<bool>("compared"); QTest::newRow("one photo") << false; QTest::newRow("compared photos") << true; }
    void aHeldKeyPassesPhotosThatAreOnlyOnline() {
        QFETCH(bool, compared);
        if (compared) {
            h->viewer.open(files.path(2)); VERIFY_SHOWS(files.path(2));
            QMetaObject::invokeMethod(h->object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({files.path(1), files.path(2)})));
            QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "comparing") && pane(0)["state"].toString() == "ready" && pane(1)["state"].toString() == "ready", kWait);
            compare()->setProperty("activePane", 1);
            auto* second = part("comparePane-1"); QVERIFY(second); QTRY_VERIFY_WITH_TIMEOUT(second->hasActiveFocus(), kWait);
        }
        OnlineFetch::restMs = kNever; // the key never rests that long on one
        for (const int away : {3, 4}) { files.away(away); QVERIFY(photo(files.path(away))); } // a new version, which nothing has in memory
        files.starts.clear();
        const int key = compared ? Qt::Key_PageDown : Qt::Key_Right;
        const auto place = [&] { return compared ? pane(1)["path"].toString() : h->viewer.filePath(); };
        const auto arrived = [&] { return fs_watch::key(place()) == fs_watch::key(files.path(5)); }; // a pane names the next photo as the folder's list does, on Windows with "\\"
        const auto letGo = qScopeGuard([&] { keyUp(key, 0); });
        down(key, false);
        QTRY_VERIFY2_WITH_TIMEOUT((down(key, true), arrived()), qPrintable(place() + " | " + now()), kWait);
        keyUp(key, 0);
        if (compared) QTRY_COMPARE_WITH_TIMEOUT(pane(1)["state"].toString(), QString("ready"), kWait);
        else VERIFY_SHOWS(files.path(5));
        QVERIFY2(arrived(), qPrintable(place())); QCOMPARE(files.fetches(), QStringList());
    }

    // CLIPBOARD-FIX, SIDECARS and CLEAN-TEXT. An old cut asks first, and so does a name that is there: that is one question, in one window.
    void anOldCutAndANameThatIsThereAreOneQuestion_data() {
        QTest::addColumn<QStringList>("moved"); QTest::addColumn<QString>("there"); QTest::addColumn<QString>("choose"); QTest::addColumn<QStringList>("after");
        const QString a = QString("a%1b").arg(kTurns);
        QTest::newRow("the same name") << QStringList{a + ".png"} << a + ".png" << "" << QStringList{a + " (2).png", a + ".png"};
        QTest::newRow("the same photo") << QStringList{a + ".png", a + ".xmp"} << a + ".jpg" << "transferShare" << QStringList{a + ".jpg", a + ".png", a + ".xmp"};
    }
    void anOldCutAndANameThatIsThereAreOneQuestion() {
        QFETCH(QStringList, moved); QFETCH(QString, there); QFETCH(QString, choose); QFETCH(QStringList, after);
        const QString from = folder(QString("fr%1om").arg(kTurns)), to = folder("to");
        for (const QString& name : moved) QVERIFY(writeAll(from + '/' + name, name.toUtf8()));
        QVERIFY(writeAll(to + '/' + there, "there") && photo(to + "/z.png"));
        QObject *flow = h->object("transferFlow"), *dialog = h->object("transferConfirmation");
        QSignalSpy opened(dialog, SIGNAL(opened()));
        QVERIFY(QMetaObject::invokeMethod(flow, "markCut", Q_ARG(QVariant, QStringList{from + '/' + moved.first()})));
        h->viewer.open(to + "/z.png"); VERIFY_SHOWS(to + "/z.png"); // the next folder: the cut is an old one now
        QVERIFY(QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, to)));
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("opened").toBool() && flow->property("phase").toString() == "confirm", kWait);
        const QString origin = text(part("transferOrigin")), question = text(part("transferCollisionText"));
        QVERIFY2(origin.contains(QString("fr%1om").arg(kMark)) && !origin.contains(kTurns), qPrintable(origin));
        QCOMPARE(question, QStringLiteral("“%1” is already in this folder.").arg(QString(there).replace(kTurns, kMark)));
        QCOMPARE(entries(from).size(), moved.size());
        if (!choose.isEmpty()) { QVERIFY(!part("transferConfirm")->isEnabled()); click(qPrintable(choose)); }
        QTRY_VERIFY_WITH_TIMEOUT(part("transferConfirm")->isEnabled(), kWait);
        QMetaObject::invokeMethod(part("transferConfirm"), "clicked");
        QTRY_VERIFY_WITH_TIMEOUT(entries(from).isEmpty() && !h->viewer.copyMoveService()->active() && !dialog->property("visible").toBool(), kWait);
        after << "z.png";
        QTRY_COMPARE_WITH_TIMEOUT(entries(to), after, kWait);
        QCOMPARE(opened.size(), 1);
    }

    // SIDECARS, CLOUD-FILES and CLEAN-TEXT. The ratings belong to two photos, so a rename of one needs a copy of them. Where they are
    // only online, that would be a download that nobody asked for.
    void aRenameDownloadsNoRatings_data() { QTest::addColumn<bool>("known"); QTest::newRow("the question says it") << true; QTest::newRow("it is found right before") << false; }
    void aRenameDownloadsNoRatings() {
        QFETCH(bool, known);
        const QString place = folder("names"), name = QString("r%1g").arg(kTurns);
        for (const char* kind : {".png", ".jpg", ".xmp"}) QVERIFY(writeAll(place + '/' + name + kind, kind));
        const QStringList before = entries(place);
        const auto away = [] { glancelot::detail::contentHookForTesting = [](const std::filesystem::path& file) { return file.extension() == ".xmp" ? std::optional(glancelot::detail::Content::Online) : std::nullopt; }; };
        const auto here = qScopeGuard([] { glancelot::detail::contentHookForTesting = nullptr; });
        MutationService names;
        QSignalSpy ready(&names, &MutationService::renamePlanReady), done(&names, &MutationService::renameFinished);
        if (known) away();
        names.planRename(place + '/' + name + ".png", "other.png", "sidecars");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, kWait);
        const QVariantMap plan = ready.at(0).at(1).toMap();
        QString said = plan["sidecarProblem"].toString();
        QCOMPARE(said.isEmpty(), !known);
        if (!known) {
            away();
            QVERIFY(names.confirmRename(plan["id"].toULongLong())); QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, kWait);
            said = done.at(0).at(1).toList().value(0).toMap()["error"].toString();
        }
        QVERIFY2(said.contains("is only online") && said.contains(QString("r%1g.xmp").arg(kMark)) && !said.contains(kTurns), qPrintable(said));
        QCOMPARE(entries(place), before);
    }

    // MARKS-AT-FORCED-EXIT and SIDECARS. The photo and its .xmp file get a new name while the offer is there. The mark finds both.
    void aKeptMarkFollowsARename() {
        const QString place = folder("marks"), settings = folder("settings"), old = place + "/a.png", named = place + "/b.png";
        QVERIFY(photo(old));
        h->viewer.open(old); VERIFY_SHOWS(old); QTRY_COMPARE_WITH_TIMEOUT(shownPath(), old, kWait);
        press(Qt::Key_2); QTRY_COMPARE_WITH_TIMEOUT(inFile(old), 2, kWait); QTRY_VERIFY_WITH_TIMEOUT(isWritten(old) && culling->unsaved() == 0, kWait);
        const qsizetype count = entries(place).size();
        leave(settings, old, 4); if (QTest::currentTestFailed()) return;
        begin(settings); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(canvasNotice().contains("a.png"), kWait);
        auto* names = h->viewer.mutationService();
        QSignalSpy ready(names, &MutationService::renamePlanReady), done(names, &MutationService::renameFinished);
        names->planRename(old, "b.png", "sidecars"); QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, kWait);
        QVERIFY(names->confirmRename(ready.at(0).at(1).toMap()["id"].toULongLong())); QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, kWait);
        QVERIFY(QFile::exists(named) && !QFile::exists(old)); QCOMPARE(inFile(named), 2); // the .xmp file came along
        QTRY_VERIFY_WITH_TIMEOUT(culling->property("keptText").toString().contains("b.png"), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(canvasNotice().contains("b.png") && !canvasNotice().contains("a.png"), qPrintable(canvasNotice()), kWait); // and the question says so
        click("deleteNoticeOffer");
        QTRY_COMPARE_WITH_TIMEOUT(inFile(named), 4, kWait); QTRY_VERIFY_WITH_TIMEOUT(keptFiles(settings).isEmpty(), kWait);
        QCOMPARE(entries(place).size(), count); // and none was written for the old name
    }

    // All that a start has to say is in one place, in one order: what happened to files comes before what can wait, whoever is first.
    void theNoticesOfAStartHaveOneOrder() {
        const QString settings = folder("settings");
        leave(settings, files.path(1), 4); if (QTest::currentTestFailed()) return;
        FoundReport report; h->viewer.setRestartReport(&report);
        const auto gone = qScopeGuard([&] { h->viewer.setRestartReport(nullptr); });
        begin(settings); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(canvasNotice().contains("p1.png"), kWait);
        QMetaObject::invokeMethod(h->object("deleteFlow"), "keepWaitingNotice", Q_ARG(QVariant, QString("This can wait, too.")), Q_ARG(QVariant, QString("info")));
        const QVariantMap parted{{"photo", QString("n%1w.png").arg(kTurns)}, {"ratings", QStringList{"old.xmp"}}, {"folder", "/photos"}, {"photoFolder", "/photos"}, {"path", "/photos/old.xmp"}};
        const QVariantMap rename{{"kind", "rename"}, {"folder", "/photos"}, {"done", 1}, {"failed", 0}, {"notStarted", 0}, {"unknown", 0}, {"unreachable", 0}, {"unknownPaths", QStringList()},
                                 {"withFolders", false}, {"apart", QVariantList{parted}}, {"apartNotListed", 0}};
        emit report.announced({{"operations", QVariantList{rename}}, {"operationsNotListed", 0}, {"restored", QVariantList()}, {"restoredNotListed", 0}, {"kept", 1}, {"unclear", 0}, {"versions", 0}});
        QTRY_VERIFY2_WITH_TIMEOUT(canvasNotice().contains("old.xmp"), qPrintable(canvasNotice()), kWait);
        QStringList said;
        for (int i = 0; i < 10 && !canvasNotice().isEmpty(); ++i) { said << canvasNotice(); QMetaObject::invokeMethod(h->object("deleteFlow"), "closeNotice"); }
        QVERIFY2(said.size() == 5, qPrintable(said.join(" | ")));
        QVERIFY2(said[0].contains(QString("n%1w.png").arg(kMark)) && !said[0].contains(kTurns), qPrintable(said[0]));
        QCOMPARE(said[1], QString("An interruption left something that needs a look."));
        QVERIFY2(said[2].contains("p1.png"), qPrintable(said[2]));
        QCOMPARE(said[3], QString("Glancelot keeps this mark and asks again at the next start.")); // the answer to closing it
        QCOMPARE(said[4], QString("This can wait, too."));
        QCOMPARE(report.seen, 1); QCOMPARE(keptFiles(settings).size(), 1);
        culling->discardKept(); QTRY_VERIFY_WITH_TIMEOUT(keptFiles(settings).isEmpty(), kWait); // the offer is over for the next test
    }

    // MARKS-AT-FORCED-EXIT and D3. Nobody sees the window that says that marks are still being written. They are kept all the same.
    void marksAreKeptWhenNobodySeesTheWindowClose() {
        const QString settings = folder("settings");
        begin(settings); if (QTest::currentTestFailed()) return;
        QSemaphore gate{0};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        holdWrites(gate);
        press(Qt::Key_3); QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 3, kWait); QVERIFY(culling->saving());
        const auto over = qScopeGuard([&] { GraphicsCard::testLost = false; GraphicsCard::testHolds = 20; (void)comeBack(); });
        QVERIFY(goBlind());
        h->window->close(); QVERIFY(h->window->isVisible());
        QTRY_COMPARE_WITH_TIMEOUT(keptFiles(settings).size(), 1, kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(closingSays().endsWith("If you close it now, it offers to save them at the next start."), qPrintable(closingSays()), kWait);
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible() && keptFiles(settings).isEmpty(), kWait);
        QCOMPARE(inFile(files.path(1)), 3);
    }
};

int main(int argc, char** argv) {
    CLOUD_WORKER(argc, argv);
    QGuiApplication app(argc, argv);
    Batch27JoinTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "batch27_join_tests.moc"
