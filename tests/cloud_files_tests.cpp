// CLOUD-FILES: files that a sync program manages are ordinary files, and one whose content is only online is downloaded only when a
// person asks for it. The rule and the viewer are tested on both systems, the viewer with a worker that plays the sync program's
// part (cloud_files_test_support.hpp). On Windows the real worker also gets files with the system's own mark, and, where the system
// lets a test register a folder of its own, files that a sync program of the test keeps online (cloud_files_provider.cpp).
#include "cloud_files_test_support.hpp"
#include "animation_stream.hpp"
#include "decode_client.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/directory_entry_model.hpp"
#include "glancelot/directory_listing.hpp"
#include "glancelot/file_operation_service.hpp"
#include "glancelot/file_operations.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/thumbnail_service.hpp"
#include "glancelot/viewer_controller.hpp"
#include "directory_scan.hpp"
#include "metadata_payload.hpp"
#include "online_fetch.hpp"
#include "opened_online.hpp"
#include "platform_trash.hpp"
#include "../src/core/link_policy.hpp"
#include "../src/core/read_target.hpp"
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QUuid>
#include <QtTest>
#include <atomic>
#include <memory>
#ifdef Q_OS_WIN
#include "cloud_files_shell_delete.hpp"
#include "desktop_session.hpp"
#endif

