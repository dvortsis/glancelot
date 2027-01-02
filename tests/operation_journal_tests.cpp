// B2-SLIM-A: the operation journal engine (docs/contracts/OPERATION-JOURNAL.md, tests 1 to 13 of the B2-slim decision), against
// generated files and a fake trash. The crash cases start this executable again as a child that ends itself at a named step,
// the way a crash or a power cut ends the viewer, and then let a new journal reconcile what is left.
#include <QtTest>
#include <QCryptographicHash>
#include <QProcess>
#include <QSemaphore>
#include <QTemporaryDir>
#include <csignal>
#include <filesystem>
#include <iostream>
#include <thread>
#include "operation_journal_internal.hpp"   // first: it sets NOMINMAX before windows.h
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#ifdef Q_OS_WIN
#include <io.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace glancelot::journal;
using cstest::entriesIn;
using cstest::writeBytes;
using detail::Point;
using glancelot::TargetKind;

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
const QByteArray kOld("rating=3 of an old sidecar"), kNew("rating=4 of a new sidecar!");      // the same size on purpose

TargetSnapshot snapshot(const QString& path) {
    const auto at = detail::look(path);
    TargetSnapshot s;
    s.path = path;
    if (at.seen == detail::Seen::Present) {
        s.kind = at.now.kind; s.link = at.now.link; s.identity = at.now.identity; s.bytes = qint64(at.now.bytes); s.modified = at.now.modified;
    }
    return s;
}
// Moves files to a folder of its own, so that nothing reaches the real trash.
struct FakeTrash : glancelot::TrashBackend {
    QString bin;
    QStringList moved;
    bool fails{};
    glancelot::DeleteResult moveToTrash(const glancelot::MutationTarget& target) override {
        const QString path = QDir::fromNativeSeparators(QString::fromStdU16String(target.path.u16string()));
        moved.append(path);
        if (fails) return {target.path, glancelot::DeleteOutcome::TrashUnavailable, "no trash here"};
        const bool ok = QDir().mkpath(bin) && QFile::rename(path, bin + "/" + QFileInfo(path).fileName());
        return {target.path, ok ? glancelot::DeleteOutcome::Trashed : glancelot::DeleteOutcome::Failed, {}};
    }
};

// ---- a small service that follows the contract's protocol -----------------------------------------------------------
// The steps a run can be killed at, in order. "copied" is inside sealPreimage, before its record.
ItemIntent plan(const QString& what, const QString& media, const Operation& operation, quint32 index = 0) {
    ItemIntent i;
    i.index = index;
    i.source = snapshot(media + "/a.jpg");
    if (what == "trash") return i;
    if (what == "copy") { i.kind = Kind::Copy; i.target = media + "/copy.jpg"; i.partialPath = media + "/.~gl0000000a.tmp"; }
    if (what == "move") { i.kind = Kind::Move; i.target = media + "/moved.jpg"; }
    if (what == "rename") { i.kind = Kind::Rename; i.target = media + "/renamed.jpg"; }
    if (what == "case") { i.kind = Kind::Rename; i.target = media + "/A.jpg"; i.backupPath = media + "/.tmp_rename_0a"; }
    if (what == "folder") { i.kind = Kind::CreateFolder; i.target = i.source.path = media + "/New Folder"; i.source = snapshot(i.target); i.source.kind = TargetKind::Folder; }
    if (what == "sidecar" || what == "new-sidecar") {
        i.kind = Kind::SidecarWrite;
        i.target = media + (what == "sidecar" ? "/a.xmp" : "/new.xmp");
        i.source = snapshot(i.target);
        i.partialPath = media + "/.~gl0000000b.tmp";
        if (what == "sidecar") { i.backupPath = media + "/.~gb0000000b.tmp"; i.preimagePath = operation.preimagePathFor(index); }
    }
    return i;
}
bool mutate(const QString& what, const ItemIntent& i, Operation& operation, const std::function<void(const char*)>& at) {
    const auto partial = [&](const QByteArray& data) {
        if (!writeBytes(i.partialPath, data.first(data.size() / 2))) return false;
        at("copying");
        return writeBytes(i.partialPath, data);
    };
    if (what == "trash") return QDir().mkpath(QFileInfo(i.source.path).path() + "/bin") && QFile::rename(i.source.path, QFileInfo(i.source.path).path() + "/bin/a.jpg");
    if (what == "folder") return QDir().mkdir(i.target);
    if (what == "move" || what == "rename") return QFile::rename(i.source.path, i.target);
    if (what == "copy") return partial(bytesOf(i.source.path)) && QFile::rename(i.partialPath, i.target);
    if (what == "case") {
        if (!QFile::rename(i.source.path, i.backupPath)) return false;
        at("away");
        return QFile::rename(i.backupPath, i.target);
    }
    if (!partial(kNew) || operation.sealPreimage(i.index).code != Code::Ok) return false;
    at("sealed");
    if (what == "new-sidecar") return QFile::rename(i.partialPath, i.target);
    // ReplaceFileW as documented: the original goes to the backup name, then the new file takes its place.
    if (!QFile::rename(i.target, i.backupPath)) return false;
    at("away");
    if (!QFile::rename(i.partialPath, i.target)) return false;
    at("replaced");
    return QFile::remove(i.backupPath);
}
// One operation with one item. Ends the process at `killAt`; returns the id otherwise.
quint64 serve(OperationJournal& journal, const QString& what, const QString& media, const QString& killAt, State last = State::Completed) {
    const auto at = [&](const char* step) { if (killAt == QLatin1String(step)) die(); };
    detail::setHookForTesting([&](Point p, const QString&) { if (p == Point::PreimageCopied) at("copied"); return false; });
    const auto unhook = qScopeGuard([] { detail::setHookForTesting({}); });
    OperationHeader header;
    header.itemCount = 1; header.origin = "grid";
    header.kind = what == "sidecar" || what == "new-sidecar" ? Kind::SidecarWrite : Kind::Rename;
    Status status;
    auto operation = journal.begin(header, &status);
    if (!operation) return 0;
    at("header");
    const ItemIntent intent = plan(what, media, *operation);
    if (operation->recordIntents({intent}).code != Code::Ok) return 0;
    at("intent");
    if (!mutate(what, intent, *operation, at)) return 0;
    at("mutated");
    ItemOutcome outcome;
    outcome.outcome = Outcome::Done;
    outcome.undo = std::uint32_t(what == "sidecar" ? UndoCapability::RestorePreimage : what == "new-sidecar" || what == "copy" ? UndoCapability::TrashCopy : UndoCapability::None);
    if (operation->recordOutcomes({outcome}).code != Code::Ok) return 0;
    at("outcome");
    return operation->setState(last).code == Code::Ok ? operation->id().value : 0;
}
// The line with the first intent. In the record of a sidecar write, the grant that begin() writes comes before it.
qsizetype intentLineOf(const QByteArrayList& lines) {
    for (qsizetype i = 0; i < lines.size(); ++i) if (lines[i].contains("\"type\":\"intent\"")) return i;
    return 1;
}
ItemIntent sidecarIntent(const QString& path, const Operation& operation, quint32 index) {
    ItemIntent i;
    i.index = index; i.kind = Kind::SidecarWrite; i.target = path; i.source = snapshot(path); i.preimagePath = operation.preimagePathFor(index);
    i.partialPath = QFileInfo(path).path() + QStringLiteral("/.~gl%1.tmp").arg(index, 8, 16, QLatin1Char('0'));
    i.backupPath = QFileInfo(path).path() + QStringLiteral("/.~gb%1.tmp").arg(index, 8, 16, QLatin1Char('0'));
    writeBytes(i.partialPath, kNew);
    return i;
}
QByteArray counts(const OperationSummary& s) {
    return QStringLiteral("%1 %2/%3/%4/%5/%6").arg(detail::hex(s.id.value)).arg(s.done).arg(s.failed).arg(s.unknown).arg(s.notStarted).arg(s.displaced).toLatin1();
}
bool noIndex(const QString&) { return true; }
std::unique_ptr<Operation> beginOne(OperationJournal& journal, Kind kind = Kind::Trash) {
    OperationHeader header;
    header.kind = kind; header.itemCount = 1;
    return journal.begin(header, nullptr);
}
quint64 complete(OperationJournal& journal) {          // an operation with nothing in it; finishing one prunes older ones
    auto operation = journal.begin({}, nullptr);
    return operation && operation->setState(State::Completed).code == Code::Ok ? operation->id().value : 0;
}
bool lists(const OperationJournal& journal, quint64 id) {
    for (const auto& s : journal.list(1000)) if (s.id.value == id) return true;
    return false;
}

// A sidecar write up to its outcome, without the end. Two for the same media folder can't run at once: `name` tells their files apart.
struct Rating { std::unique_ptr<Operation> operation; ItemIntent intent; };
Rating rating(OperationJournal& journal, const QString& media, const QString& name = QStringLiteral("a"), bool outcome = true) {
    Rating r{beginOne(journal, Kind::SidecarWrite), {}};
    if (!r.operation) return {};
    const QString path = media + '/' + name + ".xmp";
    if (!QFile::exists(path) && !writeBytes(path, kOld)) return {};
    ItemIntent& i = r.intent;
    i.kind = Kind::SidecarWrite; i.target = path; i.source = snapshot(path); i.preimagePath = r.operation->preimagePathFor(0);
    i.partialPath = media + "/.~gl0000000" + name + ".tmp"; i.backupPath = media + "/.~gb0000000" + name + ".tmp";
    if (r.operation->recordIntents({i}).code != Code::Ok || !mutate("sidecar", i, *r.operation, [](const char*) {})) return {};
    if (outcome && r.operation->recordOutcomes({{0, Outcome::Done, {}, {}, {}, std::uint32_t(UndoCapability::RestorePreimage), {}}}).code != Code::Ok) return {};
    return r;
}
quint64 rate(OperationJournal& journal, const QString& media) {
    const Rating r = rating(journal, media);
    return r.operation && r.operation->setState(State::Completed).code == Code::Ok ? r.operation->id().value : 0;
}
int ratingsIn(const OperationJournal& journal) {
    const auto all = journal.list(1000);
    return int(std::count_if(all.begin(), all.end(), [](const OperationSummary& s) { return s.header.kind == Kind::SidecarWrite; }));
}
// Waits until the clock shows another millisecond, so that what was made before is older for certain.
bool later() {
    const qint64 then = QDateTime::currentMSecsSinceEpoch();
    return QTest::qWaitFor([then] { return QDateTime::currentMSecsSinceEpoch() > then; }, 10000);
}

// Prunes as hard as it can: an ordinary finished operation goes, and `id` stays.
bool prunedPast(OperationJournal& journal, quint64 id) {
    detail::limits().retained = 0;
    const quint64 finished = complete(journal);
    return complete(journal) && !lists(journal, finished) && lists(journal, id);
}

// Child modes: <mode> <journal> <media> [what] [step]
int childMain(const QStringList& args) {
    const QString mode = args.value(1), media = args.value(3);
    FakeTrash trash;
    trash.bin = media + "/bin";
    const auto journal = OperationJournal::open(args.value(2), nullptr, &trash);
    if (!journal) return 2;
    if (mode == "--serve") {
        if (args.contains("no-index")) glancelot::copy_safety::noFileIndexHookForTesting = noIndex;
        return serve(*journal, args.value(4), media, args.value(5)) ? 0 : 3;
    }
    if (mode == "--hold") {                 // an operation that runs until stdin closes, then ends without a terminal state
        OperationHeader header;
        header.itemCount = 1;
        auto operation = journal->begin(header, nullptr);
        if (!operation || operation->recordIntents({plan("trash", media, *operation)}).code != Code::Ok) return 3;
        std::cout << "running" << std::endl;
        while (std::cin.get() != EOF) {}
        die();
    }
    if (mode == "--reconcile") {            // waits for the parent, so that two of these start together
        std::cout << "ready" << std::endl;
        if (std::cin.get() == EOF) return 4;
        const auto report = journal->reconcile();
        std::cout << report.operations.size() << std::endl;
        return 0;
    }
    if (mode == "--restore-kill") {         // dies inside restoreBackup or reconcile, between link and unlink
        detail::setHookForTesting([](Point p, const QString&) { if (p == Point::MoveBackLinked) die(); return false; });
        journal->reconcile();
        return 5;
    }
    if (mode == "--reconcile-kill") {       // dies after the outcomes are recorded, before preimages are removed
        detail::setHookForTesting([](Point p, const QString&) { if (p == Point::OutcomeDurable) die(); return false; });
        journal->reconcile();
        return 5;
    }
    if (mode == "--full-kill") {            // dies when the record that has to go after begin() is read, before anything of it is deleted
        detail::limits().retained = 1;
        journal->list();
        detail::setHookForTesting([](Point p, const QString&) { if (p == Point::Scan) die(); return false; });
        const auto operation = beginOne(*journal, Kind::SidecarWrite);
        return 5;
    }
    if (mode == "--list") {                 // everything the restart report needs, from list() and items() alone
        for (const auto& s : journal->list()) {
            Status status;
            std::size_t withIntent = 0;
            for (quint32 first = 0;;) {
                const auto page = journal->items(s.id, first, kMaxIntentBatch, &status);
                if (page.empty()) break;
                withIntent += page.size();
                first = page.back().intent.index + 1;
            }
            std::cout << counts(s).constData() << " " << int(s.state) << " " << withIntent << "\n";
        }
        return 0;
    }
    return 6;
}

struct Rig {
    QTemporaryDir temp;
    FakeTrash trash;
    QString journalDir() const { return temp.filePath("profile/journal"); }
    QString media() const { return temp.filePath("photos"); }
    QString file(const char* name) const { return media() + "/" + name; }
    Rig() {
        QDir().mkpath(media());
        trash.bin = temp.filePath("bin");
        writeBytes(file("a.jpg"), cstest::makeData(5000, 1));
        writeBytes(file("a.xmp"), kOld);
    }
    ~Rig() { detail::setHookForTesting({}); glancelot::copy_safety::noFileIndexHookForTesting = nullptr; detail::limits() = {}; }
    std::unique_ptr<OperationJournal> open() { glancelot::copy_safety::forgetUnsavedFoldersForTesting(); return OperationJournal::open(journalDir(), nullptr, &trash); }   // a new start of the viewer
    void start(QProcess& p, const QStringList& args) const {
        p.start(QCoreApplication::applicationFilePath(), QStringList{args.first(), journalDir(), media()} + args.mid(1));
    }
    // True when the child really was killed at the step, not when it finished or failed.
    bool killed(const QStringList& args) const {
        QProcess p;
        start(p, args);
        if (!p.waitForFinished(30000)) { p.kill(); p.waitForFinished(10000); return false; }
#ifdef Q_OS_WIN
        return p.exitCode() == kKilled;
#else
        return p.exitStatus() == QProcess::CrashExit && p.exitCode() == SIGKILL;
#endif
    }
    bool crash(const char* what, const char* step, bool withIndex = true) const {
        return killed(QStringList{"--serve", what, step} + (withIndex ? QStringList{} : QStringList{"no-index"}));
    }
    QString onlyRecord() const { return QDir(journalDir()).filePath(QDir(journalDir()).entryList({"op-*.gjl"}).value(0)); }
};
// A finished sidecar write whose item has no good result. The original is at the held name if `displaced`, otherwise the new file
// took its place and the outcome could not be recorded, or was recorded as Unknown.
quint64 brokenWrite(OperationJournal& journal, const Rig& rig, bool displaced, bool saidUnknown = false) {
    auto operation = beginOne(journal, Kind::SidecarWrite);
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    if (operation->recordIntents({intent}).code != Code::Ok || !writeBytes(intent.partialPath, kNew) || operation->sealPreimage(0).code != Code::Ok) return 0;
    if (!QFile::rename(intent.target, intent.backupPath)) return 0;
    if (displaced) {
        if (operation->recordOutcomes({{0, Outcome::OriginalDisplaced, {}, {}, {}, 0, "error 1177"}}).code != Code::Ok) return 0;
        if (!QFile::remove(intent.partialPath)) return 0;
    } else if (!QFile::rename(intent.partialPath, intent.target) || !QFile::remove(intent.backupPath)) return 0;
    if (saidUnknown && operation->recordOutcomes({{0, Outcome::Unknown, {}, {}, {}, 0, {}}}).code != Code::Ok) return 0;
    return operation->setState(State::Failed).code == Code::Ok ? operation->id().value : 0;
}
// The recorded result of item 0 of the only operation.
ItemOutcome resultOf(OperationJournal& journal) {
    const auto all = journal.list();
    if (all.size() != 1) return {99, Outcome::Failed, {}, {}, {}, 0, "not one operation"};
    const auto items = journal.items(all[0].id, 0, 1, nullptr);
    return items.size() == 1 && items[0].outcome ? *items[0].outcome : ItemOutcome{98, Outcome::Failed, {}, {}, {}, 0, "no outcome"};
}
ItemOutcome resultIn(OperationJournal& journal, OperationId id) { return journal.items(id, 0, 1, nullptr).at(0).outcome.value(); }
QList<int> tally(const OperationJournal::ReconcileReport& r) {     // done, not started, unknown, partials, restored
    QList<int> sum{0, 0, 0, 0, 0};
    for (const auto& o : r.operations) { sum[0] += o.resolvedDone; sum[1] += o.notStarted; sum[2] += o.stillUnknown; sum[3] += o.partialsRemoved; sum[4] += o.backupsRestored; }
    return sum;
}
}

class OperationJournalTests final : public QObject {
    Q_OBJECT
private slots:
    // 1. Format
    void recordsRoundTrip();
    void tornLastLineIsCutOffByReconcileOnly();
    void damageInTheMiddleIsNeverActedOn();
    void futureVersionIsReadOnly();
    void tooLargeIsRefusedBeforeAnything();
    void failedWriteNeverDamagesTheRecord();
    void indexIsOnlyACache();
    // 2. Reading
    void itemsArePaged();
    void freshProcessListsInterruptedOperations();
    // 3. Durability
    void killPoints_data();
    void killPoints();
    void everythingIsSyncedBeforeTheCallerGoesOn();
    void unsafeIntentsAreRefused();
    // 4. Restart
    void runningOperationIsLeftAlone();
    void twoProcessesResolveOnce();
    void replacedSourceStaysUnknown();
    void finishedWithoutAnOutcomeIsResolved();
    void cancelledReconcileContinuesNextStart();
    // 6, 7. Volumes
    void volumeWithoutFileIndex_data();
    void volumeWithoutFileIndex();
    void heldFileWithoutFileIndexIsKept();
    void offlineFolderIsLookedAtAgain_data();
    void offlineFolderIsLookedAtAgain();
    void missingNeedsProof();
    void partialIsKeptWhenItsSourceIsGone();
    void aPartialThatMayBeTheLastCopyIsMarked_data();
    void aPartialThatMayBeTheLastCopyIsMarked();
    void aPartialIsMarkedWhateverElseCannotBeRead_data();
    void aPartialIsMarkedWhateverElseCannotBeRead();
    void anOriginalThatWasAwayIsLookedAtAgain();
    void aRecordThatBreaksTheRulesIsDamaged_data();
    void aRecordThatBreaksTheRulesIsDamaged();
    void oneLineThatBreaksTheRulesIsEnough();
    void aPartialThatIsNotTheLastCopyIsNotMarked_data();
    void aPartialThatIsNotTheLastCopyIsNotMarked();
#ifdef Q_OS_WIN
    void aCopyMayReadFromAFolderThatEndsInADot();
#endif
    // 8, 9. Held files
    void displacedOriginalIsPutBackNextStart();
    void occupiedNameIsReported();
    void otherFileAtTheHeldNameStays();
    void vanishedHeldFileIsNoFinding();
    void failedMoveBackIsReportedNotRetried();
    void heldFileGoesToTheGivenTrash();
    void unrecordedHeldFileIsNeverTouched();
    // 10, 11. In-place writes
    void windowsReplaceKeepsTheRecordedFileAsBackup();
    void damagedPreimageStaysUnknown();
    void changedFileIsNotSealed();
    void preimageOutlivesACrashInReconcile();
    void crashBetweenLinkAndUnlink();
    void foreignEditIsNotOurResult_data();
    void foreignEditIsNotOurResult();
    void otherVolumeAtTheSamePlaceIsNotJudged();
    void changedCopyIsNotDone();
    void nameTakenDuringTheMoveBackIsKept();
    // What the journal deletes, and when
    void neededPreimageIsNeverDeleted_data();
    void neededPreimageIsNeverDeleted();
    void onlyPointerToAPartialIsNotPruned();
    void aRecordWithOnlyAPathKeepsTheCopy_data();
    void aRecordWithOnlyAPathKeepsTheCopy();
    void unreadableFileLeavesTheRecordAsItIs_data();
    void unreadableFileLeavesTheRecordAsItIs();
    void restoredFileThatCannotBeReadIsNotDoneLater();
    void originalEditedWhileHeldKeepsItsPreimage();
    void preimageGoesOnlyAfterTheOutcomeIsWritten();
    void preimageThatCannotGoKeepsItsRecord();
    void cutRecordKeepsItsPreimages_data();
    void cutRecordKeepsItsPreimages();
    void fullJournalRefusesInsteadOfDeleting();
    void sealingDoesNotSlowDown();
    // B2-SLIM-B1: what the services need
    void heldFileOnAnAbsentDriveIsReportedOnce();
    void foreignFileAfterAFailedReplaceIsNotOurs_data();
    void foreignFileAfterAFailedReplaceIsNotOurs();
    void editAfterACutReconcileIsNotOurs();
    void leftoverBackupIsNoticed();
    void originalOnAPulledCardIsPutBack();
    void leftoverOfAFailedReplaceIsDescribed();
    void readingOnlyTheNewPartChangesNothing();
    void sidecarThatAppearedIsNotSealed();
    void strandedOriginalIsNamed();
    void readOnlyPartialIsRemoved();
    void resolvedOperationsArePruned();
    void damagedRecordNamesTheHeldFile();
    void stillHeldOnlyLooks();
    void stillHeldSaysWhetherItCanGoBack();
    void stillHeldIsBounded();
    void onlyOpenItemsCanBeAskedFor();
    void aSharedListingIsOnlyForLooking();
    void keptCopyCanBeSaved();
    void aSavedCopyThatIsNotConfirmedSaysSo();
    void aSavedCopyWhoseNameIsTakenIsNoSuccess_data();
    void aSavedCopyWhoseNameIsTakenIsNoSuccess();
    void aSavedCopyInUseSaysSo();
    void aFilePutBackIsSettledOnceItIsSaved();
    void whatIsFoundFinishedIsSettledOnceItIsSaved_data();
    void whatIsFoundFinishedIsSettledOnceItIsSaved();
    void afterAnErrorItsFolderWaits_data();
    void afterAnErrorItsFolderWaits();
    void aNameThatIsTakenWhileTheDriveSavesItStays_data();
    void aNameThatIsTakenWhileTheDriveSavesItStays();
    void anUnfinishedCopyStaysWhenItsNameIsTaken_data();
    void anUnfinishedCopyStaysWhenItsNameIsTaken();
    void aSecondNameThatCannotBeRemovedIsNoOlderCopy_data();
    void aSecondNameThatCannotBeRemovedIsNoOlderCopy();
    void bothNamesStayWithoutProof_data();
    void bothNamesStayWithoutProof();
    void afterAnErrorNothingIsSettledInThisRun_data();
    void afterAnErrorNothingIsSettledInThisRun();
    void aFileThatHasItsNameAgainIsSettledOnceItIsSaved();
    void whatTheUserPutsBackIsSettledOnceItIsSaved();
    void aRecordIsOnTheDiskBeforeAnythingStarts();
    void aLinkedFolderIsNotFollowed_data();
    void aLinkedFolderIsNotFollowed();
    void damagedCopySaysSo();
    void damageNeverHidesAFile_data();
    void damageNeverHidesAFile();
    void damagedLastLineIsNotTorn_data();
    void damagedLastLineIsNotTorn();
    void damagedRecordBlocksNothingElse();
    void recordInUseLosesNothing_data();
    void recordInUseLosesNothing();
    void lastPartialIsNotDiscarded();
    void acceptUnreadableLooksOnceMore();
    void lookingForHeldFilesCanBeCancelled();
    void damagedNameIsNoKeptFile_data();
    void damagedNameIsNoKeptFile();
    void folderThatCannotBeListedCountsAsAway();
    void heldFileStaysUnlessOurContentHasTheName_data();
    void heldFileStaysUnlessOurContentHasTheName();
    void releaseRemovesOnlyTheProvenOriginal_data();
    void releaseRemovesOnlyTheProvenOriginal();
    void releaseKeepsARecordThatCanBeUndone();
    void releaseKeepsARecordWithAnotherCopy();
    void pruningNeverTrustsTheIndex();
    void anotherProgramsEditSurvivesTheReplace_data();
    void anotherProgramsEditSurvivesTheReplace();
    void discardRemovesWhatNothingElseCan_data();
    void discardRemovesWhatNothingElseCan();
    void discardWaitsForAFolderThatItCannotFind();
    void measuringBlocksNobody();
    // 12, 13. Bounds, no journal
    void pruningKeepsWhatIsNeeded();
    void sizeLimitHolds();
    // JOURNAL-SPEED: a journal with many records
    void aSidecarWriteMeasuresOnce_data();
    void aSidecarWriteMeasuresOnce();
    void aLateOutcomeIsRecorded();
    void theListingAgreesWithTheIndex();
    void theCheckListsTheFolderOnce();
    void aChangeAfterTheListingIsNoticed_data();
    void aChangeAfterTheListingIsNoticed();
    void twoWindowsKeepTheLimitOfTheHistory();
    void whatAWindowMayUseCountsForOthers();
    void whatAWindowMayUseCountsForOthersLater();
    void aCopyThatIsFinishedDuringTheListingCounts();
    void whatEndsAfterTheRecordsWereReadCounts_data();
    void whatEndsAfterTheRecordsWereReadCounts();
    void aLargeOperationThatJustEndedCountsAsItIs();
    void aRecordInUseIsNeverPruned();
    void aCrashBeforeTheOldestGoesLosesNothing();
    void aCrashWhileTheGrantIsWrittenLosesNothing();
    void aFolderThatCannotBeListedStillCounts();
    void refusedWithoutAJournal();
};

void OperationJournalTests::recordsRoundTrip() {
    Rig rig;
    const auto journal = rig.open();
    OperationHeader header;
    header.kind = Kind::LosslessTransform; header.origin = "command"; header.scope = "asset"; header.destination = rig.media(); header.itemCount = 3;
    header.permanentReplaceConsented = true; header.totalPathBytes = 12345; header.undoOf = OperationId{0xfedcba9876543210ull};
    auto operation = journal->begin(header, nullptr);
    QVERIFY(operation);
    ItemIntent full;
    full.index = 2; full.kind = Kind::Copy;
    full.source = {rig.file("quote\" back\\slash \u00e9\u4e2d\n.jpg") + QChar(0xD800), TargetKind::File, true, {0xffffffffffffffffull, 0x8000000000000001ull}, (1ll << 60) + 1, (1ll << 61) + 3};
    full.target = rig.file("t.jpg"); full.partialPath = rig.file(".~gl12345678.tmp"); full.requestedBy = rig.file("a.jpg");
    full.overwritten = TargetSnapshot{full.target, TargetKind::File, false, {1, 2}, 3, 4};
    full.backupPath = rig.file(".~gb12345678.tmp"); full.replacedPath = rig.file("t (replaced).jpg");
    ItemIntent sidecar = plan("sidecar", rig.media(), *operation, 1);
    QVERIFY(writeBytes(sidecar.partialPath, kNew));
    QCOMPARE(operation->recordIntents({full, sidecar}).code, Code::Ok);
    QCOMPARE(operation->sealPreimage(1).code, Code::Ok);
    QCOMPARE(bytesOf(sidecar.preimagePath), kOld);
    ItemOutcome outcome{2, Outcome::Done, {0xffffffffffffffffull, 7}, "token", "other token", 5, "message"};
    QCOMPARE(operation->recordOutcomes({outcome}).code, Code::Ok);
    QCOMPARE(operation->recordOutcomes({outcome}).code, Code::Conflict);          // decided once
    QCOMPARE(operation->setState(State::Paused).code, Code::Ok);
    QCOMPARE(journal->list().at(0).state, State::Paused);
    QCOMPARE(operation->setState(State::Failed).code, Code::Ok);
    QCOMPARE(operation->setState(State::Running).code, Code::Conflict);           // terminal states are final
    ItemOutcome late{1, Outcome::Denied, {}, {}, {}, 4, {}};
    QCOMPARE(operation->recordOutcomes({late}).code, Code::Ok);                   // a late outcome is still recorded

    const auto fresh = rig.open();
    const auto all = fresh->list();
    QCOMPARE(all.size(), 1u);
    const OperationSummary& s = all[0];
    QVERIFY(s.id == operation->id());
    QCOMPARE(s.state, State::Failed);
    QCOMPARE(s.header.kind, header.kind); QCOMPARE(s.header.origin, header.origin); QCOMPARE(s.header.scope, header.scope);
    QCOMPARE(s.header.destination, header.destination); QVERIFY(s.header.permanentReplaceConsented); QVERIFY(s.header.undoOf == header.undoOf);
    QCOMPARE(s.header.totalPathBytes, header.totalPathBytes); QCOMPARE(s.header.itemCount, 3u);
    QCOMPARE(s.done, 1u); QCOMPARE(s.failed, 1u); QCOMPARE(s.notStarted, 1u); QCOMPARE(s.undoAvailable, 5u);
    QCOMPARE(s.revision, 9u);                                                     // header, 2 intents, reserve, preimage, 2 outcomes, 2 states
    const auto items = fresh->items(s.id, 0, 10, nullptr);
    QCOMPARE(items.size(), 2u);
    QCOMPARE(items[0].intent.preimagePath, sidecar.preimagePath);
    QCOMPARE(items[0].outcome->undo, 0u);                                         // only a Done item can be undone
    const ItemIntent& read = items[1].intent;
    QCOMPARE(read.source.path, full.source.path); QVERIFY(read.source.link); QVERIFY(read.source.identity == full.source.identity);
    QCOMPARE(read.source.bytes, full.source.bytes); QCOMPARE(read.source.modified, full.source.modified);
    QCOMPARE(read.target, full.target); QCOMPARE(read.partialPath, full.partialPath); QCOMPARE(read.backupPath, full.backupPath);
    QCOMPARE(read.replacedPath, full.replacedPath); QCOMPARE(read.requestedBy, full.requestedBy);
    QVERIFY(read.overwritten && read.overwritten->identity == full.overwritten->identity && read.overwritten->modified == 4);
    QVERIFY(items[1].outcome->resultIdentity == outcome.resultIdentity);
    QCOMPARE(items[1].outcome->trashToken, outcome.trashToken); QCOMPARE(items[1].outcome->overwrittenTrashToken, outcome.overwrittenTrashToken);
    QCOMPARE(items[1].outcome->message, outcome.message);
}

