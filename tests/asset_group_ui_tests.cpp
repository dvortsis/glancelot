// ASSET-GROUP (F022) through the shipped ui/Main.qml: companions shown in every delete, copy, move and rename confirmation,
// and the explicit choice between the named files and the whole asset. Generated files only; the trash is a fake.
// GLANCELOT_B1_EVIDENCE=<folder> also saves captures of each confirmation at 560 and 1180 px.
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/mutation_service.hpp"
#include "ui_test_support.hpp"
#include <QAccessible>
#include <QFutureWatcher>
#include <QQmlComponent>
#include <QSemaphore>
#include <QSignalSpy>
#include <QThread>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace fs = std::filesystem;
using namespace glancelot;
namespace {
constexpr int kWait = 10000;
fs::path nativeOf(const QString& path) { return assets::detail::nativePath(path); }
struct AskedNames { // written by the worker, read by the test
    mutable std::mutex mutex;
    QStringList list;
    void add(const QString& name) { std::lock_guard lock(mutex); list << name; }
    QStringList names() const { std::lock_guard lock(mutex); return list; }
};
struct FakeTrash final : TrashBackend {
    fs::path bin;
    std::shared_ptr<AskedNames> asked = std::make_shared<AskedNames>();
    explicit FakeTrash(fs::path folder) : bin(std::move(folder)) {}
    DeleteResult moveToTrash(const MutationTarget& target) override {
        asked->add(assets::detail::displayPath(target.path.filename()));
        std::error_code error;
        fs::rename(target.path, bin / target.path.filename(), error);
        return {target.path, error ? DeleteOutcome::Failed : DeleteOutcome::Trashed, error ? error.message() : std::string{}};
    }
};
// Holds a lookup open so a state between two plans can be looked at.
struct GatedLookup final : assets::detail::LookupBackend {
    std::mutex mutex;
    std::condition_variable wake;
    bool open{false};
    std::atomic_int entered{0};
    bool readable{false}; // once released: an empty folder, or one that can't be read
    void release() { { std::lock_guard lock(mutex); open = true; } wake.notify_all(); }
    bool readDirectory(const fs::path&, const std::function<bool(const assets::ListingInput&)>&) override {
        ++entered;
        std::unique_lock lock(mutex);
        wake.wait(lock, [this] { return open; });
        return readable;
    }
    std::optional<MutationTarget> snapshot(const fs::path&) override { return std::nullopt; }
    bool caseSensitive(const fs::path&, const fs::path&) override { return false; }
    std::chrono::steady_clock::time_point now() override { return std::chrono::steady_clock::now(); }
};
// A volume so slow that the budget has gone before the first read can start.
struct SpentBudgetLookup final : assets::detail::LookupBackend {
    std::chrono::steady_clock::time_point clock{};
    bool readDirectory(const fs::path&, const std::function<bool(const assets::ListingInput&)>&) override { return false; }
    std::optional<MutationTarget> snapshot(const fs::path&) override { return std::nullopt; }
    bool caseSensitive(const fs::path&, const fs::path&) override { return false; }
    std::chrono::steady_clock::time_point now() override { return clock += std::chrono::milliseconds(assets::kExpandBudgetMs); }
};
struct Scene {
    QTemporaryDir media, bin, target;
    QString touch(const QString& name, const QByteArray& bytes = "generated") {
        QFile file(media.filePath(name));
        if (file.open(QIODevice::WriteOnly)) file.write(bytes);
        return media.filePath(name);
    }
    QString touchTarget(const QString& name) {
        QFile file(target.filePath(name));
        if (file.open(QIODevice::WriteOnly)) file.write("already there");
        return target.filePath(name);
    }
};
QStringList rowsOf(QQuickItem* list) {
    QStringList rows;
    QList<QQuickItem*> pending{list};
    while (!pending.isEmpty()) {
        QQuickItem* item = pending.takeFirst();
        if (item->objectName() == "assetCompanionState") rows << item->property("text").toString();
        pending << item->childItems();
    }
    return rows;
}
QString textIn(QQuickItem* root) {
    QStringList texts;
    QList<QQuickItem*> pending{root};
    while (!pending.isEmpty()) {
        QQuickItem* item = pending.takeFirst();
        const QVariant text = item->property("text");
        if (text.isValid() && item->isVisible()) texts << text.toString();
        pending << item->childItems();
    }
    return texts.join(" | ");
}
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

class AssetGroupUiTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
    // Each flow holds its own copy of the shared component: the one on screen, or else any.
    QQuickItem* item(Harness& h, const QString& name) {
        QQuickItem* any = nullptr;
        for (QQuickItem* candidate : namedAll(h.window, name)) {
            if (candidate->isVisible()) return candidate;
            any = candidate;
        }
        return any;
    }
    bool dialogOpen(Harness& h, const char* name) { QObject* d = h.window->findChild<QObject*>(name); return d && d->property("visible").toBool(); }
    QString flowPhase(Harness& h, const char* flow) { return h.object(flow)->property("phase").toString(); }
    bool requestDelete(Harness& h, const QStringList& paths, const QString& folder) {
        return QMetaObject::invokeMethod(h.object("deleteFlow"), "request", Q_ARG(QVariant, paths), Q_ARG(QVariant, QString("grid")), Q_ARG(QVariant, folder));
    }
    // A new summary relays the dialog on the next polish. grabWindow runs it, so the click lands where the control is now.
    void click(Harness& h, QQuickItem* target) {
        (void)h.window->grabWindow();
        QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, sceneCenter(target));
    }
    // The results dialog with every row on screen. Its list makes them over several frames, growing as it does, so the first
    // row's text says nothing about the next one.
    void waitForResults(Harness& h) {
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "transferResults"), kWait);
        const auto rows = [&] {
            const auto all = namedAll(h.window, "transferResultState");
            return int(std::count_if(all.begin(), all.end(), [](QQuickItem* row) { return row->isVisible(); }));
        };
        QTRY_COMPARE_WITH_TIMEOUT(rows(), int(h.object("transferFlow")->property("results").toList().size()), kWait);
    }
    void waitForPhase(Harness& h, const char* flow) { QTRY_COMPARE_WITH_TIMEOUT(flowPhase(h, flow), QString("confirm"), kWait); }
    void capture(Harness& h, const QString& name) {
        const QString folder = qEnvironmentVariable("GLANCELOT_B1_EVIDENCE");
        if (folder.isEmpty()) return;
        const QSize sizes[] = {{560, 640}, {1180, 780}};
        for (const QSize& size : sizes) {
            h.window->resize(size);
            QTRY_COMPARE_WITH_TIMEOUT(h.window->size(), size, kWait);
            QCoreApplication::processEvents();
            QVERIFY(h.window->grabWindow().save(QDir(folder).filePath(QString("%1-%2.png").arg(name).arg(size.width()))));
        }
    }
    // Paste with the slow-plan progress out of the way, so "no dialog" can't depend on how busy the machine is.
    void startPaste(Harness& h, const QStringList& paths, const QString& destination, const char* mark = "markCopy") {
        QObject* flow = h.object("transferFlow");
        flow->setProperty("progressDelay", 3600000);
        QVERIFY(QMetaObject::invokeMethod(flow, mark, Q_ARG(QVariant, paths)));
        QVERIFY(QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, destination)));
    }
    // The Tab key until `name` holds the focus. Each option group is one stop.
    void tabTo(Harness& h, const QString& name) {
        for (int i = 0; i < 16 && !item(h, name)->hasActiveFocus(); ++i) QTest::keyClick(h.window, Qt::Key_Tab);
        QVERIFY2(item(h, name)->hasActiveFocus(), qPrintable(name));
    }
    void paste(Harness& h, const QStringList& paths, const QString& destination, const char* mark = "markCopy") {
        QObject* flow = h.object("transferFlow");
        QVERIFY(QMetaObject::invokeMethod(flow, mark, Q_ARG(QVariant, paths)));
        QVERIFY(QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, destination)));
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "transferConfirmation"), kWait);
        waitForPhase(h, "transferFlow");
    }
