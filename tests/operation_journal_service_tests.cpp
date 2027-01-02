// B2-SLIM-B2: the file services recording into the operation journal (docs/contracts/OPERATION-JOURNAL.md, tests 14 to 22 and 24 to
// 27 of the B2-slim decision). Generated files and a fake trash only. The crash cases start this executable again as a child that
// ends itself in the middle of an operation, and then let a new journal reconcile what is left.
#include <QtTest>
#include <QMutex>
#include <QProcess>
#include <QTemporaryDir>
#include <atomic>
#include <csignal>
#include <filesystem>
#include <mutex>
#include <thread>
#include <utility>
#ifndef Q_OS_WIN
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "operation_journal_internal.hpp"   // first: it sets NOMINMAX before windows.h
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "mutation_journal.hpp"
#include "restart_report.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/file_operation_service.hpp"
#include "glancelot/mutation_service.hpp"
#include "../src/core/revalidation.hpp"

using namespace glancelot;
using namespace glancelot::journal;
using copy_safety::FaultPoint;
using cstest::entriesIn;
using cstest::writeBytes;
using journal::detail::Point;

namespace {
constexpr int kKilled = 97;
[[noreturn]] void die() {
#ifdef Q_OS_WIN
    TerminateProcess(GetCurrentProcess(), kKilled);
#else
    ::kill(::getpid(), SIGKILL);
#endif
    std::abort();
}
const QByteArray kSomebodyElses(3000, 's');         // as long as the photo whose name it takes
QByteArray bytesOf(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); }
const QString kNotice = QStringLiteral("Glancelot can't record this change, so it can't check it after a crash.");

// Moves items to a folder of its own and says where, so that nothing reaches the real trash.
struct FakeTrash final : TrashBackend {
    QString bin;
    std::function<void(int)> before;                 // the number of the item about to go, from 1
    std::map<QString, DeleteOutcome> refuse;         // by file name
    int calls{};
    explicit FakeTrash(QString folder) : bin(std::move(folder)) { QDir().mkpath(bin); }
    DeleteResult moveToTrash(const MutationTarget& target) override {
        const QString path = assets::detail::displayPath(target.path), name = QFileInfo(path).fileName();
        ++calls;
        if (before) before(calls);
        if (const auto it = refuse.find(name); it != refuse.end()) return {target.path, it->second, "refused"};
        const QString to = bin + "/" + name;
        return QFile::rename(path, to) ? DeleteResult{target.path, DeleteOutcome::Trashed, {}, to.toStdString()}
                                       : DeleteResult{target.path, DeleteOutcome::Failed, "couldn't move it", {}};
    }
};
struct Recorded { OperationSummary summary; std::vector<OperationJournal::ItemRecord> items; };
std::vector<Recorded> read(const OperationJournal& journal) {   // newest first
    std::vector<Recorded> all;
    for (const OperationSummary& s : journal.list(1000)) {
        Recorded r{s, {}};
        for (quint32 first = 0;;) {
            auto page = journal.items(s.id, first, kMaxIntentBatch, nullptr);
            if (page.empty()) break;
            first = page.back().intent.index + 1;
            for (auto& item : page) r.items.push_back(std::move(item));
        }
        all.push_back(std::move(r));
    }
    return all;
}
bool noIndex(const QString&) { return true; }
bool noIndexCore(const std::filesystem::path&) { return true; }

// A folder with photos, a journal beside it, and the services.
struct Rig {
    QTemporaryDir temp;
    std::shared_ptr<OperationJournal> journal;
    FakeTrash* trash{};
    QString journalDir() const { return temp.filePath("profile/journal"); }
    QString media() const { return temp.filePath("photos"); }
    QString file(const QString& name) const { return media() + "/" + name; }
    Rig() { QDir().mkpath(media()); }
    ~Rig() {
        mutation_journal::install(nullptr);
        journal::detail::setHookForTesting({});
        copy_safety::setFaultHookForTesting({});
        copy_safety::noFileIndexHookForTesting = nullptr;
        glancelot::detail::noFileIndexForTesting = nullptr;
        journal::detail::limits() = {};
    }
    void install() {                                 // as a start of the viewer does
        journal = OperationJournal::open(journalDir(), nullptr);
        mutation_journal::install(mutation_journal::adapt(journal, journalDir()));
    }
    QStringList photos(int count, int bytes = 2000) const {
        QStringList paths;
        for (int i = 0; i < count; ++i) {
            paths << file(QStringLiteral("p%1.jpg").arg(i, 3, 10, QLatin1Char('0')));
            writeBytes(paths.back(), cstest::makeData(bytes, quint32(i + 1)));
        }
        return paths;
    }
    std::unique_ptr<FileOperationService> deleter() {
        auto backend = std::make_unique<FakeTrash>(temp.filePath("bin"));
        trash = backend.get();
        return std::make_unique<FileOperationService>(std::move(backend));
    }
    // Runs this program as a child that ends in the middle of `what`. True when it really was killed.
    bool killed(const QStringList& args) const {
        QProcess p;
        p.start(QCoreApplication::applicationFilePath(), QStringList{"--serve", journalDir(), media()} + args);
        if (!p.waitForFinished(60000)) { p.kill(); return false; }
#ifdef Q_OS_WIN
        return p.exitCode() == kKilled;
#else
        return p.exitStatus() == QProcess::CrashExit;
#endif
    }
};
// A finished copy that was kept under its temporary name is read-only, which alone saves it from every sweep. Without that, only its
// record does.
bool isMarked(const QString& path) { return !(QFile::permissions(path) & QFile::WriteOwner); }
bool clearMark(const QString& path) { return QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner); }

QVariantMap planned(QSignalSpy& spy) { return spy.isEmpty() ? QVariantMap{} : spy.takeFirst().at(1).toMap(); }

// Plans, confirms and waits, and keeps what was reported by file name.
struct Transfer {
    QString to;
    CopyMoveService service;
    QHash<QString, QString> errors, warnings;
    int succeeded{}, failed{};
    explicit Transfer(const Rig& rig) : to(QDir::cleanPath(rig.temp.filePath("to"))) {
        QDir().mkpath(to);
        QObject::connect(&service, &CopyMoveService::itemFinished, &service, [this](const QString&, const QString& target, bool ok, const QString& message) {
            if (!message.isEmpty()) (ok ? warnings : errors).insert(QFileInfo(target).fileName(), message);
        });
    }
    bool run(const QStringList& files, CopyMoveService::TransferMode mode) {
        errors.clear(); warnings.clear();
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady), done(&service, &CopyMoveService::batchFinished);
        const quint64 id = service.planTransfer(files, to, mode, "file");
        if (!QTest::qWaitFor([&] { return !ready.isEmpty(); }, 20000)) return false;
        if (!service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth, false)) return false;
        if (!QTest::qWaitFor([&] { return !done.isEmpty(); }, 60000)) return false;
        succeeded = done.at(0).at(1).toInt(); failed = done.at(0).at(2).toInt();
        return QTest::qWaitFor([] { return copy_safety::sweepsPendingForTesting == 0; }, 20000);
    }
};

// A transfer that ends with a whole copy which has to stay, while the source isn't known to hold the same. `what` is what ends it. Only the
// first try to remove the copy is refused, so a later one would show. Before it ends, another file takes the source's name, except when the
// source is edited or can't be compared.
struct KeptCopy {
    bool anew = false;     // the other file is written under the name, not renamed to it: on many drives it gets the source's number then
    bool late = false;     // it comes only when the copy is about to be removed
    bool nameless = false; // the copy can't get any name
    bool flushed = false;  // the drive was asked to save the copy
    Rig rig;
    Transfer t{rig};
    QString source, said;
    QByteArray ours, inSource;
    QStringList there;
    bool run(const QString& what, bool move) {
        rig.install();
        source = rig.photos(1, 100000).at(0);
        ours = inSource = bytesOf(source);
        const QString copy = t.to + "/p000.jpg", folder = QDir(t.to).canonicalPath();
        const bool replaces = what != "edited" && what != "not compared";
        bool reached = false, refused = false, replaced = false; // used by the copying thread, read after it is done
        int looks = 0;
        const auto replace = [&] { // the source is closed by now, so Windows lets it go too
            std::error_code error;
            inSource = kSomebodyElses;
            if (anew) replaced = cstest::writeAnew(source, inSource);
            else {
                if (writeBytes(source + ".new", inSource)) std::filesystem::rename((source + ".new").toStdU16String(), source.toStdU16String(), error);
                replaced = !error;
            }
        };
#ifdef Q_OS_WIN
        HANDLE open = INVALID_HANDLE_VALUE;
        const auto closed = qScopeGuard([&] { if (open != INVALID_HANDLE_VALUE) CloseHandle(open); });
#endif
        const auto back = qScopeGuard([patience = copy_safety::patienceMs.load()] {
            copy_safety::setFaultHookForTesting({});
            copy_safety::forgetUnsavedFoldersForTesting();
            copy_safety::patienceMs = patience;
        });
        copy_safety::patienceMs = 50;
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64 at) {
            const auto stop = [&](bool here) { reached |= here; return here; };
            switch (point) {
            case FaultPoint::BeforeRename: return true;
            case FaultPoint::RemovePartial:
                if (late && !replaced) { replace(); return false; }
                return !std::exchange(refused, true);
            case FaultPoint::Place: return nameless;
            case FaultPoint::LastLook:
                if (what == "edited") {
                    QFile file(source);
                    stop(file.open(QIODevice::Append) && file.write("more") == 4);
                    inSource = ours + "more";
                }
                return stop(what == "not compared");
            case FaultPoint::AfterChunk:
                if (stop(what == "cancelled early" && at == ours.size())) t.service.cancel();
                return false;
            case FaultPoint::Sync:
                flushed = true;
                if (stop(what == "cancelled")) t.service.cancel();
                return stop(what == "contents");
            case FaultPoint::SyncFolder: return stop(what == "name" && QDir(path).canonicalPath() == folder);
#ifdef Q_OS_WIN
            case FaultPoint::RenameOpen: return what == "in use"; // so the copy is closed before it gets its name
            case FaultPoint::RenameClosed:
                if (what == "in use" && open == INVALID_HANDLE_VALUE) open = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
                stop(open != INVALID_HANDLE_VALUE);
                return false;
#endif
            case FaultPoint::ReadState:
                // Late for a copy that has its name: between the look that decides and the one right before it would go.
                if (replaces && reached && path == source && !replaced && (!late || (what == "name" && ++looks == 2))) replace();
                return what == "name" && !late && reached && path == copy; // it can't be looked at any more, so it isn't removed
            default: return false;
            }
        });
        if (!t.run({source}, move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy)) return false;
        said = t.errors.value("p000.jpg");
        there = entriesIn(t.to);
        return reached && replaced == replaces && t.succeeded == 0 && bytesOf(source) == inSource;
    }
};

// How long a drive takes to write and flush: a cost that every flush has, and the rate.
struct Drive { double cost, mbPerSecond; qint64 ms(qint64 bytes) const { return qRound64(cost + double(bytes) / (1 << 20) / mbPerSecond * 1000); } };

// Leftovers in the target folder, a day old, and a sweep that stops right before it removes the first one until it is told to go on. The state is
// shared with the sweep's thread, which can outlive this.
struct Sweeping {
    struct Gate { QSemaphore reached, go, copyReached, copyGo; std::atomic<bool> holdCopy{false}, slow{false}; };
    std::shared_ptr<Gate> gate = std::make_shared<Gate>();
    QString to;
    QStringList leftovers;
    explicit Sweeping(const Rig& rig, int count = 3) : to(rig.temp.filePath("to")) {
        QDir().mkpath(to);
        for (int i = 0; i < count; ++i) {
            leftovers << to + QStringLiteral("/.~gl0123abc%1.tmp").arg(i);
            writeBytes(leftovers.back(), "nobody's");
        }
        copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
        copy_safety::setFaultHookForTesting([gate = gate](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::RemoveLeftover) {
                gate->reached.release();
                gate->go.tryAcquire(1, 60000);
                if (gate->slow) QThread::msleep(300); // sleep-ok: a slow drive, so that closing has something to wait for
            }
            if (point == FaultPoint::AfterChunk && gate->holdCopy.exchange(false)) { gate->copyReached.release(); gate->copyGo.tryAcquire(1, 60000); }
            return false;
        });
    }
    ~Sweeping() {
        gate->go.release(100);
        gate->copyGo.release(100);
        copy_safety::setFaultHookForTesting({});
        copy_safety::sweepClockAheadForTesting = 0;
    }
    bool reached() { return gate->reached.tryAcquire(1, 20000); }
    void release() { gate->go.release(100); }
    bool finish() { release(); return QTest::qWaitFor([] { return copy_safety::sweepsPendingForTesting == 0; }, 20000); }
    void holdCopy() { gate->holdCopy = true; }
    bool copyReached() { return gate->copyReached.tryAcquire(1, 20000); }
    void releaseCopy() { gate->copyGo.release(); }
    int left() const { return int(std::count_if(leftovers.begin(), leftovers.end(), [](const QString& path) { return QFile::exists(path); })); }
};

QSemaphore* const sweepReached = new QSemaphore; // never destroyed: used after everything static is gone
QSemaphore* const sweepGoes = new QSemaphore;
void endTheSweep() {
    sweepGoes->release(100);
    for (int i = 0; i < 2000 && copy_safety::sweepsPendingForTesting != 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5)); // sleep-ok: the end of a child process, with no event loop left
    if (copy_safety::sweepsPendingForTesting != 0) std::_Exit(7);
}
bool waitAtALeftover(FaultPoint point, const QString&, qint64) {
    if (point == FaultPoint::RemoveLeftover) { sweepReached->release(); sweepGoes->tryAcquire(1, 60000); }
    return false;
}

int childMain(const QStringList& args) {
    const QString media = args.value(3), what = args.value(4);
    mutation_journal::install(mutation_journal::adapt(std::shared_ptr<OperationJournal>(OperationJournal::open(args.value(2), nullptr)), args.value(2)));
    if (what == "rename-first" || what == "rename-between") {                  // the direct rename doesn't work, so the item goes through a name of its own
        const QString direct = media + "/Photo.JPG";
        static int tries = 0;
        static const int last = what == "rename-first" ? 1 : 2;
        copy_safety::setFaultHookForTesting([direct](FaultPoint point, const QString& path, qint64) {
            if (point != FaultPoint::BeforeRename || path != direct) return false;
            if (++tries == last) die();
            return true;
        });
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady), done(&service, &MutationService::renameFinished);
        service.planRename(media + "/photo.jpg", "Photo.JPG", "file");
        if (!ready.wait(20000) || !service.confirmRename(ready.at(0).at(0).toULongLong())) return 3;
        done.wait(20000);
        return 4;
    }
    if (what == "rename-with-ratings") {             // killed right before the .xmp file gets its new name, after the photo did
        static const QString to = args.value(5), how = args.value(6), ratings = media + "/" + QFileInfo(to).completeBaseName() + ".xmp";
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString& path, qint64) {
            static int tries = 0;
            if (path != ratings || point != (how == "copy" ? FaultPoint::Replace : FaultPoint::BeforeRename)) return false;
            if (++tries == (how == "through another name" ? 2 : 1)) die();
            return true;                             // the direct rename doesn't work
        });
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady), done(&service, &MutationService::renameFinished);
        service.planRename(media + "/a.jpg", to, "sidecars");
        if (!ready.wait(20000) || !service.confirmRename(ready.at(0).at(0).toULongLong())) return 3;
        done.wait(20000);
        return 4;
    }
    if (what == "move-with-ratings") {               // killed right before the .xmp file moves, after the photo did
        copy_safety::setFaultHookForTesting([media](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::BeforeRename && QFileInfo(path).fileName() == "a.xmp" && !path.startsWith(media)) die();
            return false;
        });
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady), done(&service, &CopyMoveService::batchFinished);
        service.planTransfer({media + "/a.jpg"}, QDir::cleanPath(media + "/../to"), CopyMoveService::TransferMode::Move, "sidecars");
        if (!ready.wait(20000) || !service.confirmTransfer(ready.at(0).at(0).toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth, false)) return 3;
        done.wait(20000);
        return 4;
    }
    if (what == "exit-in-a-sweep") {                 // main registered endTheSweep first, so it runs last
        copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
        copy_safety::setFaultHookForTesting(waitAtALeftover);
        CopyMoveService service;
        QSignalSpy done(&service, &CopyMoveService::batchFinished);
        service.enqueueTransfer({media + "/p000.jpg"}, media + "/../to", CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        return done.wait(20000) && sweepReached->tryAcquire(1, 20000) ? 5 : 4;
    }
    if (what == "hang-in-a-copy") {
        mutation_journal::install(nullptr);
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString&, qint64) {
            if (point != FaultPoint::AfterChunk) return false;
            std::puts("copying");
            std::fflush(stdout);
            QSemaphore().tryAcquire(1, 120000);      // the test ends this program
            return false;
        });
        CopyMoveService service;
        QSignalSpy done(&service, &CopyMoveService::batchFinished);
        service.enqueueTransfer({media + "/p000.jpg"}, media + "/../to", CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        done.wait(120000);
        return 4;
    }
    if (what == "copy-second") {
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::AfterChunk && path.endsWith("p001.jpg")) die();
            return false;
        });
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady), done(&service, &CopyMoveService::batchFinished);
        service.planTransfer({media + "/p000.jpg", media + "/p001.jpg", media + "/p002.jpg"}, media + "/../to", CopyMoveService::TransferMode::Copy, "file");
        if (!ready.wait(20000) || !service.confirmTransfer(ready.at(0).at(0).toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth, false)) return 3;
        done.wait(20000);
        return 4;
    }
    if (what == "renamed-move") {                    // the copy's name is taken, and the original may go; killed at the n-th step after that
        static const QString how = args.value(6);
        static bool failed = false;
        static int steps = -1;
        const auto replace = [media] { std::error_code error; std::filesystem::rename((media + "/new.jpg").toStdU16String(), (media + "/p000.jpg").toStdU16String(), error); };
        const int last = args.value(5).toInt();
        const auto step = [last] { if (steps >= 0 && ++steps == last) die(); };
        journal::detail::setHookForTesting([step](Point, const QString&) { step(); return false; });
        copy_safety::setFaultHookForTesting([media, step, replace](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::Place && steps < 0) {
                if (how == "gone") QFile::remove(media + "/p000.jpg");
                if (how == "replaced") replace();
                writeBytes(path, kSomebodyElses);
                steps = 0;
            } else step();
            if (how == "replaced, not saved") {      // the source is closed when it is looked at again, so Windows lets it go too
                if (point == FaultPoint::Sync) return failed = true;
                if (point == FaultPoint::ReadState && failed && path == media + "/p000.jpg") replace();
            }
            return point == FaultPoint::BeforeRename;
        });
        CopyMoveService service;
        QSignalSpy done(&service, &CopyMoveService::batchFinished);
        service.enqueueTransfer({media + "/p000.jpg"}, media + "/../to", CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        return done.wait(20000) && done.at(0).at(1).toInt() == 1 ? 5 : 4;
    }
    if (what == "saved-copy") {                      // killed at the n-th step of a copy or a move to another drive
        static int steps = 0;
        const int last = args.value(5).toInt();
        const auto step = [last] { if (++steps == last) die(); };
        journal::detail::setHookForTesting([step](Point, const QString&) { step(); return false; });
        copy_safety::setFaultHookForTesting([step](FaultPoint point, const QString&, qint64) { step(); return point == FaultPoint::BeforeRename; });
        CopyMoveService service;
        QSignalSpy done(&service, &CopyMoveService::batchFinished);
        service.enqueueTransfer({media + "/p000.jpg"}, media + "/../to", args.value(6) == "move" ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy,
                                CopyMoveService::CollisionPolicy::RenameBoth);
        return done.wait(20000) && done.at(0).at(1).toInt() == 1 ? 5 : 4;
    }
    if (what == "close-in-a-flush") {                // the drive doesn't answer, so closing gives up on the copying thread; then the program ends
        static const bool contents = args.value(5) == "contents";
        static QSemaphore* const reached = new QSemaphore;                      // never destroyed: the thread that is left behind uses it
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString& path, qint64) {
#ifdef Q_OS_WIN
            const bool name = point == FaultPoint::SyncName;
            Q_UNUSED(path)
#else
            const bool name = point == FaultPoint::SyncFolder && path.endsWith("/to");
#endif
            if (contents ? point == FaultPoint::Sync : name) { reached->release(); QSemaphore().tryAcquire(1, 120000); }
            return point == FaultPoint::BeforeRename;
        });
        auto service = std::make_unique<CopyMoveService>();
        service->enqueueTransfer({media + "/p000.jpg"}, QDir::cleanPath(media + "/../to"), CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::RenameBoth);
        if (!reached->tryAcquire(1, 20000)) return 3;
        QElapsedTimer closing;
        closing.start();
        service.reset();
        if (closing.elapsed() < 4000) return 4;
        die();
    }
    if (what == "sidecar-replace") {                 // an in-place write as C1B will do it, killed with the original at its backup name
        const auto journal = OperationJournal::open(args.value(2), nullptr);
        const QString sidecar = media + "/a.xmp";
        OperationHeader header;
        header.kind = Kind::SidecarWrite; header.itemCount = 1; header.totalPathBytes = 2000;
        auto operation = journal->begin(header, nullptr);
        std::error_code error;
        ItemIntent intent;
        intent.kind = Kind::SidecarWrite;
        intent.source = mutation_journal::snapshotOf(*snapshotTarget(assets::detail::nativePath(sidecar), error));
        intent.target = sidecar;
        intent.partialPath = copy_safety::temporaryPathFor(sidecar);
        intent.backupPath = copy_safety::backupPathFor(sidecar);
        intent.preimagePath = operation->preimagePathFor(0);
        if (operation->recordIntents({intent}).code != Code::Ok || !writeBytes(intent.partialPath, "rating=4") || operation->sealPreimage(0).code != Code::Ok) return 3;
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::RestoreBackup) {
                if (bytesOf(intent.backupPath) != "rating=3" || QFile::exists(sidecar)) return true;
                die();
            }
            return point == FaultPoint::ReplacePartial;
        });
        copy_safety::replaceFileAtomically(intent.partialPath, sidecar, nullptr, nullptr, intent.backupPath);
        return 4;
    }
    if (what == "trash-third") {
        FakeTrash* trash = new FakeTrash(media + "/../bin");
        trash->before = [](int n) { if (n == 3) die(); };
        FileOperationService service{std::unique_ptr<TrashBackend>(trash)};
        QSignalSpy ready(&service, &FileOperationService::planReady), done(&service, &FileOperationService::finished);
        service.plan({media + "/p000.jpg", media + "/p001.jpg", media + "/p002.jpg", media + "/p003.jpg"}, "grid");
        if (!ready.wait(20000) || !service.confirm(ready.at(0).at(0).toULongLong())) return 3;
        done.wait(20000);
        return 4;
    }
    return 6;
}
}