void OperationJournalTests::tornLastLineIsCutOffByReconcileOnly() {
    Rig rig;
    QVERIFY(rig.crash("trash", "intent"));
    const QByteArray good = bytesOf(rig.onlyRecord());
    for (const QByteArray& torn : {QByteArray("{\"type\":\"outco"), QByteArray("{\"type\":\"state\",\"crc\":\"0000000000000000\"}"),
                                    // After a power cut the file often has its new length, with zeros where the last write should be.
                                    QByteArray(4096, '\0'), "{\"type\":\"outcome\"" + QByteArray(4096, '\0'), good.sliced(good.indexOf('\n') + 1).first(40) + QByteArray(100000, '\0')}) {
        QVERIFY(writeBytes(rig.onlyRecord(), good + torn));
        const auto journal = rig.open();
        Status status;
        const auto all = journal->list();
        QCOMPARE(all.size(), 1u);
        QCOMPARE(all[0].unknown, 1u);
        QCOMPARE(journal->items(all[0].id, 0, 5, &status).size(), 1u);
        QCOMPARE(status.code, Code::Ok);
        QCOMPARE(bytesOf(rig.onlyRecord()), good + torn);     // reading changes nothing: a live process may be writing that line
        QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 1, 0, 0, 0}));
        const QByteArray after = bytesOf(rig.onlyRecord());
        QVERIFY(after.startsWith(good) && !after.startsWith(good + torn) && after.size() > good.size());
        QCOMPARE(journal->items(all[0].id, 0, 5, &status).size(), 1u);
        QCOMPARE(status.code, Code::Ok);
    }
}

void OperationJournalTests::damageInTheMiddleIsNeverActedOn() {
    Rig rig;
    QVERIFY(rig.crash("copy", "copying"));
    QByteArray bytes = bytesOf(rig.onlyRecord());
    bytes += detail::outcomeLine({0, Outcome::Skipped, {}, {}, {}, 0, {}}, {}, 1);
    const qsizetype second = bytes.indexOf('\n') + 1;
    bytes[bytes.indexOf("copy.jpg", second)] = 'X';
    QVERIFY(writeBytes(rig.onlyRecord(), bytes));
    detail::limits().retained = 0;
    const auto journal = rig.open();
    const auto report = journal->reconcile();
    QVERIFY(report.operations.empty());
    QCOMPARE(report.backups.size(), 2u);                                          // the unfinished copy, and that there may be more
    const auto all = journal->list();
    QCOMPARE(all.size(), 1u);
    QVERIFY(report.damaged == std::vector{all[0].id});
    QVERIFY(all[0].damaged && all[0].needsAttention);
    QCOMPARE(all[0].unknown, 1u);                                                 // the lost part may have started it
    QCOMPARE(all[0].notStarted, 0u);
    QCOMPARE(all[0].state, State::Interrupted);
    QVERIFY(!all[0].reconciled);
    Status status;
    QCOMPARE(journal->items(all[0].id, 0, 5, &status).size(), 0u);                // the good prefix is the header
    QCOMPARE(status.code, Code::Corrupt);
    QCOMPARE(journal->dismiss(all[0].id).code, Code::Corrupt);
    QVERIFY(prunedPast(*journal, all[0].id.value));
    QCOMPARE(bytesOf(QDir(rig.journalDir()).filePath("op-" + detail::hex(all[0].id.value) + ".gjl")), bytes);
    QVERIFY(QFile::exists(rig.file(".~gl0000000a.tmp")));
}

void OperationJournalTests::futureVersionIsReadOnly() {
    Rig rig;
    QVERIFY(rig.crash("copy", "copying"));
    QByteArray bytes = bytesOf(rig.onlyRecord());
    const qsizetype end = bytes.indexOf('\n');
    QJsonObject header;
    QVERIFY(detail::openLine(QByteArrayView(bytes).first(end), &header));
    header.remove("crc");
    header["v"] = kSchemaVersion + 1;
    bytes = detail::sealLine(header) + bytes.mid(end + 1) + "{\"type\":\"something new\"}\n";
    QVERIFY(writeBytes(rig.onlyRecord(), bytes));
    const auto journal = rig.open();
    QVERIFY(journal->reconcile().operations.empty());
    const auto all = journal->list();
    QCOMPARE(all.size(), 1u);
    Status status;
    QCOMPARE(journal->items(all[0].id, 0, 5, &status).size(), 1u);
    QCOMPARE(status.code, Code::Ok);
    QCOMPARE(journal->dismiss(all[0].id).code, Code::Conflict);
    QCOMPARE(journal->restoreBackup(all[0].id, 0).code, Code::Conflict);
    QCOMPARE(bytesOf(rig.onlyRecord()), bytes);
    QVERIFY(QFile::exists(rig.file(".~gl0000000a.tmp")));
}

void OperationJournalTests::tooLargeIsRefusedBeforeAnything() {
    Rig rig;
    const auto journal = rig.open();
    Status status;
    OperationHeader header;
    header.itemCount = quint32(kMaxItemsPerOperation) + 1;
    QVERIFY(!journal->begin(header, &status));
    QCOMPARE(status.code, Code::LimitExceeded);
    header.itemCount = 10;
    header.totalPathBytes = quint64(kMaxOperationFileBytes);
    QVERIFY(!journal->begin(header, &status));
    QCOMPARE(status.code, Code::LimitExceeded);
    header.totalPathBytes = ~0ull;
    QVERIFY(!journal->begin(header, &status));
    QCOMPARE(status.code, Code::LimitExceeded);
    QCOMPARE(entriesIn(rig.journalDir()), QStringList{});
    header.totalPathBytes = 0;
    header.itemCount = quint32(kMaxItemsPerOperation);                            // the limit itself fits
    auto operation = journal->begin(header, &status);
    QVERIFY(operation);
    std::vector<ItemIntent> many(kMaxIntentBatch + 1, plan("trash", rig.media(), *operation));
    for (quint32 i = 0; i < many.size(); ++i) many[i].index = i;
    QCOMPARE(operation->recordIntents(many).code, Code::LimitExceeded);
    // A plan whose paths were longer than the header said stops before the batch, not after it.
    detail::limits().operationBytes = 2000;
    many.pop_back();
    QCOMPARE(operation->recordIntents(many).code, Code::LimitExceeded);
    QCOMPARE(journal->items(operation->id(), 0, 5, nullptr).size(), 0u);
}

void OperationJournalTests::failedWriteNeverDamagesTheRecord() {
    Rig rig;
    const auto journal = rig.open();
    OperationHeader header;
    header.itemCount = 2;
    auto operation = journal->begin(header, nullptr);
    const ItemIntent first = plan("trash", rig.media(), *operation, 0), second = plan("trash", rig.media(), *operation, 1);
    // A full disk: half of the batch reaches the file. The next append must not follow a torn line.
    detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
    QCOMPARE(operation->recordIntents({first}).code, Code::Unwritable);
    QCOMPARE(journal->probe().code, Code::Unwritable);
    detail::setHookForTesting({});
    QCOMPARE(journal->probe().code, Code::Ok);
    QCOMPARE(operation->recordIntents({first}).code, Code::Ok);
    // A failed sync says nothing about what is on the disk, so nothing more is accepted.
    detail::setHookForTesting([](Point p, const QString&) { return p == Point::Sync; });
    QCOMPARE(operation->recordIntents({second}).code, Code::Unwritable);
    QCOMPARE(journal->probe().code, Code::Unwritable);
    QVERIFY(!journal->begin(header, nullptr));
    detail::setHookForTesting({});
    QCOMPARE(operation->recordIntents({second}).code, Code::Unwritable);
    QCOMPARE(operation->setState(State::Completed).code, Code::Unwritable);
    const auto id = operation->id();
    operation.reset();
    QCOMPARE(tally(journal->reconcile())[2], 0);
    Status status;
    journal->items(id, 0, 5, &status);
    QCOMPARE(status.code, Code::Ok);
    QCOMPARE(QDir(rig.journalDir()).entryList({"op-*.gjl"}).size(), 1);           // the refused begin left nothing
}

void OperationJournalTests::indexIsOnlyACache() {
    Rig rig;
    { const auto journal = rig.open(); QVERIFY(serve(*journal, "rename", rig.media(), {})); QCOMPARE(journal->list().size(), 1u); }
    const QString index = rig.journalDir() + "/index.json";
    const QByteArray saved = bytesOf(index);
    QVERIFY(saved.contains("operations"));
    const QByteArray expected = counts(rig.open()->list().at(0));
    QVERIFY(expected.endsWith(" 1/0/0/0/0"));
    for (const QByteArray& bad : {QByteArray(), QByteArray("{}"), saved.first(saved.size() / 2)}) {
        QVERIFY(writeBytes(index, bad));
        QCOMPARE(counts(rig.open()->list().at(0)), expected);
        QCOMPARE(bytesOf(index), saved);                                          // rebuilt from the operation files
    }
}

void OperationJournalTests::itemsArePaged() {
    Rig rig;
    const auto journal = rig.open();
    OperationHeader header;
    header.itemCount = 100;
    auto operation = journal->begin(header, nullptr);
    std::vector<ItemIntent> all;
    for (quint32 i = 0; i < 70; ++i) { all.push_back(plan("trash", rig.media(), *operation, i)); all.back().requestedBy = QString::number(i); }
    QCOMPARE(operation->recordIntents({all.begin(), all.begin() + 64}).code, Code::Ok);
    QCOMPARE(operation->recordIntents({all.begin() + 64, all.end()}).code, Code::Ok);
    QCOMPARE(operation->recordOutcomes({{65, Outcome::InUse, {}, {}, {}, 0, "in use"}}).code, Code::Ok);
    Status status;
    auto page = journal->items(operation->id(), 60, 10, &status);                 // across the batch boundary
    QCOMPARE(page.size(), 10u);
    for (quint32 i = 0; i < 10; ++i) { QCOMPARE(page[i].intent.index, 60 + i); QCOMPARE(page[i].intent.requestedBy, QString::number(60 + i)); QCOMPARE(page[i].outcome.has_value(), i == 5); }
    QCOMPARE(journal->items(operation->id(), 0, 1000, &status).size(), kMaxIntentBatch);
    QCOMPARE(journal->items(operation->id(), 64, 1000, &status).size(), 6u);
    QCOMPARE(journal->items(operation->id(), 70, 10, &status).size(), 0u);
    QCOMPARE(status.code, Code::Ok);
    journal->items(OperationId{42}, 0, 10, &status);
    QCOMPARE(status.code, Code::Conflict);
    const auto live = journal->list().at(0);
    QCOMPARE(live.state, State::Open);
    QCOMPARE(live.unknown, 0u);                                                   // still running, so nothing is unknown yet
    QCOMPARE(live.notStarted, 99u);
}

void OperationJournalTests::freshProcessListsInterruptedOperations() {
    Rig rig;
    QVERIFY(rig.crash("copy", "copying"));
    QVERIFY(rig.crash("copy", "mutated"));
    QVERIFY(rig.crash("folder", "outcome"));
    const auto journal = rig.open();
    QByteArrayList expected;
    for (const auto& s : journal->list()) expected << counts(s) + " " + QByteArray::number(int(State::Interrupted)) + " 1";
    QCOMPARE(expected.size(), 3);
    QProcess p;
    rig.start(p, {"--list"});
    QVERIFY(p.waitForFinished(30000));
    QCOMPARE(p.readAllStandardOutput().replace('\r', "").trimmed().split('\n'), expected);
}

void OperationJournalTests::killPoints_data() {
    QTest::addColumn<QString>("what"); QTest::addColumn<QString>("step"); QTest::addColumn<QList<int>>("expected");  // done, not started, unknown, partials, restored
    QTest::addColumn<Outcome>("outcome"); QTest::addColumn<UndoCapability>("undo"); QTest::addColumn<QStringList>("left"); QTest::addColumn<int>("preimages");
    const auto row = [](const char* what, const char* step, QList<int> expected, Outcome outcome, UndoCapability undo, QStringList left, int preimages = 0) {
        QTest::addRow("%s killed at %s", what, step) << QString(what) << QString(step) << expected << outcome << undo << left << preimages;
    };
    const QList<int> done{1, 0, 0, 0, 0}, not_{0, 1, 0, 0, 0}, partial{0, 1, 0, 1, 0}, restored{0, 1, 0, 1, 1};
    const auto none = UndoCapability::None;
    row("trash", "intent", not_, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("trash", "mutated", done, Outcome::Done, none, {"a.xmp", "bin"});
    row("copy", "intent", not_, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("copy", "copying", partial, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("copy", "mutated", done, Outcome::Done, UndoCapability::TrashCopy, {"a.jpg", "a.xmp", "copy.jpg"});
    row("move", "intent", not_, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("move", "mutated", done, Outcome::Done, UndoCapability::ReverseMove, {"a.xmp", "moved.jpg"});
    row("rename", "intent", not_, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("rename", "mutated", done, Outcome::Done, UndoCapability::ReverseRename, {"a.xmp", "renamed.jpg"});
    // A volume that ignores case finds the file under both spellings, before and after.
    row("case", "intent", not_, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("case", "away", {0, 1, 0, 0, 1}, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("case", "mutated", done, Outcome::Done, UndoCapability::ReverseRename, {"A.jpg", "a.xmp"});
    row("folder", "intent", not_, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("folder", "mutated", done, Outcome::Done, none, {"New Folder", "a.jpg", "a.xmp"});
    row("sidecar", "intent", not_, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("sidecar", "copied", partial, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("sidecar", "sealed", partial, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("sidecar", "copying", partial, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("sidecar", "away", restored, Outcome::Pending, none, {"a.jpg", "a.xmp"});            // R3-N6: put back first, then compared
    row("sidecar", "replaced", done, Outcome::Done, UndoCapability::RestorePreimage, {".~gb0000000b.tmp", "a.jpg", "a.xmp"}, 1);
    row("sidecar", "mutated", done, Outcome::Done, UndoCapability::RestorePreimage, {"a.jpg", "a.xmp"}, 1);
    row("new-sidecar", "intent", not_, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("new-sidecar", "copying", partial, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("new-sidecar", "sealed", partial, Outcome::Pending, none, {"a.jpg", "a.xmp"});
    row("new-sidecar", "mutated", done, Outcome::Done, UndoCapability::TrashCopy, {"a.jpg", "a.xmp", "new.xmp"});
}
void OperationJournalTests::killPoints() {
    QFETCH(QString, what); QFETCH(QString, step); QFETCH(QList<int>, expected); QFETCH(Outcome, outcome); QFETCH(UndoCapability, undo);
    QFETCH(QStringList, left); QFETCH(int, preimages);
    Rig rig;
    const QByteArray photo = bytesOf(rig.file("a.jpg"));
    const TargetSnapshot before = snapshot(rig.file("a.jpg")), sidecar = snapshot(rig.file("a.xmp"));
    QVERIFY(rig.crash(qPrintable(what), qPrintable(step)));
    const auto journal = rig.open();
    const auto report = journal->reconcile();
    QCOMPARE(tally(report), expected);
    QStringList found = entriesIn(rig.media());
    found.sort();
    QCOMPARE(found, left);
    const ItemOutcome result = resultOf(*journal);
    QCOMPARE(result.outcome, outcome);
    QCOMPARE(result.undo, std::uint32_t(undo));
    QCOMPARE(QDir(rig.journalDir()).entryList({"pre-*"}).size(), preimages);
    // The photo's bytes survive under whichever name the item ended with, and the sidecar is whole: old or new.
    const QStringList photos = left.filter(".jpg");
    for (const QString& name : photos) QCOMPARE(bytesOf(rig.media() + "/" + name), photo);
    QCOMPARE(bytesOf(rig.file("a.xmp")), what == "sidecar" && outcome == Outcome::Done ? kNew : kOld);
    if (expected[4]) {
        QCOMPARE(report.backups.size(), 1u);
        QCOMPARE(report.backups[0].state, BackupState::Restored);
        const TargetSnapshot& original = what == "case" ? before : sidecar;
        QVERIFY(snapshot(original.path).identity == original.identity);           // the same file, not a copy
    }
    if (outcome == Outcome::Done && what != "trash") QVERIFY(result.resultIdentity.file != 0);
    // A second start repeats nothing and changes nothing, except that a held file is reported again.
    const QByteArray record = bytesOf(rig.onlyRecord());
    const auto again = rig.open()->reconcile();
    QVERIFY(again.operations.empty());
    QCOMPARE(again.backups.size(), step == "replaced" ? 1u : 0u);
    QCOMPARE(bytesOf(rig.onlyRecord()), record);
    const auto summary = journal->list().at(0);
    QVERIFY(summary.reconciled);
    QCOMPARE(summary.state, State::Interrupted);
    QCOMPARE(journal->dismiss(summary.id).code, step == "replaced" ? Code::Conflict : Code::Ok);
}

// A killed process doesn't lose what it handed to the system, so the kill tests can't show a missing sync. This one watches the
// writes and syncs: when a call returns, everything it wrote was synced after the last write.
void OperationJournalTests::everythingIsSyncedBeforeTheCallerGoesOn() {
    Rig rig;
    const auto journal = rig.open();
    QStringList events;
    detail::setHookForTesting([&](Point p, const QString& path) {
        const QString file = path.endsWith(".bin") ? "preimage" : "record";
        if (p == Point::Append) events << "write " + file;
        if (p == Point::Sync) events << "sync " + file;
        if (p == Point::PreimageCopied) events << "copied";
        if (p == Point::IntentsDurable || p == Point::PreimageDurable) events << "go";
        return false;
    });
    auto operation = beginOne(*journal, Kind::SidecarWrite);
    QCOMPARE(events, (QStringList{"write record", "sync record"}));
    QVERIFY(bytesOf(rig.onlyRecord()).contains("\"reserve\":"));                  // with the grant, so sealPreimage has none to write
    events.clear();
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    QCOMPARE(events, (QStringList{"write record", "sync record", "go"}));
    QVERIFY(bytesOf(rig.onlyRecord()).contains("a.xmp"));
    events.clear();
    QVERIFY(writeBytes(intent.partialPath, kNew));
    QCOMPARE(operation->sealPreimage(0).code, Code::Ok);
    QCOMPARE(events, (QStringList{"sync preimage", "copied", "write record", "sync record", "go"}));     // R3-N7
    QVERIFY(bytesOf(rig.onlyRecord()).contains(QCryptographicHash::hash(kOld, QCryptographicHash::Sha256).toHex()));
    events.clear();
    QCOMPARE(operation->recordOutcomes({{0, Outcome::Done, {}, {}, {}, 16, {}}}).code, Code::Ok);
    QCOMPARE(events, (QStringList{"write record", "sync record"}));
}

void OperationJournalTests::unsafeIntentsAreRefused() {
    Rig rig;
    const auto journal = rig.open();
    auto operation = beginOne(*journal);
    const auto refused = [&](const char* what, const std::function<void(ItemIntent&)>& change) {
        ItemIntent intent = plan(what, rig.media(), *operation);
        change(intent);
        return operation->recordIntents({intent}).code == Code::Conflict;
    };
    QVERIFY(refused("copy", [&](ItemIntent& i) { i.partialPath = rig.file("a.jpg"); }));              // would be deleted as a partial
    QVERIFY(refused("copy", [&](ItemIntent& i) { i.partialPath = rig.temp.filePath(".~gl0000000a.tmp"); }));
    QVERIFY(refused("case", [&](ItemIntent& i) { i.backupPath = rig.file(".~gl0000000a.tmp"); }));    // would be swept as a leftover
    QVERIFY(refused("case", [&](ItemIntent& i) { i.backupPath = rig.temp.filePath("elsewhere"); }));
    QVERIFY(refused("sidecar", [&](ItemIntent& i) { i.partialPath.clear(); }));                        // its result could not be recognised
    QVERIFY(refused("sidecar", [&](ItemIntent& i) { i.backupPath.clear(); }));                         // the replace would destroy what is there
    QVERIFY(refused("sidecar", [&](ItemIntent& i) { i.preimagePath.clear(); }));
    QVERIFY(refused("sidecar", [&](ItemIntent& i) { i.preimagePath = rig.file("a.jpg"); }));
    QVERIFY(refused("trash", [&](ItemIntent& i) { i.source.path = "a.jpg"; }));
    QVERIFY(refused("trash", [&](ItemIntent& i) { i.index = 1; }));
    QCOMPARE(operation->recordOutcomes({{0, Outcome::Done, {}, {}, {}, 0, {}}}).code, Code::Conflict);   // no intent
    QCOMPARE(operation->recordIntents({plan("trash", rig.media(), *operation)}).code, Code::Ok);
    QCOMPARE(operation->recordOutcomes({{0, Outcome::Pending, {}, {}, {}, 0, {}}}).code, Code::Conflict);
}

void OperationJournalTests::runningOperationIsLeftAlone() {
    Rig rig;
    QProcess p;
    rig.start(p, {"--hold"});
    QTRY_VERIFY_WITH_TIMEOUT(p.canReadLine(), 30000);
    const auto journal = rig.open();
    const QByteArray record = bytesOf(rig.onlyRecord());
    QVERIFY(journal->reconcile().operations.empty());
    QCOMPARE(journal->list().at(0).state, State::Open);
    QCOMPARE(journal->dismiss(journal->list().at(0).id).code, Code::Conflict);
    QCOMPARE(bytesOf(rig.onlyRecord()), record);
    p.closeWriteChannel();
    QVERIFY(p.waitForFinished(30000));
    QCOMPARE(journal->list().at(0).state, State::Interrupted);
    QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 1, 0, 0, 0}));
}

void OperationJournalTests::twoProcessesResolveOnce() {
    Rig rig;
    QVERIFY(rig.crash("sidecar", "away"));
    QProcess a, b;
    for (QProcess* p : {&a, &b}) { rig.start(*p, {"--reconcile"}); QTRY_VERIFY_WITH_TIMEOUT(p->canReadLine(), 30000); p->readLine(); }
    for (QProcess* p : {&a, &b}) p->write("\n");
    for (QProcess* p : {&a, &b}) if (p->state() != QProcess::NotRunning) QVERIFY(p->waitForFinished(30000));
    QCOMPARE(a.readAll().trimmed().toInt() + b.readAll().trimmed().toInt(), 1);
    QCOMPARE(bytesOf(rig.onlyRecord()).count("\"reconciled\""), 1);
    QCOMPARE(bytesOf(rig.onlyRecord()).count("\"outcome\":"), 1);
    QCOMPARE(bytesOf(rig.file("a.xmp")), kOld);
}

void OperationJournalTests::replacedSourceStaysUnknown() {
    Rig rig;
    QVERIFY(rig.crash("trash", "mutated"));
    QVERIFY(writeBytes(rig.file("a.jpg"), "someone else's file"));
    const auto journal = rig.open();
    QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 0, 1, 0, 0}));
    const ItemOutcome result = resultOf(*journal);
    QCOMPARE(result.outcome, Outcome::Unknown);
    QVERIFY(result.message.contains("a.jpg"));
    QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray("someone else's file"));
    QVERIFY(rig.open()->reconcile().operations.empty());
}

void OperationJournalTests::finishedWithoutAnOutcomeIsResolved() {
    Rig rig;
    const auto journal = rig.open();
    auto operation = beginOne(*journal);
    QCOMPARE(operation->recordIntents({plan("trash", rig.media(), *operation)}).code, Code::Ok);
    QCOMPARE(operation->setState(State::Cancelled).code, Code::Ok);               // the worker never answered
    const auto id = operation->id();
    operation.reset();
    QCOMPARE(journal->dismiss(id).code, Code::Conflict);
    QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 1, 0, 0, 0}));
    QCOMPARE(journal->list().at(0).state, State::Cancelled);                      // a terminal state is never reopened
    QCOMPARE(journal->dismiss(id).code, Code::Ok);
    QCOMPARE(QDir(rig.journalDir()).entryList({"op-*"}).size(), 0);
}

void OperationJournalTests::cancelledReconcileContinuesNextStart() {
    Rig rig;
    QVERIFY(rig.crash("trash", "mutated"));
    const auto journal = rig.open();
    QVERIFY(rig.crash("folder", "mutated"));
    std::stop_source stop;
    detail::setHookForTesting([&](Point p, const QString&) { if (p == Point::Append) stop.request_stop(); return false; });
    QCOMPARE(tally(journal->reconcile(stop.get_token())), (QList<int>{1, 0, 0, 0, 0}));       // the one it was at
    QVERIFY(journal->reconcile(stop.get_token()).operations.empty());
    detail::setHookForTesting({});
    QCOMPARE(tally(journal->reconcile()), (QList<int>{1, 0, 0, 0, 0}));                       // the other one
    QVERIFY(journal->reconcile().operations.empty());
}

void OperationJournalTests::volumeWithoutFileIndex_data() {
    QTest::addColumn<QString>("what"); QTest::addColumn<QString>("step"); QTest::addColumn<QList<int>>("expected"); QTest::addColumn<int>("preimages");
    QTest::newRow("trash before") << "trash" << "intent" << QList<int>{0, 1, 0, 0, 0} << 0;
    QTest::newRow("trash after") << "trash" << "mutated" << QList<int>{1, 0, 0, 0, 0} << 0;
    QTest::newRow("move before") << "move" << "intent" << QList<int>{0, 1, 0, 0, 0} << 0;
    QTest::newRow("move after") << "move" << "mutated" << QList<int>{1, 0, 0, 0, 0} << 0;
    QTest::newRow("held original") << "case" << "away" << QList<int>{0, 1, 0, 0, 1} << 0;
    // A same-size write is told apart by its content: the preimage survives a write that happened.
    QTest::newRow("sidecar before") << "sidecar" << "sealed" << QList<int>{0, 1, 0, 1, 0} << 0;
    QTest::newRow("sidecar after") << "sidecar" << "mutated" << QList<int>{1, 0, 0, 0, 0} << 1;
}
void OperationJournalTests::volumeWithoutFileIndex() {
    QFETCH(QString, what); QFETCH(QString, step); QFETCH(QList<int>, expected); QFETCH(int, preimages);
    Rig rig;
    QVERIFY(rig.crash(qPrintable(what), qPrintable(step), false));
    glancelot::copy_safety::noFileIndexHookForTesting = noIndex;
    const auto journal = rig.open();
    QCOMPARE(tally(journal->reconcile()), expected);
    QCOMPARE(QDir(rig.journalDir()).entryList({"pre-*"}).size(), preimages);
    // The recorded identity really had no index, so size and modified decided.
    QCOMPARE(journal->items(journal->list().at(0).id, 0, 1, nullptr).at(0).intent.source.identity.file, 0u);
}
void OperationJournalTests::heldFileWithoutFileIndexIsKept() {
    Rig rig;
    QVERIFY(rig.crash("case", "away", false));
    glancelot::copy_safety::noFileIndexHookForTesting = noIndex;
    QVERIFY(writeBytes(rig.file("a.jpg"), cstest::makeData(5000, 1)));            // the same size and bytes prove nothing
    const auto journal = rig.open();
    const auto report = journal->reconcile();
    QCOMPARE(report.backups.size(), 1u);
    QCOMPARE(report.backups[0].state, BackupState::TargetOccupied);
    QVERIFY(QFile::exists(rig.file(".tmp_rename_0a")));
}

void OperationJournalTests::offlineFolderIsLookedAtAgain_data() {
    QTest::addColumn<QString>("what"); QTest::addColumn<QString>("step"); QTest::addColumn<bool>("restored");
    QTest::newRow("held original") << "case" << "away" << true;
    QTest::newRow("in-place write") << "sidecar" << "away" << true;
    QTest::newRow("trash") << "trash" << "intent" << false;
}
void OperationJournalTests::offlineFolderIsLookedAtAgain() {
    QFETCH(QString, what); QFETCH(QString, step); QFETCH(bool, restored);
    Rig rig;
    QVERIFY(rig.crash(qPrintable(what), qPrintable(step)));
    const auto journal = rig.open();
    const QString media = rig.media();
    detail::setHookForTesting([media](Point p, const QString& path) { return p == Point::Look && path.startsWith(media); });
    detail::limits().retained = 0;
    for (int start = 0; start < 2; ++start) {
        const auto report = rig.open()->reconcile();
        // Reported once, and looked at again at every start.
        QCOMPARE(tally(report), start ? (QList<int>{0, 0, 0, 0, 0}) : (QList<int>{0, 0, 1, 0, 0}));
        if (!start) QCOMPARE(report.operations.at(0).unreachable, 1u);
        QVERIFY(report.backups.empty());
        QVERIFY(!journal->list().at(0).reconciled);
        QCOMPARE(journal->dismiss(journal->list().at(0).id).code, Code::Conflict);
    }
    detail::setHookForTesting({});
    const auto id = journal->list().at(0).id;
    QVERIFY(prunedPast(*journal, id.value));
    const auto report = rig.open()->reconcile();
    QCOMPARE(tally(report)[1], 1);
    QCOMPARE(report.backups.size(), restored ? 1u : 0u);
    for (const auto& s : journal->list()) QVERIFY(s.reconciled == (s.id == id));
}
// A file that is still held is reported at every start, but not while its drive is away: then only when the drive goes.
void OperationJournalTests::heldFileOnAnAbsentDriveIsReportedOnce() {
    Rig rig;
    QVERIFY(rig.crash("sidecar", "replaced"));
    const auto journal = rig.open();
    const QString media = rig.media();
    const auto away = [media](Point p, const QString& path) { return p == Point::Look && path.startsWith(media); };
    for (int round = 0; round < 2; ++round) {
        detail::setHookForTesting({});
        for (int start = 0; start < 2; ++start) QCOMPARE(rig.open()->reconcile().backups.size(), 1u);
        const QByteArray before = bytesOf(rig.onlyRecord());
        std::stop_source stop;
        detail::setHookForTesting([&](Point p, const QString& path) { if (!away(p, path)) return false; stop.request_stop(); return true; });
        rig.open()->reconcile(stop.get_token());                                  // cut short, so it can't say it was reported
        QCOMPARE(bytesOf(rig.onlyRecord()), before);
        detail::setHookForTesting(away);
        const auto gone = rig.open()->reconcile();
        QCOMPARE(gone.backups.size(), 1u);
        QVERIFY(gone.backups[0].message.contains("can't be read"));
        QVERIFY(gone.operations.empty());                                         // its result is known; only the file is away
        const QByteArray record = bytesOf(rig.onlyRecord());
        const auto still = rig.open()->reconcile();
        QVERIFY(still.backups.empty() && still.operations.empty());
        QCOMPARE(bytesOf(rig.onlyRecord()), record);                              // a drive that never returns doesn't grow the record
        QCOMPARE(journal->list().at(0).heldBackups, 1u);
    }
}

void OperationJournalTests::missingNeedsProof() {
    Rig rig;
    using detail::Seen;
    const quint64 volume = snapshot(rig.file("a.jpg")).identity.volume;
    QCOMPARE(detail::look(rig.file("none.jpg"), volume).seen, Seen::Absent);
    QCOMPARE(detail::look(rig.file("none.jpg"), 0).seen, Seen::Absent);
    QCOMPARE(detail::look(rig.file("none.jpg"), volume + 1).seen, Seen::Unreachable);         // another volume is mounted there now
    QCOMPARE(detail::look(rig.file("deleted/folder/a.jpg"), volume).seen, Seen::Absent);      // the volume is there, the folder isn't
    QCOMPARE(detail::look(rig.file("deleted/folder/a.jpg"), 0).seen, Seen::Unreachable);
#ifdef Q_OS_WIN
    const DWORD used = GetLogicalDrives();
    for (char letter = 'Z'; letter >= 'D'; --letter) {
        if (used & (1u << (letter - 'A'))) continue;
        QCOMPARE(detail::look(QString(QLatin1Char(letter)) + ":/photos/a.jpg", volume).seen, Seen::Unreachable);
        QCOMPARE(detail::look(QString(QLatin1Char(letter)) + ":/a.jpg", 0).seen, Seen::Unreachable);
        break;
    }
#endif
    // A path over MAX_PATH is found, not taken for missing.
    QString deep = rig.media();
    while (deep.size() < 300) deep += "/" + QString(60, 'd');
    QVERIFY(QDir().mkpath(deep));
    QVERIFY(writeBytes(deep + "/a.jpg", "x"));
    QCOMPARE(detail::look(deep + "/a.jpg", volume).seen, Seen::Present);
}

void OperationJournalTests::partialIsKeptWhenItsSourceIsGone() {
    Rig rig;
    QVERIFY(rig.crash("copy", "copying"));
    QVERIFY(QFile::remove(rig.file("a.jpg")));                                    // for example a card that was formatted since
    const auto journal = rig.open();
    QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 0, 1, 0, 0}));
    QVERIFY(QFile::exists(rig.file(".~gl0000000a.tmp")));
    QVERIFY(resultOf(*journal).message.contains(".~gl0000000a.tmp"));
    // Nor does a sweep take it that asks no journal, or another one.
    glancelot::copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
    const auto back = qScopeGuard([] { glancelot::copy_safety::sweepClockAheadForTesting = 0; });
    QCOMPARE(glancelot::copy_safety::removeStaleTemporaries(rig.media()), 0);
    QVERIFY(QFile::exists(rig.file(".~gl0000000a.tmp")));
}
namespace {
enum class Original { DriveMissing, AnotherDrive, Damaged, DamagedLater, Here, HereAndDamagedLater, SecondName };
// An interrupted copy: complete, and still under its temporary name. Returns that name.
QString interruptedCopy(Rig& rig, Original original) {
    const QString partial = rig.file(".~gl0000000a.tmp");
    {
        const auto journal = rig.open();
        auto operation = beginOne(*journal);
        ItemIntent intent = plan("copy", rig.media(), *operation);
        if (original == Original::AnotherDrive) ++intent.source.identity.volume;
        if (original == Original::DriveMissing) {
            intent.source.path = rig.file("no/such/a.jpg");
            intent.source.identity = {};
#ifdef Q_OS_WIN
            const DWORD used = GetLogicalDrives();
            for (char letter = 'Z'; letter >= 'D'; --letter)
                if (!(used & (1u << (letter - 'A')))) { intent.source.path = QString(QLatin1Char(letter)) + ":/DCIM/a.jpg"; break; }
#endif
        }
        if (operation->recordIntents({intent}).code != Code::Ok || !writeBytes(partial, bytesOf(rig.file("a.jpg")))) return {};
    }
    const bool here = original == Original::Here || original == Original::HereAndDamagedLater;
    if (!here && !QFile::remove(rig.file("a.jpg"))) return {};
    QByteArray record = bytesOf(rig.onlyRecord());
    if (original == Original::Damaged) record.replace("/a.jpg", "/b.jpg");
    if (original == Original::DamagedLater || original == Original::HereAndDamagedLater) record += "{\"type\":\"outc\n" + record.first(record.indexOf('\n') + 1);
    return writeBytes(rig.onlyRecord(), record) ? partial : QString();
}
bool marked(const QString& path) { return !QFileInfo(path).permission(QFile::WriteOwner); }
}
// Recovery can't tell whether the original is still there. Its copy then has to survive the clean-up of a journal that knows nothing of it.
void OperationJournalTests::aPartialThatMayBeTheLastCopyIsMarked_data() {
    QTest::addColumn<Original>("original");
    QTest::newRow("its drive is missing") << Original::DriveMissing;
    QTest::newRow("another drive is in its place") << Original::AnotherDrive;
    QTest::newRow("the record of it is damaged") << Original::Damaged;
    QTest::newRow("a later line is damaged") << Original::DamagedLater;
}
void OperationJournalTests::aPartialThatMayBeTheLastCopyIsMarked() {
    QFETCH(Original, original);
    Rig rig;
    const QByteArray photo = bytesOf(rig.file("a.jpg"));
    const QString partial = interruptedCopy(rig, original), other = rig.temp.filePath("other/journal");
    QVERIFY(!partial.isEmpty());
    const auto journal = rig.open();
    for (int start = 0; start < 2; ++start) journal->reconcile();
    QVERIFY(OperationJournal::open(other, nullptr) != nullptr);
    const QString leftover = rig.file(".~gl0000000c.tmp");
    QVERIFY(writeBytes(leftover, "nobody's"));
    glancelot::copy_safety::sweepClockAheadForTesting = 25LL * 60 * 60 * 1000;
    const auto back = qScopeGuard([] { glancelot::copy_safety::sweepClockAheadForTesting = 0; });
    glancelot::copy_safety::removeStaleTemporaries(rig.media(), [&](const QStringList& files, const std::stop_token& stop) { return detail::unnamedFiles(other, files, stop); });
    QVERIFY(!QFile::exists(leftover));
    QCOMPARE(bytesOf(partial), photo);
    QVERIFY(marked(partial));
}
void OperationJournalTests::aPartialIsMarkedWhateverElseCannotBeRead_data() {
    QTest::addColumn<bool>("target");
    QTest::newRow("the target's name") << true;
    QTest::newRow("the record, for writing") << false;
}
void OperationJournalTests::aPartialIsMarkedWhateverElseCannotBeRead() {
    QFETCH(bool, target);
#ifndef Q_OS_WIN
    if (!target && ::geteuid() == 0) QSKIP("root writes every file.");
#endif
    Rig rig;
    const QString partial = interruptedCopy(rig, Original::SecondName), name = rig.file("copy.jpg");
    QVERIFY(!partial.isEmpty());
    const QString record = rig.onlyRecord();
    if (target) detail::setHookForTesting([name](Point p, const QString& path) { return p == Point::Look && path == name; });
    else QVERIFY(QFile::setPermissions(record, QFile::ReadOwner | QFile::ReadUser));
    const auto report = rig.open()->reconcile();
    detail::setHookForTesting({});
    QVERIFY(QFile::setPermissions(record, QFile::ReadOwner | QFile::WriteOwner));
    QVERIFY(marked(partial));
    QVERIFY(!rig.open()->list().at(0).reconciled);
    QCOMPARE(tally(rig.open()->reconcile()), (QList<int>{0, 0, 1, 0, 0}));       // the next start can, and settles it
    QVERIFY(rig.open()->list().at(0).reconciled);
    QVERIFY(QFile::exists(partial));
}
// The checksum of the line is right, but such paths are never recorded. The record is treated like any other damaged one.
void OperationJournalTests::aRecordThatBreaksTheRulesIsDamaged_data() {
    QTest::addColumn<QString>("what"); QTest::addColumn<QString>("step"); QTest::addColumn<QString>("key"); QTest::addColumn<QString>("value");
    QTest::newRow("nothing changed") << "copy" << "copying" << "" << "";
    QTest::newRow("nothing changed, sidecar") << "sidecar" << "sealed" << "" << "";
    QTest::newRow("the partial in another folder") << "copy" << "copying" << "partial" << "%1/sub/.~gl0000000d.tmp";
    QTest::newRow("the partial without a temporary name") << "copy" << "copying" << "partial" << "%1/other.jpg";
    QTest::newRow("a relative target") << "copy" << "copying" << "target" << "copy.jpg";
    QTest::newRow("no target") << "copy" << "copying" << "target" << "";
    QTest::newRow("held in another folder") << "case" << "away" << "backup" << "%1/sub/.tmp_rename_0d";
    QTest::newRow("held under a temporary name") << "case" << "away" << "backup" << "%1/.~gl0000000e.tmp";
    QTest::newRow("two paths for one file") << "sidecar" << "sealed" << "target" << "%1/other.xmp";
    QTest::newRow("held under any other name") << "case" << "away" << "backup" << "%1/other.jpg";
    QTest::newRow("held behind a detour") << "case" << "away" << "backup" << "%1/sub/../.tmp_rename_0a";
    QTest::newRow("a target behind a detour") << "copy" << "copying" << "target" << "%1/sub/../copy.jpg";
    QTest::newRow("a target outside of the destination") << "copy" << "copying" << "destination" << "%1/sub";
    QTest::newRow("a destination that isn't a folder's path") << "copy" << "copying" << "destination" << "photos";
    QTest::newRow("replaces something that isn't at the target") << "copy" << "copying" << "overwritten" << "%1/other.jpg";
    QTest::newRow("another item's copy") << "sidecar" << "sealed" << "preimage" << "%1/pre-0000000000000001-0.bin";
#ifdef Q_OS_WIN
    QTest::newRow("a name that Windows mixes up") << "copy" << "copying" << "target" << "%1/sub./copy.jpg";
    QTest::newRow("a held name that is the target's in capitals") << "case" << "away" << "target" << "%1/.TMP_RENAME_0A";
#endif
}
void OperationJournalTests::aRecordThatBreaksTheRulesIsDamaged() {
    QFETCH(QString, what); QFETCH(QString, step); QFETCH(QString, key); QFETCH(QString, value);
    Rig rig;
    QVERIFY(rig.crash(qPrintable(what), qPrintable(step)));
    QVERIFY(QDir().mkpath(rig.file("sub")));
    for (const char* name : {"sub/.~gl0000000d.tmp", "sub/.tmp_rename_0d", ".~gl0000000e.tmp", "other.jpg", "other.xmp"}) QVERIFY(writeBytes(rig.file(name), "somebody's"));
    if (what == "copy") QVERIFY(QFile::remove(rig.file("a.jpg")));                // so a partial would be marked
    QByteArrayList lines = bytesOf(rig.onlyRecord()).split('\n');
    const qsizetype at = intentLineOf(lines);
    QJsonObject intent;
    QVERIFY(detail::openLine(lines[at], &intent));
    intent.remove("crc");
    const QString changed = value.contains("%1") ? value.arg(rig.media()) : value;
    if (key == "destination") {
        QJsonObject header;
        QVERIFY(detail::openLine(lines[0], &header));
        header.remove("crc");
        header[key] = changed;
        lines[0] = detail::sealLine(header).chopped(1);
    } else if (key == "overwritten") {
        QJsonObject other = intent["source"].toObject();
        other["path"] = changed;
        intent[key] = other;
    } else if (!key.isEmpty()) intent[key] = changed;
    lines[at] = detail::sealLine(intent).chopped(1);
    QVERIFY(writeBytes(rig.onlyRecord(), lines.join('\n')));
    const auto everything = [&rig] {
        QStringList all;
        for (QDirIterator it(rig.media(), QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories); it.hasNext();) {
            const QString path = it.next();
            all << QStringLiteral("%1 %2 %3").arg(path).arg(int(it.fileInfo().permissions())).arg(QString::fromLatin1(bytesOf(path).toHex().first(16)));
        }
        all.sort();
        return all;
    };
    const QStringList before = everything(), journalBefore = entriesIn(rig.journalDir()).filter(QRegularExpression("^(op-.*gjl|pre-)"));
    const auto journal = rig.open();
    const OperationId id = journal->list().at(0).id;
    QCOMPARE(journal->list().at(0).damaged, !key.isEmpty());
    const auto report = journal->reconcile();
    if (key.isEmpty()) { QVERIFY(report.damaged.empty()); return; }
    QVERIFY(report.damaged == std::vector{id});
    QCOMPARE(everything(), before);                                               // not even marked
    QCOMPARE(entriesIn(rig.journalDir()).filter(QRegularExpression("^(op-.*gjl|pre-)")), journalBefore);
    QCOMPARE(journal->restoreBackup(id, 0).code, Code::Corrupt);
    QVERIFY(journal->discard(id).code != Code::Ok);
}
// One such line, and the files of the others aren't touched either.
void OperationJournalTests::oneLineThatBreaksTheRulesIsEnough() {
    Rig rig;
    const QString partial = interruptedCopy(rig, Original::SecondName);
    QVERIFY(!partial.isEmpty());
    const QByteArrayList lines = bytesOf(rig.onlyRecord()).split('\n');
    QJsonObject header, intent;
    QVERIFY(detail::openLine(lines.at(0), &header) && detail::openLine(lines.at(1), &intent));
    header.remove("crc"); intent.remove("crc");
    header["items"] = 2;
    intent["i"] = 1;                                                              // a second item, so that only its path is wrong
    const auto with = [&](const QString& target) {
        intent["target"] = target;
        return writeBytes(rig.onlyRecord(), detail::sealLine(header) + lines.at(1) + '\n' + detail::sealLine(intent));
    };
    QVERIFY(with(rig.file("copy.jpg")));
    QVERIFY(!rig.open()->list().at(0).damaged);
    QVERIFY(with("copy.jpg"));
    const auto journal = rig.open();
    const auto report = journal->reconcile();
    QCOMPARE(report.damaged.size(), 1u);
    QVERIFY(std::any_of(report.backups.begin(), report.backups.end(), [&](const auto& f) { return f.backupPath == partial; }));   // still reported
    QVERIFY(!marked(partial));
}
// Nothing is settled while the original can't be read: once it can, the copy turns out to be an ordinary leftover.
void OperationJournalTests::anOriginalThatWasAwayIsLookedAtAgain() {
    Rig rig;
    const QString partial = interruptedCopy(rig, Original::Here), original = rig.file("a.jpg");
    QVERIFY(!partial.isEmpty());
    detail::setHookForTesting([original](Point p, const QString& path) { return p == Point::Look && path == original; });
    for (int start = 0; start < 2; ++start) {
        rig.open()->reconcile();
        QVERIFY(!rig.open()->list().at(0).reconciled);
        QVERIFY(marked(partial));
    }
    detail::setHookForTesting({});
    QCOMPARE(tally(rig.open()->reconcile()), (QList<int>{0, 1, 0, 1, 0}));
    QVERIFY(!QFile::exists(partial));
    QVERIFY(QFile::exists(original));
}
void OperationJournalTests::aPartialThatIsNotTheLastCopyIsNotMarked_data() {
    QTest::addColumn<Original>("original");
    QTest::newRow("the original is there") << Original::Here;
    QTest::newRow("the same, and a later line is damaged") << Original::HereAndDamagedLater;
    QTest::newRow("the copy has a second name") << Original::SecondName;
}
void OperationJournalTests::aPartialThatIsNotTheLastCopyIsNotMarked() {
    QFETCH(Original, original);
    Rig rig;
    const QByteArray photo = bytesOf(rig.file("a.jpg"));
    const QString partial = interruptedCopy(rig, original), found = rig.file("found.jpg");
    QVERIFY(!partial.isEmpty());
    // As on a filesystem without a rename that never replaces: a crash there leaves both names, and the person has renamed the finished one.
    if (original == Original::SecondName) {
        std::error_code error;
        std::filesystem::create_hard_link(QFileInfo(partial).filesystemFilePath(), QFileInfo(found).filesystemFilePath(), error);
        QVERIFY(!error);
    }
    rig.open()->reconcile();
    if (original == Original::Here) QVERIFY(!QFile::exists(partial));   // an ordinary leftover
    else QVERIFY(!marked(partial));
    if (original == Original::SecondName) QCOMPARE(bytesOf(found), photo);
}
#ifdef Q_OS_WIN
// "trip." and "trip" are two folders, though most programs reach the second one by both names. A copy may read from the first. What
// happens to the second then says nothing about the original.
void OperationJournalTests::aCopyMayReadFromAFolderThatEndsInADot() {
    Rig rig;
    const QString media = rig.media();
    const auto verbatim = [&](const QString& name) { return (QLatin1String("\\\\?\\") + QDir::toNativeSeparators(media + "/" + name)).toStdWString(); };
    QVERIFY(CreateDirectoryW(verbatim("trip.").c_str(), nullptr));
    const auto tidy = qScopeGuard([&] { DeleteFileW(verbatim("trip./a.jpg").c_str()); RemoveDirectoryW(verbatim("trip.").c_str()); });
    QVERIFY(CopyFileW(verbatim("a.jpg").c_str(), verbatim("trip./a.jpg").c_str(), TRUE));
    QVERIFY(QDir().mkpath(rig.file("trip")));
    QVERIFY(QFile::copy(rig.file("a.jpg"), rig.file("trip/a.jpg")));
    QVERIFY(snapshot(rig.file("trip./a.jpg")).identity != snapshot(rig.file("trip/a.jpg")).identity);
    const QString partial = rig.file(".~gl0000000a.tmp");
    {
        const auto journal = rig.open();
        auto operation = beginOne(*journal);
        const auto record = [&](const char* what, const std::function<void(ItemIntent&)>& change) {
            ItemIntent intent = plan(what, media, *operation);
            change(intent);
            return operation->recordIntents({intent}).code;
        };
        QCOMPARE(record("trash", [&](ItemIntent& i) { i.source.path = rig.file("trip./a.jpg"); }), Code::Conflict);
        QCOMPARE(record("copy", [&](ItemIntent& i) { i.kind = Kind::Move; i.source.path = rig.file("trip./a.jpg"); }), Code::Conflict);
        QCOMPARE(record("copy", [&](ItemIntent& i) { i.target = rig.file("trip./b.jpg"); i.partialPath = rig.file("trip./.~gl0000000a.tmp"); }), Code::Conflict);
        QCOMPARE(record("copy", [&](ItemIntent& i) {
            i.source = snapshot(rig.file("trip./a.jpg"));
            i.partialPath = partial;
        }), Code::Ok);
        writeBytes(partial, "half of it");
    }
    // The original goes, and its neighbour is still there: the partial may be all that is left.
    QVERIFY(DeleteFileW(verbatim("trip./a.jpg").c_str()));
    const auto journal = rig.open();
    QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 0, 1, 0, 0}));
    QVERIFY(QFile::exists(partial));
    QVERIFY(QFile::exists(rig.file("trip/a.jpg")));
}
#endif

