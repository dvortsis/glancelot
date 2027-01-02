#include "operation_journal_internal.hpp"
#include "copy_safety.hpp"
#include "make_folder.hpp"
#include "name_guard.hpp"
#include "platform_trash.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSet>
#include <QThread>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <tuple>
#include <utility>
#ifndef Q_OS_WIN
#include <cerrno>
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace glancelot::journal {
using namespace detail;
namespace {
constexpr int kLockTimeoutMs = 4000;
constexpr qint64 kMaxIndexBytes = 16 << 20;
constexpr qint64 kAheadShare = 64, kMinAhead = 4096, kMaxAhead = 1 << 20;     // the grant that a sidecar write begins with
constexpr quint32 kMaxLooks = 64;               // copies of one operation that are looked at by their paths. More are listed
constexpr qint64 kOutcomeReserve = 1024;        // room kept for the outcome of every item that has an intent
constexpr qsizetype kMaxMessage = 256, kMaxToken = 32767;
const QString kNotNow = QStringLiteral("the operation's record can't be read right now");
qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }
Status okStatus() { return {Code::Ok, {}}; }
Status conflict(const char* detail) { return {Code::Conflict, QString::fromLatin1(detail)}; }
void give(Status* out, Status value) { if (out) *out = std::move(value); }
QString folderOf(const QString& path) { return QDir::cleanPath(QFileInfo(path).path()); }
// Nobody writes to this record any more. That says nothing about whether it may be deleted: see Core::mayRemove.
bool quiet(const OperationSummary& s, quint32 unresolved) {
    return (terminal(s.state) || s.reconciled) && (unresolved == 0 || s.reconciled) && s.heldBackups == 0 && s.displaced == 0;
}
// Finished, or interrupted and resolved, with a known result for every item: its preimages are only undo history. An Unknown item's
// preimage may be the last copy of a file, and its record the only pointer to a held file or a partial.
bool prunable(const OperationSummary& s, quint32 unresolved) { return unresolved == 0 && quiet(s, unresolved); }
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
std::unique_ptr<FileLock> Core::own(quint64 id, Status* status) const {
    FileLock journalLock(dir + QStringLiteral("/journal.lock"));
    if (!lockJournal(journalLock, kLockTimeoutMs, status)) return nullptr;
    auto owner = std::make_unique<FileLock>(lockPath(id));
    if (owner->acquire(0)) return owner;
    give(status, {Code::Busy, QStringLiteral("the operation is still running")});
    return nullptr;
}

namespace {
struct FileNow { bool regular{}; qint64 bytes{}, stamp{}; std::error_code error; };
// Calls `use(name, look)` for every entry of the folder. `look()` says what is there now, links followed. False when the listing had to
// stop, which a QDirIterator can't say. Size and time come with the listing, or from one call: asking for each file by its path takes
// most of the time in a large journal. `stamp` is rounded as QFileInfo::lastModified() does it, which the index has.
template <class Use> bool eachFile(const QString& dir, const Use& use) {
#ifdef Q_OS_WIN
    std::error_code error;
    std::filesystem::directory_iterator it(glancelot::detail::systemPath(QDir(dir).filesystemPath()), error), end;
    while (!error && it != end) {
        use(QString::fromStdWString(it->path().filename().native()), [&it] {
            FileNow at;
            at.regular = it->is_regular_file(at.error);
            if (at.regular && !at.error) at.bytes = qint64(it->file_size(at.error));
            if (at.regular && !at.error) at.stamp = qint64(it->last_write_time(at.error).time_since_epoch().count()) / 10000 - 11644473600000;  // from 1601, in steps of 100 ns
            return at;
        });
        it.increment(error);
    }
    return !error;
#else
    DIR* const folder = ::opendir(QFile::encodeName(dir).constData());
    if (!folder) return false;
    const auto close = qScopeGuard([folder] { ::closedir(folder); });
    for (;;) {
        errno = 0;
        const dirent* const entry = ::readdir(folder);
        if (!entry) return errno == 0;
        use(QFile::decodeName(entry->d_name), [folder, entry] {
            FileNow at;
            struct stat info {};
            if (::fstatat(::dirfd(folder), entry->d_name, &info, 0) != 0) { at.error = std::error_code(errno, std::generic_category()); return at; }
#ifdef Q_OS_DARWIN
            const timespec& changed = info.st_mtimespec;
#else
            const timespec& changed = info.st_mtim;
#endif
            at.regular = S_ISREG(info.st_mode);
            at.bytes = qint64(info.st_size);
            at.stamp = qint64(changed.tv_sec) * 1000 + qint64(changed.tv_nsec) / 1000000;
            return at;
        });
    }
#endif
}
}
Core::Folder Core::listFolder(std::optional<quint64> only, bool records) const {
    Folder found;
    if (hook(Point::List, dir)) return found;
    const QString start = QStringLiteral("pre-") + (only ? hex(*only) + QLatin1Char('-') : QString());
    bool all = true;
    const bool ended = eachFile(dir, [&](const QString& file, const auto& look) {
        if (file.startsWith(start) && file.endsWith(QLatin1String(".bin"))) {
            FileNow at = look();
            if (at.regular && hook(Point::CopySize, dir + QLatin1Char('/') + file)) at.error = std::make_error_code(std::errc::io_error);
            const QString name = file.chopped(4);
            bool ok = false;
            const qint64 index = name.mid(21).toUInt(&ok);          // pre-<16 hex>-<index>
            if (at.regular && !at.error) found.preimages[name.mid(4, 16).toULongLong(nullptr, 16)].push_back({ok ? index : -1, at.bytes});
            // One that went away between the listing and this look is no copy any more. Any other is there and wasn't counted.
            else if (at.error && at.error != std::errc::no_such_file_or_directory) all = false;
        } else if (records && file.startsWith(QLatin1String("op-")) && file.endsWith(QLatin1String(".gjl"))) {
            bool ok = false;
            const quint64 id = QStringView(file).chopped(4).sliced(3).toULongLong(&ok, 16);
            if (!ok || QStringLiteral("op-%1.gjl").arg(hex(id)) != file) return;
            const FileNow at = look();
            if (at.error) found.records.push_back({id});           // whoever reads it finds out
            else if (at.regular) found.records.push_back({id, at.bytes, at.stamp});
        }
    });
    found.whole = ended && all;
    return found;
}
Core::Folder Core::folder() const { return listFolder({}, true); }
Core::Preimages Core::preimages(std::optional<quint64> only, bool* whole) const {
    Folder found = listFolder(only, false);
    if (whole) *whole = found.whole;
    return std::move(found.preimages);
}
bool Core::openItem(const Scan& scan, qint64 index) {
    const auto item = std::lower_bound(scan.items.begin(), scan.items.end(), index, ByIndex{});
    return scan.health != Health::Good || item == scan.items.end() || item->index != index || item->outcome == Outcome::Unknown || item->outcome == Outcome::OriginalDisplaced;
}
bool Core::cutShort(const Scan& scan, const std::vector<Preimage>& kept) {
    return std::any_of(kept.begin(), kept.end(), [&](const Preimage& p) { return !std::binary_search(scan.items.begin(), scan.items.end(), p.index, ByIndex{}); });
}
bool Core::mayRemove(quint64 id, const Scan& scan, Why why, const std::vector<Preimage>* kept) const {
    if (why == Why::Discard) return scan.health == Health::Good || scan.health == Health::Empty || scan.health == Health::Corrupt;
    if (scan.health != Health::Good && scan.health != Health::Empty) return false;
    if (scan.health == Health::Good) {
        const OperationSummary s = summarize(id, scan);
        if (why == Why::Prune ? !prunable(s, scan.unresolved()) : !quiet(s, scan.unresolved())) return false;
    }
    // Asked of the disk, not of the record: the end of a record can be lost, and then it doesn't mention what it kept.
    bool whole = true;
    const auto copies = kept ? *kept : preimages(id, &whole).value(id);
    return whole && std::all_of(copies.begin(), copies.end(), [&](const Preimage& p) {
        const auto item = std::lower_bound(scan.items.begin(), scan.items.end(), p.index, ByIndex{});
        return item != scan.items.end() && item->index == p.index && item->outcome != Outcome::Unknown;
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
    if (scan.health == Health::Corrupt) { s.damaged = true; s.unknown += std::exchange(s.notStarted, 0); }    // the lost part may be about any of them
    return s;
}
namespace {
// File times move in steps: a few milliseconds, or up to two seconds on FAT, where no part of a second is stored.
bool sureOf(qint64 stamp, qint64 readAt) { return readAt - stamp > (stamp % 1000 ? 100 : 3000); }
}
std::optional<Core::Entry> Core::known(quint64 id, qint64 bytes, qint64 stamp) {
    const std::lock_guard guard(mutex);
    if (!indexLoaded) loadIndex();
    const auto at = index.constFind(id);
    return at != index.constEnd() && at->fileBytes == bytes && at->stamp == stamp ? std::optional(*at) : std::nullopt;
}
Core::Entry Core::entry(quint64 id) {
    const QFileInfo info(operationPath(id));
    const qint64 size = info.size(), stamp = info.lastModified().toMSecsSinceEpoch();
    std::shared_ptr<const Scan> before;
    std::optional<Entry> last;
    {
        const std::lock_guard guard(mutex);
        if (!indexLoaded) loadIndex();
        if (const auto known = index.constFind(id); known != index.constEnd()) {
            if (known->fileBytes == size && known->stamp == stamp) return *known;
            before = known->scan;
            last = *known;
        }
    }
    const bool sure = sureOf(stamp, now());
    Scan scan = scanFile(operationPath(id), before.get());
    if (scan.health == Health::Unreadable && last) return *last;        // what is known of it stands until it can be read again
    // Records only grow, so an unchanged size means an unchanged record. Without this, every measurement reads all interrupted ones.
    const bool keep = scan.fileBytes == size && (scan.health == Health::Good || scan.health == Health::Corrupt || scan.health == Health::Future);
    if (scan.health == Health::Empty && !preimages(id).isEmpty()) scan.health = Health::Corrupt;
    Entry e{summarize(id, scan), scan.health, scan.unresolved(), size, stamp, scan.reserve, {}};
    const bool settled = quiet(e.summary, e.unresolved);
    if (scan.health == Health::Good && !settled) { e.scan = std::make_shared<const Scan>(std::move(scan)); e.sure = sure; }
    const std::lock_guard guard(mutex);
    index.remove(id);
    if (keep) { index.insert(id, e); indexStale += e.health == Health::Good && settled; }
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
    {
        const std::lock_guard guard(mutex);
        for (auto it = index.cbegin(); it != index.cend(); ++it) {
            const OperationSummary& s = it->summary;
            if (it->health != Health::Good || !quiet(s, it->unresolved)) continue;      // its held files and grants are not in the rows
            rows.append(QJsonObject{{"id", hex(it.key())}, {"header", headerJson(s.header)}, {"state", int(s.state)}, {"reconciled", s.reconciled},
                {"done", qint64(s.done)}, {"failed", qint64(s.failed)}, {"unknown", qint64(s.unknown)}, {"notStarted", qint64(s.notStarted)},
                {"undo", qint64(s.undoAvailable)}, {"revision", qint64(s.revision)}, {"created", s.createdMs}, {"updated", s.updatedMs},
                {"bytes", it->fileBytes}, {"stamp", it->stamp}});
        }
        indexStale = 0;
    }
    QSaveFile file(dir + QStringLiteral("/index.json"));
    if (file.open(QIODevice::WriteOnly) && file.write(sealLine({{"v", kSchemaVersion}, {"operations", rows}})) > 0) file.commit();
}
bool Core::remove(quint64 id, std::unique_ptr<FileLock> owner, Why why) {
    const Scan scan = scanFile(operationPath(id));      // never decided from the index
    bool whole = false;
    const auto kept = preimages(id, &whole).value(id);  // nobody adds one: the operation's lock is ours
    if (!whole || !mayRemove(id, scan, why, &kept)) return false;       // copies that aren't seen would stay without the record that names them
    // Nothing goes unless everything can: a virus scanner that has the record open mustn't cost the copies it names.
    const Deletable record(operationPath(id));
    if (!record) return false;
    QStringList copies;
    if (why == Why::Discard) {          // also those whose number can't be read
        for (QDirIterator it(dir, {QStringLiteral("pre-%1-*.bin").arg(hex(id))}, QDir::Files | QDir::Hidden); it.hasNext();) copies.append(it.next());
        for (const QString& copy : std::as_const(copies)) if (!Deletable(copy)) return false;
    } else {
        for (const Preimage& p : kept) copies.append(preimagePath(id, quint32(p.index)));
    }
    // Preimages first: a crash in between leaves a record without them, never a file that no record names. One that is open elsewhere
    // stays, and so does the record, for another try.
    for (const QString& copy : std::as_const(copies)) if (!QFile::remove(copy)) return false;
    if (!QFile::remove(operationPath(id))) return false;
    owner.reset();
    QFile::remove(lockPath(id));
    const std::lock_guard guard(mutex);
    index.remove(id);
    return true;
}
Status Core::withRoom(qint64 need, int timeoutMs, const std::function<Status(qint64 spare)>& commit, bool startsSidecarWrite) {
    struct Completed { qint64 createdMs; quint64 id; bool sidecar{}; };
    const auto running = [](const Entry& e) { return e.health != Health::Corrupt && !terminal(e.summary.state) && !e.summary.reconciled; };
    QSet<quint64> stuck;            // can't be deleted now
    QElapsedTimer waited;
    waited.start();
    for (bool changesRead = false;;) {
        if (!changesRead) hook(Point::MakeRoom, dir);
        FileLock journalLock(dir + QStringLiteral("/journal.lock"));
        Status status;
        if (!lockJournal(journalLock, timeoutMs, &status)) return status;
        // All that is decided below comes from this listing and from what the records say now, never from an earlier sum: another window
        // may have begun, grown or deleted something since.
        const qint64 listedAt = now();
        Folder listing = folder();
        if (!listing.whole) {
            QSet<quint64> there;
            for (const Folder::Record& r : listing.records) there.insert(r.id);
            for (const quint64 id : ids()) if (!there.contains(id)) listing.records.push_back({id});
        }
        std::vector<Entry> entries;
        entries.reserve(listing.records.size());
        std::vector<quint64> changed;
        for (const Folder::Record& r : listing.records) {
            auto e = known(r.id, r.bytes, r.stamp);
            if (!e || running(*e)) {        // the listing may be behind a file that is open
                const QFileInfo info(operationPath(r.id));
                e = known(r.id, info.size(), info.lastModified().toMSecsSinceEpoch());
            }
            if (!e && !changesRead) changed.push_back(r.id);
            else entries.push_back(e ? *e : entry(r.id));
        }
        if (!changed.empty()) {             // the slow part, without the lock. After that, only what changed meanwhile is read under it
            journalLock.release();
            for (const quint64 id : changed) entry(id);
            changesRead = true;
            continue;
        }
        qint64 total = 0, freeable = 0;
        QHash<quint64, qint64> bytes;
        for (auto it = listing.preimages.cbegin(); it != listing.preimages.cend(); ++it) for (const Preimage& p : it.value()) { bytes[it.key()] += p.bytes; total += p.bytes; }
        std::vector<Completed> completed, victims;
        std::size_t writing = startsSidecarWrite ? 1 : 0;       // sidecar writes that run
        hook(Point::AskOwners, dir);
        for (std::size_t i = 0; i < entries.size(); ++i) {
            Entry& e = entries[i];
            const quint64 id = listing.records[i].id;
            if (e.health == Health::Missing) continue;      // deleted since the listing
            if (e.health == Health::Empty) { if (!stuck.contains(id)) victims.push_back({0, id}); continue; }    // begin() never returned
            const bool growing = running(e) && !ownerGone(id);
            if (running(e) && !growing) e = entry(id);      // it may have ended since it was read
            if (e.health == Health::Missing) continue;
            qint64 charge = e.fileBytes;
            if (e.health == Health::Good && prunable(e.summary, e.unresolved)) {
                if (!stuck.contains(id)) completed.push_back({e.summary.createdMs, id, e.summary.header.kind == Kind::SidecarWrite});
            }
            if (growing) {
                // Still growing: what it may yet use counts as used.
                charge = std::max(charge, estimate(e.summary.header)) + std::max<qint64>(0, e.reserve - bytes.value(id));
                if (e.summary.header.kind == Kind::SidecarWrite) ++writing;
            }
            // It may have ended, or its window may have gone, since the folder was listed, and then the listing can lack a copy or have only
            // a part of it.
            if (!growing && inPlace(e.summary.header.kind) && (running(e) || e.fileBytes != listing.records[i].bytes || !sureOf(e.stamp, listedAt))) {
                const quint32 items = e.summary.header.itemCount;
                bool whole = true;
                qint64 copies = 0;
                if (items <= kMaxLooks) for (quint32 n = 0; n < items; ++n) copies += QFileInfo(preimagePath(id, n)).size();
                else for (const Preimage& p : preimages(id, &whole).value(id)) copies += p.bytes;
                if (!whole) copies = std::max(copies, e.reserve);
                charge += std::max<qint64>(0, copies - bytes.value(id));
            }
            bytes[id] += charge;
            total += charge;
        }
        std::sort(completed.begin(), completed.end(), [](const Completed& a, const Completed& b) { return std::tie(a.createdMs, a.id) < std::tie(b.createdMs, b.id); });
        std::size_t left[2]{};      // of all others, and of the sidecar writes
        for (const Completed& c : completed) { freeable += bytes.value(c.id); ++left[c.sidecar]; }
        const bool possible = total - freeable + need <= limits().journalBytes;     // otherwise the history isn't dropped for nothing
        const bool fits = total + need <= limits().journalBytes;                    // also with what goes only because of its number
        const std::size_t sidecars = std::size_t(limits().retained) * kSidecarWritesPerOther;
        const std::size_t most[2]{std::size_t(limits().retained), sidecars - std::min(sidecars, writing)};
        qint64 after = total;
        std::vector<Completed> spared[2];
        for (const Completed& oldest : completed) {
            if (left[oldest.sidecar] <= most[oldest.sidecar]) { spared[oldest.sidecar].push_back(oldest); continue; }
            victims.push_back(oldest);
            --left[oldest.sidecar];
            after -= bytes.value(oldest.id);
        }
        for (const auto* group : {&spared[1], &spared[0]}) {
            for (const Completed& oldest : *group) {
                if (!possible || after + need <= limits().journalBytes) break;
                victims.push_back(oldest);
                after -= bytes.value(oldest.id);
            }
        }
        if (fits || victims.empty()) {
            bool stale = false;
            { const std::lock_guard guard(mutex); stale = indexStale >= 8; }
            if (stale) saveIndex();
        }
        if (!fits && victims.empty()) {
            // Another window may be deleting right now what made it too large.
            if (stuck.isEmpty() || waited.hasExpired(500)) return {Code::LimitExceeded, kJournalFull};
            stuck.clear();
            journalLock.release();
            QThread::msleep(20);
            continue;
        }
        // With room for everything, what is too many goes afterwards, and nothing has to be measured again. A crash in between leaves it for
        // the next time.
        if (fits) status = commit(limits().journalBytes - total - need);
        if (fits && (status.code != Code::Ok || victims.empty())) return status;
        std::vector<std::unique_ptr<FileLock>> owners;
        for (const Completed& v : victims) { owners.push_back(std::make_unique<FileLock>(lockPath(v.id))); if (!owners.back()->acquire(0)) owners.back().reset(); }
        journalLock.release();
        for (std::size_t i = 0; i < victims.size(); ++i)
            if (!owners[i] || !remove(victims[i].id, std::move(owners[i]), Why::Prune)) stuck.insert(victims[i].id);
        if (fits) return status;
        changesRead = false;
    }
}
namespace {
thread_local KnownRecord* knownHere = nullptr;
// The last line of a file that has `size` bytes, with its end. Empty when it can't be read.
QByteArray lastLine(const QString& path, qint64 size) {
    QFile file(path);
    hook(Point::ReadPart, path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) return {};
    for (qint64 length = 1024;; length *= 4) {
        const qint64 from = std::max<qint64>(0, size - length);
        if (!file.seek(from)) return {};
        const QByteArray end = file.read(size - from);
        if (end.size() != size - from || !end.endsWith('\n')) return {};
        const qsizetype before = end.size() < 2 ? -1 : end.lastIndexOf('\n', end.size() - 2);
        if (before >= 0) return end.sliced(before + 1);
        if (from == 0 || length > kMaxLineBytes) return {};         // a record with a file has more than one line
    }
}
}
KnownRecord::KnownRecord() { Q_ASSERT(!knownHere); knownHere = this; }
KnownRecord::~KnownRecord() { knownHere = nullptr; }
KnownRecord* KnownRecord::here() { return knownHere; }
bool sameFile(const MutationTarget& a, const MutationTarget& b) {
    return a.kind == TargetKind::File && b.kind == TargetKind::File && !a.link && !b.link && a.identity.file != 0
        && a.identity == b.identity
        && a.bytes == b.bytes
        && a.modified == b.modified;
}
bool KnownRecord::isStill(const Core& core, quint64 id) const {
    if (!scan_ || core_ != &core || id_ != id) return false;
    const QString path = core.operationPath(id);
    if (!sameFile(look(path).now, at_)) return false;
    hook(Point::ReadPart, path);
    QFile file(path);
    return file.open(QIODevice::ReadOnly | QIODevice::Unbuffered)
        && file.size() == qint64(at_.bytes)                     // also of the open file, not only by its path
        && file.seek(qint64(at_.bytes) - last_.size()) && file.read(last_.size()) == last_;
}
std::shared_ptr<const Scan> KnownRecord::scan() const {
    if (!scan_ || !added_) return scan_;
    auto scan = std::make_shared<const Scan>(scanFile(core_->operationPath(id_), scan_.get()));     // reads only what was added
    const bool whole = scan->health == Health::Good && scan->goodBytes == scan->fileBytes && scan->fileBytes == qint64(at_.bytes);
    if (!whole) return nullptr;
    return scan;
}
bool KnownRecord::read() {
    scan_ = scan();
    added_ = false;
    return scan_ != nullptr;
}
bool KnownRecord::copyIsStill(quint32 index) const {
    const QFileInfo copy(core_->preimagePath(id_, index));
    const auto listed = std::find_if(kept_.begin(), kept_.end(), [index](const Core::Preimage& p) { return p.index == qint64(index); });
    return listed == kept_.end() ? !copy.exists() : copy.isFile() && copy.size() == listed->bytes;
}
void KnownRecord::wasRead(const Core& core, quint64 id, const Claim& claim) {
    forget();
    const QString path = core.operationPath(id);
    if (claim.scan.health != Health::Good || claim.scan.goodBytes != qint64(claim.at.bytes)) return;
    QByteArray last = lastLine(path, claim.scan.goodBytes);
    if (last.isEmpty() || !sameFile(look(path).now, claim.at)) return;          // also when a torn last line was cut off
    core_ = &core; id_ = id; at_ = claim.at; last_ = std::move(last); kept_ = claim.kept;
    scan_ = std::make_shared<const Scan>(claim.scan);
}
void KnownRecord::wasAdded(const Core& core, quint64 id, const Claim& claim, const QByteArray& entry) {
    forget();
    const MutationTarget now = look(core.operationPath(id)).now;
    if (now.identity.file == 0 || now.identity != claim.at.identity || qint64(now.bytes) != claim.scan.goodBytes + entry.size()) return;
    // The entry itself is read when the next file is of this record too. Most changes have one file, and then nobody needs it.
    core_ = &core; id_ = id; at_ = now; last_ = entry; kept_ = claim.kept; scan_ = std::make_shared<const Scan>(claim.scan); added_ = true;
}
std::unique_ptr<Claim> claim(const Core& core, quint64 id, const Core::Folder::Record* listed, const Core::Folder* folder, std::optional<quint32> item) {
    auto c = std::make_unique<Claim>();
    const auto refuse = [&c](Code code, const char* detail) { c->status = {code, QString::fromLatin1(detail)}; c->lock.reset(); return std::move(c); };
    if (!QFileInfo::exists(core.operationPath(id))) return refuse(Code::Conflict, "no such operation");
    if (!(c->lock = core.own(id, &c->status))) return c;
    // Read only now: another process may have finished or resolved it while this one waited.
    KnownRecord* const known = item ? KnownRecord::here() : nullptr;
    const bool same = known && known->isStill(core, id) && known->copyIsStill(*item) && known->read();
    if (known) c->at = same ? known->at() : look(core.operationPath(id)).now;
    c->scan = same ? *known->scan() : scanFile(core.operationPath(id));
    switch (c->scan.health) {
    case Health::Good: break;
    case Health::Corrupt: return refuse(Code::Corrupt, "the operation's record is damaged");
    case Health::Unreadable: return refuse(Code::Busy, "the operation's record can't be read right now");
    case Health::Future: return refuse(Code::Conflict, "a newer version wrote this record");
    default: return refuse(Code::Conflict, "no such operation");
    }
    // Nobody adds a copy to a finished operation, so for one that is as it was listed the earlier listing still has them all.
    const bool asListed = listed && folder && folder->whole && terminal(c->scan.state) && c->scan.fileBytes == listed->bytes;
    bool whole = true;
    // For a known one, the listing was made under this lock too, and was found to fit the record.
    auto kept = same ? known->kept() : asListed ? folder->preimages.value(id) : core.preimages(id, &whole).value(id);
    if (!whole) return refuse(Code::Busy, "the journal's folder can't be read right now");
    if (!same && Core::cutShort(c->scan, kept)) return refuse(Code::Corrupt, "the end of the operation's record is lost");
    if (!c->log.open(core.operationPath(id), c->scan.goodBytes)) return refuse(Code::Unwritable, "the operation's record can't be written");
    if (known) c->kept = std::move(kept);
    if (known && !same) known->wasRead(core, id, *c);
    c->status = okStatus();
    return c;
}
}

OperationJournal::OperationJournal() : d(std::make_unique<Private>()) { d->core = std::make_shared<Core>(); }
OperationJournal::~OperationJournal() = default;

std::unique_ptr<OperationJournal> OperationJournal::open(const QString& directory, Status* status, TrashBackend* trash) {
    const QString dir = QDir::cleanPath(QDir::fromNativeSeparators(directory));
    const bool existed = QFileInfo(dir).isDir();
    if (directory.isEmpty() || !QDir::isAbsolutePath(dir) || (!existed && !makeFolder(dir)) || !QDir(dir).isReadable()) {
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
    struct Sealed { QByteArray original, result; };
    QHash<quint32, Sealed> sealed;      // the checksums of the earlier and of the new content, of the items in `batch`
    qint64 outstanding{};               // items with an intent and no outcome
    QHash<quint32, ItemIntent> holding; // undecided items that may leave a file at a held name
    qint64 preimages{}, granted{};      // bytes of preimages, and how many the journal's size limit already counts for them
    Status reserve(qint64 bytes);
    void ended() { log.close(); core->entry(id); }  // closed first: Windows can change a file's time then. Read now, without the lock of
                                                    // the journal, so that the next measurement knows the record
    std::optional<BackupState> leftBehind(ItemOutcome& outcome) const;
};

std::unique_ptr<Operation> OperationJournal::begin(const OperationHeader& header, Status* status) {
    Core& core = *d->core;
    const auto refuse = [status](Status why) { give(status, std::move(why)); return nullptr; };
    const qint64 estimate = Core::estimate(header);
    if (header.itemCount > kMaxItemsPerOperation || estimate > limits().operationBytes)
        return refuse({Code::LimitExceeded, QString::fromLatin1(kTooLarge)});
    static std::atomic<quint32> counter{1};
    std::unique_ptr<Operation> operation(new Operation);
    const Status made = core.withRoom(estimate, kLockTimeoutMs, [&](qint64 spare) -> Status {
        auto& p = *operation->d;
        do p.id = (quint64(QRandomGenerator::system()->generate()) << 32) | counter++;
        while (p.id >> 32 == 0 || QFileInfo::exists(core.operationPath(p.id)));
        p.core = d->core; p.header = header; p.reserved = estimate;
        p.items.assign(header.itemCount, Operation::Private::NoIntent);
        p.lock = std::make_unique<FileLock>(core.lockPath(p.id));
        // The lock comes first, so no other process ever sees an operation file without an owner.
        const bool owned = p.lock->acquire(0);
        const bool created = owned && p.log.create(core.operationPath(p.id));
        // A grant for the earlier content of a sidecar, so that sealPreimage() needs no measurement of its own. It is a small part of what
        // is free, so it never takes the room from another operation, and a larger sidecar still asks.
        const qint64 ahead = header.kind == Kind::SidecarWrite ? std::min<qint64>(spare / kAheadShare, kMaxAhead) : 0;
        if (ahead >= kMinAhead) p.granted = ahead;
        Status why = created ? p.log.append(headerLine(p.id, header, now()) + (p.granted ? reserveLine(p.granted, now()) : QByteArray())) : Status{Code::Unwritable, QStringLiteral("the operation's record can't be created")};
        if (why.code == Code::Ok && syncFolder(core.dir) == Synced::No) why = {Code::Unwritable, QStringLiteral("the operation's record can't be synced to the disk")};
        if (why.code != Code::Ok) {
            const QString path = core.operationPath(p.id), lockPath = core.lockPath(p.id);
            operation.reset();
            if (created) QFile::remove(path);
            if (owned) QFile::remove(lockPath);
        }
        return why;
    }, header.kind == Kind::SidecarWrite);
    if (made.code != Code::Ok) return refuse(made);
    give(status, okStatus());
    return operation;
}

std::vector<OperationSummary> OperationJournal::list(std::size_t max, Status* status) const {
    Core& core = *d->core;
    bool whole = false;
    const Core::Preimages kept = core.preimages({}, &whole);    // before the records: an intent comes before its preimage
    struct Row { Core::Entry entry; bool running{}; };
    std::vector<Row> all;
    for (const quint64 id : core.ids()) all.push_back({core.entry(id)});
    give(status, whole ? okStatus() : Status{Code::Busy, QStringLiteral("the journal's folder can't be read right now")});
    const auto undecided = [](const Core::Entry& e) { return e.health != Health::Corrupt && !terminal(e.summary.state) && !e.summary.reconciled; };
    if (std::any_of(all.begin(), all.end(), [&](const Row& row) { return undecided(row.entry); })) {
        // The lock is only free for good while journal.lock is held; the record may have been finished since it was read.
        FileLock journalLock(core.dir + QStringLiteral("/journal.lock"));
        const bool locked = core.lockJournal(journalLock, kLockTimeoutMs, status);
        for (Row& row : all) if (undecided(row.entry)) row.running = !locked || !core.ownerGone(row.entry.summary.id.value);
    }
    std::vector<OperationSummary> shown;
    std::size_t history = 0;
    for (Row& row : all) {
        Core::Entry& e = row.entry;
        if (undecided(e) && !row.running) e = core.entry(e.summary.id.value);
        if (e.health == Health::Empty || e.health == Health::Missing) continue;
        OperationSummary& s = e.summary;
        if (undecided(e) && row.running) {
            s.notStarted += s.unknown;
            s.unknown = 0;
            s.inUse = true;
            s.waiting = e.scan && !e.scan->waiting.isEmpty();
        } else if (e.health != Health::Corrupt && !terminal(s.state)) {
            s.state = State::Interrupted;
            if (e.scan && !s.reconciled && Core::cutShort(*e.scan, kept.value(s.id.value))) { s.damaged = true; s.unknown += std::exchange(s.notStarted, 0); }
        }
        s.needsAttention = !(undecided(e) && row.running) && e.health != Health::Future && (s.damaged || !prunable(s, e.unresolved));
        shown.push_back(std::move(s));
    }
    bool stale = false;
    { const std::lock_guard guard(core.mutex); stale = core.indexStale > 0; }
    if (FileLock journalLock(core.dir + QStringLiteral("/journal.lock")); stale && core.lockJournal(journalLock, 0, nullptr)) core.saveIndex();
    std::sort(shown.begin(), shown.end(), [](const OperationSummary& a, const OperationSummary& b) {
        return std::tie(a.createdMs, a.id.value) > std::tie(b.createdMs, b.id.value);
    });
    const std::size_t attention = std::size_t(std::count_if(shown.begin(), shown.end(), [](const OperationSummary& s) { return s.needsAttention; }));
    std::erase_if(shown, [&](const OperationSummary& s) { return !s.needsAttention && ++history > max - std::min(max, attention); });
    return shown;
}

namespace detail {
std::shared_ptr<const Scan> Core::scanned(quint64 id) {
    if (const KnownRecord* const known = KnownRecord::here(); known && known->isStill(*this, id))
        if (auto scan = known->scan()) return scan;
    const QFileInfo info(operationPath(id));
    const qint64 stamp = info.lastModified().toMSecsSinceEpoch();
    const bool sure = sureOf(stamp, now());
    std::shared_ptr<const Scan> known;
    bool current = false;
    {
        const std::lock_guard guard(mutex);
        if (lastScan.id == id) { known = lastScan.scan; current = lastScan.sure && lastScan.stamp == stamp; }
        else if (const auto e = index.constFind(id); e != index.constEnd()) { known = e->scan; current = e->sure && e->stamp == stamp; }
        if (!known || !info.exists() || known->fileBytes > info.size()) known = nullptr;
        else if (known->fileBytes == info.size() && !current) known = nullptr;     // the same length again: only reading all of it tells
        current = current && known && known->fileBytes == info.size();
    }
    if (!current) known = std::make_shared<const Scan>(scanFile(info.filePath(), known.get()));
    const std::lock_guard guard(mutex);
    lastScan = {id, stamp, known, sure};
    return known;
}
}

struct OperationJournal::Listing { Core::Preimages preimages; bool whole{}; };
std::shared_ptr<const OperationJournal::Listing> OperationJournal::listing() const {
    auto now = std::make_shared<Listing>();
    now->preimages = d->core->preimages({}, &now->whole);
    return now;
}
const Core::Preimages* detail::listed(const OperationJournal::Listing* listing) { return listing && listing->whole ? &listing->preimages : nullptr; }

std::vector<OperationJournal::ItemRecord> OperationJournal::items(OperationId operation, quint32 first, std::size_t max, Status* status, bool openOnly) const {
    QFile file(d->core->operationPath(operation.value));
    const auto known = d->core->scanned(operation.value);
    const Scan& scan = *known;
    std::vector<ItemRecord> page;
    if (scan.health == Health::Missing || scan.health == Health::Empty) { give(status, conflict("no such operation")); return page; }
    if (scan.health == Health::Unreadable) { give(status, {Code::Busy, kNotNow}); return page; }
    bool damaged = scan.health == Health::Corrupt;
    auto it = std::lower_bound(scan.items.begin(), scan.items.end(), first, [](const ItemState& item, quint32 index) { return item.index < index; });
    const std::size_t count = std::min({max, kMaxIntentBatch, std::size_t(scan.items.end() - it)});
    if (count > 0) hook(Point::ReadPart, file.fileName());
    if (count > 0 && !file.open(QIODevice::ReadOnly)) { give(status, {Code::Busy, kNotNow}); return page; }
    for (; it != scan.items.end() && page.size() < count; ++it) {
        if (openOnly && it->outcome != Outcome::Unknown && it->outcome != Outcome::OriginalDisplaced) continue;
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
    if (!QFileInfo::exists(core.operationPath(operation.value))) return conflict("no such operation");
    Status status;
    auto owner = core.own(operation.value, &status);
    const Scan scan = scanFile(core.operationPath(operation.value));
    if (scan.health == Health::Corrupt) return {Code::Corrupt, QStringLiteral("the operation's record is damaged")};
    if (scan.health == Health::Unreadable) return {Code::Busy, kNotNow};
    if (scan.health != Health::Good) return conflict("no such operation, or a newer version wrote it");
    if (!owner && status.code != Code::Busy) return status;
    if (!owner || !core.mayRemove(operation.value, scan, Core::Why::Dismiss)) return conflict("the operation is unfinished, or it still keeps a file or its earlier content");
    return core.remove(operation.value, std::move(owner), Core::Why::Dismiss) ? okStatus() : Status{Code::Busy, QStringLiteral("the record is in use")};
}
Status OperationJournal::discard(OperationId operation, DiscardConsent consent, std::vector<BackupFinding>* found, std::stop_token cancel, std::optional<quint32> copies, std::optional<quint32> openCopies) {
    Core& core = *d->core;
    const quint64 id = operation.value;
    if (found) found->clear();
    if (!QFileInfo::exists(core.operationPath(id))) return conflict("no such operation");
    Status status;
    auto owner = core.own(id, &status);
    if (!owner) return status;
    const Scan scan = scanFile(core.operationPath(id));
    if (scan.health == Health::Unreadable) return {Code::Busy, kNotNow};
    if (!core.mayRemove(id, scan, Core::Why::Discard)) return conflict("a newer version wrote this record");
    const auto refuse = [&](const std::vector<HeldName>& names) {
        if (found) for (const HeldName& name : names) if (found->size() < std::size_t(kMaxBackupFindings)) found->push_back(damagedFinding(id, name, false));
        return Status{Code::Conflict, QStringLiteral("a file is still kept as ") + QDir::toNativeSeparators(names.front().path)};
    };
    // No consent helps: nobody can know what is there, and the drive may come back.
    const auto away = [&](const HeldName& name) {
        const BackupFinding finding = damagedFinding(id, name, true);
        if (found) found->push_back(finding);
        return Status{Code::Unwritable, finding.otherDrive ? finding.message : QStringLiteral("the folder can't be read right now: ") + QDir::toNativeSeparators(name.path)};
    };
    // Whatever stays unclear refuses: once the record is gone, nothing names the file any more.
    const HeldNames held = heldNames(core, id, scan, cancel);
    if (cancel.stop_requested()) return {Code::Cancelled, {}};
    if (held.unreadable) return {Code::Busy, kNotNow};
    if (!held.found.empty()) return refuse(held.found);
    if (held.away) return away(*held.away);
    if (held.lost) {
        if (consent != DiscardConsent::AcceptUnreadable)
            return {Code::Corrupt, QStringLiteral("part of the record can't be read, so it may have named a file that is kept under another name")};
        std::optional<HeldName> unsearched;
        const auto others = unclaimedFiles(core, id, scan, held.harmless, std::size_t(kMaxBackupFindings), &unsearched, cancel);
        if (cancel.stop_requested()) return {Code::Cancelled, {}};
        if (!others.empty()) return refuse(others);
        if (unsearched) return away(*unsearched);
    }
    if ((copies && *copies != held.copies) || (openCopies && *openCopies != held.openCopies)) return conflict("it keeps another number of copies");
    return core.remove(id, std::move(owner), Core::Why::Discard) ? okStatus() : Status{Code::Busy, QStringLiteral("the record is in use")};
}
std::vector<OperationJournal::KeptCopy> OperationJournal::keptCopies(OperationId operation, std::size_t max, const Listing* listing) const {
    Core& core = *d->core;
    const Core::Preimages* now = listed(listing);
    auto files = now ? now->value(operation.value) : core.preimages(operation.value).value(operation.value);
    if (files.empty()) return {};
    const auto known = core.scanned(operation.value);
    const Scan& scan = *known;
    const auto isOpen = [&scan](qint64 index) { return Core::openItem(scan, index); };
    std::sort(files.begin(), files.end(), [](const Core::Preimage& a, const Core::Preimage& b) { return a.index < b.index; });
    std::stable_partition(files.begin(), files.end(), [&](const Core::Preimage& p) { return isOpen(p.index); });
    QFile file(core.operationPath(operation.value));
    const bool readable = file.open(QIODevice::ReadOnly);
    std::vector<KeptCopy> kept;
    for (const Core::Preimage& p : files) {
        if (p.index < 0) continue;
        if (kept.size() >= max) break;
        KeptCopy copy{quint32(p.index), {}, p.bytes, isOpen(p.index)};
        QJsonObject o;
        ItemIntent intent;
        const auto item = std::lower_bound(scan.items.begin(), scan.items.end(), p.index, ByIndex{});
        if (readable && item != scan.items.end() && item->index == p.index && readRecordAt(file, item->intentAt, &o) && readIntent(o, &intent)) copy.original = intent.source.path;
        kept.push_back(std::move(copy));
    }
    return kept;
}

Operation::Operation() : d(std::make_unique<Private>()) {}
Operation::~Operation() = default;
Operation::Operation(Operation&&) noexcept = default;
Operation& Operation::operator=(Operation&&) noexcept = default;
OperationId Operation::id() const { return {d->id}; }
QString Operation::preimagePathFor(quint32 index) const { return d->core->preimagePath(d->id, index); }

Status Operation::recordIntents(const std::vector<ItemIntent>& intents) {
    if (terminal(d->state)) return conflict("the operation is finished");
    if (intents.size() > kMaxIntentBatch) return {Code::LimitExceeded, QStringLiteral("too many items in one batch")};
    QByteArray lines;
    std::vector<quint32> seen;
    QHash<QString, Where> places;
    const auto place = [&places](const QString& path) {
        const QString folder = folderOf(path);
        if (!places.contains(folder)) { quint64 volume{}; const bool there = folderVolume(folder, &volume) == Seen::Present; places[folder] = {there ? volume : 0, there ? mountPoint(folder) : QString(), {}}; }
        return places.value(folder);
    };
    for (const ItemIntent& intent : intents) {
        if (intent.index >= d->items.size() || d->items[intent.index] != Private::NoIntent
            || std::find(seen.begin(), seen.end(), intent.index) != seen.end()) return conflict("the item index is out of range or already used");
        if (const char* problem = intentProblem(intent, d->header, d->core->operationPath(d->id))) return conflict(problem);
        if (!intent.preimagePath.isEmpty() && intent.preimagePath != preimagePathFor(intent.index)) return conflict("the preimage must be in this journal");
        seen.push_back(intent.index);
        Where where = place(intent.target.isEmpty() ? intent.source.path : intent.target);
        where.sourceMount = place(intent.source.path).mount;
        lines += intentLine(intent, where);
    }
    if (intents.empty()) return okStatus();
    const qint64 wanted = d->log.size() + lines.size() + (d->outstanding + qint64(intents.size())) * kOutcomeReserve;
    if (wanted > limits().operationBytes) return {Code::LimitExceeded, QString::fromLatin1(kTooLarge)};
    if (wanted > d->reserved) {         // the plan's paths were longer than the header said
        const qint64 reserve = wanted + (1 << 20);
        const qint64 more = reserve - std::max(d->log.size(), Core::estimate(d->header));
        if (const Status status = d->core->withRoom(more, kLockTimeoutMs, [](qint64) { return okStatus(); }); status.code != Code::Ok) return status;
        d->reserved = reserve;
    }
    if (const Status status = d->log.append(lines); status.code != Code::Ok) return status;
    for (const quint32 index : seen) d->items[index] = Private::Intended;
    for (const ItemIntent& intent : intents) if (!intent.backupPath.isEmpty() || !intent.replacedPath.isEmpty()) d->holding.insert(intent.index, intent);
    d->outstanding += qint64(intents.size());
    d->batch = intents;
    d->sealed.clear();
    hook(Point::IntentsDurable, d->core->operationPath(d->id));
    return okStatus();
}

// Room for one more preimage. Measuring the journal looks at every record in it, so it is asked for the whole batch and as much again
// as the operation already uses: the number of measurements grows with the logarithm of the item count. The grant is written to the
// record before journal.lock is released, so other processes count it.
Status Operation::Private::reserve(qint64 bytes) {
    if (preimages + bytes <= granted) return okStatus();
    qint64 rest = 0;
    for (const ItemIntent& intent : batch) if (!intent.preimagePath.isEmpty() && items[intent.index] == Intended) rest += intent.source.bytes;
    qint64 wanted = preimages + std::max(rest, bytes) - granted;
    const auto grant = [&](qint64 spare) {          // the extra never prunes history for what may not be needed
        const qint64 total = granted + wanted + std::min(spare / 2, std::max<qint64>(preimages, 1 << 20));
        const Status status = log.append(reserveLine(total, now()));
        if (status.code == Code::Ok) granted = total;
        return status;
    };
    core->entry(id);            // read now, without the lock: it has grown since it was measured
    Status status = core->withRoom(wanted, kLockTimeoutMs, grant);
    if (status.code == Code::LimitExceeded && rest > bytes) {
        wanted = preimages + bytes - granted;
        status = core->withRoom(wanted, kLockTimeoutMs, grant);
    }
    return status.code == Code::LimitExceeded ? Status{status.code, QStringLiteral("the journal has no room for a copy of the file")} : status;
}

Status Operation::sealPreimage(quint32 index) {
    const auto intent = std::find_if(d->batch.begin(), d->batch.end(), [index](const ItemIntent& i) { return i.index == index; });
    if (terminal(d->state) || intent == d->batch.end() || !inPlace(intent->kind) || d->items[index] != Private::Intended)
        return conflict("the item has nothing to seal now");
    const TargetSnapshot& source = intent->source;
    const auto result = look(intent->partialPath).seen == Seen::Present ? hashFile(intent->partialPath, {}) : std::nullopt;
    if (!result) return conflict("the new content is not at its temporary name");
    if (intent->preimagePath.isEmpty()) {
        if (look(source.path).seen != Seen::Absent) return conflict("the file changed after it was planned");
        // Not synced: if a power cut loses this line, the item is reported as unknown. Nothing of the user's depends on it.
        return d->log.append(preimageLine(index, {}, 0, *result), false);
    }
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
    if (syncFolder(d->core->dir) == Synced::No) return drop(Code::Unwritable, QStringLiteral("the copy of the file can't be synced to the disk"));
    hook(Point::PreimageCopied, to.fileName());
    d->preimages += copied;
    // The record is synced too, before the caller may touch the original (R3-N7): a preimage without it can't be told from half a copy.
    const QByteArray sha256 = hash.result().toHex();
    if (const Status status = d->log.append(preimageLine(index, sha256, copied, *result)); status.code != Code::Ok) return status;
    d->sealed.insert(index, {sha256, *result});
    hook(Point::PreimageDurable, to.fileName());
    return okStatus();
}

Status Operation::removeBackup(quint32 index) {
    const auto intent = std::find_if(d->batch.begin(), d->batch.end(), [index](const ItemIntent& i) { return i.index == index; });
    if (terminal(d->state) || intent == d->batch.end() || !d->sealed.contains(index) || d->items[index] != Private::Intended)
        return conflict("the item has no sealed copy to compare with");
    const quint64 volume = intent->source.identity.volume;
    const Look held = look(intent->backupPath, volume), name = look(intent->target, volume);
    if (held.seen == Seen::Absent) return okStatus();
    if (held.seen != Seen::Present || name.seen != Seen::Present || name.now.kind != TargetKind::File || name.now.link)
        return conflict("the new file is not at its name");
    // After a replace that failed half way, another program's file may have the name, and the held file may be all that is left.
    const Private::Sealed sealed = d->sealed.value(index);
    const auto content = hashFile(intent->target, {});
    if (!content) return {Code::Busy, QStringLiteral("the file at the name can't be read now")};
    if (*content != sealed.result) return conflict("the new file is not at its name");
    return removeIfContent(intent->backupPath, sealed.original);
}

// A finished operation is never searched for held files, which would wake every drive it touched at each start. So a file that the
// item left at a held name is noticed here, while its folder is in use.
std::optional<BackupState> Operation::Private::leftBehind(ItemOutcome& outcome) const {
    const auto intent = holding.constFind(outcome.index);
    if (intent == holding.constEnd() || outcome.outcome == Outcome::Unknown || outcome.outcome == Outcome::OriginalDisplaced) return std::nullopt;
    const TargetSnapshot& original = intent->overwritten ? *intent->overwritten : intent->source;
    for (const QString& path : {intent->backupPath, intent->replacedPath}) {
        if (path.isEmpty() || look(path, original.identity.volume).seen == Seen::Absent) continue;
        if (outcome.outcome != Outcome::Done && look(original.path, original.identity.volume).seen != Seen::Present) {
            outcome.outcome = Outcome::OriginalDisplaced;       // the next start looks again, and puts it back if it is away
            return std::nullopt;
        }
        return BackupState::TargetOccupied;
    }
    return std::nullopt;
}

Status Operation::recordOutcomes(const std::vector<ItemOutcome>& outcomes) {
    QByteArray lines;
    std::vector<quint32> seen;
    seen.reserve(outcomes.size());
    std::vector<Outcome> seenAs;        // as recorded
    for (ItemOutcome outcome : outcomes) {
        // Pending would claim that an item that may have run never did; only reconcile can establish that.
        if (outcome.index >= d->items.size() || d->items[outcome.index] == Private::NoIntent || d->items[outcome.index] == Private::Decided
            || outcome.outcome == Outcome::Pending) return conflict("the item has no intent, or its outcome is already recorded");
        seen.push_back(outcome.index);
        if (outcome.outcome != Outcome::Done) outcome.undo = 0;
        outcome.message.truncate(kMaxMessage);
        const auto held = d->leftBehind(outcome);
        for (QString* token : {&outcome.trashToken, &outcome.overwrittenTrashToken}) if (token->size() > kMaxToken) token->clear();
        lines += outcomeLine(outcome, held, now());
        seenAs.push_back(outcome.outcome);
    }
    std::sort(seen.begin(), seen.end());
    if (std::adjacent_find(seen.begin(), seen.end()) != seen.end()) return conflict("an item has two outcomes");
    if (seen.empty()) return okStatus();
    const Status status = d->log.append(lines);
    if (terminal(d->state)) d->ended();         // a late one
    if (status.code != Code::Ok) return status;
    for (std::size_t i = 0; i < outcomes.size(); ++i) {
        const quint32 index = outcomes[i].index;
        auto& progress = d->items[index];
        if (progress == Private::Intended) --d->outstanding;
        progress = seenAs[i] == Outcome::Unknown || seenAs[i] == Outcome::OriginalDisplaced ? Private::Undecided : Private::Decided;
        if (progress == Private::Decided) d->holding.remove(index);
    }
    return okStatus();
}

Status Operation::setState(State state) {
    if (terminal(d->state)) return conflict("the operation is finished");
    if (state == State::Open || state == State::Interrupted) return conflict("a service can't set this state");
    if (const Status status = d->log.append(stateLine(state, false, now())); status.code != Code::Ok) return status;
    d->state = state;
    if (!terminal(state)) return okStatus();
    d->ended();
    // Keep the history bounded; if another window has the journal, the next begin() does it. A sidecar write has had its place since begin().
    if (d->header.kind != Kind::SidecarWrite) d->core->withRoom(0, 200, [](qint64) { return okStatus(); });
    return okStatus();
}
}
