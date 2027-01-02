#pragma once
#include "file_operations.hpp" // FileIdentity, TargetKind
#include <QString>
#include <QtGlobal>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stop_token>
#include <vector>

// Lead-frozen OPERATION-JOURNAL (docs/contracts/OPERATION-JOURNAL.md). Implemented by packet B2. Worker-thread only; never UI
// or render code. One OperationJournal per process over a per-profile directory shared by all viewer processes. An intent is
// durable before its mutation starts.
namespace glancelot::journal {
inline constexpr std::size_t kMaxItemsPerOperation = 100000;
inline constexpr std::size_t kMaxIntentBatch = 64;        // items made durable per fsync
inline constexpr qint64 kMaxOperationFileBytes = 256LL << 20;  // room for kMaxItemsPerOperation at ordinary path lengths
inline constexpr qint64 kMaxJournalBytes = 1LL << 30;     // records and preimages; completed operations pruned oldest first
inline constexpr int kMaxRetainedOperations = 200;
inline constexpr int kSchemaVersion = 1;
inline constexpr int kMaxBackupFindings = 256;            // per reconcile pass; more are reported as a count

enum class Kind : std::uint8_t { Trash, Copy, Move, Rename, CreateFolder, SidecarWrite, LosslessTransform, BatchRename };
// Whether an operation may run when the journal cannot be written. Operations that work without a journal today keep working,
// with an explicit notice and no undo. Features that exist only because of the journal refuse.
constexpr bool requiresJournal(Kind kind) {
    return kind == Kind::SidecarWrite || kind == Kind::LosslessTransform || kind == Kind::BatchRename;
}
enum class Outcome : std::uint8_t {
    Pending, Done, Skipped, Missing, Changed, Denied, InUse, TrashUnavailable, Collision,
    Cancelled, Failed,
    Unknown,           // intent durable, no outcome: interrupted; resolved only by reconcile()
    OriginalDisplaced  // Windows Overwrite: the target name is empty and the original is at ItemIntent::backupPath
};
enum class UndoCapability : std::uint32_t {
    None = 0,
    RestoreFromTrash = 1u << 0,   // trash token recorded and still present at undo time
    ReverseRename = 1u << 1,
    ReverseMove = 1u << 2,        // same-volume rename or verified copy back
    TrashCopy = 1u << 3,          // undo a copy by trashing the created file (never permanent)
    RestorePreimage = 1u << 4,    // sidecar or transform: sealed preimage retained in the journal
};
enum class State : std::uint8_t { Open, Running, Paused, Interrupted, Completed, Cancelled, Failed };

struct OperationId { quint64 value{}; bool operator==(const OperationId&) const = default; };
struct TargetSnapshot {
    QString path;                   // absolute, as shown to the user
    glancelot::TargetKind kind{glancelot::TargetKind::File};
    bool link{};
    glancelot::FileIdentity identity;
    qint64 bytes{}, modified{};
};
struct ItemIntent {
    quint32 index{};                // 0-based, stable, < kMaxItemsPerOperation
    Kind kind{Kind::Trash};
    TargetSnapshot source;
    QString target;                 // destination path; empty for Trash
    QString partialPath;            // temporary copy being written (".~gl<8 hex>.tmp" beside the target); never holds an original.
                                    // Required for SidecarWrite and LosslessTransform: sealPreimage reads the new content there
    // Where the original sits while an item replaces or renames it, durable before the step starts, so reconcile can find it.
    // Overwrite: the existing target is `overwritten` and this is ".~gb<8 hex>.tmp" beside it. Case-only rename: `source` is the
    // original and this is the intermediate ".tmp_rename_<id>". SidecarWrite and LosslessTransform of an existing file: required,
    // ".~gb<8 hex>.tmp"; see Operation::removeBackup. Empty when the item makes no such file.
    std::optional<TargetSnapshot> overwritten;
    QString backupPath;
    QString replacedPath;           // Overwrite: "<stem> (replaced)<ext>", the name the original takes on its way to the trash
    // SidecarWrite, LosslessTransform: Operation::preimagePathFor(index), inside the journal directory. Empty when there is no
    // prior file (a new sidecar). Operation::sealPreimage fills it before the item may touch the original.
    QString preimagePath;
    QString requestedBy;            // ASSET-GROUP: the requested file that pulled this companion in
};
struct ItemOutcome {
    quint32 index{};
    Outcome outcome{Outcome::Failed};
    glancelot::FileIdentity resultIdentity;   // the created or moved file, for undo revalidation
    QString trashToken;             // POSIX: path in the trash; Windows: Recycle Bin item parsing name; empty if none
    QString overwrittenTrashToken;  // Overwrite: where the replaced original went; empty when it was not trashed
    std::uint32_t undo{};           // UndoCapability bits valid for this item
    QString message;
};
struct OperationHeader {
    Kind kind{Kind::Trash};
    QString origin;                 // "grid" | "tree" | "canvas" | "command" | "drop"
    QString scope;                  // ASSET-GROUP "file" | "asset"
    QString destination;            // copy or move directory, if any
    bool permanentReplaceConsented{};    // the user confirmed that replaced files are permanently deleted here
    quint64 totalPathBytes{};       // UTF-8 length of every path in the plan, so begin can refuse an operation that can't fit
    std::optional<OperationId> undoOf;   // an undo is itself a journaled operation
    quint32 itemCount{};
};
struct OperationSummary {
    OperationId id; OperationHeader header; State state{State::Open};
    quint32 done{}, failed{}, unknown{}, notStarted{}, displaced{};
    quint32 heldBackups{};          // items whose original still sits at backupPath or replacedPath
    bool reconciled{};              // a reconcile pass has resolved this operation; durable
    std::uint32_t undoAvailable{};  // None if any Done item has none; otherwise the union over Done items
    quint64 revision{};             // increments on every durable change; UI drops older revisions
    qint64 createdMs{}, updatedMs{};
    bool damaged{};                 // the record is damaged, or its end is lost: `unknown` counts what it can't answer for
    bool inUse{};                   // a window has it open now, or nobody could tell. Nothing is said about its result then
    bool waiting{};                 // with inUse: an earlier check left it open, so it isn't an operation that runs
    bool needsAttention{};          // no window runs it and pruning never removes it: something in it is unknown, held or damaged
};
// Unconfirmed: it was done, but it isn't settled. The next start looks at it again. Only restoreBackup answers it.
enum class Code : std::uint8_t { Ok, Busy, Unwritable, Corrupt, LimitExceeded, Conflict, Cancelled, Unconfirmed };
struct Status { Code code{Code::Corrupt}; QString detail; };

// One backup found at startup that reconcile did not restore. Reported in the operation center; only explicit user actions
// touch it, and neither action can delete it permanently.
enum class BackupState : std::uint8_t {
    Restored,        // moved back to the empty target name; reported once for the record
    TargetOccupied,  // the target name holds a different file: the backup is an extra copy of the old original
    IdentityMismatch,// the file at backupPath is not the recorded original: never moved automatically
    RestoreFailed,   // the target name is free and the identity matched, but the move back failed; message says why
    TrashFailed,     // an Overwrite's replaced original couldn't reach the trash; it stays where the finding says
    RecordDamaged    // a file that a damaged record mentions, or may have mentioned (backupPath is empty when no name can be made
                     // out). Never moved or trashed from here, and never recorded. stillHeld also gives it to a partial copy and to
                     // a file that reconcile hasn't looked at yet
};
struct BackupFinding {
    OperationId operation; quint32 index{};
    QString backupPath, targetPath;
    BackupState state{BackupState::TargetOccupied};
    QString message;
    // Only of something that is away: a drive is at its place, but with another number. It can be another drive, or, except on Windows,
    // the same one, connected again. Nothing about the file can be checked until the drive is back as it was.
    bool otherDrive{};
};

class Operation;   // move-only handle; holds the per-operation cross-process FileLock
class OperationJournal {
public:
    // Null with Status when the directory cannot be used. Callers then apply requiresJournal(): see the contract.
    // `trash` (not owned) serves trashBackup, so tests can pass a fake; null uses the platform trash.
    static std::unique_ptr<OperationJournal> open(const QString& directory, Status* status, glancelot::TrashBackend* trash = nullptr);
    ~OperationJournal();
    // Plan step, before the confirmation: a synced scratch append, so a confirmation can say the journal is unavailable.
    Status probe();
    // Durable header (fsync) before any intent. Null with Status on failure; the caller applies requiresJournal().
    std::unique_ptr<Operation> begin(const OperationHeader& header, Status* status);
    // Newest first. `max` bounds the finished history only: operations that need attention are always listed.
    // `status`, when given, isn't Ok when the answer may leave something out, because another window holds journal.lock or the folder can't
    // be read or written now.
    std::vector<OperationSummary> list(std::size_t max = kMaxRetainedOperations, Status* status = nullptr) const;
    struct ItemRecord { ItemIntent intent; std::optional<ItemOutcome> outcome; };
    // One page, at most min(max, kMaxIntentBatch) records from `first`; empty past the end. Conflict for an unknown id. A Corrupt
    // operation returns its good prefix with Status Corrupt. `openOnly` leaves out every item with a clear result: only those without
    // one, or whose original is away from its name, are read.
    std::vector<ItemRecord> items(OperationId operation, quint32 first, std::size_t max, Status* status, bool openOnly = false) const;
    // Interrupted operations not yet reconciled whose lock is free (owner process gone), and any operation with heldBackups or
    // displaced items. Probes exact paths, and for in-place writes also compares checksums; never re-executes; resolves Unknown items to done or not started
    // with evidence and records the pass durably.
    struct Reconciled {
        OperationId id;
        quint32 resolvedDone{}, notStarted{}, partialsRemoved{}, backupsRestored{}, stillUnknown{};
        quint32 unreachable{};                // of stillUnknown and the held files: can't be read now, for example on a drive that is away
    };
    // What is unreachable is reported once, and again only when that changes. It is looked at again at every start.
    struct ReconcileReport {
        std::vector<Reconciled> operations;
        std::vector<BackupFinding> backups;   // at most kMaxBackupFindings
        quint32 backupsNotListed{};
        std::vector<OperationId> damaged;     // records that are damaged or cut short; nothing they mention was touched
    };
    ReconcileReport reconcile(std::stop_token cancel = {});
    // Explicit user actions on a finding. Restore never replaces an existing file, and moves only the recorded original: Conflict,
    // with nothing changed, for a taken name or any other file. Unconfirmed: the file has its name again, but the drive reported an error
    // for that, or its other name can't be removed. Trash goes through TrashBackend.
    Status restoreBackup(OperationId operation, quint32 index);
    Status trashBackup(OperationId operation, quint32 index);
    // For the service that made an in-place write, not for the user: removes the original that the item still holds, permanently, once a later
    // write of the same file is safely on the drive. `sha256` is the checksum (hex) of what that write saved. Nothing goes unless the file
    // at the item's own name has that content now and the held file has exactly the content that sealPreimage copied: Conflict otherwise,
    // also for an item without a clear result or whose original is away from its name, and Busy or Unwritable when it can't be told now. Ok too when the held file
    // is gone already. A record without a Done item, which has nothing to undo, goes as well once it holds nothing more and has no copy of
    // another item's earlier content.
    Status releaseBackup(OperationId operation, quint32 index, const QByteArray& sha256);
    // One reading of the journal's folder, for a look at many operations in a row; without it each call reads the folder itself. Only for
    // looking: what starts or ends after it was taken shows with the next one, and everything that changes something reads the folder anew.
    struct Listing;
    std::shared_ptr<const Listing> listing() const;
    // The files that an operation still keeps outside the journal, looked up now: the ones that discard refuses for. Reads only: it moves,
    // removes and records nothing. A file of a healthy record is TargetOccupied, IdentityMismatch, or RestoreFailed when it can be put
    // back now. Busy while a window runs the operation or its record can't be opened; Conflict for an unknown id or a newer version's
    // record; Cancelled with nothing listed.
    struct StillHeld {
        std::vector<BackupFinding> files;     // at most `max`
        quint32 notListed{};                  // how many more there are
        // The first name of an item without a clear result that can't be looked at now, for example because its drive isn't connected: a
        // held or temporary one, or else the item's own. There may be others.
        std::optional<BackupFinding> away;
        bool renumbered{};                    // the drive of an item's own name has another number, so a check can't settle that item
        quint32 copies{}, openCopies{};       // all that discard would remove, and those of items without a clear result
        bool partLost{};                      // part of the record can't be read, so it may have named files that nothing here mentions
    };
    StillHeld stillHeld(OperationId operation, Status* status, std::stop_token cancel = {}, std::size_t max = kMaxBackupFindings,
                        const Listing* listing = nullptr) const;
    // The copies of earlier content that the journal keeps for an operation. `original` is empty when the record no longer names it. Those
    // of items without a clear result come first (`open`): such a copy may be all that is left of the file. The others are of writes that
    // went through or changed nothing.
    struct KeptCopy { quint32 index{}; QString original; qint64 bytes{}; bool open{}; };
    std::vector<KeptCopy> keptCopies(OperationId operation, std::size_t max = std::size_t(-1), const Listing* listing = nullptr) const;
    // Writes a kept copy to `path`, a new file; Conflict when the name is taken. Works for damaged records too. Ok with a detail when
    // the copy is saved but doesn't match its recorded checksum, or could not be checked against it.
    Status saveCopy(OperationId operation, quint32 index, const QString& path) const;
    // After an explicit confirmation: removes a record that nothing else can remove, with the copies it keeps. This is permanent. It
    // touches nothing outside the journal, and a refusal changes nothing. Busy while a window runs it, or while the record or a copy
    // can't be opened; Conflict for a newer version's record, or while a file it names is still there under a held or temporary name,
    // because the record is the only pointer to it. Unwritable while a drive or folder that it needs can't be looked at (StillHeld::away):
    // nothing overrides that. A hidden name on a drive with another number is such a place too (BackupFinding::otherDrive). Corrupt when part of the record can't be read, because it may point to a file all the same.
    // `found`, when given, lists the files that are there, or one that can't be looked at now. Only Corrupt is what
    // AcceptUnreadable overrides, after a confirmation of its own, and only when no unclaimed file with a name of ours is in a folder
    // it still names. Cancelled after a stop request while it looks; nothing is removed then.
    // `copies` and `openCopies` are the numbers that the question named, as in StillHeld: when one of them is another by now, the answer is
    // Conflict, `found` is empty, and nothing is removed.
    enum class DiscardConsent : std::uint8_t { Safe, AcceptUnreadable };
    Status discard(OperationId operation, DiscardConsent consent = DiscardConsent::Safe, std::vector<BackupFinding>* found = nullptr,
                   std::stop_token cancel = {}, std::optional<quint32> copies = {}, std::optional<quint32> openCopies = {});
    Status dismiss(OperationId operation);    // terminal or reconciled only; Conflict while a backup is held or an Unknown item has a preimage; pruning also skips any Unknown item
private:
    OperationJournal();
    struct Private;
    std::unique_ptr<Private> d;
};
class Operation {
public:
    ~Operation();                   // without a terminal state the record stays Interrupted
    Operation(Operation&&) noexcept;
    Operation& operator=(Operation&&) noexcept;
    OperationId id() const;
    // Append up to kMaxIntentBatch intents and fsync. Mutate only items whose intent returned Ok.
    Status recordIntents(const std::vector<ItemIntent>& intents);
    QString preimagePathFor(quint32 index) const;
    // For every SidecarWrite and LosslessTransform, new sidecars too: after recordIntents, when the new content is complete and synced
    // at partialPath, and before the item touches its original. Copies the source, if there is one, to the intent's preimagePath, syncs
    // it, and records its checksum and that of the new content. Only content with that checksum is ever taken for this item's result.
    // LimitExceeded when the copy can't fit after pruning; without Ok the item must not run.
    Status sealPreimage(quint32 index);
    // For an in-place write that replaced a file, before recordOutcomes: removes what the replace left at backupPath, but only when it
    // has exactly the content that sealPreimage copied. Another program may have saved the file since then, and that version is the
    // one held now: Conflict, or Busy when it can't be told. The file then stays, and recordOutcomes records it as held.
    Status removeBackup(quint32 index);
    // Append outcomes; fsync at the end of each batch and on state changes. A failed replace is recorded before its partial is removed.
    // Looks at the item's held names: a file left there is recorded as held, and as OriginalDisplaced when its own name is empty and
    // the item isn't Done.
    Status recordOutcomes(const std::vector<ItemOutcome>& outcomes);
    Status setState(State state);   // Paused, Running, Cancelled, Completed or Failed; terminal states are final
private:
    friend class OperationJournal;
    Operation();
    struct Private;
    std::unique_ptr<Private> d;
};
}
