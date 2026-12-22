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
    IntentsDurable,  // recordIntents is about to return Ok
    PreimageCopied,  // the preimage file is complete and synced, its record is not written yet
    PreimageDurable, // sealPreimage is about to return Ok
    Look,            // before a path is examined; true means its folder can't be read (an unplugged drive)
    MoveBack,        // before a held original is moved back; true makes the move fail
    MoveBackLinked,  // POSIX: the original name exists again, the held name is not unlinked yet
    OutcomeDurable,  // reconcile has recorded outcomes and has not removed the preimages it no longer needs
    MakeRoom,        // the whole journal is about to be measured
    Scan,            // a record is about to be read from start to end
};
using Hook = std::function<bool(Point point, const QString& path)>;
void setHookForTesting(Hook hook);
bool hook(Point point, const QString& path);
struct Limits { qint64 operationBytes{kMaxOperationFileBytes}, journalBytes{kMaxJournalBytes}; int retained{kMaxRetainedOperations}; };
Limits& limits();   // tests lower these before opening a journal

// ---- records ---------------------------------------------------------------------------------------------------------
QByteArray sealLine(const QJsonObject& record);                     // compact JSON, crc and '\n'
bool openLine(QByteArrayView line, QJsonObject* record);            // false when the crc or the JSON is wrong
QByteArray headerLine(quint64 id, const OperationHeader& header, qint64 now);
// `folderVolume` is the volume of the folder the item changes, 0 when unknown. It is extra to the contract's fields: a target that
// doesn't exist yet has no identity to recognise its volume by, and another card may be at the same path later.
QByteArray intentLine(const ItemIntent& intent, quint64 folderVolume = 0);
QByteArray preimageLine(quint32 index, const QByteArray& sha256, qint64 bytes);
// `held` is the BackupState of an original still at backupPath or replacedPath. It is extra to the contract's fields, so that
// list() and pruning know about held files without touching the user's drives.
// `final` marks an Unknown that no later start may judge again: what is on the disk by then proves nothing about the original.
QByteArray outcomeLine(const ItemOutcome& outcome, std::optional<BackupState> held, qint64 now, bool final = false);
QByteArray stateLine(std::optional<State> state, bool reconciled, qint64 now);
QByteArray reserveLine(qint64 bytes, qint64 now);   // what a running operation may use for preimages; others count it as used
QJsonObject headerJson(const OperationHeader& header);
bool readHeader(const QJsonObject& record, OperationHeader* header);
bool readIntent(const QJsonObject& record, ItemIntent* intent, quint64* folderVolume = nullptr);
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
    std::vector<ItemState> items;   // by index
    quint32 unresolved() const;     // items with an intent and no known result
};
bool terminal(State state);
Scan scanFile(const QString& path);
bool readRecordAt(QFile& file, qint64 offset, QJsonObject* record);

// ---- files -----------------------------------------------------------------------------------------------------------
bool syncFile(QFile& file);
void syncFolder(const QString& folder);     // POSIX: makes a new name durable. Windows: nothing to do
// The append-only operation file. A failed write is cut off again, so it can't become damage in the middle of the file; when
// that isn't certain, or a sync failed, the log takes nothing more and the operation ends as interrupted.
class Log {
public:
    bool create(const QString& path);
    bool open(const QString& path, qint64 goodBytes);   // cuts off a torn last line
    Status append(const QByteArray& lines);             // written and synced
    qint64 size() const { return size_; }
private:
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
    // Every operation lock is taken while journal.lock is held, so a free lock always means "no owner".
    bool lockJournal(FileLock& lock, int timeoutMs, Status* status) const;
    bool ownerGone(quint64 id) const;                   // needs journal.lock
    // The items that have a preimage on the disk; -1 for a name that can't be read.
    std::vector<qint64> preimagesOf(quint64 id) const;
    bool cutShort(quint64 id, const Scan& scan) const;  // a preimage no intent names: the end of the record is lost. Needs a free operation lock
    struct Entry { OperationSummary summary; Health health{Health::Good}; quint32 unresolved{}; qint64 fileBytes{}, stamp{}, reserve{}; };
    Entry entry(quint64 id);                            // from the index when the file hasn't changed since
    // Prunes the oldest prunable operations until at most `retained` are left and `need` more bytes fit. False when they don't fit
    // without deleting something that is still needed. `spare` is what is free beyond `need`. Needs journal.lock.
    bool makeRoom(qint64 need, qint64* spare = nullptr);
    // The only place that deletes a record. It decides from the operation file itself. Needs journal.lock and a free operation lock.
    enum class Why { Prune, Dismiss };
    bool remove(quint64 id, Why why);
    bool mayRemove(quint64 id, const Scan& scan, Why why) const;
    void saveIndex();
    static qint64 estimate(const OperationHeader& header);
    static OperationSummary summarize(quint64 id, const Scan& scan);

    std::mutex mutex;                                   // guards what follows
    QHash<quint64, Entry> index;
    bool indexLoaded{};
    int indexStale{};
    struct { quint64 id{}; qint64 stamp{-1}; Scan scan; } lastScan;   // so that paging doesn't read the file for every page
private:
    void loadIndex();
};
// Exclusive use of one operation whose owner is gone. Its torn last line is cut off.
struct Claim {
    Status status;
    std::unique_ptr<FileLock> lock;
    Scan scan;
    Log log;
    explicit operator bool() const { return status.code == Code::Ok; }
};
std::unique_ptr<Claim> claim(const Core& core, quint64 id);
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
