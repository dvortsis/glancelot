#include "operation_journal_internal.hpp"
#include "copy_safety.hpp"
#include "platform_trash.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QSaveFile>
#include <algorithm>
#include <atomic>
#include <tuple>

namespace glancelot::journal {
using namespace detail;
namespace {
constexpr int kLockTimeoutMs = 4000;
constexpr qint64 kMaxIndexBytes = 16 << 20;
constexpr qint64 kOutcomeReserve = 1024;        // room kept for the outcome of every item that has an intent
constexpr qsizetype kMaxMessage = 256, kMaxToken = 32767;
qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }
Status okStatus() { return {Code::Ok, {}}; }
Status conflict(const char* detail) { return {Code::Conflict, QString::fromLatin1(detail)}; }
void give(Status* out, Status value) { if (out) *out = std::move(value); }
bool inPlace(Kind kind) { return kind == Kind::SidecarWrite || kind == Kind::LosslessTransform; }
QString folderOf(const QString& path) { return QDir::cleanPath(QFileInfo(path).path()); }
QString nameOf(const QString& path) { return QFileInfo(path).fileName(); }
// Nobody writes to this record any more. That says nothing about whether it may be deleted: see Core::mayRemove.
bool quiet(const OperationSummary& s, quint32 unresolved) {
    return (terminal(s.state) || s.reconciled) && (unresolved == 0 || s.reconciled) && s.heldBackups == 0 && s.displaced == 0;
}
// Finished, with a known result for every item, so its preimages are only undo history. An Unknown item's preimage may be the
// last copy of a file, and its record the only pointer to a held file or a partial.
bool prunable(const OperationSummary& s, quint32 unresolved) { return terminal(s.state) && unresolved == 0 && quiet(s, unresolved); }
struct ByIndex {
    bool operator()(const ItemState& item, qint64 index) const { return item.index < index; }
    bool operator()(qint64 index, const ItemState& item) const { return index < item.index; }
};
const QString kJournalFull = QStringLiteral("the journal is full, and everything in it is still needed");
}