// No crash: the replace failed after it moved the original away, and moving it back failed too (error 1177).
void OperationJournalTests::displacedOriginalIsPutBackNextStart() {
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, true)};
    QVERIFY(id.value);
    auto summary = journal->list().at(0);
    QCOMPARE(summary.displaced, 1u);
    QCOMPARE(summary.heldBackups, 1u);
    detail::limits().retained = 0;                                                // finished, but its record is the only pointer to the original
    const quint64 finished = complete(*journal), last = complete(*journal);
    QVERIFY(last && !lists(*journal, finished) && lists(*journal, id.value));
    QCOMPARE(journal->dismiss({last}).code, Code::Ok);
    QCOMPARE(journal->dismiss(id).code, Code::Conflict);
    const auto report = rig.open()->reconcile();
    QCOMPARE(report.backups.size(), 1u);
    QCOMPARE(report.backups[0].state, BackupState::Restored);
    QCOMPARE(bytesOf(rig.file("a.xmp")), kOld);
    summary = journal->list().at(0);
    QCOMPARE(summary.displaced + summary.heldBackups, 0u);
    QCOMPARE(summary.state, State::Failed);
    QVERIFY(rig.open()->reconcile().backups.empty());
    QCOMPARE(journal->dismiss(id).code, Code::Ok);
}

void OperationJournalTests::occupiedNameIsReported() {
    Rig rig;
    QVERIFY(rig.crash("sidecar", "replaced"));
    const auto journal = rig.open();
    const auto report = journal->reconcile();
    QCOMPARE(report.backups.size(), 1u);
    QCOMPARE(report.backups[0].state, BackupState::TargetOccupied);
    QCOMPARE(report.backups[0].backupPath, rig.file(".~gb0000000b.tmp"));
    QCOMPARE(report.backups[0].targetPath, rig.file("a.xmp"));
    QCOMPARE(bytesOf(rig.file("a.xmp")), kNew);
    const auto id = report.backups[0].operation;
    QCOMPARE(journal->restoreBackup(id, 0).code, Code::Conflict);                 // the name is taken
    QCOMPARE(bytesOf(rig.file("a.xmp")), kNew);
    QCOMPARE(bytesOf(rig.file(".~gb0000000b.tmp")), kOld);
    QCOMPARE(journal->trashBackup(id, 0).code, Code::Ok);
    QCOMPARE(rig.trash.moved, QStringList{rig.file(".~gb0000000b.tmp")});
    QCOMPARE(bytesOf(rig.trash.bin + "/.~gb0000000b.tmp"), kOld);
    QCOMPARE(resultOf(*journal).outcome, Outcome::Done);
    QVERIFY(rig.open()->reconcile().backups.empty());
    QCOMPARE(journal->trashBackup(id, 0).code, Code::Conflict);
    QCOMPARE(journal->dismiss(id).code, Code::Ok);
}

void OperationJournalTests::otherFileAtTheHeldNameStays() {
    Rig rig;
    QVERIFY(rig.crash("case", "away"));
    const QString held = rig.file(".tmp_rename_0a");
    QVERIFY(QFile::rename(held, rig.file("moved by the user.jpg")));
    QVERIFY(writeBytes(held, cstest::makeData(5000, 9)));
    const auto journal = rig.open();
    for (int start = 0; start < 2; ++start) {
        const auto report = rig.open()->reconcile();
        QCOMPARE(report.backups.size(), 1u);
        QCOMPARE(report.backups[0].state, BackupState::IdentityMismatch);
        QVERIFY(!QFile::exists(rig.file("a.jpg")));
        QCOMPARE(bytesOf(held), cstest::makeData(5000, 9));
    }
    QCOMPARE(resultOf(*journal).outcome, Outcome::Unknown);
}

void OperationJournalTests::vanishedHeldFileIsNoFinding() {
    Rig rig;
    QVERIFY(rig.crash("sidecar", "away"));
    QVERIFY(QFile::rename(rig.file(".~gb0000000b.tmp"), rig.file("a.xmp")));      // the user put it back by hand
    const auto report = rig.open()->reconcile();
    QVERIFY(report.backups.empty());
    QCOMPARE(tally(report), (QList<int>{0, 1, 0, 1, 0}));

    Rig later;                                                                     // or between two starts
    QVERIFY(later.crash("sidecar", "replaced"));
    const auto journal = later.open();
    QCOMPARE(journal->reconcile().backups.size(), 1u);
    QVERIFY(QFile::remove(later.file(".~gb0000000b.tmp")));
    QCOMPARE(journal->list().at(0).heldBackups, 1u);
    QVERIFY(later.open()->reconcile().backups.empty());
    QCOMPARE(journal->list().at(0).heldBackups, 0u);
}

void OperationJournalTests::failedMoveBackIsReportedNotRetried() {
    Rig rig;
    QVERIFY(rig.crash("case", "away"));
    const QString held = rig.file(".tmp_rename_0a");
    const QByteArray photo = bytesOf(held);
    detail::setHookForTesting([](Point p, const QString&) { return p == Point::MoveBack; });
    const auto journal = rig.open();
    const auto first = journal->reconcile();
    QCOMPARE(first.backups.size(), 1u);
    QCOMPARE(first.backups[0].state, BackupState::RestoreFailed);
    QCOMPARE(first.backups[0].backupPath, held);
    QVERIFY(first.backups[0].message.contains("access denied"));
    detail::setHookForTesting({});                                                // the cause is gone
    QVERIFY(prunedPast(*journal, first.backups[0].operation.value));
    const auto second = rig.open()->reconcile();
    QCOMPARE(second.backups.size(), 1u);
    QCOMPARE(second.backups[0].state, BackupState::RestoreFailed);
    QVERIFY(second.backups[0].message.contains("access denied"));
    QVERIFY(second.operations.empty());
    QCOMPARE(bytesOf(held), photo);
    QVERIFY(!QFile::exists(rig.file("a.jpg")));
    const auto id = first.backups[0].operation;
    QCOMPARE(journal->dismiss(id).code, Code::Conflict);
    QVERIFY(lists(*journal, id.value));
    QCOMPARE(journal->restoreBackup(id, 0).code, Code::Ok);
    QCOMPARE(bytesOf(rig.file("a.jpg")), photo);
    QVERIFY(!QFile::exists(held));
    QCOMPARE(journal->items(id, 0, 1, nullptr).at(0).outcome->outcome, Outcome::Pending);
    QCOMPARE(journal->restoreBackup(id, 0).code, Code::Conflict);
    QVERIFY(rig.open()->reconcile().backups.empty());
    detail::limits().retained = 0;                                                // resolved: nothing in it is needed any more
    QVERIFY(complete(*journal) && complete(*journal) && !lists(*journal, id.value));
}

void OperationJournalTests::heldFileGoesToTheGivenTrash() {
    Rig rig;
    QVERIFY(rig.crash("case", "away"));
    detail::setHookForTesting([](Point p, const QString&) { return p == Point::MoveBack; });
    const auto journal = rig.open();
    const auto id = journal->reconcile().backups.at(0).operation;
    rig.trash.fails = true;
    const Status refused = journal->trashBackup(id, 0);
    QCOMPARE(refused.code, Code::Unwritable);
    QCOMPARE(refused.detail, QString("no trash here"));
    QVERIFY(QFile::exists(rig.file(".tmp_rename_0a")));                           // never deleted instead
    QCOMPARE(journal->list().at(0).heldBackups, 1u);
    rig.trash.fails = false;
    // Nobody can say whether the file has its own name too, so it isn't thrown away.
    detail::setHookForTesting([own = rig.file("a.jpg")](Point p, const QString& path) { return p == Point::Look && path == own; });
    QCOMPARE(journal->trashBackup(id, 0).code, Code::Unwritable);
    QVERIFY(QFile::exists(rig.file(".tmp_rename_0a")));
    detail::setHookForTesting({});
    QCOMPARE(journal->trashBackup(id, 0).code, Code::Ok);
    QVERIFY(QFile::exists(rig.trash.bin + "/.tmp_rename_0a"));
    QCOMPARE(resultOf(*journal).outcome, Outcome::Failed);
    QCOMPARE(journal->list().at(0).heldBackups, 0u);
}

void OperationJournalTests::unrecordedHeldFileIsNeverTouched() {
    Rig rig;
    const QStringList strangers{".tmp_rename_ff", ".~gb000000ff.tmp", ".~gl000000ff.tmp"};
    for (const QString& name : strangers) QVERIFY(writeBytes(rig.media() + "/" + name, name.toUtf8()));
    QVERIFY(rig.crash("copy", "copying"));
    const auto report = rig.open()->reconcile();
    QVERIFY(report.backups.empty());
    QCOMPARE(tally(report)[3], 1);
    for (const QString& name : strangers) QCOMPARE(bytesOf(rig.media() + "/" + name), name.toUtf8());
}

// The child processes rename by hand. This checks the fact they stand for: after a real ReplaceFileW the backup is the recorded
// original, by identity, size and modified time, so the backup table recognises it.
void OperationJournalTests::windowsReplaceKeepsTheRecordedFileAsBackup() {
#ifndef Q_OS_WIN
    QSKIP("ReplaceFileW exists only on Windows.");
#else
    Rig rig;
    const TargetSnapshot before = snapshot(rig.file("a.xmp"));
    const QString partial = rig.file(".~gl0000000b.tmp"), backup = rig.file(".~gb0000000b.tmp");
    QVERIFY(writeBytes(partial, kNew));
    QVERIFY(ReplaceFileW(cstest::nativeW(before.path).c_str(), cstest::nativeW(partial).c_str(), cstest::nativeW(backup).c_str(), 0, nullptr, nullptr));
    const auto held = detail::look(backup, before.identity.volume), current = detail::look(before.path, before.identity.volume);
    QVERIFY(detail::matches(before, held.now));
    QCOMPARE(held.now.modified, before.modified);
    QCOMPARE(bytesOf(backup), kOld);
    QVERIFY(!detail::matches(before, current.now));
    QCOMPARE(bytesOf(before.path), kNew);
#endif
}

void OperationJournalTests::damagedPreimageStaysUnknown() {
    Rig rig;
    QVERIFY(rig.crash("sidecar", "mutated"));
    const QString preimage = QDir(rig.journalDir()).filePath(QDir(rig.journalDir()).entryList({"pre-*"}).value(0));
    QVERIFY(writeBytes(preimage, kNew));
    const auto journal = rig.open();
    QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 0, 1, 0, 0}));
    QCOMPARE(resultOf(*journal).outcome, Outcome::Unknown);
    QCOMPARE(resultOf(*journal).undo, 0u);
    QVERIFY(QFile::exists(preimage));
    QCOMPARE(bytesOf(rig.file("a.xmp")), kNew);
}

void OperationJournalTests::changedFileIsNotSealed() {
    Rig rig;
    const auto journal = rig.open();
    auto operation = beginOne(*journal, Kind::SidecarWrite);
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    QCOMPARE(operation->sealPreimage(0).code, Code::Conflict);                    // no intent yet
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    QCOMPARE(operation->sealPreimage(0).code, Code::Conflict);                    // no new content yet
    QVERIFY(writeBytes(intent.partialPath, kNew) && writeBytes(intent.target, kOld + "edited meanwhile"));
    QCOMPARE(operation->sealPreimage(0).code, Code::Conflict);
    QVERIFY(!QFile::exists(intent.preimagePath));
    // Changed while it is copied: the second look at the file, after the copy, is the one that sees it.
    QVERIFY(writeBytes(intent.target, kOld));
    operation = beginOne(*journal, Kind::SidecarWrite);
    const ItemIntent second = plan("sidecar", rig.media(), *operation);
    QCOMPARE(operation->recordIntents({second}).code, Code::Ok);
    int looks = 0;
    QVERIFY(writeBytes(second.partialPath, kNew));
    detail::setHookForTesting([&](Point p, const QString& path) {
        if (p == Point::Look && path == second.target && ++looks == 2) writeBytes(second.target, kOld + "edited meanwhile");
        return false;
    });
    QCOMPARE(operation->sealPreimage(0).code, Code::Conflict);
    QCOMPARE(looks, 2);
    QVERIFY(!QFile::exists(second.preimagePath));
}

void OperationJournalTests::preimageOutlivesACrashInReconcile() {
    Rig rig;
    QVERIFY(rig.crash("sidecar", "sealed"));
    QVERIFY(rig.killed({"--reconcile-kill"}));
    const auto journal = rig.open();
    QCOMPARE(resultOf(*journal).outcome, Outcome::Pending);                       // recorded before the preimage was removed
    journal->reconcile();
    QCOMPARE(resultOf(*journal).outcome, Outcome::Pending);
    QCOMPARE(bytesOf(rig.file("a.xmp")), kOld);
}

void OperationJournalTests::crashBetweenLinkAndUnlink() {
#ifdef Q_OS_WIN
    QSKIP("Windows moves the file back in one step (MoveFileExW); the link and unlink pair exists only on POSIX.");
#else
    for (const char* what : {"case", "sidecar"}) {
        Rig rig;
        const QString name = rig.file(QByteArray(what) == "case" ? "a.jpg" : "a.xmp");
        const QString held = rig.file(QByteArray(what) == "case" ? ".tmp_rename_0a" : ".~gb0000000b.tmp");
        const TargetSnapshot before = snapshot(name);
        const QByteArray bytes = bytesOf(name);
        QVERIFY(rig.crash(what, "away"));
        QVERIFY(rig.killed({"--restore-kill"}));
        QVERIFY(QFile::exists(name) && QFile::exists(held));                      // two names of one file
        QVERIFY(snapshot(name).identity == snapshot(held).identity);
        const auto journal = rig.open();
        const auto report = journal->reconcile();
        QVERIFY(report.backups.empty());                                          // nothing to report
        QCOMPARE(tally(report)[1], 1);
        QVERIFY(!QFile::exists(held));
        QVERIFY(snapshot(name).identity == before.identity);
        QCOMPARE(bytesOf(name), bytes);
        QCOMPARE(journal->list().at(0).heldBackups, 0u);
    }
#endif
}