class OperationJournalServiceTests final : public QObject {
    Q_OBJECT
private slots:
    // ---- moving to the trash ----
    void trashIsRecordedInBatches() {
        Rig rig;
        rig.install();
        auto service = rig.deleter();
        const QStringList files = rig.photos(70);
        rig.trash->refuse = {{"p003.jpg", DeleteOutcome::Denied}, {"p006.jpg", DeleteOutcome::InUse}};
        int intentsMissing = 0, tooMany = 0;
        rig.trash->before = [&](int n) {             // whatever is about to go is on the disk already, and nothing beyond its batch
            const auto now = read(*rig.journal);
            const std::size_t known = now.empty() ? 0 : now.front().items.size();
            intentsMissing += known < std::size_t(n);
            tooMany += known > (n <= 64 ? 64u : 70u);
        };
        QSignalSpy ready(service.get(), &FileOperationService::planReady), done(service.get(), &FileOperationService::finished),
            progress(service.get(), &FileOperationService::progress);
        service->plan(files, "grid");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(!ready.at(0).at(1).toMap().contains("unrecorded"));
        QVERIFY(service->confirm(ready.at(0).at(0).toULongLong()));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 60000);
        QCOMPARE(intentsMissing, 0);
        QCOMPARE(tooMany, 0);
        const QVariantList results = done.at(0).at(1).toList();
        QCOMPARE(results.size(), 70);
        QCOMPARE(results.at(69).toMap().value("path").toString(), files.at(69));
        QVERIFY(!progress.isEmpty());
        QCOMPARE(progress.last().at(1).toInt(), 70);
        const auto all = read(*rig.journal);
        QCOMPARE(all.size(), 1u);
        const Recorded& r = all.front();
        QCOMPARE(r.summary.state, State::Completed);
        QCOMPARE(r.summary.header.kind, Kind::Trash);
        QCOMPARE(r.summary.header.origin, QString("grid"));
        QCOMPARE(r.summary.header.scope, QString("file"));
        QCOMPARE(r.summary.done, 68u);
        QCOMPARE(r.summary.failed, 2u);
        QCOMPARE(r.summary.undoAvailable, 0u);       // the token is recorded; restoring from it is not offered yet
        QCOMPARE(r.items.size(), 70u);
        QCOMPARE(r.items[0].outcome->trashToken, rig.trash->bin + "/p000.jpg");
        QCOMPARE(r.items[0].intent.source.path, files.at(0));
        QCOMPARE(r.items[3].outcome->outcome, Outcome::Denied);
        QCOMPARE(r.items[6].outcome->outcome, Outcome::InUse);
        QVERIFY(QFile::exists(files.at(3)));
    }
    void trashStopsWhenTheJournalDoes() {
        Rig rig;
        rig.install();
        auto service = rig.deleter();
        const QStringList files = rig.photos(70);
        rig.trash->before = [](int n) { if (n == 64) journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; }); };
        QSignalSpy ready(service.get(), &FileOperationService::planReady), done(service.get(), &FileOperationService::finished);
        service->plan(files, "grid");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(service->confirm(ready.at(0).at(0).toULongLong()));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 60000);
        const QVariantList results = done.at(0).at(1).toList();
        QCOMPARE(results.size(), 70);
        QCOMPARE(results.at(63).toMap().value("outcome").toString(), QString("trashed"));
        for (int i = 64; i < 70; ++i) {
            QCOMPARE(results.at(i).toMap().value("outcome").toString(), QString("cancelled"));
            QCOMPARE(results.at(i).toMap().value("message").toString(), mutation_journal::stoppedText());
            QVERIFY(QFile::exists(files.at(i)));
        }
        // The outcomes of the first batch couldn't be written, so the record stays open and the next start finds them on the disk.
        journal::detail::setHookForTesting({});
        service.reset();
        rig.install();
        const auto report = rig.journal->reconcile();
        QCOMPARE(report.operations.size(), 1u);
        QCOMPARE(report.operations[0].resolvedDone, 64u);
        QCOMPARE(report.operations[0].stillUnknown, 0u);
    }
    void trashAsksOnceWhenItCannotBeRecorded() {
        Rig rig;
        rig.install();
        auto service = rig.deleter();
        const QStringList files = rig.photos(2);
        QSignalSpy ready(service.get(), &FileOperationService::planReady), done(service.get(), &FileOperationService::finished);
        service->plan(files, "grid");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        const quint64 first = planned(ready).value("id").toULongLong();
        journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
        QVERIFY(service->confirm(first));
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(done.isEmpty());
        QCOMPARE(rig.trash->calls, 0);
        QVERIFY(!service->busy());
        const QVariantMap again = planned(ready);
        QVERIFY(again.value("unrecorded").toBool());
        QCOMPARE(again.value("replaces").toULongLong(), first);
        QCOMPARE(again.value("fileCount").toInt(), 2);
        QVERIFY(again.value("id").toULongLong() != first);
        QVERIFY(!service->confirm(first));
        QVERIFY(service->confirm(again.value("id").toULongLong()));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QCOMPARE(rig.trash->calls, 2);
        QVERIFY(ready.isEmpty());
    }
    void thePlanSaysThatNothingCanBeRecorded() {
        Rig rig;
        writeBytes(rig.temp.filePath("profile"), "a file where the folder should be");
        rig.install();
        QVERIFY(!rig.journal);
        auto service = rig.deleter();
        QSignalSpy ready(service.get(), &FileOperationService::planReady), done(service.get(), &FileOperationService::finished);
        service->plan(rig.photos(1), "grid");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(ready.at(0).at(1).toMap().value("unrecorded").toBool());
        QVERIFY(service->confirm(ready.at(0).at(0).toULongLong()));   // the user has seen it: no second question
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QCOMPARE(ready.size(), 1);
        QCOMPARE(rig.trash->calls, 1);
        QCOMPARE(mutation_journal::unrecordedNotice(), kNotice);
        MutationService renames;
        QSignalSpy rename(&renames, &MutationService::renamePlanReady);
        writeBytes(rig.file("b.jpg"), "b");
        renames.planRename(rig.file("b.jpg"), "new.jpg", "file");
        QTRY_COMPARE_WITH_TIMEOUT(rename.size(), 1, 20000);
        const QVariantMap renamePlan = planned(rename);
        QVERIFY(renamePlan.value("unrecorded").toBool());
        QCOMPARE(renamePlan.value("unrecordedReason").toString(), QString("folder"));
        Transfer t(rig);
        QSignalSpy transfer(&t.service, &CopyMoveService::transferPlanReady);
        t.service.planTransfer({rig.file("b.jpg")}, t.to, CopyMoveService::TransferMode::Copy, "file");
        QTRY_COMPARE_WITH_TIMEOUT(transfer.size(), 1, 20000);
        QVERIFY(planned(transfer).value("unrecorded").toBool());
    }
    void trashKilledPartway() {
        Rig rig;
        rig.photos(4);
        QVERIFY(rig.killed({"trash-third"}));
        rig.install();
        const auto report = rig.journal->reconcile();
        QCOMPARE(report.operations.size(), 1u);
        QCOMPARE(report.operations[0].resolvedDone, 2u);
        QCOMPARE(report.operations[0].notStarted, 2u);
        QVERIFY(QFile::exists(rig.file("p002.jpg")));
    }
    // C2B: a sidecar that stays with its photo is no Stop, and the journal says what ran.
    void aSidecarThatStaysWithItsPhotoIsNoStop() {
        Rig rig;
        rig.install();
        const QStringList photos = rig.photos(2);
        for (const char* name : {"p000.xmp", "p001.xmp"}) QVERIFY(writeBytes(rig.file(name), "generated"));
        auto service = rig.deleter();
        rig.trash->refuse["p000.jpg"] = DeleteOutcome::InUse;
        QSignalSpy ready(service.get(), &FileOperationService::planReady), done(service.get(), &FileOperationService::finished);
        service->planScoped(photos, "grid", "sidecars");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(service->confirm(ready.at(0).at(0).toULongLong()));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QVERIFY(QFile::exists(rig.file("p000.xmp")) && !QFile::exists(rig.file("p001.xmp")));
        const auto all = read(*rig.journal);
        QCOMPARE(all.size(), 1u);
        QCOMPARE(all[0].summary.state, State::Completed);
        QCOMPARE(all[0].items.size(), 4u);
        QCOMPARE(all[0].items.at(2).outcome->outcome, Outcome::Cancelled); // p000.xmp, the first one after the photos
    }
    void trashCancelledBetweenBatches() {
        Rig rig;
        rig.install();
        auto service = rig.deleter();
        quint64 id = 0;
        FileOperationService* s = service.get();
        // The request comes from the service's own thread, while the worker waits for it.
        rig.trash->before = [&, s](int n) { if (n == 64) QMetaObject::invokeMethod(s, [&, s] { s->cancel(id); }, Qt::BlockingQueuedConnection); };
        QSignalSpy ready(s, &FileOperationService::planReady), done(s, &FileOperationService::finished);
        s->plan(rig.photos(70), "grid");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        id = ready.at(0).at(0).toULongLong();
        QVERIFY(s->confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 60000);
        const auto all = read(*rig.journal);
        QCOMPARE(all.size(), 1u);
        QCOMPARE(all[0].summary.state, State::Cancelled);
        QCOMPARE(all[0].summary.done, 64u);
        QCOMPARE(all[0].items.size(), 64u);          // nothing beyond the batch that ran
        QCOMPARE(done.at(0).at(1).toList().size(), 70);
    }

    // ---- renaming and new folders ----
    void renameIsRecorded() {
        Rig rig;
        rig.install();
        std::atomic_int onThisThread{0};
        const auto gui = QThread::currentThreadId();
        journal::detail::setHookForTesting([&](Point, const QString&) { onThisThread += QThread::currentThreadId() == gui; return false; });
        const QString from = rig.photos(1).first(), to = rig.file("new.jpg");
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady), done(&service, &MutationService::renameFinished);
        service.planRename(from, "new.jpg", "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(service.confirmRename(ready.at(0).at(0).toULongLong()));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QVERIFY(done.at(0).at(1).toList().first().toMap().value("success").toBool());
        QCOMPARE(onThisThread.load(), 0);
        const auto all = read(*rig.journal);
        QCOMPARE(all.size(), 1u);
        QCOMPARE(all[0].summary.state, State::Completed);
        const auto& item = all[0].items.at(0);
        QCOMPARE(item.intent.kind, Kind::Rename);
        QCOMPARE(item.intent.target, to);
        QVERIFY(item.intent.backupPath.isEmpty());
        QCOMPARE(item.outcome->outcome, Outcome::Done);
        QCOMPARE(item.outcome->undo, std::uint32_t(UndoCapability::ReverseRename));
        QVERIFY(item.outcome->resultIdentity == item.intent.source.identity);
    }
    void renameFailuresAreRecorded() {
        Rig rig;
        rig.install();
        const QString from = rig.photos(1).first(), to = rig.file("new.jpg");
        copy_safety::setFaultHookForTesting([&](FaultPoint p, const QString& path, qint64) {
            if (p == FaultPoint::BeforeRename && path == to) writeBytes(to, "somebody else's");
            return false;
        });
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady), done(&service, &MutationService::renameFinished);
        service.planRename(from, "new.jpg", "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(service.confirmRename(ready.at(0).at(0).toULongLong()));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QCOMPARE(read(*rig.journal).at(0).items.at(0).outcome->outcome, Outcome::Collision);
        QCOMPARE(bytesOf(to), QByteArray("somebody else's"));
        QVERIFY(QFile::exists(from));
    }
    void caseOnlyRenameRecordsItsMiddleNameFirst() {
        Rig rig;
        rig.install();
        writeBytes(rig.file("photo.jpg"), "photo");
        QString middle;
        bool durable = false;
        int direct = 0;
        copy_safety::setFaultHookForTesting([&](FaultPoint p, const QString& path, qint64) {
            if (p != FaultPoint::BeforeRename) return false;
            if (path == rig.file("Photo.JPG")) return ++direct == 1;
            middle = path;
            const auto now = read(*rig.journal);
            durable = !now.empty() && !now[0].items.empty() && now[0].items[0].intent.backupPath == path;
            return false;
        });
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady), done(&service, &MutationService::renameFinished);
        service.planRename(rig.file("photo.jpg"), "Photo.JPG", "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(service.confirmRename(ready.at(0).at(0).toULongLong()));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QVERIFY(QFileInfo(middle).fileName().startsWith(".tmp_rename_"));
        QVERIFY(durable);
        QCOMPARE(entriesIn(rig.media()), QStringList{"Photo.JPG"});
        QCOMPARE(read(*rig.journal).at(0).items.at(0).outcome->outcome, Outcome::Done);
    }
    void caseOnlyRenameKilledBetweenItsSteps() {
        Rig rig;
        writeBytes(rig.file("photo.jpg"), "photo");
        QVERIFY(rig.killed({"rename-between"}));
        QVERIFY(entriesIn(rig.media()).value(0).startsWith(".tmp_rename_"));
        rig.install();
        const auto report = rig.journal->reconcile();
        QCOMPARE(entriesIn(rig.media()), QStringList{"photo.jpg"});   // the original spelling
        QCOMPARE(bytesOf(rig.file("photo.jpg")), QByteArray("photo"));
        QCOMPARE(report.backups.size(), 1u);
        QCOMPARE(report.backups[0].state, BackupState::Restored);
    }
    // The photo has its new name and its .xmp file doesn't. The next start finds both, loses neither, and says which one is done.
    void aRenameWithItsRatingsKilledInTheMiddle_data() {
        QTest::addColumn<QString>("to"); QTest::addColumn<QString>("how"); QTest::addColumn<QStringList>("then");
        QTest::newRow("another name") << "b.jpg" << "rename" << QStringList{"a.xmp", "b.jpg"};
        QTest::newRow("only other letters") << "A.jpg" << "through another name" << QStringList{"A.jpg", "a.xmp"};
        QTest::newRow("another file needs it") << "b.jpg" << "copy" << QStringList{"a.psd", "a.xmp", "b.jpg"};
    }
    void aRenameWithItsRatingsKilledInTheMiddle() {
        QFETCH(QString, to); QFETCH(QString, how); QFETCH(QStringList, then);
        Rig rig;
        QVERIFY(writeBytes(rig.file("a.jpg"), "photo") && writeBytes(rig.file("a.xmp"), "ratings"));
        if (how == "copy") QVERIFY(writeBytes(rig.file("a.psd"), "its own"));
        QVERIFY(rig.killed({"rename-with-ratings", to, how}));
        const QStringList left = entriesIn(rig.media());
        QCOMPARE(left == then, how == "rename");     // else there is a temporary name
        rig.install();
        const auto report = rig.journal->reconcile();
        QCOMPARE(entriesIn(rig.media()), then);
        QCOMPARE(bytesOf(rig.file(to)), QByteArray("photo"));
        QCOMPARE(bytesOf(rig.file("a.xmp")), QByteArray("ratings"));
        QCOMPARE(report.operations.size(), std::size_t(1));
        QCOMPARE(report.operations[0].resolvedDone, 1u);
        QCOMPARE(report.operations[0].notStarted, 1u);
        QCOMPARE(report.operations[0].stillUnknown, 0u);
        QCOMPARE(report.operations[0].partialsRemoved, how == "copy" ? 1u : 0u);
        QCOMPARE(report.operations[0].backupsRestored, how == "through another name" ? 1u : 0u);
        const auto all = read(*rig.journal);
        QCOMPARE(all.size(), 1u);
        QCOMPARE(all[0].items.size(), 2u);
        QCOMPARE(all[0].items[0].outcome->outcome, Outcome::Done);
        QCOMPARE(all[0].items[0].outcome->undo, std::uint32_t(UndoCapability::ReverseRename));
    }
    // No .xmp file is listed in the app, so the next start names the photo, the file that its ratings are in, and where each is.
    void theReportNamesRatingsThatStayedBehind_data() {
        QTest::addColumn<QStringList>("killed"); QTest::addColumn<QString>("photo"); QTest::addColumn<QString>("says");
        QTest::newRow("a rename") << QStringList{"rename-with-ratings", "b.jpg", "rename"} << "b.jpg" << "a.xmp";
        QTest::newRow("a rename, another file needs it") << QStringList{"rename-with-ratings", "b.jpg", "copy"} << "b.jpg" << "a.xmp";
        QTest::newRow("a rename, only other letters") << QStringList{"rename-with-ratings", "A.jpg", "through another name"} << "A.jpg" << ""; // still its own
        QTest::newRow("a move") << QStringList{"move-with-ratings"} << "../to/a.jpg" << "a.xmp";
    }
    void theReportNamesRatingsThatStayedBehind() {
        QFETCH(QStringList, killed); QFETCH(QString, photo); QFETCH(QString, says);
        Rig rig;
        QVERIFY(writeBytes(rig.file("a.jpg"), "photo") && writeBytes(rig.file("a.xmp"), "ratings") && QDir().mkpath(rig.media() + "/../to"));
        if (killed.contains("copy")) QVERIFY(writeBytes(rig.file("a.psd"), "its own"));
        QVERIFY(rig.killed(killed));
        RestartReport service;
        service.install(rig.journalDir(), std::make_shared<FakeTrash>(rig.temp.filePath("bin")));
        QSignalSpy announced(&service, &RestartReport::announced);
        service.check();
        QTRY_VERIFY_WITH_TIMEOUT(!service.busy(), 30000);
        QCOMPARE(announced.size(), 1);
        const QVariantList operations = announced.at(0).at(0).toMap()["operations"].toList();
        QCOMPARE(operations.size(), 1);
        const QVariantList apart = operations.at(0).toMap()["apart"].toList();
        QCOMPARE(apart.size(), says.isEmpty() ? 0 : 1);
        const QFileInfo now(QDir::cleanPath(rig.file(photo)));
        QCOMPARE(bytesOf(now.filePath()), QByteArray("photo"));
        QCOMPARE(bytesOf(rig.file("a.xmp")), QByteArray("ratings"));
        if (says.isEmpty()) return;
        const QVariantMap row = apart.at(0).toMap();
        QCOMPARE(row["photo"].toString(), now.fileName());
        QCOMPARE(QDir::fromNativeSeparators(row["photoFolder"].toString()), now.path());
        QCOMPARE(row["ratings"].toStringList(), QStringList{says});
        QCOMPARE(QDir::fromNativeSeparators(row["path"].toString()), QDir::cleanPath(rig.file(says)));
        QCOMPARE(QDir::fromNativeSeparators(row["folder"].toString()), QDir::cleanPath(rig.media()));
    }
    // The record is there before the first step, and the next start names the photo.
    void theReportNamesARenameThatWasKilled_data() {
        QTest::addColumn<QString>("when"); QTest::addColumn<bool>("moved");
        QTest::newRow("before its first step") << "rename-first" << false;
        QTest::newRow("between its steps") << "rename-between" << true;
    }
    void theReportNamesARenameThatWasKilled() {
        QFETCH(QString, when); QFETCH(bool, moved);
        Rig rig;
        writeBytes(rig.file("photo.jpg"), "photo");
        QVERIFY(rig.killed({when}));
        QCOMPARE(entriesIn(rig.media()).value(0).startsWith(".tmp_rename_"), moved);
        RestartReport service;
        service.install(rig.journalDir(), std::make_shared<FakeTrash>(rig.temp.filePath("bin")));
        QSignalSpy announced(&service, &RestartReport::announced);
        service.check();
        QTRY_VERIFY_WITH_TIMEOUT(!service.busy(), 30000);
        QCOMPARE(announced.size(), 1);
        const QVariantMap said = announced.at(0).at(0).toMap();
        const QVariantList operations = said["operations"].toList(), restored = said["restored"].toList();
        QCOMPARE(operations.size(), 1);
        QCOMPARE(operations.at(0).toMap()["kind"].toString(), QString("rename"));
        QCOMPARE(restored.size(), moved ? 1 : 0);
        if (moved) QCOMPARE(restored.at(0).toMap()["name"].toString(), QString("photo.jpg"));
        QCOMPARE(entriesIn(rig.media()), QStringList{"photo.jpg"});
        QCOMPARE(bytesOf(rig.file("photo.jpg")), QByteArray("photo"));
        QVERIFY(service.empty());
    }
    void strandedRenameIsDisplaced() {
        Rig rig;
        rig.install();
        writeBytes(rig.file("photo.jpg"), "photo");
        copy_safety::setFaultHookForTesting([&](FaultPoint p, const QString& path, qint64) {
            return p == FaultPoint::BeforeRename && !QFileInfo(path).fileName().startsWith(".tmp_rename_");
        });
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady), done(&service, &MutationService::renameFinished);
        service.planRename(rig.file("photo.jpg"), "Photo.JPG", "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(service.confirmRename(ready.at(0).at(0).toULongLong()));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        const auto all = read(*rig.journal);
        QCOMPARE(all.at(0).items.at(0).outcome->outcome, Outcome::OriginalDisplaced);
        QCOMPARE(all.at(0).summary.heldBackups, 1u);
        QVERIFY(done.at(0).at(1).toList().at(0).toMap().value("stranded").toBool());
    }
    void renameAsksOnceWhenItCannotBeRecorded() {
        Rig rig;
        rig.install();
        const QString from = rig.photos(1).first();
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady), done(&service, &MutationService::renameFinished);
        service.planRename(from, "new.jpg", "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        const quint64 first = planned(ready).value("id").toULongLong();
        journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
        QVERIFY(service.confirmRename(first));
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(done.isEmpty());
        QVERIFY(QFile::exists(from));
        const QVariantMap again = planned(ready);
        QVERIFY(again.value("unrecorded").toBool());
        QCOMPARE(again.value("replaces").toULongLong(), first);
        QVERIFY(service.confirmRename(again.value("id").toULongLong()));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QVERIFY(QFile::exists(rig.file("new.jpg")));
    }
    void renamingAnAssetIsStillRefused() {
        Rig rig;
        rig.install();
        writeBytes(rig.file("a.jpg"), "a");
        writeBytes(rig.file("a.xmp"), "b");
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady);
        service.planRename(rig.file("a.jpg"), "b.jpg", "asset");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        const QVariantMap summary = ready.at(0).at(1).toMap();
        QVERIFY(summary.value("refused").toBool());
        QVERIFY(!summary.value("refusal").toString().contains("journal", Qt::CaseInsensitive));
        QVERIFY(!service.confirmRename(ready.at(0).at(0).toULongLong()));
        QCOMPARE(entriesIn(rig.media()), (QStringList{"a.jpg", "a.xmp"}));
        QVERIFY(read(*rig.journal).empty());
    }
    void newFolderIsRecordedOnAWorker() {
        Rig rig;
        rig.install();
        std::atomic_int onThisThread{0}, calls{0};
        const auto gui = QThread::currentThreadId();
        journal::detail::setHookForTesting([&](Point, const QString&) { ++calls; onThisThread += QThread::currentThreadId() == gui; return false; });
        MutationService service;
        QSignalSpy created(&service, &MutationService::folderCreated), done(&service, &MutationService::folderFinished);
        const quint64 id = service.startCreateFolder(rig.media(), "Trip");
        QVERIFY(id != 0);
        QCOMPARE(service.startCreateFolder(rig.media(), "Trip"), quint64(0));   // one at a time: a double Enter makes one folder
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QCOMPARE(done.at(0).at(0).toULongLong(), id);
        QVERIFY(done.at(0).at(1).toMap().value("success").toBool());
        QCOMPARE(created.size(), 1);
        QVERIFY(QFileInfo(rig.file("Trip")).isDir());
        QVERIFY(calls.load() > 0);
        QCOMPARE(onThisThread.load(), 0);
        const auto item = read(*rig.journal).at(0).items.at(0);
        QCOMPARE(item.intent.kind, Kind::CreateFolder);
        QCOMPARE(item.outcome->outcome, Outcome::Done);
        QCOMPARE(item.outcome->undo, 0u);
        // Taken: the reason arrives the same way, and nothing is recorded, because nothing ran.
        QVERIFY(service.startCreateFolder(rig.media(), "Trip") != 0);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 20000);
        QVERIFY(!done.at(1).at(1).toMap().value("error").toString().isEmpty());
        QCOMPARE(read(*rig.journal).size(), 1u);
        // The calls that answer at once never record.
        const int before = calls.load();
        QVERIFY(service.createFolder(rig.media(), "Second").value("success").toBool());
        QVERIFY(service.renamePath(rig.file("Second"), "Third").value("success").toBool());
        QCOMPARE(calls.load(), before);
    }
    void newFolderAsksOnceWhenItCannotBeRecorded() {
        Rig rig;
        rig.install();
        journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
        MutationService service;
        QSignalSpy done(&service, &MutationService::folderFinished);
        QVERIFY(service.startCreateFolder(rig.media(), "Trip") != 0);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QVERIFY(done.at(0).at(1).toMap().value("unrecorded").toBool());
        QVERIFY(done.at(0).at(1).toMap().value("error").toString().startsWith(kNotice + ' ')); // the reason follows
        QCOMPARE(done.at(0).at(1).toMap().value("error"), done.at(0).at(1).toMap().value("unrecordedText"));
        QVERIFY(!QFile::exists(rig.file("Trip")));
        QVERIFY(service.startCreateFolder(rig.media(), "Other") != 0);          // another folder asks again
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 20000);
        QVERIFY(!QFile::exists(rig.file("Other")));
        QVERIFY(service.startCreateFolder(rig.media(), "Other") != 0);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 3, 20000);
        QVERIFY(done.at(2).at(1).toMap().value("success").toBool());
        QVERIFY(QFileInfo(rig.file("Other")).isDir());
        // Without a name it only withdraws the offer: whoever asks for that folder next is told again.
        for (const bool withdrawn : {false, true}) {
            if (withdrawn) QCOMPARE(service.startCreateFolder({}, {}), quint64(0));
            done.clear();
            QVERIFY(service.startCreateFolder(rig.media(), "Third") != 0);
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
            QVERIFY(done.at(0).at(1).toMap().value("unrecorded").toBool());
            QVERIFY(!QFile::exists(rig.file("Third")));
        }
    }

    // ---- copying and moving ----
    void copiesGoThroughARecordedPartial() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(3, 100 * 1024);
        writeBytes(files.at(2), {});                 // an empty file too
        std::atomic_int wrong{0}, seen{0}, onThisThread{0};
        const auto gui = QThread::currentThreadId();
        journal::detail::setHookForTesting([&](Point, const QString&) { onThisThread += QThread::currentThreadId() == gui; return false; });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point != FaultPoint::AfterChunk) return false;
            ++seen;
            const auto now = read(*rig.journal);
            wrong += QFile::exists(path) || now.empty() || now[0].items.size() != 3;
            QStringList partials;
            for (const auto& item : now.empty() ? std::vector<OperationJournal::ItemRecord>{} : now[0].items) if (item.intent.target == path) partials << QFileInfo(item.intent.partialPath).fileName();
            wrong += partials.size() != 1 || !entriesIn(t.to).contains(partials.value(0));
            return false;
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Copy));
        QCOMPARE(seen.load(), 4);
        QCOMPARE(wrong.load(), 0);
        QCOMPARE(onThisThread.load(), 0);
        QCOMPARE(entriesIn(t.to), (QStringList{"p000.jpg", "p001.jpg", "p002.jpg"}));
        QCOMPARE(bytesOf(t.to + "/p001.jpg"), bytesOf(files.at(1)));
        const auto all = read(*rig.journal);
        QCOMPARE(all.size(), 1u);
        QCOMPARE(all[0].summary.state, State::Completed);
        QCOMPARE(all[0].summary.header.kind, Kind::Copy);
        QCOMPARE(all[0].summary.header.destination, t.to);
        QCOMPARE(all[0].summary.done, 3u);
        QCOMPARE(all[0].summary.undoAvailable, std::uint32_t(UndoCapability::TrashCopy));
        std::error_code error;
        QVERIFY(all[0].items[1].outcome->resultIdentity == snapshotTarget(assets::detail::nativePath(t.to + "/p001.jpg"), error)->identity);
    }
    void copyKilledPartway() {
        Rig rig;
        rig.photos(3, 100 * 1024);
        QDir().mkpath(rig.temp.filePath("to"));
        QVERIFY(rig.killed({"copy-second"}));
        const QStringList left = entriesIn(rig.temp.filePath("to"));
        QCOMPARE(left.size(), 2);                    // the first copy and one partial; nothing has the second name
        QVERIFY(copy_safety::isTemporaryName(left.at(0)));
        QCOMPARE(left.at(1), QString("p000.jpg"));
        rig.install();
        const auto report = rig.journal->reconcile();
        QCOMPARE(report.operations.size(), 1u);
        QCOMPARE(report.operations[0].resolvedDone, 1u);
        QCOMPARE(report.operations[0].notStarted, 2u);
        QCOMPARE(report.operations[0].partialsRemoved, 1u);
        QCOMPARE(entriesIn(rig.temp.filePath("to")), QStringList{"p000.jpg"});
    }
    void aNameTakenDuringTheCopyIsNotReplaced_data() {
        QTest::addColumn<int>("when");
        QTest::newRow("while it is copied") << int(FaultPoint::AfterChunk);
        QTest::newRow("right before it takes the name") << int(FaultPoint::Place);
    }
    void aNameTakenDuringTheCopyIsNotReplaced() {
        QFETCH(int, when);
        Rig rig;
        rig.install();
        Transfer t(rig);
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (int(point) == when) writeBytes(path, "somebody else's");
            return false;
        });
        QVERIFY(t.run(rig.photos(1), CopyMoveService::TransferMode::Copy));
        QVERIFY(t.errors.value("p000.jpg").startsWith("DestinationChanged"));
        QCOMPARE(entriesIn(t.to), QStringList{"p000.jpg"});
        QCOMPARE(bytesOf(t.to + "/p000.jpg"), QByteArray("somebody else's"));
        QCOMPARE(read(*rig.journal).at(0).items.at(0).outcome->outcome, Outcome::Collision);
    }
    void withoutAConfirmedNameItTakesTheNextOne() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        int reads = 0;
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            reads += point == FaultPoint::Read;
            if (point == FaultPoint::Place && path.endsWith("/p000.jpg")) writeBytes(path, "somebody else's");
            return false;
        });
        QSignalSpy done(&t.service, &CopyMoveService::batchFinished);
        const QStringList files = rig.photos(1);
        t.service.enqueueTransfer(files, t.to, CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QCOMPARE(reads, 1);                          // not copied again
        QCOMPARE(entriesIn(t.to), (QStringList{"p000 (2).jpg", "p000.jpg"}));
        QCOMPARE(bytesOf(t.to + "/p000.jpg"), QByteArray("somebody else's"));
        QCOMPARE(bytesOf(t.to + "/p000 (2).jpg"), bytesOf(files.at(0)));
        QStringList recorded;
        for (const Recorded& r : read(*rig.journal))
            for (const auto& item : r.items) recorded << QFileInfo(item.intent.target).fileName() + " " + QString::number(int(item.outcome->outcome));
        recorded.sort();
        QCOMPARE(recorded, (QStringList{QString("p000 (2).jpg %1").arg(int(Outcome::Done)), QString("p000.jpg %1").arg(int(Outcome::Collision))}));
        // The name is taken from the start, so nothing was recorded ahead.
        done.clear();
        t.service.enqueueTransfer(files, t.to, CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QCOMPARE(bytesOf(t.to + "/p000 (3).jpg"), bytesOf(files.at(0)));
        const auto all = read(*rig.journal);
        QCOMPARE(all.at(0).items.size(), 1u);
        QCOMPARE(all.at(0).items.at(0).intent.target, t.to + "/p000 (3).jpg");
        QCOMPARE(all.at(0).items.at(0).outcome->outcome, Outcome::Done);
    }
    // After a crash the disk can't show a failure: what somebody else put at the name could pass for our copy.
    void aFailureIsRecordedBeforeTheNextItem() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        std::optional<Outcome> first;
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::Place && path.endsWith("/p000.jpg")) writeBytes(path, "somebody else's");
            if (point == FaultPoint::Place && path.endsWith("/p001.jpg")) {
                const auto all = read(*rig.journal);
                if (const auto& outcome = all.at(0).items.at(0).outcome) first = outcome->outcome;
            }
            return false;
        });
        QVERIFY(t.run(rig.photos(2), CopyMoveService::TransferMode::Copy));
        QCOMPARE(t.failed, 1);
        QVERIFY(first.has_value());
        QCOMPARE(*first, Outcome::Collision);
    }
    // While the unfinished copy is there, it shows that the item didn't finish. So the failure is written before that goes.
    void aFailureIsRecordedBeforeItsCopyGoes() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        std::optional<Outcome> then;
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::RemovePartial && !then)
                if (const auto outcome = read(*rig.journal).at(0).items.at(0).outcome) then = outcome->outcome;
            return point == FaultPoint::Write;
        });
        QVERIFY(t.run(rig.photos(1), CopyMoveService::TransferMode::Copy));
        QCOMPARE(t.failed, 1);
        QVERIFY(then.has_value());
        QCOMPARE(*then, Outcome::Failed);
        QVERIFY(entriesIn(t.to).isEmpty());
    }
    // Two listeners: the first withdraws the plan it is told about, and the second must still get what was sent (hosted Linux run, December 25).
    void aWithdrawnPlanCanStillBeRead_data() {
        QTest::addColumn<QString>("service");
        QTest::addColumn<bool>("again");
        for (const char* service : {"transfer", "rename", "trash"}) for (const bool again : {false, true})
            QTest::addRow("%s, %s", service, again ? "offered again" : "first time") << QString(service) << again;
    }
    void aWithdrawnPlanCanStillBeRead() {
        QFETCH(QString, service);
        QFETCH(bool, again);
        Rig rig;
        rig.install();
        const QStringList files = rig.photos(3);
        const auto deleter = rig.deleter();
        CopyMoveService transfers;
        MutationService names;
        int seen = 0;
        QVariantMap wanted, got;
        std::vector<QVariantMap> reuse;              // takes the memory of the withdrawn plan, if it was given back
        const auto listen = [&](auto* sender, auto signal, auto withdraw) {
            connect(sender, signal, sender, [&, withdraw](quint64 id, const QVariantMap& plan) {
                if (++seen != (again ? 2 : 1)) return;
                for (auto it = plan.begin(); it != plan.end(); ++it) wanted.insert(it.key(), it.value());
                wanted.detach();
                withdraw(id);
                for (int i = 0; i < 2000; ++i) { reuse.push_back({}); for (const QString& key : wanted.keys()) reuse.back().insert(key, i); }
            });
            connect(sender, signal, sender, [&](quint64, const QVariantMap& plan) { if (seen == (again ? 2 : 1)) got = plan; });
        };
        listen(&transfers, &CopyMoveService::transferPlanReady, [&](quint64) { transfers.planTransfer({}, {}, CopyMoveService::TransferMode::Copy, "file"); });
        listen(&names, &MutationService::renamePlanReady, [&](quint64) { names.planRename({}, {}, "file"); });
        listen(deleter.get(), &FileOperationService::planReady, [&](quint64 id) { deleter->cancel(id); });
        QSignalSpy first(&transfers, &CopyMoveService::transferPlanReady), second(&names, &MutationService::renamePlanReady), third(deleter.get(), &FileOperationService::planReady);
        const QString to = rig.temp.filePath("to");
        QDir().mkpath(to);
        const quint64 id = service == "transfer" ? transfers.planTransfer(files, to, CopyMoveService::TransferMode::Copy, "file")
                         : service == "rename" ? names.planRename(files.at(0), "new.jpg", "file") : deleter->plan(files, "grid");
        QTRY_COMPARE_WITH_TIMEOUT(seen, 1, 20000);
        if (again) {                                 // the journal stops between the plan and its confirmation
            journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
            QVERIFY(service == "transfer" ? transfers.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth, false) : service == "rename" ? names.confirmRename(id) : deleter->confirm(id));
            QTRY_COMPARE_WITH_TIMEOUT(seen, 2, 20000);
        }
        QVERIFY(!wanted.isEmpty());
        QCOMPARE(got, wanted);
        QCOMPARE(first.size() + second.size() + third.size(), again ? 2 : 1);
    }
    // Something newer was asked for while the first request found out that it can't be recorded: it ends, and isn't offered again.
    void aNewerRequestIsNotReplaced() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(2);
        QSignalSpy ready(&t.service, &CopyMoveService::transferPlanReady), done(&t.service, &CopyMoveService::batchFinished);
        const quint64 first = t.service.planTransfer({files.at(0)}, t.to, CopyMoveService::TransferMode::Move, "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        ready.clear();
        journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
        QVERIFY(t.service.confirmTransfer(first, CopyMoveService::CollisionPolicy::RenameBoth, false));
        const quint64 second = t.service.planTransfer({files.at(1)}, t.to, CopyMoveService::TransferMode::Move, "file");
        QTRY_VERIFY_WITH_TIMEOUT(done.size() == 1 && ready.size() == 1, 20000);
        QCOMPARE(ready.at(0).at(0).toULongLong(), second);
        QVERIFY(!planned(ready).contains("replaces"));
        QCOMPARE(done.at(0).at(2).toInt(), 1);
        QVERIFY(QFile::exists(files.at(0)));
        QVERIFY(entriesIn(t.to).isEmpty());
    }
    // Whoever isn't asked again still hears the reason, and what helps.
    void theReasonIsNotLost_data() {             // the trash takes nothing newer while it is at work
        QTest::addColumn<bool>("transfer");
        QTest::newRow("transfer") << true;
        QTest::newRow("rename") << false;
    }
    void theReasonIsNotLost() {
        QFETCH(bool, transfer);
        Rig rig;
        rig.install();
        const QStringList files = rig.photos(2);
        CopyMoveService transfers;
        MutationService names;
        const QString to = rig.temp.filePath("to");
        QVERIFY(QDir().mkpath(to));
        QSignalSpy first(&transfers, &CopyMoveService::transferPlanReady), second(&names, &MutationService::renamePlanReady);
        QString said;
        connect(&transfers, &CopyMoveService::itemFinished, this, [&](const QString&, const QString&, bool, const QString& error) { said = error; });
        connect(&names, &MutationService::renameFinished, this, [&](quint64, const QVariantList& results) { said = results.value(0).toMap().value("error").toString(); });
        const auto plan = [&](const QString& file) {
            return transfer ? transfers.planTransfer({file}, to, CopyMoveService::TransferMode::Move, "file") : names.planRename(file, "new.jpg", "file");
        };
        const quint64 id = plan(files.at(0));
        QTRY_COMPARE_WITH_TIMEOUT(first.size() + second.size(), 1, 20000);
        const auto back = qScopeGuard([room = mutation_journal::detail::leastRoom.load()] { mutation_journal::detail::leastRoom = room; });
        mutation_journal::detail::leastRoom = std::numeric_limits<qint64>::max();
        journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
        QVERIFY(transfer ? transfers.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth, false) : names.confirmRename(id));
        plan(files.at(1));                           // something newer, so the first one isn't offered again
        QTRY_VERIFY_WITH_TIMEOUT(!said.isEmpty(), 20000);
        QVERIFY2(said.endsWith(mutation_journal::unrecordedText("disk-full")), qPrintable(said));
        QVERIFY(QFile::exists(files.at(0)));
    }
    void aMoveWithFailures() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(10);
        const QString denied = files.at(3), inUse = files.at(6);