namespace detail {
QString Core::operationPath(quint64 id) const { return dir + QStringLiteral("/op-%1.gjl").arg(hex(id)); }
QString Core::lockPath(quint64 id) const { return dir + QStringLiteral("/op-%1.lock").arg(hex(id)); }
QString Core::preimagePath(quint64 id, quint32 index) const { return dir + QStringLiteral("/pre-%1-%2.bin").arg(hex(id)).arg(index); }
std::vector<quint64> Core::ids() const {
    std::vector<quint64> found;
    QDirIterator it(dir, {QStringLiteral("op-*.gjl")}, QDir::Files | QDir::Hidden);
    while (it.hasNext()) {
        const QString name = QFileInfo(it.next()).completeBaseName();
        bool ok = false;
        const quint64 id = QStringView(name).sliced(3).toULongLong(&ok, 16);
        if (ok && QStringLiteral("op-") + hex(id) == name) found.push_back(id);
    }
    return found;
}
bool Core::lockJournal(FileLock& lock, int timeoutMs, Status* status) const {
    if (lock.acquire(timeoutMs)) return true;
    give(status, lock.contended() ? Status{Code::Busy, QStringLiteral("another window is using the journal")}
                                  : Status{Code::Unwritable, QStringLiteral("the journal folder can't be written")});
    return false;
}
bool Core::ownerGone(quint64 id) const { FileLock probe(lockPath(id)); return probe.acquire(0); }

std::vector<qint64> Core::preimagesOf(quint64 id) const {
    std::vector<qint64> found;
    const QString prefix = QStringLiteral("pre-%1-").arg(hex(id));
    QDirIterator it(dir, {prefix + QStringLiteral("*.bin")}, QDir::Files | QDir::Hidden);
    while (it.hasNext()) {
        bool ok = false;
        const qint64 index = QFileInfo(it.next()).completeBaseName().mid(prefix.size()).toUInt(&ok);
        found.push_back(ok ? index : -1);
    }
    return found;
}
bool Core::cutShort(quint64 id, const Scan& scan) const {
    const auto kept = preimagesOf(id);
    return std::any_of(kept.begin(), kept.end(), [&](qint64 index) { return !std::binary_search(scan.items.begin(), scan.items.end(), index, ByIndex{}); });
}
bool Core::mayRemove(quint64 id, const Scan& scan, Why why) const {
    if (scan.health != Health::Good && scan.health != Health::Empty) return false;
    if (scan.health == Health::Good) {
        const OperationSummary s = summarize(id, scan);
        if (why == Why::Prune ? !prunable(s, scan.unresolved()) : !quiet(s, scan.unresolved())) return false;
    }
    // Asked of the disk, not of the record: the end of a record can be lost, and then it doesn't mention what it kept.
    const auto kept = preimagesOf(id);
    return std::all_of(kept.begin(), kept.end(), [&](qint64 index) {
        const auto item = std::lower_bound(scan.items.begin(), scan.items.end(), index, ByIndex{});
        return item != scan.items.end() && item->index == index && item->outcome != Outcome::Unknown;
    });
}

// Three paths per item can be as long as its path in the plan: the target, the temporary copy and a held name.
qint64 Core::estimate(const OperationHeader& header) {
    const quint64 paths = std::min<quint64>(header.totalPathBytes, quint64(kMaxJournalBytes));
    return 4096 + qint64(header.itemCount) * 900 + qint64(paths) * 3;
}
OperationSummary Core::summarize(quint64 id, const Scan& scan) {
    OperationSummary s;
    s.id = {id}; s.header = scan.header; s.revision = scan.revision; s.createdMs = scan.createdMs; s.updatedMs = scan.updatedMs;
    // Good records of a damaged file still count, but its state is never taken as finished.
    s.state = scan.health == Health::Corrupt ? State::Interrupted : scan.state;
    s.reconciled = scan.health != Health::Corrupt && scan.reconciled;
    bool undoable = true;
    for (const ItemState& item : scan.items) {
        switch (item.outcome) {
        case Outcome::Done: ++s.done; s.undoAvailable |= item.undo; undoable &= item.undo != 0; break;
        case Outcome::Unknown: ++s.unknown; break;
        case Outcome::OriginalDisplaced: ++s.displaced; break;
        case Outcome::Pending: case Outcome::Skipped: case Outcome::Cancelled: break;    // nothing was changed
        default: ++s.failed; break;
        }
        if (item.holdsOriginal()) ++s.heldBackups;
    }
    if (!undoable) s.undoAvailable = 0;
    s.notStarted = scan.header.itemCount - std::min(scan.header.itemCount, s.done + s.failed + s.unknown + s.displaced);
    return s;
}
Core::Entry Core::entry(quint64 id) {
    if (!indexLoaded) loadIndex();
    const QFileInfo info(operationPath(id));
    const qint64 size = info.size(), stamp = info.lastModified().toMSecsSinceEpoch();
    if (const auto known = index.constFind(id); known != index.constEnd() && known->fileBytes == size && known->stamp == stamp) return *known;
    Scan scan = scanFile(operationPath(id));
    if (scan.health == Health::Empty && !preimagesOf(id).empty()) scan.health = Health::Corrupt;
    Entry e{summarize(id, scan), scan.health, scan.unresolved(), size, stamp, scan.reserve};
    index.remove(id);
    // Records only grow, so an unchanged size means an unchanged record. Without this, every measurement reads all interrupted ones.
    if (scan.health == Health::Good) { index.insert(id, e); indexStale += quiet(e.summary, e.unresolved); }
    return e;
}
void Core::loadIndex() {
    indexLoaded = true;
    QFile file(dir + QStringLiteral("/index.json"));
    QJsonObject root;
    if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxIndexBytes || !openLine(file.readAll().trimmed(), &root)
        || root.value("v").toInteger() != kSchemaVersion) return;       // a cache: rebuilt from the operation files
    const QJsonArray rows = root.value("operations").toArray();
    for (const QJsonValue& value : rows) {
        const QJsonObject o = value.toObject();
        Entry e;
        OperationSummary& s = e.summary;
        const qint64 state = o.value("state").toInteger(-1);
        if (!readHeader(o.value("header").toObject(), &s.header) || state < 0 || state > qint64(State::Failed)) continue;
        const auto count = [&o](const char* key) { return quint32(o.value(QLatin1String(key)).toInteger()); };
        s.id = {o.value("id").toString().toULongLong(nullptr, 16)}; s.state = State(state); s.reconciled = o.value("reconciled").toBool();
        s.done = count("done"); s.failed = count("failed"); s.unknown = count("unknown"); s.notStarted = count("notStarted");
        s.undoAvailable = count("undo"); s.revision = quint64(o.value("revision").toInteger());
        s.createdMs = o.value("created").toInteger(); s.updatedMs = o.value("updated").toInteger();
        e.unresolved = s.unknown; e.fileBytes = o.value("bytes").toInteger(); e.stamp = o.value("stamp").toInteger();
        index.insert(s.id.value, e);
    }
}
void Core::saveIndex() {
    QJsonArray rows;
    for (auto it = index.cbegin(); it != index.cend(); ++it) {
        const OperationSummary& s = it->summary;
        if (!quiet(s, it->unresolved)) continue;        // its held files and grants are not in the rows
        rows.append(QJsonObject{{"id", hex(it.key())}, {"header", headerJson(s.header)}, {"state", int(s.state)}, {"reconciled", s.reconciled},
            {"done", qint64(s.done)}, {"failed", qint64(s.failed)}, {"unknown", qint64(s.unknown)}, {"notStarted", qint64(s.notStarted)},
            {"undo", qint64(s.undoAvailable)}, {"revision", qint64(s.revision)}, {"created", s.createdMs}, {"updated", s.updatedMs},
            {"bytes", it->fileBytes}, {"stamp", it->stamp}});
    }
    QSaveFile file(dir + QStringLiteral("/index.json"));
    if (file.open(QIODevice::WriteOnly) && file.write(sealLine({{"v", kSchemaVersion}, {"operations", rows}})) > 0 && file.commit()) indexStale = 0;
}
bool Core::remove(quint64 id, Why why) {
    {
        FileLock owner(lockPath(id));
        if (!owner.acquire(0)) return false;
        if (!mayRemove(id, scanFile(operationPath(id)), why)) return false;      // never decided from the index
    }
    // Preimages first: a crash in between leaves a record without them, never a file that no record names.
    QDirIterator it(dir, {QStringLiteral("pre-%1-*.bin").arg(hex(id))}, QDir::Files | QDir::Hidden);
    while (it.hasNext()) if (!QFile::remove(it.next())) return false;      // open elsewhere: the record stays, for another try
    if (!QFile::remove(operationPath(id))) return false;
    QFile::remove(lockPath(id));
    index.remove(id);
    return true;
}
bool Core::makeRoom(qint64 need, qint64* spare) {
    hook(Point::MakeRoom, dir);
    qint64 total = 0;
    struct Completed { qint64 createdMs; quint64 id; };
    std::vector<Completed> completed;
    QHash<quint64, qint64> bytes;
    QDirIterator preimages(dir, {QStringLiteral("pre-*.bin")}, QDir::Files | QDir::Hidden);
    while (preimages.hasNext()) {
        preimages.next();
        const QFileInfo info = preimages.fileInfo();        // the size comes with the listing; asking for each file takes seconds
        bytes[QStringView(info.fileName()).sliced(4).first(std::min<qsizetype>(16, info.fileName().size() - 4)).toULongLong(nullptr, 16)] += info.size();
    }
    for (const qint64 size : std::as_const(bytes)) total += size;
    for (const quint64 id : ids()) {
        const Entry e = entry(id);
        if (e.health == Health::Empty) { remove(id, Why::Prune); continue; }
        qint64 charge = e.fileBytes;
        if (e.health == Health::Good && terminal(e.summary.state)) {
            if (prunable(e.summary, e.unresolved)) completed.push_back({e.summary.createdMs, id});
        } else if (!e.summary.reconciled && !ownerGone(id)) {
            // Still growing: what it may yet use counts as used.
            charge = std::max(charge, estimate(e.summary.header)) + std::max<qint64>(0, e.reserve - bytes.value(id));
        }
        bytes[id] += charge;
        total += charge;
    }
    std::sort(completed.begin(), completed.end(), [](const Completed& a, const Completed& b) { return std::tie(a.createdMs, a.id) < std::tie(b.createdMs, b.id); });
    std::size_t kept = completed.size();
    qint64 freeable = 0;
    for (const Completed& c : completed) freeable += bytes.value(c.id);
    const bool possible = total - freeable + need <= limits().journalBytes;     // otherwise the history isn't dropped for nothing
    for (const Completed& oldest : completed) {
        if (kept <= std::size_t(limits().retained) && (!possible || total + need <= limits().journalBytes)) break;
        if (!remove(oldest.id, Why::Prune)) continue;
        --kept;
        total -= bytes.value(oldest.id);
    }
    if (indexStale >= 8) saveIndex();
    if (spare) *spare = limits().journalBytes - total - need;
    return total + need <= limits().journalBytes;
}
std::unique_ptr<Claim> claim(const Core& core, quint64 id) {
    auto c = std::make_unique<Claim>();
    const auto refuse = [&c](Code code, const char* detail) { c->status = {code, QString::fromLatin1(detail)}; c->lock.reset(); return std::move(c); };
    if (!QFileInfo::exists(core.operationPath(id))) return refuse(Code::Conflict, "no such operation");
    {
        FileLock journalLock(core.dir + QStringLiteral("/journal.lock"));
        if (!core.lockJournal(journalLock, kLockTimeoutMs, &c->status)) return c;
        c->lock = std::make_unique<FileLock>(core.lockPath(id));
        if (!c->lock->acquire(0)) return refuse(Code::Busy, "the operation is still running");
    }
    // Read only now: another process may have finished or resolved it while this one waited.
    c->scan = scanFile(core.operationPath(id));
    switch (c->scan.health) {
    case Health::Good: break;
    case Health::Corrupt: return refuse(Code::Corrupt, "the operation's record is damaged");
    case Health::Future: return refuse(Code::Conflict, "a newer version wrote this record");
    default: return refuse(Code::Conflict, "no such operation");
    }
    if (core.cutShort(id, c->scan)) return refuse(Code::Corrupt, "the end of the operation's record is lost");
    if (!c->log.open(core.operationPath(id), c->scan.goodBytes)) return refuse(Code::Unwritable, "the operation's record can't be written");
    c->status = okStatus();
    return c;
}
}