// The process died before the replace, and something else wrote the file since.
void OperationJournalTests::foreignEditIsNotOurResult_data() {
    QTest::addColumn<QString>("what"); QTest::addColumn<QString>("step"); QTest::addColumn<QString>("name"); QTest::addColumn<QString>("message");
    QTest::newRow("partial still there") << "sidecar" << "sealed" << "a.xmp" << ".~gl0000000b.tmp";
    QTest::newRow("new sidecar, partial still there") << "new-sidecar" << "copying" << "new.xmp" << ".~gl0000000b.tmp";
    QTest::newRow("before the seal") << "sidecar" << "intent" << "a.xmp" << "there is no copy";
}
void OperationJournalTests::foreignEditIsNotOurResult() {
    QFETCH(QString, what); QFETCH(QString, step); QFETCH(QString, name); QFETCH(QString, message);
    Rig rig;
    QVERIFY(rig.crash(qPrintable(what), qPrintable(step)));
    const QByteArray other(kOld.size(), 'o');                                     // the same size on purpose
    QVERIFY(writeBytes(rig.media() + "/" + name, other));
    const QStringList kept = QDir(rig.journalDir()).entryList({"pre-*"});
    const bool partial = QFile::exists(rig.file(".~gl0000000b.tmp"));
    const auto journal = rig.open();
    for (int start = 0; start < 2; ++start) {
        QCOMPARE(tally(rig.open()->reconcile()), start ? (QList<int>{0, 0, 0, 0, 0}) : (QList<int>{0, 0, 1, 0, 0}));
        const ItemOutcome result = resultOf(*journal);
        QCOMPARE(result.outcome, Outcome::Unknown);
        QCOMPARE(result.undo, 0u);
        QVERIFY2(result.message.contains(message), qPrintable(result.message));
        QCOMPARE(bytesOf(rig.media() + "/" + name), other);
        QCOMPARE(QDir(rig.journalDir()).entryList({"pre-*"}), kept);
        QCOMPARE(QFile::exists(rig.file(".~gl0000000b.tmp")), partial);
    }
    Rig gone;                                                                     // no copy was made, so none is promised
    QVERIFY(gone.crash("sidecar", "intent") && QFile::remove(gone.file("a.xmp")));
    const auto fresh = gone.open();
    fresh->reconcile();
    QVERIFY(resultOf(*fresh).message.contains("there is no copy"));
}

void OperationJournalTests::otherVolumeAtTheSamePlaceIsNotJudged() {
    for (const char* what : {"new-sidecar", "folder", "copy"}) {
        Rig rig;
        QVERIFY(rig.crash(what, "mutated"));
        // The record of the same crash on another card: the folder's volume is a different one.
        QByteArrayList lines = bytesOf(rig.onlyRecord()).split('\n');
        QJsonObject intent;
        const qsizetype at = intentLineOf(lines);
        QVERIFY(detail::openLine(lines[at], &intent));
        QVERIFY(intent.value("folderVol").toString().toULongLong(nullptr, 16) != 0);
        intent.remove("crc");
        intent["folderVol"] = detail::hex(intent.value("folderVol").toString().toULongLong(nullptr, 16) + 1);
        lines[at] = detail::sealLine(intent).chopped(1);
        QVERIFY(writeBytes(rig.onlyRecord(), lines.join('\n')));
        const auto journal = rig.open();
        QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 0, 1, 0, 0}));
        QVERIFY(!journal->list().at(0).reconciled);                               // looked at again when the card is back
    }
}

void OperationJournalTests::changedCopyIsNotDone() {
    Rig rig;
    QVERIFY(rig.crash("copy", "mutated"));
    QVERIFY(writeBytes(rig.file("copy.jpg"), bytesOf(rig.file("a.jpg")).first(4000)));
    const auto journal = rig.open();
    QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 0, 1, 0, 0}));
    QCOMPARE(resultOf(*journal).undo, 0u);
    // A source edited since the crash: the partial may hold the only part of what it was.
    Rig edited;
    QVERIFY(edited.crash("copy", "copying"));
    QFile source(edited.file("a.jpg"));
    QVERIFY(source.open(QIODevice::ReadWrite) && source.write("edited") == 6);
    source.close();
    QCOMPARE(tally(edited.open()->reconcile()), (QList<int>{0, 0, 1, 0, 0}));
    QVERIFY(QFile::exists(edited.file(".~gl0000000a.tmp")));
}

void OperationJournalTests::nameTakenDuringTheMoveBackIsKept() {
    Rig rig;
    const QByteArray photo = bytesOf(rig.file("a.jpg"));
    QVERIFY(rig.crash("case", "away"));
    detail::setHookForTesting([&](Point p, const QString&) { if (p == Point::MoveBack) writeBytes(rig.file("a.jpg"), "just arrived"); return false; });
    const auto report = rig.open()->reconcile();
    QCOMPARE(report.backups.size(), 1u);
    QCOMPARE(report.backups[0].state, BackupState::TargetOccupied);
    QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray("just arrived"));
    QCOMPARE(bytesOf(rig.file(".tmp_rename_0a")), photo);
}

void OperationJournalTests::neededPreimageIsNeverDeleted_data() {
    QTest::addColumn<QString>("what");
    for (const char* what : {"file gone, outcome lost", "file gone, recorded as unknown", "held file gone", "held file gone, name taken", "stranger held, put back", "stranger held, trashed",
                             "held file edited", "held file edited, put back by the user"}) QTest::newRow(what) << QString(what);
}
void OperationJournalTests::neededPreimageIsNeverDeleted() {
    QFETCH(QString, what);
    Rig rig;
    const auto journal = rig.open();
    const QString name = rig.file("a.xmp"), held = rig.file(".~gb0000000b.tmp");
    const OperationId id{brokenWrite(*journal, rig, !what.startsWith("file gone"), what.endsWith("as unknown"))};
    QVERIFY(id.value);
    const QString preimage = rig.journalDir() + "/pre-" + detail::hex(id.value) + "-0.bin";
    const QByteArray other(kOld.size(), 'o');
    if (what.startsWith("file gone")) QVERIFY(QFile::remove(name));
    else if (what.startsWith("held file gone")) QVERIFY(QFile::remove(held));
    else if (what.startsWith("stranger")) QVERIFY(QFile::remove(held) && writeBytes(held, "a stranger's file"));
    else { QFile edited(held); QVERIFY(edited.open(QIODevice::ReadWrite) && edited.write(other) == other.size()); }
    if (what.endsWith("name taken")) QVERIFY(writeBytes(name, other));
    if (what.endsWith("trashed")) QCOMPARE(journal->trashBackup(id, 0).code, Code::Ok);       // before any reconcile, from the operation center
    if (what.endsWith("by the user")) detail::setHookForTesting([](Point p, const QString&) { return p == Point::MoveBack; });
    journal->reconcile();
    detail::setHookForTesting({});
    if (what.endsWith("put back")) {
        const QByteArray record = bytesOf(QDir(rig.journalDir()).filePath("op-" + detail::hex(id.value) + ".gjl"));
        QCOMPARE(journal->restoreBackup(id, 0).code, Code::Conflict);
        QVERIFY(!QFile::exists(name));                                            // nothing was changed
        QCOMPARE(bytesOf(held), QByteArray("a stranger's file"));
        QCOMPARE(bytesOf(QDir(rig.journalDir()).filePath("op-" + detail::hex(id.value) + ".gjl")), record);
    }
    if (what.startsWith("file gone")) QVERIFY(resultOf(*journal).message.contains("kept in the journal"));
    if (what.endsWith("by the user")) QCOMPARE(journal->restoreBackup(id, 0).code, Code::Ok);
    // Another program writes the name later. That must not turn into our result at a later start.
    if (!QFile::exists(name)) QVERIFY(writeBytes(name, other));
    for (int start = 0; start < 2; ++start) rig.open()->reconcile();
    const auto item = journal->items(id, 0, 1, nullptr).at(0);
    QVERIFY(item.outcome);
    QCOMPARE(item.outcome->outcome, Outcome::Unknown);
    QCOMPARE(item.outcome->undo, 0u);
    QVERIFY(prunedPast(*journal, id.value));
    QCOMPARE(journal->dismiss(id).code, Code::Conflict);
    QCOMPARE(bytesOf(preimage), kOld);
}

void OperationJournalTests::onlyPointerToAPartialIsNotPruned() {
    Rig rig;
    const auto journal = rig.open();
    auto operation = beginOne(*journal, Kind::Copy);
    const ItemIntent intent = plan("copy", rig.media(), *operation);
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    QVERIFY(writeBytes(intent.partialPath, "half") && QFile::remove(intent.source.path));
    QCOMPARE(operation->setState(State::Failed).code, Code::Ok);
    const quint64 id = operation->id().value;
    operation.reset();
    journal->reconcile();
    QVERIFY(journal->list().at(0).reconciled);
    QVERIFY(prunedPast(*journal, id));
}

// Such a record can't say whether the original is as it was, so the unfinished copy stays, whatever is under the original's name. A full
// record of the same empty file can, and there the copy goes.
void OperationJournalTests::aRecordWithOnlyAPathKeepsTheCopy_data() {
    QTest::addColumn<bool>("onlyPath");
    QTest::addColumn<bool>("empty");
    QTest::newRow("only a path, a photo") << true << false;
#ifndef Q_OS_WIN // where no file can have the time 0
    QTest::newRow("only a path, an empty file without a time") << true << true;
    QTest::newRow("a full record, an empty file without a time") << false << true;
#endif
}
void OperationJournalTests::aRecordWithOnlyAPathKeepsTheCopy() {
    QFETCH(bool, onlyPath);
    QFETCH(bool, empty);
    Rig rig;
    const QString source = rig.file("a.jpg");
    if (empty) {
        QVERIFY(writeBytes(source, {}));
        QFile file(source);
        QVERIFY(file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime::fromSecsSinceEpoch(0), QFileDevice::FileModificationTime));
        file.close();
        const TargetSnapshot now = snapshot(source);
        QVERIFY(now.bytes == 0 && now.modified == 0 && now.identity.file != 0);
    }
    const auto journal = rig.open();
    auto operation = beginOne(*journal, Kind::Copy);
    ItemIntent intent = plan("copy", rig.media(), *operation);
    if (onlyPath) { intent.source = {}; intent.source.path = source; }
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    QVERIFY(writeBytes(intent.partialPath, "half"));
    QCOMPARE(operation->setState(State::Failed).code, Code::Ok);
    operation.reset();
    journal->reconcile();
    QCOMPARE(QFile::exists(intent.partialPath), onlyPath);
    QVERIFY(QFile::exists(source));
}

namespace {
enum class Block { Cancel, OpenElsewhere };
// One start of the viewer that can't hash `path`: it is closing, or another program has the file open.
void startWithout(OperationJournal& journal, const QString& path, Block block) {
    std::stop_source stop;
    if (block == Block::Cancel) {
        // After the item was begun: the look at the file comes right before its hash.
        detail::setHookForTesting([&](Point p, const QString& at) { if (p == Point::Look && at == path) stop.request_stop(); return false; });
        journal.reconcile(stop.get_token());
        detail::setHookForTesting({});
        return;
    }
#ifdef Q_OS_WIN
    const HANDLE open = CreateFileW(cstest::nativeW(path).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    journal.reconcile();
    CloseHandle(open);
#else
    QFile::setPermissions(path, QFile::WriteOwner);
    journal.reconcile();
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
#endif
}
}
// Review round 2, R2-1: the record knows that the replace failed, and a start that can't read the file must not forget it.
void OperationJournalTests::unreadableFileLeavesTheRecordAsItIs_data() {
    QTest::addColumn<int>("block"); QTest::addColumn<bool>("preimage");
    QTest::newRow("closing during the hash") << int(Block::Cancel) << false;
    QTest::newRow("file open elsewhere") << int(Block::OpenElsewhere) << false;
    QTest::newRow("preimage open elsewhere") << int(Block::OpenElsewhere) << true;
}
void OperationJournalTests::unreadableFileLeavesTheRecordAsItIs() {
    QFETCH(int, block); QFETCH(bool, preimage);
#ifndef Q_OS_WIN
    if (Block(block) == Block::OpenElsewhere && ::geteuid() == 0) QSKIP("root reads every file.");
#endif
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, true)};
    const QString kept = rig.journalDir() + "/pre-" + detail::hex(id.value) + "-0.bin";
    detail::setHookForTesting([](Point p, const QString&) { return p == Point::MoveBack; });
    QCOMPARE(journal->reconcile().backups.at(0).state, BackupState::RestoreFailed);           // start 1
    detail::setHookForTesting({});
    QVERIFY(QFile::remove(rig.file(".~gb0000000b.tmp")) && writeBytes(rig.file("a.xmp"), kNew));
    for (int start = 0; start < 2; ++start) {
        startWithout(*journal, preimage ? kept : rig.file("a.xmp"), Block(block));       // start 2
        QCOMPARE(resultOf(*journal).outcome, Outcome::OriginalDisplaced);
        QCOMPARE(journal->dismiss(id).code, Code::Conflict);
    }
    rig.open()->reconcile();                                                                  // start 3
    QCOMPARE(resultOf(*journal).outcome, Outcome::Unknown);
    QVERIFY(prunedPast(*journal, id.value));
    QCOMPARE(bytesOf(kept), kOld);
}

// The pass moved the original back and then could not read it. Another program's edit after that is not our result.
void OperationJournalTests::restoredFileThatCannotBeReadIsNotDoneLater() {
    Rig rig;
    QVERIFY(rig.crash("sidecar", "away"));
    const auto journal = rig.open();
    std::stop_source stop;
    detail::setHookForTesting([&](Point p, const QString&) { if (p == Point::MoveBack) stop.request_stop(); return false; });
    journal->reconcile(stop.get_token());
    detail::setHookForTesting({});
    QCOMPARE(bytesOf(rig.file("a.xmp")), kOld);
    QVERIFY(QFile::remove(rig.file(".~gl0000000b.tmp")) && writeBytes(rig.file("a.xmp"), kNew));
    for (int start = 0; start < 2; ++start) rig.open()->reconcile();
    QCOMPARE(resultOf(*journal).outcome, Outcome::Unknown);
    QCOMPARE(resultOf(*journal).undo, 0u);
    // The same when the name is taken while the original is being moved back.
    Rig taken;
    QVERIFY(taken.crash("sidecar", "away"));
    detail::setHookForTesting([&](Point p, const QString&) { if (p == Point::MoveBack) writeBytes(taken.file("a.xmp"), kNew); return false; });
    const auto other = taken.open();
    QVERIFY(QFile::remove(taken.file(".~gl0000000b.tmp")));
    QCOMPARE(other->reconcile().backups.at(0).state, BackupState::TargetOccupied);
    QCOMPARE(resultOf(*other).outcome, Outcome::Unknown);
}

// Killed while the original was at its held name, and that file was edited there before the next start put it back. The preimage is
// the last copy of what it was (B2-SLIM-A-REVIEW-R3, M11).
void OperationJournalTests::originalEditedWhileHeldKeepsItsPreimage() {
    Rig rig;
    QVERIFY(rig.crash("sidecar", "away"));
    QVERIFY(QFile::remove(rig.file(".~gl0000000b.tmp")));
    QFile held(rig.file(".~gb0000000b.tmp"));
    QVERIFY(held.open(QIODevice::ReadWrite) && held.write(kNew) == kNew.size());         // even with the content we were going to write
    held.close();
    const auto journal = rig.open();
    QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 0, 1, 0, 1}));
    QCOMPARE(bytesOf(rig.file("a.xmp")), kNew);
    QCOMPARE(resultOf(*journal).outcome, Outcome::Unknown);
    QCOMPARE(resultOf(*journal).undo, 0u);
    const OperationId id = journal->list().at(0).id;
    QCOMPARE(journal->dismiss(id).code, Code::Conflict);
    QVERIFY(prunedPast(*journal, id.value));
    QCOMPARE(bytesOf(rig.journalDir() + "/pre-" + detail::hex(id.value) + "-0.bin"), kOld);
}

void OperationJournalTests::preimageGoesOnlyAfterTheOutcomeIsWritten() {
    Rig rig;
    QVERIFY(rig.crash("sidecar", "sealed"));
    const auto journal = rig.open();
    const auto kept = [&] { return QDir(rig.journalDir()).entryList({"pre-*"}).size(); };
    detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });      // a full disk
    journal->reconcile();
    detail::setHookForTesting({});
    QCOMPARE(kept(), 1);
    QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 1, 0, 0, 0}));
    QCOMPARE(kept(), 0);
}

void OperationJournalTests::preimageThatCannotGoKeepsItsRecord() {
#ifdef Q_OS_WIN
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{serve(*journal, "sidecar", rig.media(), {})};
    QVERIFY(id.value);
    QFile open(rig.journalDir() + "/pre-" + detail::hex(id.value) + "-0.bin");      // in another program, which doesn't share deletion
    QVERIFY(open.open(QIODevice::ReadOnly));
    QCOMPARE(journal->dismiss(id).code, Code::Busy);
    QVERIFY(prunedPast(*journal, id.value));
    open.close();
    QCOMPARE(journal->dismiss(id).code, Code::Ok);
    QVERIFY(!open.exists() && !lists(*journal, id.value));
#else
    QSKIP("On POSIX a file can be deleted while it is open.");
#endif
}

// Review round 2, R2-2: the end of a record is lost. What it kept is still on the disk and proves that something was started.
void OperationJournalTests::cutRecordKeepsItsPreimages_data() {
    QTest::addColumn<int>("lines"); QTest::addColumn<bool>("torn");
    for (const int lines : {1, 2, 3, 6}) for (const bool torn : {false, true}) QTest::addRow("%d lines%s", lines, torn ? " and a half" : "") << lines << torn;
}
void OperationJournalTests::cutRecordKeepsItsPreimages() {
    QFETCH(int, lines); QFETCH(bool, torn);
    Rig rig;
    const auto journal = rig.open();
    quint64 id{};
    {
        OperationHeader header;
        header.kind = Kind::SidecarWrite; header.itemCount = 2;
        const auto operation = journal->begin(header, nullptr);
        id = operation->id().value;
        QVERIFY(writeBytes(rig.file("b.xmp"), kOld));
        for (quint32 i = 0; i < 2; ++i) {                                         // header, grant; intent, seal, outcome; intent, seal
            const QString path = rig.file(i ? "b.xmp" : "a.xmp");
            QCOMPARE(operation->recordIntents({sidecarIntent(path, *operation, i)}).code, Code::Ok);
            QCOMPARE(operation->sealPreimage(i).code, Code::Ok);
            QVERIFY(writeBytes(path, kNew));
            if (i == 0) QCOMPARE(operation->recordOutcomes({{0, Outcome::Done, {}, {}, {}, 16, {}}}).code, Code::Ok);
        }
    }
    QVERIFY(QFile::remove(rig.file("a.xmp")) && QFile::remove(rig.file("b.xmp")));
    const QByteArrayList whole = bytesOf(rig.onlyRecord()).split('\n');
    QByteArray cut = whole.first(lines).join('\n') + '\n';
    if (torn) cut += whole[lines].first(whole[lines].size() / 2);
    QVERIFY(writeBytes(rig.onlyRecord(), cut));
    for (int start = 0; start < 2; ++start) rig.open()->reconcile();
    const auto summary = rig.open()->list().at(0);
    QVERIFY(summary.unknown > 0);
    QCOMPARE(summary.notStarted, 0u);
    QCOMPARE(journal->dismiss({id}).code, Code::Conflict);
    QVERIFY(prunedPast(*journal, id));
    QCOMPARE(QDir(rig.journalDir()).entryList({"pre-*"}).size(), 2);
}

void OperationJournalTests::fullJournalRefusesInsteadOfDeleting() {
    Rig rig;
    const auto journal = rig.open();
    const quint64 id = brokenWrite(*journal, rig, false);
    QVERIFY(id && QFile::remove(rig.file("a.xmp")));
    journal->reconcile();
    const QString preimage = rig.journalDir() + "/pre-" + detail::hex(id) + "-0.bin";
    detail::limits().journalBytes = 1000;
    Status status;
    QVERIFY(!journal->begin({}, &status));
    QCOMPARE(status.code, Code::LimitExceeded);
    QVERIFY(status.detail.contains("still needed"));
    QVERIFY(lists(*journal, id));
    QCOMPARE(bytesOf(preimage), kOld);
    // The same when the record itself is lost: a file system can leave it empty after a power cut.
    detail::limits() = {};
    QVERIFY(writeBytes(QDir(rig.journalDir()).filePath("op-" + detail::hex(id) + ".gjl"), {}));
    QVERIFY(prunedPast(*journal, id));                                            // shown as damaged
    QCOMPARE(bytesOf(preimage), kOld);
}

// The replace failed and its partial is gone, so another program's file at the name looks like our result. With the held file gone too,
// the preimage is the last copy, and nothing may delete it without being asked (B2-SLIM-A-REVIEW-R3, seed 7237).
void OperationJournalTests::foreignFileAfterAFailedReplaceIsNotOurs_data() {
    QTest::addColumn<int>("said"); QTest::addColumn<bool>("finished"); QTest::addColumn<bool>("sameSize");
    for (const bool same : {true, false}) {
        QTest::addRow("recorded as displaced, same size %d", same) << int(Outcome::OriginalDisplaced) << true << same;
        QTest::addRow("recorded as unknown, same size %d", same) << int(Outcome::Unknown) << true << same;
        QTest::addRow("nothing recorded, same size %d", same) << -1 << true << same;
        QTest::addRow("killed, same size %d", same) << -1 << false << same;
    }
}
void OperationJournalTests::foreignFileAfterAFailedReplaceIsNotOurs() {
    QFETCH(int, said); QFETCH(bool, finished); QFETCH(bool, sameSize);
    Rig rig;
    const auto journal = rig.open();
    auto operation = beginOne(*journal, Kind::SidecarWrite);
    const OperationId id = operation->id();
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    QVERIFY(operation->recordIntents({intent}).code == Code::Ok && writeBytes(intent.partialPath, kNew) && operation->sealPreimage(0).code == Code::Ok);
    QVERIFY(QFile::rename(intent.target, intent.backupPath));
    if (said >= 0) QCOMPARE(operation->recordOutcomes({{0, Outcome(said), {}, {}, {}, 0, {}}}).code, Code::Ok);
    QVERIFY(QFile::remove(intent.partialPath));
    if (finished) QCOMPARE(operation->setState(State::Failed).code, Code::Ok);
    operation.reset();
    const QByteArray other = sameSize ? QByteArray(kNew.size(), 'o') : QByteArray("another program's sidecar");
    QVERIFY(writeBytes(intent.target, other));
    rig.open()->reconcile();
    QVERIFY(QFile::remove(intent.backupPath));
    for (int start = 0; start < 2; ++start) rig.open()->reconcile();
    const auto item = journal->items(id, 0, 1, nullptr).at(0);
    QCOMPARE(item.outcome->outcome, Outcome::Unknown);
    QCOMPARE(item.outcome->undo, 0u);
    QVERIFY(prunedPast(*journal, id.value));
    QCOMPARE(journal->dismiss(id).code, Code::Conflict);
    QCOMPARE(bytesOf(intent.preimagePath), kOld);
    QCOMPARE(bytesOf(intent.target), other);
}

// Reconcile removed the partial and died before it could write the result. An edit after that is the user's, not ours.
void OperationJournalTests::editAfterACutReconcileIsNotOurs() {
    for (const char* what : {"sidecar", "new-sidecar"}) {
        Rig rig;
        QVERIFY(rig.crash(what, "sealed"));
        const QString name = rig.file(QByteArray(what) == "sidecar" ? "a.xmp" : "new.xmp");
        detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
        rig.open()->reconcile();
        detail::setHookForTesting({});
        QVERIFY(!QFile::exists(rig.file(".~gl0000000b.tmp")));
        QVERIFY(writeBytes(name, "the user's own edit"));
        const auto journal = rig.open();
        QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 0, 1, 0, 0}));
        QCOMPARE(resultOf(*journal).undo, 0u);
        QCOMPARE(bytesOf(name), QByteArray("the user's own edit"));
        QCOMPARE(QDir(rig.journalDir()).entryList({"pre-*"}).size(), QByteArray(what) == "sidecar" ? 1 : 0);
    }
}

// The service ended the item without noticing what it left behind. Nothing would ever look for it again.
void OperationJournalTests::leftoverBackupIsNoticed() {
    for (const bool done : {true, false}) {
        Rig rig;
        const auto journal = rig.open();
        auto operation = beginOne(*journal, Kind::SidecarWrite);
        const OperationId id = operation->id();
        const ItemIntent intent = plan("sidecar", rig.media(), *operation);
        QVERIFY(operation->recordIntents({intent}).code == Code::Ok && writeBytes(intent.partialPath, kNew) && operation->sealPreimage(0).code == Code::Ok);
        QVERIFY(QFile::rename(intent.target, intent.backupPath));
        QVERIFY(done ? QFile::rename(intent.partialPath, intent.target) : QFile::remove(intent.partialPath));
        QCOMPARE(operation->recordOutcomes({{0, done ? Outcome::Done : Outcome::Failed, {}, {}, {}, done ? 16u : 0u, {}}}).code, Code::Ok);
        QCOMPARE(operation->setState(done ? State::Completed : State::Failed).code, Code::Ok);
        operation.reset();
        QCOMPARE(journal->list().at(0).heldBackups, 1u);
        QCOMPARE(journal->list().at(0).displaced, done ? 0u : 1u);
        QVERIFY(prunedPast(*journal, id.value));
        const auto report = rig.open()->reconcile();
        QCOMPARE(report.backups.size(), 1u);
        QCOMPARE(report.backups[0].state, done ? BackupState::TargetOccupied : BackupState::Restored);
        QCOMPARE(bytesOf(done ? intent.backupPath : intent.target), kOld);
        if (!done) continue;
        QCOMPARE(resultIn(*journal, id).outcome, Outcome::Done);
        QCOMPARE(resultIn(*journal, id).undo, 16u);
        QCOMPARE(journal->trashBackup(id, 0).code, Code::Ok);
        QVERIFY(rig.open()->reconcile().backups.empty());
        QCOMPARE(resultIn(*journal, id).outcome, Outcome::Done);
    }
}

// The card is pulled in the middle of the replace. The service can only say that it failed; the original comes back with the card.
void OperationJournalTests::originalOnAPulledCardIsPutBack() {
    Rig rig;
    const auto journal = rig.open();
    auto operation = beginOne(*journal, Kind::SidecarWrite);
    const OperationId id = operation->id();
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    QVERIFY(operation->recordIntents({intent}).code == Code::Ok && writeBytes(intent.partialPath, kNew) && operation->sealPreimage(0).code == Code::Ok);
    QVERIFY(QFile::rename(intent.target, intent.backupPath));
    const QString media = rig.media();
    detail::setHookForTesting([media](Point p, const QString& path) { return p == Point::Look && path.startsWith(media); });
    QCOMPARE(operation->recordOutcomes({{0, Outcome::Failed, {}, {}, {}, 0, "the drive is gone"}}).code, Code::Ok);
    QCOMPARE(operation->setState(State::Failed).code, Code::Ok);
    operation.reset();
    detail::setHookForTesting({});
    QCOMPARE(resultIn(*journal, id).outcome, Outcome::OriginalDisplaced);
    const auto report = rig.open()->reconcile();
    QCOMPARE(report.backups.size(), 1u);
    QCOMPARE(report.backups[0].state, BackupState::Restored);
    QCOMPARE(bytesOf(intent.target), kOld);
    QCOMPARE(entriesIn(rig.media()), (QStringList{"a.jpg", "a.xmp"}));
}

// The failure and the leftover are two things to say. The finding is about the file.
void OperationJournalTests::leftoverOfAFailedReplaceIsDescribed() {
    Rig rig;
    const auto journal = rig.open();
    auto operation = beginOne(*journal, Kind::SidecarWrite);
    const OperationId id = operation->id();
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    QVERIFY(operation->recordIntents({intent}).code == Code::Ok && writeBytes(intent.partialPath, kNew) && operation->sealPreimage(0).code == Code::Ok);
    QVERIFY(writeBytes(intent.backupPath, kOld));
    QCOMPARE(operation->recordOutcomes({{0, Outcome::Failed, {}, {}, {}, 0, "Windows error 1175"}}).code, Code::Ok);
    QCOMPARE(operation->setState(State::Failed).code, Code::Ok);
    operation.reset();
    const auto report = rig.open()->reconcile();
    QCOMPARE(report.backups.size(), 1u);
    QCOMPARE(report.backups[0].state, BackupState::TargetOccupied);
    QVERIFY2(report.backups[0].message.contains(".~gb0000000b.tmp"), qPrintable(report.backups[0].message));
    QCOMPARE(resultIn(*journal, id).message, QString("Windows error 1175"));
}

// A journal that has seen a record before reads only what was added. It must say the same as one that reads all of it.
void OperationJournalTests::readingOnlyTheNewPartChangesNothing() {
    Rig rig;
    const auto writer = rig.open(), reader = rig.open();
    OperationHeader header;
    header.itemCount = 4;
    auto operation = writer->begin(header, nullptr);
    const OperationId id = operation->id();
    const auto same = [&](std::size_t recorded) {
        const auto fresh = rig.open();
        Status a, b;
        const auto seen = reader->items(id, 0, 10, &a), all = fresh->items(id, 0, 10, &b);
        const auto one = reader->list(), other = fresh->list();
        if (a.code != b.code || seen.size() != recorded || all.size() != recorded || one.size() != 1 || other.size() != 1 || counts(one[0]) != counts(other[0])
            || one[0].revision != other[0].revision || one[0].updatedMs != other[0].updatedMs || one[0].damaged != other[0].damaged) return false;
        for (std::size_t i = 0; i < recorded; ++i)
            if (seen[i].intent.index != all[i].intent.index || seen[i].outcome.has_value() != all[i].outcome.has_value()
                || (seen[i].outcome && seen[i].outcome->message != all[i].outcome->message)) return false;
        return true;
    };
    const auto intent = [&](quint32 index) { ItemIntent i = plan("trash", rig.media(), *operation); i.index = index; return i; };
    QVERIFY(same(0));
    QCOMPARE(operation->recordIntents({intent(3), intent(1)}).code, Code::Ok);    // not in the order of their numbers
    QVERIFY(same(2));
    QCOMPARE(operation->recordOutcomes({{1, Outcome::Failed, {}, {}, {}, 0, "one"}}).code, Code::Ok);
    QVERIFY(same(2));
    QCOMPARE(operation->recordIntents({intent(0)}).code, Code::Ok);
    QCOMPARE(operation->recordOutcomes({{3, Outcome::Missing, {}, {}, {}, 0, "three"}}).code, Code::Ok);
    QVERIFY(same(3));
    operation.reset();
    const QByteArray good = bytesOf(rig.onlyRecord());
    QVERIFY(writeBytes(rig.onlyRecord(), good + "{\"type\":\"outc"));             // a torn last line
    QVERIFY(same(3));
    QVERIFY(writeBytes(rig.onlyRecord(), good + "{\"type\":\"outc\n{}\n"));      // damage in the added part
    QVERIFY(same(3));
    QVERIFY(reader->list().at(0).damaged);
}

