#pragma once
// Private parts of the operation journal (docs/contracts/OPERATION-JOURNAL.md), shared by operation_journal*.cpp and its
// tests. Nothing else includes this file or parses a .gjl file.
//  * operation_journal_format.cpp    records, the scanner, the append-only log, the test seam
//  * operation_journal.cpp           the directory, locks, bounds, pruning, the public classes
//  * operation_journal_reconcile.cpp what the disk says about an interrupted item, and the actions on a held file
#include "glancelot/operation_journal.hpp"
#include "file_lock.hpp"
#include <QByteArray>
#include <QFile>
#include <QHash>
#include <QJsonObject>
#include <QStringList>
#include <functional>
#include <mutex>

namespace glancelot::journal::detail {
// ---- test seam -------------------------------------------------------------------------------------------------------
// Unset in production. A test's hook may record the call, end the process there, or return true to make the step fail.
enum class Point {
    Append,          // before a write to an operation file; true writes half the bytes and fails, as a full disk does
    Sync,            // before a file is synced to the device; true makes the sync fail
    SyncFolder,      // before the names in a folder are synced; true makes the drive report an error
    IntentsDurable,  // recordIntents is about to return Ok
    PreimageCopied,  // the preimage file is complete and synced, its record is not written yet
    PreimageDurable, // sealPreimage is about to return Ok
    List,            // before the copies in the journal's folder are listed; true makes the listing fail
    CopySize,        // before the size of a listed copy is read; true makes that fail
    Look,            // before a path is examined; true means its folder can't be read (an unplugged drive)
    MoveBack,        // before a held original is moved back; true makes the move fail
    AddName,         // before a file gets a second name; true makes the drive have no second names
    MoveBackLinked,  // POSIX: the original name exists again, the held name is not unlinked yet
    OutcomeDurable,  // reconcile has recorded outcomes and has not removed the preimages it no longer needs
    MakeRoom,        // the whole journal is about to be measured
    AskOwners,       // all records were read, and now each one that runs is asked whether its window is still there
    Scan,            // a record is about to be read from start to end
    Compare,         // part of a held file was read, to compare it before it is removed
    ReadPart,        // items or trashBackup is about to open a record to read a few of its lines, not all of it as for Scan
};
using Hook = std::function<bool(Point point, const QString& path)>;
void setHookForTesting(Hook hook);
bool hook(Point point, const QString& path);
struct Limits { qint64 operationBytes{kMaxOperationFileBytes}, journalBytes{kMaxJournalBytes}; int retained{kMaxRetainedOperations}; };
Limits& limits();   // tests lower these before opening a journal
// Sidecar writes have a limit of their own, this many times `retained`. Culling makes one for each key press, a thousand in an evening,
// and they must not push the copies, moves and deletions out of the history.
inline constexpr int kSidecarWritesPerOther = 5;

inline constexpr qint64 kMaxLineBytes = 4 << 20;   // eight 32767-character paths, escaped

// ---- records ---------------------------------------------------------------------------------------------------------
QByteArray sealLine(const QJsonObject& record);                     // compact JSON, crc and '\n'
bool openLine(QByteArrayView line, QJsonObject* record);            // false when the crc or the JSON is wrong
QByteArray headerLine(quint64 id, const OperationHeader& header, qint64 now);
// Where the folder is that the item changes. It is extra to the contract's fields: a target that doesn't exist yet has no identity to
// recognise its volume by, and another card may be at the same path later. Except on Windows, a volume can have another number after it
// was mounted again, so the folder where it was mounted is recorded too, and that of the source.
struct Where { quint64 volume{}; QString mount, sourceMount; };     // 0 and empty when unknown
QByteArray intentLine(const ItemIntent& intent, const Where& where = {});
QString mountPoint(const QString& folder);                          // of a folder that is there; empty on Windows
// `result` is the checksum of the new content. `sha256` is empty for a new sidecar, which has no earlier content.
QByteArray preimageLine(quint32 index, const QByteArray& sha256, qint64 bytes, const QByteArray& result);
// `held` is the BackupState of an original still at backupPath or replacedPath. It is extra to the contract's fields, so that
// list() and pruning know about held files without touching the user's drives.
// `final` marks an Unknown that no later start may judge again: what is on the disk by then proves nothing about the original.
QByteArray outcomeLine(const ItemOutcome& outcome, std::optional<BackupState> held, qint64 now, bool final = false);
// `waiting` stands for the items that couldn't be read at the last start, so that they are reported once; empty when there are none.
QByteArray stateLine(std::optional<State> state, bool reconciled, qint64 now, const std::optional<QString>& waiting = {});
QByteArray reserveLine(qint64 bytes, qint64 now);   // what a running operation may use for preimages; others count it as used
QJsonObject headerJson(const OperationHeader& header);
bool readHeader(const QJsonObject& record, OperationHeader* header);
bool readIntent(const QJsonObject& record, ItemIntent* intent, Where* where = nullptr);
inline bool inPlace(Kind kind) { return kind == Kind::SidecarWrite || kind == Kind::LosslessTransform; }
// Why these paths can't be recorded, or null. It is what reconcile relies on after a crash. The same rules hold when a record is read:
// one that breaks them is damaged, whatever its checksums say. `record` is the operation's file. Doesn't look at the disk.
const char* intentProblem(const ItemIntent& intent, const OperationHeader& header, const QString& record);
bool inside(const QString& folder, const QString& path);    // whether `path` is somewhere below `folder`, by name. Both are clean
bool readOutcome(const QJsonObject& record, ItemOutcome* outcome, std::optional<BackupState>* held);

struct ItemState {                  // one item without its strings; the records are read again at these offsets
    quint32 index{};
    qint64 intentAt{-1}, preimageAt{-1}, outcomeAt{-1};
    Outcome outcome{Outcome::Unknown};   // Unknown until an outcome is recorded
    std::uint32_t undo{};
    std::optional<BackupState> held;
    bool final{};
    bool holdsOriginal() const { return held || outcome == Outcome::OriginalDisplaced; }
};
enum class Health {
    Good,
    Empty,      // no complete header: begin() never returned, so nothing was changed under this record
    Corrupt,    // a bad record before the last line; never acted on
    Future,     // a newer version wrote it; read-only
    Unreadable, // it is there, but can't be opened or read now. That says nothing about the record
    Missing
};
struct Scan {
    Health health{Health::Missing};
    OperationHeader header;
    State state{State::Open};       // the last recorded state; whether it was interrupted depends on the lock
    bool reconciled{};
    qint64 createdMs{}, updatedMs{}, goodBytes{}, fileBytes{};
    quint64 revision{};             // the number of good records
    qint64 reserve{};
    QString waiting;
    std::vector<ItemState> items;   // by index
    quint32 unresolved() const;     // items with an intent and no known result
};
bool terminal(State state);
// `known` is an earlier scan of the same record: records only grow, so only what was added since is read.
Scan scanFile(const QString& path, const Scan* known = nullptr);
bool readRecordAt(QFile& file, qint64 offset, QJsonObject* record);

// ---- files -----------------------------------------------------------------------------------------------------------
bool syncFile(QFile& file);
enum class Synced { Yes, CannotTell, No };   // CannotTell: there is no such command here. No error was reported
// POSIX: makes a new name durable. Windows: nothing to do. `reported` is set when the drive reported an error, and not when the folder
// couldn't be opened.
Synced syncFolder(const QString& folder, bool* reported = nullptr);
// The append-only operation file. A failed write is cut off again, so it can't become damage in the middle of the file; when
// that isn't certain, or a sync failed, the log takes nothing more and the operation ends as interrupted.
class Log {
public:
    bool create(const QString& path);
    bool open(const QString& path, qint64 goodBytes);   // cuts off a torn last line
    Status append(const QByteArray& lines, bool sync = true);   // written and synced; without `sync`, the next one that syncs covers it
    void close() { file_.close(); }                     // until the next append. Only while the operation's lock is held
    qint64 size() const { return size_; }
private:
    bool openFile();
    QFile file_;
    qint64 size_{};
    bool broken_{true};
};

// ---- the directory ---------------------------------------------------------------------------------------------------
class Core {
public:
    QString dir;
    TrashBackend* trash{};
    std::unique_ptr<TrashBackend> platformTrash;