OperationJournal::OperationJournal() : d(std::make_unique<Private>()) { d->core = std::make_shared<Core>(); }
OperationJournal::~OperationJournal() = default;

std::unique_ptr<OperationJournal> OperationJournal::open(const QString& directory, Status* status, TrashBackend* trash) {
    const QString dir = QDir::cleanPath(QDir::fromNativeSeparators(directory));
    const bool existed = QFileInfo(dir).isDir();
    if (directory.isEmpty() || !QDir::isAbsolutePath(dir) || (!existed && !QDir().mkpath(dir)) || !QDir(dir).isReadable()) {
        give(status, {Code::Unwritable, QStringLiteral("the journal folder can't be used")});
        return nullptr;
    }
#ifndef Q_OS_WIN
    if (!existed) QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);   // it holds the user's paths
#endif
    std::unique_ptr<OperationJournal> journal(new OperationJournal);
    Core& core = *journal->d->core;
    core.dir = dir;
    if (!trash) { core.platformTrash = platform_trash::make(); trash = core.platformTrash.get(); }
    core.trash = trash;
    give(status, okStatus());
    return journal;
}
Status OperationJournal::probe() {
    QFile file(d->core->dir + QStringLiteral("/probe.tmp"));
    const QByteArray block(4096, 'p');
    const bool ok = !hook(Point::Append, file.fileName()) && file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Unbuffered)
        && file.write(block) == block.size() && syncFile(file);
    return ok ? okStatus() : Status{Code::Unwritable, QStringLiteral("the journal folder can't be written")};
}