#ifdef Q_OS_WIN
        const auto icacls = [&](const QStringList& args) { QProcess p; p.start("icacls", QStringList{QDir::toNativeSeparators(denied)} + args); return p.waitForFinished(20000) && p.exitCode() == 0; };
        QVERIFY(icacls({"/deny", "*S-1-1-0:(RD)"}));
        const auto allow = qScopeGuard([&] { icacls({"/remove:d", "*S-1-1-0"}); });
        QFile open(inUse);                           // Qt opens a file without letting others delete it
        QVERIFY(open.open(QIODevice::ReadOnly));
#else
        QVERIFY(QFile::setPermissions(denied, {}));
        const auto allow = qScopeGuard([&] { QFile::setPermissions(denied, QFile::ReadOwner | QFile::WriteOwner); });
        if (QFile(denied).open(QIODevice::ReadOnly)) QSKIP("this account can read every file");
#endif
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) { return point == FaultPoint::BeforeRename && path == t.to + "/p003.jpg"; });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Move));
        const auto r = read(*rig.journal).at(0);
        QCOMPARE(r.summary.state, State::Completed);
        QCOMPARE(r.items.at(3).outcome->outcome, Outcome::Denied);
        QVERIFY(QFile::exists(denied));
        QVERIFY(!QFile::exists(t.to + "/p003.jpg"));
#ifdef Q_OS_WIN
        QCOMPARE(r.items.at(6).outcome->outcome, Outcome::InUse);
        QVERIFY(QFile::exists(inUse));               // its copy is there too, and the transfer says that the original stayed
        QVERIFY(t.warnings.value("p006.jpg").startsWith("SourceKept"));
        const quint32 failed = 2;
#else
        const quint32 failed = 1;
#endif
        QCOMPARE(r.summary.done, 10 - failed);
        QCOMPARE(r.summary.failed, failed);
        for (const auto& item : r.items) QCOMPARE(item.outcome->undo, item.outcome->outcome == Outcome::Done ? std::uint32_t(UndoCapability::ReverseMove) : 0u);
        for (const int i : {0, 1, 2, 4, 5, 7, 8, 9}) QVERIFY(!QFile::exists(files.at(i)) && QFile::exists(t.to + "/" + QFileInfo(files.at(i)).fileName()));
    }
    void copyingStopsWhenTheJournalDoes() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(70);
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::BeforeRename && path.endsWith("p063.jpg")) journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
            return false;
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Move));
        QCOMPARE(entriesIn(t.to).size(), 64);
        for (int i = 64; i < 70; ++i) {
            QVERIFY(QFile::exists(files.at(i)));
            QVERIFY(t.errors.value(QFileInfo(files.at(i)).fileName()).startsWith("NotRecorded: "));
        }
        QCOMPARE(t.succeeded, 64);
        QCOMPARE(t.failed, 6);
    }
    // Writing the outcomes of the first 64 fails, once. The journal would take the next intents, but it is no longer to be trusted.
    void nothingRunsAfterOutcomesWereLost() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(70);
        std::atomic_bool armed{false};
        journal::detail::setHookForTesting([&](Point p, const QString&) { return p == Point::Append && armed.exchange(false); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::BeforeRename && path.endsWith("p063.jpg")) armed = true;
            return false;
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Move));
        QVERIFY(!armed);
        QCOMPARE(t.succeeded, 64);
        QCOMPARE(t.failed, 6);
        for (int i = 64; i < 70; ++i) QVERIFY(QFile::exists(files.at(i)));
    }
    void aFolderSaysWhyItStopped_data() {
        QTest::addColumn<CopyMoveService::TransferMode>("mode");
        QTest::addColumn<int>("done");
        QTest::newRow("copy") << CopyMoveService::TransferMode::Copy << 64;
        QTest::newRow("move to another drive") << CopyMoveService::TransferMode::Move << 64;
        QTest::newRow("copy, before the first file") << CopyMoveService::TransferMode::Copy << 0;
        QTest::newRow("move, before the first file") << CopyMoveService::TransferMode::Move << 0;
    }
    // Whether some of its files are at the destination, or none: then no empty folder stays there, and nothing says that a part was done.
    void aFolderSaysWhyItStopped() {
        QFETCH(CopyMoveService::TransferMode, mode); QFETCH(int, done);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QString album = rig.file("Album"), made = t.to + "/Album";
        const auto name = [](int i) { return QStringLiteral("/p%1.jpg").arg(i, 3, 10, QLatin1Char('0')); };
        QVERIFY(QDir().mkpath(album));
        for (int i = 0; i < 70; ++i) writeBytes(album + name(i), "photo");
        if (done == 0) journal::detail::setHookForTesting([made](Point p, const QString&) { return p == Point::Append && QFileInfo::exists(made); });
        copy_safety::setFaultHookForTesting([done](FaultPoint point, const QString& path, qint64) {
            if (done > 0 && point == FaultPoint::Place && path.endsWith("p063.jpg")) journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
            return point == FaultPoint::BeforeRename;
        });
        QVERIFY(t.run({album}, mode));
        if (done > 0) QCOMPARE(t.errors.value("Album"), "Incomplete: NotRecorded: not everything in this folder was transferred.");
        else QCOMPARE(t.errors.value("Album"), "NotRecorded: " + mutation_journal::stoppedText());
        QCOMPARE(t.failed, 1);
        QCOMPARE(QFileInfo::exists(made), done > 0);
        if (done > 0) QCOMPARE(entriesIn(made).size(), done);
        QCOMPARE(entriesIn(album).size(), mode == CopyMoveService::TransferMode::Copy ? 70 : 70 - done);
        for (int i = done; i < 70; ++i) QVERIFY(QFile::exists(album + name(i)));
    }
    // The copy is complete and another file took its name, so for a moment two open records name the copy. Wherever that is interrupted,
    // the photo is still there after the next start, the pruning of old records and the sweep, and no record claims what isn't so. With the
    // original gone, that copy is all there is.
    void aCopyThatNeedsAnotherNameSurvivesAnyCrash_data() {
        QTest::addColumn<QString>("original");
        for (const char* original : {"gone", "there", "replaced", "replaced, not saved"}) QTest::newRow(original) << QString(original);
    }
    void aCopyThatNeedsAnotherNameSurvivesAnyCrash() {
        QFETCH(QString, original);
        const bool replaced = original.startsWith("replaced");
        const auto back = qScopeGuard([] { copy_safety::sweepClockAheadForTesting = 0; });
        const QByteArray bytes = cstest::makeData(3000, 1);
        int kills = 0, twoOpen = 0;
        for (;; ++kills) {
            Rig rig;
            const QStringList files = rig.photos(1, 3000);
            writeBytes(rig.file("other.jpg"), "another photo");
            if (replaced) writeBytes(rig.file("new.jpg"), "a newer photo");
            const QString to = rig.temp.filePath("to");
            QDir().mkpath(to);
            QVERIFY(kills < 200);
            if (!rig.killed({"renamed-move", QString::number(kills + 1), original})) {
                QCOMPARE(bytesOf(to + "/p000 (2).jpg"), bytes);
                QCOMPARE(bytesOf(files.at(0)), replaced ? QByteArray("a newer photo") : QByteArray("<missing>"));
                break;
            }
            const QByteArray where = "killed at step " + QByteArray::number(kills + 1);
            rig.install();
            const auto recorded = [&] {
                std::vector<OperationJournal::ItemRecord> items;
                for (const Recorded& r : read(*rig.journal)) items.insert(items.end(), r.items.begin(), r.items.end());
                return items;
            };
            const auto isOpen = [](const auto& item) { return !item.outcome; };
            const auto before = recorded();
            twoOpen += std::count_if(before.begin(), before.end(), isOpen) == 2;
            rig.journal->reconcile();
            for (const auto& item : recorded()) {
                QVERIFY2(item.outcome, where);
                if (item.outcome->outcome != Outcome::Done) continue;
                QVERIFY2(bytesOf(item.intent.target) == bytes && !QFile::exists(files.at(0)), where + ": " + item.intent.target.toUtf8());
            }
            journal::detail::limits().retained = 0;
            copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
            for (const QString& name : entriesIn(to)) if (copy_safety::isTemporaryName(name)) QVERIFY(clearMark(to + "/" + name)); // only the record counts here
            for (int i = 0; i < 2; ++i) {
                Transfer later(rig); // a folder is swept once per service
                QVERIFY(later.run({rig.file("other.jpg")}, CopyMoveService::TransferMode::Copy));
            }
            const QStringList left = entriesIn(to);
            const bool copied = std::any_of(left.begin(), left.end(), [&](const QString& name) { return bytesOf(to + "/" + name) == bytes; });
            QVERIFY2(copied || bytesOf(files.at(0)) == bytes, where + ", left: " + left.join(", ").toUtf8());
            QCOMPARE(bytesOf(to + "/p000.jpg"), kSomebodyElses);
            if (original == "there") QVERIFY2(std::none_of(left.begin(), left.end(), copy_safety::isTemporaryName), where + ", left: " + left.join(", ").toUtf8());
            copy_safety::sweepClockAheadForTesting = 0;
        }
        QVERIFY2(kills > (original == "replaced, not saved" ? 5 : 10), qPrintable(QString::number(kills)));
        QVERIFY(twoOpen > 0);
    }
    // Neither name works, so the last copy keeps its temporary one. Then its record must stay, or the sweep would take it for a leftover,
    // whatever its folder is called by then.
    void theLastCopyWithoutANameKeepsItsRecord_data() {
        QTest::addColumn<QString>("folder");
        for (const char* folder : {"same", "renamed", "another path"}) QTest::newRow(folder) << QString(folder);
    }
    void theLastCopyWithoutANameKeepsItsRecord() {
        QFETCH(QString, folder);
        Rig rig;
        rig.install();
        const QStringList files = rig.photos(2);
        const QByteArray bytes = bytesOf(files.at(0));
        {
            Transfer t(rig);
            copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
                if (point == FaultPoint::Place) QFile::remove(files.at(0));
                return point == FaultPoint::BeforeRename || point == FaultPoint::Place;
            });
            QVERIFY(t.run({files.at(0)}, CopyMoveService::TransferMode::Move));
            QCOMPARE(t.failed, 1);
            copy_safety::setFaultHookForTesting({});
        }
        QString to = rig.temp.filePath("to");
        QCOMPARE(entriesIn(to).size(), 1);
        const QString name = entriesIn(to).at(0), kept = (folder == "renamed" ? rig.temp.filePath("2026") : to) + "/" + name;
        QVERIFY(copy_safety::isTemporaryName(name));
        rig.install();
        rig.journal->reconcile();
        QVERIFY(clearMark(to + "/" + name)); // only the record counts here
        if (folder == "renamed") QVERIFY(QDir().rename(to, rig.temp.filePath("2026")));
        const QString alias = rig.temp.filePath("alias");
        if (folder == "another path") QVERIFY(cstest::makeFolderAlias(to, alias));
        const auto unlink = qScopeGuard([&] { if (folder == "another path") cstest::removeFolderAlias(alias); });
        journal::detail::limits().retained = 0;
        copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
        const auto back = qScopeGuard([] { copy_safety::sweepClockAheadForTesting = 0; });
        for (int i = 0; i < 3; ++i) {
            Transfer later(rig); // a folder is swept once per service
            if (folder != "same") later.to = folder == "renamed" ? rig.temp.filePath("2026") : alias;
            QVERIFY(later.run({files.at(1)}, CopyMoveService::TransferMode::Copy));
        }
        QCOMPARE(bytesOf(kept), bytes);
    }
    // The same copy, and a later transfer that asks another journal, which knows nothing of it. The file itself says that it is to be kept.
    void aKeptCopyIsNoLeftoverForAnyJournal_data() {
        QTest::addColumn<CopyMoveService::TransferMode>("mode");
        QTest::addColumn<bool>("replacing");
        QTest::newRow("move") << CopyMoveService::TransferMode::Move << false;
        QTest::newRow("copy") << CopyMoveService::TransferMode::Copy << false;
        QTest::newRow("copy that replaces") << CopyMoveService::TransferMode::Copy << true;
    }
    void aKeptCopyIsNoLeftoverForAnyJournal() {
        QFETCH(CopyMoveService::TransferMode, mode);
        QFETCH(bool, replacing);
        Rig rig;
        rig.install();
        const QStringList files = rig.photos(2);
        const QByteArray bytes = bytesOf(files.at(0));
        const QString to = QDir::cleanPath(rig.temp.filePath("to"));
        {
            Transfer t(rig);
            copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
                const bool naming = point == FaultPoint::Place || point == FaultPoint::Replace;
                if (naming) QFile::remove(files.at(0));
                return naming || point == FaultPoint::BeforeRename;
            });
            if (replacing) {
                writeBytes(to + "/p000.jpg", kSomebodyElses);
                QSignalSpy done(&t.service, &CopyMoveService::batchFinished);
                t.service.enqueueTransfer({files.at(0)}, to, mode, CopyMoveService::CollisionPolicy::Overwrite);
                QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
                QCOMPARE(done.at(0).at(2).toInt(), 1);
            } else {
                QVERIFY(t.run({files.at(0)}, mode));
                QCOMPARE(t.failed, 1);
            }
            copy_safety::setFaultHookForTesting({});
        }
        QStringList kept = entriesIn(to);
        kept.removeAll("p000.jpg");
        QCOMPARE(kept.size(), 1);
        QVERIFY(copy_safety::isTemporaryName(kept.at(0)));
        QVERIFY(!QFile::exists(files.at(0)));
        const QString path = to + "/" + kept.at(0), leftover = to + "/.~gl0123abcd.tmp";
        QVERIFY(isMarked(path));
        writeBytes(leftover, "nobody's");
        const std::shared_ptr<OperationJournal> other = OperationJournal::open(rig.temp.filePath("other/journal"), nullptr);
        mutation_journal::install(mutation_journal::adapt(other, rig.temp.filePath("other/journal")));
        copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
        const auto back = qScopeGuard([] { copy_safety::sweepClockAheadForTesting = 0; });
        const auto taken = std::make_shared<QStringList>(); // written by the sweep's thread, read when that is done
        copy_safety::setFaultHookForTesting([taken](FaultPoint point, const QString& at, qint64) {
            if (point == FaultPoint::RemoveLeftover) taken->append(QFileInfo(at).fileName());
            return false;
        });
        Transfer later(rig);
        QVERIFY(later.run({files.at(1)}, CopyMoveService::TransferMode::Copy));
        copy_safety::setFaultHookForTesting({});
        QCOMPARE(*taken, QStringList{QFileInfo(leftover).fileName()}); // it did look, and didn't even try the kept one
        QVERIFY(!QFile::exists(leftover));
        QCOMPARE(bytesOf(path), bytes);
        // The person renames it, and may do with it what they like.
        QVERIFY(copy_safety::renameNoReplace(path, to + "/found.jpg"));
        QCOMPARE(bytesOf(to + "/found.jpg"), bytes);
        QVERIFY(clearMark(to + "/found.jpg"));
        QVERIFY(QFile::remove(to + "/found.jpg"));
    }
    // A leftover goes only when both of its own times are a day old. The clock isn't moved for these, the times are.
    void aLeftoverIsADayOld_data() {
        QTest::addColumn<int>("created"); // minutes ago
        QTest::addColumn<int>("changed");
        QTest::addColumn<bool>("goes");
        constexpr int day = 24 * 60;
        QTest::newRow("both older") << day + 10 << day + 10 << true;
        QTest::newRow("made just now") << 0 << 3 * day << false;
        QTest::newRow("made almost a day ago") << day - 10 << 3 * day << false;
        QTest::newRow("changed just now") << 3 * day << 0 << false;
        QTest::newRow("changed almost a day ago") << 3 * day << day - 10 << false;
    }
    void aLeftoverIsADayOld() {
#ifndef Q_OS_WIN
        QSKIP("only Windows lets a program set these times; almostADay covers the limit here");
#else
        QFETCH(int, created);
        QFETCH(int, changed);
        QFETCH(bool, goes);
        QTemporaryDir temp;
        const QString path = temp.filePath("sub/.~gl0123abcd.tmp");
        QVERIFY(QDir().mkpath(temp.filePath("sub")));
        writeBytes(path, "nobody's");
        const auto ago = [](int minutes) { // in Windows' unit, 100 ns since 1601
            LARGE_INTEGER time;
            time.QuadPart = (QDateTime::currentMSecsSinceEpoch() - minutes * 60000LL + 11644473600000) * 10000;
            return time;
        };
        FILE_BASIC_INFO wanted{}, now{};
        wanted.CreationTime = ago(created);
        wanted.ChangeTime = ago(changed);
        wanted.LastAccessTime = wanted.LastWriteTime = ago(10 * 24 * 60);
        const HANDLE file = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()), FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES,
                                        FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(file != INVALID_HANDLE_VALUE);
        const bool set = SetFileInformationByHandle(file, FileBasicInfo, &wanted, sizeof wanted);
        CloseHandle(file);
        QVERIFY(set);
        const HANDLE again = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()), FILE_READ_ATTRIBUTES,
                                         FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        const bool read = again != INVALID_HANDLE_VALUE && GetFileInformationByHandleEx(again, FileBasicInfo, &now, sizeof now);
        if (again != INVALID_HANDLE_VALUE) CloseHandle(again);
        QVERIFY(read);
        QCOMPARE(now.CreationTime.QuadPart, wanted.CreationTime.QuadPart);
        QCOMPARE(now.ChangeTime.QuadPart, wanted.ChangeTime.QuadPart);
        QCOMPARE(copy_safety::removeStaleTemporaries(temp.filePath("sub")), int(goes));
        QCOMPARE(QFile::exists(path), !goes);