private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = std::make_unique<QTemporaryDir>(); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() {
        qunsetenv("GLANCELOT_CONFIG_DIR");
        config.reset();
        assets::detail::setLookupBackendForTests(nullptr);
        QGuiApplication::setLayoutDirection(Qt::LeftToRight);
    }

    void deleteShowsCompanionsAndIsFileOnlyByDefault() {
        Scene scene;
        const QString cr2 = scene.touch("IMG.CR2");
        scene.touch("IMG.jpg");
        scene.touch("IMG.xmp");
        auto backend = std::make_unique<FakeTrash>(nativeOf(scene.bin.path()));
        auto asked = backend->asked;
        Harness h(std::move(backend));
        QVERIFY(h.window);
        QVERIFY(requestDelete(h, {cr2}, scene.media.path()));
        waitForPhase(h, "deleteFlow");
        QQuickItem* companions = item(h, "assetCompanions");
        QVERIFY(companions && companions->isVisible());
        QVERIFY(item(h, "assetScopeFile")->property("checked").toBool());
        QVERIFY(!item(h, "assetScopeAsset")->property("checked").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(rowsOf(item(h, "assetCompanionList")), (QStringList{"Not included", "Not included"}), kWait);
        const QString shown = textIn(companions);
        QVERIFY2(shown.contains("IMG.jpg") && shown.contains("IMG.xmp"), qPrintable(shown));
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "deleteCancel")->hasActiveFocus(), kWait); // the choice never takes default focus
        capture(h, "delete-file-only");
        click(h, item(h, "deleteConfirm"));
        QTRY_COMPARE_WITH_TIMEOUT(asked->names(), QStringList{"IMG.CR2"}, kWait);
        QVERIFY(QFile::exists(scene.media.filePath("IMG.jpg")) && QFile::exists(scene.media.filePath("IMG.xmp")));
    }
    void choosingAssetTrashesWhatItShowsAndIsNotRemembered() {
        Scene scene;
        const QString cr2 = scene.touch("IMG.CR2");
        const QString jpg = scene.touch("IMG.jpg");
        const QString xmp = scene.touch("IMG.xmp");
        const QString tif = scene.touch("IMG.tif");
        auto backend = std::make_unique<FakeTrash>(nativeOf(scene.bin.path()));
        auto asked = backend->asked;
        Harness h(std::move(backend));
        QVERIFY(h.window);
        QVERIFY(requestDelete(h, {cr2}, scene.media.path()));
        waitForPhase(h, "deleteFlow");
        QObject* flow = h.object("deleteFlow");
        // There and back and there again, so both choices have been clicked before the next operation resets them.
        for (const char* choice : {"assetScopeAsset", "assetScopeFile", "assetScopeAsset"}) {
            click(h, item(h, choice));
            const QString expected = QString(choice) == "assetScopeAsset" ? "asset" : "sidecars";
            QTRY_VERIFY_WITH_TIMEOUT(flow->property("summary").toMap()["scope"].toString() == expected, kWait);
        }
        QVERIFY(!flow->property("replanning").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(rowsOf(item(h, "assetCompanionList")).count("Included"), 1, kWait);
        QVERIFY(textIn(item(h, "assetCompanions")).contains("edited copy"));
        QVERIFY2(textIn(item(h, "assetCompanions")).contains(QStringLiteral("It stays, because “IMG.tif” may need it.")), qPrintable(textIn(item(h, "assetCompanions"))));
        QCOMPARE(item(h, "deleteScope")->property("text").toString(), QString("2 files"));
        capture(h, "delete-asset");
        click(h, item(h, "deleteConfirm"));
        QTRY_COMPARE_WITH_TIMEOUT(asked->names().size(), 2, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!QFile::exists(cr2) && !QFile::exists(jpg) && QFile::exists(xmp) && QFile::exists(tif), kWait); // the fake notes a file before it moves it
        // The next delete starts as the first one did. Only an .xmp file belongs to this photo, so the second choice is the one that takes it.
        const QString other = scene.touch("next.jpg");
        scene.touch("next.xmp");
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileOperations.busy(), kWait);
        QVERIFY(requestDelete(h, {other}, scene.media.path()));
        QTRY_COMPARE_WITH_TIMEOUT(flow->property("summary").toMap()["scope"].toString(), QString("sidecars"), kWait);
        QVERIFY(!item(h, "assetScopeFile")->property("checked").toBool());
        QVERIFY(item(h, "assetScopeAsset")->property("checked").toBool());
    }
    // Another file came while the question was open. That isn't a failure, so the notice says it, and no list opens.
    void aSidecarThatStaysIsSaidInTheNotice() {
        Announcements accessible;
        Scene scene;
        const QString jpg = scene.touch("IMG.jpg"), xmp = scene.touch("IMG.xmp");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QVERIFY(requestDelete(h, {jpg}, scene.media.path()));
        waitForPhase(h, "deleteFlow");
        QObject* flow = h.object("deleteFlow");
        QCOMPARE(flow->property("summary").toMap()["targets"].toList().size(), 2);
        scene.touch("IMG.txt");
        click(h, item(h, "deleteConfirm"));
        QTRY_VERIFY2_WITH_TIMEOUT(flow->property("shownNotice").toString().contains(QStringLiteral("“IMG.xmp” stays, because another file may need it.")), qPrintable(flow->property("shownNotice").toString()), kWait);
        QVERIFY(flow->property("shownNotice").toString().startsWith("Moved 1 item to the "));
        QCOMPARE(flow->property("shownKind").toString(), QString("warning"));
        QVERIFY2(announced.contains(flow->property("shownNotice").toString()), qPrintable(announced.join(" | ")));
        QVERIFY(!dialogOpen(h, "deleteResults"));
        QVERIFY(!QFile::exists(jpg) && QFile::exists(xmp));
    }
    // With many photos the names of what stays are out of sight in the list, so the question says how many there are.
    void theQuestionCountsTheSidecarsThatStay() {
        Scene scene;
        QStringList photos;
        for (int i = 0; i < 8; ++i) {
            photos << scene.touch(QString("p%1.jpg").arg(i));
            scene.touch(QString("p%1.xmp").arg(i));
        }
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QObject* flow = h.object("deleteFlow");
        for (const int staying : {0, 1, 3}) {
            for (int i = 0; i < staying; ++i) scene.touch(QString("p%1.txt").arg(i));
            QVERIFY(requestDelete(h, photos, scene.media.path()));
            waitForPhase(h, "deleteFlow");
            click(h, item(h, "assetScopeFile"));
            QTRY_VERIFY_WITH_TIMEOUT(flow->property("summary").toMap()["scope"].toString() == "file" && !flow->property("replanning").toBool(), kWait);
            QCOMPARE(item(h, "deleteStaying")->property("text").toString(), QString()); // only these files, and the list says what stays
            click(h, item(h, "assetScopeAsset"));
            QTRY_VERIFY_WITH_TIMEOUT(flow->property("summary").toMap()["scope"].toString() == "sidecars" && !flow->property("replanning").toBool(), kWait);
            QCOMPARE(item(h, "deleteStaying")->property("text").toString(), staying == 0 ? QString() : staying == 1 ? QString("1 .xmp file stays, because another file may need it.")
                                                                                                                  : QString("3 .xmp files stay, because other files may need them."));
            QCOMPARE(item(h, "deleteStaying")->isVisible(), staying > 0);
            QCOMPARE(h.object("deleteConfirmation")->property("message").toString().contains("because "), staying > 0);
            QVERIFY(QMetaObject::invokeMethod(h.object("deleteConfirmation"), "close"));
            QTRY_VERIFY_WITH_TIMEOUT(!h.object("deleteConfirmation")->property("visible").toBool(), kWait);
        }
    }
    void confirmWaitsForTheNewPlan() {
        Scene scene;
        const QString cr2 = scene.touch("IMG.CR2");
        scene.touch("IMG.xmp");
        auto backend = std::make_unique<FakeTrash>(nativeOf(scene.bin.path()));
        auto asked = backend->asked;
        Harness h(std::move(backend));
        QVERIFY(h.window);
        QVERIFY(requestDelete(h, {cr2}, scene.media.path()));
        waitForPhase(h, "deleteFlow");
        GatedLookup gate;
        assets::detail::setLookupBackendForTests(&gate);
        click(h, item(h, "assetScopeFile"));
        QTRY_VERIFY_WITH_TIMEOUT(gate.entered.load() == 1, kWait);
        QObject* flow = h.object("deleteFlow");
        QVERIFY(flow->property("replanning").toBool());
        QVERIFY(!item(h, "deleteConfirm")->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(flow, "confirmPlan")); // even a direct call is refused
        QVERIFY(asked->names().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "deleteConfirmation"), kWait);
        gate.release();
        QTRY_VERIFY_WITH_TIMEOUT(!flow->property("replanning").toBool(), kWait);
        assets::detail::setLookupBackendForTests(nullptr);
        QVERIFY(item(h, "deleteConfirm")->isEnabled());
    }
    void noCompanionsLeaveTheConfirmationAsItWas() {
        Scene scene;
        const QString jpg = scene.touch("IMG.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QVERIFY(requestDelete(h, {jpg}, scene.media.path()));
        waitForPhase(h, "deleteFlow");
        QVERIFY(!item(h, "assetCompanions")->isVisible());
        QVERIFY(item(h, "deleteNote")->property("text").toString().contains("share their names"));
    }
    void aCollisionIsExplainedInTheConfirmation() {
        Scene scene;
        const QString cr2 = scene.touch("IMG.CR2");
        const QString nef = scene.touch("IMG.NEF");
        scene.touch("IMG.xmp");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QVERIFY(requestDelete(h, {cr2}, scene.media.path()));
        waitForPhase(h, "deleteFlow");
        click(h, item(h, "assetScopeAsset"));
        QTRY_VERIFY_WITH_TIMEOUT(h.object("deleteFlow")->property("summary").toMap()["scope"].toString() == "asset", kWait);
        QTRY_VERIFY_WITH_TIMEOUT(textIn(item(h, "assetCompanions")).contains("shares its name"), kWait);
        QVERIFY(textIn(item(h, "assetCompanions")).contains("more than one photo"));
        capture(h, "delete-collision");
        QCOMPARE(h.object("deleteFlow")->property("summary").toMap()["targets"].toList().size(), 1);
        QVERIFY(QFile::exists(nef));
    }
    void companionsThatCouldNotBeCheckedAreSaid() {
        Scene scene;
        const QString jpg = scene.touch("IMG.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        SpentBudgetLookup slow;
        assets::detail::setLookupBackendForTests(&slow);
        QVERIFY(requestDelete(h, {jpg}, scene.media.path()));
        waitForPhase(h, "deleteFlow");
        QQuickItem* notice = item(h, "assetCompanionsIncomplete");
        QVERIFY(notice && notice->isVisible());
        QVERIFY(textIn(notice).contains("Companions couldn't all be checked."));
        QVERIFY(!item(h, "assetScopeFile")->isVisible());
    }

    void pasteAsksFirstAndRunsNothingUntilConfirmed() {
        Scene scene;
        const QString cr2 = scene.touch("IMG.CR2");
        scene.touch("IMG.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        auto* service = h.viewer.copyMoveService();
        QSignalSpy batch(service, &CopyMoveService::batchFinished);
        paste(h, {cr2}, scene.target.path());
        QVERIFY(QDir(scene.target.path()).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "transferConfirm")->hasActiveFocus(), kWait);
        QVERIFY(textIn(item(h, "assetCompanions")).contains("IMG.jpg"));
        QVERIFY(item(h, "assetScopeFile")->property("checked").toBool());
        capture(h, "copy-file-only");
        click(h, item(h, "transferCancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOpen(h, "transferConfirmation"), kWait);
        QVERIFY(QDir(scene.target.path()).isEmpty());
        QVERIFY(batch.isEmpty());
        QVERIFY(service->hasClipboardTargets()); // Cancel keeps what was copied
    }
    void pasteOfAWholeAsset() {
        Scene scene;
        const QString cr2 = scene.touch("IMG.CR2");
        const QString jpg = scene.touch("IMG.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        auto* service = h.viewer.copyMoveService();
        QSignalSpy batch(service, &CopyMoveService::batchFinished);
        paste(h, {cr2}, scene.target.path(), "markCut");
        click(h, item(h, "assetScopeAsset"));
        QTRY_VERIFY_WITH_TIMEOUT(h.object("transferFlow")->property("summary").toMap()["scope"].toString() == "asset", kWait);
        QTRY_COMPARE_WITH_TIMEOUT(rowsOf(item(h, "assetCompanionList")).count("Included"), 1, kWait);
        QCOMPARE(item(h, "transferConfirm")->property("text").toString(), QString("Move here"));
        capture(h, "move-asset");
        click(h, item(h, "transferConfirm"));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QVERIFY(!QFile::exists(cr2) && !QFile::exists(jpg));
        QVERIFY(QFile::exists(QDir(scene.target.path()).filePath("IMG.CR2")) && QFile::exists(QDir(scene.target.path()).filePath("IMG.jpg")));
        QVERIFY(!service->hasClipboardTargets()); // a finished cut is spent
    }
    // The .xmp file is another program's too, so both files have their marks afterwards, and the question says so.
    void aMoveLeavesTheSidecarWhereItIsNeeded() {
        Scene scene;
        const QString cr2 = scene.touch("IMG.CR2"), xmp = scene.touch("IMG.xmp"), other = scene.touch("IMG.psd");
        scene.touch("IMG.jpg"); // or nothing would be asked
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QSignalSpy batch(h.viewer.copyMoveService(), &CopyMoveService::batchFinished);
        paste(h, {cr2}, scene.target.path(), "markCut");
        click(h, item(h, "assetScopeAsset"));
        QTRY_VERIFY_WITH_TIMEOUT(h.object("transferFlow")->property("summary").toMap()["scope"].toString() == "asset", kWait);
        QTRY_VERIFY_WITH_TIMEOUT(textIn(h.window->contentItem()).contains("A copy of it goes along. It also stays, because “IMG.psd” may need it."), kWait);
        QCOMPARE(rowsOf(item(h, "assetCompanionList")).count("Included"), 2);
        click(h, item(h, "transferConfirm"));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QVERIFY(!QFile::exists(cr2) && QFile::exists(xmp) && QFile::exists(other));
        QVERIFY(QFile::exists(QDir(scene.target.path()).filePath("IMG.CR2")) && QFile::exists(QDir(scene.target.path()).filePath("IMG.xmp")));
        QVERIFY(!dialogOpen(h, "transferResults")); // all of it was said before
    }
    void aCollisionTakesOneDecisionAndShowsTheNewNames() {
        Scene scene;
        const QString cr2 = scene.touch("IMG.CR2");
        scene.touch("IMG.xmp");
        scene.touchTarget("IMG.xmp");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        auto* service = h.viewer.copyMoveService();
        QSignalSpy batch(service, &CopyMoveService::batchFinished);
        paste(h, {cr2}, scene.target.path());
        QVERIFY(item(h, "assetScopeAsset")->property("checked").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "transferCollisions")->isVisible(), kWait);
        QVERIFY(item(h, "transferKeepBoth")->property("checked").toBool()); // never overwrites by default
        QVERIFY(!item(h, "transferOverwrite"));
        QTRY_VERIFY_WITH_TIMEOUT(textIn(item(h, "assetCompanions")).contains("IMG (2).xmp"), kWait);
        QVERIFY(item(h, "transferRenamedTo")->property("text").toString().contains("IMG (2).CR2"));
        capture(h, "copy-collision");
        click(h, item(h, "transferSkip"));
        QTRY_VERIFY_WITH_TIMEOUT(!item(h, "transferRenamedTo") || !item(h, "transferRenamedTo")->isVisible(), kWait);
        click(h, item(h, "transferConfirm"));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(QDir(scene.target.path()).entryList(QDir::Files), QStringList{"IMG.xmp"}); // the whole asset stayed behind, under any name
        QVERIFY(QFile::exists(cr2));
    }
    void aMemberChangedAfterConfirmationIsReported() {
        Scene scene;
        const QString cr2 = scene.touch("IMG.CR2");
        scene.touch("IMG.jpg"); // something to show, so the confirmation waits
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        auto* service = h.viewer.copyMoveService();
        QSignalSpy batch(service, &CopyMoveService::batchFinished);
        paste(h, {cr2}, scene.target.path());
        QVERIFY(QFile::remove(cr2));
        click(h, item(h, "transferConfirm"));
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "transferResults"), kWait);
        QCOMPARE(batch[0][2].toInt(), 1);
        QVERIFY(textIn(h.window->contentItem()).contains("It no longer exists."));
        click(h, item(h, "transferResultsClose"));
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOpen(h, "transferResults"), kWait);
    }
    // F-008: the batch the flow started is summarised when anything in it wasn't clean, and the summary stays until closed.
    // The service's own signals drive it, so every outcome can be had on any machine (the service side is in asset_group).
    void aPartialOutcomeIsSummarisedUntilClosed_data() {
        QTest::addColumn<bool>("withFailure");
        QTest::newRow("a failure and a warning") << true;
        QTest::newRow("a warning alone") << false;
    }
    void aPartialOutcomeIsSummarisedUntilClosed() {
        QFETCH(bool, withFailure);
        Scene scene;
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        auto* service = h.viewer.copyMoveService();
        QObject* flow = h.object("transferFlow");
        flow->setProperty("awaitingBatch", true); // as confirmPlan leaves it for a move
        flow->setProperty("resultIsMove", true);
        const auto pasted = [&](const QStringList& names) {
            QVariantMap items;
            for (const QString& name : names) items[scene.media.filePath(name)] = true;
            flow->setProperty("batchItems", items);
            flow->setProperty("batchTotal", int(names.size()));
        };
        pasted(withFailure ? QStringList{"clean.jpg", "kept.jpg", "gone.jpg"} : QStringList{"clean.jpg", "kept.jpg"});
        const QString to = scene.target.path();
        const auto finish = [&](const QString& name, bool success, const QString& error) {
            QVERIFY(QMetaObject::invokeMethod(service, "itemFinished", Q_ARG(QString, scene.media.filePath(name)),
                                              Q_ARG(QString, QDir(to).filePath(name)), Q_ARG(bool, success), Q_ARG(QString, error)));
        };
        finish("clean.jpg", true, QString());
        finish("kept.jpg", true, "SourceKept: copied successfully, but could not delete original source.");
        if (withFailure) finish("gone.jpg", false, "Missing: it no longer exists.");
        QVariant unsaved;
        QVERIFY(QMetaObject::invokeMethod(flow, "failureText", Q_RETURN_ARG(QVariant, unsaved), Q_ARG(QVariant, QString("Could not save the copy to disk. Source preserved.")), Q_ARG(QVariant, QString())));
        QCOMPARE(unsaved.toString(), QString("The copy couldn't be saved to the disk, so it was removed. The original is unchanged."));
        QVERIFY(QMetaObject::invokeMethod(service, "batchFinished", Q_ARG(quint64, 1), Q_ARG(int, 2), Q_ARG(int, withFailure ? 1 : 0)));
        waitForResults(h);
        const QString shown = textIn(h.window->contentItem());
        if (withFailure) {
            QVERIFY2(shown.contains("1 item wasn't moved"), qPrintable(shown));
            QVERIFY(shown.contains("2 of 3 items were moved."));
            QVERIFY(shown.contains("Not moved") && shown.contains("It no longer exists."));
            QVERIFY(!shown.contains("still where they were")); // not true of an item that is gone
        } else {
            QVERIFY2(shown.contains("Moved, with 1 thing to check"), qPrintable(shown));
            QVERIFY(shown.contains("2 of 2 items were moved."));
            QVERIFY(!shown.contains("still where they were"));
        }
        QVERIFY(shown.contains("Done, check it") && shown.contains("now in both folders"));
        capture(h, withFailure ? "move-results-partial" : "move-results-warning");
        QVERIFY(!shown.contains("clean.jpg")); // a clean item isn't listed
        QVERIFY(h.window->property("modalOpen").toBool());
        // Another batch ending doesn't take it away: only the user does.
        QVERIFY(QMetaObject::invokeMethod(service, "batchFinished", Q_ARG(quint64, 2), Q_ARG(int, 1), Q_ARG(int, 0)));
        QCoreApplication::processEvents();
        QVERIFY(dialogOpen(h, "transferResults"));
        click(h, item(h, "transferResultsClose"));
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOpen(h, "transferResults"), kWait);
    }
    // N-3 and N-4: Cancel partway through a pasted folder. The summary counts what was pasted, not the files inside it, calls
    // the folder incomplete, and doesn't claim that a copy failed to match its original.
    void aCancelledFolderIsSummarisedAsPasted() {
        Scene scene;
        QVERIFY(QDir(scene.media.path()).mkpath("Album/Sub"));
        for (int i = 0; i < 3; ++i) scene.touch(QString("Album/Sub/p%1.bin").arg(i), QByteArray(1024, 'x'));
        const QString first = scene.touch("a.txt"), album = scene.media.filePath("Album");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        auto* service = h.viewer.copyMoveService();
        struct Hook { ~Hook() { copy_safety::setFaultHookForTesting({}); } } clear;
        copy_safety::setFaultHookForTesting([service](copy_safety::FaultPoint point, const QString& path, qint64) {
            if (point == copy_safety::FaultPoint::AfterChunk && path.endsWith("p1.bin"))
                QMetaObject::invokeMethod(service, [service] { service->cancel(); }, Qt::BlockingQueuedConnection);
            return false;
        });
        startPaste(h, {first, album}, scene.target.path());
        waitForResults(h);
        const QString shown = textIn(h.window->contentItem());
        QVERIFY(shown.contains("Not everything in this folder was copied."));
        QVERIFY2(shown.contains("1 item wasn't fully copied"), qPrintable(shown));
        QVERIFY2(shown.contains("1 of 2 items were copied."), qPrintable(shown));
        QVERIFY(shown.contains("Stopped before it finished. The original is unchanged."));
        QVERIFY(!shown.contains("didn't match"));
        QVERIFY(shown.contains("still where they were"));
        QCOMPARE(h.object("transferFlow")->property("failures").toList().size(), 2); // p1.bin and Album; Sub isn't repeated
        capture(h, "copy-results-cancelled");
    }
    // Round 4, B-2: a folder that couldn't be read isn't counted as copied or moved, and nothing about it reads as a success.
    void anUnreadableFolderIsNotCounted_data() {
        QTest::addColumn<bool>("move");
        QTest::newRow("copy") << false;
        QTest::newRow("move") << true;
    }
    void anUnreadableFolderIsNotCounted() {
        QFETCH(bool, move);
        Scene scene;
        QVERIFY(QDir(scene.media.path()).mkpath("Album"));
        scene.touch("Album/p.jpg");
        const QString album = scene.media.filePath("Album");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        struct Hook { ~Hook() { copy_safety::setFaultHookForTesting({}); } } clear;
        copy_safety::setFaultHookForTesting([](copy_safety::FaultPoint point, const QString& path, qint64) {
            return point == copy_safety::FaultPoint::BeforeRename || (point == copy_safety::FaultPoint::ListFolder && path.endsWith("Album"));
        });
        startPaste(h, {album}, scene.target.path(), move ? "markCut" : "markCopy");
        waitForResults(h);
        const QString shown = textIn(h.window->contentItem());
        QVERIFY(shown.contains("It couldn't be read."));
        QVERIFY2(shown.contains(move ? "1 item wasn't moved" : "1 item wasn't copied"), qPrintable(shown));
        QVERIFY2(shown.contains(move ? "0 of 1 items were moved." : "0 of 1 items were copied."), qPrintable(shown));
        QVERIFY(shown.contains("still where they were"));
        QVERIFY(!shown.contains("Done, check it"));
    }
    // Round 4, N-2: a link to a folder inside a moved folder stays, and so does the folder around it. Both are listed.
    void aLinkLeftBehindByAMoveIsSaid() {
        Scene scene;
        QVERIFY(QDir(scene.media.path()).mkpath("Album") && QDir(scene.media.path()).mkpath("Elsewhere"));
        scene.touch("Album/p.jpg");
        const QString album = scene.media.filePath("Album"), link = album + "/link";
        QVERIFY(cstest::makeFolderAlias(scene.media.filePath("Elsewhere"), link));
        const auto removeLink = qScopeGuard([&] { cstest::removeFolderAlias(link); });
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        struct Hook { ~Hook() { copy_safety::setFaultHookForTesting({}); } } clear;
        copy_safety::setFaultHookForTesting([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::BeforeRename; });
        startPaste(h, {album}, scene.target.path(), "markCut");
        waitForResults(h);
        const QString shown = textIn(h.window->contentItem());
        QVERIFY(shown.contains("It's a link to a folder, so it was left where it was."));
        QVERIFY2(shown.contains("Moved, with 2 things to check"), qPrintable(shown));
        QVERIFY(shown.contains("1 of 1 items were moved."));
        QVERIFY(shown.contains("Not moved") && shown.contains("Done, check it"));
        QVERIFY(shown.contains("The original folder couldn't be removed."));
        capture(h, "move-results-link");
    }
    // A copied folder counts as copied without the links in it. Each of them is listed, under a title that speaks of a copy.
    void aLinkLeftOutOfACopyIsSaid_data() {
        QTest::addColumn<QStringList>("links");
        QTest::addColumn<QString>("title");
        QTest::newRow("one") << QStringList{"link"} << "Copied, with 1 thing to check";
        QTest::newRow("two") << QStringList{"link", "other"} << "Copied, with 2 things to check";
    }
    void aLinkLeftOutOfACopyIsSaid() {
        QFETCH(QStringList, links);
        QFETCH(QString, title);
        Scene scene;
        QVERIFY(QDir(scene.media.path()).mkpath("Album") && QDir(scene.media.path()).mkpath("Elsewhere"));
        scene.touch("Album/p.jpg");
        const QString album = scene.media.filePath("Album");
        const auto removeLinks = qScopeGuard([&] { for (const QString& link : links) cstest::removeFolderAlias(album + '/' + link); });
        for (const QString& link : links) QVERIFY(cstest::makeFolderAlias(scene.media.filePath("Elsewhere"), album + '/' + link));
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        startPaste(h, {album}, scene.target.path(), "markCopy");
        waitForResults(h);
        QCOMPARE(h.object("transferResults")->property("title").toString(), title);
        const QString shown = textIn(h.window->contentItem());
        QVERIFY2(shown.contains(title), qPrintable(shown));
        QVERIFY(shown.contains("1 of 1 items were copied."));
        QVERIFY(shown.contains("It's a link to a folder, so it wasn't copied.") && shown.contains("Not copied"));
        QVERIFY(!shown.contains("Moved, with") && !shown.contains("were moved"));
        QVERIFY(QFileInfo::exists(scene.target.filePath("Album/p.jpg")) && QFileInfo::exists(album + "/p.jpg"));
        capture(h, "copy-results-link");
    }
    // Round 5: the original couldn't be reached after copying. Said once per file and folder, with where the copy is.
    void anUncheckedOriginalIsSaidWithItsCopysFolder() {
        Scene scene;
        QVERIFY(QDir(scene.media.path()).mkpath("Album/Sub"));
        scene.touch("Album/Sub/p.jpg");
        const QString album = scene.media.filePath("Album");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        struct Hook { ~Hook() { copy_safety::setFaultHookForTesting({}); } } clear;
        std::atomic<bool> gone{false};
        copy_safety::setFaultHookForTesting([&gone, album](copy_safety::FaultPoint point, const QString& path, qint64) {
            if (point == copy_safety::FaultPoint::RemoveSource) gone = true;
            return point == copy_safety::FaultPoint::BeforeRename || (gone && point == copy_safety::FaultPoint::ReadState && path.startsWith(album));
        });
        startPaste(h, {album}, scene.target.path(), "markCut");
        waitForResults(h);
        const QString shown = textIn(h.window->contentItem());
        QVERIFY2(shown.contains("Moved, with 2 things to check"), qPrintable(shown)); // p.jpg and Album; Sub isn't repeated
        QVERIFY(shown.contains("1 of 1 items were moved."));
        const QString says = "The original couldn't be checked after copying. The copy is “%1”. Check the original before you delete anything.";
        QVERIFY2(shown.contains(says.arg(QDir::toNativeSeparators(scene.target.filePath("Album/Sub/p.jpg")))), qPrintable(shown));
        QVERIFY2(shown.contains(says.arg(QDir::toNativeSeparators(scene.target.filePath("Album")))), qPrintable(shown));
        QVERIFY(!shown.contains("Not moved"));
        QVERIFY(QFile::exists(album + "/Sub/p.jpg") && QFile::exists(scene.target.filePath("Album/Sub/p.jpg")));
        capture(h, "move-results-unchecked");
    }
    // The review of round 5, B-2, from the service to the dialog.
    void anOriginalThatIsGoneIsNotSaidToBeWhereItWas() {
        Scene scene;
        const QString source = scene.touch("a.jpg", QByteArray(100000, 'x'));
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        struct Hook { ~Hook() { copy_safety::setFaultHookForTesting({}); } } clear;
        std::atomic<bool> failed{false};
        copy_safety::setFaultHookForTesting([&failed, source](copy_safety::FaultPoint point, const QString& path, qint64 bytes) {
            using copy_safety::FaultPoint;
            if (point == FaultPoint::Read && bytes > 0) { failed = true; return true; }
            if (failed && point == FaultPoint::ReadState && path == source) QFile::remove(source);
            return point == FaultPoint::BeforeRename || point == FaultPoint::RemovePartial;
        });
        startPaste(h, {source}, scene.target.path(), "markCut");
        waitForResults(h);
        const QString shown = textIn(h.window->contentItem());
        const QString says = "It wasn't fully copied, and the original wasn't found. The unfinished copy couldn't be removed. Check “%1” for it.";
        // What is left has a temporary name, never the photo's, and the message gives that name.
        const QStringList left = QDir(scene.target.path()).entryList({".~gl*.tmp"}, QDir::Files | QDir::Hidden | QDir::System);
        QCOMPARE(left.size(), 1);
        QVERIFY2(shown.contains(says.arg(QDir::toNativeSeparators(scene.target.filePath(left.at(0))))), qPrintable(shown));
        QVERIFY2(!shown.contains("still where they were"), qPrintable(shown));
        QVERIFY(shown.contains("1 item wasn't moved"));
        QVERIFY(!QFile::exists(source) && !QFile::exists(scene.target.filePath("a.jpg")));
    }
    // SAFETY-02: a name with tags in it shows as it is, everywhere these dialogs show one.
    void namesWithTagsShowAsTyped() {
        Scene scene;
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QObject* flow = h.object("transferFlow");
        const auto literal = [&](const QStringList& expected) {
            QStringList drawn, formatted;
            QList<QQuickItem*> pending{h.window->contentItem()};
            while (!pending.isEmpty()) {
                QQuickItem* at = pending.takeFirst();
                pending << at->childItems();
                const QString text = at->property("text").toString();
                if (!at->isVisible() || !text.contains("<b>") || !at->property("textFormat").isValid()) continue;
                (at->property("textFormat").toInt() == 0 ? drawn : formatted) << text; // 0 is Text.PlainText
            }
            QVERIFY2(formatted.isEmpty(), qPrintable(formatted.join('\n')));
            for (const QString& text : expected) QVERIFY2(drawn.contains(text), qPrintable(text + " not in\n" + drawn.join('\n')));
        };
        flow->setProperty("phase", "confirm");
        flow->setProperty("scope", "asset");
        const auto companion = [](const QString& name, bool included) {
            return QVariantMap{{"path", "x/" + name}, {"name", name}, {"role", "sidecar"}, {"requestedBy", "x/<b>one</b>.jpg"}, {"included", included}, {"exclusion", included ? "" : "ambiguous"}}; };
        flow->setProperty("summary", QVariantMap{{"id", 0}, {"destination", "x"}, {"mode", "copy"}, {"scope", "asset"},
            {"targets", QVariantList{QVariantMap{{"path", "x/<b>one</b>.jpg"}, {"name", "<b>one</b>.jpg"}, {"renamedTo", "<b>one</b> (2).jpg"}}}},
            {"collisions", QVariantList{QVariantMap{{"path", "x/<b>one</b>.jpg"}, {"name", "<b>one</b>.jpg"}}}},
            {"rejected", QVariantList{QVariantMap{{"path", "x/<b>two</b>.jpg"}, {"name", "<b>two</b>.jpg"}, {"reason", "missing"}}}},
            {"companions", QVariantList{companion("<b>one</b>.xmp", true), companion("<b>three</b>.xmp", false)}}, {"companionsNotListed", 0}, {"companionsIncomplete", false}});
        QVERIFY(QMetaObject::invokeMethod(h.window->findChild<QObject*>("transferConfirmation"), "open"));
        QTRY_VERIFY_WITH_TIMEOUT(textIn(h.window->contentItem()).contains("<b>three</b>.xmp"), kWait);
        literal({"<b>one</b>.jpg", "as <b>one</b> (2).jpg", "“<b>one</b>.jpg” is already in this folder.", "<b>two</b>.jpg", "<b>one</b>.xmp", "<b>three</b>.xmp"});
        QVERIFY(QMetaObject::invokeMethod(h.window->findChild<QObject*>("transferConfirmation"), "close"));
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOpen(h, "transferConfirmation"), kWait);
        flow->setProperty("failures", QVariantList{QVariantMap{{"name", "<b>one</b>.jpg"}, {"path", "x"}, {"destination", "<b>out</b>/one.jpg"}, {"error", "CopyLeft: x"}, {"warning", false}, {"incomplete", false}}});
        QVERIFY(QMetaObject::invokeMethod(h.window->findChild<QObject*>("transferResults"), "open"));
        waitForResults(h);
        literal({"<b>one</b>.jpg"});
        QVERIFY(textIn(h.window->contentItem()).contains("<b>out"));
    }
    void whatCouldNotBeCheckedIsSaid_data() {
        QTest::addColumn<QString>("error");
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("whereTheyWere"); // whether the line below the list may say that originals are where they were
        QTest::newRow("unreadable") << "Unreadable: it couldn't be checked." << "It couldn't be read." << false;
        QTest::newRow("copy unconfirmed") << "CopyUnconfirmed: the copy could not be confirmed." << "The copy “%1/a (2).jpg” couldn't be confirmed, so nothing was removed. Check it before you delete anything." << false;
        QTest::newRow("interrupted") << "Interrupted: the source could not be checked." << "It wasn't fully copied, so the unfinished copy was removed. The original couldn't be checked." << false;
        QTest::newRow("interrupted, original gone") << "InterruptedSourceGone: the source was not found." << "It wasn't fully copied, so the unfinished copy was removed. The original wasn't found." << false;
        QTest::newRow("unfinished copy left, original unchecked") << "PartialLeft: an unfinished copy could not be removed. It is x/.~gl0123abcd.tmp." << "It wasn't fully copied, and the original couldn't be checked. The unfinished copy couldn't be removed. Check “%1/.~gl0123abcd.tmp” for it." << false;
        QTest::newRow("unfinished copy left, original there") << "CopyLeft: an unfinished copy could not be removed." << "It wasn't fully copied, and the unfinished copy couldn't be removed. It's “%1/a (2).jpg”." << true;
        QTest::newRow("last copy without a name") << "CopyUnconfirmed: the copy could not be confirmed. The copy is x/.~gl0123abcd.tmp." << "The original wasn't found or couldn't be checked, and the copy couldn't get its own name. It's “%1/.~gl0123abcd.tmp”. Rename it to keep it." << false;
        QTest::newRow("an .xmp file stays") << "SidecarKept: a.jpg" << "It stays, because “a.jpg” may need it." << true;
        QTest::newRow("an .xmp file stays, its photo is gone") << "SidecarKept: " << "It stays, because none of its photos was moved." << true;
        QTest::newRow("an .xmp file was copied") << "SidecarCopied: a.psd" << "It was copied and also stays, because “a.psd” may need it." << true;
        QTest::newRow("an .xmp file was copied, nobody knows") << "SidecarCopied: " << "It was copied and also stays, because its folder couldn't be read again." << true;
        QTest::newRow("in use, removed") << "InUse: another program is using the new copy. Source preserved." << "Another program was using the new copy, so it was removed. The original is unchanged. Try again." << true;
        QTest::newRow("in use, left") << "CopyInUse: another program is using the new copy. It is x/.~gl0123abcd.tmp." << "Another program is using the new copy, so it couldn't be finished. It's “%1/.~gl0123abcd.tmp”. The original is unchanged. Delete the copy when the other program is done." << true;
        QTest::newRow("not tried after an error") << "FolderNotSaved: not moved, because the folder could not be saved to disk." << "It wasn't moved, because the destination folder couldn't be saved to the disk. The original is unchanged. You can copy it there instead. To move it there, free some space if the drive is full, then restart Glancelot." << true;
        QTest::newRow("not tried, the folder is unchecked") << "FolderNotChecked: not moved, because it could not be checked whether the folder is saved." << "It wasn't moved, because Glancelot couldn't check whether the destination folder is saved. You can try again, or copy it there instead." << true;
        QTest::newRow("a folder in part, no reason") << "Incomplete: not everything in this folder was transferred." << "Not everything in this folder was moved." << true;
        QTest::newRow("a folder in part, after an error") << "Incomplete: FolderNotSaved: not everything in this folder was transferred." << "Not everything in this folder was moved, because the destination folder couldn't be saved to the disk. The rest is still where it was. You can copy the rest there instead. To move it there, free some space if the drive is full, then restart Glancelot." << true;
        QTest::newRow("a folder in part, the drive can't confirm") << "Incomplete: CannotConfirm: not everything in this folder was transferred." << "Not everything in this folder was moved, because this drive can't confirm that files are saved. You can copy the rest there instead." << true;
        QTest::newRow("a folder in part, the folder is unchecked") << "Incomplete: FolderNotChecked: not everything in this folder was transferred." << "Not everything in this folder was moved, because Glancelot couldn't check whether the destination folder is saved. You can try again, or copy the rest there instead." << true;
        QTest::newRow("a folder in part, no longer recorded") << "Incomplete: NotRecorded: not everything in this folder was transferred." << "Not everything in this folder was moved, because Glancelot could no longer record the change." << false;
        for (const char* code : {"Missing", "Unreadable", "Changed", "LinkKept", "LinkUnknown"})
            QTest::addRow("a folder in part, %s", code) << QString("Incomplete: %1: not everything in this folder was transferred.").arg(code) << "Not everything in this folder was moved, because the folder was replaced or couldn't be checked. Check both folders before you delete anything." << false;
        QTest::newRow("the drive can't confirm") << "CannotConfirm: this drive can't confirm that a file is saved." << "It wasn't moved, because this drive can't confirm that files are saved. You can copy it there instead." << true;
        QTest::newRow("this one wasn't confirmed") << "NotConfirmed: it could not be checked whether the copy is saved." << "It wasn't moved, because Glancelot couldn't check whether the copy was saved. You can try again, or copy it there instead." << true;
        QTest::newRow("whole copy left, unchecked") << "CopyNotChecked: the copy is complete, but it could not be checked." << "The copy is complete, but Glancelot couldn't check whether it was saved, and couldn't remove it. It's “%1/a (2).jpg”. The original is unchanged. Check the copy before you delete anything." << true;
        QTest::newRow("copy left, the drive had an error") << "CopyNotSaved: the drive reported an error when the copy was saved. It is x/.~gl0123abcd.tmp." << "The drive reported an error when the copy was saved, so the copy may be damaged. It couldn't be removed. It's “%1/.~gl0123abcd.tmp”. The original is still where it was. Keep that one." << true;
        QTest::newRow("copy left, stopped") << "CopyStays: the copy was not finished and checked, and it could not be removed. It is x/.~gl0123abcd.tmp." << "Glancelot stopped before the copy was finished and checked, and couldn't remove it. It's “%1/.~gl0123abcd.tmp”. The original is still where it was. Keep that one." << true;
        QTest::newRow("copy left, to be checked") << "CopyDiffers: what has the source's name now isn't what was copied. The copy stays." << "What's at the original place now isn't what was copied. The copy was left there, because it may be all that is left of the file. It's “%1/a (2).jpg”. Check both before you delete anything." << false;
        QTest::newRow("copy left, to be checked, without a name") << "CopyDiffers: what has the source's name now isn't what was copied. The copy stays. It is x/.~gl0123abcd.tmp." << "What's at the original place now isn't what was copied. The copy was left there, because it may be all that is left of the file. It's “%1/.~gl0123abcd.tmp”. It has a temporary name. Rename it to use it. Check both before you delete anything." << false;
        QTest::newRow("copy left, to be checked, the drive had an error") << "CopyDiffers: NotSaved: what has the source's name now isn't what was copied. The copy stays." << "What's at the original place now isn't what was copied. The copy was left there, because it may be all that is left of the file. It's “%1/a (2).jpg”. The drive reported an error when the copy was saved, so the copy may be damaged. Check both before you delete anything." << false;
        QTest::newRow("copy left, to be checked, the drive had an error, without a name") << "CopyDiffers: NotSaved: what has the source's name now isn't what was copied. The copy stays. It is x/.~gl0123abcd.tmp." << "What's at the original place now isn't what was copied. The copy was left there, because it may be all that is left of the file. It's “%1/.~gl0123abcd.tmp”. The drive reported an error when the copy was saved, so the copy may be damaged. It has a temporary name. Rename it to use it. Check both before you delete anything." << false;
        QTest::newRow("copy left, not compared") << "CopyNotCompared: source and copy could not be compared. The copy stays." << "The original and its copy couldn't be compared, so the copy was left there. It's “%1/a (2).jpg”. Check both before you delete anything." << false;
        QTest::newRow("copy left, not compared, without a name") << "CopyNotCompared: source and copy could not be compared. The copy stays. It is x/.~gl0123abcd.tmp." << "The original and its copy couldn't be compared, so the copy was left there. It's “%1/.~gl0123abcd.tmp”. It has a temporary name. Rename it to use it. Check both before you delete anything." << false;
        QTest::newRow("copy left, not compared, the drive had an error") << "CopyNotCompared: NotSaved: source and copy could not be compared. The copy stays." << "The original and its copy couldn't be compared, so the copy was left there. It's “%1/a (2).jpg”. The drive reported an error when the copy was saved, so the copy may be damaged. Check both before you delete anything." << false;
        QTest::newRow("outdated copy left") << "ChangedCopyLeft: it changed while it was being moved." << "It changed after you confirmed, so it was left in place. An older copy couldn't be removed. Check “%1” for it." << true;
    }
    void whatCouldNotBeCheckedIsSaid() {
        QFETCH(QString, error);
        QFETCH(QString, text);
        QFETCH(bool, whereTheyWere);
        Scene scene;
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QObject* flow = h.object("transferFlow");
        const QString source = scene.media.filePath("a.jpg");
        flow->setProperty("awaitingBatch", true); // as confirmPlan leaves it for a move
        flow->setProperty("resultIsMove", true);
        flow->setProperty("batchItems", QVariantMap{{source, true}});
        flow->setProperty("batchTotal", 1);
        auto* service = h.viewer.copyMoveService();
        // The copy has another name than the original, as with "Keep both".
        QVERIFY(QMetaObject::invokeMethod(service, "itemFinished", Q_ARG(QString, source), Q_ARG(QString, scene.target.filePath("a (2).jpg")), Q_ARG(bool, false), Q_ARG(QString, error)));
        QVERIFY(QMetaObject::invokeMethod(service, "batchFinished", Q_ARG(quint64, 1), Q_ARG(int, 0), Q_ARG(int, 1)));
        waitForResults(h);
        const QString shown = textIn(h.window->contentItem());
        if (text.contains("%1/")) text.replace("%1/", QDir::toNativeSeparators(scene.target.path() + "/"));
        QVERIFY2(shown.contains(text.contains("%1") ? text.arg(QDir::toNativeSeparators(scene.target.path())) : text), qPrintable(shown));
        QCOMPARE(shown.contains("still where they were"), whereTheyWere);
        QCOMPARE(flow->property("unconfirmedAfterError").toBool(), error.contains("NotSaved: ")); // what is said about the other files then
    }
    // The folder around it says only that it is incomplete. So one inside it that was replaced, or went away, is named itself.
    void aFolderInsideThatStoppedIsNamed_data() {
        QTest::addColumn<QString>("code");
        QTest::addColumn<bool>("named");
        QTest::newRow("no reason") << "" << false;
        QTest::newRow("unreadable") << "Unreadable: " << true;
        QTest::newRow("replaced") << "Changed: " << true;
    }
    void aFolderInsideThatStoppedIsNamed() {
        QFETCH(QString, code);
        QFETCH(bool, named);
        Scene scene;
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QObject* flow = h.object("transferFlow");
        const QString album = scene.media.filePath("Album"), rest = "not everything in this folder was transferred.";
        flow->setProperty("awaitingBatch", true); // as confirmPlan leaves it for a move
        flow->setProperty("resultIsMove", true);
        flow->setProperty("batchItems", QVariantMap{{album, true}});
        flow->setProperty("batchTotal", 1);
        auto* service = h.viewer.copyMoveService();
        const auto finish = [&](const QString& folder, const QString& error) {
            return QMetaObject::invokeMethod(service, "itemFinished", Q_ARG(QString, scene.media.filePath(folder)), Q_ARG(QString, scene.target.filePath(folder)), Q_ARG(bool, false), Q_ARG(QString, error));
        };
        QVERIFY(finish("Album/Harbour", "Incomplete: " + code + rest) && finish("Album", "Incomplete: " + rest));
        QVERIFY(QMetaObject::invokeMethod(service, "batchFinished", Q_ARG(quint64, 1), Q_ARG(int, 0), Q_ARG(int, 2)));
        waitForResults(h);
        const QString shown = textIn(h.window->contentItem());
        QVERIFY2(shown.contains("Album"), qPrintable(shown));
        QCOMPARE(shown.contains("Harbour"), named);
        QCOMPARE(shown.contains("still where they were"), !named);
    }
    void aCopySaysWhatItLeftOut() { // in its own words: in a copy nothing was going to leave its place
        Scene scene;
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        struct Said { bool move; QString error, text; };
        const QString later = "Changed: it changed after you confirmed, so it was left in place.";
        const QString folder = scene.target.path();
        for (const auto& [move, error, text] : {Said{false, "LinkKept: a link inside a copied folder is not followed.", "It's a link to a folder, so it wasn't copied."},
                                                {true, "LinkKept: a link to a folder is not moved file by file.", "It's a link to a folder, so it was left where it was."},
                                                {false, "Changed: it changed while it was being copied, so it was not copied.", "It changed while it was being copied, so it wasn't copied. Try again."},
                                                {true, "Changed: it changed while it was being moved, so it was left in place.", "It changed after you confirmed, so it was left in place."},
                                                {false, "Changed: it isn't the file you confirmed.", "It changed after you confirmed, so it wasn't copied."},
                                                {false, later, "It changed after you confirmed, so it wasn't copied."},
                                                {true, later, "It changed after you confirmed, so it was left in place."},
                                                {true, "LinkUnknown: it couldn't be checked whether this folder is a link.", "Glancelot couldn't check whether it's a link to another folder, so it was left where it was. You can copy it instead."},
                                                {false, "TargetTooLong: its path would be too long there.", "Its path would be too long there. Shorten its name, or choose a folder with a shorter path, then try again."},
                                                {true, "TargetInsideTooLong: the path of something in it would be too long there.", "The path of something in it would be too long there. Shorten a folder name in it, or choose a folder with a shorter path, then try again."}}) {
            h.object("transferFlow")->setProperty("resultIsMove", move);
            QVariant shown;
            QVERIFY(QMetaObject::invokeMethod(h.object("transferFlow"), "failureText", Q_RETURN_ARG(QVariant, shown), Q_ARG(QVariant, error), Q_ARG(QVariant, folder + "/a.jpg")));
            QCOMPARE(shown.toString(), text);
        }
    }
    // The copies are there and count as done. One small notice, and no list to close.
    void aCopyThatTheDriveCannotConfirmIsSaidOnce() {
        Scene scene;
        const QStringList paths{scene.touch("a.bin"), scene.touch("b.bin")};
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QObject* flow = h.object("transferFlow");
        struct Hook { ~Hook() { copy_safety::setFaultHookForTesting({}); } } clear;
        copy_safety::setFaultHookForTesting([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::SyncUnsupported; });
        QSignalSpy notice(flow, SIGNAL(noticeRequested(QString)));
        startPaste(h, paths, scene.target.path(), "markCopy");
        QTRY_VERIFY_WITH_TIMEOUT(notice.size() > 0, kWait);
        QVERIFY(!flow->property("awaitingBatch").toBool());
        QCOMPARE(notice.size(), 1);
        QVERIFY(notice.at(0).at(0).toString().contains("couldn't confirm that every file is saved"));
        QCOMPARE(flow->property("transferredCount").toInt(), 2);
        QVERIFY(!dialogOpen(h, "transferResults"));
    }
    // The list of results keeps the notice visible.
    void whatCannotBeConfirmedIsSaidInTheResults() {
        Scene scene;
        const QStringList paths{scene.touch("a.bin"), scene.touch("b.bin")};
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        h.window->resize(540, 360);
        QObject* flow = h.object("transferFlow");
        struct Hook { ~Hook() { copy_safety::setFaultHookForTesting({}); } } clear;
        copy_safety::setFaultHookForTesting([](copy_safety::FaultPoint point, const QString& path, qint64) {
            return point == copy_safety::FaultPoint::SyncUnsupported || (point == copy_safety::FaultPoint::Read && path.endsWith("b.bin"));
        });
        QSignalSpy notice(flow, SIGNAL(noticeRequested(QString)));
        startPaste(h, paths, scene.target.path(), "markCopy");
        waitForResults(h);
        QVERIFY(h.object("transferResults")->property("message").toString().endsWith(flow->property("unconfirmedText").toString())); // a screen reader hears it
        QCOMPARE(notice.size(), 0);
        QQuickItem* const line = item(h, "transferUnconfirmed");
        QVERIFY(line && line->isVisible());
        QVERIFY(textIn(line).contains("couldn't confirm that every file is saved"));
        // It is above the names, where the list begins, and Close stays in the window.
        QQuickItem* const list = item(h, "transferFailures");
        QTRY_VERIFY_WITH_TIMEOUT(line->mapToItem(list, QPointF()).y() > -1 && line->mapToItem(list, QPointF()).y() < list->height() - 16, kWait);
        QQuickItem* const close = item(h, "transferResultsClose");
        QVERIFY(close->mapRectToScene(QRectF(0, 0, close->width(), close->height())).bottom() <= h.window->height());
        click(h, close);
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOpen(h, "transferResults"), kWait);
        // The next one starts anew.
        copy_safety::setFaultHookForTesting([](copy_safety::FaultPoint point, const QString& path, qint64) { return point == copy_safety::FaultPoint::Read && path.endsWith("b.bin"); });
        startPaste(h, {paths.at(1)}, scene.target.path(), "markCopy");
        waitForResults(h);
        QVERIFY(!item(h, "transferUnconfirmed") || !item(h, "transferUnconfirmed")->isVisible());
        click(h, item(h, "transferResultsClose"));
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOpen(h, "transferResults"), kWait);
        // An error of the drive that comes after a milder reason takes its place, also when nothing is copied after it.
        const QString into = scene.target.filePath("another");
        QVERIFY(QDir().mkpath(into));
        const auto started = std::make_shared<std::atomic<int>>(0);
        copy_safety::setFaultHookForTesting([started](copy_safety::FaultPoint point, const QString&, qint64) {
            if (point == copy_safety::FaultPoint::Place) ++*started;
            return (point == copy_safety::FaultPoint::SyncUnsupported && *started < 2) || (point == copy_safety::FaultPoint::SyncFolder && *started == 2);
        });
        startPaste(h, paths, into, "markCopy");
        waitForResults(h);
        QVERIFY2(flow->property("unconfirmedText").toString().contains("because the drive reported an error"), qPrintable(flow->property("unconfirmedText").toString()));
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "transferUnconfirmed") && item(h, "transferUnconfirmed")->isVisible(), kWait);
    }
    // New folder waits for the drive on a worker. The window goes on, the dialog says what it waits for, and an error is shown in it.
    void aNewFolderIsCreatedOnAWorker_data() {
        QTest::addColumn<bool>("closed");
        QTest::addColumn<bool>("fails");
        QTest::addColumn<bool>("stays");
        QTest::newRow("the dialog stays open") << false << false << false;
        QTest::newRow("it fails, and works the second time") << false << true << false;
        QTest::newRow("the dialog is closed") << true << false << false;
        QTest::newRow("the dialog is closed, and it fails") << true << true << false;
        QTest::newRow("the dialog is closed, it fails, and the folder can't be removed again") << true << true << true;
    }
    void aNewFolderIsCreatedOnAWorker() {
        QFETCH(bool, closed);
        QFETCH(bool, fails);
        QFETCH(bool, stays);
        Scene scene;
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        h.window->resize(540, 360);
        QObject* flow = h.object("renameFlow");
        const QString made = scene.media.filePath("Trip");
        struct Gate { QSemaphore reached, go; std::atomic<bool> hold{true}, fail{false}, onTheGuiThread{false}; };
        const auto gate = std::make_shared<Gate>();
        gate->fail = fails;
        struct Hook { std::shared_ptr<Gate> gate; ~Hook() { gate->go.release(); copy_safety::setFaultHookForTesting({}); } } clear{gate};
        const Announcements listening;
        copy_safety::setFaultHookForTesting([gate, stays, inIt = made + "/theirs.txt"](copy_safety::FaultPoint point, const QString&, qint64) {
            if (point != copy_safety::FaultPoint::SyncFolder) return false;
            if (QFile theirs(inIt); stays && theirs.open(QIODevice::WriteOnly)) theirs.write("another program's");
            if (QThread::currentThread() == qApp->thread()) { gate->onTheGuiThread = true; return false; }
            if (gate->hold.exchange(false)) { gate->reached.release(); gate->go.tryAcquire(1, 60000); }
            return gate->fail.load();
        });
        QSignalSpy notice(flow, SIGNAL(noticeRequested(QString,bool,QVariant))), finished(h.viewer.mutationService(), &MutationService::folderFinished);
        QVERIFY(QMetaObject::invokeMethod(flow, "openNewFolder", Q_ARG(QVariant, scene.media.path())));
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "newFolderDialog"), kWait);
        item(h, "newFolderField")->setProperty("text", "Trip");
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "newFolderConfirm")->isEnabled(), kWait);
        click(h, item(h, "newFolderConfirm"));
        QVERIFY(gate->reached.tryAcquire(1, kWait));
        QVERIFY(!gate->onTheGuiThread);
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "newFolderProgress")->isVisible(), kWait);
        QVERIFY(textIn(item(h, "newFolderProgress")).contains("Still creating the folder."));
        QTRY_VERIFY_WITH_TIMEOUT(!announced.filter("Still creating the folder.").isEmpty(), kWait);
        QVERIFY(!item(h, "newFolderConfirm")->isEnabled() && item(h, "newFolderField")->property("readOnly").toBool());
        QCOMPARE(item(h, "newFolderCancel")->property("text").toString(), QString("Close"));
        if (closed) {
            click(h, item(h, "newFolderCancel"));
            QTRY_VERIFY_WITH_TIMEOUT(!dialogOpen(h, "newFolderDialog"), kWait);
        }
        gate->go.release();
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, kWait);
        if (closed) {                                // nobody is there to read it in the dialog
            QCOMPARE(notice.size(), fails ? 1 : 0);
            if (fails) QCOMPARE(notice.at(0).at(0).toString(), stays ? QString("The drive reported an error, and the new folder “Trip” couldn't be removed again. It may not be saved.")
                                                                     : QString("The folder “Trip” wasn't created. The drive reported an error."));
            if (fails) {                             // the only word about it, so the notice stays
                QTRY_VERIFY_WITH_TIMEOUT(item(h, "deleteNotice")->isVisible(), kWait);
                QVERIFY(item(h, "deleteNoticeClose")->isVisible());
                QVERIFY(!h.object("deleteNoticeTimer")->property("running").toBool());
                QCOMPARE(item(h, "deleteNoticeIcon")->property("name").toString(), QString("alert"));
            }
        } else if (fails) {
            QVERIFY(dialogOpen(h, "newFolderDialog"));
            QVERIFY(item(h, "newFolderError")->isVisible() && !item(h, "newFolderProgress")->isVisible());
            QCOMPARE(item(h, "newFolderError")->property("text").toString(), QString("The folder wasn't created. The drive reported an error."));
            QVERIFY(announced.contains("The folder wasn't created. The drive reported an error."));
            QVERIFY(!QFile::exists(made));
            gate->fail = false;
            QVERIFY(item(h, "newFolderConfirm")->isEnabled());
            click(h, item(h, "newFolderConfirm"));
        }
        if (!closed) QTRY_VERIFY_WITH_TIMEOUT(!dialogOpen(h, "newFolderDialog"), kWait);
        QCOMPARE(QFile::exists(made), stays || !(closed && fails));
        if (closed) return;
        if (!fails) { QCOMPARE(notice.size(), 0); return; }
        QTRY_COMPARE_WITH_TIMEOUT(notice.size(), 1, kWait);                             // the drive reported an error for that place before
        const QString said = notice.at(0).at(0).toString();
        QCOMPARE(said, QString("The folder “Trip” was created, but Glancelot couldn't confirm that it is saved, because the drive reported an error earlier. Free some space if the drive is full, then restart Glancelot."));
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "deleteNoticeClose")->isVisible(), kWait);     // it stays until it is closed
        QCOMPARE(item(h, "deleteNotice")->property("text").toString(), said);
        QVERIFY(!h.object("deleteNoticeTimer")->property("running").toBool());
    }
    // A second one waits for the first, whose dialog has closed, and is then made once. If the first fails, that is said when no dialog covers it.
    void aSecondNewFolderWaitsForTheFirst_data() {
        QTest::addColumn<bool>("fails");
        QTest::newRow("the first is made") << false;
        QTest::newRow("the first fails") << true;
    }
    void aSecondNewFolderWaitsForTheFirst() {
        QFETCH(bool, fails);
        Scene scene;
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QObject* flow = h.object("renameFlow");
        struct Gate { QSemaphore reached, go; std::atomic<int> asked{0}; };
        const auto gate = std::make_shared<Gate>();
        struct Hook { std::shared_ptr<Gate> gate; ~Hook() { gate->go.release(10); copy_safety::setFaultHookForTesting({}); } } clear{gate};
        copy_safety::setFaultHookForTesting([gate, fails](copy_safety::FaultPoint point, const QString&, qint64) {
            if (point != copy_safety::FaultPoint::SyncFolder || QThread::currentThread() == qApp->thread()) return false;
            const bool first = gate->asked++ == 0;
            gate->reached.release();
            gate->go.tryAcquire(1, 60000);
            return first && fails;
        });
        const Announcements listening;
        QSignalSpy notice(flow, SIGNAL(noticeRequested(QString,bool,QVariant))), busy(flow, SIGNAL(folderBusyChanged())), finished(h.viewer.mutationService(), &MutationService::folderFinished);
        const auto create = [&](const char* name) {
            QVERIFY(QMetaObject::invokeMethod(flow, "openNewFolder", Q_ARG(QVariant, scene.media.path())));
            QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "newFolderDialog"), kWait);
            item(h, "newFolderField")->setProperty("text", name);
            QTRY_VERIFY_WITH_TIMEOUT(item(h, "newFolderConfirm")->isEnabled(), kWait);
            click(h, item(h, "newFolderConfirm"));
            QTRY_VERIFY_WITH_TIMEOUT(item(h, "newFolderProgress")->isVisible(), kWait);
        };
        create("First");
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(gate->reached.available() > 0, kWait);  // the macro asks twice, so nothing is taken in there
        QVERIFY(gate->reached.tryAcquire(1));
        click(h, item(h, "newFolderCancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOpen(h, "newFolderDialog"), kWait);
        create("Second");
        if (QTest::currentTestFailed()) return;
        QVERIFY(textIn(item(h, "newFolderProgress")).contains("Waiting to create the folder"));
        QTRY_VERIFY_WITH_TIMEOUT(!announced.filter("Waiting to create the folder").isEmpty(), kWait);
        QCOMPARE(gate->asked.load(), 1);
        busy.clear();
        gate->go.release();
        QTRY_VERIFY_WITH_TIMEOUT(gate->reached.available() > 0, kWait);  // the macro asks twice, so nothing is taken in there
        QVERIFY(gate->reached.tryAcquire(1));
        QCOMPARE(finished.size(), 1);
        QCOMPARE(busy.size(), 0);                    // busy from the one to the other without a gap
        QVERIFY(item(h, "newFolderProgress")->isVisible() && !item(h, "newFolderConfirm")->isEnabled());
        QVERIFY(textIn(item(h, "newFolderProgress")).contains("Still creating the folder."));
        QVERIFY(dialogOpen(h, "newFolderDialog"));
        QCOMPARE(notice.size(), 0);
        gate->go.release();
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOpen(h, "newFolderDialog"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(notice.size(), fails ? 2 : 0, kWait);
        QStringList said;
        for (const auto& one : std::as_const(notice)) said << one.at(0).toString();
        QCOMPARE(said.filter("The folder “First” wasn't created.").size(), fails ? 1 : 0);
        QCOMPARE(said.filter("The folder “Second” was created, but").size(), fails ? 1 : 0);  // after that error nobody believes the drive
        QCOMPARE(gate->asked.load(), 2);
        QCOMPARE(QDir(scene.media.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name), fails ? QStringList{"Second"} : (QStringList{"First", "Second"}));
    }
    // The folder of a file in the root of a drive ends in a separator already.
    void theRootOfADriveHasOneSeparator() {
        Scene scene;
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
#ifdef Q_OS_WIN
        const QString target = "Q:/a.jpg", shown = "“Q:\\.~gl0123abcd.tmp”";
#else
        const QString target = "/a.jpg", shown = "“/.~gl0123abcd.tmp”";
#endif
        QVariant text;
        QVERIFY(QMetaObject::invokeMethod(h.object("transferFlow"), "failureText", Q_RETURN_ARG(QVariant, text),
                                          Q_ARG(QVariant, "CopyLeft: x It is .~gl0123abcd.tmp."), Q_ARG(QVariant, target)));
        QVERIFY2(text.toString().contains(shown), qPrintable(text.toString()));
    }
    // Items that Cancel left unstarted count as not copied, in the title as in the line below it.
    void aCancelCountsWhatNeverStarted_data() {
        QTest::addColumn<bool>("warningOnly");
        QTest::newRow("cancelled within the second file") << false;
        QTest::newRow("cancelled after a kept original") << true;
    }
    void aCancelCountsWhatNeverStarted() {
        QFETCH(bool, warningOnly);
        Scene scene;
        const QStringList paths{scene.touch("a.bin"), scene.touch("b.bin"), scene.touch("c.bin")};
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        auto* service = h.viewer.copyMoveService();
        struct Hook { ~Hook() { copy_safety::setFaultHookForTesting({}); } } clear;
        copy_safety::setFaultHookForTesting([service, warningOnly](copy_safety::FaultPoint point, const QString& path, qint64) {
            using copy_safety::FaultPoint;
            if (point == (warningOnly ? FaultPoint::RemoveSource : FaultPoint::AfterChunk) && path.endsWith(warningOnly ? "a.bin" : "b.bin"))
                QMetaObject::invokeMethod(service, [service] { service->cancel(); }, Qt::BlockingQueuedConnection);
            return point == FaultPoint::BeforeRename || point == FaultPoint::RemoveSource;
        });
        startPaste(h, paths, scene.target.path(), warningOnly ? "markCut" : "markCopy");
        waitForResults(h);
        const QString shown = textIn(h.window->contentItem());
        QVERIFY2(shown.contains(warningOnly ? "2 items weren't moved" : "2 items weren't copied"), qPrintable(shown));
        QVERIFY2(shown.contains(warningOnly ? "1 of 3 items were moved." : "1 of 3 items were copied."), qPrintable(shown));
        QVERIFY(shown.contains("still where they were"));
    }
    // Skip runs only what doesn't collide, and only that is counted.
    void skippedItemsAreNotCounted() {
        Scene scene;
        const QString taken = scene.touch("taken.jpg"), free = scene.touch("free.jpg");
        scene.touchTarget("taken.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QSignalSpy batch(h.viewer.copyMoveService(), &CopyMoveService::batchFinished);
        paste(h, {taken, free}, scene.target.path());
        QObject* flow = h.object("transferFlow");
        flow->setProperty("keepBoth", false);
        click(h, item(h, "transferConfirm"));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(flow->property("batchTotal").toInt(), 1);
        QCOMPARE(flow->property("transferredCount").toInt(), 1);
    }
    // N-2: said in the dialog, and nothing runs.
    void aFolderPastedIntoItselfIsRefused() {
        Scene scene;
        QVERIFY(QDir(scene.media.path()).mkpath("Album"));
        scene.touch("Album/0.jpg");
        const QString album = scene.media.filePath("Album");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QSignalSpy started(h.viewer.copyMoveService(), &CopyMoveService::itemStarted);
        startPaste(h, {album}, album);
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "transferConfirmation"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(textIn(item(h, "transferRejected")).contains("A folder can't be copied or moved into itself."), kWait);
        QVERIFY(textIn(h.window->contentItem()).contains("Nothing can be copied"));
        QVERIFY(!item(h, "transferConfirm")->isVisible());
        QVERIFY(started.isEmpty());
        QCOMPARE(QDir(album).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList{"0.jpg"});
        capture(h, "copy-into-itself");
    }
    void aCleanBatchNeedsNoSummary() {
        Scene scene;
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        auto* service = h.viewer.copyMoveService();
        QObject* flow = h.object("transferFlow");
        flow->setProperty("awaitingBatch", true);
        QVERIFY(QMetaObject::invokeMethod(service, "itemFinished", Q_ARG(QString, scene.media.filePath("a.jpg")),
                                          Q_ARG(QString, scene.target.filePath("a.jpg")), Q_ARG(bool, true), Q_ARG(QString, QString())));
        QVERIFY(QMetaObject::invokeMethod(service, "batchFinished", Q_ARG(quint64, 1), Q_ARG(int, 1), Q_ARG(int, 0)));
        QTRY_VERIFY_WITH_TIMEOUT(!flow->property("awaitingBatch").toBool(), kWait);
        QVERIFY(!dialogOpen(h, "transferResults"));
    }
    void thePasteCommandGoesThroughTheConfirmation() {
        Scene scene;
        const QString file = scene.touch("p.jpg");
        QImage image(64, 64, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QVERIFY(image.save(file));
        scene.touch("p.mov");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        h.viewer.open(file);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady(), 15000);
        QVERIFY(QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, QString("copy-selection"))));
        QVERIFY(QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, QString("paste"))));
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "transferConfirmation"), kWait);
        QVERIFY(h.window->property("modalOpen").toBool());
        waitForPhase(h, "transferFlow");
        QCOMPARE(h.object("transferFlow")->property("summary").toMap()["targets"].toList().at(0).toMap()["name"].toString(), QString("p.jpg"));
    }

    void aPlainPasteRunsWithNoDialog_data() {
        QTest::addColumn<QString>("mark");
        QTest::newRow("copy") << QString("markCopy");
        QTest::newRow("move") << QString("markCut");
    }
    void aPlainPasteRunsWithNoDialog() {
        QFETCH(QString, mark);
        Scene scene;
        const QString jpg = scene.touch("IMG.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        auto* service = h.viewer.copyMoveService();
        QSignalSpy batch(service, &CopyMoveService::batchFinished);
        QObject* dialog = h.window->findChild<QObject*>("transferConfirmation");
        QSignalSpy shown(dialog, SIGNAL(visibleChanged()));
        startPaste(h, {jpg}, scene.target.path(), mark.toUtf8().constData());
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(shown.count(), 0); // not even a flash
        QVERIFY(QFile::exists(QDir(scene.target.path()).filePath("IMG.jpg")));
        QCOMPARE(QFile::exists(jpg), mark == "markCopy");
        QCOMPARE(service->hasClipboardTargets(), mark == "markCopy"); // a finished cut is spent, a copy can be pasted again
        QVERIFY(!h.window->property("modalOpen").toBool());
    }
    void thePasteCommandRunsPlainFilesStraightThrough() {
        Scene scene;
        const QString viewed = scene.touch("p.png");
        QImage image(64, 64, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QVERIFY(image.save(viewed));
        QFile other(scene.target.filePath("other.jpg"));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.close();
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        h.viewer.open(viewed);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady(), 15000);
        QObject* flow = h.object("transferFlow");
        flow->setProperty("progressDelay", 3600000);
        QSignalSpy batch(h.viewer.copyMoveService(), &CopyMoveService::batchFinished);
        QSignalSpy shown(h.window->findChild<QObject*>("transferConfirmation"), SIGNAL(visibleChanged()));
        QVERIFY(QMetaObject::invokeMethod(flow, "markCopy", Q_ARG(QVariant, QStringList{other.fileName()})));
        QVERIFY(QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, QString("paste"))));
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(shown.count(), 0);
        QVERIFY(QFile::exists(scene.media.filePath("other.jpg")));
    }
    void everythingToDecideIsSeen_data() {
        QTest::addColumn<QVariantMap>("change");
        QTest::addColumn<bool>("runs");
        const QVariantList one{QVariantMap{{"path", "x"}}};
        QTest::newRow("plain") << QVariantMap{} << true;
        QTest::newRow("listed companion") << QVariantMap{{"companions", one}} << false;
        const QVariantList both{QVariantMap{{"path", "a"}}, QVariantMap{{"path", "x"}, {"alongside", true}}};
        QTest::newRow("an .xmp file that goes along") << QVariantMap{{"targets", both}, {"companions", one}} << true;
        QTest::newRow("and a companion that doesn't") << QVariantMap{{"targets", both}, {"companions", one + QVariantList{QVariantMap{{"path", "y"}}}}} << false;
        QTest::newRow("one that goes along past the list") << QVariantMap{{"targets", both}, {"companionsNotListed", 1}} << true;
        QTest::newRow("companion past the list") << QVariantMap{{"companionsNotListed", 3}} << false;
        QTest::newRow("collision") << QVariantMap{{"collisions", one}} << false;
        QTest::newRow("exclusion") << QVariantMap{{"rejected", one}} << false;
        QTest::newRow("couldn't all be checked") << QVariantMap{{"companionsIncomplete", true}} << false;
        QTest::newRow("refused") << QVariantMap{{"error", "destinationMissing"}} << false;
        QTest::newRow("nothing to run") << QVariantMap{{"targets", QVariantList{}}} << false;
    }
    void everythingToDecideIsSeen() {
        QFETCH(QVariantMap, change);
        QFETCH(bool, runs);
        Scene scene;
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QVariantMap plan{{"targets", QVariantList{QVariantMap{{"path", "a"}}}}, {"rejected", QVariantList{}}, {"collisions", QVariantList{}},
                         {"companions", QVariantList{}}, {"companionsNotListed", 0}, {"companionsIncomplete", false}};
        plan.insert(change);
        QVariant result;
        QVERIFY(QMetaObject::invokeMethod(h.object("transferFlow"), "nothingToDecide", Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, plan)));
        QCOMPARE(result.toBool(), runs);
    }
    void aRealPlanWithSomethingToDecideShowsTheDialog_data() {
        QTest::addColumn<QString>("condition");
        for (const char* row : {"companion", "collision", "couldn't check", "missing source", "missing destination"}) QTest::newRow(row) << QString(row);
    }
    void aRealPlanWithSomethingToDecideShowsTheDialog() {
        QFETCH(QString, condition);
        Scene scene;
        const QString jpg = scene.touch("IMG.jpg");
        QStringList paths{jpg};
        QString destination = scene.target.path();
        if (condition == "companion") scene.touch("IMG.mov");
        if (condition == "collision") scene.touchTarget("IMG.jpg");
        if (condition == "missing source") paths << scene.media.filePath("gone.jpg");
        if (condition == "missing destination") destination = scene.target.filePath("gone");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        SpentBudgetLookup slow;
        if (condition == "couldn't check") assets::detail::setLookupBackendForTests(&slow);
        auto* service = h.viewer.copyMoveService();
        QSignalSpy started(service, &CopyMoveService::itemStarted);
        startPaste(h, paths, destination);
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "transferConfirmation"), kWait);
        QCOMPARE(flowPhase(h, "transferFlow"), QString("confirm"));
        QVERIFY(started.isEmpty());
        QVERIFY(!QFile::exists(QDir(scene.target.path()).filePath("IMG.jpg")) || condition == "collision");
    }
    void aSlowPlanShowsProgressThenRunsIfThereIsNothingToAsk() {
        Scene scene;
        const QString jpg = scene.touch("IMG.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        GatedLookup gate;
        gate.readable = true;
        assets::detail::setLookupBackendForTests(&gate);
        QSignalSpy batch(h.viewer.copyMoveService(), &CopyMoveService::batchFinished);
        QObject* flow = h.object("transferFlow");
        flow->setProperty("progressDelay", 50);
        QVERIFY(QMetaObject::invokeMethod(flow, "markCopy", Q_ARG(QVariant, QStringList{jpg})));
        QVERIFY(QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, scene.target.path())));
        QVERIFY(!dialogOpen(h, "transferConfirmation")); // nothing yet
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "transferConfirmation"), kWait);
        QVERIFY(item(h, "transferPlanning")->isVisible());
        QVERIFY(item(h, "transferCancel")->isVisible());
        gate.release();
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOpen(h, "transferConfirmation"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QVERIFY(QFile::exists(QDir(scene.target.path()).filePath("IMG.jpg")));
        assets::detail::setLookupBackendForTests(nullptr);
    }
    void aSlowPlanCanBeCancelled() {
        Scene scene;
        const QString jpg = scene.touch("IMG.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        GatedLookup gate;
        gate.readable = true;
        assets::detail::setLookupBackendForTests(&gate);
        QSignalSpy started(h.viewer.copyMoveService(), &CopyMoveService::itemStarted);
        QSignalSpy planned(h.viewer.copyMoveService(), &CopyMoveService::transferPlanReady);
        QObject* flow = h.object("transferFlow");
        flow->setProperty("progressDelay", 50);
        QVERIFY(QMetaObject::invokeMethod(flow, "markCopy", Q_ARG(QVariant, QStringList{jpg})));
        QVERIFY(QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, scene.target.path())));
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "transferConfirmation"), kWait);
        click(h, item(h, "transferCancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOpen(h, "transferConfirmation"), kWait);
        QCOMPARE(flow->property("planId").toULongLong(), 0ull); // the flow let it go
        QCOMPARE(flowPhase(h, "transferFlow"), QString());
        gate.release();
        // A withdrawn plan reports nothing. Its result still comes back to the service, which drops it in the same call
        // that lets the plan's watcher go, so once no watcher is left the plan has finished and been dropped.
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.copyMoveService()->findChildren<QFutureWatcherBase*>().isEmpty(), 10000);
        QCOMPARE(planned.count(), 0);
        QVERIFY(started.isEmpty());
        QVERIFY(QDir(scene.target.path()).isEmpty());
        assets::detail::setLookupBackendForTests(nullptr);
    }
    // P-1: a Ctrl+X while a move's plan is checked marks other files; the move that then runs must not clear that newer mark.
    void aNewerCutSurvivesTheMoveBeforeIt() {
        Scene scene;
        const QString moved = scene.touch("moved.jpg"), later = scene.touch("later.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        GatedLookup gate;
        gate.readable = true;
        assets::detail::setLookupBackendForTests(&gate);
        auto* service = h.viewer.copyMoveService();
        QSignalSpy batch(service, &CopyMoveService::batchFinished);
        QObject* flow = h.object("transferFlow");
        startPaste(h, {moved}, scene.target.path(), "markCut");
        QTRY_VERIFY_WITH_TIMEOUT(gate.entered.load() > 0, kWait);
        QVERIFY(QMetaObject::invokeMethod(flow, "markCut", Q_ARG(QVariant, QStringList{later})));
        gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        assets::detail::setLookupBackendForTests(nullptr);
        QVERIFY(QFile::exists(QDir(scene.target.path()).filePath("moved.jpg")));
        QVERIFY(service->hasClipboardTargets());
        QCOMPARE(service->clipboardMode(), QString("cut"));
        QCOMPARE(flow->property("clipboardPaths").toStringList(), QStringList{later});
    }
    // P-5: a paste that runs with no dialog, refused at confirmation, lets its plan go.
    void aRefusedPasteThroughLeavesNoPlan() {
        Scene scene;
        const QString jpg = scene.touch("IMG.jpg");
        const QString busy = scene.touch("busy.bin", QByteArray(1024, 'x'));
        QTemporaryDir elsewhere;
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        GatedLookup gate;
        gate.readable = true;
        assets::detail::setLookupBackendForTests(&gate);
        struct Hold { // keeps a batch open until released; released and cleared when the test ends, passed or not
            std::atomic_bool on{true};
            Hold() {
                copy_safety::setFaultHookForTesting([this](copy_safety::FaultPoint point, const QString&, qint64) {
                    if (point == copy_safety::FaultPoint::AfterChunk) while (on.load()) std::this_thread::yield(); // sleep-ok: holds a batch open
                    return false;
                });
            }
            ~Hold() { on = false; copy_safety::setFaultHookForTesting({}); }
        } hold;
        auto* service = h.viewer.copyMoveService();
        QSignalSpy batch(service, &CopyMoveService::batchFinished);
        QObject* flow = h.object("transferFlow");
        startPaste(h, {jpg}, scene.target.path(), "markCopy");
        QTRY_VERIFY_WITH_TIMEOUT(gate.entered.load() > 0, kWait);
        service->enqueueTransfer({busy}, elsewhere.path(), CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_VERIFY_WITH_TIMEOUT(service->active(), kWait);
        gate.release();
        QTRY_VERIFY_WITH_TIMEOUT(flowPhase(h, "transferFlow").isEmpty(), kWait);
        QCOMPARE(flow->property("planId").toULongLong(), 0ull);
        QVERIFY(!dialogOpen(h, "transferConfirmation"));
        hold.on = false;
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        assets::detail::setLookupBackendForTests(nullptr);
        QVERIFY(!QFile::exists(QDir(scene.target.path()).filePath("IMG.jpg")));
    }
    void movingWithinOneFolderIsANoticeNotADialog() {
        Scene scene;
        const QString jpg = scene.touch("IMG.jpg");
        scene.touch("IMG.xmp"); // a companion doesn't turn "nothing would change" into a question
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        auto* service = h.viewer.copyMoveService();
        QSignalSpy started(service, &CopyMoveService::itemStarted);
        QSignalSpy planned(service, &CopyMoveService::transferPlanReady);
        QSignalSpy shown(h.window->findChild<QObject*>("transferConfirmation"), SIGNAL(visibleChanged()));
        startPaste(h, {jpg}, scene.media.path(), "markCut");
        QTRY_COMPARE_WITH_TIMEOUT(planned.count(), 1, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(item(h, "deleteNotice")->property("text").toString(), QString("It's already in this folder."), kWait);
        QCOMPARE(shown.count(), 0);
        QVERIFY(started.isEmpty());
        QVERIFY(QFile::exists(jpg));
        QVERIFY(service->hasClipboardTargets()); // still cut: it can be pasted somewhere else
    }
    // Ctrl+C then Ctrl+V in a file's own folder duplicates it, as keep both, with no dialog (contract, November 12).
    void aCopyIntoItsOwnFolderDuplicatesWithNoDialog() {
        Scene scene;
        const QString png = scene.touch("p.png", "ours");
        const QString cr2 = scene.touch("IMG.CR2"), xmp = scene.touch("IMG.CR2.xmp");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        auto* service = h.viewer.copyMoveService();
        QSignalSpy batch(service, &CopyMoveService::batchFinished);
        QSignalSpy shown(h.window->findChild<QObject*>("transferConfirmation"), SIGNAL(visibleChanged()));
        startPaste(h, {png, cr2, xmp}, scene.media.path(), "markCopy");
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QCOMPARE(shown.count(), 0);
        const QDir here(scene.media.path());
        QVERIFY(here.exists("p (2).png"));
        QVERIFY(here.exists("IMG (2).CR2") && here.exists("IMG (2).CR2.xmp")); // the sidecar still names its file
        QCOMPARE(here.entryList(QDir::Files).size(), 6);
        QCOMPARE(service->hasClipboardTargets(), true); // a copy can be pasted again
    }
    void aCopyHereWithSomethingElseToDecideStillAsks_data() {
        QTest::addColumn<QString>("kind");
        QTest::newRow("companion") << QString("companion");
        QTest::newRow("foreign collision") << QString("foreign");
    }
    void aCopyHereWithSomethingElseToDecideStillAsks() {
        QFETCH(QString, kind);
        Scene scene;
        QTemporaryDir elsewhere;
        QStringList paths{scene.touch("IMG.CR2")};
        if (kind == "companion") {
            scene.touch("IMG.jpg"); // not selected: listed as a companion that stays out
        } else {
            QFile other(QDir(elsewhere.path()).filePath("p.png"));
            QVERIFY(other.open(QIODevice::WriteOnly));
            other.close();
            scene.touch("p.png", "already here");
            paths << other.fileName(); // collides with a different file of the same name
        }
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QSignalSpy started(h.viewer.copyMoveService(), &CopyMoveService::itemStarted);
        startPaste(h, paths, scene.media.path(), "markCopy");
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "transferConfirmation"), kWait);
        QVERIFY(started.isEmpty());
        QVERIFY(!QFile::exists(QDir(scene.media.path()).filePath("IMG (2).CR2")));
    }
    void aMoveWithOnlySomeItemsAlreadyHereStillAsks() {
        Scene scene;
        const QString here = scene.touch("here.jpg");
        QFile away(scene.target.filePath("away.jpg"));
        QVERIFY(away.open(QIODevice::WriteOnly));
        away.close();
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        startPaste(h, {here, away.fileName()}, scene.media.path(), "markCut");
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(h, "transferConfirmation"), kWait);
        QVERIFY(textIn(item(h, "transferRejected")).contains("already in this folder"));
    }

    // Tab reaches a group once, on its checked option, with a visible ring, and the arrows move and select within it.
    void theKeyboardWalksTheChoices_data() {
        QTest::addColumn<QString>("kind");
        for (const char* row : {"delete", "copy", "move", "rename"}) QTest::newRow(row) << QString(row);
    }
    void theKeyboardWalksTheChoices() {
        QFETCH(QString, kind);
        Scene scene;
        const QString cr2 = scene.touch("IMG.CR2");
        scene.touch("IMG.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        h.window->resize(1180, 780);
        QVERIFY(activate(h));
        QObject* flow = nullptr;
        const char* scopeProperty = "scope";
        if (kind == "delete") {
            flow = h.object("deleteFlow");
            QVERIFY(requestDelete(h, {cr2}, scene.media.path()));
            waitForPhase(h, "deleteFlow");
        } else if (kind == "rename") {
            flow = h.object("renameFlow");
            scopeProperty = "renameScope";
            QVERIFY(QMetaObject::invokeMethod(flow, "openRename", Q_ARG(QVariant, cr2)));
            QTRY_VERIFY_WITH_TIMEOUT(textIn(item(h, "assetCompanions")).contains("Keeps its name"), kWait);
        } else {
            flow = h.object("transferFlow");
            paste(h, {cr2}, scene.target.path(), kind == "move" ? "markCut" : "markCopy");
        }
        const auto scope = [&] { return flow->property(scopeProperty).toString(); };
        const QString only = "sidecars";
        tabTo(h, "assetScopeFile");
        QVERIFY(item(h, "assetScopeFile")->property("visualFocus").toBool()); // the ring
        QVERIFY(!item(h, "assetScopeAsset")->activeFocusOnTab()); // one stop per group
        QTest::keyClick(h.window, Qt::Key_Down);
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "assetScopeAsset")->hasActiveFocus(), kWait);
        QVERIFY(item(h, "assetScopeAsset")->property("checked").toBool());
        QVERIFY(item(h, "assetScopeAsset")->property("visualFocus").toBool());
        QCOMPARE(scope(), QString("asset"));
        if (kind == "rename") QTRY_VERIFY_WITH_TIMEOUT(item(h, "renameRefusal")->isVisible(), kWait);
        else QTRY_VERIFY_WITH_TIMEOUT(!flow->property("replanning").toBool(), kWait);
        capture(h, kind + "-keyboard");
        QVERIFY(item(h, "assetScopeAsset")->hasActiveFocus()); // a new plan leaves the focus on the choice
        // The other arrows, wrapping at both ends.
        QTest::keyClick(h.window, Qt::Key_Down);
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "assetScopeFile")->hasActiveFocus(), kWait);
        QCOMPARE(scope(), only);
        QTest::keyClick(h.window, Qt::Key_Up);
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "assetScopeAsset")->hasActiveFocus(), kWait);
        QCOMPARE(scope(), QString("asset"));
        QTest::keyClick(h.window, Qt::Key_Left);
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "assetScopeFile")->hasActiveFocus(), kWait);
        QCOMPARE(scope(), only);
        QTest::keyClick(h.window, Qt::Key_Right);
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "assetScopeAsset")->hasActiveFocus(), kWait);
        QCOMPARE(scope(), QString("asset"));
        // Tab leaves the group and Shift+Tab comes back to the option now checked.
        QTest::keyClick(h.window, Qt::Key_Tab);
        QVERIFY(!item(h, "assetScopeAsset")->hasActiveFocus() && !item(h, "assetScopeFile")->hasActiveFocus());
        QTest::keyClick(h.window, Qt::Key_Backtab, Qt::ShiftModifier);
        QVERIFY(item(h, "assetScopeAsset")->hasActiveFocus());
        // A held arrow moves once.
        QTest::keyPress(h.window, Qt::Key_Down, Qt::NoModifier);
        QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier, QString(), true);
        QCoreApplication::sendEvent(h.window, &repeat);
        QTest::keyRelease(h.window, Qt::Key_Down, Qt::NoModifier);
        QVERIFY(item(h, "assetScopeFile")->hasActiveFocus());
        QCOMPARE(scope(), only);
    }
    void theKeyboardMakesTheCollisionChoice() {
        Scene scene;
        const QString jpg = scene.touch("IMG.jpg");
        scene.touchTarget("IMG.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        h.window->resize(1180, 780);
        QVERIFY(activate(h));
        paste(h, {jpg}, scene.target.path());
        QObject* flow = h.object("transferFlow");
        tabTo(h, "transferKeepBoth");
        QVERIFY(item(h, "transferKeepBoth")->property("visualFocus").toBool());
        QTest::keyClick(h.window, Qt::Key_Down);
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "transferSkip")->hasActiveFocus(), kWait);
        QVERIFY(!flow->property("keepBoth").toBool());
        QVERIFY(item(h, "transferSkip")->property("checked").toBool());
    }
    // Three options, since with two every arrow lands on the other one whichever way it steps.
    void leftAndRightFollowTheLayoutDirection_data() {
        QTest::addColumn<bool>("mirrored");
        QTest::newRow("left to right") << false;
        QTest::newRow("right to left") << true;
    }
    void leftAndRightFollowTheLayoutDirection() {
        QFETCH(bool, mirrored);
        Scene scene;
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QQmlComponent component(&h.engine); // a window of its own: the arrows mean other things to Main's keys outside a dialog
        component.setData(QStringLiteral(
            "import QtQuick\nimport QtQuick.Controls\nimport QtQuick.Layouts\nimport \"%1\"\n"
            "Window { visible: true; width: 300; height: 200\n"
            "ColumnLayout { LayoutMirroring.enabled: %2; LayoutMirroring.childrenInherit: true; width: 200\n"
            "  ButtonGroup { id: options }\n"
            "  UiRadioButton { objectName: \"first\"; text: \"First\"; checked: true; ButtonGroup.group: options }\n"
            "  UiRadioButton { objectName: \"second\"; text: \"Second\"; ButtonGroup.group: options }\n"
            "  UiRadioButton { objectName: \"third\"; text: \"Third\"; ButtonGroup.group: options } } }\n")
            .arg(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui")).toString(), mirrored ? "true" : "false").toUtf8(), QUrl());
        QScopedPointer<QObject> created(component.create(h.engine.rootContext()));
        QVERIFY2(created, qPrintable(component.errorString()));
        auto* window = qobject_cast<QQuickWindow*>(created.data());
        QVERIFY(window);
        window->requestActivate();
        QTRY_VERIFY_WITH_TIMEOUT(window->isActive(), kWait);
        auto* first = window->findChild<QQuickItem*>("first");
        auto* second = window->findChild<QQuickItem*>("second");
        auto* third = window->findChild<QQuickItem*>("third");
        QVERIFY(first && second && third);
        first->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(first->hasActiveFocus());
        const Qt::Key forward = mirrored ? Qt::Key_Left : Qt::Key_Right;
        const Qt::Key back = mirrored ? Qt::Key_Right : Qt::Key_Left;
        QTest::keyClick(window, forward);
        QVERIFY(second->hasActiveFocus() && second->property("checked").toBool());
        QTest::keyClick(window, forward);
        QVERIFY(third->hasActiveFocus() && third->property("checked").toBool());
        QTest::keyClick(window, back);
        QVERIFY(second->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Down); // up and down don't depend on direction
        QVERIFY(third->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Up);
        QVERIFY(second->hasActiveFocus());
    }
    void aFocusedChoiceStaysInViewInAShortWindow() {
        Scene scene;
        QStringList paths;
        for (int i = 0; i < 5; ++i) paths << scene.touch(QString("IMG_%1.CR2").arg(i));
        scene.touch("IMG_0.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        h.window->resize(560, 320);
        QTRY_COMPARE_WITH_TIMEOUT(h.window->height(), 320, kWait);
        QVERIFY(activate(h));
        QVERIFY(requestDelete(h, paths, scene.media.path()));
        waitForPhase(h, "deleteFlow");
        (void)h.window->grabWindow();
        tabTo(h, "assetScopeFile");
        QQuickItem* choice = item(h, "assetScopeFile");
        QQuickItem* view = choice->parentItem();
        while (view && !view->inherits("QQuickFlickable")) view = view->parentItem();
        QVERIFY(view);
        QVERIFY2(view->property("contentHeight").toReal() > view->height(), "the body must overflow for this to mean anything");
        const QPointF top = choice->mapToItem(view, QPointF(0, 0));
        QVERIFY(top.y() >= 0 && top.y() + choice->height() <= view->height());
    }
    void arrowsScrollALongCompanionList() {
        Scene scene;
        const QString cr2 = scene.touch("IMG.CR2");
        for (const char* name : {"IMG.jpg", "IMG.mov", "IMG.mp4", "IMG.xmp", "IMG.tif", "IMG.png", "IMG.webp"}) scene.touch(name);
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        h.window->resize(1180, 780);
        QVERIFY(activate(h));
        QVERIFY(requestDelete(h, {cr2}, scene.media.path()));
        waitForPhase(h, "deleteFlow");
        QTRY_VERIFY_WITH_TIMEOUT(rowsOf(item(h, "assetCompanionList")).size() >= 5, kWait);
        (void)h.window->grabWindow();
        QQuickItem* list = item(h, "assetCompanionList");
        QVERIFY(list->property("contentHeight").toReal() > list->height());
        tabTo(h, "assetCompanionList");
        for (int i = 0; i < 6; ++i) QTest::keyClick(h.window, Qt::Key_Down);
        QTRY_VERIFY_WITH_TIMEOUT(list->property("contentY").toReal() > 0, kWait);
    }

    void renameShowsWhatKeepsItsNameAndRefusesTheSetWithAReason() {
        Scene scene;
        const QString cr2 = scene.touch("IMG.CR2");
        scene.touch("IMG.CR2.xmp");
        scene.touch("IMG.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QObject* flow = h.object("renameFlow");
        QVERIFY(QMetaObject::invokeMethod(flow, "openRename", Q_ARG(QVariant, cr2)));
        QTRY_VERIFY_WITH_TIMEOUT(flow->property("modal").toBool(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(textIn(item(h, "assetCompanions")).contains("Keeps its name"), kWait);
        QVERIFY(!item(h, "renameConfirm")->isEnabled()); // nothing typed yet
        QVERIFY(textIn(item(h, "assetCompanions")).contains("Rename only this file, with its ratings"));
        capture(h, "rename-file-only");
        click(h, item(h, "assetScopeAsset"));
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "renameRefusal")->isVisible(), kWait);
        QVERIFY(textIn(item(h, "renameRefusal")).contains("isn't available yet"));
        QVERIFY(!item(h, "renameConfirm")->isEnabled());
        QQuickItem* field = nullptr;
        QList<QQuickItem*> pending{h.window->contentItem()};
        while (!pending.isEmpty()) {
            QQuickItem* candidate = pending.takeFirst();
            if (candidate->inherits("QQuickTextInput") && candidate->isVisible() && candidate->property("text").toString() == "IMG.CR2") field = candidate;
            pending << candidate->childItems();
        }
        QVERIFY(field);
        // A new name previews every member, and is still refused: neither the button nor a direct call runs it.
        field->setProperty("text", "Holiday.CR2");
        QTRY_VERIFY_WITH_TIMEOUT(textIn(item(h, "assetCompanions")).contains("Holiday.jpg"), kWait);
        QVERIFY(textIn(item(h, "assetCompanions")).contains("Holiday.CR2.xmp"));
        QVERIFY(!item(h, "renameConfirm")->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(flow, "executeRename", Q_ARG(QVariant, true))); // as the button does
        QVERIFY(QFile::exists(cr2) && flow->property("modal").toBool());
        capture(h, "rename-asset-refused");
        // Back to the file: the new name is for that file and its .xmp file, and nothing else.
        click(h, item(h, "assetScopeFile"));
        QTRY_VERIFY_WITH_TIMEOUT(!item(h, "renameRefusal")->isVisible(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "renameConfirm")->isEnabled(), kWait);
        click(h, item(h, "renameConfirm"));
        QTRY_VERIFY_WITH_TIMEOUT(!flow->property("modal").toBool(), kWait);
        QVERIFY(QFile::exists(scene.media.filePath("Holiday.CR2")));
        QVERIFY(QFile::exists(scene.media.filePath("Holiday.CR2.xmp")) && !QFile::exists(scene.media.filePath("IMG.CR2.xmp")));
        QVERIFY(QFile::exists(scene.media.filePath("IMG.jpg")) && !QFile::exists(scene.media.filePath("Holiday.jpg")));
        // Not remembered, and a second open of the same name, whose text doesn't change, still gets its preview.
        const QString other = scene.touch("next.CR2");
        scene.touch("next.jpg");
        QSignalSpy ready(h.viewer.mutationService(), &MutationService::renamePlanReady);
        QVERIFY(QMetaObject::invokeMethod(flow, "openRename", Q_ARG(QVariant, other)));
        QTRY_VERIFY_WITH_TIMEOUT(textIn(item(h, "assetCompanions")).contains("next.jpg"), kWait);
        click(h, item(h, "assetScopeAsset"));
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "renameRefusal")->isVisible(), kWait);
        click(h, item(h, "renameCancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!flow->property("modal").toBool(), kWait);
        QVERIFY(QMetaObject::invokeMethod(flow, "openRename", Q_ARG(QVariant, other)));
        QTRY_VERIFY_WITH_TIMEOUT(textIn(item(h, "assetCompanions")).contains("Keeps its name"), kWait);
        QCOMPARE(flow->property("renameScope").toString(), QString("sidecars"));
        QVERIFY(item(h, "assetScopeFile")->property("checked").toBool());
        QVERIFY(!item(h, "renameRefusal")->isVisible());
    }
    void renameWithNoCompanionsLooksAsItDid() {
        Scene scene;
        const QString jpg = scene.touch("IMG.jpg");
        Harness h(std::make_unique<FakeTrash>(nativeOf(scene.bin.path())));
        QVERIFY(h.window);
        QObject* flow = h.object("renameFlow");
        QSignalSpy ready(h.viewer.mutationService(), &MutationService::renamePlanReady);
        QVERIFY(QMetaObject::invokeMethod(flow, "openRename", Q_ARG(QVariant, jpg)));
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        for (auto* candidate : namedAll(h.window, "assetCompanions")) QVERIFY(!candidate->isVisible());
    }
};

QTEST_MAIN(AssetGroupUiTests)
#include "asset_group_ui_tests.moc"