struct Operation::Private {
    std::shared_ptr<Core> core;
    quint64 id{};
    OperationHeader header;
    std::unique_ptr<FileLock> lock;
    Log log;
    State state{State::Open};
    enum Progress : std::uint8_t { NoIntent, Intended, Undecided, Decided };
    std::vector<Progress> items;
    std::vector<ItemIntent> batch;      // the last recorded one: the only items that may run now
    qint64 reserved{};                  // what the journal's size limit counts for this file
    qint64 outstanding{};               // items with an intent and no outcome
    qint64 preimages{}, granted{};      // bytes of preimages, and how many the journal's size limit already counts for them
    Status reserve(qint64 bytes);
};

std::unique_ptr<Operation> OperationJournal::begin(const OperationHeader& header, Status* status) {
    Core& core = *d->core;
    const auto refuse = [status](Status why) { give(status, std::move(why)); return nullptr; };
    const qint64 estimate = Core::estimate(header);
    if (header.itemCount > kMaxItemsPerOperation || estimate > limits().operationBytes)
        return refuse({Code::LimitExceeded, QStringLiteral("the operation is too large to record")});
    const std::lock_guard guard(core.mutex);
    FileLock journalLock(core.dir + QStringLiteral("/journal.lock"));
    Status why;
    if (!core.lockJournal(journalLock, kLockTimeoutMs, &why)) return refuse(why);
    if (!core.makeRoom(estimate)) return refuse({Code::LimitExceeded, kJournalFull});
    static std::atomic<quint32> counter{1};
    std::unique_ptr<Operation> operation(new Operation);
    auto& p = *operation->d;
    do p.id = (quint64(QRandomGenerator::system()->generate()) << 32) | counter++;
    while (p.id >> 32 == 0 || QFileInfo::exists(core.operationPath(p.id)));
    p.core = d->core; p.header = header; p.reserved = estimate;
    p.items.assign(header.itemCount, Operation::Private::NoIntent);
    p.lock = std::make_unique<FileLock>(core.lockPath(p.id));
    // The lock comes first, so no other process ever sees an operation file without an owner.
    const bool owned = p.lock->acquire(0);
    const bool created = owned && p.log.create(core.operationPath(p.id));
    why = created ? p.log.append(headerLine(p.id, header, now())) : Status{Code::Unwritable, QStringLiteral("the operation's record can't be created")};
    if (why.code != Code::Ok) {
        const QString path = core.operationPath(p.id), lockPath = core.lockPath(p.id);
        operation.reset();
        if (created) QFile::remove(path);
        if (owned) QFile::remove(lockPath);
        return refuse(why);
    }
    syncFolder(core.dir);
    give(status, okStatus());
    return operation;
}