    QString operationPath(quint64 id) const;
    QString lockPath(quint64 id) const;
    QString preimagePath(quint64 id, quint32 index) const;
    std::vector<quint64> ids() const;
    // Every operation lock is taken while journal.lock is held, so a free lock always means "no owner". journal.lock is held only for
    // a listing and small writes: other windows and list() wait for it. Records are read, and files deleted, without it.
    bool lockJournal(FileLock& lock, int timeoutMs, Status* status) const;
    bool ownerGone(quint64 id) const;                   // needs journal.lock
    std::unique_ptr<FileLock> own(quint64 id, Status* status) const;     // the operation's lock, when no window runs it
    struct Preimage { qint64 index{}, bytes{}; };       // index -1 for a name that can't be read
    using Preimages = QHash<quint64, std::vector<Preimage>>;
    // On the disk, by operation. `whole` is false when the folder couldn't be listed to its end: then there may be more.
    Preimages preimages(std::optional<quint64> only = {}, bool* whole = nullptr) const;
    // One listing of the journal's folder, with the size and time of each record. They may be older than what entry() sees: Windows
    // keeps them for a file that another program has open, so they say nothing about a record that is still being written.
    struct Folder {
        struct Record { quint64 id{}; qint64 bytes{-1}, stamp{-1}; };
        std::vector<Record> records;
        Preimages preimages;
        bool whole{};
    };
    Folder folder() const;
    // Whether the item with this copy has no clear result, or can't be read: such a copy may be the last one.
    static bool openItem(const Scan& scan, qint64 index);
    // A preimage no intent names: the end of the record is lost. Needs a free operation lock.
    static bool cutShort(const Scan& scan, const std::vector<Preimage>& kept);
    struct Entry { OperationSummary summary; Health health{Health::Good}; quint32 unresolved{}; qint64 fileBytes{}, stamp{}, reserve{};
                   std::shared_ptr<const Scan> scan;        // only while it needs attention or runs
                   bool sure{}; };                          // as in lastScan
    Entry entry(quint64 id);                            // from the index when the file hasn't changed since
    std::optional<Entry> known(quint64 id, qint64 bytes, qint64 stamp);     // from the index, while the file has this size and time
    // Prunes the oldest prunable operations until at most `retained` are left, sidecar writes counted apart, and `need` more bytes fit,
    // for which sidecar writes go before all others. Calls `commit` under journal.lock with what is free beyond `need`.
    // LimitExceeded when they don't fit without deleting something still needed.
    // Sidecar writes that run have their place among the retained ones already, and so has the one that `commit` starts with
    // `startsSidecarWrite`. So nothing has to be measured when one ends, also when several windows write at once.
    Status withRoom(qint64 need, int timeoutMs, const std::function<Status(qint64 spare)>& commit, bool startsSidecarWrite = false);
    // The only place that deletes a record. It decides from the operation file itself. `owner` is the operation's lock.
    enum class Why { Prune, Dismiss, Discard };
    bool remove(quint64 id, std::unique_ptr<FileLock> owner, Why why);
    // `kept`: its copies, from a whole listing that was made while nobody could run the operation. Without them it lists the folder.
    bool mayRemove(quint64 id, const Scan& scan, Why why, const std::vector<Preimage>* kept = nullptr) const;
    void saveIndex();                                   // needs journal.lock
    static qint64 estimate(const OperationHeader& header);
    static OperationSummary summarize(quint64 id, const Scan& scan);