#endif
    }
    void almostADay_data() {
        QTest::addColumn<int>("minutes");
        QTest::addColumn<bool>("goes");
        QTest::newRow("ten minutes short") << 24 * 60 - 10 << false;
        QTest::newRow("ten minutes over") << 24 * 60 + 10 << true;
    }
    void almostADay() {
        QFETCH(int, minutes);
        QFETCH(bool, goes);
        Rig rig;
        const QString path = rig.file(".~gl0123abcd.tmp");
        writeBytes(path, "nobody's");
        copy_safety::sweepClockAheadForTesting = minutes * 60000LL;
        const auto back = qScopeGuard([] { copy_safety::sweepClockAheadForTesting = 0; });
        QCOMPARE(copy_safety::removeStaleTemporaries(rig.media()), int(goes));
        QCOMPARE(QFile::exists(path), !goes);
    }
    // "trip." can reach the folder "trip". Nothing is named, replaced or cleaned up through such a path, whoever asks.
    void aNameThatEndsInADotIsLeftAlone() {
#ifndef Q_OS_WIN
        QSKIP("such a name is an ordinary one here");
#else
        Rig rig;
        QVERIFY(QDir().mkpath(rig.file("trip")));
        const QString leftover = rig.file("trip/.~gl0123abcd.tmp"), partial = rig.file(".~gl4567abcd.tmp");
        writeBytes(leftover, "nobody's");
        writeBytes(partial, "new");
        writeBytes(rig.file("trip/a.xmp"), "old");
        copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
        const auto back = qScopeGuard([] { copy_safety::sweepClockAheadForTesting = 0; });
        QCOMPARE(copy_safety::removeStaleTemporaries(rig.file("trip.")), 0);
        QVERIFY(QFile::exists(leftover));
        QString error;
        QVERIFY(!copy_safety::placeNewFile(partial, rig.file("trip./b.xmp"), &error));
        QVERIFY2(error.contains("ends in a dot or a space"), qPrintable(error));
        QVERIFY(!copy_safety::replaceFileAtomically(partial, rig.file("trip/a.xmp"), &error, nullptr, rig.file("trip./.~gb0123abcd.tmp")));
        QVERIFY(QFile::exists(partial));
        QCOMPARE(entriesIn(rig.file("trip")).size(), 2);
        QCOMPARE(bytesOf(rig.file("trip/a.xmp")), QByteArray("old"));
#endif
    }
    // Nobody can keep a copy that is still open from getting its name. On a volume that can't rename an open file it is closed first, and then
    // another program, such as a virus scanner, may have it open and not let it be renamed or removed.
    void aProgramThatHasTheCopyOpen_data() {
        QTest::addColumn<CopyMoveService::TransferMode>("mode");
        QTest::addColumn<QString>("until");
        for (const auto mode : {CopyMoveService::TransferMode::Copy, CopyMoveService::TransferMode::Move})
            for (const char* until : {"never", "soon", "after we gave up", "the end"})
                QTest::addRow("%s, %s", mode == CopyMoveService::TransferMode::Copy ? "copy" : "move", until) << mode << QString(until);
    }
    void aProgramThatHasTheCopyOpen() {
#ifndef Q_OS_WIN
        QSKIP("an open file can be renamed and removed here");
#else
        QFETCH(CopyMoveService::TransferMode, mode);
        QFETCH(QString, until);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(1);
        const QByteArray bytes = bytesOf(files.at(0));
        const auto patience = qScopeGuard([before = copy_safety::patienceMs.load()] { copy_safety::patienceMs = before; });
        copy_safety::patienceMs = until == "soon" ? 20000 : 50;
        HANDLE open = INVALID_HANDLE_VALUE;
        std::mutex mutex;
        const auto close = [&] { const std::lock_guard lock(mutex); if (open != INVALID_HANDLE_VALUE) CloseHandle(std::exchange(open, INVALID_HANDLE_VALUE)); };
        const auto closed = qScopeGuard(close);
        QString partial;
        bool opened = false;
        QObject here;
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            if (point == (until == "never" ? FaultPoint::AfterChunk : FaultPoint::RenameClosed)) {
                partial = t.to + "/" + entriesIn(t.to).value(0);
                const std::lock_guard lock(mutex);
                open = CreateFileW(reinterpret_cast<const wchar_t*>(partial.utf16()), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
                opened = open != INVALID_HANDLE_VALUE;
                if (until == "soon") QMetaObject::invokeMethod(&here, [&] { QTimer::singleShot(150, &here, close); }, Qt::QueuedConnection);
            }
            if (point == FaultPoint::RemovePartial && until == "after we gave up") close();
            return point == FaultPoint::BeforeRename || (point == FaultPoint::RenameOpen && until != "never");
        });
        QVERIFY(t.run(files, mode));
        QCOMPARE(opened, until != "never");
        QVERIFY(copy_safety::isTemporaryName(QFileInfo(partial).fileName()));
        if (until == "soon" || until == "never") {
            QCOMPARE(t.failed, 0);
            QCOMPARE(entriesIn(t.to), QStringList{"p000.jpg"});
            QCOMPARE(bytesOf(t.to + "/p000.jpg"), bytes);
            QCOMPARE(QFile::exists(files.at(0)), mode == CopyMoveService::TransferMode::Copy);
            return;
        }
        QCOMPARE(t.failed, 1);
        QCOMPARE(bytesOf(files.at(0)), bytes);
        QCOMPARE(read(*rig.journal).at(0).items.at(0).outcome->outcome, Outcome::InUse);
        const QString message = t.errors.value("p000.jpg");
        if (until == "after we gave up") {
            QVERIFY2(message.startsWith("InUse: "), qPrintable(message));
            QVERIFY(entriesIn(t.to).isEmpty());
        } else {                                     // it can't be removed either, so the message names it
            QVERIFY2(message.startsWith("CopyInUse: ") && message.contains(QFileInfo(partial).fileName()), qPrintable(message));
            QCOMPARE(entriesIn(t.to), QStringList{QFileInfo(partial).fileName()});
        }
#endif
    }
    // Only writing the outcomes fails, and the journal works again right after. The record must not say that it is finished.
    void aRecordThatLostAnOutcomeIsNotFinished() {
        Rig rig;
        rig.install();
        auto service = rig.deleter();
        bool armed = false;
        journal::detail::setHookForTesting([&](Point p, const QString&) { return p == Point::Append && std::exchange(armed, false); });
        rig.trash->before = [&](int n) { armed = n == 3; };
        QSignalSpy ready(service.get(), &FileOperationService::planReady), done(service.get(), &FileOperationService::finished);
        service->plan(rig.photos(3), "grid");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(service->confirm(ready.at(0).at(0).toULongLong()));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QVERIFY(!armed);
        QCOMPARE(read(*rig.journal).at(0).summary.state, State::Interrupted);
        const auto report = rig.journal->reconcile();
        QCOMPARE(report.operations.size(), 1u);
        QCOMPARE(report.operations[0].resolvedDone, 3u);
    }
    void copyingAsksOnceWhenItCannotBeRecorded_data() {
        QTest::addColumn<QString>("reason");
        for (const char* reason : {"folder", "disk-full", "too-large", "journal-full"}) QTest::newRow(reason) << QString(reason);
    }
    void copyingAsksOnceWhenItCannotBeRecorded() {
        QFETCH(QString, reason);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(2);
        QSignalSpy ready(&t.service, &CopyMoveService::transferPlanReady), done(&t.service, &CopyMoveService::batchFinished);
        const quint64 first = t.service.planTransfer(files, t.to, CopyMoveService::TransferMode::Move, "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(!planned(ready).contains("unrecorded"));
        const auto back = qScopeGuard([room = mutation_journal::detail::leastRoom.load()] { mutation_journal::detail::leastRoom = room; });
        if (reason == "disk-full") mutation_journal::detail::leastRoom = std::numeric_limits<qint64>::max();
        if (reason == "too-large") journal::detail::limits().operationBytes = 1000;
        else if (reason == "journal-full") journal::detail::limits().journalBytes = 1000;
        else journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
        QVERIFY(t.service.confirmTransfer(first, CopyMoveService::CollisionPolicy::RenameBoth, false));
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(done.isEmpty());
        QVERIFY(!t.service.active());
        QVERIFY(entriesIn(t.to).isEmpty());
        const QVariantMap again = planned(ready);
        QVERIFY(again.value("unrecorded").toBool());
        QCOMPARE(again.value("unrecordedReason").toString(), reason);
        QCOMPARE(again.value("unrecordedText").toString(), mutation_journal::unrecordedText(reason));
        QVERIFY(again.value("unrecordedText").toString().startsWith(kNotice + ' '));      // the reason follows
        QCOMPARE(again.value("replaces").toULongLong(), first);
        QVERIFY(t.service.confirmTransfer(again.value("id").toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth, false));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QCOMPARE(entriesIn(t.to).size(), 2);
        QVERIFY(ready.isEmpty());
    }
    void cancelDuringACopy() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::AfterChunk && path.endsWith("p002.jpg")) t.service.cancel();
            return false;
        });
        QVERIFY(t.run(rig.photos(70, 100 * 1024), CopyMoveService::TransferMode::Copy));
        QCOMPARE(entriesIn(t.to), (QStringList{"p000.jpg", "p001.jpg"}));
        const auto r = read(*rig.journal).at(0);
        QCOMPARE(r.summary.state, State::Cancelled);
        QCOMPARE(r.items.size(), 64u);               // nothing beyond the batch that was running
        QCOMPARE(r.summary.done, 2u);
        for (std::size_t i = 2; i < r.items.size(); ++i) QCOMPARE(r.items[i].outcome->outcome, Outcome::Cancelled);
    }
    void foldersAreRecorded() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const auto tree = [&](const QString& name) {
            QDir().mkpath(rig.file(name + "/inner"));
            writeBytes(rig.file(name + "/a.jpg"), "a");
            writeBytes(rig.file(name + "/inner/b.jpg"), "b");
            return QStringList{rig.file(name)};
        };
        const auto kinds = [&] {
            QStringList out;
            const auto all = read(*rig.journal);
            for (const auto& item : all.at(0).items)
                out << QStringLiteral("%1 %2 %3").arg(int(item.intent.kind)).arg(item.intent.target.mid(t.to.size() + 1)).arg(int(item.outcome->outcome));
            return out;
        };
        const int folder = int(Kind::CreateFolder), copy = int(Kind::Copy), move = int(Kind::Move), ok = int(Outcome::Done);
        QVERIFY(t.run(tree("One"), CopyMoveService::TransferMode::Copy));
        QCOMPARE(kinds(), (QStringList{QString("%1 One %2").arg(folder).arg(ok), QString("%1 One/a.jpg %2").arg(copy).arg(ok),
                                       QString("%1 One/inner %2").arg(folder).arg(ok), QString("%1 One/inner/b.jpg %2").arg(copy).arg(ok)}));
        QVERIFY(t.run(tree("Two"), CopyMoveService::TransferMode::Move));
        QCOMPARE(kinds(), (QStringList{QString("%1 Two %2").arg(move).arg(ok)}));
        QCOMPARE(read(*rig.journal).at(0).items.at(0).outcome->undo, std::uint32_t(UndoCapability::ReverseMove));
        // What comes after a folder is recorded after the folder's contents.
        writeBytes(rig.file("z.jpg"), "z");
        QVERIFY(t.run(tree("Five") << rig.file("z.jpg"), CopyMoveService::TransferMode::Copy));
        QCOMPARE(kinds().size(), 5);
        QCOMPARE(kinds().last(), QString("%1 z.jpg %2").arg(copy).arg(ok));
        // To another drive: file by file.
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString&, qint64) { return point == FaultPoint::BeforeRename; });
        QVERIFY(t.run(tree("Three"), CopyMoveService::TransferMode::Move));
        QVERIFY(!QFile::exists(rig.file("Three")));
        QCOMPARE(bytesOf(t.to + "/Three/inner/b.jpg"), QByteArray("b"));
        quint32 done = 0;
        for (const Recorded& r : read(*rig.journal)) {
            QVERIFY(r.summary.state == State::Completed);
            for (const auto& item : r.items) done += item.intent.target.contains("/Three") && item.outcome->outcome == Outcome::Done;
        }
        QCOMPARE(done, 4u);
    }
    void partialsOfAnotherWindow() {
        Rig rig;
        Transfer t(rig);
        const QString other = t.to + "/.~gl0123abcd.tmp";
        writeBytes(other, "being written");
        const QStringList files = rig.photos(4);
        QVERIFY(t.run({files.at(0)}, CopyMoveService::TransferMode::Copy));
        QVERIFY(QFile::exists(other));               // no record names it, but it is younger than 24 hours
        rig.install();
        {
            Transfer next(rig);
            QVERIFY(next.run({files.at(1)}, CopyMoveService::TransferMode::Copy));
            QVERIFY(QFile::exists(other));
        }
        copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
        const auto back = qScopeGuard([] { copy_safety::sweepClockAheadForTesting = 0; });
        QVERIFY(t.run({files.at(2)}, CopyMoveService::TransferMode::Copy));
        QVERIFY(QFile::exists(other));               // this session has looked through the folder already
        Transfer nextSession(rig);
        QVERIFY(nextSession.run({files.at(3)}, CopyMoveService::TransferMode::Copy));
        QVERIFY(!QFile::exists(other));              // a leftover that surely nobody needs goes, records or not
    }
    // The folder is looked through after the transfer, not while somebody waits for it, and closing doesn't wait for it either.
    void aTransferDoesNotWaitForTheSweep() {
        Rig rig;
        rig.install();                               // the sweep needs the journal, also in the two tests below
        const QStringList files = rig.photos(2);
        Sweeping sweep(rig);
        auto service = std::make_unique<CopyMoveService>();
        QSignalSpy done(service.get(), &CopyMoveService::batchFinished);
        for (int i = 0; i < 2; ++i) {
            service->enqueueTransfer({files.at(i)}, sweep.to, CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), i + 1, 20000);
            QCOMPARE(done.at(i).at(1).toInt(), 1);
        }
        QVERIFY(sweep.reached());
        QCOMPARE(copy_safety::sweepsPendingForTesting.load(), 1);
        QElapsedTimer closing;
        closing.start();
        service.reset();
        QVERIFY2(closing.elapsed() < 5000, qPrintable(QString::number(closing.elapsed())));
        QVERIFY(sweep.finish());
        QCOMPARE(sweep.left(), 3);                   // not even the one it was about to remove
    }
    // Closing asks the sweep to stop and waits for the file it is at, but not for a drive that doesn't answer. What is left behind then owns all
    // it uses: here even the journal and the journal's folder are gone before it goes on.
    void closingInTheMiddleOfASweep_data() {
        QTest::addColumn<bool>("answers");
        QTest::newRow("the file is done soon") << true;
        QTest::newRow("the drive doesn't answer") << false;
    }
    void closingInTheMiddleOfASweep() {
        QFETCH(bool, answers);
        Rig rig;
        const QStringList files = rig.photos(1);
        rig.install();
        Sweeping sweep(rig);
        auto t = std::make_unique<Transfer>(rig);
        QSignalSpy done(&t->service, &CopyMoveService::batchFinished);
        t->service.enqueueTransfer({files.at(0)}, sweep.to, CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QVERIFY(sweep.reached());
        if (answers) {
            sweep.gate->slow = true;
            sweep.release();
        }
        t.reset();
        QCOMPARE(copy_safety::sweepsPendingForTesting.load(), answers ? 0 : 1);
        if (!answers) {
            mutation_journal::install(nullptr);
            rig.journal.reset();
            QVERIFY(QDir(rig.journalDir()).removeRecursively());
            QVERIFY(sweep.finish());
            QCOMPARE(sweep.left(), 3);
        }
    }
    // The program ends while a sweep hangs, and the drive answers only after everything static is gone.
    void theProgramEndsInTheMiddleOfASweep() {
        Rig rig;
        const QStringList files = rig.photos(1);
        const QString to = rig.temp.filePath("to");
        QDir().mkpath(to);
        writeBytes(to + "/.~gl0123abcd.tmp", "nobody's");
        QProcess p;
        p.start(QCoreApplication::applicationFilePath(), {"--serve", rig.journalDir(), rig.media(), "exit-in-a-sweep"});
        QVERIFY(p.waitForFinished(60000));
        QCOMPARE(p.exitStatus(), QProcess::NormalExit);
        QCOMPARE(p.exitCode(), 5);
        QVERIFY(QFile::exists(to + "/.~gl0123abcd.tmp"));
        QCOMPARE(bytesOf(to + "/p000.jpg"), bytesOf(files.at(0)));
    }
    // Between the decision that nobody needs a file and its removal, anything can happen to it.
    void aLeftoverIsLookedAtAgainBeforeItGoes_data() {
        QTest::addColumn<QString>("meanwhile");
        QTest::addColumn<bool>("goes");
        QTest::newRow("nothing") << "nothing" << true;
        QTest::newRow("it was written to") << "written" << false;
        QTest::newRow("another file has the name") << "replaced" << false;
        QTest::newRow("somebody has it open for writing") << "open" << false;
        QTest::newRow("a transfer runs in the folder") << "transfer" << true;
    }
    void aLeftoverIsLookedAtAgainBeforeItGoes() {
        QFETCH(QString, meanwhile);
        QFETCH(bool, goes);
        Rig rig;
        rig.install();
        const QStringList files = rig.photos(2, 200000);
        Sweeping sweep(rig, 1);
        const QString leftover = sweep.leftovers.at(0);
        CopyMoveService service;
        QSignalSpy done(&service, &CopyMoveService::batchFinished);
        const auto copy = [&](int i) { service.enqueueTransfer({files.at(i)}, sweep.to, CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth); };
        copy(0);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QVERIFY(sweep.reached());
        QFile open(leftover);
        if (meanwhile == "written" || meanwhile == "open") {
            QVERIFY(open.open(QIODevice::Append));
            if (meanwhile == "written") { open.write("more"); open.close(); }
#ifndef Q_OS_WIN
            else QVERIFY(::flock(open.handle(), LOCK_EX | LOCK_NB) == 0);   // as a running copy does
#endif
        } else if (meanwhile == "replaced") {
            QVERIFY(QFile::rename(leftover, rig.temp.filePath("aside"))); // keeps the first one, so that its file number isn't used again
            QVERIFY(writeBytes(leftover, "nobody's"));
        } else if (meanwhile == "transfer") {
            sweep.holdCopy();                        // the sweep goes on while this copy is half done
            copy(1);
            QVERIFY(sweep.copyReached());
        }
        QVERIFY(sweep.finish());
        QCOMPARE(QFile::exists(leftover), !goes);
        if (meanwhile != "transfer") return;
        sweep.releaseCopy();
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 20000);
        QCOMPARE(done.at(1).at(1).toInt(), 1);
        QCOMPARE(bytesOf(sweep.to + "/p001.jpg"), bytesOf(files.at(1)));
    }
    // Another window is in the middle of a copy that is a day old, and no journal says so.
    void aRunningCopyOfAnotherWindowIsNoLeftover() {
        Rig rig;
        rig.install();                               // the other window has none, so no record names its copy
        const QStringList files = rig.photos(2, 200000);
        const QString to = rig.temp.filePath("to");
        QDir().mkpath(to);
        QProcess other;
        other.start(QCoreApplication::applicationFilePath(), {"--serve", rig.journalDir(), rig.media(), "hang-in-a-copy"});
        const auto end = qScopeGuard([&] { other.kill(); other.waitForFinished(20000); });
        const auto partials = [&] { const QStringList all = entriesIn(to); return std::count_if(all.begin(), all.end(), copy_safety::isTemporaryName); };
        QVERIFY(QTest::qWaitFor([&] { return other.canReadLine() || (other.waitForReadyRead(100), other.canReadLine()); }, 30000));
        QCOMPARE(partials(), 1);
        copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
        const auto back = qScopeGuard([] { copy_safety::sweepClockAheadForTesting = 0; });
        {
            Transfer t(rig);
            QVERIFY(t.run({files.at(1)}, CopyMoveService::TransferMode::Copy));
        }
        other.kill();
        QVERIFY(other.waitForFinished(20000));
        QCOMPARE(partials(), 1);                     // looked at now, since Windows would keep a deleted file until its last user ends
        Transfer t(rig);
        QVERIFY(t.run({files.at(1)}, CopyMoveService::TransferMode::Copy));
        QCOMPARE(partials(), 0);                     // now it is one
    }
    // A journal that can't take another record can still be read, and one of its records may be all that names an old partial.
    void aFullJournalKeepsThePartialsItNames() {
        Rig rig;
        Transfer t(rig);
        const QStringList files = rig.photos(5);
        const QString named = t.to + "/.~gl0123abcd.tmp", unnamed = t.to + "/.~gl4567abcd.tmp";
        const auto both = [&] { return std::pair(QFile::exists(named), QFile::exists(unnamed)); };
        writeBytes(named, "all that is left of a photo");
        writeBytes(unnamed, "nobody's");
        rig.install();
        {
            OperationHeader header;
            header.kind = Kind::Copy; header.itemCount = 1; header.totalPathBytes = 2000;
            auto operation = rig.journal->begin(header, nullptr);
            std::error_code error;
            ItemIntent intent;
            intent.kind = Kind::Copy;
            intent.source = mutation_journal::snapshotOf(*snapshotTarget(assets::detail::nativePath(files.at(2)), error));
            intent.target = t.to + "/p002.jpg";
            intent.partialPath = named;
            QVERIFY(operation && operation->recordIntents({intent}).code == Code::Ok);
        }
        copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
        const auto back = qScopeGuard([] { copy_safety::sweepClockAheadForTesting = 0; });
        journal::detail::limits().operationBytes = 1000;
        QSignalSpy ready(&t.service, &CopyMoveService::transferPlanReady), done(&t.service, &CopyMoveService::batchFinished);
        const quint64 first = t.service.planTransfer({files.at(0)}, t.to, CopyMoveService::TransferMode::Copy, "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        ready.clear();
        QVERIFY(t.service.confirmTransfer(first, CopyMoveService::CollisionPolicy::RenameBoth, false));
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        const QVariantMap again = planned(ready);
        QVERIFY(again.value("unrecorded").toBool());
        QVERIFY(t.service.confirmTransfer(again.value("id").toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth, false));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QTRY_COMPARE_WITH_TIMEOUT(copy_safety::sweepsPendingForTesting.load(), 0, 20000);
        QVERIFY(QFile::exists(t.to + "/p000.jpg"));
        QCOMPARE(both(), std::pair(true, false));
        // A record with an unreadable part might name any of them.
        writeBytes(unnamed, "nobody's");
        const QDir records(rig.journalDir(), "op-*.gjl");
        const QString record = records.filePath(records.entryList(QDir::Files).at(0));
        const QByteArray intact = bytesOf(record);
        QByteArrayList lines = intact.split('\n');
        lines[1][10] = 'X';
        writeBytes(record, lines.join('\n'));
        const QStringList all{named, unnamed};
        QCOMPARE(mutation_journal::unnamedNow()(all, {}), QStringList());
        writeBytes(record, intact);
        QCOMPARE(mutation_journal::unnamedNow()(all, {}), QStringList{unnamed});
        // So might one whose end is lost, which only a kept copy that it doesn't mention shows, and one of a newer version.
        const QString stray = rig.journalDir() + "/pre-" + QFileInfo(record).completeBaseName().mid(3) + "-7.bin";
        writeBytes(stray, "a copy");
        QCOMPARE(mutation_journal::unnamedNow()(all, {}), QStringList());
        QVERIFY(QFile::remove(stray));
        QCOMPARE(mutation_journal::unnamedNow()(all, {}), QStringList{unnamed});
        lines = intact.split('\n');
        QJsonObject header;
        QVERIFY(journal::detail::openLine(lines[0], &header));
        header.remove("crc");
        header["v"] = kSchemaVersion + 1;
        lines[0] = journal::detail::sealLine(header).chopped(1);
        writeBytes(record, lines.join('\n'));
        QCOMPARE(mutation_journal::unnamedNow()(all, {}), QStringList());
        writeBytes(record, intact);
        // So might the records in a folder that can't be opened. The sweep needs the journal: without one that can be used nothing goes.
        mutation_journal::install(mutation_journal::adapt(nullptr, rig.journalDir()));
        Transfer second(rig), third(rig);            // a folder is swept once per service
        QVERIFY(second.run({files.at(1)}, CopyMoveService::TransferMode::Copy));
        QCOMPARE(both(), std::pair(true, true));
        mutation_journal::install(mutation_journal::adapt(nullptr, rig.temp.filePath("no journal here")));
        QVERIFY(third.run({files.at(3)}, CopyMoveService::TransferMode::Copy));
        QCOMPARE(both(), std::pair(true, true));
        mutation_journal::install(nullptr);
        Transfer fourth(rig), fifth(rig);
        QVERIFY(fourth.run({files.at(4)}, CopyMoveService::TransferMode::Copy));
        QCOMPARE(both(), std::pair(true, true));
        // With it, what no record names goes again, and only that.
        journal::detail::limits() = {};
        mutation_journal::install(mutation_journal::adapt(rig.journal, rig.journalDir()));
        QVERIFY(fifth.run({files.at(4)}, CopyMoveService::TransferMode::Copy));
        QCOMPARE(both(), std::pair(true, false));
    }
    // Recorded or not, the original goes only after its copy is complete and on the disk.
    void anUnrecordedMoveToAnotherDriveIsVerifiedFirst() {
        Rig rig;
        mutation_journal::install(mutation_journal::adapt(nullptr, rig.journalDir()));
        Transfer t(rig);
        const QStringList files = rig.photos(2);
        const QByteArray bytes = bytesOf(files.at(1));
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString&, qint64) { return point == FaultPoint::BeforeRename || point == FaultPoint::Sync; });
        QVERIFY(t.run({files.at(0)}, CopyMoveService::TransferMode::Move));
        QCOMPARE(t.failed, 1);
        QVERIFY(QFile::exists(files.at(0)));
        QVERIFY(entriesIn(t.to).isEmpty());
        QStringList steps;
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::Sync) steps << "sync";
            if (point == FaultPoint::SyncName && QFile::exists(t.to + "/p001.jpg")) steps << "sync the name";
            if (point == FaultPoint::RemoveSource) steps << (bytesOf(t.to + "/p001.jpg") == bytes ? "remove, copy complete" : "remove");
            return point == FaultPoint::BeforeRename;
        });
        QVERIFY(t.run({files.at(1)}, CopyMoveService::TransferMode::Move));
        QStringList expected{"sync", "remove, copy complete"};