// The folder was renamed while the photo was at its hidden name, so nothing finds it. The report has to say what to look for.
void OperationJournalTests::strandedOriginalIsNamed() {
    Rig rig;
    QVERIFY(rig.crash("case", "away"));
    QVERIFY(QDir().rename(rig.media(), rig.temp.filePath("renamed")));
    const auto journal = rig.open();
    journal->reconcile();
    QCOMPARE(resultOf(*journal).outcome, Outcome::Unknown);
    QVERIFY2(resultOf(*journal).message.contains(".tmp_rename_0a"), qPrintable(resultOf(*journal).message));
    QVERIFY(prunedPast(*journal, journal->list().at(0).id.value));
}

// A partial takes the read-only attribute over from its source.
void OperationJournalTests::readOnlyPartialIsRemoved() {
    Rig rig;
    QVERIFY(rig.crash("copy", "copying"));
    const QString partial = rig.file(".~gl0000000a.tmp");
    QVERIFY(QFile::setPermissions(partial, QFile::ReadOwner));
    const auto journal = rig.open();
    QCOMPARE(tally(journal->reconcile()), (QList<int>{0, 1, 0, 1, 0}));
    QVERIFY(!QFile::exists(partial));
    QVERIFY(journal->list().at(0).reconciled);
}

void OperationJournalTests::resolvedOperationsArePruned() {
    Rig rig;
    QVERIFY(rig.crash("copy", "copying"));                                        // resolved at the next start
    const auto journal = rig.open();
    const quint64 resolved = journal->list().at(0).id.value;
    QVERIFY(prunedPast(*journal, resolved));                                      // not before that
    QVERIFY(journal->list().at(0).id.value != resolved || journal->list().at(0).needsAttention);
    journal->reconcile();
    detail::limits() = {};
    QVERIFY(complete(*journal) && lists(*journal, resolved));                     // it counts as history now, and history is kept
    detail::limits().retained = 0;
    // Files are deleted without journal.lock, which other windows wait for. The record is read once more right before that.
    int reads = 0, locked = 0;
    const QString name = detail::hex(resolved), lock = rig.journalDir() + "/journal.lock";
    detail::setHookForTesting([&](Point p, const QString& path) {
        if (p == Point::Scan && path.contains(name)) { ++reads; if (!FileLock(lock).acquire(0)) ++locked; }
        return false;
    });
    QVERIFY(complete(*journal) && complete(*journal));
    detail::setHookForTesting({});
    QVERIFY(!lists(*journal, resolved));
    QVERIFY(reads > 0);
    QCOMPARE(locked, 0);
}

void OperationJournalTests::damagedRecordNamesTheHeldFile() {
    for (const bool cut : {false, true}) {
        Rig rig;
        QVERIFY(rig.crash("sidecar", "away"));
        QByteArrayList lines = bytesOf(rig.onlyRecord()).split('\n');
        if (cut) QVERIFY(writeBytes(rig.journalDir() + "/pre-" + detail::hex(rig.open()->list().at(0).id.value) + "-7.bin", "lost"));
        else {
            QByteArray& seal = lines[intentLineOf(lines) + 1];
            QVERIFY(seal.contains("\"type\":\"preimage\""));
            seal[10] = 'X';
            QVERIFY(writeBytes(rig.onlyRecord(), lines.join('\n')));
        }
        const QString held = rig.file(".~gb0000000b.tmp");
        const auto journal = rig.open();
        const OperationId id = journal->list().at(0).id;
        for (int start = 0; start < 2; ++start) {
            const auto report = rig.open()->reconcile();
            QVERIFY(report.damaged == std::vector{id});
            QCOMPARE(report.backups.size(), 3u);                                  // the original, the new content, and that there may be more
            for (const auto& finding : report.backups) QCOMPARE(finding.state, BackupState::RecordDamaged);
            QCOMPARE(report.backups[0].backupPath, held);
            QCOMPARE(report.backups[0].targetPath, rig.file("a.xmp"));
            QCOMPARE(report.backups[1].backupPath, rig.file(".~gl0000000b.tmp"));
            QCOMPARE(report.backups[2].backupPath, QString());
        }
        QVERIFY(journal->list().at(0).damaged);
        QCOMPARE(journal->restoreBackup(id, 0).code, Code::Corrupt);
        QCOMPARE(journal->discard(id).code, Code::Conflict);                      // the record is the only pointer to the file
        QCOMPARE(bytesOf(held), kOld);
        QVERIFY(QFile::rename(held, rig.file("a.xmp")));                          // the user follows the report
        QCOMPARE(rig.open()->reconcile().backups.size(), 1u);
        QCOMPARE(journal->discard(id).code, Code::Corrupt);
        QCOMPARE(journal->discard(id, OperationJournal::DiscardConsent::AcceptUnreadable).code, Code::Ok);
        QCOMPARE(entriesIn(rig.journalDir()).filter("pre-").size() + entriesIn(rig.journalDir()).filter("op-").size(), 0);
        QCOMPARE(bytesOf(rig.file("a.xmp")), kOld);
    }
}

// The view of kept files asks at any time, also about what reconcile reports only once or can't see.
void OperationJournalTests::stillHeldOnlyLooks() {
    const auto everything = [](const Rig& rig) {
        QHash<QString, QByteArray> all;
        for (const QString& dir : {rig.journalDir(), rig.media()})
            for (const QString& name : entriesIn(dir)) all.insert(dir + '/' + name, bytesOf(dir + '/' + name));
        return all;
    };
    for (const bool damaged : {false, true}) {
        Rig rig;
        QVERIFY(rig.crash("sidecar", "replaced"));
        const auto journal = rig.open();
        QCOMPARE(journal->reconcile().backups.size(), 1u);
        const OperationId id = journal->list().at(0).id;
        if (damaged) {
            QByteArrayList lines = bytesOf(rig.onlyRecord()).split('\n');
            const qsizetype at = intentLineOf(lines);
            QVERIFY(lines[at].contains("\"kind\""));
            lines[at].replace("\"kind\"", "\"kinX\"");                             // the intent itself; its paths can still be made out
            QVERIFY(writeBytes(rig.onlyRecord(), lines.join('\n')));
        }
        const QString held = rig.file(".~gb0000000b.tmp"), media = rig.media();
        const auto before = everything(rig);
        Status status;
        auto now = journal->stillHeld(id, &status);
        QCOMPARE(status.code, Code::Ok);
        QCOMPARE(now.files.at(0).backupPath, held);
        QCOMPARE(now.files.at(0).targetPath, rig.file("a.xmp"));
        QCOMPARE(now.files.at(0).state, damaged ? BackupState::RecordDamaged : BackupState::TargetOccupied);
        QCOMPARE(now.partLost, damaged);
        QVERIFY(!now.notListed && !now.away);
        // The drive is away: reconcile says it once, this every time.
        detail::setHookForTesting([media](Point p, const QString& path) { return p == Point::Look && path.startsWith(media); });
        for (int ask = 0; ask < 2; ++ask) {
            now = journal->stillHeld(id, &status);
            QCOMPARE(status.code, Code::Ok);
            QVERIFY(now.files.empty() && now.away);
            QCOMPARE(now.away->backupPath, held);
        }
        // Cancelled, there is no half answer.
        std::stop_source stop;
        detail::setHookForTesting([&stop](Point p, const QString&) { if (p == Point::Look) stop.request_stop(); return false; });
        now = journal->stillHeld(id, &status, stop.get_token());
        QCOMPARE(status.code, Code::Cancelled);
        QVERIFY(now.files.empty() && !now.away);
        detail::setHookForTesting({});
        QVERIFY(everything(rig) == before);
        journal->stillHeld({id.value + 1}, &status);
        QCOMPARE(status.code, Code::Conflict);
    }
    // While a window runs it, its files are nobody else's business.
    Rig rig;
    const auto journal = rig.open();
    const auto running = beginOne(*journal, Kind::Copy);
    Status status;
    rig.open()->stillHeld(running->id(), &status);
    QCOMPARE(status.code, Code::Busy);
}
void OperationJournalTests::stillHeldSaysWhetherItCanGoBack() {
    Rig rig;
    QVERIFY(rig.crash("sidecar", "replaced"));
    const auto journal = rig.open();
    journal->reconcile();
    const OperationId id = journal->list().at(0).id;
    const QString held = rig.file(".~gb0000000b.tmp"), name = rig.file("a.xmp");
    const auto state = [&] { return journal->stillHeld(id, nullptr).files.at(0).state; };
    QCOMPARE(state(), BackupState::TargetOccupied);
    QCOMPARE(journal->restoreBackup(id, 0).code, Code::Conflict);
    QVERIFY(QFile::remove(name));
    QVERIFY(QFile::rename(held, rig.file("aside")) && writeBytes(held, "something else"));
    QCOMPARE(state(), BackupState::IdentityMismatch);
    QCOMPARE(journal->restoreBackup(id, 0).code, Code::Conflict);
    QVERIFY(QFile::remove(held) && QFile::rename(rig.file("aside"), held));
    QCOMPARE(state(), BackupState::RestoreFailed);
    QCOMPARE(journal->restoreBackup(id, 0).code, Code::Ok);
    QCOMPARE(bytesOf(name), kOld);
    Status status;
    QVERIFY(journal->stillHeld(id, &status).files.empty());
    QCOMPARE(status.code, Code::Ok);
}
void OperationJournalTests::stillHeldIsBounded() {
    Rig rig;
    const auto journal = rig.open();
    OperationHeader header;
    header.kind = Kind::Copy; header.itemCount = kMaxBackupFindings + 1; header.totalPathBytes = 1 << 20;
    auto operation = journal->begin(header, nullptr);
    QVERIFY(operation);
    const OperationId id = operation->id();
    const TargetSnapshot source = snapshot(rig.file("a.jpg"));
    for (quint32 from = 0; from < header.itemCount; from += quint32(kMaxIntentBatch)) {
        std::vector<ItemIntent> batch;
        for (quint32 i = from; i < (std::min)(header.itemCount, from + quint32(kMaxIntentBatch)); ++i) {
            ItemIntent intent;
            intent.index = i; intent.kind = Kind::Copy; intent.source = source;
            intent.target = rig.media() + QStringLiteral("/copy%1.jpg").arg(i);
            intent.partialPath = rig.media() + QStringLiteral("/.~gl%1.tmp").arg(i, 8, 16, QLatin1Char('0'));
            QVERIFY(writeBytes(intent.partialPath, "part"));
            batch.push_back(intent);
        }
        QCOMPARE(operation->recordIntents(batch).code, Code::Ok);
    }
    operation.reset();
    QVERIFY(journal->stillHeld(id, nullptr).files.empty());                       // the source is untouched, so they hold nothing of value
    QVERIFY(QFile::remove(rig.file("a.jpg")));
    auto now = journal->stillHeld(id, nullptr);
    QCOMPARE(now.files.size(), std::size_t(kMaxBackupFindings));
    QCOMPARE(now.notListed, 1u);
    QVERIFY(QFile::remove(rig.file(".~gl00000000.tmp")));
    now = journal->stillHeld(id, nullptr);
    QCOMPARE(now.files.size(), std::size_t(kMaxBackupFindings));
    QCOMPARE(now.notListed, 0u);
}

void OperationJournalTests::onlyOpenItemsCanBeAskedFor() {
    Rig rig;
    const auto journal = rig.open();
    OperationHeader header;
    header.kind = Kind::Copy; header.itemCount = 200; header.totalPathBytes = 1 << 20;
    auto operation = journal->begin(header, nullptr);
    QVERIFY(operation);
    std::vector<ItemIntent> batch;
    std::vector<ItemOutcome> outcomes;
    const auto send = [&] {
        const bool ok = operation->recordIntents(batch).code == Code::Ok && operation->recordOutcomes(outcomes).code == Code::Ok;
        batch.clear(); outcomes.clear();
        return ok;
    };
    const TargetSnapshot source = snapshot(rig.file("a.jpg"));
    for (quint32 i = 0; i < header.itemCount; ++i) {
        ItemIntent intent;
        intent.index = i; intent.kind = Kind::Copy; intent.source = source;
        intent.target = rig.media() + QStringLiteral("/copy%1.jpg").arg(i);
        batch.push_back(intent);
        if (i != 70 && i != 199) outcomes.push_back(ItemOutcome{i, i % 3 ? Outcome::Done : Outcome::Failed});
        if (batch.size() == kMaxIntentBatch || i + 1 == header.itemCount) QVERIFY(send());
    }
    const OperationId id = operation->id();
    operation.reset();
    Status status;
    auto page = journal->items(id, 0, kMaxIntentBatch, &status, true);
    QCOMPARE(status.code, Code::Ok);
    QCOMPARE(page.size(), 2u);                                                    // past the end of the first page of all items
    QCOMPARE(page[0].intent.index, 70u);
    QCOMPARE(page[1].intent.index, 199u);
    QCOMPARE(journal->items(id, 71, kMaxIntentBatch, nullptr, true).size(), 1u);
    QCOMPARE(journal->items(id, 0, 1, nullptr, true).size(), 1u);
    QCOMPARE(journal->items(id, 0, kMaxIntentBatch, nullptr).size(), std::size_t(kMaxIntentBatch));
}
// One operation ends and another starts after the listing was taken.
void OperationJournalTests::aSharedListingIsOnlyForLooking() {
    Rig rig;
    const auto journal = rig.open();
    const OperationId ends{brokenWrite(*journal, rig, false)};
    const auto before = journal->listing();
    QCOMPARE(journal->keptCopies(ends, 10, before.get()).size(), 1u);
    const OperationId starts{brokenWrite(*journal, rig, false)};
    QVERIFY(ends.value && starts.value);
    Status status;
    auto held = journal->stillHeld(starts, &status, {}, 10, before.get());
    QCOMPARE(status.code, Code::Ok);                                              // the new one isn't taken for damaged
    QVERIFY(!held.partLost && held.files.empty());
    QVERIFY(journal->keptCopies(starts, 10, before.get()).empty());               // its copy isn't in there yet
    QCOMPARE(journal->discard(ends).code, Code::Ok);
    journal->stillHeld(ends, &status, {}, 10, before.get());
    QCOMPARE(status.code, Code::Conflict);
    QCOMPARE(journal->saveCopy(ends, 0, rig.file("saved.xmp")).code, Code::Conflict);     // no action believes the listing
    QVERIFY(!QFile::exists(rig.file("saved.xmp")));
    const auto after = journal->listing();
    QCOMPARE(journal->keptCopies(starts, 10, after.get()).size(), 1u);
    QVERIFY(journal->keptCopies(ends, 10, after.get()).empty());
    // Discard goes by what is on the disk: a file that came back under its held name since then is found.
    const auto last = journal->listing();
    journal->stillHeld(starts, &status, {}, 10, last.get());
    QVERIFY(writeBytes(rig.file(".~gb0000000b.tmp"), "it came back"));
    QCOMPARE(journal->discard(starts).code, Code::Conflict);
    QCOMPARE(journal->keptCopies(starts).size(), 1u);
}

void OperationJournalTests::keptCopyCanBeSaved() {
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, false)};
    QVERIFY(QFile::remove(rig.file("a.xmp")));
    journal->reconcile();
    const auto kept = journal->keptCopies(id);
    QCOMPARE(kept.size(), 1u);
    QCOMPARE(kept[0].original, rig.file("a.xmp"));
    QCOMPARE(kept[0].bytes, qint64(kOld.size()));
    const QString saved = rig.file("saved.xmp");
    QVERIFY(writeBytes(saved, "already there"));
    QCOMPARE(journal->saveCopy(id, 0, saved).code, Code::Conflict);
    QCOMPARE(bytesOf(saved), QByteArray("already there"));
    QCOMPARE(journal->saveCopy(id, 0, rig.journalDir() + "/x").code, Code::Conflict);
    QCOMPARE(journal->saveCopy(id, 1, rig.file("none.xmp")).code, Code::Conflict);
    QVERIFY(QFile::remove(saved));
    detail::setHookForTesting([](Point p, const QString&) { return p == Point::Sync; });
    QCOMPARE(journal->saveCopy(id, 0, saved).code, Code::Unwritable);             // no half copy stays
    detail::setHookForTesting({});
    QCOMPARE(entriesIn(rig.media()), QStringList{"a.jpg"});
    Status status = journal->saveCopy(id, 0, saved);
    QCOMPARE(status.code, Code::Ok);
    QCOMPARE(status.detail, QString());
    QCOMPARE(bytesOf(saved), kOld);
    QCOMPARE(journal->keptCopies(id).size(), 1u);                                 // saving discards nothing
    // The record lost the name and the checksum of the copy. It is saved all the same, and says so.
    QVERIFY(writeBytes(rig.onlyRecord(), bytesOf(rig.onlyRecord()).split('\n').first(1).join('\n') + '\n'));
    QCOMPARE(rig.open()->keptCopies(id).at(0).original, QString());
    status = rig.open()->saveCopy(id, 0, rig.file("again.xmp"));
    QCOMPARE(status.code, Code::Ok);
    QVERIFY(status.detail.contains("could not be checked"));
    QCOMPARE(bytesOf(rig.file("again.xmp")), kOld);
}
namespace {
detail::Hook unsaved(const QString& folder) { return [folder](Point p, const QString& path) { return p == Point::SyncFolder && QDir::cleanPath(path) == folder; }; }
}
void OperationJournalTests::aSavedCopyThatIsNotConfirmedSaysSo() {
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, false)};
    const QString into = rig.file("saved"), saved = into + "/a.xmp";
    QVERIFY(QDir().mkpath(into));
    detail::setHookForTesting(unsaved(into));
    const Status status = journal->saveCopy(id, 0, saved);
    QCOMPARE(status.code, Code::Ok);
    QVERIFY2(status.detail.contains("couldn't confirm"), qPrintable(status.detail));
    QCOMPARE(entriesIn(into), QStringList{"a.xmp"});
    QCOMPARE(bytesOf(saved), kOld);
    QCOMPARE(journal->keptCopies(id).size(), 1u);
}
// A drive may take long before it reports the error. What has the name then may be another program's file, or nothing that can be checked.
void OperationJournalTests::aSavedCopyWhoseNameIsTakenIsNoSuccess_data() {
    QTest::addColumn<bool>("taken");
    QTest::newRow("taken") << true;
    QTest::newRow("it can't be checked") << false;
}
void OperationJournalTests::aSavedCopyWhoseNameIsTakenIsNoSuccess() {
    QFETCH(bool, taken);
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, false)};
    const QString into = rig.file("saved"), saved = into + "/a.xmp";
    QVERIFY(QDir().mkpath(into));
    bool there = false;
    detail::setHookForTesting([&](Point point, const QString& path) {
        if (point != Point::SyncFolder || QDir::cleanPath(path) != into || !QFile::exists(saved)) return false;
        if (taken) there = QFile::remove(saved) && writeBytes(saved, "another program's");
        else { glancelot::copy_safety::noFileIndexHookForTesting = noIndex; there = true; }
        return true;
    });
    const Status status = journal->saveCopy(id, 0, saved);
    QVERIFY(there);
    QCOMPARE(status.code, taken ? Code::Conflict : Code::Unwritable);
    QCOMPARE(entriesIn(into), QStringList{"a.xmp"});                              // the temporary one is gone
    QCOMPARE(bytesOf(saved), taken ? QByteArray("another program's") : kOld);
    QCOMPARE(journal->keptCopies(id).size(), 1u);
}
// Another program has the copy open, so nobody can ask whether it is saved. The copy counts, and the message says so.
void OperationJournalTests::aSavedCopyInUseSaysSo() {
#ifndef Q_OS_WIN
    QSKIP("a file in use can be asked about here");
#else
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, false)};
    const QString into = rig.file("saved"), saved = into + "/a.xmp";
    QVERIFY(QDir().mkpath(into));
    HANDLE open = INVALID_HANDLE_VALUE;
    const auto closed = qScopeGuard([&] { if (open != INVALID_HANDLE_VALUE) CloseHandle(open); });
    detail::setHookForTesting([&](Point point, const QString& path) {
        if (point == Point::SyncFolder && QDir::cleanPath(path) == into && QFile::exists(saved) && open == INVALID_HANDLE_VALUE)
            open = CreateFileW(cstest::nativeW(saved).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        return false;
    });
    const Status status = journal->saveCopy(id, 0, saved);
    detail::setHookForTesting({});
    QVERIFY(open != INVALID_HANDLE_VALUE);
    QCOMPARE(status.code, Code::Ok);
    QVERIFY2(status.detail.contains("couldn't confirm"), qPrintable(status.detail));
    QCOMPARE(bytesOf(saved), kOld);
    QCOMPARE(journal->keptCopies(id).size(), 1u);
#endif
}
void OperationJournalTests::aFilePutBackIsSettledOnceItIsSaved() {
    Rig rig;
    const QByteArray photo = bytesOf(rig.file("a.jpg"));
    const QString held = rig.file(".tmp_rename_0a");
    QVERIFY(rig.crash("case", "away"));
    detail::setHookForTesting(unsaved(rig.media()));
#ifdef Q_OS_WIN
    const bool both = false;                                                      // it moves in one step there
#else
    const bool both = true;
#endif
    for (int start = 0; start < 2; ++start) {
        const auto journal = rig.open();
        const auto report = journal->reconcile();
        QCOMPARE(tally(report)[4], 0);
        QVERIFY(!journal->list().at(0).reconciled);
        QCOMPARE(bytesOf(rig.file("a.jpg")), photo);
        QCOMPARE(QFile::exists(held), both);
    }
    detail::setHookForTesting({});
    const auto journal = rig.open();
    journal->reconcile();
    QVERIFY(journal->list().at(0).reconciled);
    QCOMPARE(resultOf(*journal).outcome, Outcome::Pending);
    QCOMPARE(bytesOf(rig.file("a.jpg")), photo);
    QVERIFY(!QFile::exists(held));
}
// The program ended after the last step and before that was recorded. A filesystem without a rename that never replaces can also leave
// the temporary name, as a second one. That name stays until the first one is saved.
void OperationJournalTests::whatIsFoundFinishedIsSettledOnceItIsSaved_data() {
    QTest::addColumn<QString>("what");
    QTest::addColumn<QString>("target");
    QTest::addColumn<QString>("second");
    QTest::newRow("copy") << "copy" << "copy.jpg" << "";
    QTest::newRow("copy with both names") << "copy" << "copy.jpg" << ".~gl0000000a.tmp";
    QTest::newRow("move") << "move" << "moved.jpg" << "";
    QTest::newRow("folder") << "folder" << "New Folder" << "";
    QTest::newRow("sidecar") << "new-sidecar" << "new.xmp" << "";
    QTest::newRow("sidecar with both names") << "new-sidecar" << "new.xmp" << ".~gl0000000b.tmp";
}
void OperationJournalTests::whatIsFoundFinishedIsSettledOnceItIsSaved() {
    QFETCH(QString, what); QFETCH(QString, target); QFETCH(QString, second);
    Rig rig;
    QVERIFY(rig.crash(qPrintable(what), "mutated"));
    const QString finished = rig.media() + "/" + target, partial = rig.media() + "/" + second;
    if (!second.isEmpty()) {
        std::error_code error;
        std::filesystem::create_hard_link(QFileInfo(finished).filesystemFilePath(), QFileInfo(partial).filesystemFilePath(), error);
        QVERIFY2(!error, error.message().c_str());
    }
    detail::setHookForTesting(unsaved(rig.media()));
    for (int start = 0; start < 2; ++start) {
        const auto journal = rig.open();
        journal->reconcile();
        QVERIFY(!journal->list().at(0).reconciled);
        QVERIFY(resultOf(*journal).outcome != Outcome::Done);
        QVERIFY(QFile::exists(finished));
        if (!second.isEmpty()) QVERIFY(QFile::exists(partial));
    }
    detail::setHookForTesting({});
    const auto journal = rig.open();
    journal->reconcile();
    QVERIFY(journal->list().at(0).reconciled);
    QCOMPARE(resultOf(*journal).outcome, Outcome::Done);
    QVERIFY(QFile::exists(finished));
    if (!second.isEmpty()) QVERIFY(!QFile::exists(partial));
}
// As after a move back in one step, which leaves nothing at the other name.
void OperationJournalTests::aFileThatHasItsNameAgainIsSettledOnceItIsSaved() {
    Rig rig;
    const QByteArray photo = bytesOf(rig.file("a.jpg"));
    QVERIFY(rig.crash("case", "away"));
    QVERIFY(QFile::rename(rig.file(".tmp_rename_0a"), rig.file("a.jpg")));
    detail::setHookForTesting(unsaved(rig.media()));
    {
        const auto journal = rig.open();
        journal->reconcile();
        QVERIFY(!journal->list().at(0).reconciled);
    }
    detail::setHookForTesting({});
    const auto journal = rig.open();
    journal->reconcile();
    QVERIFY(journal->list().at(0).reconciled);
    QCOMPARE(resultOf(*journal).outcome, Outcome::Pending);
    QCOMPARE(bytesOf(rig.file("a.jpg")), photo);
}
// A drive may take long. If another program uses the file's own name meanwhile, the file keeps the name it still has.
void OperationJournalTests::aNameThatIsTakenWhileTheDriveSavesItStays_data() {
    QTest::addColumn<bool>("person");
    QTest::addColumn<bool>("both");                                               // it has both names already
    QTest::newRow("recovery") << false << true;
    QTest::newRow("put back by the person") << true << true;
#ifndef Q_OS_WIN                                                                  // it moves in one step there
    QTest::newRow("recovery, from one name") << false << false;
    QTest::newRow("put back by the person, from one name") << true << false;
#endif
}
void OperationJournalTests::aNameThatIsTakenWhileTheDriveSavesItStays() {
    QFETCH(bool, person); QFETCH(bool, both);
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, true)};
    const QString own = rig.file("a.xmp"), held = rig.file(".~gb0000000b.tmp");
    if (both) {
        std::error_code error;
        std::filesystem::create_hard_link(QFileInfo(held).filesystemFilePath(), QFileInfo(own).filesystemFilePath(), error);
        QVERIFY2(!error, error.message().c_str());
    }
    bool taken = false;
    detail::setHookForTesting([&, folder = QDir::cleanPath(rig.media())](Point point, const QString& path) {
        if (!taken && point == Point::SyncFolder && QDir::cleanPath(path) == folder && QFile::exists(own))
            taken = QFile::remove(own) && writeBytes(own, "another program's");
        return false;
    });
    if (person) QCOMPARE(journal->restoreBackup(id, 0).code, Code::Conflict);
    else {
        const auto report = journal->reconcile();
        QCOMPARE(report.backups.size(), 1u);
        QCOMPARE(report.backups[0].state, BackupState::TargetOccupied);
    }
    QVERIFY(taken);
    QCOMPARE(bytesOf(own), QByteArray("another program's"));
    QCOMPARE(bytesOf(held), kOld);
}
// The same for the temporary name of a copy or of an in-place write.
void OperationJournalTests::anUnfinishedCopyStaysWhenItsNameIsTaken_data() {
    QTest::addColumn<QString>("what");
    for (const char* what : {"copy", "sidecar"}) QTest::newRow(what) << QString(what);
}
void OperationJournalTests::anUnfinishedCopyStaysWhenItsNameIsTaken() {
    QFETCH(QString, what);
    Rig rig;
    ItemIntent intent;
    const QByteArray bytes = what == "copy" ? bytesOf(rig.file("a.jpg")) : kNew;
    {
        const auto journal = rig.open();
        const auto operation = beginOne(*journal, what == "copy" ? Kind::Copy : Kind::SidecarWrite);
        QVERIFY(operation);
        intent = plan(what, rig.media(), *operation);
        QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
        QVERIFY(writeBytes(intent.partialPath, bytes));
        if (what == "sidecar") QCOMPARE(operation->sealPreimage(0).code, Code::Ok);
        QVERIFY(QFile::remove(intent.source.path));                               // so the copy is all that is left
        std::error_code error;
        std::filesystem::create_hard_link(QFileInfo(intent.partialPath).filesystemFilePath(), QFileInfo(intent.target).filesystemFilePath(), error);
        QVERIFY2(!error, error.message().c_str());
    }
    bool taken = false;
    detail::setHookForTesting([&, folder = QDir::cleanPath(rig.media())](Point point, const QString& path) {
        if (!taken && point == Point::SyncFolder && QDir::cleanPath(path) == folder)
            taken = QFile::remove(intent.target) && writeBytes(intent.target, "another program's");
        return false;
    });
    for (int start = 0; start < 2; ++start) {
        rig.open()->reconcile();
        QVERIFY(taken);
        QCOMPARE(bytesOf(intent.target), QByteArray("another program's"));
        QCOMPARE(bytesOf(intent.partialPath), bytes);
    }
}
// It is the same file, so the report says that. The next start tries it again.
void OperationJournalTests::aSecondNameThatCannotBeRemovedIsNoOlderCopy_data() {
    QTest::addColumn<bool>("both");
    QTest::newRow("it had both names already") << true;
#ifndef Q_OS_WIN                                                                  // it moves in one step there
    QTest::newRow("this start gave it its own name back") << false;
#endif
}
void OperationJournalTests::aSecondNameThatCannotBeRemovedIsNoOlderCopy() {
    QFETCH(bool, both);
#ifndef Q_OS_WIN
    if (::geteuid() == 0) QSKIP("root removes every file.");
#endif
    Rig rig;
    const QByteArray photo = bytesOf(rig.file("a.jpg"));
    const QString own = rig.file("a.jpg"), held = rig.file(".tmp_rename_0a");
    QVERIFY(rig.crash("case", "away"));
    if (both) {
        std::error_code error;
        std::filesystem::create_hard_link(QFileInfo(held).filesystemFilePath(), QFileInfo(own).filesystemFilePath(), error);
        QVERIFY2(!error, error.message().c_str());
    }
    {
#ifdef Q_OS_WIN
        QFile open(held);                                                         // Qt doesn't share the right to delete
        QVERIFY(open.open(QIODevice::ReadOnly));
#else
        const QByteArray folder = QFile::encodeName(rig.media());
        const auto allow = qScopeGuard([&] { ::chmod(folder.constData(), 0700); });
        if (both) QCOMPARE(::chmod(folder.constData(), 0500), 0);
        else detail::setHookForTesting([folder](Point point, const QString&) { if (point == Point::MoveBackLinked) ::chmod(folder.constData(), 0500); return false; });
#endif
        const auto journal = rig.open();
        const auto report = journal->reconcile();
        detail::setHookForTesting({});
        QCOMPARE(report.backups.size(), 1u);
        QCOMPARE(report.backups[0].state, BackupState::TargetOccupied);
        const QString said = report.backups[0].message;
        QVERIFY2(said.contains("also has the name") && !said.contains("older copy"), qPrintable(said));
        QCOMPARE(resultOf(*journal).message, said);
        const Status status = journal->restoreBackup(report.backups[0].operation, 0);
        QCOMPARE(status.code, Code::Unconfirmed);
        QVERIFY2(status.detail.contains("has its name again"), qPrintable(status.detail));
    }
    QCOMPARE(bytesOf(own), photo);
    QCOMPARE(bytesOf(held), photo);
    rig.open()->reconcile();
    QCOMPARE(bytesOf(own), photo);
    QVERIFY(!QFile::exists(held));
}
// Where nobody can tell any more that both names are one file, neither goes. The next start looks again.
void OperationJournalTests::bothNamesStayWithoutProof_data() {
    QTest::addColumn<bool>("person");
    QTest::newRow("recovery") << false;
    QTest::newRow("put back by the person") << true;
}
void OperationJournalTests::bothNamesStayWithoutProof() {
#ifdef Q_OS_WIN
    QSKIP("it moves in one step here");
#else
    QFETCH(bool, person);
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, true)};
    const QString own = rig.file("a.xmp"), held = rig.file(".~gb0000000b.tmp");
    detail::setHookForTesting([folder = QDir::cleanPath(rig.media())](Point point, const QString& path) {
        if (point == Point::SyncFolder && QDir::cleanPath(path) == folder) glancelot::copy_safety::noFileIndexHookForTesting = noIndex;
        return false;
    });
    if (person) QCOMPARE(journal->restoreBackup(id, 0).code, Code::Unwritable);
    else {
        journal->reconcile();
        QCOMPARE(journal->list().at(0).displaced, 1u);
    }
    QVERIFY(glancelot::copy_safety::noFileIndexHookForTesting.load());
    QCOMPARE(bytesOf(own), kOld);
    QCOMPARE(bytesOf(held), kOld);
    detail::setHookForTesting({});
    glancelot::copy_safety::noFileIndexHookForTesting = nullptr;
    rig.open()->reconcile();
    QCOMPARE(bytesOf(own), kOld);
    QVERIFY(!QFile::exists(held));