using namespace glancelot;
using cloud_test::Place;
using detail::OnlineFetch;
namespace {
constexpr int kWait = 15000;
constexpr int kSlow = 30000; // for the sync program of the test, whose folder Windows registers and takes back
constexpr int kNever = 10 * 60 * 1000; // a rest that no test waits out
std::filesystem::path native(const QString& path) { return directory_scan::nativePath(path); }

struct Viewer {
    std::unique_ptr<ViewerController> viewer;
    explicit Viewer(const Place& place) {
        const cloud_test::HookScope scope(place.hooks);
        viewer = std::make_unique<ViewerController>();
        viewer->setBoundaryMode("stop");
    }
    ViewerController* operator->() const { return viewer.get(); }
    bool shows(const Place& place, int photo) const {
        return QTest::qWaitFor([&] { return viewer->isCurrentImage(place.path(photo)) && viewer->imageReady() && !viewer->loading() && !viewer->navigating(); }, kWait);
    }
    bool offers(const Place& place, int photo) const { // it says that the photo is only online, and has no picture of another one
        return QTest::qWaitFor([&] { return viewer->isOpenPhoto(place.path(photo)) && !viewer->loading() && !viewer->imageReady() && viewer->status().contains("only online"); }, kWait);
    }
    QString now() const { return viewer->filePath().section('/', -1) + ": " + viewer->status(); }
};
#define VERIFY_SHOWS(viewer, place, photo) QVERIFY2((viewer).shows(place, photo), qPrintable((viewer).now()))
#define VERIFY_OFFERS(viewer, place, photo) QVERIFY2((viewer).offers(place, photo), qPrintable((viewer).now()))

// What the real worker says to these arguments: its first line, or all of them.
QList<QJsonObject> ask(const QStringList& arguments, bool all) {
    QProcess process; process.start(cloud_test::realDecoder(), arguments);
    QList<QJsonObject> said; QByteArray text;
    QDeadlineTimer limit(kWait);
    while (!limit.hasExpired()) {
        const bool more = process.waitForReadyRead(200);
        text += process.readAllStandardOutput();
        for (auto end = text.indexOf('\n'); end >= 0; end = text.indexOf('\n')) { said << QJsonDocument::fromJson(text.left(end)).object(); text.remove(0, end + 1); }
        if ((!all && !said.isEmpty()) || (!more && process.state() == QProcess::NotRunning)) break;
    }
    process.kill(); process.waitForFinished(kWait);
    return said;
}
QString phase(const QList<QJsonObject>& said) { return said.isEmpty() ? "nothing" : said.last().value("phase").toString(); }

#ifdef Q_OS_WIN
// Any program may set this mark, and Windows then fetches nothing. The file stays an ordinary one.
bool setOffline(const QString& path, bool on) { return SetFileAttributesW(native(path).c_str(), on ? FILE_ATTRIBUTE_OFFLINE : FILE_ATTRIBUTE_NORMAL); }

struct Bin final : TrashBackend { // takes nothing away
    std::atomic<int>& calls;
    explicit Bin(std::atomic<int>& count) : calls(count) {}
    DeleteResult moveToTrash(const MutationTarget& target) override { ++calls; return {target.path, DeleteOutcome::Trashed, {}}; }
};

// An extended attribute, as the Linux subsystem and some backup programs add them. Returns the system's status, 0 when it is there.
quint32 addExtendedAttribute(const QString& path) {
    using SetEa = LONG(WINAPI*)(HANDLE, void*, void*, ULONG);
    const auto set = reinterpret_cast<SetEa>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtSetEaFile")));
    const HANDLE file = CreateFileW(native(path).c_str(), FILE_WRITE_EA | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (!set || file == INVALID_HANDLE_VALUE) { if (file != INVALID_HANDLE_VALUE) CloseHandle(file); return 1; }
    struct { ULONG next; UCHAR flags, nameLength; USHORT valueLength; char text[16]; } entry{0, 0, 9, 5, "GLANCELOT\0value"}; // FILE_FULL_EA_INFORMATION
    void* status[2]{}; // IO_STATUS_BLOCK
    const LONG result = set(file, status, &entry, ULONG(sizeof(entry)));
    CloseHandle(file);
    return quint32(result);
}

// A folder of the test's own that a sync program of the test manages. All of it is inside one marked folder, which is the same for
// every run (syncHome()). The program unregisters it when its input ends, also when this process dies. If the program itself is
// broken off, the next run finds the folder there and clears it.
struct SyncedFolder {
    QString home = cloud_test::syncHome(), run, root, problem;
    HANDLE inUse = INVALID_HANDLE_VALUE; // while it is open, no other run clears this one
    QTemporaryDir content; // what is "online"
    QProcess provider;
    QStringList said;
    static QString program() { return QCoreApplication::applicationDirPath() + "/cloud_files_provider.exe"; }
    explicit SyncedFolder(const QStringList& names) {
        if (home.isEmpty()) { problem = "no place for the folder"; return; }
        const QString marker = home + "/glancelot-test-folder";
        if (!QFileInfo(marker).isFile() && !QDir(home).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) { problem = "a folder of this name that isn't the test's"; return; }
        if (!QDir().mkpath(home) || !cloud_test::put(marker, "made by cloud_files_tests")) { problem = "no folder"; return; }
        clean();
        run = newRun(home); root = run + "/Photos";
        for (int i = 0; i < 10 && inUse == INVALID_HANDLE_VALUE; ++i) { // another run may clear the folder while it is empty
            QDir().mkpath(run);
            inUse = CreateFileW(native(run + "/in-use").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        }
        if (inUse == INVALID_HANDLE_VALUE || !QDir().mkpath(root)) { problem = "no folder"; return; }
        int seed = 0;
        if (!QDir(content.path()).mkpath("Album")) { problem = "no folder"; return; }
        for (const auto& name : names) {
            QImage image(name == "free.png" ? QSize(600, 400) : QSize(120, 90), QImage::Format_RGB32); image.fill(QColor::fromHsv(++seed * 30 % 360, 200, 200));
            if (name == "free.png") { // of a photo's size: Windows keeps a very small file in its own table, where it takes no room
                QRandomGenerator dice(1);
                for (int y = 0; y < image.height(); ++y) for (int x = 0; x < image.width(); ++x) image.setPixel(x, y, dice.generate() | 0xff000000u);
            }
            if (!image.save(content.filePath(name), "PNG")) { problem = "no photo"; return; }
        }
        provider.setProcessChannelMode(QProcess::MergedChannels);
        provider.start(program(), {QDir::toNativeSeparators(root), QDir::toNativeSeparators(content.path())});
        if (!until([&] { return !said.isEmpty(); })) { problem = "the provider says nothing"; return; }
        if (said.first() != "ready") problem = said.first();
    }
    ~SyncedFolder() {
        provider.closeWriteChannel();
        if (provider.state() != QProcess::NotRunning && !provider.waitForFinished(kSlow)) { qWarning("the provider did not end"); provider.kill(); provider.waitForFinished(kSlow); }
        leave();
        if (!home.isEmpty()) clean();
    }
    void leave() { if (inUse != INVALID_HANDLE_VALUE) CloseHandle(std::exchange(inUse, INVALID_HANDLE_VALUE)); }
    static QString newRun(const QString& home) { return home + "/run-" + QUuid::createUuid().toString(QUuid::WithoutBraces); }
    QString clean(const QStringList& identity = {}) const { return clear(home, identity); }
    static QString clear(const QString& home, const QStringList& identity = {}) { // what the program says
        QProcess process; process.start(program(), QStringList{"--clean", QDir::toNativeSeparators(home)} + identity);
        if (!process.waitForFinished(kSlow)) { process.kill(); process.waitForFinished(kSlow); return "it did not end"; }
        return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
    }
    bool until(const std::function<bool()>& done) {
        return QTest::qWaitFor([&] { while (provider.canReadLine()) said << QString::fromUtf8(provider.readLine()).trimmed(); return done(); }, kSlow);
    }
    bool tell(const QByteArray& text) { // "mode give", "mode hold", "mode offline" or "ping"; everything it has done before is in `said` then
        const QString over = "done"; const auto before = said.count(over);
        provider.write(text + '\n');
        return until([&] { return said.count(over) > before; });
    }
    QString path(const QString& name) const { return root + '/' + name; }
    QStringList fetched() { if (!tell("ping")) return {"the provider says nothing"}; return said.filter(QRegularExpression("^fetch ")); }
    QStringList fetched(const QString& name) { return fetched().filter("fetch " + name); }
};
#endif
}

class CloudFilesTests : public QObject {
    Q_OBJECT
#ifdef Q_OS_WIN
    std::unique_ptr<SyncedFolder> synced; // for all cases that need one; each has photos of its own
    QString syncRefused, syncBroken; // what came of the first download, if it isn't the content
    // Without a desktop, as over SSH, Windows lets a sync program register its folder and then refuses every download from it. So this
    // process reads one small file first. Without a desktop a refusal, or a folder that can't be made, skips the cases. On a desktop both
    // are red, or a gate could pass without having downloaded anything. Anything else that goes wrong is a fault in either place.
    void readOne() {
        const QString name = "probe.png", path = synced->path(name);
        const auto wanted = cloud_test::contentsOf(synced->content.filePath(name));
        QByteArray bytes(64 * 1024, Qt::Uninitialized); DWORD read = 0, error = 0;
        const HANDLE file = CreateFileW(native(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) error = GetLastError();
        else { if (!ReadFile(file, bytes.data(), DWORD(bytes.size()), &read, nullptr)) error = GetLastError(); CloseHandle(file); }
        switch (error) {
        case 0: break;
        case ERROR_CLOUD_FILE_ACCESS_DENIED: case ERROR_CLOUD_FILE_REQUEST_CANCELED: case ERROR_CLOUD_FILE_REQUEST_ABORTED: case ERROR_ACCESS_DENIED: // as the worker's "refused"
            syncRefused = QString("SYNC-ROOT-REFUSED: Windows refuses to download from the test's own sync folder (error %1).").arg(error);
            return;
        default: syncBroken = QString("The test's sync program didn't bring the first file: error %1").arg(error); return;
        }
        if (wanted.isEmpty() || bytes.left(qsizetype(read)) != wanted) { syncBroken = "The first file from the test's sync program has other content"; return; }
        // The cases find the folder as if nobody had read in it.
        if (!QFile::remove(path) || !synced->tell("ping") || !synced->said.removeAll("fetch " + name)) syncBroken = "The first file couldn't be cleared away";
    }
    bool sync() {
        if (synced) return synced->problem.isEmpty();
        synced = std::make_unique<SyncedFolder>(QStringList{"probe.png", "browse1.png", "browse2.png", "browse3.png", "open.png", "stop.png", "fail.png", "copy.png", "move.png", "trash.png", "shell.png", "free.png", "Album/inside.png"});
        if (synced->problem.isEmpty()) readOne();
        return synced->problem.isEmpty();
    }
#define NEED_SYNC_ROOT do { \
    const QString without = sync() ? syncRefused : QString("SYNC-ROOT-MISSING: The test couldn't manage a folder as a sync program: " + synced->problem); \
    if (!without.isEmpty() && !hasDesktop()) QSKIP(qPrintable(without + " There is no desktop in this session. Run it on the desktop of the machine, as the gate does.")); \
    QVERIFY2(without.isEmpty(), qPrintable(without)); \
    QVERIFY2(syncBroken.isEmpty(), qPrintable(syncBroken)); \
} while (false)
#endif
private slots:
    void init() { OnlineFetch::restMs = 30; }
    void cleanupTestCase() {
#ifdef Q_OS_WIN
        synced.reset();
#endif
    }

    // ---- The rule
    void onlyNamesForSomethingElseAreLinks_data() {
        QTest::addColumn<quint32>("tag"); QTest::addColumn<bool>("link");
        QTest::newRow("symbolic link") << 0xA000000Cu << true;
        QTest::newRow("junction or mounted folder") << 0xA0000003u << true;
        QTest::newRow("link of the Linux subsystem") << 0xA000001Du << true;
        QTest::newRow("OneDrive, cloud") << 0x9000001Au << false;
        for (quint32 n = 1; n <= 0xF; ++n) QTest::newRow(qPrintable(QString("cloud %1").arg(n))) << (0x9000001Au | n << 12) << false;
        QTest::newRow("compressed by Windows (WOF)") << 0x80000017u << false;
        QTest::newRow("deduplicated") << 0x80000013u << false;
        QTest::newRow("archive (HSM)") << 0xC0000004u << false;
        QTest::newRow("app alias") << 0x8000001Bu << false;
    }
    void onlyNamesForSomethingElseAreLinks() {
        QFETCH(quint32, tag); QFETCH(bool, link);
        QCOMPARE(detail::tagLeadsElsewhere(tag), link);
#ifdef Q_OS_WIN
        WIN32_FIND_DATAW entry{}; entry.dwReserved0 = tag;
        QVERIFY(!detail::leadsElsewhere(entry)); // without the attribute the field means nothing
        entry.dwFileAttributes = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS;
        QCOMPARE(detail::leadsElsewhere(entry), link);
#endif
    }
    void onlyRecallMarksMeanOnline() {
#ifdef Q_OS_WIN
        for (const DWORD mark : {FILE_ATTRIBUTE_OFFLINE, FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS}) QVERIFY(detail::contentIsRemote(mark | FILE_ATTRIBUTE_ARCHIVE));
        // What somebody wants for a file ("always keep on this device", "free up space") isn't where its content is. Extended attributes
        // have the same bit as FILE_ATTRIBUTE_RECALL_ON_OPEN.
        for (const DWORD other : {FILE_ATTRIBUTE_EA, FILE_ATTRIBUTE_PINNED, FILE_ATTRIBUTE_UNPINNED, FILE_ATTRIBUTE_REPARSE_POINT, FILE_ATTRIBUTE_SPARSE_FILE, FILE_ATTRIBUTE_COMPRESSED, FILE_ATTRIBUTE_ARCHIVE}) QVERIFY(!detail::contentIsRemote(other));
        QVERIFY(detail::showOnlineOnlyFiles()); // this Windows knows the call
#else
        QTemporaryDir dir; const auto file = dir.filePath("a.jpg"); QVERIFY(cloud_test::put(file, "a"));
        QVERIFY(!detail::isOnlineOnly(native(file)) && !detail::isLink(native(file)));
        QVERIFY(QFile::link(file, dir.filePath("b.jpg")) && detail::isLink(native(dir.filePath("b.jpg"))));
#endif
    }

    // ---- The worker
    void theWorkerFetches() {
        QTemporaryDir dir; const auto file = dir.filePath("big.bin");
        QVERIFY(cloud_test::put(file, QByteArray(3'000'000, 'x')));
        const auto said = ask({"--fetch", file}, true);
        QCOMPARE(phase(said), QString("fetched")); QVERIFY(said.size() >= 2); QCOMPARE(said.last().value("kept").toString(), QString()); // it has no mark
        QCOMPARE(said.first().value("phase").toString(), QString("fetching")); QCOMPARE(said.first().value("total").toInteger(), qint64(3'000'000));
        QCOMPARE(said.first().value("protocol").toInt(), detail::kDecodeProtocolVersion);
        const auto gone = ask({"--fetch", dir.filePath("gone.bin")}, true);
        QCOMPARE(phase(gone), QString("error")); QCOMPARE(gone.last().value("reason").toString(), QString("other"));
        QCOMPARE(phase(ask({"--fetch", "gone.bin"}, true)), QString("error")); // not a whole path
    }
    void theWorkerKnowsTheWord() {
        const Place place(1);
        QCOMPARE(phase(ask({place.path(1)}, false)), QString("probe"));
        QCOMPARE(phase(ask({"--opened", "1:2", place.path(1)}, false)), QString("probe"));
        QCOMPARE(phase(ask({"--opened", "1:2", "--tier", "fit", "--edge", "1024", place.path(1)}, false)), QString("probe"));
        QCOMPARE(phase(ask({"--opened", "1:2", "--opened", "1:2", place.path(1)}, false)), QString("error"));
        QCOMPARE(phase(ask({"--opened", place.path(1)}, false)), QString("error"));
        using detail::DecodeClient;
        DecodeClient::Request request{"/p.png", 1, JobPriority::Foreground}; request.leadingArguments = {"--first"};
        QCOMPARE(DecodeClient::workerArguments(request), (QStringList{"--first", "/p.png"}));
        detail::OpenedOnline::add("/p.png", "7:8");
        QCOMPARE(DecodeClient::workerArguments(request), (QStringList{"--first", "--opened", "7:8", "/p.png"}));
        request.tier = DecodeTier::Preview;
        QCOMPARE(DecodeClient::workerArguments(request), (QStringList{"--first", "--opened", "7:8", "--tier", "preview", "/p.png"}));
    }

    // ---- The viewer
    void passingPhotosDownloadsNothing() {
        Place place(6); for (int i = 2; i <= 6; ++i) place.away(i);
        Viewer viewer(place); viewer->open(place.path(1)); VERIFY_SHOWS(viewer, place, 1);
        QTRY_COMPARE_WITH_TIMEOUT(viewer->fileCount(), 6, kWait);
        OnlineFetch::restMs = kNever;
        for (int i = 2; i <= 5; ++i) {
            viewer->next();
            QTRY_VERIFY_WITH_TIMEOUT(viewer->isOpenPhoto(place.path(i)) && place.refused(i), kWait);
            QVERIFY2(viewer->loading(), qPrintable(viewer.now())); // it waits to see whether the person stays
            QCOMPARE(place.fetches(), QStringList());
        }
        OnlineFetch::restMs = 30;
        viewer->next(); VERIFY_SHOWS(viewer, place, 6);
        QCOMPARE(place.fetches(), QStringList{"p6.png"});
        viewer->previous(); VERIFY_SHOWS(viewer, place, 5);
        QCOMPARE(place.fetches(), (QStringList{"p6.png", "p5.png"}));
    }
    void openingDownloadsAtOnce() {
        Place place(2); place.away(2);
        Viewer viewer(place); OnlineFetch::restMs = kNever;
        viewer->open(place.path(2)); VERIFY_SHOWS(viewer, place, 2);
        QCOMPARE(place.fetches(), QStringList{"p2.png"});
        QCOMPARE(viewer->image().width(), 66);
        viewer->open(place.path(1)); VERIFY_SHOWS(viewer, place, 1); // and one that is here needs none
        QCOMPARE(place.fetches(), QStringList{"p2.png"});
    }
    void whatTheAppOpensIsOnlyOffered_data() {
        QTest::addColumn<QString>("way");
        QTest::newRow("a folder") << "folder"; QTest::newRow("a folder from the tree") << "tree"; QTest::newRow("a cursor that the app has placed") << "preview";
        QTest::newRow("the photo from last time") << "restore"; QTest::newRow("after a delete") << "delete";
    }
    void whatTheAppOpensIsOnlyOffered() {
        QFETCH(QString, way);
        Place place(3); place.away(2);
        if (way == "folder" || way == "tree") place.away(1);
        const int photo = way == "folder" || way == "tree" ? 1 : 2;
        if (way == "restore") {
            QVERIFY(QFile::remove(place.control.filePath("p2.png.online")));
            Viewer before(place); before->setWindowSlot(9); before->open(place.path(2)); VERIFY_SHOWS(before, place, 2);
            before->flushWindowPosition(); place.away(2);
        }
        Viewer viewer(place); OnlineFetch::restMs = 0; // nothing waits for a rest here
        QStringList heard; connect(viewer.viewer.get(), &ViewerController::viewCommand, this, [&](const QString& id) { heard << id; });
        if (way == "folder") viewer->navigateDirectory(place.media.path());
        else if (way == "tree") viewer->openFolder(place.media.path());
        else if (way == "preview") viewer->preview(place.path(2), false);
        else if (way == "restore") { viewer->setWindowSlot(9); viewer->restoreWindow(); }
        else {
            viewer->open(place.path(1)); VERIFY_SHOWS(viewer, place, 1);
            QVERIFY(place.media.isValid() && QFileInfo(place.path(1)).absolutePath() == QFileInfo(place.media.path()).absoluteFilePath() && QFile::remove(place.path(1)));
            viewer->reconcileRemovedPaths({place.path(1)});
        }
        VERIFY_OFFERS(viewer, place, photo);
        QVERIFY(heard.contains("open-failed")); QVERIFY(viewer->image().isNull());
        QVERIFY2(viewer->status().contains("F5"), qPrintable(viewer.now())); // it says how
        QCOMPARE(place.fetches(), QStringList());
        // And that is all a person has to do.
        viewer->trigger(way == "folder" ? "refresh" : "download-photo");
        VERIFY_SHOWS(viewer, place, photo);
        QCOMPARE(place.fetches(), QStringList{place.name(photo)});
    }
    // For a photo that is here preview() is open(), whoever put the cursor there.
    void aPreviewOfALocalPhotoIsAnOpen_data() {
        QTest::addColumn<bool>("wanted"); QTest::addColumn<int>("photo");
        QTest::newRow("another photo, chosen") << true << 2; QTest::newRow("another photo, placed") << false << 2;
        QTest::newRow("the shown photo, chosen") << true << 1; QTest::newRow("the shown photo, placed") << false << 1;
    }
    void aPreviewOfALocalPhotoIsAnOpen() {
        QFETCH(bool, wanted); QFETCH(int, photo);
        const auto run = [&](bool preview) -> QStringList {
            Place place(3); Viewer viewer(place); QStringList said;
            viewer->open(place.path(1));
            if (!viewer.shows(place, 1) || !QTest::qWaitFor([&] { return viewer->fileCount() == 3; }, kWait)) return {"not ready: " + viewer.now()};
            connect(viewer.viewer.get(), &ViewerController::viewCommand, this, [&](const QString& id) { said << "command " + id; });
            connect(viewer.viewer.get(), &ViewerController::photoOpened, this, [&](const QString& path, bool automatic) { said << QString("opened %1 %2").arg(QFileInfo(path).fileName()).arg(int(automatic)); });
            if (preview) viewer->preview(place.path(photo), wanted); else viewer->open(place.path(photo));
            said << QString("at once: %1 %2 %3").arg(viewer.now()).arg(int(viewer->loading())).arg(int(viewer->imageReady()));
            if (!viewer.shows(place, photo)) return {"not shown: " + viewer.now()};
            said << QString("then: %1 %2 of %3").arg(viewer->image().width()).arg(viewer->currentIndex()).arg(viewer->fileCount()) << place.fetches();
            return said;
        };
        const auto opened = run(false); QVERIFY2(opened.size() >= 3, qPrintable(opened.join('\n')));
        QCOMPARE(run(true), opened);
    }
    void aCursorThatRestsDownloads() {
        Place place(3); place.away(2); place.away(3);
        Viewer viewer(place); viewer->open(place.path(1)); VERIFY_SHOWS(viewer, place, 1);
        viewer->preview(place.path(2), true); VERIFY_SHOWS(viewer, place, 2);
        // The app shows a photo, and the person chooses it before the worker has answered.
        viewer->preview(place.path(3), false); viewer->trigger("download-photo"); VERIFY_SHOWS(viewer, place, 3);
        QCOMPARE(place.fetches(), (QStringList{"p2.png", "p3.png"}));
        viewer->trigger("download-photo"); viewer->trigger("stop-download"); // nothing is left to do, and nothing happens
        VERIFY_SHOWS(viewer, place, 3); QCOMPARE(place.fetches().size(), 2);
    }
    // The cursor is put on the photo that is open and only offered. It isn't opened again: what is on screen about it stays. When a person
    // puts it there, the download begins at once, because they have seen the photo's place already.
    void anOfferedPhotoIsNotOpenedAgain() {
        Place place(2); place.away(1); place.mode("connection");
        Viewer viewer(place); viewer->open(place.path(1)); VERIFY_OFFERS(viewer, place, 1);
        QTRY_VERIFY2_WITH_TIMEOUT(!viewer->navigating() && viewer->fileCount() == 2, qPrintable(viewer.now()), kWait);
        QVERIFY(viewer->isOpenPhoto(place.path(1)) && !viewer->isCurrentImage(place.path(1)) && !viewer->isOpenPhoto(place.path(2)) && !viewer->isOpenPhoto(QString()));
        int opened = 0; connect(viewer.viewer.get(), &ViewerController::photoOpened, this, [&] { ++opened; });
        OnlineFetch::restMs = kNever;
        viewer->preview(place.path(1), false);
        QVERIFY2(!viewer->loading() && viewer->status().contains("there is no connection"), qPrintable(viewer.now()));
        QCOMPARE(place.fetches().size(), 1);
        place.mode({}); viewer->preview(place.path(1), true); VERIFY_SHOWS(viewer, place, 1);
        QCOMPARE(place.fetches().size(), 2); QCOMPARE(opened, 0);
        QVERIFY(viewer->isOpenPhoto(place.path(1)) && viewer->isCurrentImage(place.path(1)));
    }
    void aDownloadCanBeStopped() {
        Place place(2); place.away(2); place.mode("hold");
        Viewer viewer(place);
        QStringList heard; connect(viewer.viewer.get(), &ViewerController::viewCommand, this, [&](const QString& id) { heard << id; });
        viewer->open(place.path(2));
        QTRY_VERIFY_WITH_TIMEOUT(viewer->status().contains("3 of 8 MB"), kWait);
        QVERIFY(viewer->status().contains("Esc")); QVERIFY(place.fetching()); QVERIFY(heard.contains("fetch-begins")); QVERIFY(viewer->loading());
        viewer->trigger("stop-download");
        QVERIFY2(!viewer->loading() && viewer->status().contains("stopped the download"), qPrintable(viewer.now())); // at once
        QTRY_VERIFY_WITH_TIMEOUT(!place.fetching(), kWait);
        place.mode({}); viewer->trigger("refresh");
        VERIFY_SHOWS(viewer, place, 2); QCOMPARE(place.fetches().size(), 2);
    }
    void aStepEndsTheDownload() {
        Place place(2); place.away(2); place.mode("hold");
        Viewer viewer(place); viewer->open(place.path(2));
        QTRY_VERIFY_WITH_TIMEOUT(place.fetching() && viewer->fileCount() == 2 && !viewer->navigating(), kWait);
        viewer->previous(); VERIFY_SHOWS(viewer, place, 1);
        QTRY_VERIFY_WITH_TIMEOUT(!place.fetching(), kWait);
        QVERIFY(!viewer->status().contains("ownload")); QCOMPARE(place.fetches().size(), 1);
    }
    void aFailureSaysWhatHelps_data() {
        QTest::addColumn<QByteArray>("reason"); QTest::addColumn<QString>("says");
        QTest::newRow("no connection") << QByteArray("connection") << "there is no connection";
        QTest::newRow("sync program") << QByteArray("program") << "isn't running";
        QTest::newRow("account") << QByteArray("account") << "isn't signed in";
        QTest::newRow("too long") << QByteArray("time") << "took too long";
        QTest::newRow("refused") << QByteArray("refused") << "wasn't allowed";
        QTest::newRow("space") << QByteArray("space") << "enough free space";
        QTest::newRow("anything else") << QByteArray("other") << "couldn't be downloaded";
        QTest::newRow("a reason from another version") << QByteArray("tides") << "couldn't be downloaded";
    }
    void aFailureSaysWhatHelps() {
        QFETCH(QByteArray, reason); QFETCH(QString, says);
        Place place(1); place.away(1); place.mode(reason);
        Viewer viewer(place); viewer->open(place.path(1));
        VERIFY_OFFERS(viewer, place, 1);
        QVERIFY2(viewer->status().contains(says) && viewer->status().contains("try again"), qPrintable(viewer.now()));
        QVERIFY(viewer->recovery()->property("retryHelps").toBool()); // which is a button
        QCOMPARE(place.fetches().size(), 1); // it isn't tried again by itself
        place.mode({}); viewer->trigger("refresh"); VERIFY_SHOWS(viewer, place, 1);
    }
    // Something about the photo changes on disk afterwards, and it is opened again by itself. What went wrong is still true.
    void aLateChangeKeepsTheReason_data() { QTest::addColumn<QByteArray>("mode"); QTest::addColumn<QString>("says"); QTest::newRow("failed") << QByteArray("connection") << "there is no connection"; QTest::newRow("stopped") << QByteArray("hold") << "stopped the download"; }
    void aLateChangeKeepsTheReason() {
        QFETCH(QByteArray, mode); QFETCH(QString, says);
        Place place(2); place.away(1); place.mode(mode);
        Viewer viewer(place); viewer->open(place.path(1));
        if (mode == "hold") { QTRY_VERIFY_WITH_TIMEOUT(place.fetching() && !viewer->navigating(), kWait); viewer->trigger("stop-download"); }
        QTRY_VERIFY2_WITH_TIMEOUT(!viewer->loading() && viewer->status().contains(says) && viewer->fileCount() == 2, qPrintable(viewer.now()), kWait);
        const int before = place.refusals(1);
        QVERIFY(QFile::setPermissions(place.path(1), QFile::ReadOwner | QFile::ReadUser));
        const auto restore = qScopeGuard([&] { QFile::setPermissions(place.path(1), QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser); });
        QTRY_VERIFY_WITH_TIMEOUT(place.refusals(1) > before && place.refused(1), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(!viewer->loading(), qPrintable(viewer.now()), kWait);
        QVERIFY2(viewer->status().contains(says), qPrintable(viewer.now())); QCOMPARE(place.fetches().size(), 1);
        // It belongs to that photo and that download only.
        viewer->open(place.path(2)); VERIFY_SHOWS(viewer, place, 2);
        viewer->preview(place.path(1), false); VERIFY_OFFERS(viewer, place, 1);
        QVERIFY2(!viewer->status().contains(says), qPrintable(viewer.now()));
    }
    // Some sync programs leave the mark on a file that they have downloaded.
    void whatWasOpenedCountsAsHere() {
        Place place(2); place.away(1); QVERIFY(cloud_test::put(place.control.filePath("keeps"), "1"));
        detail::contentHookForTesting = [](const std::filesystem::path& file) { return file.filename() == std::filesystem::path("p1.png") ? std::optional(detail::Content::Online) : std::nullopt; };
        const auto restore = qScopeGuard([] { detail::contentHookForTesting = nullptr; });
        { Viewer viewer(place); viewer->open(place.path(1)); VERIFY_SHOWS(viewer, place, 1); }
        QCOMPARE(place.fetches(), QStringList{"p1.png"});
        Viewer later(place); later->open(place.path(2)); VERIFY_SHOWS(later, place, 2); // it has nothing in its memory
        later->preview(place.path(1), false); VERIFY_SHOWS(later, place, 1); QCOMPARE(place.fetches(), QStringList{"p1.png"});
        // Another version of the file is another content.
        later->open(place.path(2)); VERIFY_SHOWS(later, place, 2);
        QImage other(QSize(300, 200), QImage::Format_RGB32); other.fill(Qt::red); QVERIFY(other.save(place.path(1)));
        later->preview(place.path(1), false); VERIFY_OFFERS(later, place, 1);
        later->open(place.path(1)); VERIFY_SHOWS(later, place, 1); QCOMPARE(later->image().width(), 300); QCOMPARE(place.fetches().size(), 2);
        // When its mark goes, it is a file like any other, and nothing is remembered of it.
        QCOMPARE(detail::OpenedOnline::version(place.path(1)), cloud_test::versionOf(place.path(1)));
        detail::contentHookForTesting = nullptr; (void)detail::readMetadata(place.path(1), {});
        QCOMPARE(detail::OpenedOnline::version(place.path(1)), QString());
    }
    void aShownPhotoStaysWhenItsContentLeaves() {
        Place place(1); Viewer viewer(place); viewer->open(place.path(1)); VERIFY_SHOWS(viewer, place, 1);
        place.away(1);
        // As when a sync program frees up space: neither the size nor the time of the photo changes.
        QVERIFY(QFile::setPermissions(place.path(1), QFile::ReadOwner | QFile::ReadUser));
        const auto restore = qScopeGuard([&] { QFile::setPermissions(place.path(1), QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser); });
        QTRY_VERIFY_WITH_TIMEOUT(place.refused(1), kWait);
        VERIFY_SHOWS(viewer, place, 1);
        QVERIFY(!viewer->image().isNull()); QVERIFY2(!viewer->status().contains("online"), qPrintable(viewer.now()));
        QCOMPARE(place.fetches(), QStringList());
    }
    void aShownPhotoStaysWhenItsNewVersionIsOnline() {
        Place place(1); Viewer viewer(place); viewer->open(place.path(1)); VERIFY_SHOWS(viewer, place, 1);
        place.away(1);
        QImage other(QSize(300, 200), QImage::Format_RGB32); other.fill(Qt::red); QVERIFY(other.save(place.path(1)));
        QTRY_VERIFY2_WITH_TIMEOUT(viewer->status().contains("changed on disk") && viewer->status().contains("only online"), qPrintable(viewer.now()), kWait);
        QCOMPARE(viewer->image().width(), 65); QCOMPARE(place.fetches(), QStringList());
        viewer->trigger("refresh");
        QTRY_COMPARE_WITH_TIMEOUT(viewer->image().width(), 300, kWait); QCOMPARE(place.fetches(), QStringList{"p1.png"});
    }

    // The viewer reads one photo ahead: the first one of the next folder, when steps go on into it.
    void theViewerLooksAheadOnlyAtPhotosThatAreHere() {
        Place place(2); QDir media(place.media.path()); QVERIFY(media.mkdir("next")); // the second photo is here, and isn't read ahead either
        QImage image(QSize(65, 48), QImage::Format_RGB32); image.fill(Qt::green); QVERIFY(image.save(media.filePath("next/n1.png")));
        place.hooks.decoderProgram.clear(); place.hooks.decoderArguments.clear();
        int looked = 0; bool looking = false;
        place.hooks.lookaheadState = [&](int busy, int waiting) { looked += looking && !busy; looking = busy || waiting; };
        detail::contentHookForTesting = [](const std::filesystem::path& file) { return file.filename() == std::filesystem::path("n1.png") ? std::optional(detail::Content::Online) : std::nullopt; };
        const auto restore = qScopeGuard([] { detail::contentHookForTesting = nullptr; });
        Viewer viewer(place); viewer->setBoundaryMode("continue");
        viewer->open(place.path(1)); VERIFY_SHOWS(viewer, place, 1);
        QTRY_VERIFY_WITH_TIMEOUT(looked > 0 && !looking, kWait);
        // The look ends right before a worker starts, and the worker is heard of a moment later.
        QTest::qWait(300); // sleep-ok: nothing may come now
        QCOMPARE(place.of("prefetch"), QStringList());
        detail::contentHookForTesting = nullptr;       // now it is here
        viewer->trigger("refresh");
        QTRY_VERIFY_WITH_TIMEOUT(!place.of("prefetch").isEmpty(), kWait);
        auto ahead = place.of("prefetch"); ahead.removeAll("n1.png"); // a second look may have started over
        QCOMPARE(ahead, QStringList());
        QCOMPARE(place.fetches(), QStringList());
    }

#ifdef Q_OS_WIN
    // ---- Files that Windows marks as not being here
    void markedFilesAreListedAndNotRead() {
        const Place place(3); QVERIFY(setOffline(place.path(2), true));
        QVERIFY(detail::isOnlineOnly(native(place.path(2))) && !detail::isOnlineOnly(native(place.path(1))) && !detail::isLink(native(place.path(2))));
        const auto refused = ask({place.path(2)}, true);
        QCOMPARE(phase(refused), QString("error")); QCOMPARE(refused.last().value("error").toString(), QString(detail::kOnlineOnly));
        QCOMPARE(phase(ask({"--animation", place.path(2)}, true)), QString("error"));
        QCOMPARE(phase(ask({"--opened", cloud_test::versionOf(place.path(2)), place.path(2)}, false)), QString("probe"));
        QCOMPARE(phase(ask({"--opened", "1:2", place.path(2)}, true)), QString("error")); // another version of it
        // Steps go over it, and the grid has it with its name, size and time.
        Navigator steps; std::error_code error;
        QVERIFY(steps.open(native(place.path(1)), error)); QCOMPARE(int(steps.snapshot().files.size()), 3);
        QVERIFY(steps.step(1).value_or(std::filesystem::path()).filename() == std::filesystem::path("p2.png"));
        Navigator straight; QVERIFY(straight.open(native(place.path(2)), error));
        DirectoryEntryModel grid; grid.setSort("name", false); grid.setActive(true); grid.setDirectory(place.media.path());
        QTRY_VERIFY_WITH_TIMEOUT(grid.count() == 3 && !grid.loading() && !grid.arriving(), kWait);
        const int role = grid.roleNames().key("onlineOnly"); QVERIFY(role > 0);
        for (int row = 0; row < 3; ++row) {
            QCOMPARE(grid.data(grid.index(row), role).toBool(), row == 1); QCOMPARE(grid.kindAt(row), QString("image"));
            QVERIFY(!grid.data(grid.index(row), DirectoryEntryModel::LinkRole).toBool());
            QCOMPARE(grid.data(grid.index(row), DirectoryEntryModel::SizeRole).toLongLong(), QFileInfo(place.path(row + 1)).size());
        }
        // The grid hears it when the content has come.
        QSignalSpy changed(&grid, &QAbstractItemModel::dataChanged);
        QVERIFY(setOffline(place.path(2), false)); grid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!grid.data(grid.index(1), role).toBool(), kWait);
        QVERIFY(std::any_of(changed.begin(), changed.end(), [&](const auto& signal) { const auto roles = signal[2].template value<QList<int>>(); return roles.isEmpty() || roles.contains(role); }));
    }
    // Everything that reads a photo without a person's wish for it, with the real worker. The same file without the mark is read.
    void nobodyReadsAMarkedFile_data() {
        QTest::addColumn<QString>("who");
        for (const char* who : {"preview tile", "details", "look-ahead", "look-ahead of a RAW preview", "comparison", "comparison in full"}) QTest::newRow(who) << who;
    }
    void nobodyReadsAMarkedFile() {
        QFETCH(QString, who);
        const QTemporaryDir dir; const QString photo = dir.filePath("p1.png");
        QImage image(QSize(65, 48), QImage::Format_RGB32); image.fill(Qt::green); image.setText("Title", "Boat"); QVERIFY(image.save(photo));
        const auto reads = [&]() -> QString { // "yes", or why not
            if (who == "details") { // read by the viewer itself, by the same rule
                const auto record = detail::readMetadata(photo, {});
                return record.fileSize != QFileInfo(photo).size() ? "no size" : record.iptcTitle == "Boat" ? "yes" : QString(detail::kOnlineOnly);
            }
            QString said;
            if (who == "preview tile") {
                ThumbnailService thumbnails(cloud_test::realDecoder());
                connect(&thumbnails, &ThumbnailService::ready, this, [&] { said = "yes"; });
                connect(&thumbnails, &ThumbnailService::failed, this, [&](quint64, const QString& message) { said = message; });
                if (!thumbnails.request(photo, 64, thumbnails.epoch())) return "not taken";
                if (!QTest::qWaitFor([&] { return !said.isEmpty(); }, kWait)) return "no answer";
                thumbnails.shutdown();
                return said;
            }
            using detail::DecodeClient;
            QObject owner; DecodeClient client(&owner, [] { return quint64(1); });
            // As the look-ahead and the comparison (C3) ask: neither says that somebody waited for the content.
            DecodeClient::Request request{photo, 1, who.startsWith("look-ahead") ? JobPriority::Prefetch : JobPriority::Foreground};
            request.program = cloud_test::realDecoder();
            if (who.endsWith("RAW preview")) request.tier = DecodeTier::Preview;
            else if (who == "comparison") { request.tier = DecodeTier::Fit; request.edge = 1024; }
            DecodeClient::Handlers handlers;
            handlers.raiseToFull = [](const DecodeClient::Probe&) { return true; };
            handlers.fits = [](const DecodeClient::Need&, quint64) { return true; };
            handlers.failed = [&](detail::DecodeFailure, const QString& message) { said = message; client.cancel(); };
            handlers.timedOut = [&] { said = "too late"; client.cancel(); };
            handlers.exited = [&](int, QProcess::ExitStatus) { said = "ended"; };
            handlers.decoded = [&](DecodeClient::Result) { said = "yes"; client.cancel(); };
            client.start(std::move(request), std::move(handlers));
            return QTest::qWaitFor([&] { return !said.isEmpty(); }, kWait) ? said : QString("no answer");
        };
        QVERIFY(setOffline(photo, true)); QCOMPARE(reads(), QString(detail::kOnlineOnly));
        QVERIFY(setOffline(photo, false));
        QCOMPARE(reads(), who.endsWith("RAW preview") ? QString("This file has no preview to decode.") : QString("yes")); // it got as far as the format
    }
    void extendedAttributesDoNotMeanOnline() {
        const Place place(1);
        const auto status = addExtendedAttribute(place.path(1));
        if (status == 0xC000004Fu) QSKIP("This drive has no extended attributes"); // STATUS_EAS_NOT_SUPPORTED
        QVERIFY2(status == 0, qPrintable(QString("0x%1").arg(status, 0, 16)));
        QVERIFY(detail::contentOf(native(place.path(1))) == detail::Content::Here);
        QCOMPARE(phase(ask({place.path(1)}, false)), QString("probe"));
    }
    // If Windows can't say where the content is, the Recycle Bin isn't asked. The targets are of another file, so that the shell would
    // be refused them too.
    void aFileThatCannotBeCheckedStays() {
        const Place place(2); std::error_code error;
        auto target = snapshotTarget(native(place.path(2)), error); QVERIFY(target.has_value() && !error);
        target->path = native(place.path(1));
        detail::contentHookForTesting = [](const std::filesystem::path&) { return std::optional(detail::Content::Unknown); };
        const auto restore = qScopeGuard([] { detail::contentHookForTesting = nullptr; });
        const auto bin = platform_trash::make();
        const auto kept = bin->moveToTrash(*target);
        QVERIFY(kept.outcome == DeleteOutcome::Failed); QVERIFY2(QString::fromStdString(kept.message).contains("couldn't tell"), kept.message.c_str());
        QVERIFY(QFileInfo::exists(place.path(1)));
        target->path = native(place.path(3)); // there is none
        QVERIFY(bin->moveToTrash(*target).outcome == DeleteOutcome::Missing);
    }
    void aMarkThatStaysDoesNotKeepAPhotoAway() { // an archive's files can keep it
        Place place(1);
        QImage image(QSize(65, 48), QImage::Format_RGB32); image.fill(Qt::green); image.setText("Title", "Boat"); QVERIFY(image.save(place.path(1)));
        QVERIFY(setOffline(place.path(1), true));
        const auto title = [&] { return detail::readMetadata(place.path(1), {}).iptcTitle; };
        const std::atomic<bool> stop{false};
        const auto stream = [&] { detail::AnimationDecoder decoder(place.path(1), stop); return decoder.open().has_value(); }; // for the other pictures in the file
        QCOMPARE(title(), QString()); QVERIFY(!stream());
        place.hooks.decoderProgram.clear(); place.hooks.decoderArguments.clear(); // the real worker
        Viewer viewer(place); viewer->open(place.path(1)); VERIFY_SHOWS(viewer, place, 1);
        QCOMPARE(place.fetches(), QStringList{"p1.png"}); QVERIFY(detail::isOnlineOnly(native(place.path(1))));
        QCOMPARE(title(), QString("Boat")); QVERIFY(stream()); // the person has it, and everything about it
        ThumbnailService thumbnails(cloud_test::realDecoder()); QSignalSpy ready(&thumbnails, &ThumbnailService::ready);
        QVERIFY(thumbnails.request(place.path(1), 64, thumbnails.epoch())); QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait); thumbnails.shutdown();
        image.fill(Qt::red); image.setText("Title", "Another boat"); QVERIFY(image.save(place.path(1)) && setOffline(place.path(1), true)); // a new version
        QCOMPARE(title(), QString()); QVERIFY(!stream());
        // When the mark goes, the file is like any other, and when it comes back, the content has left.
        viewer->open(place.path(1));
        QTRY_COMPARE_WITH_TIMEOUT(title(), QString("Another boat"), kWait);
        VERIFY_SHOWS(viewer, place, 1);
        QVERIFY(setOffline(place.path(1), false)); QCOMPARE(title(), QString("Another boat"));
        QVERIFY(setOffline(place.path(1), true)); QCOMPARE(title(), QString()); QVERIFY(!stream());
    }

    // ---- A folder goes to the Recycle Bin only when everything in it is on this computer
    void aFolderIsLookedThroughBeforeItGoes_data() {
        QTest::addColumn<QString>("online"); QTest::addColumn<QString>("meanwhile"); QTest::addColumn<QString>("outcome"); QTest::addColumn<QString>("says");
        QTest::newRow("everything is here") << "" << "" << "trashed" << "";
        QTest::newRow("online at the top") << "z.png" << "" << "failed" << "“z.png” in it is only online";
        QTest::newRow("online deep down") << "deep/deeper/c.png" << "" << "failed" << "“deep\\deeper\\c.png” in it is only online";
        QTest::newRow("stopped") << "" << "stop" << "cancelled" << "";
        QTest::newRow("a part can't be read") << "" << "close" << "failed" << "not everything in it could be checked";
    }
    void aFolderIsLookedThroughBeforeItGoes() {
        QFETCH(QString, online); QFETCH(QString, meanwhile); QFETCH(QString, outcome); QFETCH(QString, says);
        const QTemporaryDir dir; const QDir album(dir.filePath("album")); QVERIFY(QDir().mkpath(album.filePath("deep/deeper")));
        const QStringList files{"a.png", "deep/b.png", "deep/deeper/c.png", "z.png"};
        for (const auto& file : files) QVERIFY(cloud_test::put(album.filePath(file), "1"));
        if (!online.isEmpty()) QVERIFY(setOffline(album.filePath(online), true));
        std::atomic<int> calls{0};
        FileOperationService service(std::make_unique<Bin>(calls));
        QSignalSpy ready(&service, &FileOperationService::planReady), finished(&service, &FileOperationService::finished);
        const auto id = service.plan({album.path()}, "folders");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, kWait);
        static QSemaphore came, go; // the look has come to the innermost folder, and may go on
        const auto restore = qScopeGuard([] { detail::folderHookForTesting = nullptr; });
        if (meanwhile == "stop") detail::folderHookForTesting = [](const std::filesystem::path& folder) { if (folder.filename() == L"deeper") { came.release(); (void)go.tryAcquire(1, kWait); } return false; };
        if (meanwhile == "close") detail::folderHookForTesting = [](const std::filesystem::path& folder) { return folder.filename() == L"deeper"; };
        QVERIFY(service.confirm(id));
        if (meanwhile == "stop") { const bool there = came.tryAcquire(1, kWait); service.cancel(id); go.release(); QVERIFY(there); }
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        const auto row = finished[0][1].toList().value(0).toMap(); const QString message = row["message"].toString();
        QVERIFY2(row["outcome"].toString() == outcome, qPrintable(row["outcome"].toString() + ": " + message));
        QVERIFY2(says.isEmpty() ? message.isEmpty() : message.startsWith(says), qPrintable(message));
        QCOMPARE(calls.load(), outcome == "trashed" ? 1 : 0); // otherwise the shell never hears of the folder
        for (const auto& file : files) QVERIFY(QFileInfo::exists(album.filePath(file)));
    }