#ifdef Q_OS_WIN
        expected.insert(1, "sync the name");         // elsewhere its folder is synced (aMoveIsOnTheDiskBeforeItsSourceGoes)
#endif
        QCOMPARE(steps, expected);
        QVERIFY(!QFile::exists(files.at(1)));
        QCOMPARE(bytesOf(t.to + "/p001.jpg"), bytes);
    }
    // ---- a copy counts as done once the drive has it ----
    void aCopyIsOnTheDriveBeforeItCounts_data() {
        QTest::addColumn<QString>("what");
        QTest::addColumn<bool>("journaled");
        for (const char* what : {"copy", "kept copy", "replace"}) for (const bool journaled : {true, false})
            QTest::addRow("%s, %s", what, journaled ? "with a journal" : "without") << QString(what) << journaled;
    }
    void aCopyIsOnTheDriveBeforeItCounts() {
        QFETCH(QString, what);
        QFETCH(bool, journaled);
        Rig rig;
        if (journaled) rig.install();
        const QStringList files = rig.photos(1);
        const QByteArray bytes = bytesOf(files.at(0));
        const QString to = QDir::cleanPath(rig.temp.filePath("to")), target = to + "/p000.jpg";
        QDir().mkpath(to);
        if (what == "replace") writeBytes(target, "older");
        QMutex mutex;
        QStringList steps;
        bool onTheGuiThread = false, saving = false;
        const auto step = [&](const QString& name) {
            const QMutexLocker lock(&mutex);
            saving = saving || name == "contents";
            if (saving && (steps.isEmpty() || steps.last() != name)) steps << name;
        };
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            const bool flush = point == FaultPoint::Sync || point == FaultPoint::SyncName || point == FaultPoint::SyncFolder;
            if (flush && QThread::currentThread() == qApp->thread()) onTheGuiThread = true;
            if (point == FaultPoint::Sync) step(QFile::exists(target) && bytesOf(target) != "older" ? "contents, too late" : "contents");
            if (point == FaultPoint::SyncName) step(path == target && QFileInfo(target).size() == bytes.size() ? "name" : "name of something else"); // still open, so not readable
            if (point == FaultPoint::SyncFolder) step(bytesOf(target) == bytes ? "folder" : "folder, too early");
            if (point == FaultPoint::Place && what == "kept copy" && QFile::exists(files.at(0))) return QFile::remove(files.at(0)); // so this copy is the last one
            return false;
        });
        journal::detail::setHookForTesting([&](Point point, const QString&) { if (point == Point::Append) step("journal"); return false; });
        CopyMoveService service;
        QObject::connect(&service, &CopyMoveService::itemFinished, &service, [&] { step("reported"); });
        QSignalSpy done(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer(files, to, CopyMoveService::TransferMode::Copy, what == "replace" ? CopyMoveService::CollisionPolicy::Overwrite : CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        copy_safety::setFaultHookForTesting({});
        journal::detail::setHookForTesting({});
        QCOMPARE(bytesOf(target), bytes);
        QCOMPARE(finished.at(0).at(2).toBool(), what != "kept copy");
        QStringList expected{"contents", "folder", "journal", "reported"};
#ifdef Q_OS_WIN
        expected.insert(1, "name");
        if (what == "replace") expected.removeAll("folder"); // the flush of the file covers its name
#endif
        if (!journaled || what == "replace") expected.removeAll("journal"); // a replace isn't recorded yet
        // The end of the operation is recorded after its last item, at about the time that this one is reported.
        QMutexLocker lock(&mutex);
        const qsizetype reported = steps.indexOf("reported");
        QVERIFY(reported > 0);
        steps.resize(reported + 1);
        QCOMPARE(steps, expected);
        QVERIFY(!onTheGuiThread);
        lock.unlock();
        if (journaled && what == "copy") QCOMPARE(read(*rig.journal).at(0).items.at(0).outcome->outcome, Outcome::Done);
    }
    void aCopyThatTheDriveDidNotSaveIsNeverDone_data() {
        QTest::addColumn<int>("point");
        QTest::addColumn<QString>("what");
        for (const char* what : {"copy", "move", "read-only copy", "replace", "moving replace"}) {
            QTest::addRow("contents, %s", what) << int(FaultPoint::Sync) << QString(what);
#ifdef Q_OS_WIN
            QTest::addRow("name, %s", what) << int(FaultPoint::SyncName) << QString(what);
            if (QByteArray(what).endsWith("replace")) continue;
#endif
            QTest::addRow("folder, %s", what) << int(FaultPoint::SyncFolder) << QString(what);
        }
    }
    void aCopyThatTheDriveDidNotSaveIsNeverDone() {
        QFETCH(int, point);
        QFETCH(QString, what);
        Rig rig;
        rig.install();
        const QStringList files = rig.photos(1);
        const QByteArray bytes = bytesOf(files.at(0));
        const bool replace = what.endsWith("replace");
        const QString to = QDir::cleanPath(rig.temp.filePath("to")), target = to + "/p000.jpg";
        QDir().mkpath(to);
        if (replace) writeBytes(target, "older");
        if (what == "read-only copy") QVERIFY(QFile::setPermissions(files.at(0), QFile::ReadOwner | QFile::ReadUser));
        // A replace in one step would do on one drive, so the first one fails. The copy follows, as to another drive.
        std::atomic<bool> inOneStep = what == "moving replace";
        copy_safety::setFaultHookForTesting([&, point](FaultPoint at, const QString&, qint64) {
            return int(at) == point || at == FaultPoint::BeforeRename || (at == FaultPoint::Replace && inOneStep.exchange(false));
        });
        CopyMoveService service;
        QSignalSpy done(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer(files, to, what.startsWith("mov") ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy,
                                replace ? CopyMoveService::CollisionPolicy::Overwrite : CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        copy_safety::setFaultHookForTesting({});
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.at(0).at(2).toBool());
        QCOMPARE(bytesOf(files.at(0)), bytes);
        const QString message = finished.at(0).at(3).toString();
        if (!replace) {
            QCOMPARE(message, QString("Could not save the copy to disk. Source preserved."));
            QCOMPARE(entriesIn(to), QStringList{});
            const auto all = read(*rig.journal);
            QCOMPARE(all.size(), 1u);
            QCOMPARE(all.at(0).items.at(0).outcome->outcome, Outcome::Failed);
        } else {                                     // before the replace the old file stays, after it the new one
            const bool before = point == int(FaultPoint::Sync);
            QVERIFY2(before ? message == "Could not save the copy to disk. Source and destination preserved." : message.startsWith("CopyUnconfirmed: "), qPrintable(message));
            QCOMPARE(bytesOf(target), before ? QByteArray("older") : bytes);
            QCOMPARE(entriesIn(to), QStringList{"p000.jpg"});
        }
        if (what == "read-only copy") QVERIFY(clearMark(files.at(0)));
    }
    // Some network drives have no command for it. That is no error, so a copy works there as before; a move has to be sure.
    void aDriveThatCannotConfirmASave() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(3);
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString&, qint64) { return point == FaultPoint::SyncUnsupported || point == FaultPoint::BeforeRename; });
        QVERIFY(t.run(files.first(2), CopyMoveService::TransferMode::Copy));
        QCOMPARE(t.succeeded, 2);
        QVERIFY2(t.warnings.value("p000.jpg").startsWith("SavedUnconfirmed: copied"), qPrintable(t.warnings.value("p000.jpg")));
        QCOMPARE(t.warnings.size(), 1);              // said once for all of them
        QCOMPARE(bytesOf(t.to + "/p000.jpg"), bytesOf(files.at(0)));
        for (const auto& item : read(*rig.journal).at(0).items) QCOMPARE(item.outcome->outcome, Outcome::Done);
        QVERIFY(t.run({files.at(2)}, CopyMoveService::TransferMode::Move));
        QVERIFY2(t.errors.value("p002.jpg").startsWith("CannotConfirm: "), qPrintable(t.errors.value("p002.jpg")));
        QVERIFY(QFile::exists(files.at(2)));
        QCOMPARE(entriesIn(t.to), (QStringList{"p000.jpg", "p001.jpg"}));
    }
    // The drive couldn't tell at first, and reports an error later. That is the reason to give, so it is said once more.
    void anErrorReplacesAMilderReason() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(3);
        int started = 0;                             // files that are about to get their name
        copy_safety::setFaultHookForTesting([&started](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::Place) ++started;
            return (point == FaultPoint::SyncUnsupported && started < 2) || (point == FaultPoint::SyncFolder && started == 2);
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Copy));
        QCOMPARE(t.succeeded, 2);
        QCOMPARE(t.warnings.size(), 2);
        QVERIFY2(t.warnings.value("p000.jpg").startsWith("SavedUnconfirmed: copied"), qPrintable(t.warnings.value("p000.jpg")));
        QVERIFY2(t.errors.value("p001.jpg").startsWith("Could not save the copy"), qPrintable(t.errors.value("p001.jpg")));
        QVERIFY2(t.warnings.value("p002.jpg").startsWith("SavedUnconfirmed: FolderNotSaved: "), qPrintable(t.warnings.value("p002.jpg")));
    }
    // The answer is the same for every file, so the rest isn't copied only to be removed again. What was moved before stays moved.
    void aMoveStopsWhereNothingCanBeConfirmed_data() {
        QTest::addColumn<int>("confirmed");
        QTest::addColumn<bool>("large");
        QTest::newRow("from the first") << 0 << false;
        QTest::newRow("after the first") << 1 << false;
        QTest::newRow("while a large file is written") << 0 << true;
    }
    void aMoveStopsWhereNothingCanBeConfirmed() {
        QFETCH(int, confirmed);
        QFETCH(bool, large);
        const qint64 first = copy_safety::firstFlushBytes.exchange(256 << 10);
        const auto back = qScopeGuard([first] { copy_safety::firstFlushBytes = first; });
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(4, large ? 2 << 20 : 2000);
        qint64 written = 0;
        QStringList begun;                           // by the copying thread, read after it is done
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64 bytes) {
            if (point == FaultPoint::AfterChunk) { written = bytes; if (!begun.contains(path)) begun << path; }
            return point == FaultPoint::BeforeRename || (point == FaultPoint::SyncUnsupported && begun.size() > confirmed);
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Move));
        copy_safety::setFaultHookForTesting({});
        QCOMPARE(begun.size(), confirmed + 1);
        QCOMPARE(t.succeeded, confirmed);
        QCOMPARE(t.failed, 4 - confirmed);
        QCOMPARE(entriesIn(t.to), confirmed ? QStringList{"p000.jpg"} : QStringList{});
        if (large) QVERIFY(written < (2 << 20));
        const auto items = read(*rig.journal).at(0).items;
        for (int i = 0; i < 4; ++i) {
            QCOMPARE(QFile::exists(files.at(i)), i >= confirmed);
            if (i >= confirmed) QVERIFY(t.errors.value(QFileInfo(files.at(i)).fileName()).startsWith("CannotConfirm: "));
            QCOMPARE(items.at(std::size_t(i)).outcome->outcome, i < confirmed ? Outcome::Done : i == confirmed ? Outcome::Failed : Outcome::Cancelled);
        }
    }
    // Nothing of the folder was moved, so no empty one stays behind.
    void aFolderThatCannotBeConfirmedLeavesNothing_data() {
        QTest::addColumn<bool>("error");
        QTest::newRow("the drive can't tell") << false;
        QTest::newRow("the drive reports an error") << true;
    }
    void aFolderThatCannotBeConfirmedLeavesNothing() {
        QFETCH(bool, error);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QString album = rig.file("album");
        QVERIFY(QDir().mkpath(album + "/inner"));
        QVERIFY(writeBytes(album + "/inner/a.jpg", "a") && writeBytes(album + "/inner/b.jpg", "b"));
        bool file = false;                           // the folders are confirmed, the first file isn't
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            file |= point == FaultPoint::Sync;
            if (error) return point == FaultPoint::BeforeRename || (point == FaultPoint::SyncFolder && file && path.endsWith("/inner"));
            return point == FaultPoint::BeforeRename || (point == FaultPoint::SyncUnsupported && file);
        });
        QVERIFY(t.run({album}, CopyMoveService::TransferMode::Move));
        copy_safety::setFaultHookForTesting({});
        QCOMPARE(entriesIn(t.to), QStringList{});
        QVERIFY2(t.errors.value("album").startsWith(error ? "Could not save the copy to disk." : "CannotConfirm: "), qPrintable(t.errors.value("album")));
        QCOMPARE(bytesOf(album + "/inner/a.jpg"), QByteArray("a"));
        QCOMPARE(bytesOf(album + "/inner/b.jpg"), QByteArray("b"));
    }
    // The message says that it was removed again.
    void aNewFolderThatWasNotSavedGoesAgain() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QString album = rig.file("album");
        QVERIFY(QDir().mkpath(album) && writeBytes(album + "/a.jpg", "a"));
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) { return point == FaultPoint::SyncFolder && QDir::cleanPath(path) == t.to; });
        QVERIFY(t.run({album}, CopyMoveService::TransferMode::Copy));
        copy_safety::setFaultHookForTesting({});
        QCOMPARE(t.errors.value("album"), QString("Could not save the copy to disk. Source preserved."));
        QCOMPARE(entriesIn(t.to), QStringList{});
        QCOMPARE(bytesOf(album + "/a.jpg"), QByteArray("a"));
        QCOMPARE(read(*rig.journal).at(0).items.at(0).outcome->outcome, Outcome::Failed);
    }
    // After an error in the folder that a move goes to, the rest isn't tried. A copy goes on.
    void anErrorInTheFolderEndsAMove_data() {
        QTest::addColumn<QString>("first");
        QTest::addColumn<bool>("moves");
        for (const char* first : {"a photo", "a photo that is gone by then", "a folder"}) for (const bool moves : {true, false})
            QTest::addRow("%s, %s", moves ? "move" : "copy", first) << QString(first) << moves;
    }
    void anErrorInTheFolderEndsAMove() {
        QFETCH(QString, first);
        QFETCH(bool, moves);
        Rig rig;
        rig.install();
        Transfer t(rig);
        QStringList items = rig.photos(3);
        const QString photo = items.at(0), album = rig.file("album");
        const QByteArray bytes = bytesOf(photo);
        const bool folder = first == "a folder", gone = first == "a photo that is gone by then";
        if (folder) {
            QVERIFY(QDir().mkpath(album) && writeBytes(album + "/a.jpg", "a"));
            items[0] = album;
        }
        bool reported = false;                       // by the copying thread, read after it is done
        QStringList begun;
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::Read) begun << QFileInfo(path).fileName();
            if (point == FaultPoint::Place && gone && QFile::exists(photo)) return QFile::remove(photo); // so its copy is the last one, and stays
            if (point == FaultPoint::SyncFolder && QDir::cleanPath(path) == t.to && !std::exchange(reported, true)) return true;
            return point == FaultPoint::BeforeRename;
        });
        QVERIFY(t.run(items, moves ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy));
        QVERIFY(reported);
        QCOMPARE(t.succeeded, moves ? 0 : 2);
        if (!folder) QVERIFY(begun.contains("p000.jpg"));
        QCOMPARE(begun.contains("p001.jpg"), !moves);
        QStringList expected = gone ? QStringList{"p000.jpg"} : QStringList{};
        if (!moves) expected << "p001.jpg" << "p002.jpg";
        QCOMPARE(entriesIn(t.to), expected);
        if (gone) QCOMPARE(bytesOf(t.to + "/p000.jpg"), bytes);
        else if (folder) QCOMPARE(bytesOf(album + "/a.jpg"), QByteArray("a"));
        else QCOMPARE(bytesOf(photo), bytes);
        QVERIFY(QFile::exists(items.at(1)) && QFile::exists(items.at(2)));
        if (moves) {                                 // what wasn't tried has no copy that could have been removed
            const QString tried = t.errors.value(QFileInfo(items.at(0)).fileName());
            if (!gone) QCOMPARE(tried, QString("Could not save the copy to disk. Source preserved."));
            for (const char* name : {"p001.jpg", "p002.jpg"}) QVERIFY2(t.errors.value(name).startsWith("FolderNotSaved: "), qPrintable(t.errors.value(name)));
        }
    }
    // Cancel waits for a flush that is running, so what is written in between follows the drive. But every flush has a cost of its own, and a
    // drive where that is high must not become slow by many small ones. Calculated for a drive, so no time passes here.
    void aDriveIsNeitherSlowedNorWaitedFor_data() {
        QTest::addColumn<double>("cost"); QTest::addColumn<double>("mbPerSecond"); QTest::addColumn<int>("mb");
        QTest::addColumn<double>("atLeast"); QTest::addColumn<qint64>("longest");
        // 90 % of what steps of half a second reached: 99, 94, 86 and 76 MB/s.
        QTest::newRow("a flush costs 2 ms") << 2.0 << 100.0 << 1024 << 89.1 << qint64(500);
        QTest::newRow("a flush costs 20 ms") << 20.0 << 100.0 << 1024 << 84.6 << qint64(500);
        QTest::newRow("a flush costs 50 ms") << 50.0 << 100.0 << 1024 << 77.4 << qint64(500);
        QTest::newRow("a flush costs 100 ms") << 100.0 << 100.0 << 1024 << 68.4 << qint64(500);
        QTest::newRow("a slow stick") << 0.0 << 2.0 << 60 << 1.9 << qint64(1100);
        QTest::newRow("a slow stick, and a flush costs 100 ms") << 100.0 << 2.0 << 60 << 1.6 << qint64(1100);
    }
    void aDriveIsNeitherSlowedNorWaitedFor() {
        QFETCH(double, cost); QFETCH(double, mbPerSecond); QFETCH(int, mb); QFETCH(double, atLeast); QFETCH(qint64, longest);
        const Drive drive{cost, mbPerSecond};
        copy_safety::FlushStep step(1 << 20);
        qint64 left = qint64(mb) << 20, took = 0, most = 0;
        while (left > 0) {
            const qint64 written = (std::min)(left, step.bytes()), ms = drive.ms(written);
            step.measured(written, ms);
            took += ms; most = (std::max)(most, ms); left -= written;
        }
        const double speed = mb * 1000.0 / double(took);
        QVERIFY2(speed >= atLeast, qPrintable(QString("%1 MB/s").arg(speed)));
        QVERIFY2(most <= longest, qPrintable(QString("%1 ms").arg(most)));
    }
    // The step of a drive that has shown that it is fast, and what comes then.
    void aDriveThatBecomesSlowGetsSmallSteps_data() {
        QTest::addColumn<qint64>("written"); QTest::addColumn<int>("times"); QTest::addColumn<qint64>("ms"); QTest::addColumn<double>("keeps"); // of its step; 0: nothing but the least
        QTest::newRow("its fast part is full") << qint64(0) << 1 << qint64(7000) << 0.0;                  // 0: a whole step
        QTest::newRow("photos of less than 1 MB show it too") << qint64(900 << 10) << 4 << qint64(460) << 0.0;
        QTest::newRow("photos of less than 1 MB, as fast as before") << qint64(900 << 10) << 8 << qint64(29) << 0.9;
        QTest::newRow("a sidecar says nothing") << qint64(2048) << 8 << qint64(40) << 0.9;
        QTest::newRow("one uneven flush") << qint64(900 << 10) << 1 << qint64(300) << 0.49;            // at most halves it
    }
    void aDriveThatBecomesSlowGetsSmallSteps() {
        QFETCH(qint64, written); QFETCH(int, times); QFETCH(qint64, ms); QFETCH(double, keeps);
        const Drive drive{20, 100};
        copy_safety::FlushStep step(1 << 20);
        for (int i = 0; i < 12; ++i) step.measured(step.bytes(), drive.ms(step.bytes()));
        const qint64 before = step.bytes();
        QVERIFY2(before >= 10 << 20, qPrintable(QString::number(before)));
        for (int i = 0; i < times; ++i) step.measured(written > 0 ? written : step.bytes(), ms);
        if (keeps == 0) QCOMPARE(step.bytes(), qint64(1) << 20);
        else QVERIFY2(double(step.bytes()) >= double(before) * keeps, qPrintable(QString::number(step.bytes())));
    }
    // Many files are smaller than a step, so their only flush is the last one. The next file starts with what it showed.
    void theStepGoesOnFromFileToFile() {
        constexpr qint64 mb = 1 << 20;
        const qint64 first = copy_safety::firstFlushBytes.exchange(8 * mb);
        const auto back = qScopeGuard([first] { copy_safety::firstFlushBytes = first; });
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(3, int(2 * mb));
        QHash<QString, QList<qint64>> flushes;       // by the copying thread, read after it is done
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64 bytes) {
            if (point != FaultPoint::Sync) return false;
            flushes[QFileInfo(path).fileName()] << bytes;
            QThread::msleep(600); // sleep-ok: a slow drive, 2 MB take more than half a second
            return false;
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Copy));
        QCOMPARE(t.succeeded, 3);
        QCOMPARE(flushes.value("p000.jpg"), QList<qint64>{2 * mb});
        QCOMPARE(flushes.value("p001.jpg"), (QList<qint64>{mb, 2 * mb}));
        QCOMPARE(flushes.value("p002.jpg"), (QList<qint64>{mb, 2 * mb}));
    }
    // Closing waits for the copying thread, but not forever. Nothing is done then, and the next start finds everything.
    void closingWhileTheDriveDoesNotAnswer_data() {
        QTest::addColumn<QString>("flush");
        for (const char* flush : {"contents", "name"}) QTest::newRow(flush) << QString(flush);
    }
    void closingWhileTheDriveDoesNotAnswer() {
        QFETCH(QString, flush);
        Rig rig;
        const QStringList files = rig.photos(1, 100000);
        const QByteArray bytes = bytesOf(files.at(0));
        const QString to = rig.temp.filePath("to");
        QDir().mkpath(to);
        QVERIFY(rig.killed({"close-in-a-flush", flush}));
        QCOMPARE(bytesOf(files.at(0)), bytes);
        rig.install();
        QVERIFY(!read(*rig.journal).at(0).items.at(0).outcome);
        rig.journal->reconcile();
        QCOMPARE(bytesOf(files.at(0)), bytes);
        const auto outcome = read(*rig.journal).at(0).items.at(0).outcome;
        QVERIFY(outcome);
        if (flush == "contents") {                   // as if it had never started, and nothing is left
            QCOMPARE(outcome->outcome, Outcome::Pending);
            QCOMPARE(entriesIn(to), QStringList{});
        } else {                                     // both are there and whole, and the person decides
            QCOMPARE(outcome->outcome, Outcome::Unknown);
            QCOMPARE(entriesIn(to), QStringList{"p000.jpg"});
            QCOMPARE(bytesOf(to + "/p000.jpg"), bytes);
        }
    }
    void aNewFolderCountsOnceItIsSaved_data() {
        QTest::addColumn<bool>("error");
        QTest::addColumn<bool>("stays");
        QTest::newRow("the drive reports an error") << true << false;
        QTest::newRow("the drive reports an error, and it can't be removed again") << true << true;
#ifndef Q_OS_WIN                                     // there is nothing to ask there
        QTest::newRow("the drive can't tell") << false << false;
#endif
    }
    void aNewFolderCountsOnceItIsSaved() {
        QFETCH(bool, error);
        QFETCH(bool, stays);
        Rig rig;
        rig.install();
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        std::atomic<bool> again{false};
        copy_safety::setFaultHookForTesting([&, inIt = rig.file("Trip/theirs.txt")](FaultPoint point, const QString& path, qint64) {
            if (again) return false;
            if (stays && point == FaultPoint::SyncFolder) writeBytes(inIt, "another program's");
            return error ? point == FaultPoint::SyncFolder && QDir::cleanPath(path) == QDir::cleanPath(rig.media()) : point == FaultPoint::SyncUnsupported;
        });
        MutationService service;
        QSignalSpy done(&service, &MutationService::folderFinished);
        QVERIFY(service.startCreateFolder(rig.media(), "Trip") != 0);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        const QVariantMap result = done.at(0).at(1).toMap();
        QCOMPARE(result.value("success").toBool(), !error);
        QCOMPARE(result.value("error").toString().isEmpty(), !error);
        QCOMPARE(QFile::exists(rig.file("Trip")), !error || stays);
        QCOMPARE(result.value("left").toBool(), stays);
        if (stays) QCOMPARE(bytesOf(rig.file("Trip/theirs.txt")), QByteArray("another program's"));
        QCOMPARE(read(*rig.journal).at(0).items.at(0).outcome->outcome, error ? Outcome::Failed : Outcome::Done);
        QVERIFY(!result.contains("unconfirmed"));
        again = true;                                // after an error it is created, but it doesn't count as confirmed
        QVERIFY(service.startCreateFolder(rig.media(), "Second") != 0);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 20000);
        const QVariantMap second = done.at(1).at(1).toMap();
        QVERIFY(second.value("success").toBool() && QFileInfo(rig.file("Second")).isDir());
        QCOMPARE(second.value("unconfirmed").toBool(), error);
    }
    // A move confirms the name of its folder, once, whatever the answer is. After an error nothing more is tried.
    void aMoveSavesTheNameOfItsFolder_data() {
        QTest::addColumn<QString>("what");
        QTest::addColumn<int>("errors");
        for (const char* what : {"photos", "folders without files", "through a link"}) {
#ifdef Q_OS_WIN
            if (QByteArray(what) == "through a link") continue; // nothing is asked there
#endif
            QTest::addRow("%s, saved", what) << QString(what) << 0;
            QTest::addRow("%s, the drive reports an error", what) << QString(what) << 100;
            QTest::addRow("%s, the drive reports an error the first time", what) << QString(what) << 1;
        }
    }
    void aMoveSavesTheNameOfItsFolder() {
        QFETCH(QString, what);
        QFETCH(int, errors);
        const bool error = errors > 0, folders = what == "folders without files";
        Rig rig;
        rig.install();
        Transfer t(rig);
        QString above = QFileInfo(t.to).absolutePath();
#ifndef Q_OS_WIN
        if (what == "through a link") {
            above = rig.temp.filePath("elsewhere");
            QVERIFY(QDir().mkpath(above + "/to") && QDir().rmdir(t.to) && QFile::link(above + "/to", t.to));
        }
        above = QDir(above).canonicalPath();
#endif
        QStringList items = folders ? QStringList{rig.file("album0"), rig.file("album1")} : rig.photos(2);
        if (folders) for (const QString& item : items) QVERIFY(QDir().mkpath(item));
        int asked = 0;                               // by the copying thread, read after it is done
        bool inTime = false;
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            const bool name = point == FaultPoint::SyncFolder && QDir::cleanPath(path) == above;
            if (name && ++asked == 1) inTime = QFile::exists(items.at(0));
            return point == FaultPoint::BeforeRename || (name && asked <= errors);
        });
        QVERIFY(t.run(items, CopyMoveService::TransferMode::Move));
        QCOMPARE(asked, 1);
        QVERIFY(inTime);
        QCOMPARE(t.succeeded, error ? 0 : 2);
        for (const QString& item : items) QCOMPARE(QFile::exists(item), error);
        QCOMPARE(entriesIn(t.to).size(), error ? 0 : 2);
        if (error) {
            QCOMPARE(t.errors.value(QFileInfo(items.at(0)).fileName()), QString("Could not save the copy to disk. Source preserved."));
            const QString notTried = t.errors.value(QFileInfo(items.at(1)).fileName());
            QVERIFY2(notTried.startsWith("FolderNotSaved: "), qPrintable(notTried));
        }
        if (error && !folders) {
            const auto recorded = read(*rig.journal).at(0).items;
            QCOMPARE(recorded.at(0).outcome->outcome, Outcome::Failed);
            QCOMPARE(recorded.at(1).outcome->outcome, Outcome::Cancelled);
            QCOMPARE(recorded.at(1).outcome->message, t.errors.value(QFileInfo(items.at(1)).fileName()));
        }
        asked = 0;
        if (!error && !folders) { QVERIFY(t.run(rig.photos(1), CopyMoveService::TransferMode::Copy)); QCOMPARE(asked, 0); }
    }
    // Copied into with Overwrite. It was there before, so it stays, though it is as empty as one of ours.
    void aFolderThatWasThereBeforeStays() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QString album = rig.file("album");
        QVERIFY(QDir().mkpath(album) && writeBytes(album + "/a.jpg", "a") && QDir().mkpath(t.to + "/album"));
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) { return point == FaultPoint::SyncFolder && QDir::cleanPath(path) == t.to; });
        QSignalSpy done(&t.service, &CopyMoveService::batchFinished);
        t.service.enqueueTransfer({album}, t.to, CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::Overwrite);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QCOMPARE(t.errors.value("album"), QString("Could not save the copy to disk. Source preserved."));
        QCOMPARE(entriesIn(t.to), QStringList{"album"});
        QCOMPARE(entriesIn(t.to + "/album"), QStringList{});
    }
    // After an error for a folder, nothing is moved into it or below it until the program is started again, and the drive isn't asked. Copying works.
    void afterAnErrorNothingIsMovedThere_data() {
        QTest::addColumn<QString>("first");
        QTest::addColumn<QString>("then");
        QTest::newRow("a move, then the same again") << "move" << "the same folder";
        QTest::newRow("a move, then one on the same drive") << "move" << "by renaming";
        QTest::newRow("a move, then one into a folder below") << "move" << "a folder below";
        QTest::newRow("a move with an error for the folder above, then the same again") << "move, above" << "the same folder";
        QTest::newRow("a copy, then a move") << "copy" << "the same folder";
        QTest::newRow("New folder, then a move") << "new folder" << "the same folder";
        QTest::newRow("New folder that can't be removed again, then a move into that") << "new folder that stays" << "a folder below";
#ifdef Q_OS_WIN                                      // the flush of a file covers its name there
        QTest::newRow("a move with an error for the file, then the same again") << "move, the file" << "the same folder";
        QTest::newRow("a move with an error for the file, then one on the same drive") << "move, the file" << "by renaming";
#else                                                // making a link needs a right on Windows that tests don't have
        QTest::newRow("a move, then one through a link") << "move" << "through a link";
        QTest::newRow("a move, then one through a link to a folder below") << "move" << "through a link, below";
#endif
    }
    void afterAnErrorNothingIsMovedThere() {
        QFETCH(QString, first);
        QFETCH(QString, then);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(2);
        const QList<QByteArray> bytes{bytesOf(files.at(0)), bytesOf(files.at(1))};
        QString folder = first == "move, above" ? QFileInfo(t.to).absolutePath() : t.to;
#ifndef Q_OS_WIN
        folder = QDir(folder).canonicalPath();
#endif
        int asked = 0;                               // by the working thread, read after it is done
        std::atomic<bool> renames{false};
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&, inIt = t.to + "/below/theirs.txt"](FaultPoint point, const QString& path, qint64) {
            if (first == "move, the file") {
                if (point == FaultPoint::SyncName && QDir::cleanPath(QFileInfo(path).absolutePath()) == folder) return ++asked == 1;
                return point == FaultPoint::BeforeRename && !renames;
            }
            if (point == FaultPoint::SyncFolder && first == "new folder that stays") writeBytes(inIt, "another program's");
            if (point == FaultPoint::SyncFolder && (QDir::cleanPath(path) == folder || QDir(path).canonicalPath() == folder)) return ++asked == 1;
            return point == FaultPoint::BeforeRename && !renames;
        });
        if (first.startsWith("new folder")) {
            MutationService service;
            QSignalSpy done(&service, &MutationService::folderFinished);
            QVERIFY(service.startCreateFolder(t.to, "below") != 0);
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
            QVERIFY(!done.at(0).at(1).toMap().value("success").toBool());
            QCOMPARE(done.at(0).at(1).toMap().value("left").toBool(), first.endsWith("stays"));
        } else {
            QVERIFY(t.run({files.at(0)}, first == "copy" ? CopyMoveService::TransferMode::Copy : CopyMoveService::TransferMode::Move));
            QCOMPARE(t.errors.value("p000.jpg"), QString("Could not save the copy to disk. Source preserved."));
        }
        QCOMPARE(asked, 1);
        QCOMPARE(bytesOf(files.at(0)), bytes.at(0));

        if (then.endsWith("below")) {
            QVERIFY(QDir().mkpath(t.to + "/below"));
            t.to += "/below";
        }