#endif
}
// Whatever got the error, nothing in that folder is settled until the program is started again, and the drive isn't asked.
void OperationJournalTests::afterAnErrorNothingIsSettledInThisRun_data() {
    QTest::addColumn<QString>("first");
    for (const char* first : {"recovery", "a copy saved from the journal", "a file put back", "something else", "something else, for the folder above", "something else, without second names"}) QTest::newRow(first) << QString(first);
}
void OperationJournalTests::afterAnErrorNothingIsSettledInThisRun() {
    QFETCH(QString, first);
    const bool names = !first.endsWith("without second names");
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, true)};
    int asked = 0;
    detail::setHookForTesting([&asked, names, folder = QDir::cleanPath(rig.media())](Point point, const QString& path) {
        if (point == Point::AddName) return !names;
        return point == Point::SyncFolder && QDir::cleanPath(path) == folder && ++asked == 1;
    });
    const auto fail = [](const QString& folder) { glancelot::copy_safety::askAboutFolder(folder, [](bool) { return true; }); };
    if (first == "recovery") journal->reconcile();
    else if (first == "a file put back") QCOMPARE(journal->restoreBackup(id, 0).code, Code::Unconfirmed);
    else if (first == "a copy saved from the journal") {
        const Status status = journal->saveCopy(id, 0, rig.file("b.xmp"));
        QCOMPARE(status.code, Code::Ok);
        QVERIFY2(status.detail.contains("couldn't confirm"), qPrintable(status.detail));
    } else fail(first.endsWith("folder above") ? rig.temp.path() : rig.media());
    const int before = asked;
    QCOMPARE(before, first.startsWith("something else") ? 0 : 1);

    const bool away = !QFile::exists(rig.file("a.xmp"));
    QCOMPARE(away, first != "recovery" && first != "a file put back");
    journal->reconcile();
    QCOMPARE(journal->list().at(0).displaced, 1u);
    // A file can get its own name beside the other one. Where it can't have two, it stays under the other one.
    QCOMPARE(bytesOf(rig.file("a.xmp")), away && !names ? QByteArray("<missing>") : kOld);
    if (away) {
        QCOMPARE(bytesOf(rig.file(".~gb0000000b.tmp")), kOld);
        const auto kept = journal->stillHeld(id, nullptr).files;                  // with both names there is nothing to do for the person
        QCOMPARE(kept.size(), 1u);
        QCOMPARE(kept.at(0).state, names ? BackupState::RecordDamaged : BackupState::RestoreFailed);
    }
    if (away && names) {                                                          // the other name of a file that is in use is nothing to throw away
        const Status status = journal->trashBackup(id, 0);
        QCOMPARE(status.code, Code::Conflict);
        QVERIFY2(status.detail.contains("its own name again"), qPrintable(status.detail));
        QCOMPARE(bytesOf(rig.file(".~gb0000000b.tmp")), kOld);
        QCOMPARE(resultIn(*journal, id).outcome, Outcome::OriginalDisplaced);
    }
    const Status copied = journal->saveCopy(id, 0, rig.file("c.xmp"));
    QCOMPARE(copied.code, Code::Ok);
    QVERIFY2(copied.detail.contains("couldn't confirm"), qPrintable(copied.detail));
    if (away) {                                                                   // it has its name again, and that isn't recorded
        const Status back = journal->restoreBackup(id, 0);
        QCOMPARE(back.code, Code::Unconfirmed);
        QVERIFY2(back.detail.contains("has its name again"), qPrintable(back.detail));
        QCOMPARE(QFile::exists(rig.file(".~gb0000000b.tmp")), names);
    }
    QCOMPARE(journal->list().at(0).displaced, 1u);
    QCOMPARE(asked, before);
    QCOMPARE(bytesOf(rig.file("a.xmp")), kOld);

    detail::setHookForTesting({});                                                // the next start asks, and there is no error any more
    const auto next = rig.open();
    next->reconcile();
    QCOMPARE(next->list().at(0).displaced + next->list().at(0).heldBackups, 0u);
    QCOMPARE(bytesOf(rig.file("a.xmp")), kOld);
    QCOMPARE(entriesIn(rig.media()).filter(".~g"), QStringList{});
}
// After an error for a folder, nothing more in it is settled, and no second name goes. An original gets its own name back beside the other
// one. Where it can't have two, it waits.
void OperationJournalTests::afterAnErrorItsFolderWaits_data() {
    QTest::addColumn<QString>("what");
    QTest::addColumn<bool>("together");                                           // in one operation
    QTest::newRow("copies with both names") << "copies" << true;
    QTest::newRow("copies with both names, two operations") << "copies" << false;
    QTest::newRow("a copy with both names, then one with its own") << "one of each" << true;
    QTest::newRow("copies with their own names, two operations") << "own names" << false;
    QTest::newRow("originals to put back") << "originals" << true;
    QTest::newRow("originals to put back, two operations") << "originals" << false;
    QTest::newRow("read-only originals to put back") << "read-only originals" << true;
    QTest::newRow("originals to put back, without second names") << "originals, one name" << true;
    QTest::newRow("originals to put back, without second names, two operations") << "originals, one name" << false;
    QTest::newRow("an original to put back, then one whose name is taken") << "taken" << true;
}
void OperationJournalTests::afterAnErrorItsFolderWaits() {
    QFETCH(QString, what); QFETCH(bool, together);
    Rig rig;
    const bool taken = what == "taken", held = taken || what.contains("originals"), oneName = what.endsWith("one name");
    const QStringList originals{rig.file("a.jpg"), rig.file("a.xmp")};
    QStringList names, others, second;                                            // the name that has to be saved, the other one, and those that go then
    QList<QByteArray> bytes;
    if (what.startsWith("read-only")) for (const QString& original : originals) QVERIFY(QFile::setPermissions(original, QFile::ReadOwner));
    {
        const auto journal = rig.open();
        std::unique_ptr<Operation> operation;
        for (int i = 0; i < 2; ++i) {
            if (!operation || !together) {
                OperationHeader header;
                header.kind = held ? Kind::Rename : Kind::Copy; header.itemCount = together ? 2u : 1u;
                operation = journal->begin(header, nullptr);
                QVERIFY(operation);
            }
            const QString original = originals.at(i), other = rig.media() + QString(held ? "/.tmp_rename_0%1" : "/.~gl0000000%1.tmp").arg(i);
            ItemIntent intent = plan(held ? "case" : "copy", rig.media(), *operation, together ? quint32(i) : 0);
            intent.source = snapshot(original);
            intent.target = rig.media() + (held ? QString(i ? "/A.xmp" : "/A.jpg") : QString("/new%1.jpg").arg(i));
            (held ? intent.backupPath : intent.partialPath) = other;
            QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
            bytes << bytesOf(original);
            names << (held ? original : intent.target);
            others << other;
            if (held) QVERIFY(QFile::rename(original, other));
            else QVERIFY(writeBytes(intent.target, bytes.at(i)));
            if (what == "copies" || (what == "one of each" && i == 0)) {
                std::error_code error;
                std::filesystem::create_hard_link(QFileInfo(intent.target).filesystemFilePath(), QFileInfo(other).filesystemFilePath(), error);
                QVERIFY2(!error, error.message().c_str());
            }
            if (taken && i == 1) {
                bytes.last() = "somebody else's";
                QVERIFY(writeBytes(original, bytes.last()));
            } else if (QFile::exists(other)) second << other;
        }
    }
    int asked = 0;
    detail::setHookForTesting([&asked, oneName, folder = QDir::cleanPath(rig.media())](Point point, const QString& path) {
        if (point == Point::AddName) return oneName;
        return point == Point::SyncFolder && QDir::cleanPath(path) == folder && ++asked == 1;
    });
    {
        const auto journal = rig.open();
        journal->reconcile();
        QCOMPARE(asked, 1);
        for (const auto& s : journal->list()) { QVERIFY(!s.reconciled); QCOMPARE(s.done, 0u); }
        int named = 0;
        for (int i = 0; i < 2; ++i) {
            const bool back = QFile::exists(names.at(i));
            named += back;
            QCOMPARE(bytesOf(back ? names.at(i) : others.at(i)), bytes.at(i));
        }
        QCOMPARE(named, oneName ? 1 : 2);                                         // the first one that is looked at, or both
#ifdef Q_OS_WIN
        const bool oneStep = held;                                                // the first original
#else
        const bool oneStep = oneName;
#endif
        QCOMPARE(std::ranges::count_if(std::as_const(second), [](const QString& name) { return QFile::exists(name); }), second.size() - (oneStep ? 1 : 0));
        if (taken) QVERIFY(!bytesOf(rig.onlyRecord()).contains("\"final\""));
    }
    const auto journal = rig.open();
    journal->reconcile();
    if (taken) {
        QVERIFY(bytesOf(rig.onlyRecord()).contains("\"final\""));
        QCOMPARE(bytesOf(rig.file(".tmp_rename_01")), kOld);
    }
    for (const auto& s : journal->list()) { QVERIFY(s.reconciled); QCOMPARE(s.done, held ? 0u : together ? 2u : 1u); }
    for (int i = 0; i < 2; ++i) QCOMPARE(bytesOf(names.at(i)), bytes.at(i));
    for (const QString& name : std::as_const(second)) QVERIFY2(!QFile::exists(name), qPrintable(name));
}
void OperationJournalTests::whatTheUserPutsBackIsSettledOnceItIsSaved() {
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, true)};
    detail::setHookForTesting(unsaved(rig.media()));
    QCOMPARE(journal->restoreBackup(id, 0).code, Code::Unconfirmed);
    detail::setHookForTesting({});
    QCOMPARE(bytesOf(rig.file("a.xmp")), kOld);
    QCOMPARE(journal->list().at(0).displaced, 1u);                                // nothing was recorded
    const auto next = rig.open();
    next->reconcile();
    QCOMPARE(next->list().at(0).displaced + next->list().at(0).heldBackups, 0u);
    QCOMPARE(entriesIn(rig.media()), (QStringList{"a.jpg", "a.xmp"}));
    QCOMPARE(bytesOf(rig.file("a.xmp")), kOld);
}
void OperationJournalTests::aRecordIsOnTheDiskBeforeAnythingStarts() {
    Rig rig;
    const auto journal = rig.open();
    const auto records = [&rig] { return entriesIn(rig.journalDir()).filter(QRegularExpression("^(op-|pre-)")); };
    OperationHeader header;
    header.kind = Kind::SidecarWrite; header.itemCount = 1;
    detail::setHookForTesting(unsaved(QDir::cleanPath(rig.journalDir())));
    Status status;
    QVERIFY(!journal->begin(header, &status));
    QCOMPARE(status.code, Code::Unwritable);
    QCOMPARE(records(), QStringList{});
    detail::setHookForTesting({});
    auto operation = journal->begin(header, &status);
    QVERIFY(operation);
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    QVERIFY(writeBytes(intent.partialPath, kNew));
    detail::setHookForTesting(unsaved(QDir::cleanPath(rig.journalDir())));
    QCOMPARE(operation->sealPreimage(0).code, Code::Unwritable);
    QVERIFY(!QFile::exists(intent.preimagePath));
    detail::setHookForTesting({});
    QCOMPARE(operation->sealPreimage(0).code, Code::Ok);                          // it can be tried again
    QCOMPARE(bytesOf(intent.preimagePath), kOld);
}
// The operation made the folders below its destination itself, as folders. A record is checked against that.
void OperationJournalTests::aLinkedFolderIsNotFollowed_data() {
    QTest::addColumn<bool>("above");
    QTest::newRow("the folder it made") << false;
    QTest::newRow("the destination itself") << true;                              // people link to their photo folders
}
void OperationJournalTests::aLinkedFolderIsNotFollowed() {
#ifdef Q_OS_WIN
    QSKIP("Making a link needs a right on Windows that tests don't have.");
#else
    QFETCH(bool, above);
    Rig rig;
    const QString real = rig.temp.filePath("elsewhere"), into = rig.temp.filePath("into"), album = into + "/Album";
    QVERIFY(QDir().mkpath(above ? real + "/Album" : real) && (above || QDir().mkpath(into)));
    if (above) QVERIFY(QFile::link(real, into));
    else QVERIFY(QDir().mkpath(album));
    {
        const auto journal = rig.open();
        OperationHeader header;
        header.kind = Kind::Copy; header.itemCount = 1; header.destination = into;
        auto operation = journal->begin(header, nullptr);
        QVERIFY(operation);
        ItemIntent intent = plan("copy", rig.media(), *operation);
        intent.target = album + "/a.jpg";
        intent.partialPath = album + "/.~gl0000000a.tmp";
        QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
        QVERIFY(writeBytes(intent.partialPath, "half"));
    }
    if (!above) QVERIFY(QFile::rename(album + "/.~gl0000000a.tmp", real + "/.~gl0000000a.tmp") && QDir().rmdir(album) && QFile::link(real, album));
    const QString partial = (above ? real + "/Album" : real) + "/.~gl0000000a.tmp";
    const auto journal = rig.open();
    const auto report = journal->reconcile();
    QCOMPARE(QFile::exists(partial), !above);                                     // an ordinary leftover goes, because the original is there
    QCOMPARE(tally(report), above ? (QList<int>{0, 1, 0, 1, 0}) : (QList<int>{0, 0, 1, 0, 0}));
    QVERIFY(journal->list().at(0).reconciled);
    if (!above) QVERIFY(!marked(partial) && resultOf(*journal).message.contains("is a link now"));
#endif
}
void OperationJournalTests::damagedCopySaysSo() {
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, false)};
    QByteArray altered = kOld;
    altered[0] = 'X';
    QVERIFY(writeBytes(rig.journalDir() + "/pre-" + detail::hex(id.value) + "-0.bin", altered));
    const Status status = journal->saveCopy(id, 0, rig.file("saved.xmp"));
    QCOMPARE(status.code, Code::Ok);
    QVERIFY(status.detail.contains("damaged"));                                   // the user must not trust it and discard the rest
}

// Review of part one, B1: a line has its own checksum, so damage before or in an intent doesn't hide what it named.
void OperationJournalTests::damageNeverHidesAFile_data() {
    QTest::addColumn<int>("line"); QTest::addColumn<QByteArray>("at"); QTest::addColumn<bool>("photo"); QTest::addColumn<bool>("grant");
    QTest::newRow("header") << 0 << QByteArray("items") << false << false;
    QTest::newRow("intent") << 1 << QByteArray("kind") << false << false;
    QTest::newRow("line end of the header") << 0 << QByteArray() << false << false;
    QTest::newRow("line end of the intent") << 1 << QByteArray() << false << false;
    QTest::newRow("earlier batch") << 1 << QByteArray("kind") << true << false;
    QTest::newRow("intent is gone") << -1 << QByteArray() << false << false;
    QTest::newRow("grant") << 1 << QByteArray("reserve") << false << true;
    QTest::newRow("line end of the header, before the grant") << 0 << QByteArray() << false << true;
    QTest::newRow("line end of the grant") << 1 << QByteArray() << false << true;
}
void OperationJournalTests::damageNeverHidesAFile() {
    QFETCH(int, line); QFETCH(QByteArray, at); QFETCH(bool, photo); QFETCH(bool, grant);
    Rig rig;
    QString held = rig.file(".~gb0000000b.tmp"), name = rig.file("a.xmp");
    quint64 id{};
    {
        const auto journal = rig.open();
        if (photo) {
            QVERIFY(writeBytes(rig.file("b.jpg"), "the only photo"));
            OperationHeader header;
            header.kind = Kind::Rename; header.itemCount = 2;
            const auto operation = journal->begin(header, nullptr);
            id = operation->id().value;
            ItemIntent first, second;
            first.source = snapshot(rig.file("a.jpg"));
            second.index = 1; second.kind = Kind::Rename; second.source = snapshot(rig.file("b.jpg")); second.target = rig.file("B.jpg");
            second.backupPath = held = rig.file(".tmp_rename_0a");
            name = rig.file("b.jpg");
            QCOMPARE(operation->recordIntents({first}).code, Code::Ok);
            QCOMPARE(operation->recordOutcomes({{0, Outcome::Done, {}, {}, {}, 0, {}}}).code, Code::Ok);
            QCOMPARE(operation->recordIntents({second}).code, Code::Ok);
            QVERIFY(QFile::rename(name, held));
        } else {
            id = brokenWrite(*journal, rig, true);
        }
    }
    QVERIFY(id);
    QByteArrayList lines = bytesOf(rig.onlyRecord()).split('\n');
    if (grant) QVERIFY(intentLineOf(lines) == 2 && lines[1].contains("reserve")); // as it is written now: damage there is before the intent
    else if (intentLineOf(lines) == 2) lines.swapItemsAt(1, 2);                   // the harder case: the intent right after the header
    if (line < 0) lines.removeAt(1);                                              // every line that is left is good
    else if (at.isEmpty()) lines[line] += 'X' + lines.takeAt(line + 1);
    else lines[line][lines[line].indexOf(at)] = 'X';
    const QByteArray record = lines.join('\n');
    QVERIFY(writeBytes(rig.onlyRecord(), record));
    const QStringList kept = entriesIn(rig.journalDir()).filter("pre-");
    if (line < 0) {                                                               // nothing names the file, and that is what it says
        const auto report = rig.open()->reconcile();
        QCOMPARE(report.backups.size(), 1u);
        QVERIFY(report.backups[0].backupPath.isEmpty());
        QCOMPARE(rig.open()->discard({id}).code, Code::Corrupt);
        QVERIFY(lists(*rig.open(), id) && QFile::exists(held));
        return;
    }
    for (int start = 0; start < 2; ++start) {
        const auto report = rig.open()->reconcile();
        QVERIFY(report.damaged == std::vector{OperationId{id}});
        QCOMPARE(report.backups.size(), 2u);
        QCOMPARE(report.backups[0].backupPath, held);
        QCOMPARE(report.backups[0].targetPath, name);
        QVERIFY(report.backups[1].backupPath.isEmpty() && report.backups[1].message.contains("can't be read"));
    }
    const auto journal = rig.open();
    for (const auto consent : {OperationJournal::DiscardConsent::Safe, OperationJournal::DiscardConsent::AcceptUnreadable}) {
        std::vector<BackupFinding> found;
        const Status status = journal->discard({id}, consent, &found);
        QCOMPARE(status.code, Code::Conflict);
        QVERIFY(status.detail.contains(QFileInfo(held).fileName()));
        QCOMPARE(found.size(), 1u);
        QCOMPARE(found[0].backupPath, held);
    }
    QCOMPARE(bytesOf(rig.onlyRecord()), record);
    QCOMPARE(entriesIn(rig.journalDir()).filter("pre-"), kept);
    QVERIFY(QFile::exists(held));
    QVERIFY(QFile::rename(held, name));                                           // by hand, as the report says
    QCOMPARE(journal->discard({id}).code, Code::Corrupt);
    QCOMPARE(journal->discard({id}, OperationJournal::DiscardConsent::AcceptUnreadable).code, Code::Ok);
}

// The commonest record is a header and one intent, so the intent is the last line. Only a line without its end was never confirmed.
void OperationJournalTests::damagedLastLineIsNotTorn_data() {
    QTest::addColumn<int>("line"); QTest::addColumn<QByteArray>("at");
    QTest::newRow("intent") << 1 << QByteArray("kind");
    QTest::newRow("line end of the header") << 0 << QByteArray();
    QTest::newRow("line end of the intent") << 1 << QByteArray();
    QTest::newRow("zeros before a real end") << 2 << QByteArray();
}
void OperationJournalTests::damagedLastLineIsNotTorn() {
    QFETCH(int, line); QFETCH(QByteArray, at);
    Rig rig;
    QVERIFY(rig.crash("case", "away"));
    QVERIFY(!QFile::exists(rig.file("a.jpg")));
    QByteArray record = bytesOf(rig.onlyRecord());
    QCOMPARE(record.count('\n'), 2);
    const qsizetype second = record.indexOf('\n') + 1;
    if (line == 2) std::fill_n(record.begin() + record.indexOf("kind", second), 10, '\0');
    else record[at.isEmpty() ? (line ? record.size() - 1 : second - 1) : record.indexOf(at, second)] = 'X';
    const QString path = rig.onlyRecord();
    QVERIFY(writeBytes(path, record));
    const auto journal = rig.open();
    for (int start = 0; start < 2; ++start) {
        const auto report = rig.open()->reconcile();
        QCOMPARE(report.damaged.size(), 1u);
        QCOMPARE(report.backups.size(), 2u);
        QCOMPARE(report.backups[0].backupPath, rig.file(".tmp_rename_0a"));
    }
    const auto all = journal->list();
    QCOMPARE(all.size(), 1u);
    QVERIFY(all[0].damaged && all[0].needsAttention);
    QVERIFY(prunedPast(*journal, all[0].id.value));
    QCOMPARE(journal->discard(all[0].id, OperationJournal::DiscardConsent::AcceptUnreadable).code, Code::Conflict);
    QCOMPARE(bytesOf(path), record);                                              // nothing was cut off
}

// A damaged record is one line in the report. Everything else goes on being recorded beside it.
void OperationJournalTests::damagedRecordBlocksNothingElse() {
    Rig rig;
    QVERIFY(rig.crash("case", "away"));
    const QString path = rig.onlyRecord();
    QByteArray record = bytesOf(path);
    record[record.indexOf("kind", record.indexOf('\n'))] = 'X';
    QVERIFY(writeBytes(path, record));
    const auto journal = rig.open();
    const OperationId damaged = journal->list().at(0).id;
    for (int start = 0; start < 2; ++start) {
        QVERIFY(journal->reconcile().damaged == std::vector{damaged});
        QCOMPARE(journal->probe().code, Code::Ok);
        QVERIFY(writeBytes(rig.file("a.jpg"), "another photo") && writeBytes(rig.file("a.xmp"), kOld));
        for (const char* what : {"sidecar", "copy", "rename", "trash"}) {
            const quint64 id = serve(*journal, what, rig.media(), {});
            QVERIFY2(id, what);
            QCOMPARE(resultIn(*journal, {id}).outcome, Outcome::Done);
            if (QLatin1String(what) == "rename") QVERIFY(QFile::rename(rig.file("renamed.jpg"), rig.file("a.jpg")));
        }
        QCOMPARE(bytesOf(rig.file("a.xmp")), kNew);
        QVERIFY(QFile::remove(rig.file("copy.jpg")) && QFile::remove(rig.file("bin/a.jpg")));
    }
    // Nor does it keep the history from being pruned.
    detail::limits().retained = 0;
    QVERIFY(complete(*journal) && complete(*journal));
    QVERIFY(lists(*journal, damaged.value));
    QCOMPARE(bytesOf(path), record);
}

// B2: a virus scanner or a backup program has the record, or a copy, open.
void OperationJournalTests::recordInUseLosesNothing_data() {
    QTest::addColumn<QString>("what");
    for (const char* what : {"record", "record, delete shared", "record, read shared", "copy"}) QTest::newRow(what) << QString(what);
}
void OperationJournalTests::recordInUseLosesNothing() {
    QFETCH(QString, what);
    Rig rig;
    const auto journal = rig.open();
    constexpr auto safe = OperationJournal::DiscardConsent::Safe, accept = OperationJournal::DiscardConsent::AcceptUnreadable;
    const bool copy = what == "copy", readable = copy || what.endsWith("read shared");
    const OperationId id{brokenWrite(*journal, rig, !readable)};                  // when it can be read, nothing but the open file stands in the way
    if (readable) QVERIFY(QFile::remove(rig.file("a.xmp")));
    const QString second = rig.journalDir() + "/pre-" + detail::hex(id.value) + "-7.bin", path = copy ? second : rig.onlyRecord();
    if (copy) QVERIFY(writeBytes(second, "another copy"));                        // the first one could go
    const QStringList before = entriesIn(rig.journalDir());
#ifdef Q_OS_WIN
    const HANDLE other = CreateFileW(QDir::toNativeSeparators(path).toStdWString().c_str(), GENERIC_READ, what.endsWith("read shared") ? FILE_SHARE_READ | FILE_SHARE_WRITE : what.endsWith("shared") ? FILE_SHARE_DELETE : 0,
                                     nullptr, OPEN_EXISTING, 0, nullptr);
    QVERIFY(other != INVALID_HANDLE_VALUE);
    auto release = qScopeGuard([other] { CloseHandle(other); });
#else
    if (what != "record") QSKIP("An open file can always be unlinked here.");
    QVERIFY(QFile::setPermissions(path, {}));
    auto release = qScopeGuard([path] { QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner); });
    if (QFile(path).open(QIODevice::ReadOnly)) QSKIP("This user can read everything.");
#endif
    QCOMPARE(journal->discard(id).code, copy ? Code::Corrupt : Code::Busy);
    QCOMPARE(journal->discard(id, accept).code, Code::Busy);
    QCOMPARE(entriesIn(rig.journalDir()), before);
    if (!readable) {
        const auto fresh = rig.open();
        QVERIFY(fresh->reconcile().damaged.empty());                              // not readable now isn't damaged
        QCOMPARE(fresh->list().size(), 1u);
        QVERIFY(!fresh->list()[0].damaged);
        Status status;
        fresh->items(id, 0, 1, &status);
        QCOMPARE(status.code, Code::Busy);
        QCOMPARE(fresh->dismiss(id).code, Code::Busy);
    }
    release.dismiss();
#ifdef Q_OS_WIN
    CloseHandle(other);
#else
    QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner));
#endif
    QCOMPARE(journal->discard(id, copy ? accept : safe).code, readable ? Code::Ok : Code::Conflict);
}

// A partial is a kept copy when nothing proves that its source is still there.
void OperationJournalTests::lastPartialIsNotDiscarded() {
    Rig rig;
    QVERIFY(rig.crash("copy", "copying"));
    QVERIFY(QFile::remove(rig.file("a.jpg")));
    const auto journal = rig.open();
    journal->reconcile();
    const OperationId id = journal->list().at(0).id;
    for (const auto consent : {OperationJournal::DiscardConsent::Safe, OperationJournal::DiscardConsent::AcceptUnreadable}) {
        std::vector<BackupFinding> found;
        QCOMPARE(journal->discard(id, consent, &found).code, Code::Conflict);
        QCOMPARE(found.size(), 1u);
        QCOMPARE(found[0].backupPath, rig.file(".~gl0000000a.tmp"));
    }
    QVERIFY(lists(*journal, id.value));
    QVERIFY(QFile::setPermissions(rig.file(".~gl0000000a.tmp"), QFile::ReadOwner | QFile::WriteOwner)); // it is marked as kept
    QVERIFY(QFile::remove(rig.file(".~gl0000000a.tmp")));
    QCOMPARE(journal->discard(id).code, Code::Ok);
}

// Nobody can tell a folder's name that is damaged from a folder on a drive that is away.
void OperationJournalTests::discardWaitsForAFolderThatItCannotFind() {
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, false)};
    QByteArrayList lines = bytesOf(rig.onlyRecord()).split('\n');
    const QByteArray held = "\"backup\":\"" + rig.media().toUtf8();
    const qsizetype at = intentLineOf(lines);
    QVERIFY(lines[at].contains(held));
    QByteArray other = held;
    other.back() = 'X';                                                           // a folder that was never there
    lines[at].replace(held, other);
    QVERIFY(writeBytes(rig.onlyRecord(), lines.join('\n')));
    for (const auto consent : {OperationJournal::DiscardConsent::Safe, OperationJournal::DiscardConsent::AcceptUnreadable}) {
        std::vector<BackupFinding> found;
        QCOMPARE(journal->discard(id, consent, &found).code, Code::Unwritable);
        QVERIFY(found.size() == 1 && found[0].message.contains("can't be read right now"));
    }
    QVERIFY(lists(*journal, id.value));
    QCOMPARE(journal->keptCopies(id).size(), 1u);
}
// The second answer still looks for what the lost part may have named, and never overrides anything but what can't be read.
void OperationJournalTests::acceptUnreadableLooksOnceMore() {
    constexpr auto accept = OperationJournal::DiscardConsent::AcceptUnreadable;
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, false)};
    QByteArrayList lines = bytesOf(rig.onlyRecord()).split('\n');
    lines[3][10] = 'X';
    QVERIFY(writeBytes(rig.onlyRecord(), lines.join('\n')));
    const QString lost = rig.file(".~gb00c0ffee.tmp"), renamed = rig.file(".tmp_rename_0b"), partial = rig.file(".~gl00c0ffee.tmp");
    for (const QString& path : {lost, renamed, partial}) QVERIFY(writeBytes(path, "x"));
    for (const char* foreign : {".~gbnothexno.tmp", ".~lock.tmp", "~gb00c0ffee.tmp", ".tmp_rename_notes"}) QVERIFY(writeBytes(rig.file(foreign), "x"));
    std::vector<BackupFinding> found;
    QCOMPARE(journal->discard(id, accept, &found).code, Code::Conflict);
    QStringList names;
    for (const auto& finding : found) names.append(finding.backupPath);
    names.sort();
    QStringList wanted{lost, renamed, partial};
    wanted.sort();
    QCOMPARE(names, wanted);
    QVERIFY(lists(*journal, id.value));
    QVERIFY(QFile::remove(renamed) && QFile::remove(partial));
    // What another record names is that record's business.
    auto other = beginOne(*journal, Kind::SidecarWrite);
    ItemIntent claim = plan("sidecar", rig.media(), *other);
    claim.backupPath = lost;
    QCOMPARE(other->recordIntents({claim}).code, Code::Ok);
    QCOMPARE(journal->discard(other->id(), accept).code, Code::Busy);             // it is running
    QCOMPARE(journal->discard(id).code, Code::Corrupt);
    QCOMPARE(journal->discard(id, accept, &found).code, Code::Ok);
    QVERIFY(found.empty());
    QVERIFY(lists(*journal, other->id().value) && QFile::exists(lost));

    Rig elsewhere;                                                                // only the header still names the folder
    const QString into = elsewhere.temp.filePath("into");
    QVERIFY(QDir().mkpath(into) && writeBytes(into + "/.~gb00c0ffee.tmp", "x"));
    const auto third = elsewhere.open();
    OperationHeader header;
    header.kind = Kind::Move; header.destination = into; header.itemCount = 1;
    auto moving = third->begin(header, nullptr);
    const OperationId movingId = moving->id();
    QCOMPARE(moving->recordIntents({plan("trash", elsewhere.media(), *moving)}).code, Code::Ok);
    moving.reset();
    lines = bytesOf(elsewhere.onlyRecord()).split('\n');
    lines[1] = "nothing that can be read";
    QVERIFY(writeBytes(elsewhere.onlyRecord(), lines.join('\n')));
    std::stop_source stop;
    stop.request_stop();
    QCOMPARE(third->discard(movingId, OperationJournal::DiscardConsent::Safe, &found, stop.get_token()).code, Code::Cancelled);
    std::stop_source midway;                                                      // while the folders are searched
    detail::setHookForTesting([&](Point p, const QString& path) { if (p == Point::Look && path == into) midway.request_stop(); return false; });
    QCOMPARE(third->discard(movingId, accept, &found, midway.get_token()).code, Code::Cancelled);
    detail::setHookForTesting({});
    QVERIFY(midway.stop_requested());
    QVERIFY(lists(*third, movingId.value));
    QCOMPARE(third->discard(movingId, accept, &found).code, Code::Conflict);
    QCOMPARE(found.size(), 1u);
    QVERIFY(QFile::remove(into + "/.~gb00c0ffee.tmp"));
    detail::setHookForTesting([&](Point p, const QString& path) { return p == Point::Look && path == into; });    // its drive is away
    QCOMPARE(third->discard(movingId, accept, &found).code, Code::Unwritable);
    QCOMPARE(found.size(), 1u);
    QCOMPARE(found[0].backupPath, into);
    QVERIFY(lists(*third, movingId.value));
    detail::setHookForTesting({});
    QVERIFY(QDir().rmdir(into));                                                  // deleted, and the drive is there: that is no reason to wait
    QCOMPARE(third->discard(movingId, accept, &found).code, Code::Ok);
    QVERIFY(found.empty());

    Rig newer;                                                                    // a newer version's record, damaged or not
    const auto later = newer.open();
    const OperationId its{brokenWrite(*later, newer, false)};
    QByteArrayList all = bytesOf(newer.onlyRecord()).split('\n');
    QJsonObject first;
    QVERIFY(detail::openLine(all[0], &first));
    first.remove("crc");
    first["v"] = kSchemaVersion + 1;
    all[0] = detail::sealLine(first).chopped(1);
    QVERIFY(writeBytes(newer.onlyRecord(), all.join('\n')));
    QCOMPARE(newer.open()->discard(its, accept).code, Code::Conflict);
    QVERIFY(QFile::exists(newer.onlyRecord()));
}