std::vector<OperationSummary> OperationJournal::list(std::size_t max) const {
    Core& core = *d->core;
    const std::lock_guard guard(core.mutex);
    std::vector<OperationSummary> all;
    FileLock journalLock(core.dir + QStringLiteral("/journal.lock"));
    for (const quint64 id : core.ids()) {
        Core::Entry e = core.entry(id);
        const auto open = [&e] { return e.health != Health::Corrupt && !terminal(e.summary.state); };
        if (open() && !e.summary.reconciled) {
            // The lock is only free for good while journal.lock is held; the record may have been finished since it was read.
            const bool gone = core.lockJournal(journalLock, kLockTimeoutMs, nullptr) && core.ownerGone(id);
            journalLock.release();
            if (gone) e = core.entry(id);
            if (open() && !gone) { e.summary.notStarted += e.summary.unknown; e.summary.unknown = 0; }
            else if (open()) {
                e.summary.state = State::Interrupted;
                // The lost part of the record may have been about any of them.
                if (core.cutShort(id, scanFile(core.operationPath(id)))) { e.summary.unknown += e.summary.notStarted; e.summary.notStarted = 0; }
            }
        } else if (open()) {
            e.summary.state = State::Interrupted;
        }
        if (e.health != Health::Empty && e.health != Health::Missing) all.push_back(std::move(e.summary));
    }
    if (core.indexStale > 0 && core.lockJournal(journalLock, 0, nullptr)) core.saveIndex();
    std::sort(all.begin(), all.end(), [](const OperationSummary& a, const OperationSummary& b) {
        return std::tie(a.createdMs, a.id.value) > std::tie(b.createdMs, b.id.value);
    });
    if (all.size() > max) all.resize(max);
    return all;
}