#ifndef Q_OS_WIN
        if (then.startsWith("through a link")) {
            const QString link = rig.temp.filePath("link");
            QVERIFY(QFile::link(t.to, link));
            t.to = link;
        }
#endif
        renames = then == "by renaming";
        const QStringList there = entriesIn(t.to);
        const auto recorded = read(*rig.journal).size();
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Move));
        QCOMPARE(asked, 1);
        QCOMPARE(t.succeeded, 0);
        QCOMPARE(entriesIn(t.to), there);
        for (int i = 0; i < 2; ++i) {
            const QString why = t.errors.value(QFileInfo(files.at(i)).fileName());
            QVERIFY2(why.startsWith("FolderNotSaved: "), qPrintable(why));
            QCOMPARE(bytesOf(files.at(i)), bytes.at(i));
        }
        QCOMPARE(read(*rig.journal).size(), recorded + 1);
        for (const auto& item : read(*rig.journal).at(0).items) QCOMPARE(item.outcome->outcome, Outcome::Cancelled);

        renames = false;                             // a copy says that it couldn't be confirmed
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Copy));
        QCOMPARE(t.succeeded, 2);
        QVERIFY2(t.warnings.value("p000.jpg").startsWith("SavedUnconfirmed: FolderNotSaved: "), qPrintable(t.warnings.value("p000.jpg")));

        const QString into = std::exchange(t.to, rig.temp.filePath("another"));     // elsewhere nothing changes
        QVERIFY(QDir().mkpath(t.to));
        if (first != "move, above") {
            QVERIFY(t.run({files.at(0)}, CopyMoveService::TransferMode::Move));
            QCOMPARE(t.succeeded, 1);
        }
        t.to = into;
        QVERIFY(QFile::remove(t.to + "/p001.jpg"));
        copy_safety::forgetUnsavedFoldersForTesting();                              // as a new start of the program
        QVERIFY(t.run({files.at(1)}, CopyMoveService::TransferMode::Move));
        QCOMPARE(t.succeeded, 1);
        QCOMPARE(bytesOf(t.to + "/p001.jpg"), bytes.at(1));
        QVERIFY(!QFile::exists(files.at(1)));
    }
    // Only an error that the drive reports counts for later. A folder that can't be opened right now is asked about again.
    void aFolderThatCannotBeOpenedIsNoErrorOfTheDrive_data() {
        QTest::addColumn<bool>("above");
        QTest::addColumn<bool>("folder");
        QTest::newRow("the folder that it goes to") << false << false;
        QTest::newRow("the folder above that") << true << false;
        QTest::newRow("the folder above that, for a folder") << true << true;
    }
    void aFolderThatCannotBeOpenedIsNoErrorOfTheDrive() {
#ifdef Q_OS_WIN
        QSKIP("Windows has no call for a folder.");
#else
        QFETCH(bool, above);
        QFETCH(bool, folder);
        Rig rig;
        rig.install();
        Transfer t(rig);
        QStringList items = rig.photos(3);
        if (folder) {
            items[0] = rig.file("album");
            QVERIFY(QDir().mkpath(items.at(0)) && writeBytes(items.at(0) + "/a.jpg", "a"));
        }
        const QString which = QDir(above ? QFileInfo(t.to).absolutePath() : t.to).canonicalPath();
        int opened = 0;                              // by the copying thread, read after it is done
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::OpenFolder && QDir(path).canonicalPath() == which) return ++opened == 1;
            return point == FaultPoint::BeforeRename;
        });
        QVERIFY(t.run(items, CopyMoveService::TransferMode::Move));
        const QString first = QFileInfo(items.at(0)).fileName();
        QVERIFY2(t.errors.value(first).startsWith("NotConfirmed: "), qPrintable(t.errors.value(first)));
        QVERIFY(QFile::exists(items.at(0)));
        QCOMPARE(t.succeeded, above ? 0 : 2);
        for (int i = 1; i < 3; ++i) {
            QCOMPARE(QFile::exists(items.at(i)), above);
            const QString why = t.errors.value(QFileInfo(items.at(i)).fileName());
            QCOMPARE(why.startsWith("FolderNotChecked: "), above);
        }
        QCOMPARE(entriesIn(t.to), above ? QStringList{} : (QStringList{"p001.jpg", "p002.jpg"}));
        QVERIFY(t.run(above ? items : QStringList{items.at(0)}, CopyMoveService::TransferMode::Move));      // it can be tried again
        QCOMPARE(t.succeeded, folder ? 4 : above ? 3 : 1);     // what is in a folder counts too
        for (const QString& item : items) QVERIFY(!QFile::exists(item));
#endif
    }
    // While the drive is asked about a folder, nobody else asks about it. The next one then knows the answer.
    void aFolderIsAskedAboutByOneAtATime() {
        Rig rig;
        const QString folder = rig.media();
        const auto forget = qScopeGuard([] { copy_safety::forgetUnsavedFoldersForTesting(); });
        QSemaphore inside, go, begun, entered;
        std::atomic<bool> knownThen{false};
        std::thread first([&] { copy_safety::askAboutFolder(folder, [&](bool) { inside.release(); go.tryAcquire(1, 60000); return true; }); });
        const bool asking = inside.tryAcquire(1, 20000);
        std::thread second([&] { begun.release(); copy_safety::askAboutFolder(folder, [&](bool known) { knownThen = known; entered.release(); return false; }); });
        const bool started = begun.tryAcquire(1, 20000);
        const bool tooEarly = entered.tryAcquire(1, 300); // sleep-ok: nothing may happen in this time
        go.release();
        first.join();
        second.join();
        QVERIFY(asking && started && !tooEarly);
        QVERIFY(knownThen);
        QVERIFY(copy_safety::isInUnsavedFolder(folder + "/not/there/yet"));
        QVERIFY(!copy_safety::isInUnsavedFolder(rig.temp.path()));
    }
    // Another stick at the same letter or mount point has nothing to do with the error. The first one is still known when it is back.
    void aFolderOfAnotherDriveIsAnotherFolder() {
        Rig rig;
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        const QString folder = rig.media();
        std::atomic<bool> another{false};
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) { return point == FaultPoint::AnotherDrive && another; });
        copy_safety::askAboutFolder(folder, [](bool) { return true; });
        QVERIFY(copy_safety::isInUnsavedFolder(folder + "/below"));
        another = true;
        bool known = true;
        QVERIFY(!copy_safety::isInUnsavedFolder(folder + "/below"));
        copy_safety::askAboutFolder(folder, [&](bool before) { known = before; return false; });
        QVERIFY(!known);
        copy_safety::askAboutFolder(folder, [](bool) { return true; });           // both have an error now, and neither takes the other's place
        QVERIFY(copy_safety::isInUnsavedFolder(folder + "/below"));
        another = false;
        QVERIFY(copy_safety::isInUnsavedFolder(folder + "/below"));
    }
    // It is the same folder after it was renamed. A new one at its old place counts as well.
    void aFolderIsKnownByItsNumberAndItsPath() {
        Rig rig;
        const auto forget = qScopeGuard([] { copy_safety::forgetUnsavedFoldersForTesting(); });
        const QString first = rig.file("first"), renamed = rig.file("renamed");
        QVERIFY(QDir().mkpath(first));
        copy_safety::askAboutFolder(first, [](bool) { return true; });
        QVERIFY(QDir().rename(first, renamed) && QDir().mkpath(first));
        QVERIFY(copy_safety::isInUnsavedFolder(renamed + "/below"));
        QVERIFY(copy_safety::isInUnsavedFolder(first + "/below"));
        QVERIFY(!copy_safety::isInUnsavedFolder(rig.media()));
    }
    // What is remembered has a limit. Beyond it, every folder counts.
    void thereIsALimitForTheFolders() {
        Rig rig;
        const auto forget = qScopeGuard([] { copy_safety::forgetUnsavedFoldersForTesting(); });
        QCOMPARE(copy_safety::kMostUnsavedFolders, 1000);
        const auto fail = [&](int i) { copy_safety::askAboutFolder(rig.temp.filePath(QString("none/%1").arg(i)), [](bool) { return true; }); };
        for (int i = 0; i < 2 * copy_safety::kMostUnsavedFolders; ++i) fail(i);     // these aren't there, so each has only its path
        QVERIFY(copy_safety::isInUnsavedFolder(rig.temp.filePath("none/7")));
        QVERIFY(!copy_safety::isInUnsavedFolder(rig.media()));
        fail(-1);
        QVERIFY(copy_safety::isInUnsavedFolder(rig.media()));
        copy_safety::forgetUnsavedFoldersForTesting();
        QVERIFY(!copy_safety::isInUnsavedFolder(rig.media()));
    }
    // The move ends in the middle of a folder. What was moved stays, and the record says why the rest never ran.
    void aMoveThatStopsInTheMiddleOfAFolder_data() {
        QTest::addColumn<bool>("error");
        QTest::newRow("the drive can't tell") << false;
        QTest::newRow("the drive reports an error") << true;
    }
    void aMoveThatStopsInTheMiddleOfAFolder() {
        QFETCH(bool, error);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QString album = rig.file("album");
        QVERIFY(QDir().mkpath(album));
        for (const char* name : {"a.jpg", "b.jpg", "c.jpg"}) QVERIFY(writeBytes(album + "/" + name, name));
        QStringList begun;                           // by the copying thread
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::AfterChunk && !begun.contains(path)) begun << path;
            if (error && point == FaultPoint::SyncFolder) return begun.size() > 1 && QDir::cleanPath(path) == t.to + "/album";
            return point == FaultPoint::BeforeRename || (!error && point == FaultPoint::SyncUnsupported && begun.size() > 1);
        });
        QVERIFY(t.run({album}, CopyMoveService::TransferMode::Move));
        QCOMPARE(begun.size(), 2);
        QCOMPARE(entriesIn(t.to + "/album"), QStringList{"a.jpg"});
        QCOMPARE(entriesIn(album), (QStringList{"b.jpg", "c.jpg"}));
        QCOMPARE(bytesOf(t.to + "/album/a.jpg"), QByteArray("a.jpg"));
        QVERIFY2(t.errors.value("album").startsWith(error ? "Incomplete: FolderNotSaved: " : "Incomplete: CannotConfirm: "), qPrintable(t.errors.value("album")));
        QVERIFY2(t.errors.value("b.jpg").startsWith(error ? "Could not save the copy to disk." : "CannotConfirm: "), qPrintable(t.errors.value("b.jpg")));
        QMap<QString, ItemOutcome> outcomes;
        for (const Recorded& r : read(*rig.journal)) for (const auto& item : r.items) if (item.outcome) outcomes.insert(QFileInfo(item.intent.target).fileName(), *item.outcome);
        QCOMPARE(outcomes.value("a.jpg").outcome, Outcome::Done);
        QCOMPARE(outcomes.value("b.jpg").outcome, Outcome::Failed);
        QCOMPARE(outcomes.value("c.jpg").outcome, Outcome::Cancelled);
        QVERIFY2(outcomes.value("c.jpg").message.startsWith(error ? "FolderNotSaved: " : "CannotConfirm: "), qPrintable(outcomes.value("c.jpg").message));
        if (!error) return;

        // The rest, into the same folder. Nothing in it is tried, and the folder still says why.
        t.errors.clear();
        QSignalSpy done(&t.service, &CopyMoveService::batchFinished);
        t.service.enqueueTransfer({album}, t.to, CopyMoveService::TransferMode::Move, CopyMoveService::CollisionPolicy::Overwrite);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QVERIFY2(t.errors.value("album").startsWith("Incomplete: FolderNotSaved: "), qPrintable(t.errors.value("album")));
        for (const char* name : {"b.jpg", "c.jpg"}) QVERIFY2(t.errors.value(name).startsWith("FolderNotSaved: "), qPrintable(t.errors.value(name)));
        QCOMPARE(begun.size(), 2);
        QCOMPARE(entriesIn(t.to + "/album"), QStringList{"a.jpg"});
        QCOMPARE(entriesIn(album), (QStringList{"b.jpg", "c.jpg"}));
    }
    // ---- review of PR 126: what the drive has to confirm before an original goes ----
    void aMoveNeedsItsNameConfirmed() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(1);
        bool contents = false;                       // which flush is asked about; the copying thread only
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::Sync) contents = true;
            if (point == FaultPoint::SyncName || point == FaultPoint::SyncFolder) contents = false;
            return point == FaultPoint::BeforeRename || (point == FaultPoint::SyncUnsupported && !contents);
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Move));
        QVERIFY(QFile::exists(files.at(0)));
        QCOMPARE(t.succeeded, 0);
        QCOMPARE(entriesIn(t.to), QStringList{});
    }
