#pragma once
// B2-SLIM-B: how the file services record their work in the operation journal. Private to src/app and its tests.
// The services see only the two small interfaces below, so a target that compiles a service doesn't need the journal's sources.
// Nothing is recorded until a journal is installed; tests that don't install one never write to a journal.
#include "glancelot/operation_journal.hpp"
#include "../core/read_target.hpp"
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"
#include <QCoreApplication>
#include <QStringList>
#include <QVariantMap>
#include <atomic>
#include <algorithm>
#include <memory>
#include <mutex>
#include <stop_token>
#include <utility>
#include <vector>

namespace glancelot::journal::detail { class KnownRecord; }
namespace glancelot::mutation_journal {
struct Record {
    virtual ~Record() = default;
    virtual journal::Status intents(const std::vector<journal::ItemIntent>& batch) = 0;
    virtual journal::Status outcomes(const std::vector<journal::ItemOutcome>& batch) = 0;
    virtual journal::Status finish(journal::State state) = 0;

    // For in-place writes (SidecarWrite, LosslessTransform), in the contract's order: the path for ItemIntent::preimagePath, intents(),
    // the new content written and synced at partialPath, seal(), replaceInPlace(), outcomes(). A record that can't seal refuses all of
    // it, so nothing is ever replaced without its earlier content being kept.
    virtual QString preimagePathFor([[maybe_unused]] quint32 index) const { return {}; }
    virtual journal::Status seal([[maybe_unused]] quint32 index) { return {journal::Code::Unwritable, cannotSeal()}; }
    // The free function below, for this record. False, with nothing touched, unless seal(intent.index) returned Ok since the last
    // intents(), the item has no outcome yet, and `intent` names the same files as the recorded one. One seal allows one call.
    // After a request of `stop` it waits for no other program any more. Together the files that a record replaces wait five times
    // patienceMs. A new file waits patienceMs of its own, also after that request.
    virtual bool replaceInPlace([[maybe_unused]] const journal::ItemIntent& intent, QString* error, bool* originalDisplaced,
                                [[maybe_unused]] const std::stop_token& stop = {}) {
        if (originalDisplaced) *originalDisplaced = false;
        if (error) *error = cannotSeal();
        return false;
    }
    // After a replaceInPlace() that returned true with a text, and before outcomes(): removes what the replace moved aside. Only for a file
    // that the caller itself wrote, that the drive never confirmed, and for which an earlier one is kept. Operation::removeBackup with its
    // proof, so another program's version stays (Conflict). It waits for other programs as replaceInPlace does, within the same limits.
    virtual journal::Status removeHeld([[maybe_unused]] const journal::ItemIntent& intent, [[maybe_unused]] const std::stop_token& stop = {}) {
        return {journal::Code::Unwritable, cannotSeal()};
    }
    // OperationJournal::releaseBackup, once a later write of the same sidecar was saved with content of this checksum (hex). It is here and
    // not in Journal because a write that needs it has a record.
    virtual journal::Status release([[maybe_unused]] journal::OperationId operation, [[maybe_unused]] quint32 index, [[maybe_unused]] const QByteArray& sha256) {
        return {journal::Code::Unwritable, cannotSeal()};
    }
    virtual journal::OperationId id() const { return {}; }
    static QString cannotSeal() { return QStringLiteral("this record can't keep the earlier content of a file"); }
};
struct Journal {
    virtual ~Journal() = default;
    virtual journal::Status probe() = 0;
    virtual std::unique_ptr<Record> begin(const journal::OperationHeader& header, journal::Status* status) = 0;
    // What to tell the user about a refusal, for the notice to say what helps: "journal-full", "too-large", "disk-full", or "folder"
    // when the journal's folder can't be written.
    virtual QString reason(const journal::Status& refusal) const = 0;
    // Of these old temporary copies, the ones that surely no record names. None while any record can't be read, or without a usable journal.
    // The answer comes from the records on the disk, so the function owns all it needs and works after the journal is gone.
    virtual copy_safety::Unnamed unnamedNow() const = 0;
};
// The real journal behind the interface (mutation_journal.cpp, which needs the journal's sources). Null, when its folder can't be used,
// gives one that records nothing, so that the services say so.
std::shared_ptr<Journal> adapt(std::shared_ptr<journal::OperationJournal> journal, const QString& directory);

namespace detail {
struct Slot { std::mutex mutex; std::shared_ptr<Journal> journal; };
inline Slot& slot() { static Slot value; return value; }
// With less than this many bytes free, a record that can't be written means a full disk. Tests raise it.
inline std::atomic<qint64> leastRoom{1 << 20};
}
// One journal per process. A running operation keeps the one it began with.
inline void install(std::shared_ptr<Journal> journal) {
    detail::Slot& slot = detail::slot();
    const std::lock_guard lock(slot.mutex);
    slot.journal = std::move(journal);
}
inline std::shared_ptr<Journal> installed() {
    detail::Slot& slot = detail::slot();
    const std::lock_guard lock(slot.mutex);
    return slot.journal;
}
// For a confirmation: why this change can't be recorded, as Journal::reason names it. Worker only. Empty when it can, and when no
// journal is installed at all.
inline QString cannotRecord() {
    const auto journal = installed();
    const journal::Status status = journal ? journal->probe() : journal::Status{journal::Code::Ok, {}};
    return status.code == journal::Code::Ok ? QString() : journal->reason(status);
}
// The sweep needs the journal: this is the answer without one.
inline copy_safety::Unnamed noneUnnamed() { return [](const QStringList&, const std::stop_token&) { return QStringList(); }; }
// For the sweep of old temporary copies (copy_safety): one that a record names isn't a leftover, reconcile takes care of it.
inline copy_safety::Unnamed unnamedNow() {
    const auto journal = installed();
    return journal ? journal->unnamedNow() : noneUnnamed();
}

// For a worker that sends many files of one record to the trash, for as long as it does that: OperationJournal::trashBackup on this
// thread then reads the whole record only when it is another one than after the file before. One at a time on a thread.
class ManyOfARecord {
public:
    ManyOfARecord();
    ~ManyOfARecord();
    ManyOfARecord(const ManyOfARecord&) = delete;
    ManyOfARecord& operator=(const ManyOfARecord&) = delete;
private:
    const std::unique_ptr<journal::detail::KnownRecord> known_;
};

// The notice of the B2-slim decision (line 5), word for word.
inline QString unrecordedNotice() {
    return QCoreApplication::translate("Journal", "Glancelot can't record this change, so it can't check it after a crash.");
}
// The notice with the reason, as Journal::reason names it, and what helps. It is also shown while the change runs, so it never says
// "try again".
inline QString unrecordedText(const QString& why) {
    QString help;
    if (why == QLatin1String("disk-full"))
        help = QCoreApplication::translate("Journal", "The drive with Glancelot's settings is full. Free up some space on it.");
    else if (why == QLatin1String("journal-full"))
        help = QCoreApplication::translate("Journal", "Its list of interrupted changes is full. The command “Show files kept after an interruption” shows what you can clear.");
    else if (why == QLatin1String("too-large"))
        help = QCoreApplication::translate("Journal", "There are too many items for one step. Fewer items at a time can be recorded.");
    else if (why == QLatin1String("folder"))
        help = QCoreApplication::translate("Journal", "The folder with Glancelot's settings can't be written to. Check that its drive is connected and that you may write to it.");
    return help.isEmpty() ? unrecordedNotice() : unrecordedNotice() + QLatin1Char(' ') + help;
}
// Puts what cannotRecord said into a plan's summary or a result: "unrecorded", "unrecordedReason" for comparing, and "unrecordedText"
// for showing. Nothing for an empty reason.
inline void markUnrecorded(QVariantMap& summary, const QString& why) {
    if (why.isEmpty()) return;
    summary.insert(QStringLiteral("unrecorded"), true);
    summary.insert(QStringLiteral("unrecordedReason"), why);
    summary.insert(QStringLiteral("unrecordedText"), unrecordedText(why));
}
// Why the rest of an operation didn't run after its journal stopped working partway.
inline QString stoppedText() {
    return QCoreApplication::translate("Journal", "Stopped, because Glancelot could no longer record the change.");
}
// What one path adds to OperationHeader::totalPathBytes.
inline quint64 pathBytes(const QString& path) { return quint64(path.toUtf8().size()); }

inline journal::TargetSnapshot snapshotOf(const MutationTarget& target) {
    return {assets::detail::displayPath(target.path), target.kind, target.link, target.identity, qint64(target.bytes), target.modified};
}
// Whether `file` is still what a snapshot says, by its kind, identity, size and time. Reads no content.
inline bool isStill(const journal::TargetSnapshot& file) {
    std::error_code error;
    const auto now = glancelot::detail::readTarget(assets::detail::nativePath(file.path), error); // also at a very long path
    return now && now->kind == file.kind && now->link == file.link && now->identity == file.identity && qint64(now->bytes) == file.bytes && now->modified == file.modified;
}

// The replace step of an in-place write, after sealPreimage (contract, protocol step 7). What the replace moved aside goes only after
// the replace succeeded: after a failure, the held file may be the only copy of the original, whatever has its name by then.
// Without a backup name the target is a new file: when something has its name by now, this fails and nothing is replaced.
// Record the item's outcome next, whatever this returns. True with a text in `error`: the new content is in place, but it can't
// count as saved: the drive reported an error, now or before for that folder, or nobody could ask. What was moved aside stays then. Don't
// record that as Done. Without a backup name nothing is moved aside, and only an error that is reported now gives a text.
// Another program, such as a virus scanner, may have a file open for a moment. This waits for it, also for the new copy, `patience`
// milliseconds at most, which it counts down (copy_safety::patienceMs without it), and only while the target is the file that was
// sealed. After success, a file at the backup name is one that couldn't be removed: another program's version, or the original that is
// still in use. Its content tells which.
bool replaceInPlace(journal::Operation& operation, const journal::ItemIntent& intent, QString* error = nullptr, bool* originalDisplaced = nullptr,
                    const std::stop_token& stop = {}, int* patience = nullptr);

// One operation as a service records it. Worker thread only. The order is the contract's: intents are durable before their items
// run, and outcomes follow, at the latest with the next batch.
class Recording {
public:
    enum class Begin { Recorded, NoJournal, Failed };
    struct Item { std::size_t record{}; quint32 index{}; };