    // ---- Files that a real sync program keeps online
    void browsingASyncedFolderDownloadsNothing() {
        NEED_SYNC_ROOT;
        const auto first = synced->path("browse1.png");
        QVERIFY(detail::isOnlineOnly(native(first))); QVERIFY(!detail::isLink(native(first)) && !detail::isLink(native(synced->root)));
        Navigator steps; std::error_code error;
        QVERIFY(steps.open(native(first), error)); QCOMPARE(int(steps.snapshot().files.size()), 11);
        for (int i = 0; i < 3; ++i) QVERIFY(steps.step(1).has_value());
        for (const auto& entry : listDirectory(native(synced->root), SortSpec{}).entries) { if (entry.kind == EntryKind::Folder) { QVERIFY(!entry.link); continue; } QVERIFY(!entry.link && entry.kind == EntryKind::Image); QVERIFY(entry.meta.remote); }
        ThumbnailService thumbnails(cloud_test::realDecoder()); QSignalSpy failed(&thumbnails, &ThumbnailService::failed);
        for (int i = 1; i <= 3; ++i) { const auto file = synced->path(QString("browse%1.png").arg(i)); QVERIFY(thumbnails.request(file, 64, thumbnails.epoch())); QVERIFY(detail::readMetadata(file, {}).fileSize > 0); }
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 3, kWait); thumbnails.shutdown();
        Place place(1); place.hooks.decoderProgram.clear(); place.hooks.decoderArguments.clear();
        Viewer viewer(place); OnlineFetch::restMs = 0;
        viewer->navigateDirectory(synced->root);
        QTRY_VERIFY2_WITH_TIMEOUT(viewer->isOpenPhoto(first) && !viewer->loading() && viewer->status().contains("only online"), qPrintable(viewer.now()), kWait);
        QCOMPARE(synced->fetched(), QStringList());
        // The same count sees a download when there is one.
        viewer->trigger("download-photo");
        QTRY_VERIFY2_WITH_TIMEOUT(viewer->imageReady() && !viewer->loading(), qPrintable(viewer.now()), kWait);
        QVERIFY(!synced->fetched("browse1.png").isEmpty()); QVERIFY(synced->fetched("browse2.png").isEmpty() && synced->fetched("browse3.png").isEmpty());
        QVERIFY(!detail::isOnlineOnly(native(first))); QCOMPARE(viewer->image().width(), 120);
    }
    void openingASyncedPhotoDownloadsIt() {
        NEED_SYNC_ROOT;
        Place place(1); place.hooks.decoderProgram.clear(); place.hooks.decoderArguments.clear();
        Viewer viewer(place); viewer->open(synced->path("open.png"));
        QTRY_VERIFY2_WITH_TIMEOUT(viewer->imageReady() && !viewer->loading(), qPrintable(viewer.now()), kWait);
        QCOMPARE(viewer->image().width(), 120); QVERIFY(!synced->fetched("open.png").isEmpty());
        QCOMPARE(detail::OpenedOnline::version(synced->path("open.png")), QString()); // it has lost its mark, so it isn't remembered
    }
    void aSyncedDownloadCanBeStopped() {
        NEED_SYNC_ROOT;
        Place place(1); place.hooks.decoderProgram.clear(); place.hooks.decoderArguments.clear();
        Viewer viewer(place); QVERIFY(synced->tell("mode hold"));
        const auto give = qScopeGuard([&] { synced->tell("mode give"); });
        viewer->open(synced->path("stop.png"));
        QVERIFY(synced->until([&] { return synced->said.contains("fetch stop.png"); }));
        HANDLE reader = nullptr; // the process that reads, asked by itself and not through QProcess
        for (const auto& start : place.starts) if (start.purpose == "fetch" && start.process && !reader) reader = OpenProcess(SYNCHRONIZE, FALSE, DWORD(start.process->processId()));
        QVERIFY(reader);
        const auto closeReader = qScopeGuard([&] { CloseHandle(reader); });
        QCOMPARE(WaitForSingleObject(reader, 0), DWORD(WAIT_TIMEOUT)); // it waits for the sync program
        viewer->trigger("stop-download");
        QVERIFY2(!viewer->loading() && viewer->status().contains("stopped the download"), qPrintable(viewer.now()));
        QTRY_VERIFY_WITH_TIMEOUT(!place.fetching(), kWait); // the worker ends, although the sync program gives nothing
        QCOMPARE(WaitForSingleObject(reader, 0), DWORD(WAIT_OBJECT_0));
        QVERIFY(!viewer->imageReady() && viewer->isOpenPhoto(synced->path("stop.png"))); // nothing was opened in its place
        // The sync program still holds that photo, and the next one doesn't wait for it.
        viewer->open(place.path(1)); VERIFY_SHOWS(viewer, place, 1);
        QVERIFY(detail::isOnlineOnly(native(synced->path("stop.png"))));
        // Windows doesn't promise to tell the sync program that nobody reads any more (CF_CALLBACK_TYPE_CANCEL_FETCH_DATA), so this only
        // reports it. Without that, the program may finish the download by itself.
        QVERIFY(synced->tell("ping"));
        qInfo("CANCEL-FETCH: Windows %s the sync program that the download was stopped", synced->said.contains("cancel stop.png") ? "has told" : "hasn't told");
    }
    void aSyncedDownloadThatFailsSaysWhy() {
        NEED_SYNC_ROOT;
        Place place(1); place.hooks.decoderProgram.clear(); place.hooks.decoderArguments.clear();
        Viewer viewer(place); QVERIFY(synced->tell("mode offline"));
        viewer->open(synced->path("fail.png"));
        QTRY_VERIFY2_WITH_TIMEOUT(!viewer->loading() && viewer->status().contains("there is no connection"), qPrintable(viewer.now()), kWait);
        QVERIFY(synced->tell("mode give")); viewer->trigger("refresh");
        QTRY_VERIFY2_WITH_TIMEOUT(viewer->imageReady() && !viewer->loading(), qPrintable(viewer.now()), kWait);
    }
    void copyingAndMovingASyncedPhotoReadsIt_data() { QTest::addColumn<QString>("name"); QTest::newRow("copy") << "copy.png"; QTest::newRow("move") << "move.png"; }
    void copyingAndMovingASyncedPhotoReadsIt() {
        NEED_SYNC_ROOT; QFETCH(QString, name);
        QTemporaryDir target; const auto source = synced->path(name); const auto bytes = cloud_test::contentsOf(synced->content.filePath(name));
        CopyMoveService service; QSignalSpy items(&service, &CopyMoveService::itemFinished), batch(&service, &CopyMoveService::batchFinished);
        service.enqueueTransfer({source}, target.path(), name == "move.png" ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, kWait);
        QVERIFY2(batch[0][1].toInt() == 1, qPrintable(items.isEmpty() ? "nothing" : items[0][3].toString()));
        QVERIFY(!bytes.isEmpty()); QCOMPARE(cloud_test::contentsOf(target.filePath(name)), bytes);
        QCOMPARE(QFileInfo::exists(source), name == "copy.png");
    }
    void aSyncedPhotoIsNotDeletedOutright() {
        NEED_SYNC_ROOT;
        const auto file = native(synced->path("trash.png")); std::error_code error;
        const auto target = snapshotTarget(file, error); QVERIFY(target.has_value() && !error);
        const auto result = platform_trash::make()->moveToTrash(*target);
        QVERIFY(result.outcome != DeleteOutcome::Trashed); QVERIFY(QString::fromStdString(result.message).contains("only online"));
        QVERIFY(QString::fromStdString(result.message).contains("Download it first")); // an .xmp file can't be opened
        QVERIFY(QFileInfo::exists(synced->path("trash.png"))); QVERIFY(synced->fetched("trash.png").isEmpty());
        if (!QFileInfo::exists(synced->path("Album/inside.png"))) QSKIP(qPrintable("The folder with such a file couldn't be made: " + synced->said.filter("Album: ").join(", ")));
        std::atomic<int> calls{0}; Bin bin(calls);
        const auto folder = executeDeletion(planDeletion({native(synced->path("Album"))}), bin); QCOMPARE(int(folder.size()), 1);
        QCOMPARE(QString::fromStdString(folder[0].message), QString(detail::kOnlineInside) + "inside.png"); QCOMPARE(calls.load(), 0);
        QVERIFY(synced->fetched("Album").isEmpty());
    }
    // A file that is freed up keeps its size and its time. What tells is the room that it takes on the drive.
    void aFreedFileIsAnotherVersion() {
        NEED_SYNC_ROOT;
        const auto file = synced->path("free.png"); const auto online = cloud_test::versionOf(file);
        {
            Place place(1); place.hooks.decoderProgram.clear(); place.hooks.decoderArguments.clear();
            Viewer viewer(place); viewer->open(file);
            QTRY_VERIFY2_WITH_TIMEOUT(viewer->imageReady() && !viewer->loading(), qPrintable(viewer.now()), kWait);
        }
        const auto here = cloud_test::versionOf(file);
        QVERIFY(synced->tell("free free.png"));
        if (!synced->said.contains("freed free.png")) QSKIP(qPrintable("The test's sync program couldn't free the file: " + synced->said.filter("not freed").join(", ")));
        const auto freed = cloud_test::versionOf(file);
        qInfo("ALLOCATED (size:time:room on the drive): online %s, downloaded %s, freed up %s", qPrintable(online), qPrintable(here), qPrintable(freed));
        QVERIFY(detail::isOnlineOnly(native(file))); QVERIFY(!here.isEmpty() && !freed.isEmpty());
        QVERIFY2(here != freed, "the room on the drive doesn't tell them apart");
        // So a file that was remembered isn't read behind the person's back.
        detail::OpenedOnline::add(file, here); const auto before = synced->fetched("free.png").size();
        QVERIFY(detail::readMetadata(file, {}).fileSize > 0); QCOMPARE(synced->fetched("free.png").size(), before);
        detail::OpenedOnline::forget(file);
    }
    // --clean needs no sync root for this. What a link leads to stays, and a folder that isn't a run's stays.
    void clearingFollowsNoLink_data() { QTest::addColumn<QString>("link"); QTest::newRow("the folder of the photos") << "Photos"; QTest::newRow("a folder in it") << "Photos/Album"; }
    void clearingFollowsNoLink() {
        QFETCH(QString, link);
        const QString home = cloud_test::syncHome(); QVERIFY(!home.isEmpty());
        const QString marker = home + "/glancelot-test-folder";
        if (!QFileInfo(marker).isFile() && !QDir(home).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) QSKIP("There is a folder of this name that isn't the test's");
        QVERIFY(QDir().mkpath(home) && cloud_test::put(marker, "made by cloud_files_tests"));
        const QTemporaryDir elsewhere; QVERIFY(elsewhere.isValid());
        for (const char* name : {"keep.png", "in-use"}) QVERIFY(cloud_test::put(elsewhere.filePath(name), "1"));
        const QString run = SyncedFolder::newRun(home), early = SyncedFolder::newRun(home), other = home + "/other-" + run.section('-', -1), alias = run + '/' + link;
        const auto tidy = qScopeGuard([&] { // each of these goes only if it is empty, or a link, which goes without what it leads to
            QFile::remove(run + "/in-use");
            for (const auto& folder : {alias, run + "/Photos", run, early, other}) RemoveDirectoryW(native(folder).c_str());
        });
        QVERIFY(QDir().mkpath(QFileInfo(alias).path()) && QDir().mkpath(early) && QDir().mkpath(other) && cloud_test::put(run + "/in-use", ""));
        QProcess make; make.start("cmd.exe", {"/c", "mklink", "/J", QDir::toNativeSeparators(alias), QDir::toNativeSeparators(elsewhere.path())});
        QVERIFY(make.waitForFinished(kWait) && make.exitCode() == 0); QVERIFY(detail::isLink(native(alias)));
        const auto said = SyncedFolder::clear(home);
        QVERIFY2(said.contains("there is a link in it"), qPrintable(said));
        for (const char* name : {"keep.png", "in-use"}) QVERIFY(QFileInfo::exists(elsewhere.filePath(name)));
        QVERIFY(QFileInfo::exists(run + "/in-use"));
        QVERIFY(!QFileInfo::exists(early)); QVERIFY(QFileInfo::exists(other)); // a run that broke off at its start, and a stranger's
    }
    // A run whose sync program was broken off leaves its folder registered. The next one clears it, and nothing that isn't the test's.
    void aBrokenOffRunIsClearedByTheNext() {
        NEED_SYNC_ROOT;
        SyncedFolder left({"left.png"}); QVERIFY2(left.problem.isEmpty(), qPrintable(left.problem));
        left.provider.kill(); QVERIFY(left.provider.waitForFinished(kWait));
        left.clean(); QVERIFY(QFileInfo::exists(left.path("left.png"))); // that run still goes on
        left.leave();
        left.clean({"somebody else"}); QVERIFY(QFileInfo::exists(left.path("left.png"))); // it has another identity
        QVERIFY(detail::isOnlineOnly(native(left.path("left.png"))));
        left.clean(); QVERIFY2(!QFileInfo::exists(left.run), qPrintable(QDir(left.run).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).join(", ")));
        QVERIFY(QFileInfo::exists(synced->path("browse2.png")) && synced->tell("ping")); // and this run's own is as it was
    }
    // It only reports, so that the refusal above can be judged. The shell may put both into the Recycle Bin of this machine.
    void whatTheShellDoesByItself() {
        if (!qEnvironmentVariableIsSet("GLANCELOT_TRASH_SMOKE")) QSKIP("Set GLANCELOT_TRASH_SMOKE=1 to ask the real Recycle Bin for generated files");
        NEED_SYNC_ROOT;
        (void)synced->fetched(); // and with it what the provider has said about the folder
        for (const QString name : {"shell.png", "Album"}) {
            const QString path = synced->path(name); QString answer = "it isn't there to be tried: " + synced->said.filter("Album: ").join(", ");
            if (QFileInfo::exists(name == "Album" ? path + "/inside.png" : path)) {
                QProcess shell; shell.start(QCoreApplication::applicationFilePath(), {"--shell-delete", path});
                if (shell.waitForFinished(60000)) answer = QString::fromUtf8(shell.readAllStandardOutput()).trimmed();
                else { shell.kill(); shell.waitForFinished(kWait); answer = "no answer in a minute, as when it asks somebody"; }
                answer += QFileInfo::exists(path) ? "; it is still in its folder" : "; it has left its folder";
                answer += synced->fetched(name).isEmpty() ? "; nothing was downloaded" : "; its content was downloaded";
            }
            qInfo("SHELL-ONLINE-ONLY: %s: %s", name == "Album" ? "a folder with such a file" : "a file", qPrintable(answer));
        }
    }
#endif
};
int main(int argc, char** argv) {
    CLOUD_WORKER(argc, argv);
    detail::showOnlineOnlyFiles(); // as both programs do
#ifdef Q_OS_WIN
    if (argc == 3 && qstrcmp(argv[1], "--shell-delete") == 0) { QCoreApplication app(argc, argv); return cloud_test::shellDelete(app.arguments().last()); }
#endif
    QGuiApplication app(argc, argv);
    CloudFilesTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "cloud_files_tests.moc"