#ifndef Q_OS_WIN
    // The folder may be written to, but not opened to ask, while the first file goes there. That says nothing about the second one.
    void aCopyThatCannotBeChecked_data() {
        QTest::addColumn<CopyMoveService::TransferMode>("mode");
        QTest::newRow("copy") << CopyMoveService::TransferMode::Copy;
        QTest::newRow("move") << CopyMoveService::TransferMode::Move;
    }
    void aCopyThatCannotBeChecked() {
        if (::geteuid() == 0) QSKIP("root opens every folder.");
        QFETCH(CopyMoveService::TransferMode, mode);
        const bool moves = mode == CopyMoveService::TransferMode::Move;
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(2);
        const QByteArray folder = QFile::encodeName(t.to);
        const auto open = qScopeGuard([&] { ::chmod(folder.constData(), 0700); });
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([folder](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::BeforeOpen) ::chmod(folder.constData(), path.endsWith("p000.jpg") ? 0300 : 0700);
            return point == FaultPoint::BeforeRename;
        });
        QVERIFY(t.run(files, mode));
        QCOMPARE(t.succeeded, moves ? 1 : 2);
        QCOMPARE(QFile::exists(files.at(0)), true);
        QCOMPARE(QFile::exists(files.at(1)), !moves);
        QCOMPARE(entriesIn(t.to), moves ? QStringList{"p001.jpg"} : (QStringList{"p000.jpg", "p001.jpg"}));
        const auto items = read(*rig.journal).at(0).items;
        QCOMPARE(items.at(0).outcome->outcome, moves ? Outcome::Failed : Outcome::Done);
        QCOMPARE(items.at(1).outcome->outcome, Outcome::Done);
        const QString said = (moves ? t.errors : t.warnings).value("p000.jpg");
        QVERIFY2(said.startsWith(moves ? "NotConfirmed: " : "SavedUnconfirmed: "), qPrintable(said));
        QCOMPARE(t.warnings.size(), moves ? 0 : 1);
    }
#else
    // Another program has the finished copy open from its new name on, so nobody can ask whether it is saved, or remove it.
    void aWholeCopyThatCannotBeChecked() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(1);
        const QByteArray bytes = bytesOf(files.at(0));
        const auto patience = qScopeGuard([before = copy_safety::patienceMs.load()] { copy_safety::patienceMs = before; });
        copy_safety::patienceMs = 50;
        HANDLE open = INVALID_HANDLE_VALUE;
        const auto closed = qScopeGuard([&] { if (open != INVALID_HANDLE_VALUE) CloseHandle(open); });
        const QString copy = t.to + "/p000.jpg";
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::SyncName && path == copy && open == INVALID_HANDLE_VALUE)
                open = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(copy).utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
            return point == FaultPoint::BeforeRename || point == FaultPoint::RenameOpen;       // so the copy is closed before it gets its name
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Move));
        QVERIFY(open != INVALID_HANDLE_VALUE);
        QCOMPARE(bytesOf(files.at(0)), bytes);
        QCOMPARE(bytesOf(copy), bytes);
        QCOMPARE(entriesIn(t.to), QStringList{"p000.jpg"});
        const QString said = t.errors.value("p000.jpg");
        QVERIFY2(said.startsWith("CopyNotChecked: "), qPrintable(said));
        QCOMPARE(read(*rig.journal).at(0).items.at(0).outcome->outcome, Outcome::Failed);
    }
#endif
    // A copy that stays is called partly copied only when bytes are missing, whatever stopped the move and whether it has its name yet.
    void aWholeCopyThatStaysIsNotCalledUnfinished_data() {
        QTest::addColumn<QString>("what");
        QTest::addColumn<QString>("code");
        QTest::addColumn<bool>("named");
#ifndef Q_OS_WIN // there aWholeCopyThatCannotBeChecked does it, with another program
        QTest::newRow("nobody can say whether it is saved") << "not asked" << "CopyNotChecked: " << true;
#endif
        QTest::newRow("the drive reports an error for its name") << "name" << "CopyNotSaved: " << true;
        QTest::newRow("the drive reports an error for its contents") << "contents" << "CopyNotSaved: " << false;
        QTest::newRow("cancelled while it is compared") << "compared" << "CopyStays: " << true;
        QTest::newRow("cancelled while it is saved") << "saved" << "CopyStays: " << false;
        QTest::newRow("another program wrote to it") << "longer" << "CopyLeft: " << true;
        QTest::newRow("not all of it was read") << "part" << "CopyLeft: " << false;
    }
    void aWholeCopyThatStaysIsNotCalledUnfinished() {
        QFETCH(QString, what);
        QFETCH(QString, code);
        QFETCH(bool, named);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QString source = rig.photos(1, 100000).at(0), copy = t.to + "/p000.jpg", folder = QDir(t.to).canonicalPath();
        const QByteArray bytes = bytesOf(source);
        const auto back = qScopeGuard([] {
            copy_safety::setFaultHookForTesting({});
            copy_safety::forgetUnsavedFoldersForTesting();
            copy_safety::noChangeTimeHookForTesting = nullptr;
            copy_safety::heldRestLimitForTesting = 10000;
        });
        if (what == "compared") { // a drive without a change time, and a source that isn't held: it is compared before it goes
            copy_safety::noChangeTimeHookForTesting = [](const QString&) { return true; };
            copy_safety::heldRestLimitForTesting = -1;
        }
        bool placed = false, grown = false, reached = false; // used by the copying thread, read after it is done
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64 at) {
            const auto stop = [&](bool here) { reached |= here; return here; };
            switch (point) {
            case FaultPoint::BeforeRename: return true;
            case FaultPoint::RemovePartial: return true;
            case FaultPoint::Place: placed = true; return false;
            case FaultPoint::Read: return stop(what == "part" && at > 0);
            case FaultPoint::Sync:
                if (stop(what == "saved")) t.service.cancel();
                return stop(what == "contents");
            case FaultPoint::OpenFolder: return stop(what == "not asked" && QDir(path).canonicalPath() == folder);
            case FaultPoint::SyncFolder: return stop(what == "name" && QDir(path).canonicalPath() == folder);
            case FaultPoint::ReadAgain:
                if (stop(what == "compared")) t.service.cancel();
                return false;
            case FaultPoint::ReadState:
                if (what == "longer" && placed && path == source) stop(grown); // it is about to be taken back
                if (path != copy || !placed) return false;
                if (what == "longer" && !grown) { // on Windows not while it is still open
                    QFile file(copy);
                    grown = file.open(QIODevice::Append) && file.write("more") == 4;
                }
                return reached; // from then on it can't be looked at, so it isn't removed
            default: return false;
            }
        });
        QVERIFY(t.run({source}, CopyMoveService::TransferMode::Move));
        copy_safety::setFaultHookForTesting({});
        QVERIFY(reached);
        QCOMPARE(t.succeeded, 0);
        QCOMPARE(bytesOf(source), bytes);
        const QString said = t.errors.value("p000.jpg");
        QVERIFY2(said.startsWith(code), qPrintable(said));
        const QStringList there = entriesIn(t.to);
        QCOMPARE(there.size(), 1);
        QCOMPARE(there.at(0) == "p000.jpg", named);
        QCOMPARE(said.contains(there.at(0)), !named); // a temporary name is said, or nobody could find it
        QCOMPARE(bytesOf(t.to + '/' + there.at(0)) == bytes, code != "CopyLeft: ");
    }
    // A whole copy goes only while the original is there. Another file with its name isn't the original. The message then says to check both,
    // whatever ended the transfer, and the copy has a name that a person can use.
    void aCopyThatIsToBeChecked_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<QString>("what");
        QTest::addColumn<QString>("how");
        QTest::addColumn<QString>("code");
        QTest::addColumn<bool>("named");
        for (const bool move : {true, false}) {
            const char* const mode = move ? "move" : "copy";
            for (const char* how : {"renamed to it", "written anew", "late"}) {
                QTest::addRow("%s, the drive reports an error for its contents, %s", mode, how) << move << "contents" << how << "CopyDiffers: NotSaved: " << true;
                QTest::addRow("%s, the drive reports an error for its name, %s", mode, how) << move << "name" << how << "CopyDiffers: NotSaved: " << true;
                QTest::addRow("%s, cancelled, %s", mode, how) << move << "cancelled" << how << "CopyDiffers: what " << true;
                QTest::addRow("%s, cancelled before it is saved, %s", mode, how) << move << "cancelled early" << how << "CopyDiffers: what " << true;
            }
#ifdef Q_OS_WIN
            QTest::addRow("%s, open in another program", mode) << move << "in use" << "renamed to it" << "CopyDiffers: what " << false;
#endif
        }
        QTest::newRow("copy, edited") << false << "edited" << "" << "CopyDiffers: what " << false; // it would go, but can't
        QTest::newRow("copy, not compared") << false << "not compared" << "" << "CopyNotCompared: source " << true;
    }
    void aCopyThatIsToBeChecked() {
        QFETCH(bool, move);
        QFETCH(QString, what);
        QFETCH(QString, how);
        QFETCH(QString, code);
        QFETCH(bool, named);
        KeptCopy kept;
        kept.anew = how == "written anew";
        kept.late = how == "late";
        QVERIFY2(kept.run(what, move), qPrintable(kept.said));
        QVERIFY2(kept.said.startsWith(code), qPrintable(kept.said));
        QCOMPARE(kept.there.size(), 1);
        const QString path = kept.t.to + '/' + kept.there.at(0);
        QCOMPARE(kept.there.at(0) == "p000.jpg", named);
        QCOMPARE(kept.said.contains(kept.there.at(0)), !named);
        QCOMPARE(bytesOf(path), kept.ours);
        QCOMPARE(isMarked(path), !named); // with a name it is an ordinary file
        if (named) QVERIFY(kept.flushed); // also when it was cancelled before that
        if (named) QVERIFY(QFile::rename(path, kept.t.to + "/mine.jpg") && QFile::remove(kept.t.to + "/mine.jpg"));
    }
    // And one without a name is still there when the person looks: no sweep takes it, and no recovery.
    void aCopyThatIsToBeCheckedStays_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<QString>("what");
        QTest::addColumn<bool>("late");
        for (const bool late : {false, true}) {
            QTest::addRow("move, cancelled%s", late ? ", late" : "") << true << "cancelled" << late;
            QTest::addRow("copy, cancelled%s", late ? ", late" : "") << false << "cancelled" << late;
            QTest::addRow("move, not saved%s", late ? ", late" : "") << true << "contents" << late;
            QTest::addRow("copy, not saved%s", late ? ", late" : "") << false << "contents" << late;
        }
        QTest::newRow("copy, edited") << false << "edited" << false;
        QTest::newRow("copy, not compared") << false << "not compared" << false;
#ifdef Q_OS_WIN
        QTest::newRow("move, open in another program") << true << "in use" << false;
#endif
    }
    void aCopyThatIsToBeCheckedStays() {
        QFETCH(bool, move);
        QFETCH(QString, what);
        QFETCH(bool, late);
        KeptCopy kept;
        kept.nameless = what != "in use"; // there the other program keeps it from any name. It can open the copy only once it is closed for one
        kept.late = late;
        QVERIFY2(kept.run(what, move), qPrintable(kept.said));
        QCOMPARE(kept.there.size(), 1);
        const QString path = kept.t.to + '/' + kept.there.at(0);
        QVERIFY(copy_safety::isTemporaryName(kept.there.at(0)));
        QVERIFY2(kept.said.contains(kept.there.at(0)), qPrintable(kept.said));
        QVERIFY(isMarked(path));
        copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
        const auto back = qScopeGuard([] { copy_safety::sweepClockAheadForTesting = 0; });
        QCOMPARE(copy_safety::removeStaleTemporaries(kept.t.to), 0);
        QCOMPARE(bytesOf(path), kept.ours);
        kept.rig.install(); // the next start
        kept.rig.journal->reconcile();
        QCOMPARE(bytesOf(path), kept.ours);
    }
    // What the record of a copy names is the file that was read, whenever another one gets its name. Here the copy gets no name either, so
    // the next start goes by the record alone.
    void theRecordNamesTheFileThatWasCopied_data() {
        QTest::addColumn<QString>("how");
#ifndef Q_OS_WIN // it lets nobody rename over an open file, and a link needs a permission there
        QTest::newRow("replaced before it is recorded") << "opened";
        QTest::newRow("a link that leads to another file now") << "link";
#endif
        QTest::newRow("recorded ahead, replaced, and back again") << "back";
    }
    void theRecordNamesTheFileThatWasCopied() {
        QFETCH(QString, how);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QString source = rig.photos(1, 100000).at(0), other = rig.file("other.jpg"), aside = rig.file("aside.jpg");
        const QByteArray first = bytesOf(source), second = cstest::makeData(100000, 7);
        QVERIFY(writeBytes(other, second));
        if (how == "link") QVERIFY(QFile::rename(source, rig.file("real.jpg")) && QFile::link(rig.file("real.jpg"), source));
        if (how == "opened") QVERIFY(writeBytes(t.to + "/p000.jpg", kSomebodyElses)); // so that it isn't recorded ahead
        const auto moveOver = [](const QString& from, const QString& to) {
            std::error_code error;
            std::filesystem::rename(from.toStdU16String(), to.toStdU16String(), error);
            return !error;
        };
        bool changed = false, failed = false, back = false; // used by the copying thread, read after it is done
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::BeforeOpen && how == "opened" && !changed) changed = moveOver(other, source);
            if (point == FaultPoint::BeforeRename && how == "back" && !changed) changed = moveOver(source, aside) && moveOver(other, source);
            if (point == FaultPoint::ReadState && failed && path == source) { // the source is closed by now
                if (how == "link" && !changed) changed = moveOver(other, rig.file("real.jpg"));
                if (how == "back" && !back) back = moveOver(aside, source);
            }
            if (point == FaultPoint::Sync) failed = true;
            return point == FaultPoint::Sync || point == FaultPoint::Place || point == FaultPoint::BeforeRename || point == FaultPoint::RemovePartial;
        });
        QSignalSpy done(&t.service, &CopyMoveService::batchFinished);
        t.service.enqueueTransfer({source}, t.to, how == "back" ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QTRY_COMPARE_WITH_TIMEOUT(copy_safety::sweepsPendingForTesting.load(), 0, 20000);
        copy_safety::setFaultHookForTesting({});
        QVERIFY(changed && failed);
        QCOMPARE(back, how == "back");
        const QStringList all = entriesIn(t.to), partials = all.filter(QRegularExpression("^\\.~gl"));
        QCOMPARE(partials.size(), 1);
        const QString path = t.to + '/' + partials.at(0);
        QCOMPARE(bytesOf(path), how == "back" ? second : first);
        rig.install(); // the next start
        rig.journal->reconcile();
        QCOMPARE(bytesOf(path), how == "back" ? second : first);
    }
    // The source became longer or shorter while it was read, so the copy isn't as long as planned. It is whole all the same, and then the source
    // is gone.
    void aCopyOfAnotherLengthStaysWhenTheSourceIsGone_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("cancel");
        QTest::addColumn<bool>("longer");
        for (const bool move : {true, false}) for (const bool cancel : {true, false}) for (const bool longer : {true, false})
            QTest::addRow("%s, %s, %s", move ? "move" : "copy", cancel ? "cancelled" : "not saved", longer ? "longer" : "shorter") << move << cancel << longer;
    }
    void aCopyOfAnotherLengthStaysWhenTheSourceIsGone() {
        QFETCH(bool, move);
        QFETCH(bool, cancel);
        QFETCH(bool, longer);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QString source = rig.photos(1, 100000).at(0);
        const QByteArray bytes = longer ? bytesOf(source) + "more" : bytesOf(source).first(80000);
        bool changed = false, ended = false, gone = false; // used by the copying thread, read after it is done
        const auto clear = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64 at) {
            if (point == FaultPoint::BeforeRename) return true;
            if (point == FaultPoint::AfterChunk && !changed && (longer ? at == 100000 : at < 80000)) {
                QFile file(source);
                changed = longer ? file.open(QIODevice::Append) && file.write("more") == 4 : file.resize(80000);
            }
            if (point == FaultPoint::Sync && changed) {
                ended = true;
                if (cancel) t.service.cancel();
                return !cancel;
            }
            if (point == FaultPoint::ReadState && ended && path == source && !gone) gone = QFile::remove(source);
            return false;
        });
        QVERIFY(t.run({source}, move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy));
        QVERIFY(changed && gone);
        QCOMPARE(t.succeeded, 0);
        QVERIFY2(t.errors.value("p000.jpg").startsWith("CopyUnconfirmed: "), qPrintable(t.errors.value("p000.jpg")));
        QCOMPARE(entriesIn(t.to), QStringList{"p000.jpg"});
        QCOMPARE(bytesOf(t.to + "/p000.jpg"), bytes);
    }
#ifndef Q_OS_WIN
    void aMoveNeedsTheNewFolderConfirmed_data() {
        QTest::addColumn<bool>("error");
        QTest::newRow("the drive reports an error") << true;
        QTest::newRow("the drive can't tell") << false;
    }
    void aMoveNeedsTheNewFolderConfirmed() {
        QFETCH(bool, error);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QString album = rig.file("album");
        QVERIFY(QDir().mkpath(album));
        QVERIFY(writeBytes(album + "/a.jpg", "ours"));
        bool newFolder = false;                      // the folder that holds the new folder's name is being flushed
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::SyncFolder) { newFolder = QDir::cleanPath(path) == t.to; return error && newFolder; }
            if (point == FaultPoint::Sync) newFolder = false;
            return point == FaultPoint::BeforeRename || (point == FaultPoint::SyncUnsupported && newFolder);
        });
        QVERIFY(t.run({album}, CopyMoveService::TransferMode::Move));
        QCOMPARE(bytesOf(album + "/a.jpg"), QByteArray("ours"));
        QCOMPARE(t.succeeded, 0);
    }
#endif
    void anInPlaceWriteThatWasNotSavedKeepsWhatItHeld_data() {
        QTest::addColumn<QString>("what");
        QTest::addColumn<bool>("keeps");
        QTest::newRow("the folder had an error before") << "before" << true;
        QTest::newRow("the folder above had an error before") << "before, above" << true;
        QTest::newRow("the original is gone, and the folder had an error before") << "before, gone" << true;
        QTest::newRow("nothing is wrong") << "" << false;
#ifdef Q_OS_WIN
        QTest::newRow("the new file has an error") << "the file" << true;
        QTest::newRow("the new file is in use") << "in use" << true;
#else
        QTest::newRow("when the original is set aside") << "1" << true;
        QTest::newRow("when the new file has the name") << "2" << true;
        QTest::newRow("the folder can't be opened") << "open" << true;
        QTest::newRow("we may not open the folder") << "permission" << false;
#endif
    }
    void anInPlaceWriteThatWasNotSavedKeepsWhatItHeld() {
        QFETCH(QString, what);
        QFETCH(bool, keeps);
#ifndef Q_OS_WIN
        if (what == "permission" && ::geteuid() == 0) QSKIP("root opens every folder.");
#endif
        Rig rig;
        rig.install();
        const QString sidecar = rig.file("a.xmp");
        writeBytes(sidecar, "rating=3");
        OperationHeader header;
        header.kind = Kind::SidecarWrite; header.itemCount = 1; header.totalPathBytes = 2000;
        auto operation = rig.journal->begin(header, nullptr);
        QVERIFY(operation);
        std::error_code failure;
        ItemIntent intent;
        intent.kind = Kind::SidecarWrite;
        intent.source = mutation_journal::snapshotOf(*snapshotTarget(assets::detail::nativePath(sidecar), failure));
        intent.target = sidecar;
        intent.partialPath = copy_safety::temporaryPathFor(sidecar);
        intent.backupPath = copy_safety::backupPathFor(sidecar);
        intent.preimagePath = operation->preimagePathFor(0);
        QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
        QVERIFY(writeBytes(intent.partialPath, "rating=4"));
        QCOMPARE(operation->sealPreimage(0).code, Code::Ok);
        const bool gone = what.endsWith("gone");
        if (gone) QVERIFY(QFile::remove(sidecar));
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
#ifndef Q_OS_WIN
        int flushes = 0;
#else
        const auto patience = qScopeGuard([before = copy_safety::patienceMs.load()] { copy_safety::patienceMs = before; });
        copy_safety::patienceMs = 50;
        HANDLE open = INVALID_HANDLE_VALUE;
        const auto closed = qScopeGuard([&] { if (open != INVALID_HANDLE_VALUE) CloseHandle(open); });
#endif
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
#ifdef Q_OS_WIN
            if (point == FaultPoint::SyncName && what == "in use" && open == INVALID_HANDLE_VALUE)
                open = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(sidecar).utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
            return point == FaultPoint::SyncName && what == "the file";
#else
            if (point == FaultPoint::OpenFolder) return what == "open";
            return point == FaultPoint::SyncFolder && QString::number(++flushes) == what;
#endif
        });
        if (what.startsWith("before")) copy_safety::askAboutFolder(what.endsWith("above") ? rig.temp.path() : rig.media(), [](bool) { return true; });
        QString error;
        {
#ifndef Q_OS_WIN
            const QByteArray folder = QFile::encodeName(rig.media());
            const auto allow = qScopeGuard([&] { ::chmod(folder.constData(), 0700); });
            if (what == "permission") QCOMPARE(::chmod(folder.constData(), 0300), 0);
#endif
            QVERIFY(mutation_journal::replaceInPlace(*operation, intent, &error));
        }
#ifdef Q_OS_WIN
        QCOMPARE(open != INVALID_HANDLE_VALUE, what == "in use");
        QCOMPARE(copy_safety::isInUnsavedFolder(rig.media()), what.startsWith("before") || what == "the file");
#else
        QCOMPARE(flushes, gone ? 1 : 2);