std::vector<OperationJournal::ItemRecord> OperationJournal::items(OperationId operation, quint32 first, std::size_t max, Status* status) const {
    Core& core = *d->core;
    const std::lock_guard guard(core.mutex);
    QFile file(core.operationPath(operation.value));
    const QFileInfo info(file.fileName());
    const qint64 stamp = info.lastModified().toMSecsSinceEpoch();
    auto& last = core.lastScan;
    if (last.id != operation.value || last.stamp != stamp || last.scan.fileBytes != info.size() || !info.exists()) {
        last.scan = scanFile(file.fileName());
        last.id = operation.value; last.stamp = stamp;
    }
    const Scan& scan = last.scan;
    std::vector<ItemRecord> page;
    if (scan.health == Health::Missing || scan.health == Health::Empty) { give(status, conflict("no such operation")); return page; }
    bool damaged = scan.health == Health::Corrupt;
    auto it = std::lower_bound(scan.items.begin(), scan.items.end(), first, [](const ItemState& item, quint32 index) { return item.index < index; });
    const std::size_t count = std::min({max, kMaxIntentBatch, std::size_t(scan.items.end() - it)});
    if (count > 0 && !file.open(QIODevice::ReadOnly)) { give(status, {Code::Corrupt, QStringLiteral("the operation's record can't be read")}); return page; }
    for (std::size_t i = 0; i < count; ++i, ++it) {
        ItemRecord record;
        QJsonObject o;
        std::optional<BackupState> held;
        if (!readRecordAt(file, it->intentAt, &o) || !readIntent(o, &record.intent)
            || (it->outcomeAt >= 0 && (!readRecordAt(file, it->outcomeAt, &o) || !readOutcome(o, &record.outcome.emplace(), &held)))) { damaged = true; break; }
        page.push_back(std::move(record));
    }
    give(status, damaged ? Status{Code::Corrupt, QStringLiteral("the operation's record is damaged")} : okStatus());
    return page;
}

Status OperationJournal::dismiss(OperationId operation) {
    Core& core = *d->core;
    const std::lock_guard guard(core.mutex);
    FileLock journalLock(core.dir + QStringLiteral("/journal.lock"));
    Status status;
    if (!core.lockJournal(journalLock, kLockTimeoutMs, &status)) return status;
    const Scan scan = scanFile(core.operationPath(operation.value));
    if (scan.health == Health::Corrupt) return {Code::Corrupt, QStringLiteral("the operation's record is damaged")};
    if (scan.health != Health::Good) return conflict("no such operation, or a newer version wrote it");
    if (!core.mayRemove(operation.value, scan, Core::Why::Dismiss)) return conflict("the operation is unfinished, or it still keeps a file or its earlier content");
    return core.remove(operation.value, Core::Why::Dismiss) ? okStatus() : Status{Code::Busy, QStringLiteral("the record is in use")};
}

Operation::Operation() : d(std::make_unique<Private>()) {}
Operation::~Operation() = default;
Operation::Operation(Operation&&) noexcept = default;
Operation& Operation::operator=(Operation&&) noexcept = default;
OperationId Operation::id() const { return {d->id}; }
QString Operation::preimagePathFor(quint32 index) const { return d->core->preimagePath(d->id, index); }

namespace {
// What reconcile relies on after a crash. An intent it could not act on safely is refused before anything is changed.
const char* intentProblem(const ItemIntent& intent, const QString& preimagePath) {
    const auto absolute = [](const QString& path) { return path.isEmpty() || QDir::isAbsolutePath(path); };
    if (intent.source.path.isEmpty() || !absolute(intent.source.path) || !absolute(intent.target) || !absolute(intent.partialPath)
        || !absolute(intent.backupPath) || !absolute(intent.replacedPath)) return "every path must be absolute";
    const QString target = intent.target.isEmpty() ? intent.source.path : intent.target;
    if (intent.kind != Kind::Trash && intent.kind != Kind::CreateFolder && intent.target.isEmpty()) return "the target is missing";
    if (!intent.partialPath.isEmpty() && (!copy_safety::isTemporaryName(nameOf(intent.partialPath)) || folderOf(intent.partialPath) != folderOf(target)))
        return "the partial must have a temporary name beside the target";
    const QString original = intent.overwritten ? intent.overwritten->path : intent.source.path;
    for (const QString& held : {intent.backupPath, intent.replacedPath})
        if (!held.isEmpty() && (copy_safety::isTemporaryName(nameOf(held)) || folderOf(held) != folderOf(original) || held == original || held == intent.target))
            return "an original must be held beside its own name, under a name that is never cleaned up";
    if (inPlace(intent.kind)) {
        if (intent.source.path != intent.target) return "an in-place write has one path";
        const bool exists = intent.source.identity.file != 0 || intent.source.bytes != 0 || intent.source.modified != 0;
        if (exists ? intent.preimagePath != preimagePath : !intent.preimagePath.isEmpty()) return "the preimage path doesn't fit the source";
    } else if (!intent.preimagePath.isEmpty()) {
        return "only in-place writes have a preimage";
    }
    return nullptr;
}
}