// Closing the viewer doesn't wait until every name of a damaged record was looked for on a share that is away.
void OperationJournalTests::lookingForHeldFilesCanBeCancelled() {
    Rig rig;
    const auto journal = rig.open();
    {
        OperationHeader header;
        header.kind = Kind::SidecarWrite; header.itemCount = 40;
        const auto operation = journal->begin(header, nullptr);
        std::vector<ItemIntent> intents;
        for (quint32 i = 0; i < 40; ++i) {
            const QString path = rig.media() + QStringLiteral("/%1.xmp").arg(i);
            QVERIFY(writeBytes(path, kOld));
            intents.push_back(sidecarIntent(path, *operation, i));
        }
        QCOMPARE(operation->recordIntents(intents).code, Code::Ok);
    }
    QByteArrayList lines = bytesOf(rig.onlyRecord()).split('\n');
    lines[0][30] = 'X';
    QVERIFY(writeBytes(rig.onlyRecord(), lines.join('\n')));
    std::stop_source stop;
    int looks = 0;
    detail::setHookForTesting([&](Point p, const QString&) { if (p == Point::Look) { ++looks; stop.request_stop(); } return false; });
    rig.open()->reconcile(stop.get_token());
    QVERIFY(looks > 0);
    QVERIFY2(looks <= 4, qPrintable(QString::number(looks)));                     // the item it was at
}

// A damaged byte that ends the held name's path early makes it name the photo folder. That is no kept file, but the real one still counts.
void OperationJournalTests::damagedNameIsNoKeptFile_data() {
    QTest::addColumn<bool>("kept");
    QTest::newRow("the held file is gone") << false;
    QTest::newRow("the held file is there") << true;
}
void OperationJournalTests::damagedNameIsNoKeptFile() {
    QFETCH(bool, kept);
    Rig rig;
    QVERIFY(rig.crash("sidecar", "away"));
    const QString held = rig.file(".~gb0000000b.tmp");
    QByteArray record = bytesOf(rig.onlyRecord());
    const qsizetype cut = record.indexOf("/.~gb0000000b.tmp", record.indexOf("\"backup\":"));
    QVERIFY(cut > 0);
    record[cut] = '"';
    QVERIFY(writeBytes(rig.onlyRecord(), record));
    QVERIFY(QFile::remove(rig.file(".~gl0000000b.tmp")));
    if (!kept) QVERIFY(QFile::rename(held, rig.file("a.xmp")));
    const auto journal = rig.open();
    const auto report = journal->reconcile();
    for (const auto& finding : report.backups) QVERIFY(finding.backupPath != rig.media());
    const OperationId id = journal->list().at(0).id;
    std::vector<BackupFinding> found;
    QCOMPARE(journal->discard(id, OperationJournal::DiscardConsent::Safe, &found).code, Code::Corrupt);
    QVERIFY(found.empty());
    QCOMPARE(journal->discard(id, OperationJournal::DiscardConsent::AcceptUnreadable, &found).code, kept ? Code::Conflict : Code::Ok);
    QCOMPARE(found.size(), kept ? 1u : 0u);
    if (!kept) return;
    QCOMPARE(found[0].backupPath, held);
    QCOMPARE(bytesOf(held), kOld);
    QVERIFY(lists(*journal, id.value));
}

// Its files can be asked for by name, but not searched. The user is asked, and may accept that.
void OperationJournalTests::folderThatCannotBeListedCountsAsAway() {
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, false)};
    QByteArrayList lines = bytesOf(rig.onlyRecord()).split('\n');
    lines[3][10] = 'X';
    QVERIFY(writeBytes(rig.onlyRecord(), lines.join('\n')));
    const QString lost = rig.file(".~gb00c0ffee.tmp");
    QVERIFY(writeBytes(lost, "x"));
#ifdef Q_OS_WIN
    const auto access = [&rig](const QStringList& how) { return QProcess::execute("icacls", QStringList{QDir::toNativeSeparators(rig.media())} + how) == 0; };
    const auto restore = [&] { return access({"/remove:d", "*S-1-1-0"}); };
    QVERIFY(access({"/deny", "*S-1-1-0:(RD)"}));
#else
    const auto restore = [&rig] { return QFile::setPermissions(rig.media(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner); };
    QVERIFY(QFile::setPermissions(rig.media(), QFile::WriteOwner | QFile::ExeOwner));
#endif
    auto undo = qScopeGuard([&] { restore(); });
    if (!entriesIn(rig.media()).isEmpty()) QSKIP("This user can list every folder.");
    QCOMPARE(journal->discard(id).code, Code::Corrupt);
    QCOMPARE(journal->discard(id, OperationJournal::DiscardConsent::AcceptUnreadable).code, Code::Ok);     // every name in it was looked for
    undo.dismiss();
    QVERIFY(restore());
    QCOMPARE(bytesOf(lost), QByteArray("x"));
}

// R2-2: the held file goes only while the new content has the target's name.
void OperationJournalTests::heldFileStaysUnlessOurContentHasTheName_data() {
    QTest::addColumn<bool>("replaced");
    QTest::newRow("the replace failed half way, and another program made a file") << false;
    QTest::newRow("edited after the replace") << true;
}
void OperationJournalTests::heldFileStaysUnlessOurContentHasTheName() {
    QFETCH(bool, replaced);
    Rig rig;
    const auto journal = rig.open();
    auto operation = beginOne(*journal, Kind::SidecarWrite);
    const quint64 id = operation->id().value;
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    QVERIFY(writeBytes(intent.partialPath, kNew));
    QCOMPARE(operation->sealPreimage(0).code, Code::Ok);
    QVERIFY(QFile::rename(intent.target, intent.backupPath));
    if (replaced) QVERIFY(QFile::rename(intent.partialPath, intent.target));
    QVERIFY(writeBytes(intent.target, "rating=5 of another editor"));
    QCOMPARE(operation->removeBackup(0).code, Code::Conflict);
    QCOMPARE(bytesOf(intent.backupPath), kOld);
    QCOMPARE(operation->recordOutcomes({{0, replaced ? Outcome::Done : Outcome::Failed, {}, {}, {}, 0, {}}}).code, Code::Ok);
    QCOMPARE(operation->setState(replaced ? State::Completed : State::Failed).code, Code::Ok);
    operation.reset();
    journal->reconcile();
    QVERIFY(prunedPast(*journal, id));
    QCOMPARE(bytesOf(intent.backupPath), kOld);
    QCOMPARE(bytesOf(intent.preimagePath), kOld);
    QCOMPARE(bytesOf(intent.target), QByteArray("rating=5 of another editor"));
}

// A write that the drive didn't confirm left the original at its held name. A later write was saved.
void OperationJournalTests::releaseRemovesOnlyTheProvenOriginal_data() {
    QTest::addColumn<int>("code");
    QTest::addColumn<bool>("stays");        // the held file, and with it the record
    QTest::newRow("the original") << int(Code::Ok) << false;
    QTest::newRow("gone already") << int(Code::Ok) << false;
    QTest::newRow("another file is held") << int(Code::Conflict) << true;
    QTest::newRow("as large as the original") << int(Code::Conflict) << true;
    QTest::newRow("the sidecar changed again") << int(Code::Conflict) << true;
    QTest::newRow("no sidecar") << int(Code::Conflict) << true;
    QTest::newRow("both names are one file") << int(Code::Conflict) << true;
    QTest::newRow("the original is away") << int(Code::Conflict) << true;
    QTest::newRow("the result is unknown") << int(Code::Conflict) << true;
    QTest::newRow("a window runs it") << int(Code::Busy) << true;
}
void OperationJournalTests::releaseRemovesOnlyTheProvenOriginal() {
    QFETCH(int, code);
    QFETCH(bool, stays);
    const QString what = QTest::currentDataTag();
    Rig rig;
    const auto journal = rig.open();
    auto operation = beginOne(*journal, Kind::SidecarWrite);
    const OperationId id = operation->id();
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    QVERIFY(writeBytes(intent.partialPath, kNew));
    QCOMPARE(operation->sealPreimage(0).code, Code::Ok);
    QVERIFY(QFile::rename(intent.target, intent.backupPath));
    if (what != "the original is away") QVERIFY(QFile::rename(intent.partialPath, intent.target));
    QCOMPARE(operation->recordOutcomes({{0, what == "the result is unknown" ? Outcome::Unknown : Outcome::Failed, {}, {}, {}, 0, {}}}).code, Code::Ok);
    if (what != "a window runs it") {
        QCOMPARE(operation->setState(State::Completed).code, Code::Ok);
        operation.reset();
    }
    const QByteArray later = "rating=3, by a later write";
    QVERIFY(writeBytes(intent.target, later));
    const QByteArray sum = QCryptographicHash::hash(later, QCryptographicHash::Sha256).toHex();
    QByteArray held = kOld;
    if (what == "gone already") QVERIFY(QFile::remove(intent.backupPath));
    if (what == "another file is held") QVERIFY(writeBytes(intent.backupPath, held = "rating=5 of another editor"));
    if (what == "as large as the original") QVERIFY(writeBytes(intent.backupPath, held = kOld.chopped(1) + '!'));
    if (what == "the sidecar changed again") QVERIFY(writeBytes(intent.target, "rating=5 of another editor"));
    if (what == "no sidecar") QVERIFY(QFile::remove(intent.target));
    if (what == "both names are one file") {
        QVERIFY(QFile::remove(intent.target));
        std::error_code error;
        std::filesystem::create_hard_link(QFileInfo(intent.backupPath).filesystemFilePath(), QFileInfo(intent.target).filesystemFilePath(), error);
        QVERIFY(!error);
    }
    if (what == "the result is unknown") journal->reconcile();                   // it records that the file is held
    const QByteArray asked = what == "both names are one file" ? QCryptographicHash::hash(kOld, QCryptographicHash::Sha256).toHex() : sum;
    const Status status = journal->releaseBackup(id, 0, asked);
    QVERIFY2(int(status.code) == code, qPrintable(status.detail));
    QCOMPARE(QFile::exists(intent.backupPath), stays);
    QCOMPARE(lists(*journal, id.value), stays);                                 // nothing to undo, so it goes with its copy
    QCOMPARE(QFile::exists(intent.preimagePath), stays);
    if (stays) QCOMPARE(bytesOf(intent.backupPath), held);
    if (what != "no sidecar" && what != "both names are one file" && what != "the sidecar changed again") QCOMPARE(bytesOf(intent.target), later);
    QVERIFY(rig.trash.moved.isEmpty());
}
// Two sidecars in one operation: the first was saved and can be undone, the second still holds its original.
void OperationJournalTests::releaseKeepsARecordThatCanBeUndone() {
    Rig rig;
    const auto journal = rig.open();
    OperationHeader header;
    header.kind = Kind::SidecarWrite; header.itemCount = 2;
    auto operation = journal->begin(header, nullptr);
    QVERIFY(operation);
    const OperationId id = operation->id();
    const ItemIntent saved = plan("new-sidecar", rig.media(), *operation);
    ItemIntent kept = plan("sidecar", rig.media(), *operation, 1);
    kept.partialPath = rig.file(".~gl0000000c.tmp");
    QCOMPARE(operation->recordIntents({saved, kept}).code, Code::Ok);
    QVERIFY(writeBytes(saved.partialPath, kNew) && writeBytes(kept.partialPath, kNew));
    QCOMPARE(operation->sealPreimage(0).code, Code::Ok);
    QCOMPARE(operation->sealPreimage(1).code, Code::Ok);
    QVERIFY(QFile::rename(saved.partialPath, saved.target));
    QVERIFY(QFile::rename(kept.target, kept.backupPath) && QFile::rename(kept.partialPath, kept.target));
    QCOMPARE(operation->recordOutcomes({{0, Outcome::Done, {}, {}, {}, std::uint32_t(UndoCapability::TrashCopy), {}}, {1, Outcome::Failed, {}, {}, {}, 0, {}}}).code, Code::Ok);
    QCOMPARE(operation->setState(State::Completed).code, Code::Ok);
    operation.reset();
    const QByteArray sum = QCryptographicHash::hash(kNew, QCryptographicHash::Sha256).toHex();
    QCOMPARE(journal->releaseBackup(id, 0, sum).code, Code::Conflict);          // it holds nothing
    QCOMPARE(journal->releaseBackup(id, 1, sum).code, Code::Ok);
    QVERIFY(!QFile::exists(kept.backupPath));
    const auto listed = journal->list();
    QCOMPARE(listed.size(), 1u);
    QCOMPARE(listed[0].heldBackups, 0u);
    QVERIFY(!listed[0].needsAttention);
    QCOMPARE(listed[0].undoAvailable, std::uint32_t(UndoCapability::TrashCopy));
    QCOMPARE(bytesOf(kept.preimagePath), kOld);
    QCOMPARE(journal->releaseBackup(id, 1, sum).code, Code::Conflict);
}

// Two sidecars in one operation, and the drive confirmed neither. Only the first still holds its original. What the second one was before is
// only in the record's own copy.
void OperationJournalTests::releaseKeepsARecordWithAnotherCopy() {
    Rig rig;
    const auto journal = rig.open();
    OperationHeader header;
    header.kind = Kind::SidecarWrite; header.itemCount = 2;
    auto operation = journal->begin(header, nullptr);
    QVERIFY(operation);
    const OperationId id = operation->id();
    QVERIFY(writeBytes(rig.file("b.xmp"), "rating=2 of the other one"));
    const ItemIntent first = plan("sidecar", rig.media(), *operation), second = sidecarIntent(rig.file("b.xmp"), *operation, 1);
    QCOMPARE(operation->recordIntents({first, second}).code, Code::Ok);
    QVERIFY(writeBytes(first.partialPath, kNew));
    for (const ItemIntent& i : {first, second}) {
        QCOMPARE(operation->sealPreimage(i.index).code, Code::Ok);
        QVERIFY(QFile::rename(i.target, i.backupPath) && QFile::rename(i.partialPath, i.target));
    }
    QCOMPARE(operation->removeBackup(1).code, Code::Ok);
    QCOMPARE(operation->recordOutcomes({{0, Outcome::Failed, {}, {}, {}, 0, {}}, {1, Outcome::Failed, {}, {}, {}, 0, {}}}).code, Code::Ok);
    QCOMPARE(operation->setState(State::Completed).code, Code::Ok);
    operation.reset();
    QCOMPARE(journal->releaseBackup(id, 0, QCryptographicHash::hash(kNew, QCryptographicHash::Sha256).toHex()).code, Code::Ok);
    QVERIFY(!QFile::exists(first.backupPath));
    QCOMPARE(bytesOf(second.preimagePath), QByteArray("rating=2 of the other one"));
    QVERIFY(lists(*journal, id.value));
    detail::limits().retained = 0;
    QVERIFY(complete(*journal));
    QVERIFY(!lists(*journal, id.value));                                        // it goes with the history
    QVERIFY(!QFile::exists(second.preimagePath));
}

// The index says that a record is finished, and the record itself says that it holds an original. Only the record counts.
void OperationJournalTests::pruningNeverTrustsTheIndex() {
    Rig rig;
    const quint64 id = brokenWrite(*rig.open(), rig, true);
    QVERIFY(id);
    const QFileInfo record(rig.onlyRecord());
    const QJsonObject header = detail::headerJson(OperationHeader{});
    const QByteArray forged = detail::sealLine({{"v", kSchemaVersion}, {"operations", QJsonArray{QJsonObject{{"id", detail::hex(id)}, {"header", header},
        {"state", int(State::Completed)}, {"reconciled", true}, {"done", 1}, {"created", 1}, {"updated", 1}, {"bytes", record.size()},
        {"stamp", record.lastModified().toMSecsSinceEpoch()}}}}});
    QVERIFY(writeBytes(rig.journalDir() + "/index.json", forged));
    const auto journal = rig.open();
    const auto listed = journal->list();
    QCOMPARE(listed.size(), 1u);
    QVERIFY(listed[0].state == State::Completed && !listed[0].needsAttention);    // the index was believed so far
    detail::limits().retained = 0;
    QVERIFY(complete(*journal) && complete(*journal));
    QVERIFY(QFile::exists(record.filePath()));
    QCOMPARE(entriesIn(rig.journalDir()).filter("pre-").size(), 1);
}