#endif
        QCOMPARE(bytesOf(sidecar), QByteArray("rating=4"));
        QCOMPARE(QFile::exists(intent.backupPath), keeps && !gone);
        if (keeps && !gone) QCOMPARE(bytesOf(intent.backupPath), QByteArray("rating=3"));
        QCOMPARE(error.isEmpty(), !keeps);
    }
    void aLargeFileIsSavedOnTheWay_data() {
        QTest::addColumn<QString>("what");
        for (const char* what : {"finished", "cancelled", "the drive fails"}) QTest::newRow(what) << QString(what);
    }
    void aLargeFileIsSavedOnTheWay() {
        QFETCH(QString, what);
        constexpr int size = 4 << 20;
        const qint64 first = copy_safety::firstFlushBytes.exchange(256 << 10);
        const auto back = qScopeGuard([first] { copy_safety::firstFlushBytes = first; });
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(1, size);
        QList<qint64> flushes;                       // written by the copying thread, read after it is done
        qint64 written = 0, ahead = 0;               // ahead: the most that was reported before the drive had it
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64 bytes) {
            if (point == FaultPoint::AfterChunk) {
                written = bytes;
                ahead = (std::max)(ahead, bytes - (flushes.isEmpty() ? 0 : flushes.last()));
                if (what == "cancelled" && flushes.size() == 2) t.service.cancel();
            }
            if (point != FaultPoint::Sync) return false;
            flushes << bytes;
            return what == "the drive fails" && flushes.size() == 2;
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Copy));
        copy_safety::setFaultHookForTesting({});
        QVERIFY(flushes.size() >= 2);
        QCOMPARE(flushes.at(0), qint64(256) << 10);
        QVERIFY(ahead < size);
        if (what == "finished") {
            QCOMPARE(flushes.last(), qint64(size));
            QCOMPARE(bytesOf(t.to + "/p000.jpg"), bytesOf(files.at(0)));
            return;
        }
        QCOMPARE(flushes.size(), 2);                 // nothing is flushed for a copy that goes
        QVERIFY(written < size);
        QCOMPARE(t.errors.value("p000.jpg"), QString(what == "cancelled" ? "Cancelled: stopped before it finished. Source preserved." : "Could not save the copy to disk. Source preserved."));
        QCOMPARE(entriesIn(t.to), QStringList{});
    }
    // Cancelled right after the last byte. The copy goes again, so nothing is flushed for it; when it has to be kept, it is.
    void aCancelledCopyIsOnlySavedToKeepIt_data() {
        QTest::addColumn<bool>("kept");
        QTest::newRow("it goes") << false;
        QTest::newRow("it is kept") << true;
    }
    void aCancelledCopyIsOnlySavedToKeepIt() {
        QFETCH(bool, kept);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(1);
        const QByteArray bytes = bytesOf(files.at(0));
        QStringList steps;                           // written by the copying thread, read after it is done
        bool cancelled = false;
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::AfterChunk) { t.service.cancel(); cancelled = true; }
            if (point == FaultPoint::ReadState && kept && cancelled && path == files.at(0)) QFile::remove(path);
            if (point == FaultPoint::Sync) steps << "contents";
            if (point == FaultPoint::Place) steps << "place";
            return false;
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Copy));
        copy_safety::setFaultHookForTesting({});
        QCOMPARE(steps, kept ? (QStringList{"contents", "place"}) : QStringList{});
        QCOMPARE(entriesIn(t.to), kept ? QStringList{"p000.jpg"} : QStringList{});
        if (kept) QCOMPARE(bytesOf(t.to + "/p000.jpg"), bytes);
        else QCOMPARE(bytesOf(files.at(0)), bytes);
    }
    void aCopyWhoseSourceChangedIsRecordedSo() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(1);
        {
            QFile file(files.at(0));                 // an old time, so that an edit made now shows
            QVERIFY(file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime::currentDateTime().addDays(-900), QFileDevice::FileModificationTime));
        }
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::AfterChunk) writeBytes(files.at(0), cstest::makeData(2000, 77));
            return false;
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Copy));
        copy_safety::setFaultHookForTesting({});
        QVERIFY2(t.errors.value("p000.jpg").startsWith("Changed: "), qPrintable(t.errors.value("p000.jpg")));
        QCOMPARE(entriesIn(t.to), QStringList{});
        QCOMPARE(read(*rig.journal).at(0).items.at(0).outcome->outcome, Outcome::Changed);
        QCOMPARE(bytesOf(files.at(0)), cstest::makeData(2000, 77));
    }
    void aCrashNeverLeavesHalfACopyUnderItsName_data() {
        QTest::addColumn<QString>("mode");
        for (const char* mode : {"copy", "move"}) QTest::newRow(mode) << QString(mode);
    }
    void aCrashNeverLeavesHalfACopyUnderItsName() {
        QFETCH(QString, mode);
        int kills = 0, doneByLooking = 0;            // killed after the copy was saved, and before that was recorded
        for (;; ++kills) {
            QVERIFY(kills < 200);
            Rig rig;
            const QStringList files = rig.photos(1, 100000);
            const QByteArray bytes = bytesOf(files.at(0));
            const QString target = rig.temp.filePath("to") + "/p000.jpg";
            QDir().mkpath(rig.temp.filePath("to"));
            if (!rig.killed({"saved-copy", QString::number(kills + 1), mode})) {
                QCOMPARE(bytesOf(target), bytes);
                break;
            }
            const QByteArray where = "killed at step " + QByteArray::number(kills + 1);
            QVERIFY2(!QFile::exists(target) || bytesOf(target) == bytes, where);
            QVERIFY2(bytesOf(files.at(0)) == bytes || bytesOf(target) == bytes, where);
            rig.install();
            const auto outcome = [&]() -> std::optional<Outcome> {
                const auto all = read(*rig.journal);
                if (all.empty() || all.at(0).items.empty() || !all.at(0).items.at(0).outcome) return std::nullopt;
                return all.at(0).items.at(0).outcome->outcome;
            };
            const auto before = outcome();
            if (before == Outcome::Done) QVERIFY2(bytesOf(target) == bytes, where);
            rig.journal->reconcile();
            const auto after = outcome();
            doneByLooking += !before && after == Outcome::Done;
            if (after == Outcome::Done) QVERIFY2(bytesOf(target) == bytes, where);
            // Both are there: whether the original was about to go is for the person to see, not for recovery to guess.
            if (after == Outcome::Unknown) QVERIFY2(mode == "move" && bytesOf(files.at(0)) == bytes && bytesOf(target) == bytes, where);
        }
        QVERIFY2(kills > 10, qPrintable(QString::number(kills)));
        QVERIFY(doneByLooking > 0);
    }
#ifdef Q_OS_WIN
    // "notes" and "notes." are two files, though most programs reach the first by both names. The second is refused, and only that one.
    void oneRefusedNameDoesNotStopTheFolder_data() {
        QTest::addColumn<CopyMoveService::TransferMode>("mode");
        QTest::newRow("copy") << CopyMoveService::TransferMode::Copy;
        QTest::newRow("move") << CopyMoveService::TransferMode::Move;
    }
    void oneRefusedNameDoesNotStopTheFolder() {
        QFETCH(CopyMoveService::TransferMode, mode);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QString album = rig.file("album");
        QVERIFY(QDir().mkpath(album));
        for (const char* name : {"a.jpg", "m.jpg", "notes", "z.jpg"}) QVERIFY(writeBytes(album + "/" + name, name));
        const std::wstring odd = (QLatin1String("\\\\?\\") + QDir::toNativeSeparators(album + "/notes.")).toStdWString();
        QVERIFY(CopyFileW((QLatin1String("\\\\?\\") + QDir::toNativeSeparators(album + "/a.jpg")).toStdWString().c_str(), odd.c_str(), TRUE));
        const auto tidy = qScopeGuard([&] { DeleteFileW(odd.c_str()); });
        const QStringList files{album, rig.photos(1).at(0)};
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString&, qint64) { return point == FaultPoint::BeforeRename; });
        CopyMoveService service;
        QSignalSpy done(&service, &CopyMoveService::batchFinished), finished(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer(files, t.to, mode, CopyMoveService::CollisionPolicy::RenameBoth);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QStringList failed;
        for (const auto& item : finished) if (!item.at(2).toBool()) failed << item.at(3).toString().section(':', 0, 0);
        QCOMPARE(failed, (QStringList{"UnsupportedPath", "Incomplete"}));
        QCOMPARE(entriesIn(t.to + "/album"), (QStringList{"a.jpg", "m.jpg", "notes", "z.jpg"}));
        QCOMPARE(bytesOf(t.to + "/album/notes"), QByteArray("notes"));
        QVERIFY(QFile::exists(t.to + "/p000.jpg"));
        int recorded = 0;
        for (const Recorded& r : read(*rig.journal)) for (const auto& item : r.items) recorded += item.outcome && item.outcome->outcome == Outcome::Done;
        QCOMPARE(recorded, 6);                       // four files, the folder that was made, and the photo after it
    }
#endif
    void aCopyStaysReadOnlyAndAMoveRemovesTheReadOnlyOriginal() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(3);
        for (const QString& f : files) QVERIFY(QFile::setPermissions(f, QFile::ReadOwner | QFile::ReadUser));
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString&, qint64) { return point == FaultPoint::BeforeRename; });
        QVERIFY(t.run({files.at(0)}, CopyMoveService::TransferMode::Move));
        QVERIFY(t.warnings.isEmpty());
        QVERIFY(!QFile::exists(files.at(0)));
        QVERIFY(!QFileInfo(t.to + "/p000.jpg").permission(QFile::WriteOwner));
        QVERIFY(t.run({files.at(1)}, CopyMoveService::TransferMode::Copy));
        QVERIFY(QFile::exists(files.at(1)));
        QVERIFY(!QFileInfo(t.to + "/p001.jpg").permission(QFile::WriteOwner));
        // An original that can't be removed stays, and that is said.
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString&, qint64) { return point == FaultPoint::BeforeRename || point == FaultPoint::RemoveSource; });
        QVERIFY(t.run({files.at(2)}, CopyMoveService::TransferMode::Move));
        QVERIFY(t.warnings.value("p002.jpg").startsWith("SourceKept: copied successfully, but could not delete"));
        QVERIFY(QFile::exists(files.at(2)) && QFile::exists(t.to + "/p002.jpg"));
        for (const QString& f : {files.at(1), files.at(2), t.to + "/p000.jpg", t.to + "/p001.jpg", t.to + "/p002.jpg"}) QFile::setPermissions(f, QFile::ReadOwner | QFile::WriteOwner);
    }
    void aFilesystemWithoutANoReplaceRename() {
#ifndef Q_OS_LINUX
        QSKIP("Linux only");
#else
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(2);
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::Place && path.endsWith("p001.jpg")) writeBytes(path, "somebody else's");
            return point == FaultPoint::NoReplaceUnsupported;
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Copy));
        QCOMPARE(entriesIn(t.to), (QStringList{"p000.jpg", "p001.jpg"}));
        QCOMPARE(bytesOf(t.to + "/p000.jpg"), bytesOf(files.at(0)));
        QCOMPARE(bytesOf(t.to + "/p001.jpg"), QByteArray("somebody else's"));
#endif
    }
    void theLastCopyNeverKeepsATemporaryName_data() {
        QTest::addColumn<bool>("taken");
        QTest::newRow("the name is taken") << true;
        QTest::newRow("the rename fails") << false;
    }
    void theLastCopyNeverKeepsATemporaryName() {
        QFETCH(bool, taken);
        bool failed = false;
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(1);
        const QByteArray bytes = bytesOf(files.at(0));
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::BeforeRename) return true;
            if (point == FaultPoint::Place && path.endsWith("/p000.jpg")) {
                QFile::remove(files.at(0));          // the original goes, and somebody takes the name
                if (!taken) return !std::exchange(failed, true);
                writeBytes(path, "somebody else's");
            }
            return false;
        });
        QVERIFY(t.run(files, CopyMoveService::TransferMode::Move));
        if (!taken) {
            QVERIFY(t.errors.value("p000.jpg").startsWith("CopyUnconfirmed"));
            QCOMPARE(entriesIn(t.to), QStringList{"p000.jpg"});
            QCOMPARE(bytesOf(t.to + "/p000.jpg"), bytes);
            QVERIFY(!isMarked(t.to + "/p000.jpg"));
            return;
        }
        QVERIFY(t.errors.value("p000 (2).jpg").startsWith("CopyUnconfirmed"));
        QCOMPARE(entriesIn(t.to), (QStringList{"p000 (2).jpg", "p000.jpg"}));
        QCOMPARE(bytesOf(t.to + "/p000 (2).jpg"), bytes);
        QVERIFY(!isMarked(t.to + "/p000 (2).jpg"));  // it has a name, so it is an ordinary file
        QCOMPARE(bytesOf(t.to + "/p000.jpg"), QByteArray("somebody else's"));
        // Its record says where it is now.
        bool named = false;
        for (const Recorded& r : read(*rig.journal))
            for (const auto& item : r.items) named = named || item.intent.target == t.to + "/p000 (2).jpg";
        QVERIFY(named);
    }
    void overwriteIsStillRefused() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(1);
        writeBytes(t.to + "/p000.jpg", "older");
        QSignalSpy ready(&t.service, &CopyMoveService::transferPlanReady);
        const quint64 id = t.service.planTransfer(files, t.to, CopyMoveService::TransferMode::Copy, "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QVERIFY(!t.service.confirmTransfer(id, CopyMoveService::CollisionPolicy::Overwrite, true));
        QVERIFY(!t.service.active());
        QCOMPARE(bytesOf(t.to + "/p000.jpg"), QByteArray("older"));
        QVERIFY(read(*rig.journal).empty());
    }

    // ---- an in-place write (tests 16 and 19), as the sidecar service will do it ----
    void theBackupNameIsRecordedBeforeTheReplace() {
        Rig rig;
        writeBytes(rig.file("a.xmp"), "rating=3");
        QVERIFY(rig.killed({"sidecar-replace"}));
        QVERIFY(!QFile::exists(rig.file("a.xmp")));
        rig.install();
        const auto report = rig.journal->reconcile();
        QCOMPARE(report.backups.size(), 1u);
        QCOMPARE(report.backups[0].state, BackupState::Restored);
        QCOMPARE(bytesOf(rig.file("a.xmp")), QByteArray("rating=3"));
        QCOMPARE(entriesIn(rig.media()), QStringList{"a.xmp"});
    }
    void aGivenBackupNameIsUsedAndNeverReused() {
        Rig rig;
        const QString target = rig.file("a.xmp"), fresh = rig.file("new"), backup = copy_safety::backupPathFor(target);
        writeBytes(target, "rating=3");
        writeBytes(fresh, "rating=4");
        QVERIFY(QFileInfo(backup).fileName().startsWith(".~gb"));
        writeBytes(backup, "an earlier original");
        QString error;
        QVERIFY(!copy_safety::replaceFileAtomically(fresh, target, &error, nullptr, backup));
        QCOMPARE(bytesOf(backup), QByteArray("an earlier original"));
        QCOMPARE(bytesOf(target), QByteArray("rating=3"));
        QVERIFY(QFile::remove(backup));
        QVERIFY2(copy_safety::replaceFileAtomically(fresh, target, &error, nullptr, backup), qPrintable(error));
        QCOMPARE(entriesIn(rig.media()), (QStringList{QFileInfo(backup).fileName(), "a.xmp"}));
        QCOMPARE(bytesOf(target), QByteArray("rating=4"));
        QCOMPARE(bytesOf(backup), QByteArray("rating=3"));                          // the caller's to compare and remove
    }
    // Another program saves the sidecar after it was sealed and before it is replaced. Both versions survive (review of part one, B3).
    void anEditBetweenTheSealAndTheReplaceSurvives_data() {
        QTest::addColumn<bool>("edited");
        QTest::addColumn<bool>("simpleVolume");
        for (const bool edited : {false, true}) for (const bool simple : {false, true})
            QTest::addRow("%s, %s", edited ? "edited" : "not edited", simple ? "volume without a one-step replace" : "ordinary volume") << edited << simple;
    }
    void anEditBetweenTheSealAndTheReplaceSurvives() {
        QFETCH(bool, edited);
        QFETCH(bool, simpleVolume);
        Rig rig;
        rig.install();
        const QString sidecar = rig.file("a.xmp");
        writeBytes(sidecar, "rating=3");
        OperationHeader header;
        header.kind = Kind::SidecarWrite; header.itemCount = 1; header.totalPathBytes = 2000;
        auto operation = rig.journal->begin(header, nullptr);
        QVERIFY(operation);
        std::error_code failure;
        ItemIntent intent;
        intent.kind = Kind::SidecarWrite;
        intent.source = mutation_journal::snapshotOf(*snapshotTarget(assets::detail::nativePath(sidecar), failure));
        intent.target = sidecar;
        intent.partialPath = copy_safety::temporaryPathFor(sidecar);
        intent.backupPath = copy_safety::backupPathFor(sidecar);
        intent.preimagePath = operation->preimagePathFor(0);
        QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
        QVERIFY(writeBytes(intent.partialPath, "rating=4"));
        QCOMPARE(operation->sealPreimage(0).code, Code::Ok);
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            // The last moment before the replace. The same size on purpose.
            if (point == FaultPoint::Replace && edited) writeBytes(sidecar, "rating=5");
            return simpleVolume && (point == FaultPoint::ReplaceUnsupported || point == FaultPoint::NoReplaceUnsupported);
        });
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        QString error;
        QVERIFY2(mutation_journal::replaceInPlace(*operation, intent, &error), qPrintable(error));
        QCOMPARE(QFile::exists(intent.backupPath), edited);
        QCOMPARE(operation->recordOutcomes({{0, Outcome::Done, {}, {}, {}, 0, {}}}).code, Code::Ok);
        QCOMPARE(operation->setState(State::Completed).code, Code::Ok);
        operation.reset();
        const auto report = rig.journal->reconcile();
        QCOMPARE(bytesOf(sidecar), QByteArray("rating=4"));
        QCOMPARE(report.backups.size(), edited ? 1u : 0u);
        QCOMPARE(QFile::exists(intent.backupPath), edited);
        if (edited) {
            QCOMPARE(bytesOf(intent.backupPath), QByteArray("rating=5"));
            QCOMPARE(report.backups[0].backupPath, intent.backupPath);
        }
    }

    // A sidecar that didn't exist when it was planned. One that appeared meanwhile isn't replaced.
    void aNewSidecarNeverReplacesOne_data() {
        QTest::addColumn<bool>("appears");
        QTest::newRow("still free") << false;
        QTest::newRow("another program made one") << true;
    }
    void aNewSidecarNeverReplacesOne() {
        QFETCH(bool, appears);
        Rig rig;
        rig.install();
        const QString sidecar = rig.file("a.xmp");
        OperationHeader header;
        header.kind = Kind::SidecarWrite; header.itemCount = 1; header.totalPathBytes = 2000;
        auto operation = rig.journal->begin(header, nullptr);
        QVERIFY(operation);
        ItemIntent intent;
        intent.kind = Kind::SidecarWrite;
        intent.source.path = intent.target = sidecar;
        intent.partialPath = copy_safety::temporaryPathFor(sidecar);
        QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
        QVERIFY(writeBytes(intent.partialPath, "rating=4"));
        QCOMPARE(operation->sealPreimage(0).code, Code::Ok);
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::Replace && appears) writeBytes(sidecar, "rating=5");
            return false;
        });
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        QString error;
        QCOMPARE(mutation_journal::replaceInPlace(*operation, intent, &error), !appears);
        QCOMPARE(error.isEmpty(), !appears);
        QCOMPARE(bytesOf(sidecar), appears ? QByteArray("rating=5") : QByteArray("rating=4"));
        QCOMPARE(QFile::exists(intent.partialPath), appears);
    }

    // The replace fails with the original set aside, and another program saves a file under its name at once. The held original
    // has exactly the sealed content, and must stay all the same (review of part one, round 2).
    void aFailedReplaceKeepsTheHeldOriginal() {
        Rig rig;
        rig.install();
        const QString sidecar = rig.file("a.xmp");
        writeBytes(sidecar, "rating=3");
        OperationHeader header;
        header.kind = Kind::SidecarWrite; header.itemCount = 1; header.totalPathBytes = 2000;
        auto operation = rig.journal->begin(header, nullptr);
        QVERIFY(operation);
        std::error_code failure;
        ItemIntent intent;
        intent.kind = Kind::SidecarWrite;
        intent.source = mutation_journal::snapshotOf(*snapshotTarget(assets::detail::nativePath(sidecar), failure));
        intent.target = sidecar;
        intent.partialPath = copy_safety::temporaryPathFor(sidecar);
        intent.backupPath = copy_safety::backupPathFor(sidecar);
        intent.preimagePath = operation->preimagePathFor(0);
        QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
        QVERIFY(writeBytes(intent.partialPath, "rating=4"));
        QCOMPARE(operation->sealPreimage(0).code, Code::Ok);
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::RestoreBackup) writeBytes(sidecar, "theirs");
            return point == FaultPoint::ReplacePartial || point == FaultPoint::RestoreBackup;
        });
        const auto unhook = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        bool displaced = false;
        QString error;
        QVERIFY(!mutation_journal::replaceInPlace(*operation, intent, &error, &displaced));
        QVERIFY(displaced);
        QCOMPARE(bytesOf(intent.backupPath), QByteArray("rating=3"));
        QCOMPARE(operation->recordOutcomes({{0, Outcome::OriginalDisplaced, {}, {}, {}, 0, error}}).code, Code::Ok);
        QCOMPARE(operation->setState(State::Failed).code, Code::Ok);
        operation.reset();
        const auto report = rig.journal->reconcile();
        QCOMPARE(bytesOf(sidecar), QByteArray("theirs"));
        QCOMPARE(bytesOf(intent.backupPath), QByteArray("rating=3"));
        QCOMPARE(report.backups.size(), 1u);
        QCOMPARE(report.backups[0].backupPath, intent.backupPath);
    }

    // ---- volumes without a file index (test 14) ----
    void movingWithoutAFileIndex() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        copy_safety::noFileIndexHookForTesting = noIndex;
        glancelot::detail::noFileIndexForTesting = noIndexCore;
        const QStringList files = rig.photos(3);
        QSignalSpy ready(&t.service, &CopyMoveService::transferPlanReady), done(&t.service, &CopyMoveService::batchFinished);
        const quint64 id = t.service.planTransfer(files, t.to, CopyMoveService::TransferMode::Move, "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        writeBytes(files.at(1), "edited after the plan");
        QVERIFY(t.service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth, false));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QCOMPARE(entriesIn(t.to), (QStringList{"p000.jpg", "p002.jpg"}));
        QCOMPARE(bytesOf(files.at(1)), QByteArray("edited after the plan"));
        QCOMPARE(read(*rig.journal).at(0).items.at(1).outcome->outcome, Outcome::Changed);
    }
    void withoutAFileIndexSizeAndTimeDecide() {
        Rig rig;
        rig.install();
        copy_safety::noFileIndexHookForTesting = noIndex;
        glancelot::detail::noFileIndexForTesting = noIndexCore;
        const QStringList files = rig.photos(3);
        const auto snapshot = [&](int i) {
            std::error_code error;
            return *snapshotTarget(assets::detail::nativePath(files.at(i)), error);
        };
        const MutationTarget first = snapshot(0), second = snapshot(1);
        QVERIFY(first.identity == second.identity);
        QCOMPARE(assets::detail::compareToSnapshot(first), assets::detail::SnapshotState::Same);
        writeBytes(files.at(0), "edited");
        QCOMPARE(assets::detail::compareToSnapshot(first), assets::detail::SnapshotState::Changed);
        glancelot::detail::noFileIndexForTesting = nullptr;      // an index that only one side has decides nothing
        QCOMPARE(assets::detail::compareToSnapshot(second), assets::detail::SnapshotState::Changed);
        glancelot::detail::noFileIndexForTesting = noIndexCore;
        auto service = rig.deleter();
        QSignalSpy ready(service.get(), &FileOperationService::planReady), done(service.get(), &FileOperationService::finished);
        service->plan(files, "grid");
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QCOMPARE(ready.at(0).at(1).toMap().value("fileCount").toInt(), 3);
        QVERIFY(service->confirm(ready.at(0).at(0).toULongLong()));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
        QCOMPARE(read(*rig.journal).at(0).summary.done, 0u + 3u);
    }
};

int main(int argc, char** argv) {
#ifdef Q_OS_WIN
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);     // a crash ends the test program without a dialog or a report
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    if (argc > 4 && QByteArray(argv[4]) == "exit-in-a-sweep") std::atexit(endTheSweep);
    QCoreApplication app(argc, argv);
    if (argc > 1 && QByteArray(argv[1]).startsWith("--")) return childMain(app.arguments());
    OperationJournalServiceTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "operation_journal_service_tests.moc"
