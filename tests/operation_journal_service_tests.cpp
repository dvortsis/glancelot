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
        mutation_journal::install(mutation_journal::adapt(journal));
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

int childMain(const QStringList& args) {
    const QString media = args.value(3), what = args.value(4);
    mutation_journal::install(mutation_journal::adapt(std::shared_ptr<OperationJournal>(OperationJournal::open(args.value(2), nullptr))));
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

    // ---- volumes without a file index (test 14) ----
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