// B3: between the seal and the replace another program saves the file. Its version is what the replace moves to the held name.
void OperationJournalTests::anotherProgramsEditSurvivesTheReplace_data() {
    QTest::addColumn<QString>("how");
    for (const char* how : {"nobody", "written in place", "replaced", "still open", "still open, delete shared", "nothing at the name", "while it is compared"}) QTest::newRow(how) << QString(how);
}
void OperationJournalTests::anotherProgramsEditSurvivesTheReplace() {
    QFETCH(QString, how);
    Rig rig;
    const auto journal = rig.open();
    auto operation = beginOne(*journal, Kind::SidecarWrite);
    const OperationId id = operation->id();
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    const QByteArray edit = "rating=5 of another editor";                         // the same size
    QCOMPARE(edit.size(), kOld.size());
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    QVERIFY(writeBytes(intent.partialPath, kNew));
    QCOMPARE(operation->removeBackup(0).code, Code::Conflict);                    // nothing is sealed yet
    QCOMPARE(operation->sealPreimage(0).code, Code::Ok);
    if (how == "written in place") QVERIFY(writeBytes(intent.target, edit));
    if (how == "replaced") QVERIFY(QFile::remove(intent.target) && writeBytes(intent.target, edit));
    QVERIFY(QFile::rename(intent.target, intent.backupPath));
    if (how != "nothing at the name") QVERIFY(QFile::rename(intent.partialPath, intent.target));
    QFile editor(intent.backupPath);
    const bool open = how.startsWith("still open");
    if (open) {
#ifndef Q_OS_WIN
        QSKIP("Only Windows can tell that another program has a file open.");
#else
        if (how == "still open") QVERIFY(editor.open(QIODevice::ReadWrite));
        else {                                                                    // nothing but the open for writing is in the way
            const HANDLE file = CreateFileW(QDir::toNativeSeparators(intent.backupPath).toStdWString().c_str(), GENERIC_READ | GENERIC_WRITE,
                                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
            QVERIFY(file != INVALID_HANDLE_VALUE);
            QVERIFY(editor.open(_open_osfhandle(intptr_t(file), 0), QIODevice::ReadWrite, QFileDevice::AutoCloseHandle));
        }
#endif
    }
    bool during = false;
    if (how == "while it is compared") {                                          // after the only part of it was read
        QFile old(intent.backupPath);                                             // so that the edit has another time on every file system
        QVERIFY(old.open(QIODevice::ReadWrite) && old.setFileTime(QDateTime::currentDateTime().addSecs(-60), QFileDevice::FileModificationTime));
        old.close();
        detail::setHookForTesting([&](Point p, const QString& path) {
            QFile other(path);
            if (p == Point::Compare && !during) during = other.open(QIODevice::ReadWrite) && other.write(edit) == edit.size();
            return false;
        });
    }
    const Code answer = operation->removeBackup(0).code;
    detail::setHookForTesting({});
#ifdef Q_OS_WIN
    QVERIFY(!during);                                                             // Windows lets nobody write meanwhile
#else
    QCOMPARE(during, how == "while it is compared");
#endif
    const bool removed = how == "nobody" || (how == "while it is compared" && !during);
    QCOMPARE(answer, removed ? Code::Ok : open ? Code::Busy : Code::Conflict);
    QCOMPARE(QFile::exists(intent.backupPath), !removed);
    if (removed) QCOMPARE(operation->removeBackup(0).code, Code::Ok);             // there is nothing left to do
    if (how == "nothing at the name") { QCOMPARE(bytesOf(intent.backupPath), kOld); return; }
    if (open) { QCOMPARE(editor.write(edit), edit.size()); editor.close(); }
    ItemOutcome outcome;
    outcome.outcome = Outcome::Done;
    outcome.undo = std::uint32_t(UndoCapability::RestorePreimage);
    QCOMPARE(operation->recordOutcomes({outcome}).code, Code::Ok);
    QCOMPARE(operation->setState(State::Completed).code, Code::Ok);
    operation.reset();
    QCOMPARE(bytesOf(intent.target), kNew);
    const auto report = rig.open()->reconcile();
    QCOMPARE(report.backups.size(), removed ? 0u : 1u);
    if (removed) return;
    QCOMPARE(bytesOf(intent.backupPath), edit);                                   // all three versions are there, and it is reported
    QCOMPARE(bytesOf(intent.preimagePath), kOld);
    QCOMPARE(report.backups[0].state, BackupState::TargetOccupied);
    QCOMPARE(report.backups[0].backupPath, intent.backupPath);
    QVERIFY(prunedPast(*journal, id.value));
    QCOMPARE(journal->discard(id).code, Code::Conflict);
}

// The records that pruning and dismiss refuse. A journal full of them would refuse every sidecar write for good.
void OperationJournalTests::discardRemovesWhatNothingElseCan_data() {
    QTest::addColumn<QString>("what");
    for (const char* what : {"file gone", "cut short", "damaged", "empty", "partial that can't go", "drive gone", "preimage unreadable"}) QTest::newRow(what) << QString(what);
}
void OperationJournalTests::discardRemovesWhatNothingElseCan() {
    QFETCH(QString, what);
    Rig rig;
    const auto journal = rig.open();
    const OperationId id{brokenWrite(*journal, rig, false)};
    const QString record = rig.onlyRecord(), preimage = rig.journalDir() + "/pre-" + detail::hex(id.value) + "-0.bin", partial = rig.file(".~gl0000000b.tmp");
    QVERIFY(QFile::remove(rig.file("a.xmp")));
    QByteArrayList lines = bytesOf(record).split('\n');
    if (what == "cut short") QVERIFY(writeBytes(record, lines.first(1).join('\n') + '\n'));
    if (what == "damaged") {                                                      // not in a path, or it might name a place that can't be checked
        QByteArray& intent = lines[intentLineOf(lines)];
        QVERIFY(intent.contains("\"kind\""));
        intent.replace("\"kind\"", "\"kinX\"");
        QVERIFY(writeBytes(record, lines.join('\n')));
    }
    if (what == "empty") QVERIFY(writeBytes(record, {}));
    if (what == "preimage unreadable") QVERIFY(writeBytes(preimage, "damaged"));
    if (what == "partial that can't go") QVERIFY(QDir().mkpath(partial) && writeBytes(rig.file("a.xmp"), kOld));     // a folder has its name now
    const QStringList media = entriesIn(rig.media());
    const QString folder = rig.media();
    const auto away = [folder](Point p, const QString& path) { return p == Point::Look && path.startsWith(folder); };
    if (what == "drive gone") detail::setHookForTesting(away);
    for (int start = 0; start < 2; ++start) rig.open()->reconcile();
    QVERIFY(journal->list().at(0).needsAttention);
    QVERIFY(journal->dismiss(id).code != Code::Ok);
    detail::limits().journalBytes = 1000;
    OperationHeader header;
    Status status;
    QVERIFY(!journal->begin(header, &status));
    QCOMPARE(status.code, Code::LimitExceeded);
    // What can't be read may name a file, so it takes a second answer.
    const bool lost = what == "cut short" || what == "damaged" || what == "empty", offline = what == "drive gone";
    std::vector<BackupFinding> found;
    QCOMPARE(journal->discard(id, OperationJournal::DiscardConsent::Safe, &found).code, lost ? Code::Corrupt : offline ? Code::Unwritable : Code::Ok);
    if (lost || offline) {
        if (offline) QVERIFY(found.size() == 1 && found[0].backupPath == rig.file(".~gb0000000b.tmp") && found[0].message.contains("can't be read right now"));
        QCOMPARE(journal->keptCopies(id).size(), 1u);
        QVERIFY(lists(*journal, id.value));
        QCOMPARE(journal->discard(id, OperationJournal::DiscardConsent::AcceptUnreadable).code, offline ? Code::Unwritable : Code::Ok);
    }
    if (offline) {                                                                // no answer helps while it is away
        QVERIFY(lists(*journal, id.value));
        QCOMPARE(journal->keptCopies(id).size(), 1u);
        detail::setHookForTesting({});
        QCOMPARE(journal->discard(id).code, Code::Ok);
    }
    QVERIFY(journal->list().empty());
    QCOMPARE(entriesIn(rig.journalDir()).filter(detail::hex(id.value)), QStringList{});
    detail::limits() = {};
    QVERIFY(journal->begin(header, &status));
    detail::setHookForTesting({});
    QCOMPARE(entriesIn(rig.media()), media);                                      // nothing of the user's was touched
    QCOMPARE(journal->discard(id).code, Code::Conflict);

    if (what != "file gone") return;
    // What it never removes: a running operation, a newer version's record, and the only pointer to a held original.
    Rig other;
    const auto more = other.open();
    auto running = beginOne(*more);
    QCOMPARE(more->discard(running->id()).code, Code::Busy);
    QCOMPARE(running->setState(State::Completed).code, Code::Ok);
    running.reset();
    QCOMPARE(more->dismiss(more->list().at(0).id).code, Code::Ok);
    const OperationId held{brokenWrite(*more, other, true)};
    status = more->discard(held);
    QCOMPARE(status.code, Code::Conflict);
    QVERIFY(status.detail.contains(".~gb0000000b.tmp"));
    QVERIFY(lists(*more, held.value));
    QByteArray future = bytesOf(other.onlyRecord());
    QJsonObject first;
    const qsizetype end = future.indexOf('\n');
    QVERIFY(detail::openLine(QByteArrayView(future).first(end), &first));
    first.remove("crc");
    first["v"] = kSchemaVersion + 1;
    QVERIFY(QFile::remove(other.file(".~gb0000000b.tmp")) && writeBytes(other.onlyRecord(), detail::sealLine(first) + future.mid(end + 1)));
    QCOMPARE(other.open()->discard(held).code, Code::Conflict);
}

// Measuring a large journal reads every record in it. Other windows, and this window's own lists, go on meanwhile.
void OperationJournalTests::measuringBlocksNobody() {
    Rig rig;
    QVERIFY(rig.crash("trash", "intent"));
    const QString slow = QFileInfo(rig.onlyRecord()).fileName(), lock = rig.journalDir() + "/journal.lock";
    const auto journal = rig.open(), other = rig.open();
    QSemaphore reading, go;
    std::atomic<bool> inTime{true}, underLock{};
    std::thread::id measuring;
    std::mutex ready;
    detail::setHookForTesting([&](Point p, const QString& path) {
        if (p != Point::Scan || !path.endsWith(slow)) return false;
        { const std::lock_guard guard(ready); if (std::this_thread::get_id() != measuring) return false; }
        if (!FileLock(lock).acquire(0)) underLock = true;
        reading.release();
        if (!go.tryAcquire(1, 30000)) inTime = false;
        return false;
    });
    std::unique_ptr<Operation> begun;
    std::thread worker;
    {
        const std::lock_guard guard(ready);
        worker = std::thread([&] { begun = beginOne(*journal); });
        measuring = worker.get_id();
    }
    const auto join = qScopeGuard([&] { go.release(100); if (worker.joinable()) worker.join(); detail::setHookForTesting({}); });
    QVERIFY(reading.tryAcquire(1, 30000));
    QCOMPARE(journal->list().size(), 1u);                                         // the same window
    Status status;
    const auto elsewhere = other->begin({}, &status);                             // another one
    QVERIFY2(elsewhere, qPrintable(status.detail));
    go.release(100);
    worker.join();
    QVERIFY(begun);
    QVERIFY(inTime);                                                              // neither had to wait for the measurement to end
    QVERIFY(!underLock);
}

// Another program made the sidecar after it was planned as a new one.
void OperationJournalTests::sidecarThatAppearedIsNotSealed() {
    Rig rig;
    const auto journal = rig.open();
    auto operation = beginOne(*journal, Kind::SidecarWrite);
    const ItemIntent intent = plan("new-sidecar", rig.media(), *operation);
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    QVERIFY(writeBytes(intent.partialPath, kNew) && writeBytes(intent.target, "someone else's"));
    QCOMPARE(operation->sealPreimage(0).code, Code::Conflict);
    QVERIFY(QFile::remove(intent.target));
    QCOMPARE(operation->sealPreimage(0).code, Code::Ok);
}

void OperationJournalTests::sealingDoesNotSlowDown() {
    Rig rig;
    QVERIFY(rig.crash("trash", "intent"));                                        // interrupted ones stay, so there may be many
    const QString interrupted = QFileInfo(rig.onlyRecord()).fileName();
    int reread = 0;
    const auto journal = rig.open();
    constexpr quint32 count = 128;                                                // two syncs each, which take long on a busy disk
    const QByteArray data(64 * 1024, 's');
    for (quint32 i = 0; i < count; ++i) QVERIFY(writeBytes(rig.media() + QString("/s%1.xmp").arg(i), data));
    OperationHeader header;
    header.kind = Kind::SidecarWrite; header.itemCount = count;
    auto operation = journal->begin(header, nullptr);
    int measured = 0;
    detail::setHookForTesting([&](Point p, const QString& path) {
        measured += p == Point::MakeRoom;
        reread += p == Point::Scan && path.endsWith(interrupted);
        return false;
    });
    const auto record = [&](quint32 first, quint32 last) {
        std::vector<ItemIntent> batch;
        for (quint32 i = first; i < last; ++i) batch.push_back(sidecarIntent(rig.media() + QString("/s%1.xmp").arg(i), *operation, i));
        return operation->recordIntents(batch).code == Code::Ok;
    };
    for (quint32 i = 0; i < count; ++i) {
        if (i % kMaxIntentBatch == 0) QVERIFY(record(i, i + quint32(kMaxIntentBatch)));
        QCOMPARE(operation->sealPreimage(i).code, Code::Ok);
    }
    QVERIFY2(measured <= 4, qPrintable(QString::number(measured)));               // 2 batches; one per item would be 128
    QCOMPARE(reread, 0);                                                          // begin() read it; it has not changed since
    std::vector<ItemOutcome> all;
    for (quint32 i = 0; i < count; ++i) all.push_back({i, Outcome::Done, {}, {}, {}, 0, {}});
    QCOMPARE(operation->recordOutcomes(all).code, Code::Ok);
    QCOMPARE(operation->setState(State::Completed).code, Code::Ok);
    operation.reset();

    // What was granted ahead is counted by everyone else, so two operations together can't pass the limit.
    QCOMPARE(journal->dismiss(journal->list().at(0).id).code, Code::Ok);
    detail::limits().journalBytes = 420 * 1024;
    header.itemCount = 4;
    header.totalPathBytes = 4 * quint64(rig.media().size() + 8);
    operation = journal->begin(header, nullptr);
    QVERIFY(operation && record(0, 4));
    QCOMPARE(operation->sealPreimage(0).code, Code::Ok);                          // the batch needs 256 KiB, the disk has 64 KiB of it
    const auto elsewhere = rig.open();
    auto second = elsewhere->begin(header, nullptr);
    QVERIFY(second);
    QCOMPARE(second->recordIntents({sidecarIntent(rig.media() + "/s9.xmp", *second, 0), sidecarIntent(rig.media() + "/s10.xmp", *second, 1)}).code, Code::Ok);
    QCOMPARE(second->sealPreimage(0).code, Code::Ok);
    QCOMPARE(second->sealPreimage(1).code, Code::LimitExceeded);
    for (quint32 i = 1; i < 4; ++i) QCOMPARE(operation->sealPreimage(i).code, Code::Ok);
}

void OperationJournalTests::pruningKeepsWhatIsNeeded() {
    Rig rig;
    QVERIFY(rig.crash("trash", "intent"));                                        // interrupted, the oldest of all
    QVERIFY(rig.crash("sidecar", "replaced"));                                    // holds a file
    const auto journal = rig.open();
    const auto interrupted = journal->list();
    QCOMPARE(interrupted.size(), 2u);
    const quint64 oldest = complete(*journal);
    const qint64 finished = QDateTime::currentMSecsSinceEpoch();                  // same millisecond: the id decides, and it is random
    QTRY_VERIFY_WITH_TIMEOUT(QDateTime::currentMSecsSinceEpoch() > finished, 10000);
    for (int i = 1; i < kMaxRetainedOperations; ++i) QVERIFY(complete(*journal));
    const auto ids = [&] { QList<quint64> all; for (const auto& s : journal->list(1000)) all << s.id.value; return all; };
    QCOMPARE(ids().size(), kMaxRetainedOperations + 2);
    QVERIFY(ids().contains(oldest));
    QVERIFY(complete(*journal));                                                  // the 201st
    QCOMPARE(ids().size(), kMaxRetainedOperations + 2);
    QVERIFY(!ids().contains(oldest));
    for (const auto& s : interrupted) QVERIFY(ids().contains(s.id.value));
    QCOMPARE(journal->list(10).size(), 10u);                                      // the newest, and always what needs attention
    const auto few = journal->list(1);
    for (const auto& s : interrupted) QVERIFY(std::ranges::any_of(few, [&](const auto& other) { return other.id == s.id && other.needsAttention; }));
    // A damaged one too, however old: it was finished, and nothing in it is held.
    const QString record = rig.journalDir() + "/op-" + detail::hex(ids().at(100)) + ".gjl";
    const quint64 damaged = ids().at(100);
    QVERIFY(writeBytes(record, bytesOf(record) + "damaged\nmore\n"));
    QVERIFY(std::ranges::any_of(rig.open()->list(1), [&](const auto& other) { return other.id.value == damaged && other.damaged; }));
    QVERIFY(journal->list().front().createdMs >= journal->list().back().createdMs);
}

void OperationJournalTests::sizeLimitHolds() {
    Rig rig;
    const auto used = [&] { qint64 sum = 0; for (const auto& f : QDir(rig.journalDir()).entryInfoList({"op-*.gjl", "pre-*"})) sum += f.size(); return sum; };
    QCOMPARE(detail::limits().journalBytes, kMaxJournalBytes);
    QCOMPARE(detail::limits().operationBytes, kMaxOperationFileBytes);
    detail::limits().journalBytes = 64 * 1024;
    const QByteArray sidecar(20 * 1024, 's');
    QVERIFY(writeBytes(rig.file("a.xmp"), sidecar));
    const auto journal = rig.open();
    QVERIFY(serve(*journal, "folder", rig.media(), {}));
    const quint64 first = journal->list().at(0).id.value;
    quint64 firstSidecar = 0;
    for (int i = 0; i < 6; ++i) {                                                 // each keeps a 20 KiB preimage
        QVERIFY(writeBytes(rig.file("a.xmp"), sidecar));
        QVERIFY(serve(*journal, "sidecar", rig.media(), {}));
        QVERIFY2(used() <= detail::limits().journalBytes, qPrintable(QString::number(used())));
        if (i == 0) for (const auto& s : journal->list()) if (s.id.value != first) firstSidecar = s.id.value;
    }
    QVERIFY(firstSidecar != 0 && !lists(*journal, firstSidecar));                 // the oldest sidecar write went first
    QVERIFY(lists(*journal, first));                                              // and the older folder operation stays
    // Nothing left to prune can make room: the item is refused, its file untouched, and no half copy stays.
    QVERIFY(writeBytes(rig.file("a.xmp"), QByteArray(65 * 1024, 'b')));
    auto operation = beginOne(*journal, Kind::SidecarWrite);
    QVERIFY(operation);
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    const std::size_t history = journal->list().size();
    QVERIFY(writeBytes(intent.partialPath, kNew));
    QCOMPARE(operation->sealPreimage(0).code, Code::LimitExceeded);
    QCOMPARE(journal->list().size(), history);                                    // and no history was dropped for it
    QVERIFY(!QFile::exists(intent.preimagePath));
    // An operation that can't fit is refused by begin, before anything is changed.
    OperationHeader header;
    header.kind = Kind::SidecarWrite; header.itemCount = 1000;
    Status status;
    QVERIFY(!journal->begin(header, &status));
    QCOMPARE(status.code, Code::LimitExceeded);
}

// Measuring looks at every record, so its number decides how long a key press takes until it is saved.
void OperationJournalTests::aSidecarWriteMeasuresOnce_data() {
    QTest::addColumn<int>("before");
    QTest::newRow("a few") << 2;
    QTest::newRow("the history is full") << detail::kSidecarWritesPerOther;
}
void OperationJournalTests::aSidecarWriteMeasuresOnce() {
    QFETCH(int, before);
    Rig rig;
    const auto journal = rig.open();
    detail::limits().retained = 1;
    const quint64 oldest = rate(*journal, rig.media());
    QVERIFY(oldest && later());
    for (int i = 1; i < before; ++i) QVERIFY(rate(*journal, rig.media()));
    const bool full = before == detail::kSidecarWritesPerOther;
    int measured = 0, listed = 0;
    detail::setHookForTesting([&](Point p, const QString&) { measured += p == Point::MakeRoom; listed += p == Point::List; return false; });
    QVERIFY(rate(*journal, rig.media()));
    detail::setHookForTesting({});
    QCOMPARE(measured, 1);
    QCOMPARE(listed, full ? 2 : 1);                                               // once more for the copies of the one that goes
    QCOMPARE(ratingsIn(*journal), full ? before : before + 1);
    QCOMPARE(lists(*journal, oldest), !full);
    QCOMPARE(entriesIn(rig.journalDir()).filter("pre-").size(), full ? before : before + 1);
}

// A worker that was given up can still say what it did. That doesn't cost the next write a measurement.
void OperationJournalTests::aLateOutcomeIsRecorded() {
    Rig rig;
    const auto journal = rig.open();
    const Rating r = rating(*journal, rig.media(), "a", false);
    QVERIFY(r.operation);
    QCOMPARE(r.operation->setState(State::Cancelled).code, Code::Ok);
    const QString record = rig.onlyRecord();
    const ItemOutcome late{0, Outcome::Done, {}, {}, {}, std::uint32_t(UndoCapability::RestorePreimage), {}};
    detail::setHookForTesting([](Point p, const QString&) { return p == Point::Append; });
    QCOMPARE(r.operation->recordOutcomes({late}).code, Code::Unwritable);
    detail::setHookForTesting({});
    QVERIFY(QFile::rename(record, record + ".away"));                             // as when it can't be opened for a moment
    QCOMPARE(r.operation->recordOutcomes({late}).code, Code::Unwritable);
    QVERIFY(QFile::rename(record + ".away", record));
    QCOMPARE(r.operation->recordOutcomes({late}).code, Code::Ok);
    QCOMPARE(r.operation->recordOutcomes({late}).code, Code::Conflict);
    const auto all = rig.open()->list();
    QCOMPARE(all.size(), 1u);
    QCOMPARE(all[0].state, State::Cancelled);
    QVERIFY(all[0].done == 1 && all[0].unknown == 0 && !all[0].damaged);
    // The first look of this window since then. If it didn't know the record as it is now, it would read it and list the folder again.
    int listed = 0;
    detail::setHookForTesting([&](Point p, const QString&) { listed += p == Point::List; return false; });
    QVERIFY(beginOne(*journal, Kind::SidecarWrite));
    detail::setHookForTesting({});
    QCOMPARE(listed, 1);
}

namespace {
void indexAll(detail::Core& core, const detail::Core::Folder& folder) { for (const auto& r : folder.records) core.entry(r.id); }
}
// Otherwise each record would be looked at by its path again. Nothing would be wrong, only slow.
void OperationJournalTests::theListingAgreesWithTheIndex() {
    Rig rig;
    { const auto journal = rig.open(); for (int i = 0; i < 5; ++i) QVERIFY(rate(*journal, rig.media())); }
    detail::Core core;
    core.dir = QDir::cleanPath(rig.journalDir());
    const auto folder = core.folder();
    QVERIFY(folder.whole);
    QCOMPARE(folder.records.size(), std::size_t(5));
    QCOMPARE(folder.preimages.size(), 5);
    indexAll(core, folder);
    for (const auto& r : folder.records) {
        QVERIFY(core.known(r.id, r.bytes, r.stamp));
        QVERIFY(!core.known(r.id, r.bytes + 1, r.stamp) && !core.known(r.id, r.bytes, r.stamp + 1));
    }
}
namespace {
// Finished, and the earlier sidecar is still beside the new one, as after an error of the drive.
quint64 keptRating(OperationJournal& journal, const QString& media, const QString& name) {
    Rating r = rating(journal, media, name, false);
    if (!r.operation || !writeBytes(r.intent.backupPath, kOld)) return 0;
    if (r.operation->recordOutcomes({{0, Outcome::Failed, {}, {}, {}, 0, {}}}).code != Code::Ok) return 0;
    return r.operation->setState(State::Completed).code == Code::Ok ? r.operation->id().value : 0;
}
}
void OperationJournalTests::theCheckListsTheFolderOnce() {
    Rig rig;
    { const auto journal = rig.open(); for (const char* name : {"a", "b", "c", "d"}) QVERIFY(keptRating(*journal, rig.media(), name)); }
    const auto journal = rig.open();
    int listed = 0;
    detail::setHookForTesting([&](Point p, const QString&) { listed += p == Point::List; return false; });
    const auto report = journal->reconcile();
    detail::setHookForTesting({});
    QCOMPARE(report.backups.size(), 4u);
    QVERIFY(report.damaged.empty());
    QCOMPARE(listed, 1);
}

// The one listing is made before the records are read. A copy that no intent names shows that the end of a record is lost.
void OperationJournalTests::aChangeAfterTheListingIsNoticed_data() {
    QTest::addColumn<bool>("finished");
    QTest::newRow("a finished record that has grown") << true;
    QTest::newRow("an interrupted one") << false;
}
void OperationJournalTests::aChangeAfterTheListingIsNoticed() {
    QFETCH(bool, finished);
    Rig rig;
    quint64 id = 0;
    if (finished) { const auto journal = rig.open(); id = keptRating(*journal, rig.media(), "a"); }
    else { const auto journal = rig.open(); const Rating r = rating(*journal, rig.media(), "a", false); QVERIFY(r.operation); id = r.operation->id().value; }
    QVERIFY(id);
    const QString record = rig.onlyRecord(), stray = rig.journalDir() + "/pre-" + detail::hex(id) + "-7.bin";
    const QByteArray more = finished ? detail::stateLine(State::Completed, false, 1) : QByteArray();
    const auto journal = rig.open();
    bool changed = false, written = false;
    detail::setHookForTesting([&](Point p, const QString& path) {                 // the first time that the record is read
        if (p != Point::Scan || !path.endsWith(QFileInfo(record).fileName()) || std::exchange(changed, true)) return false;
        written = writeBytes(stray, "a copy") && writeBytes(record, bytesOf(record) + more);
        return false;
    });
    const auto report = journal->reconcile();
    detail::setHookForTesting({});
    QVERIFY(written);
    QVERIFY(report.damaged == std::vector{OperationId{id}});
}

// Nothing is pruned when a sidecar write ends, so those that run have their place already.
void OperationJournalTests::twoWindowsKeepTheLimitOfTheHistory() {
    Rig rig;
    const auto one = rig.open(), other = rig.open();
    detail::limits().retained = 1;
    constexpr int most = detail::kSidecarWritesPerOther;
    for (int i = 0; i < most; ++i) QVERIFY(rate(*one, rig.media()));
    QCOMPARE(ratingsIn(*one), most);
    for (int round = 0; round < 2; ++round) {
        Rating first = rating(*one, rig.media(), "a"), second = rating(*other, rig.media(), "b");
        QVERIFY(first.operation && second.operation);
        QCOMPARE(ratingsIn(*other), most);                                        // those that run count too
        QCOMPARE(first.operation->setState(State::Completed).code, Code::Ok);
        QCOMPARE(second.operation->setState(State::Completed).code, Code::Ok);
        first.operation.reset();
        second.operation.reset();
        QCOMPARE(ratingsIn(*one), most);
        QCOMPARE(entriesIn(rig.journalDir()).filter("pre-").size(), most);
    }
}

namespace {
// Whether an operation that asks for `bytes` can begin. It ends at once, and only its small record stays.
bool roomFor(OperationJournal& journal, qint64 bytes) {
    OperationHeader header;
    header.totalPathBytes = quint64(bytes - detail::Core::estimate({})) / 3;
    const auto operation = journal.begin(header, nullptr);
    if (!operation) return false;
    return operation->setState(State::Completed).code == Code::Ok;
}
// What a running operation may use for copies of earlier contents.
qint64 grantIn(const QString& record) { return detail::scanFile(record).reserve; }
}
void OperationJournalTests::whatAWindowMayUseCountsForOthers() {
    Rig rig;
    const auto one = rig.open(), other = rig.open();
    detail::limits().journalBytes = 4 << 20;
    const auto operation = beginOne(*one, Kind::SidecarWrite);
    QVERIFY(operation);
    const qint64 granted = grantIn(rig.onlyRecord());
    QVERIFY(granted >= 4096 && granted < (4 << 20) / 32);                         // a small part of what is free
    OperationHeader header;
    header.kind = Kind::SidecarWrite; header.itemCount = 1;
    const qint64 left = detail::limits().journalBytes - detail::Core::estimate(header) - granted;
    QVERIFY(!roomFor(*other, left + 3));
    QVERIFY(roomFor(*other, left - 3));
}
// The other window knew the record before it got a larger grant.
void OperationJournalTests::whatAWindowMayUseCountsForOthersLater() {
    Rig rig;
    const auto one = rig.open(), other = rig.open();
    detail::limits().journalBytes = 4 << 20;
    QVERIFY(writeBytes(rig.file("a.xmp"), QByteArray(300 * 1024, 's')));
    const auto operation = beginOne(*one, Kind::SidecarWrite);
    const QString record = rig.onlyRecord();
    const qint64 before = grantIn(record);
    QVERIFY(operation && roomFor(*other, 100000));
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    QVERIFY(writeBytes(intent.partialPath, kNew));
    QCOMPARE(operation->sealPreimage(0).code, Code::Ok);
    const qint64 granted = grantIn(record);
    QVERIFY(granted > before && granted >= 300 * 1024);
    QVERIFY(!roomFor(*other, detail::limits().journalBytes - granted));
}

// The listing sees the first part of a copy, and then the other window finishes the copy and the operation.
void OperationJournalTests::aCopyThatIsFinishedDuringTheListingCounts() {
    Rig rig;
    const auto one = rig.open(), other = rig.open();
    detail::limits().journalBytes = 4 << 20;
    constexpr qint64 size = 50 * 1024;
    QVERIFY(writeBytes(rig.file("a.xmp"), QByteArray(size, 's')));
    const auto operation = beginOne(*one, Kind::SidecarWrite);
    QVERIFY(operation);
    QVERIFY(grantIn(rig.onlyRecord()) >= size);                                   // so nothing has to be measured to seal it
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    QVERIFY(writeBytes(intent.partialPath, kNew) && writeBytes(intent.preimagePath, "a part"));
    int listed = 0;
    bool finished = false;
    detail::setHookForTesting([&](Point p, const QString&) {                      // the first listing is made again, because the record is new to this window
        if (p != Point::CopySize || ++listed != 2) return false;
        finished = QFile::remove(intent.preimagePath) && operation->sealPreimage(0).code == Code::Ok
            && operation->recordOutcomes({{0, Outcome::Done, {}, {}, {}, std::uint32_t(UndoCapability::RestorePreimage), {}}}).code == Code::Ok
            && operation->setState(State::Completed).code == Code::Ok;
        return false;
    });
    const bool room = roomFor(*other, detail::limits().journalBytes - size / 2);
    detail::setHookForTesting({});
    QVERIFY(finished);
    QCOMPARE(QFileInfo(intent.preimagePath).size(), size);
    QVERIFY(!room);
}

// The records are read first, and then each one that runs is asked whether its window is still there. In between, the other window finishes
// its copy and ends, or is gone.
void OperationJournalTests::whatEndsAfterTheRecordsWereReadCounts_data() {
    QTest::addColumn<bool>("ends");
    QTest::addColumn<bool>("number");
    QTest::newRow("it ends, and its copy counts") << true << false;
    QTest::newRow("it ends, and it is one of the history") << true << true;
    QTest::newRow("its window is gone, and its copy counts") << false << false;
}
void OperationJournalTests::whatEndsAfterTheRecordsWereReadCounts() {
    QFETCH(bool, ends);
    QFETCH(bool, number);
    Rig rig;
    const auto one = rig.open(), other = rig.open();
    detail::limits().journalBytes = 4 << 20;
    constexpr int most = detail::kSidecarWritesPerOther;
    if (number) { detail::limits().retained = 1; for (int i = 1; i < most; ++i) QVERIFY(rate(*other, rig.media())); }
    constexpr qint64 size = 50 * 1024;
    const QByteArray content(size, 's');
    QVERIFY(writeBytes(rig.file("a.xmp"), content));
    auto operation = beginOne(*one, Kind::SidecarWrite);
    QVERIFY(operation);
    const quint64 id = operation->id().value;
    const QString record = rig.journalDir() + "/op-" + detail::hex(id) + ".gjl";
    QVERIFY(grantIn(record) >= size);                                             // so nothing has to be measured to seal it
    const ItemIntent intent = plan("sidecar", rig.media(), *operation);
    QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
    QVERIFY(writeBytes(intent.partialPath, kNew) && writeBytes(intent.preimagePath, "a part"));
    // Until its time no longer tells that something may have changed.
    const qint64 stamp = QFileInfo(record).lastModified().toMSecsSinceEpoch();
    QVERIFY(QTest::qWaitFor([stamp] { return QDateTime::currentMSecsSinceEpoch() - stamp > (stamp % 1000 ? 200 : 3100); }, 10000));
    bool done = false, right = false;
    detail::setHookForTesting([&](Point p, const QString&) {
        if (p != Point::AskOwners || done) return false;
        done = true;
        right = QFile::remove(intent.preimagePath);
        if (ends) {
            right = right && operation->sealPreimage(0).code == Code::Ok
                && operation->recordOutcomes({{0, Outcome::Done, {}, {}, {}, std::uint32_t(UndoCapability::RestorePreimage), {}}}).code == Code::Ok
                && operation->setState(State::Completed).code == Code::Ok;
        } else right = right && writeBytes(intent.preimagePath, content);
        operation.reset();
        return false;
    });
    if (number) {
        const auto next = beginOne(*other, Kind::SidecarWrite);
        detail::setHookForTesting({});
        QVERIFY(right && next);
        QCOMPARE(ratingsIn(*other), most);
        return;
    }
    const bool room = roomFor(*other, detail::limits().journalBytes - size / 2);
    detail::setHookForTesting({});
    QVERIFY(right);
    QCOMPARE(room, ends);                                                         // what has ended makes room, and what nobody can judge stays
    QCOMPARE(QFile::exists(intent.preimagePath), !ends);
    QCOMPARE(lists(*other, id), !ends);
}

// So many copies aren't looked at one by one. Counting the whole grant for them would drop history for nothing.
void OperationJournalTests::aLargeOperationThatJustEndedCountsAsItIs() {
    Rig rig;
    const auto one = rig.open(), other = rig.open();
    detail::limits().journalBytes = 32 << 20;
    constexpr quint32 items = 65;
    OperationHeader header;
    header.kind = Kind::SidecarWrite; header.itemCount = items; header.totalPathBytes = 100000;
    auto operation = one->begin(header, nullptr);
    QVERIFY(operation);
    const quint64 id = operation->id().value;
    const QString record = rig.onlyRecord();
    std::vector<ItemOutcome> outcomes;
    for (quint32 from = 0; from < items; from += quint32(kMaxIntentBatch)) {
        std::vector<ItemIntent> batch;
        for (quint32 i = from; i < (std::min)(items, from + quint32(kMaxIntentBatch)); ++i) {
            const QString path = rig.media() + QStringLiteral("/s%1.xmp").arg(i);
            QVERIFY(writeBytes(path, kOld));
            batch.push_back(sidecarIntent(path, *operation, i));
            outcomes.push_back({i, Outcome::Done, {}, {}, {}, std::uint32_t(UndoCapability::RestorePreimage), {}});
        }
        QCOMPARE(operation->recordIntents(batch).code, Code::Ok);
        for (const ItemIntent& intent : batch) QCOMPARE(operation->sealPreimage(intent.index).code, Code::Ok);
    }
    QCOMPARE(operation->recordOutcomes(outcomes).code, Code::Ok);
    QCOMPARE(operation->setState(State::Completed).code, Code::Ok);
    operation.reset();
    {   // A record is looked at closely only shortly after its end. This time keeps it there also on a slow machine.
        QFile file(record);
        QVERIFY(file.open(QIODevice::ReadWrite | QIODevice::ExistingOnly));
        QVERIFY(file.setFileTime(QDateTime::fromSecsSinceEpoch(QDateTime::currentSecsSinceEpoch() + 30), QFileDevice::FileModificationTime));
    }
    const qint64 used = QFileInfo(record).size() + items * kOld.size();
    QVERIFY(grantIn(record) > items * kOld.size() + 200 * 1024);
    QVERIFY(roomFor(*other, detail::limits().journalBytes - used - 100 * 1024));
    QVERIFY(lists(*other, id));
}

// Neither while it is written, nor at its end as long as its window still has it.
void OperationJournalTests::aRecordInUseIsNeverPruned() {
    Rig rig;
    const auto one = rig.open(), other = rig.open();
    detail::limits().retained = 0;
    Rating writing = rating(*one, rig.media(), "a", false);
    QVERIFY(writing.operation);
    const quint64 id = writing.operation->id().value;
    const auto whole = [&] { return lists(*other, id) && QFile::exists(writing.intent.preimagePath); };
    for (int i = 0; i < 2; ++i) QVERIFY(rating(*other, rig.media(), "b").operation && complete(*other));
    QVERIFY(whole());
    QCOMPARE(writing.operation->recordOutcomes({{0, Outcome::Done, {}, {}, {}, std::uint32_t(UndoCapability::RestorePreimage), {}}}).code, Code::Ok);
    QCOMPARE(writing.operation->setState(State::Completed).code, Code::Ok);
    QVERIFY(beginOne(*other, Kind::SidecarWrite) && complete(*other));
    QVERIFY(whole());
    writing.operation.reset();
    QVERIFY(beginOne(*other, Kind::SidecarWrite));
    QVERIFY(!lists(*other, id) && !QFile::exists(writing.intent.preimagePath));
}

// The new operation begins first, then the oldest goes. Until then there is one too many, and nothing else.
void OperationJournalTests::aCrashBeforeTheOldestGoesLosesNothing() {
    Rig rig;
    constexpr int most = detail::kSidecarWritesPerOther;
    { const auto journal = rig.open(); for (int i = 0; i < most; ++i) QVERIFY(rate(*journal, rig.media())); }
    QVERIFY(rig.killed({"--full-kill"}));
    detail::limits().retained = 1;
    const auto journal = rig.open();
    const auto all = journal->list();
    QCOMPARE(all.size(), std::size_t(most + 1));
    QVERIFY(std::none_of(all.begin(), all.end(), [](const OperationSummary& s) { return s.damaged; }));
    QCOMPARE(std::count_if(all.begin(), all.end(), [](const OperationSummary& s) { return s.state == State::Interrupted; }), 1);
    QCOMPARE(entriesIn(rig.journalDir()).filter("pre-").size(), most);
    QVERIFY(journal->reconcile().damaged.empty());
    QVERIFY(rate(*journal, rig.media()));
    QCOMPARE(ratingsIn(*journal), most);                                          // the next one removes both
}

// The header and the grant are written together, so a crash can leave any part of them.
void OperationJournalTests::aCrashWhileTheGrantIsWrittenLosesNothing() {
    Rig rig;
    QVERIFY(rig.crash("sidecar", "header"));
    const QString record = rig.onlyRecord();
    const QByteArray whole = bytesOf(record);
    const qsizetype header = whole.indexOf('\n') + 1;
    QCOMPARE(whole.count('\n'), 2);
    QVERIFY(whole.sliced(header).contains("\"reserve\":"));
    for (const qsizetype size : {whole.size(), whole.size() - 1, header + 10, header, header - 1, qsizetype(0)}) {
        QVERIFY(writeBytes(record, whole.first(size)));
        const auto journal = rig.open();
        const bool begun = size >= header;                                        // without a whole header, begin() never returned
        const auto all = journal->list();
        QCOMPARE(all.size(), begun ? 1u : 0u);
        if (begun) QVERIFY(!all[0].damaged && all[0].state == State::Interrupted);
        const auto report = journal->reconcile();
        QVERIFY(report.damaged.empty() && report.backups.empty());
        QVERIFY(rate(*journal, rig.media()));
        QCOMPARE(ratingsIn(*journal), begun ? 2 : 1);
        for (const auto& s : journal->list()) if (s.state == State::Completed) QCOMPARE(journal->dismiss(s.id).code, Code::Ok);
    }
}

// Then the records are found one by one, as before there was a listing.
void OperationJournalTests::aFolderThatCannotBeListedStillCounts() {
    Rig rig;
    QVERIFY(rig.crash("trash", "intent"));                                        // it can't be pruned
    const qint64 used = QFileInfo(rig.onlyRecord()).size();
    const auto journal = rig.open();
    detail::setHookForTesting([](Point p, const QString&) { return p == Point::List; });
    detail::limits().journalBytes = used + detail::Core::estimate({}) - 1;
    Status status;
    QVERIFY(!journal->begin({}, &status));
    QCOMPARE(status.code, Code::LimitExceeded);
    detail::limits().journalBytes += 1;
    QVERIFY(journal->begin({}, &status));
}

void OperationJournalTests::refusedWithoutAJournal() {
    static_assert(requiresJournal(Kind::SidecarWrite) && !requiresJournal(Kind::Trash) && !requiresJournal(Kind::Copy));
    Status status;
    Rig rig;
    QVERIFY(writeBytes(rig.temp.filePath("file"), "x"));
    QVERIFY(!OperationJournal::open(rig.temp.filePath("file/journal"), &status, &rig.trash));
    QCOMPARE(status.code, Code::Unwritable);
    const auto journal = rig.open();
    OperationHeader header;
    header.kind = Kind::SidecarWrite; header.itemCount = 1;
    const auto refused = [&] {
        const QStringList before = entriesIn(rig.journalDir());
        status = {};
        const bool none = !journal->begin(header, &status) && status.code == Code::Unwritable;
        return none && entriesIn(rig.journalDir()) == before && bytesOf(rig.file("a.xmp")) == kOld;
    };
    QVERIFY(QDir().mkpath(rig.journalDir() + "/journal.lock"));                   // on every platform and for every account
    QVERIFY(refused());
    QVERIFY(QDir().rmdir(rig.journalDir() + "/journal.lock"));
#ifdef Q_OS_WIN
    const QString native = QDir::toNativeSeparators(rig.journalDir());
    QCOMPARE(QProcess::execute("icacls", {native, "/deny", "*S-1-1-0:(WD,AD)"}), 0);
    const auto restore = qScopeGuard([&] { QProcess::execute("icacls", {native, "/remove:d", "*S-1-1-0"}); });
#else
    if (::geteuid() == 0) QSKIP("root ignores folder permissions; the case above covers the refusal.");
    QVERIFY(QFile::setPermissions(rig.journalDir(), QFile::ReadOwner | QFile::ExeOwner));
    const auto restore = qScopeGuard([&] { QFile::setPermissions(rig.journalDir(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner); });
#endif
    QCOMPARE(journal->probe().code, Code::Unwritable);
    QVERIFY(refused());
}

int main(int argc, char** argv) {
#ifdef Q_OS_WIN
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);     // a crash ends the test program without a dialog or a report
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    QCoreApplication app(argc, argv);
    if (argc > 1 && QByteArray(argv[1]).startsWith("--")) return childMain(app.arguments());
    OperationJournalTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "operation_journal_tests.moc"
