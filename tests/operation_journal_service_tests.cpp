// B2-SLIM-B2: the file services recording into the operation journal (docs/contracts/OPERATION-JOURNAL.md, tests 14 to 22 and 24 to
// 27 of the B2-slim decision). Generated files and a fake trash only. The crash cases start this executable again as a child that
// ends itself in the middle of an operation, and then let a new journal reconcile what is left.
#include <QtTest>
#include <QProcess>
#include <QTemporaryDir>
#include <atomic>
#include <csignal>
#include <mutex>
#include "operation_journal_internal.hpp"   // first: it sets NOMINMAX before windows.h
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "mutation_journal.hpp"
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
        return true;
    }
};

int childMain(const QStringList& args) {
    const QString media = args.value(3), what = args.value(4);
    mutation_journal::install(mutation_journal::adapt(std::shared_ptr<OperationJournal>(OperationJournal::open(args.value(2), nullptr)), args.value(2)));
    if (what == "rename-between") {                  // the direct rename doesn't work, so the item goes through a name of its own
        const QString direct = media + "/Photo.JPG";
        static int tries = 0;
        copy_safety::setFaultHookForTesting([direct](FaultPoint point, const QString& path, qint64) {
            if (point != FaultPoint::BeforeRename || path != direct) return false;
            if (++tries == 2) die();
            return true;
        });
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady), done(&service, &MutationService::renameFinished);
        service.planRename(media + "/photo.jpg", "Photo.JPG", "file");
        if (!ready.wait(20000) || !service.confirmRename(ready.at(0).at(0).toULongLong())) return 3;
        done.wait(20000);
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
        QCOMPARE(done.at(0).at(1).toMap().value("error").toString(), kNotice);
        QVERIFY(!QFile::exists(rig.file("Trip")));
        QVERIFY(service.startCreateFolder(rig.media(), "Other") != 0);          // another folder asks again
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 20000);
        QVERIFY(!QFile::exists(rig.file("Other")));
        QVERIFY(service.startCreateFolder(rig.media(), "Other") != 0);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 3, 20000);
        QVERIFY(done.at(2).at(1).toMap().value("success").toBool());
        QVERIFY(QFileInfo(rig.file("Other")).isDir());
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
    void aFolderSaysWhyItStopped_data() {
        QTest::addColumn<CopyMoveService::TransferMode>("mode");
        QTest::newRow("copy") << CopyMoveService::TransferMode::Copy;
        QTest::newRow("move to another drive") << CopyMoveService::TransferMode::Move;
    }
    void aFolderSaysWhyItStopped() {
        QFETCH(CopyMoveService::TransferMode, mode);
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QString album = rig.file("Album");
        QVERIFY(QDir().mkpath(album));
        for (int i = 0; i < 70; ++i) writeBytes(album + QStringLiteral("/p%1.jpg").arg(i, 3, 10, QLatin1Char('0')), "photo");
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::Place && path.endsWith("p063.jpg")) journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
            return point == FaultPoint::BeforeRename;
        });
        QVERIFY(t.run({album}, mode));
        QCOMPARE(t.errors.value("Album"), "NotRecorded: " + mutation_journal::stoppedText());
        QCOMPARE(t.failed, 1);
        QCOMPARE(entriesIn(t.to + "/Album").size(), 64);
        QCOMPARE(entriesIn(album).size(), mode == CopyMoveService::TransferMode::Copy ? 70 : 6);
        for (int i = 64; i < 70; ++i) QVERIFY(QFile::exists(album + QStringLiteral("/p%1.jpg").arg(i, 3, 10, QLatin1Char('0'))));
    }
    // Neither name works, so the last copy keeps its temporary one. Then its record must stay, or the sweep would take it for a leftover.
    void theLastCopyWithoutANameKeepsItsRecord() {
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
        const QString to = rig.temp.filePath("to");
        QCOMPARE(entriesIn(to).size(), 1);
        const QString kept = to + "/" + entriesIn(to).at(0);
        QVERIFY(copy_safety::isTemporaryName(QFileInfo(kept).fileName()));
        rig.install();
        rig.journal->reconcile();
        journal::detail::limits().retained = 0;
        copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
        const auto back = qScopeGuard([] { copy_safety::sweepClockAheadForTesting = 0; });
        Transfer later(rig);
        for (int i = 0; i < 3; ++i) QVERIFY(later.run({files.at(1)}, CopyMoveService::TransferMode::Copy));
        QCOMPARE(bytesOf(kept), bytes);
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
        const QStringList files = rig.photos(3);
        QVERIFY(t.run({files.at(0)}, CopyMoveService::TransferMode::Copy));
        QVERIFY(QFile::exists(other));               // no record names it, but it is younger than 24 hours
        rig.install();
        QVERIFY(t.run({files.at(1)}, CopyMoveService::TransferMode::Copy));
        QVERIFY(QFile::exists(other));
        copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
        const auto back = qScopeGuard([] { copy_safety::sweepClockAheadForTesting = 0; });
        QVERIFY(t.run({files.at(2)}, CopyMoveService::TransferMode::Copy));
        QVERIFY(!QFile::exists(other));              // a leftover that surely nobody needs goes, records or not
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
        QCOMPARE(mutation_journal::unnamed(all), QStringList());
        writeBytes(record, intact);
        QCOMPARE(mutation_journal::unnamed(all), QStringList{unnamed});
        // So might one whose end is lost, which only a kept copy that it doesn't mention shows, and one of a newer version.
        const QString stray = rig.journalDir() + "/pre-" + QFileInfo(record).completeBaseName().mid(3) + "-7.bin";
        writeBytes(stray, "a copy");
        QCOMPARE(mutation_journal::unnamed(all), QStringList());
        QVERIFY(QFile::remove(stray));
        QCOMPARE(mutation_journal::unnamed(all), QStringList{unnamed});
        lines = intact.split('\n');
        QJsonObject header;
        QVERIFY(journal::detail::openLine(lines[0], &header));
        header.remove("crc");
        header["v"] = kSchemaVersion + 1;
        lines[0] = journal::detail::sealLine(header).chopped(1);
        writeBytes(record, lines.join('\n'));
        QCOMPARE(mutation_journal::unnamed(all), QStringList());
        writeBytes(record, intact);
        // So might the records in a folder that can't be opened. Where there never was a folder, only the age counts.
        mutation_journal::install(mutation_journal::adapt(nullptr, rig.journalDir()));
        QVERIFY(t.run({files.at(1)}, CopyMoveService::TransferMode::Copy));
        QCOMPARE(both(), std::pair(true, true));
        mutation_journal::install(mutation_journal::adapt(nullptr, rig.temp.filePath("no journal here")));
        QVERIFY(t.run({files.at(3)}, CopyMoveService::TransferMode::Copy));
        QCOMPARE(both(), std::pair(false, false));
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
            if (point == FaultPoint::RemoveSource) steps << (bytesOf(t.to + "/p001.jpg") == bytes ? "remove, copy complete" : "remove");
            return point == FaultPoint::BeforeRename;
        });
        QVERIFY(t.run({files.at(1)}, CopyMoveService::TransferMode::Move));
        QCOMPARE(steps, (QStringList{"sync", "remove, copy complete"}));
        QVERIFY(!QFile::exists(files.at(1)));
        QCOMPARE(bytesOf(t.to + "/p001.jpg"), bytes);
    }
    void aReadOnlyFileGoesToAnotherDrive() {
        Rig rig;
        rig.install();
        Transfer t(rig);
        const QStringList files = rig.photos(2);
        for (const QString& f : files) QVERIFY(QFile::setPermissions(f, QFile::ReadOwner | QFile::ReadUser));
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString&, qint64) { return point == FaultPoint::BeforeRename; });
        QVERIFY(t.run({files.at(0)}, CopyMoveService::TransferMode::Move));
        QVERIFY(t.warnings.isEmpty());
        QVERIFY(!QFile::exists(files.at(0)));
        QVERIFY(!QFileInfo(t.to + "/p000.jpg").permission(QFile::WriteOwner));
        QVERIFY(t.run({files.at(1)}, CopyMoveService::TransferMode::Copy));
        QVERIFY(QFile::exists(files.at(1)));
        QVERIFY(!QFileInfo(t.to + "/p001.jpg").permission(QFile::WriteOwner));
        for (const QString& f : {files.at(1), t.to + "/p000.jpg", t.to + "/p001.jpg"}) QFile::setPermissions(f, QFile::ReadOwner | QFile::WriteOwner);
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
            return;
        }
        QVERIFY(t.errors.value("p000 (2).jpg").startsWith("CopyUnconfirmed"));
        QCOMPARE(entriesIn(t.to), (QStringList{"p000 (2).jpg", "p000.jpg"}));
        QCOMPARE(bytesOf(t.to + "/p000 (2).jpg"), bytes);
        QCOMPARE(bytesOf(t.to + "/p000.jpg"), QByteArray("somebody else's"));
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
    QCoreApplication app(argc, argv);
    if (argc > 1 && QByteArray(argv[1]).startsWith("--")) return childMain(app.arguments());
    OperationJournalServiceTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "operation_journal_service_tests.moc"