    std::mutex mutex;                                   // guards what follows; never held while a file is read
    QHash<quint64, Entry> index;
    bool indexLoaded{};
    int indexStale{};
    std::shared_ptr<const Scan> scanned(quint64 id);    // the last scan while the record is the same. For reading only
    // So that paging doesn't read the file for every page. `sure`: a later change would have another time, because the last one was over
    // when this was read.
    struct { quint64 id{}; qint64 stamp{-1}; std::shared_ptr<const Scan> scan; bool sure{}; } lastScan;
private:
    Folder listFolder(std::optional<quint64> only, bool records) const;
    void loadIndex();                                   // needs the mutex
};
// Exclusive use of one operation whose owner is gone. Its torn last line is cut off.
struct Claim {
    Status status;
    std::unique_ptr<FileLock> lock;
    Scan scan;
    Log log;
    MutationTarget at{};                        // the record right before it was read, and its copies. Only while a KnownRecord lives
    std::vector<Core::Preimage> kept{};
    explicit operator bool() const { return status.code == Code::Ok; }
};
// What trashBackup knows of the record that it read or added to last. It lives on the stack of a worker that sends many files of one
// record to the trash, and serves that thread only: reading all of a record for each of its files takes longer with the square of their
// number. It is used only while the record is the same file, with the same size, time and last line. Otherwise all of it is read again.
// Nothing is left of it after an error of the record or its lock. That the trash refuses a file says nothing about the record.
class KnownRecord {
public:
    KnownRecord();
    ~KnownRecord();
    KnownRecord(const KnownRecord&) = delete;
    KnownRecord& operator=(const KnownRecord&) = delete;
    static KnownRecord* here();                                 // the one of this thread, or null
    bool isStill(const Core& core, quint64 id) const;           // for a change, ask while the operation's lock is held
    bool copyIsStill(quint32 index) const;                      // the kept copy of this item is as it was listed, or there is none as before
    // Both with the operation's lock held, and both keep nothing when the record isn't exactly what is expected. The entry that was added
    // isn't read back at once. Whoever needs the record next asks isStill() first, which compares the end of the file with this entry.
    void wasRead(const Core& core, quint64 id, const Claim& claim);
    void wasAdded(const Core& core, quint64 id, const Claim& claim, const QByteArray& entry);     // once the log is closed
    void forget() { scan_.reset(); added_ = false; }
    // Of a record that isStill(), with what was added. Null when the file doesn't end right after that.
    std::shared_ptr<const Scan> scan() const;                   // keeps nothing, so that it can be asked without the lock, for a look
    bool read();                                                // the same with the lock held, for a change, and keeps it
    const std::vector<Core::Preimage>& kept() const { return kept_; }
    const MutationTarget& at() const { return at_; }
private:
    const Core* core_{};
    quint64 id_{};
    MutationTarget at_;
    QByteArray last_;                                           // the last line, with its end
    std::shared_ptr<const Scan> scan_;                          // null: nothing is known
    bool added_{};                                              // scan_ is the one from before the last line, which was added here
    std::vector<Core::Preimage> kept_;
};
// The same file with the same size and time. False when its drive has no file numbers.
bool sameFile(const MutationTarget& a, const MutationTarget& b);
// `listed` and `folder`: what an earlier listing says about it. It is believed only for a finished record that hasn't changed since.
// `item`: for trashBackup only, the item it is about. Then this thread's KnownRecord is used, if there is one.
std::unique_ptr<Claim> claim(const Core& core, quint64 id, const Core::Folder::Record* listed = nullptr, const Core::Folder* folder = nullptr,
                             std::optional<quint32> item = {});
// Files that only this record points to, of the items it can't show to be finished: at a held name, or a partial copy whose source
// isn't proven untouched. Reads on past damage. Looks at the user's drives.
// own: the path is the item's own, not a hidden one. otherDrive: BackupFinding::otherDrive.
struct HeldName { quint32 index{}; QString original, path; bool partial{}, own{}, otherDrive{}; };
struct HeldNames {
    bool foreign{};                     // a line breaks the path rules, so no file of this record is touched
    std::vector<HeldName> found;
    std::optional<HeldName> away;       // the first one whose folder can't be read now, or else an item's own name there
    QStringList harmless;               // partials that are there and hold nothing of value
    bool lost{};                        // part of the record can't be read, so it may have named more
    bool unreadable{};                  // the record or the journal's folder can't be read now, so nothing above means anything
    bool renumbered{};                  // a volume has another number than was recorded, so a check can't settle its items
    quint32 copies{}, openCopies{};     // the preimages on the disk, and those of items without a clear result
};
HeldNames heldNames(const Core& core, quint64 id, const Scan& scan, std::stop_token cancel = {}, const Core::Preimages* listed = nullptr);
BackupFinding damagedFinding(quint64 id, const HeldName& name, bool away);
const Core::Preimages* listed(const OperationJournal::Listing* listing);    // null without a whole one
// Files under a name that only Glancelot gives, in the folders the record can still name, that no other record mentions.
// `away`: a folder that couldn't be searched because its drive isn't there, has another number, or can't be read now.
std::vector<HeldName> unclaimedFiles(const Core& core, quint64 id, const Scan& scan, const QStringList& harmless, std::size_t max, std::optional<HeldName>* away, std::stop_token cancel = {});
// Of these files, the ones that no record in this journal folder mentions. None at all when any record can't be read whole, because
// it might mention one of them. Reads every record, so it is for the rare case that there is something to ask about.
QStringList unnamedFiles(const QString& journalDirectory, const QStringList& files, const std::stop_token& stop = {});
// Of an operation that no journal could hold, as opposed to a journal without room.
inline constexpr const char* kTooLarge = "the operation is too large to record";
// Removes `path` when its content has this checksum, and nothing else: Conflict for other content, Busy when it can't be told.
Status removeIfContent(const QString& path, const QByteArray& sha256);
// While it lives, the file at `path` can be deleted and no other program can open it in a way that prevents that. Windows only:
// elsewhere an open file can always be unlinked.
class Deletable {
public:
    explicit Deletable(const QString& path);
    ~Deletable();
    Deletable(const Deletable&) = delete;
    Deletable& operator=(const Deletable&) = delete;
    explicit operator bool() const { return ok_; }
private:
    [[maybe_unused]] void* handle_{};
    bool ok_{true};
};
QString hex(quint64 value);
// SHA-256 of a whole file, read in chunks. Empty when it can't be read or `cancel` is requested.
std::optional<QByteArray> hashFile(const QString& path, std::stop_token cancel);

enum class Seen { Present, Absent, Unreachable };
struct Look { Seen seen{Seen::Unreachable}; MutationTarget now; };
// What is at `path`, links not followed. Absent needs proof: a folder above it opened, on the volume the snapshot recorded
// (`volume`, 0 when unknown). Anything else is Unreachable, because an unplugged drive also answers "not found".
Look look(const QString& path, quint64 volume = 0);
// The volume a folder's entries live on, links followed.
Seen folderVolume(const QString& path, quint64* volume);
// Same item: the file index where the volume has one, otherwise size and modified. A folder with no index proves nothing,
// unless `folderByKind`.
bool matches(const TargetSnapshot& recorded, const MutationTarget& now, bool folderByKind = false);
}
namespace glancelot::journal {
struct OperationJournal::Private { std::shared_ptr<detail::Core> core; };
}