Status Operation::recordIntents(const std::vector<ItemIntent>& intents) {
    if (terminal(d->state)) return conflict("the operation is finished");
    if (intents.size() > kMaxIntentBatch) return {Code::LimitExceeded, QStringLiteral("too many items in one batch")};
    QByteArray lines;
    std::vector<quint32> seen;
    QHash<QString, quint64> volumes;
    for (const ItemIntent& intent : intents) {
        if (intent.index >= d->items.size() || d->items[intent.index] != Private::NoIntent
            || std::find(seen.begin(), seen.end(), intent.index) != seen.end()) return conflict("the item index is out of range or already used");
        if (const char* problem = intentProblem(intent, preimagePathFor(intent.index))) return conflict(problem);
        seen.push_back(intent.index);
        const QString folder = folderOf(intent.target.isEmpty() ? intent.source.path : intent.target);
        if (!volumes.contains(folder)) { quint64 volume{}; volumes[folder] = folderVolume(folder, &volume) == Seen::Present ? volume : 0; }
        lines += intentLine(intent, volumes.value(folder));
    }
    if (intents.empty()) return okStatus();
    const qint64 wanted = d->log.size() + lines.size() + (d->outstanding + qint64(intents.size())) * kOutcomeReserve;
    if (wanted > limits().operationBytes) return {Code::LimitExceeded, QStringLiteral("the operation is too large to record")};
    if (wanted > d->reserved) {         // the plan's paths were longer than the header said
        const qint64 reserve = wanted + (1 << 20);
        const std::lock_guard guard(d->core->mutex);
        FileLock journalLock(d->core->dir + QStringLiteral("/journal.lock"));
        Status status;
        if (!d->core->lockJournal(journalLock, kLockTimeoutMs, &status)) return status;
        if (!d->core->makeRoom(reserve - std::max(d->log.size(), Core::estimate(d->header)))) return {Code::LimitExceeded, kJournalFull};
        d->reserved = reserve;
    }
    if (const Status status = d->log.append(lines); status.code != Code::Ok) return status;
    for (const quint32 index : seen) d->items[index] = Private::Intended;
    d->outstanding += qint64(intents.size());
    d->batch = intents;
    hook(Point::IntentsDurable, d->core->operationPath(d->id));
    return okStatus();
}

// Room for one more preimage. Measuring the journal reads every record in it, so it is asked for the whole batch and as much again
// as the operation already uses: the number of measurements grows with the logarithm of the item count. The grant is written to the
// record before journal.lock is released, so other processes count it.
Status Operation::Private::reserve(qint64 bytes) {
    if (preimages + bytes <= granted) return okStatus();
    qint64 rest = 0;
    for (const ItemIntent& intent : batch) if (!intent.preimagePath.isEmpty() && items[intent.index] == Intended) rest += intent.source.bytes;
    const std::lock_guard guard(core->mutex);
    FileLock journalLock(core->dir + QStringLiteral("/journal.lock"));
    Status status;
    if (!core->lockJournal(journalLock, kLockTimeoutMs, &status)) return status;
    qint64 wanted = preimages + std::max(rest, bytes) - granted, spare = 0;
    if (!core->makeRoom(wanted, &spare)) {
        wanted = preimages + bytes - granted;
        if (!core->makeRoom(wanted, &spare)) return {Code::LimitExceeded, QStringLiteral("the journal has no room for a copy of the file")};
    }
    wanted += std::min(spare / 2, std::max<qint64>(preimages, 1 << 20));     // never prunes history for what may not be needed
    status = log.append(reserveLine(granted + wanted, now()));
    if (status.code == Code::Ok) granted += wanted;
    return status;
}