    ~Recording() { finish(journal::State::Cancelled); }
    Begin begin(const journal::OperationHeader& header) {
        journal_ = installed();
        if (!journal_) return Begin::NoJournal;
        header_ = header;
        return open(header.itemCount) ? Begin::Recorded : Begin::Failed;
    }
    // Whether this operation is being recorded. Once it is, nothing may run without an intent.
    bool on() const { return !records_.empty(); }
    // Why begin failed, as Journal::reason names it.
    const QString& why() const { return why_; }
    // The journal stopped working partway. Nothing more may run.
    bool broken() const { return broken_; }

    // Makes the intents durable and numbers them. False: none of them may run. More items than announced (files that appeared in a
    // folder meanwhile, or a second attempt under another name) continue in a further record.
    bool plan(std::vector<journal::ItemIntent>& batch, std::vector<Item>& items) {
        items.clear();
        if (!on() || broken_) return false;
        if (!flush()) { broken_ = true; return false; }
        for (std::size_t from = 0; from < batch.size();) {
            if (records_.back().next >= records_.back().capacity && !open(quint32((std::max)(batch.size() - from, journal::kMaxIntentBatch)))) { broken_ = true; return false; }
            Open& record = records_.back();
            const std::size_t count = (std::min)({batch.size() - from, std::size_t(record.capacity - record.next), journal::kMaxIntentBatch});
            std::vector<journal::ItemIntent> part(batch.begin() + std::ptrdiff_t(from), batch.begin() + std::ptrdiff_t(from + count));
            for (journal::ItemIntent& intent : part) intent.index = record.next++;
            if (record.record->intents(part).code != journal::Code::Ok) { broken_ = true; return false; }
            for (const journal::ItemIntent& intent : part) { items.push_back({records_.size() - 1, intent.index}); record.open.push_back(intent.index); }
            from += count;
        }
        return true;
    }
    // Kept until the next batch, or the end. An item that ran and changed nothing on the disk is written at once: from the disk alone, a name that
    // another program took could later look like our own result.
    void outcome(const Item& item, journal::ItemOutcome outcome) {
        Open& record = records_.at(item.record);
        if (std::erase(record.open, item.index) == 0) return;
        const bool now = outcome.outcome != journal::Outcome::Done && outcome.outcome != journal::Outcome::Cancelled;
        outcome.index = item.index;
        record.outcomes.push_back(std::move(outcome));
        if (now) flush();
    }
    // Items that were recorded and never ran are recorded as cancelled, with `why`. A record that misses an outcome isn't finished: it stays
    // interrupted, so that the next start finds out from the disk what happened.
    void finish(journal::State state, const QString& why = {}) {
        if (broken_) state = journal::State::Failed;
        for (Open& record : records_)
            for (const quint32 index : std::exchange(record.open, {})) record.outcomes.push_back({index, journal::Outcome::Cancelled, {}, {}, {}, 0, why});
        flush();
        for (Open& record : records_) if (!record.lost) record.record->finish(state);
        records_.clear();
    }

private:
    struct Open {
        std::unique_ptr<Record> record;
        quint32 next{}, capacity{};
        std::vector<quint32> open{};                    // recorded, with no outcome yet
        std::vector<journal::ItemOutcome> outcomes{};   // not written yet
        bool lost{};                                    // some couldn't be written
    };
    bool open(quint32 capacity) {
        journal::OperationHeader header = header_;
        header.itemCount = capacity;
        if (on()) header.totalPathBytes = 0;            // a further record reserves its room as it grows
        journal::Status status;
        auto record = journal_->begin(header, &status);
        if (!record) { why_ = journal_->reason(status); return false; }
        records_.push_back({std::move(record), 0, capacity});
        return true;
    }
    bool flush() {
        bool written = true;
        for (Open& record : records_) {
            if (!record.outcomes.empty() && record.record->outcomes(std::exchange(record.outcomes, {})).code != journal::Code::Ok) record.lost = true;
            written = written && !record.lost;
        }
        return written;
    }
    std::shared_ptr<Journal> journal_;
    journal::OperationHeader header_;
    std::vector<Open> records_;
    QString why_;
    bool broken_{};
};
}