Status Operation::sealPreimage(quint32 index) {
    const auto intent = std::find_if(d->batch.begin(), d->batch.end(), [index](const ItemIntent& i) { return i.index == index; });
    if (terminal(d->state) || intent == d->batch.end() || intent->preimagePath.isEmpty() || d->items[index] != Private::Intended)
        return conflict("the item has no preimage to seal now");
    const TargetSnapshot& source = intent->source;
    const auto unchanged = [&source] {
        const Look at = look(source.path, source.identity.volume);
        return at.seen == Seen::Present && matches(source, at.now) && qint64(at.now.bytes) == source.bytes && at.now.modified == source.modified;
    };
    if (source.kind != TargetKind::File || source.link || !unchanged()) return conflict("the file changed after it was planned");
    QFile from(source.path), to(intent->preimagePath);
    if (!from.open(QIODevice::ReadOnly)) return {Code::Unwritable, QStringLiteral("the file can't be read: ") + from.errorString()};
    if (const Status status = d->reserve(source.bytes); status.code != Code::Ok) return status;
    if (!to.open(QIODevice::ReadWrite | QIODevice::NewOnly | QIODevice::Unbuffered, QFile::ReadOwner | QFile::WriteOwner)) return {Code::Unwritable, to.errorString()};
    const auto drop = [&to](Code code, const QString& why) { to.close(); to.remove(); return Status{code, why}; };
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray chunk(1 << 20, Qt::Uninitialized);
    qint64 copied = 0;
    for (qint64 read = 0; (read = from.read(chunk.data(), chunk.size())) != 0; copied += read) {
        if (read < 0) return drop(Code::Unwritable, from.errorString());
        if (copied + read > source.bytes) return drop(Code::Conflict, QStringLiteral("the file changed after it was planned"));
        if (to.write(chunk.constData(), read) != read) return drop(Code::Unwritable, to.errorString());
        hash.addData(QByteArrayView(chunk.constData(), read));
    }
    if (copied != source.bytes || !unchanged()) return drop(Code::Conflict, QStringLiteral("the file changed after it was planned"));
    if (!syncFile(to)) return drop(Code::Unwritable, QStringLiteral("the copy of the file can't be synced to the disk"));
    to.close();
    syncFolder(d->core->dir);
    hook(Point::PreimageCopied, to.fileName());
    d->preimages += copied;
    // The record is synced too, before the caller may touch the original (R3-N7): a preimage without it can't be told from half a copy.
    if (const Status status = d->log.append(preimageLine(index, hash.result().toHex(), copied)); status.code != Code::Ok) return status;
    hook(Point::PreimageDurable, to.fileName());
    return okStatus();
}

Status Operation::recordOutcomes(const std::vector<ItemOutcome>& outcomes) {
    QByteArray lines;
    std::vector<quint32> seen;
    seen.reserve(outcomes.size());
    for (ItemOutcome outcome : outcomes) {
        // Pending would claim that an item that may have run never did; only reconcile can establish that.
        if (outcome.index >= d->items.size() || d->items[outcome.index] == Private::NoIntent || d->items[outcome.index] == Private::Decided
            || outcome.outcome == Outcome::Pending) return conflict("the item has no intent, or its outcome is already recorded");
        seen.push_back(outcome.index);
        if (outcome.outcome != Outcome::Done) outcome.undo = 0;
        outcome.message.truncate(kMaxMessage);
        for (QString* token : {&outcome.trashToken, &outcome.overwrittenTrashToken}) if (token->size() > kMaxToken) token->clear();
        lines += outcomeLine(outcome, std::nullopt, now());
    }
    std::sort(seen.begin(), seen.end());
    if (std::adjacent_find(seen.begin(), seen.end()) != seen.end()) return conflict("an item has two outcomes");
    if (seen.empty()) return okStatus();
    if (const Status status = d->log.append(lines); status.code != Code::Ok) return status;
    for (const ItemOutcome& outcome : outcomes) {
        auto& progress = d->items[outcome.index];
        if (progress == Private::Intended) --d->outstanding;
        progress = outcome.outcome == Outcome::Unknown || outcome.outcome == Outcome::OriginalDisplaced ? Private::Undecided : Private::Decided;
    }
    return okStatus();
}

Status Operation::setState(State state) {
    if (terminal(d->state)) return conflict("the operation is finished");
    if (state == State::Open || state == State::Interrupted) return conflict("a service can't set this state");
    if (const Status status = d->log.append(stateLine(state, false, now())); status.code != Code::Ok) return status;
    d->state = state;
    if (terminal(state)) {      // keep the history bounded; if another window has the journal, the next begin() does it
        const std::lock_guard guard(d->core->mutex);
        FileLock journalLock(d->core->dir + QStringLiteral("/journal.lock"));
        if (d->core->lockJournal(journalLock, 200, nullptr)) d->core->makeRoom(0);
    }
    return okStatus();
}
}
