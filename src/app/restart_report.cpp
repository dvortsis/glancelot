#include "restart_report.hpp"
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"
#include "mutation_journal.hpp"
#include "name_guard.hpp"
#include "shared_file_read.hpp"
#include "../core/link_policy.hpp"
#include "../core/read_target.hpp"
#include "../core/system_path.hpp"
#include "glancelot/operation_journal.hpp"
#include "glancelot/platform_integration.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QSaveFile>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QtConcurrentRun>
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <set>
#include <stop_token>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace glancelot {
namespace {
using journal::BackupFinding;
using journal::BackupState;
using journal::Code;
using journal::OperationId;
using journal::OperationJournal;

// The journal of this process, opened by whichever worker needs it first. A folder that can't be opened is tried again at the next use:
// a drive or a profile may come back. It owns all it uses, so a worker that is stuck can keep it.
class Opener {
public:
    Opener(QString directory, std::shared_ptr<TrashBackend> trash) : directory_(std::move(directory)), trash_(std::move(trash)) {}
    const QString& directory() const { return directory_; }
    std::shared_ptr<OperationJournal> get() {
        const std::lock_guard lock(mutex_);
        if (!journal_) journal_ = OperationJournal::open(directory_, nullptr, trash_.get());
        return journal_;
    }
    // Nothing was ever recorded here: the folder doesn't exist, and nothing speaks against making it. Then there is nothing to look at, and
    // looking doesn't make the folder: somebody who only views photos gets no new files.
    bool neverUsed() {
        const std::lock_guard lock(mutex_);
        if (journal_) return false;
        for (QString path = directory_;;) {
            const QFileInfo at(path);
            if (at.exists()) return path != directory_ && at.isDir() && at.isWritable();
            const QString up = at.path();
            if (at.isSymLink() || at.isJunction() || up == path) return false;     // its target or its drive is away
            path = up;
        }
    }
private:
    const QString directory_;
    const std::shared_ptr<TrashBackend> trash_;                 // before the journal, which uses it
    std::mutex mutex_;
    std::shared_ptr<OperationJournal> journal_;
};
// The way from a file service's worker to the report, which may be gone by then.
struct Bell {
    std::mutex mutex;
    RestartReport* report{};
    void ring() {
        const std::lock_guard lock(mutex);
        if (report) QMetaObject::invokeMethod(report, &RestartReport::journalFull, Qt::QueuedConnection);
    }
    void takeDown() { const std::lock_guard lock(mutex); report = nullptr; }
};
class OpenedOnFirstUse final : public mutation_journal::Journal {
public:
    OpenedOnFirstUse(std::shared_ptr<Opener> opener, std::shared_ptr<Bell> bell) : opener_(std::move(opener)), bell_(std::move(bell)) {}
    journal::Status probe() override { return now()->probe(); }
    std::unique_ptr<mutation_journal::Record> begin(const journal::OperationHeader& header, journal::Status* status) override { return now()->begin(header, status); }
    QString reason(const journal::Status& refusal) const override {
        const QString why = now()->reason(refusal);
        if (why == QLatin1String("journal-full")) bell_->ring();
        return why;
    }
    copy_safety::Unnamed unnamedNow() const override { return now()->unnamedNow(); }
private:
    std::shared_ptr<mutation_journal::Journal> now() const { return mutation_journal::adapt(opener_->get(), opener_->directory()); }
    std::shared_ptr<Opener> opener_;
    std::shared_ptr<Bell> bell_;
};

QString kindName(journal::Kind kind) {
    switch (kind) {
    case journal::Kind::Trash: return QStringLiteral("trash");
    case journal::Kind::Copy: return QStringLiteral("copy");
    case journal::Kind::Move: return QStringLiteral("move");
    case journal::Kind::Rename: case journal::Kind::BatchRename: return QStringLiteral("rename");
    case journal::Kind::CreateFolder: return QStringLiteral("folder");
    default: return QStringLiteral("sidecar");
    }
}
QString codeName(Code code) {
    switch (code) {
    case Code::Ok: return QStringLiteral("ok");
    case Code::Busy: return QStringLiteral("busy");
    case Code::Unwritable: return QStringLiteral("unwritable");
    case Code::Corrupt: return QStringLiteral("damaged");
    case Code::LimitExceeded: return QStringLiteral("full");
    case Code::Conflict: return QStringLiteral("conflict");
    case Code::Cancelled: return QStringLiteral("cancelled");
    case Code::Unconfirmed: return QStringLiteral("unconfirmed");
    }
    return QStringLiteral("conflict");
}
QString idText(OperationId id) { return QString::number(id.value, 16); }
QString fileNameOf(const QString& path) { return path.isEmpty() ? QString() : QFileInfo(path).fileName(); }

// What was announced and seen, so that no later start says it again: one line for each thing, "<operation> <what>". Without the file
// everything is new. Only an operation's own thing is in its line, so that the lines of one that can't be looked at now can be kept.
using Marks = QSet<QByteArray>;
QString announcedPath(const QString& directory) { return directory + QStringLiteral("/announced.txt"); }
QByteArray markPrefix(OperationId id) { return idText(id).toLatin1() + ' '; }
QByteArray mark(OperationId id, quint32 index, const char* what, const QString& path = {}) {
    const QString text = QStringLiteral("%1 %2 %3").arg(index).arg(QLatin1String(what), path);
    return markPrefix(id) + QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex().first(32);
}
Marks readMarks(const QString& directory) {
    Marks lines;
    QFile file(announcedPath(directory));
    if (file.open(QIODevice::ReadOnly)) for (const QByteArray& line : file.read(1 << 24).split('\n')) if (!line.isEmpty()) lines.insert(line);
    return lines;
}
bool writeMarks(const QString& directory, const Marks& lines) {
    QSaveFile file(announcedPath(directory));
    if (!file.open(QIODevice::WriteOnly)) return false;
    for (const QByteArray& line : lines) file.write(line + '\n');
    return file.commit();
}

// Of a whole operation, because Discard removes all of them. -1: not known now.
struct Copies { int all{-1}, open{-1}; };
QVariantMap row(OperationId id, const char* type, const char* state, quint32 index, const QString& original, const QString& path, Copies copies) {
    return {{"operation", idText(id)}, {"index", int(index)}, {"type", QLatin1String(type)}, {"state", QLatin1String(state)}, {"name", fileNameOf(original)},
            {"path", QDir::toNativeSeparators(path)}, {"original", QDir::toNativeSeparators(original)},
            {"canPutBack", false}, {"canTrash", false}, {"canSaveCopy", false}, {"copies", copies.all}, {"openCopies", copies.open}, {"otherDrive", false}, {"seen", false}, {"mark", QString()},
            {"temporaries", -1}, {"temporary", QString()}, {"folder", QString()}, {"driveError", false}};
}
// Of a row about a file. The same words come back with an action, so that it only does what the person saw.
const char* fileState(const BackupFinding& f, bool damaged) {
    if (copy_safety::isTemporaryName(fileNameOf(f.backupPath))) return damaged ? "damaged" : "";
    switch (f.state) {
    case BackupState::RestoreFailed: return "free";
    case BackupState::TargetOccupied: case BackupState::TrashFailed: return "occupied";
    case BackupState::IdentityMismatch: return "changed";
    default: return damaged ? "damaged" : "later";
    }
}
QVariantMap fileRow(const BackupFinding& f, bool damaged, Copies copies) {
    const bool partial = copy_safety::isTemporaryName(fileNameOf(f.backupPath));
    QVariantMap r = row(f.operation, partial ? "partial" : "file", fileState(f, damaged), f.index, f.targetPath, f.backupPath, copies);
    r["canPutBack"] = !partial && f.state == BackupState::RestoreFailed;
    r["canTrash"] = !partial && f.state != BackupState::RecordDamaged;      // only an item of a healthy record can be acted on
    return r;
}
// What the record says of an earlier version of an XMP sidecar: the change has a clear result, and the journal has a copy of that version.
bool isEarlierSidecar(const OperationJournal::ItemRecord& item) {
    const journal::ItemIntent& i = item.intent;
    return i.kind == journal::Kind::SidecarWrite && item.outcome && (item.outcome->outcome == journal::Outcome::Done || item.outcome->outcome == journal::Outcome::Failed)
        && !i.backupPath.isEmpty() && !i.preimagePath.isEmpty() && i.target.endsWith(QLatin1String(".xmp"), Qt::CaseInsensitive);
}
QSet<quint32> earlierSidecars(const OperationJournal& journal, OperationId id, const std::stop_token& cancel) {
    QSet<quint32> found;
    for (quint32 first = 0; !cancel.stop_requested();) {
        journal::Status status;
        const auto page = journal.items(id, first, journal::kMaxIntentBatch, &status);
        if (status.code != Code::Ok || page.empty()) break;
        for (const auto& item : page) if (isEarlierSidecar(item)) found.insert(item.intent.index);
        first = page.back().intent.index + 1;
    }
    return found;
}
// The items of an operation without a clear result: the first one with a temporary name, or else the first one, and how many have such a
// name, as `temporaries` of a row. Usually all of them have one or none has, so a few pages are enough.
struct OpenItems { int temporaries{0}; quint32 index{}; QString original, temporary; };
OpenItems openItems(const OperationJournal& journal, OperationId id, const std::stop_token& cancel) {
    constexpr int kMaxPages = 16;
    OpenItems open;
    bool all = false;
    quint32 first = 0;
    for (int n = 0; n < kMaxPages && !all && !cancel.stop_requested(); ++n) {
        journal::Status status;
        const auto page = journal.items(id, first, journal::kMaxIntentBatch, &status, true);
        for (const auto& item : page) {
            const QString& name = !item.intent.backupPath.isEmpty() ? item.intent.backupPath : item.intent.partialPath;
            if (open.original.isEmpty() || (open.temporary.isEmpty() && !name.isEmpty())) {
                open.index = item.intent.index;
                open.original = item.intent.source.path;
                open.temporary = name;
            }
            if (!name.isEmpty() && ++open.temporaries == 2) return open;
        }
        if (status.code != Code::Ok) break;
        all = page.empty();
        if (!all) first = page.back().intent.index + 1;
    }
    if (!all) open.temporaries = open.temporaries > 0 ? 2 : -1;
    return open;
}
// A record that names no file that is there now, but leaves a result open.
QVariantMap unclearRow(const journal::OperationSummary& s, const OpenItems& open, bool later, Copies copies) {
    QVariantMap r = row(s.id, "unclear", later ? "later" : "", open.index, open.original, open.temporary, copies);
    r["kind"] = kindName(s.header.kind);
    return r;
}

// What one operation has, as it was last looked at. What was seen isn't part of it, because that changes without another look.
struct Row {
    QVariantMap value;
    QByteArray about;               // its mark
    std::vector<QByteArray> before; // for a drive that is away: the marks that the same thing has when it can be read
};
struct Piece {
    quint64 revision{};
    bool damaged{}, checked{};
    bool waiting{};                 // something in it can't be looked at now
    bool busy{};                    // nor can its record, so this says nothing and is never used again
    std::vector<Row> rows, versions;
    std::optional<Row> unclear;
    int notListed{}, moreVersions{};
    Marks marks;                    // of the operation as a whole
};
// `checked`: the start-up check has run, so what it left open couldn't be settled. Null: nothing to list, or stopped.
std::optional<Piece> lookAt(const OperationJournal& journal, const journal::OperationSummary& s, const OperationJournal::Listing* listing, bool checked, const std::stop_token& cancel) {
    Copies count;
    const auto record = [&](const char* state, quint32 index = 0, const QString& original = {}, const QString& path = {}) {
        QVariantMap r = row(s.id, "record", state, index, original, path, count);
        r["kind"] = kindName(s.header.kind);
        return r;
    };
    Piece piece;
    piece.revision = s.revision; piece.damaged = s.damaged; piece.checked = checked;
    const auto inUse = [&](const QByteArray& about) {
        piece.waiting = piece.busy = true;
        piece.rows.push_back({record(s.damaged ? "damaged" : "busy"), about, {}});
        return piece;
    };
    if (s.inUse) return inUse({});
    journal::Status status;
    const auto held = journal.stillHeld(s.id, &status, cancel, std::size_t(RestartReport::maxKept), listing);
    if (cancel.stop_requested() || status.code == Code::Conflict) return {};        // gone meanwhile, or a newer version's
    if (status.code == Code::Busy && !s.needsAttention) return {};                  // a window runs it
    const auto copies = journal.keptCopies(s.id, std::size_t(-1), listing);
    const bool damaged = s.damaged || held.partLost, settled = s.reconciled || damaged;
    const QByteArray broken = damaged ? mark(s.id, 0, "damaged") : QByteArray(), open = settled ? mark(s.id, 0, "unclear") : mark(s.id, 0, "waiting");
    if (status.code != Code::Ok) return inUse(broken);
    count = {int(held.copies), int(held.openCopies)};
    if (damaged) piece.marks.insert(broken);
    else if (s.unknown > 0 && (settled || checked)) piece.marks.insert(open);
    // For the question before Discard, which isn't offered beside a file or a place that is away.
    const bool unclear = s.unknown || s.displaced, asks = held.files.empty() && !held.away;
    const OpenItems items = asks && (unclear || damaged) ? openItems(journal, s.id, cancel) : OpenItems{asks ? 0 : -1, 0, {}, {}};
    const auto withNames = [&items](QVariantMap r) {
        r["temporaries"] = items.temporaries;
        r["temporary"] = QDir::toNativeSeparators(items.temporary);
        return r;
    };
    const bool versions = !damaged && s.header.kind == journal::Kind::SidecarWrite && !held.files.empty();
    const QSet<quint32> earlier = versions ? earlierSidecars(journal, s.id, cancel) : QSet<quint32>();
    for (const BackupFinding& f : held.files) {
        QVariantMap r = fileRow(f, damaged, count);
        if (f.state == BackupState::TargetOccupied && earlier.contains(f.index)) r["folder"] = QDir::toNativeSeparators(QFileInfo(f.targetPath).path());
        piece.rows.push_back({std::move(r), mark(s.id, f.index, "held", f.backupPath), {}});
    }
    piece.notListed = int(held.notListed);
    for (const auto& c : copies) {
        if (!c.open && piece.versions.size() >= std::size_t(RestartReport::kMaxRows)) { ++piece.moreVersions; continue; }
        QVariantMap r = withNames(row(s.id, "copy", c.open ? "open" : "done", c.index, c.original, {}, count));
        r["canSaveCopy"] = true;
        if (c.open) piece.rows.push_back({std::move(r), damaged ? broken : open, {}}); else piece.versions.push_back({std::move(r), {}, {}});
    }
    if (held.away) {
        // Its own mark, so that the file is announced when the drive is back.
        const QString& path = held.away->backupPath;
        piece.waiting = true;
        piece.rows.push_back({record("away", held.away->index, held.away->targetPath, path), mark(s.id, held.away->index, "away", path), {mark(s.id, held.away->index, "held", path)}});
        piece.rows.back().value["otherDrive"] = held.away->otherDrive;
        // The result itself was seen, and that its drive is gone now is nothing new about it.
        if (settled) piece.rows.back().before.push_back(damaged ? broken : open);
    } else if (piece.rows.empty()) {
        if (damaged) piece.rows.push_back({record("damaged"), broken, {}});
        else if (unclear && (s.reconciled || checked)) piece.unclear = Row{withNames(unclearRow(s, items, !s.reconciled && !held.renumbered, count)), open, {}};
    }
    if (cancel.stop_requested()) return {};
    return piece;
}

struct Kept {
    QVariantList rows, unclear;
    int files{}, versions{};        // not listed
    int allVersions{};
    Marks marks;                    // everything in the list, also what isn't listed
    bool same(const Kept& o) const { return rows == o.rows && unclear == o.unclear && files == o.files && versions == o.versions; }
    QSet<QByteArray> waiting;       // prefixes of operations that can't be looked at now: what was seen of them before still counts
};
using Pieces = std::vector<std::pair<OperationId, std::shared_ptr<const Piece>>>;       // newest first
Kept assemble(const Pieces& pieces, const Marks& seen) {
    Kept kept;
    QHash<QString, bool> failing;   // folders; asked with each look, because that can change without any record
    const auto add = [&](QVariantList& list, int room, int& rest, const Row& r) {
        const auto same = std::find_if(r.before.begin(), r.before.end(), [&seen](const QByteArray& mark) { return seen.contains(mark); });
        const QByteArray& about = same != r.before.end() ? *same : r.about;         // seen before, it stays seen while the drive is away
        if (!about.isEmpty()) kept.marks.insert(about);
        if (list.size() >= room) { ++rest; return; }
        QVariantMap value = r.value;
        value["seen"] = !about.isEmpty() && seen.contains(about);
        value["mark"] = QString::fromLatin1(about);
        if (const QString folder = value["folder"].toString(); !folder.isEmpty()) {
            auto error = failing.constFind(folder);
            if (error == failing.cend()) error = failing.insert(folder, copy_safety::isInUnsavedFolder(QDir::fromNativeSeparators(folder)));
            value["driveError"] = *error;
        }
        list.append(std::move(value));
    };
    for (const auto& [id, piece] : pieces) {
        kept.marks.unite(piece->marks);
        if (piece->waiting) kept.waiting.insert(markPrefix(id));
        kept.files += piece->notListed;
        // The first one has a place in any case: without a row nobody could let go of the operation.
        for (const Row& r : piece->rows) add(kept.rows, &r == piece->rows.data() ? std::numeric_limits<int>::max() : RestartReport::maxKept, kept.files, r);
        if (piece->unclear) add(kept.unclear, std::numeric_limits<int>::max(), kept.files, *piece->unclear);
    }
    // Last, and only as far as there is room.
    for (const auto& [id, piece] : pieces) {
        kept.allVersions += int(piece->versions.size()) + piece->moreVersions;
        kept.versions += piece->moreVersions;
        for (const Row& r : piece->versions) add(kept.rows, RestartReport::kMaxRows, kept.versions, r);
    }
    return kept;
}

// The worker's own, and only it touches them.
struct Memory {
    bool checked{};
    Pieces pieces;
    bool partly{};                  // the last look couldn't read something just now
    bool running{};                 // it left out an operation that a window seems to run. That can also be another window's check
};
// Which operations to look at again. The others are taken from the last look, unless their record has changed.
struct Again {
    bool all{true};
    QSet<quint64> only{};
};
void look(OperationJournal& journal, Memory& memory, Again again, const std::stop_token& cancel) {
    QHash<quint64, std::shared_ptr<const Piece>> last;
    for (const auto& [id, piece] : memory.pieces) last.insert(id.value, piece);
    journal::Status status;
    bool partly = false, running = false;
    std::shared_ptr<const OperationJournal::Listing> listing;
    Pieces pieces;
    for (const journal::OperationSummary& s : journal.list(std::numeric_limits<std::size_t>::max(), &status)) {
        if (cancel.stop_requested()) return;
        std::shared_ptr<const Piece> piece = last.value(s.id.value);
        // Whoever began an operation that a check has left open, or that was in the list, is gone. So it doesn't run: somebody looks at it.
        if (s.inUse && !s.waiting && !piece) { running = true; continue; }
        if (!s.inUse && !s.needsAttention && s.heldBackups == 0 && s.displaced == 0) continue;
        if (again.all || again.only.contains(s.id.value)) piece = nullptr;
        if (!piece || piece->busy || piece->revision != s.revision || piece->damaged != s.damaged || piece->checked != memory.checked) {
            if (!listing) listing = journal.listing();
            auto fresh = lookAt(journal, s, listing.get(), memory.checked, cancel);
            if (cancel.stop_requested()) return;
            if (!fresh) continue;
            piece = std::make_shared<const Piece>(std::move(*fresh));
        }
        partly |= piece->busy;
        pieces.emplace_back(s.id, std::move(piece));
    }
    memory.pieces = std::move(pieces);
    memory.partly = partly || status.code != Code::Ok;
    memory.running = running;
}

struct Checked {
    QVariantMap report;             // empty when there is nothing new
    Marks announced;                // what to remember once it was shown
};
// Whether a folder is among the items, or one that lies in a folder. A long record isn't read whole for it.
bool withFolders(const OperationJournal& journal, const journal::OperationSummary& s, const std::stop_token& cancel) {
    constexpr int kMaxPages = 64;
    const QString destination = QDir::cleanPath(s.header.destination);
    quint32 first = 0;
    for (int n = 0; n < kMaxPages && !cancel.stop_requested(); ++n) {
        journal::Status status;
        const auto page = journal.items(s.id, first, journal::kMaxIntentBatch, &status);
        if (status.code != Code::Ok) return true;
        if (page.empty()) return false;
        for (const auto& item : page)
            if ((item.intent.source.kind == TargetKind::Folder && !item.intent.source.link) || QDir::cleanPath(QFileInfo(item.intent.target).path()) != destination) return true;
        first = page.back().intent.index + 1;
    }
    return true;
}
// Photos that an interrupted rename or move parted from their .xmp files. The app lists no .xmp files, so nobody would see it. Asks the disk
// about the few files in question only, which the check has just done as well. Reads the whole record: what stopped last is at its end.
struct Apart { QVariantList rows; int notListed{}; };
Apart apartFrom(const OperationJournal& journal, const journal::OperationSummary& s, const std::stop_token& cancel) {
    using namespace assets::detail;
    struct Photo { QString was, now; };
    std::vector<Photo> photos;
    std::vector<QString> ratings;                               // .xmp files that didn't go
    QSet<QString> recorded;                                     // .xmp files
    QString last;
    quint32 first = 0;
    for (;;) {
        if (cancel.stop_requested()) return {};
        journal::Status status;
        const auto page = journal.items(s.id, first, journal::kMaxIntentBatch, &status);
        for (const auto& item : page) {
            const QString path = QDir::cleanPath(item.intent.source.path), target = QDir::cleanPath(item.intent.target);
            const bool done = item.outcome && item.outcome->outcome == journal::Outcome::Done;
            last.clear();
            if (item.intent.source.kind == TargetKind::Folder) continue;
            if (namedAsSidecar(nativePath(path))) { recorded.insert(path); if (!done) ratings.push_back(path); }
            else if (done && !neverHasSidecar(nativePath(path))) { photos.push_back({path, target}); last = path; }
        }
        if (status.code != Code::Ok || page.empty()) break;
        first = page.back().intent.index + 1;
    }
    // The record is written some files ahead. It can end with a photo whose .xmp files are only in the next part.
    if (!last.isEmpty() && first < s.header.itemCount && s.header.scope != scopeName(assets::Scope::FileOnly) && !namedAsVideo(nativePath(last))) {
        const QFileInfo photo(last);
        for (const QString& name : {splitAssetName(photo.fileName(), assets::SidecarStyle::None).stem, photo.fileName()})
            if (const QString path = photo.path() + QLatin1Char('/') + name + QStringLiteral(".xmp"); !recorded.contains(path)) ratings.push_back(path);
    }
    Apart apart;
    std::unordered_map<std::string, std::vector<std::size_t>> called; // by what they are called, because both lists can be long
    for (std::size_t i = 0; i < ratings.size(); ++i) called[sidecarKeyOf(nativePath(ratings[i]))].push_back(i);
    if (called.empty()) return apart;
    std::set<std::size_t> named;                                // each .xmp file once, with the first photo that it is for
    for (const Photo& photo : photos) {
        if (cancel.stop_requested()) return {};
        const auto was = sidecarKeysOf(nativePath(photo.was)), is = sidecarKeysOf(nativePath(photo.now));
        std::set<std::size_t> own;                              // in the order of the record
        for (const std::string& key : was)
            if (const auto some = called.find(key); some != called.end() && key != is[0] && key != is[1]) own.insert(some->second.begin(), some->second.end());
        QStringList names;
        QString where;
        for (const std::size_t i : own) {
            const QString& path = ratings[i];
            if (named.contains(i)) continue;
            if (copy_safety::presenceOf(path) != copy_safety::Presence::Present || copy_safety::presenceOf(photo.now) != copy_safety::Presence::Present) continue;
            named.insert(i);
            names << fileNameOf(path);
            if (where.isEmpty()) where = path;
        }
        if (names.isEmpty()) continue;
        if (apart.rows.size() >= RestartReport::kMaxApart) { ++apart.notListed; continue; }
        apart.rows.append(QVariantMap{{"photo", fileNameOf(photo.now)}, {"photoFolder", QDir::toNativeSeparators(QFileInfo(photo.now).path())}, {"ratings", names},
                                      {"folder", QDir::toNativeSeparators(QFileInfo(where).path())}, {"path", QDir::toNativeSeparators(where)}});
    }
    return apart;
}
Checked describe(const OperationJournal& journal, const OperationJournal::ReconcileReport& report, const Kept& kept, const Marks& before, const std::stop_token& cancel) {
    constexpr int kMaxPaths = 20;
    Checked checked;
    QVariantList operations, restored;
    for (const BackupFinding& f : report.backups)
        if (f.state == BackupState::Restored && restored.size() < RestartReport::kMaxRows) restored.append(QVariantMap{{"name", fileNameOf(f.targetPath)}, {"path", QDir::toNativeSeparators(f.targetPath)}});
    int allRestored = 0;
    for (const auto& r : report.operations) allRestored += int(r.backupsRestored);
    checked.announced = kept.marks;
    for (const QByteArray& line : before) if (kept.waiting.contains(line.first(line.indexOf(' ') + 1))) checked.announced.insert(line);
    // An open result is said until somebody has seen it, also one that waits for a drive; the engine tells it only once.
    std::vector<OperationJournal::Reconciled> interrupted = report.operations;
    QHash<quint64, journal::OperationSummary> known;
    for (auto& s : journal.list(std::numeric_limits<std::size_t>::max())) {
        const QByteArray open = mark(s.id, 0, s.reconciled ? "unclear" : "waiting");
        if (kept.marks.contains(open) && !before.contains(open) && std::none_of(interrupted.begin(), interrupted.end(), [&s](const auto& r) { return r.id == s.id; })) {
            OperationJournal::Reconciled again;
            again.id = s.id;
            again.stillUnknown = s.unknown;
            again.unreachable = s.reconciled ? 0 : s.unknown;
            interrupted.push_back(again);
        }
        known.insert(s.id.value, std::move(s));
    }
    if (interrupted.empty() && before.contains(kept.marks)) return {};      // a file that was put back comes with its operation
    for (const auto& r : interrupted) {
        if (operations.size() >= RestartReport::kMaxOperations || cancel.stop_requested()) break;
        const auto s = known.constFind(r.id.value);
        const bool listed = s != known.constEnd() && !s->inUse;
        // Also what an earlier check couldn't move back, so that the four numbers are all of its items.
        const int unknown = listed ? int(s->unknown + s->displaced) : int(r.stillUnknown);
        QStringList paths;
        QString folder = listed ? s->header.destination : QString();
        if (listed && unknown > 0)
            for (const auto& item : journal.items(r.id, 0, kMaxPaths, nullptr, true)) paths << QDir::toNativeSeparators(item.intent.source.path);
        if (listed && folder.isEmpty())
            for (const auto& item : journal.items(r.id, 0, 1, nullptr)) folder = QFileInfo(item.intent.source.path).path();
        // Only a copy or a move counts what is in a folder.
        const bool counted = listed && (s->header.kind == journal::Kind::Copy || s->header.kind == journal::Kind::Move);
        operations.append(QVariantMap{{"withFolders", counted && s->done > 0 && s->notStarted > 0 && withFolders(journal, *s, cancel)}, {"kind", listed ? kindName(s->header.kind) : QString()}, {"folder", QDir::toNativeSeparators(folder)},
                                      {"done", listed ? s->done : r.resolvedDone}, {"failed", listed ? s->failed : 0}, {"notStarted", listed ? s->notStarted : r.notStarted},
                                      {"unknown", unknown}, {"unreachable", r.unreachable}, {"unknownPaths", paths}});
        if (listed && s->done > 0 && s->notStarted + s->failed > 0 && (s->header.kind == journal::Kind::Rename || s->header.kind == journal::Kind::Move))
            if (const Apart apart = apartFrom(journal, *s, cancel); !apart.rows.isEmpty()) {
                QVariantMap row = operations.back().toMap();
                row.insert(QStringLiteral("apart"), apart.rows);
                row.insert(QStringLiteral("apartNotListed"), apart.notListed);
                operations.back() = row;
            }
    }
    checked.report = {{"operationsNotListed", int(interrupted.size()) - int(operations.size())}, {"operations", operations}, {"restored", restored},
                      {"restoredNotListed", std::max(0, allRestored - int(restored.size()))},
                      {"kept", int(kept.rows.size()) - (kept.allVersions - kept.versions) + kept.files}, {"unclear", int(kept.unclear.size())}, {"versions", kept.allVersions}};
    return checked;
}
// The file that a row was about, and in the state that it said. Anything else is for the person to look at again.
journal::Status changed(QVariantMap& result) {
    result.insert(QStringLiteral("code"), QStringLiteral("changed"));
    return {Code::Conflict, QStringLiteral("it isn't what the row said any more")};
}
journal::Status asShown(const OperationJournal::StillHeld& held, quint32 index, const QString& path, const QString& state, QVariantMap& result) {
    // An action takes the first file of an item, so that is the only one it may be meant for.
    const auto f = std::find_if(held.files.begin(), held.files.end(), [index](const BackupFinding& f) { return f.index == index; });
    if (f != held.files.end() && QDir::toNativeSeparators(f->backupPath) == path && QLatin1String(fileState(*f, held.partLost)) == state) return {Code::Ok, {}};
    return changed(result);
}
journal::Status stillAsShown(OperationJournal& journal, OperationId id, quint32 index, const QString& path, const QString& state, QVariantMap& result, const std::stop_token& cancel) {
    journal::Status status;
    const auto held = journal.stillHeld(id, &status, cancel, std::size_t(RestartReport::kMaxKept));
    return status.code == Code::Ok ? asShown(held, index, path, state, result) : status;
}

// An ordinary file, to its end. Not one that is only in the cloud: reading it would load it.
std::optional<QByteArray> contentOf(const QString& path) {
    constexpr qint64 kMostBytes = 64 << 20;         // far more than any sidecar that the app writes
    std::error_code error;
    const auto now = glancelot::detail::readTarget(assets::detail::nativePath(path), error);
    if (!now || now->kind != TargetKind::File || now->link || now->bytes > quint64(kMostBytes)) return {};
#ifdef Q_OS_WIN
    const DWORD attributes = GetFileAttributesW(glancelot::detail::systemPath(assets::detail::nativePath(path)).c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || glancelot::detail::contentIsRemote(attributes)) return {};
#endif
    QFile file;
    if (!glancelot::detail::openSharedRead(file, path)) return {};
    QByteArray content = file.read(qint64(now->bytes) + 1);
    return file.error() == QFileDevice::NoError && quint64(content.size()) == now->bytes ? std::optional(std::move(content)) : std::nullopt;
}
// As far as bytes tell: a sidecar is text that ends with a tag. An empty file, one with zeros in it or one that is cut off isn't whole.
// Reading more out of it is for the decoder process.
bool isWhole(const QByteArray& sidecar) { return sidecar.trimmed().endsWith('>') && !sidecar.contains('\0'); }

// One file that is to go with many others, right before its turn. Nobody looks at each of them, so more has to be certain than for a file
// that was chosen by itself: `reason` in the result says what isn't.
journal::Status mayGoWithOthers(const OperationJournal& journal, const QString& directory, OperationId id, quint32 index, const QString& path, QVariantMap& result) {
    journal::Status status;
    const auto page = journal.items(id, index, 1, &status);
    if (status.code != Code::Ok) return status;
    if (page.empty() || page.front().intent.index != index || !isEarlierSidecar(page.front()) || QDir::toNativeSeparators(page.front().intent.backupPath) != path) return changed(result);
    const journal::ItemIntent& intent = page.front().intent;
    const auto stays = [&result](const char* reason) {
        result.insert(QStringLiteral("code"), QStringLiteral("stays"));
        result.insert(QStringLiteral("reason"), QLatin1String(reason));
        return journal::Status{Code::Conflict, QLatin1String(reason)};
    };
    if (copy_safety::isInUnsavedFolder(QFileInfo(intent.target).path())) return stays("driveError");
    if (const auto sidecar = contentOf(intent.target); !sidecar || !isWhole(*sidecar)) return stays("noSidecar");
    // By name, because the settings folder may have been moved since.
    const auto held = contentOf(intent.backupPath), recorded = contentOf(QDir(directory).filePath(QFileInfo(intent.preimagePath).fileName()));
    if (!held || !recorded || *held != *recorded) return stays("otherContent");
    return status;
}
}

struct RestartReport::Private {
    // Null: the journal's folder can't be used.
    struct Looked { bool finished{}, usable{}, partly{}, running{}; Kept kept; };
    RestartReport* q{};
    std::shared_ptr<Opener> opener;
    std::shared_ptr<mutation_journal::Journal> installed;
    std::shared_ptr<Bell> bell = std::make_shared<Bell>();
    QThreadPool* pool = new QThreadPool;                        // left behind when its thread is stuck
    std::stop_source stop;
    // For "Move all": what its worker and the window share, and what the window was told last.
    struct Moving { std::atomic<int> done{0}; std::stop_source stop; };
    std::shared_ptr<Moving> moving;
    int movingTotal{}, movingDone{};
    QTimer movingTick;
    QString state{QStringLiteral("unchecked")};
    Kept now;
    std::optional<Marks> toRemember;
    // For the worker, which can outlive this object.
    struct Shared { std::atomic<bool> lookWaiting{false}; Memory memory; };
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    quint64 newest{}, shown{}, nextId{};
    int running{};
    bool checked{}, checking{}, acting{};
    QTimer again;                                               // while something couldn't be read
    int wait{};

    explicit Private(RestartReport* owner) : q(owner) {
        pool->setMaxThreadCount(1);
        again.setSingleShot(true);
        movingTick.setInterval(100);
        QObject::connect(&movingTick, &QTimer::timeout, q, [this] {
            const int done = moving ? moving->done.load() : 0;
            if (std::exchange(movingDone, done) != done) emit q->movingChanged();
        });
        QObject::connect(&again, &QTimer::timeout, q, [this] {
            wait = std::min(wait * 2, lookAgainMs * 12);
            // Not `busy`: nobody asked for it, and the window's buttons stay as they are.
            run([opener = opener, shared = shared, cancel = stop.get_token()] { return lookNow(*opener, *shared, cancel, {false, {}}); }, // what was in use, and no other drive
                [this, request = ++newest](Looked looked) { take(std::move(looked), request, true); }, true);
        });
    }
    ~Private() {
        stop.request_stop();
        if (moving) moving->stop.request_stop();
        bell->takeDown();
        if (installed && mutation_journal::installed() == installed) mutation_journal::install(nullptr);
        if (pool->waitForDone(1000)) delete pool;
    }
    template <class Work, class Done> void run(Work work, Done done, bool quiet = false) {
        using Result = std::invoke_result_t<Work>;
        auto* watcher = new QFutureWatcher<Result>(q);
        QObject::connect(watcher, &QFutureWatcher<Result>::finished, q, [this, watcher, quiet, done = std::move(done)] {
            Result result = watcher->result();
            watcher->deleteLater();
            if (!quiet) --running;
            done(std::move(result));
            if (!quiet && running == 0) emit q->busyChanged();
        });
        if (!quiet && running++ == 0) emit q->busyChanged();
        ++jobsForTesting;
        watcher->setFuture(QtConcurrent::run(pool, [work = std::move(work)]() mutable {
            Result result = work();
            --jobsForTesting;
            return result;
        }));
    }
    static Looked lookNow(Opener& opener, Shared& shared, const std::stop_token& cancel, Again again = {}) {
        Looked looked;
        if (opener.neverUsed()) {
            shared.memory.pieces.clear();
            looked.usable = true;
            looked.finished = !cancel.stop_requested();
            return looked;
        }
        const auto journal = opener.get();
        looked.usable = journal && QFileInfo(opener.directory()).isDir();
        if (looked.usable) {
            look(*journal, shared.memory, again, cancel);
            looked.kept = assemble(shared.memory.pieces, readMarks(opener.directory()));
            looked.partly = shared.memory.partly;
            looked.running = shared.memory.running;
        } else shared.memory.pieces.clear();
        looked.finished = !cancel.stop_requested();
        return looked;
    }
    void take(Looked looked, quint64 request, bool onlyChanges = false) {
        if (!looked.finished || request < shown) return;        // a newer look is shown already
        shown = request;
        if (looked.partly || looked.running) again.start(wait = std::max(wait, lookAgainMs));
        else { again.stop(); wait = 0; }
        const QString next = !looked.usable ? QStringLiteral("unavailable") : !checked ? QStringLiteral("unchecked") : looked.partly ? QStringLiteral("partly") : QStringLiteral("ready");
        if (onlyChanges && next == state && looked.kept.same(now)) return;
        state = next;
        now = std::move(looked.kept);
        emit q->keptChanged();
    }
    void endMoving() {
        if (!moving) return;
        moving.reset();
        movingTick.stop();
        movingTotal = movingDone = 0;
        emit q->movingChanged();
    }
    // Runs one action, then looks again at the operations that it is about in the same turn, so that the list never shows what the action
    // has just removed.
    template <class Action> quint64 act(const char* name, QSet<quint64> operations, Action action) {
        if (!opener || acting) return 0;
        acting = true;
        const quint64 id = ++nextId, request = ++newest;
        struct Answer { QVariantMap result; Looked looked; };
        run([opener = opener, shared = shared, operations = std::move(operations), action = std::move(action), name = QString::fromLatin1(name), cancel = stop.get_token()] {
            const auto journal = opener->get();
            Answer answer;
            answer.result.insert(QStringLiteral("action"), name);
            answer.result.insert(QStringLiteral("ok"), false);
            answer.result.insert(QStringLiteral("detail"), QString());
            if (journal) {
                const journal::Status status = action(*journal, answer.result, cancel);
                answer.result.insert(QStringLiteral("ok"), status.code == Code::Ok);
                if (!answer.result.contains(QStringLiteral("code"))) answer.result.insert(QStringLiteral("code"), codeName(status.code)); // or a closer word
                answer.result.insert(QStringLiteral("detail"), status.detail);
            } else answer.result.insert(QStringLiteral("code"), QStringLiteral("unavailable"));
            answer.looked = lookNow(*opener, *shared, cancel, {false, operations});
            return answer;
        }, [this, id, request](Answer answer) {
            acting = false;
            endMoving();
            take(std::move(answer.looked), request);
            emit q->finished(id, answer.result);
        });
        return id;
    }
    static std::optional<OperationId> parse(const QString& operation) {
        bool ok = false;
        const OperationId id{operation.toULongLong(&ok, 16)};
        return ok ? std::optional(id) : std::nullopt;
    }
};

RestartReport::RestartReport(QObject* parent) : QObject(parent), d(std::make_unique<Private>(this)) {}
RestartReport::~RestartReport() = default;

void RestartReport::install(const QString& directory, std::shared_ptr<TrashBackend> trash) {
    if (d->opener) return;
    d->opener = std::make_shared<Opener>(QDir::cleanPath(directory), std::move(trash));
    d->bell->report = this;
    d->installed = std::make_shared<OpenedOnFirstUse>(d->opener, d->bell);
    mutation_journal::install(d->installed);
}
void RestartReport::check() {
    if (!d->opener || d->checking) return;
    d->checking = true;
    const quint64 request = ++d->newest;
    struct Answer { Checked checked; Private::Looked looked; };
    d->run([opener = d->opener, shared = d->shared, cancel = d->stop.get_token()] {
        Answer answer;
        const bool unused = opener->neverUsed();
        const auto journal = unused ? nullptr : opener->get();
        // Only operations whose window is gone: a running one, here or in another window, holds its lock.
        const auto report = journal ? journal->reconcile(cancel) : OperationJournal::ReconcileReport{};
        if ((journal || unused) && !cancel.stop_requested()) shared->memory.checked = true;
        answer.looked = Private::lookNow(*opener, *shared, cancel);
        if (journal && answer.looked.usable && answer.looked.finished) answer.checked = describe(*journal, report, answer.looked.kept, readMarks(opener->directory()), cancel);
        return answer;
    }, [this, request](Answer answer) {
        d->checking = false;
        if (!answer.looked.finished) return;
        d->checked = d->checked || answer.looked.usable;
        d->take(std::move(answer.looked), request);
        if (answer.checked.report.isEmpty()) return;
        d->toRemember = std::move(answer.checked.announced);
        emit announced(answer.checked.report);
    });
}
void RestartReport::refresh() {
    if (!d->opener || d->shared->lookWaiting.exchange(true)) return;        // one that hasn't begun sees all that this one would
    const quint64 request = ++d->newest;
    d->run([opener = d->opener, shared = d->shared, cancel = d->stop.get_token()] {
        shared->lookWaiting = false;
        return Private::lookNow(*opener, *shared, cancel);
    }, [this, request](Private::Looked looked) { d->take(std::move(looked), request); });
}
void RestartReport::announcementShown() {
    if (!d->opener || !d->toRemember) return;
    // When it can't be written, the next start says it again.
    const quint64 request = ++d->newest;
    d->run([opener = d->opener, shared = d->shared, lines = *std::exchange(d->toRemember, std::nullopt), cancel = d->stop.get_token()] {
        writeMarks(opener->directory(), lines);
        return Private::lookNow(*opener, *shared, cancel, {false, {}});
    }, [this, request](Private::Looked looked) { d->take(std::move(looked), request); });
}
QString RestartReport::state() const { return d->state; }
QVariantList RestartReport::kept() const { return d->now.rows; }
int RestartReport::filesNotListed() const { return d->now.files; }
int RestartReport::versionsNotListed() const { return d->now.versions; }
QVariantList RestartReport::unclear() const { return d->now.unclear; }
bool RestartReport::empty() const { return d->now.rows.isEmpty() && d->now.unclear.isEmpty(); }
bool RestartReport::busy() const { return d->running > 0; }

quint64 RestartReport::putBack(const QString& operation, int index, const QString& path, const QString& state) {
    const auto id = Private::parse(operation);
    if (!id) return 0;
    return d->act("putBack", {id->value}, [id = *id, index, path, state](OperationJournal& journal, QVariantMap& result, const std::stop_token& cancel) {
        const journal::Status same = stillAsShown(journal, id, quint32(index), path, state, result, cancel);
        return same.code == Code::Ok ? journal.restoreBackup(id, quint32(index)) : same;
    });
}
// Which check refused the file (the messages of executeDeletion and of the journal), in the words that DeleteFlow.qml uses. Empty for none of them.
static QString refusalOf(const QString& message) {
    static const std::pair<const char*, const char*> known[] = {{glancelot::detail::kPathTooLong, "pathTooLong"}, {"path of something in it is too long", "pathInsideTooLong"},
        {"reached through a link", "link"}, {"is a link now", "link"}, {"ends in a dot or a space", "unsupportedPath"}, {glancelot::detail::kNotChecked, "notChecked"}};
    for (const auto& [words, reason] : known) if (message.contains(QLatin1String(words))) return QString::fromLatin1(reason);
    return {};
}
static journal::Status trashOne(OperationJournal& journal, OperationId id, quint32 index, const QString& path, QVariantMap& result) {
    const journal::Status status = journal.trashBackup(id, index);
    // Nothing happened to the file: it was refused before the trash was asked, or its drive has none.
    const QString reason = status.code == Code::Ok ? QString() : refusalOf(status.detail);
    if (!reason.isEmpty()) result.insert(QStringLiteral("reason"), reason);
    if (!reason.isEmpty() || (status.code == Code::Unwritable && QFileInfo::exists(QDir::fromNativeSeparators(path)))) result.insert(QStringLiteral("code"), QStringLiteral("notTrashed"));
    return status;
}
quint64 RestartReport::moveToTrash(const QString& operation, int index, const QString& path, const QString& state) {
    const auto id = Private::parse(operation);
    if (!id) return 0;
    return d->act("trash", {id->value}, [id = *id, index, path, state](OperationJournal& journal, QVariantMap& result, const std::stop_token& cancel) {
        const journal::Status same = stillAsShown(journal, id, quint32(index), path, state, result, cancel);
        return same.code == Code::Ok ? trashOne(journal, id, quint32(index), path, result) : same;
    });
}
quint64 RestartReport::moveAllToTrash(const QStringList& marks) {
    struct File { QString mark, operation, path, state; OperationId id; quint32 index{}; };
    if (!d->opener || d->acting || marks.isEmpty()) return 0;
    QHash<QString, const QVariant*> rows;
    for (const QVariant& row : std::as_const(d->now.rows)) rows.insert(row.toMap().value("mark").toString(), &row);
    std::vector<File> files;
    QSet<quint64> operations;
    for (const QString& mark : marks) {
        File file;
        file.mark = mark;
        // One that isn't in the list any more has no operation here, and is answered as changed.
        if (const QVariant* found = rows.value(mark)) {
            const QVariantMap row = found->toMap();
            if (const auto id = Private::parse(row["operation"].toString())) file.id = *id;
            file.index = quint32(row["index"].toInt()); file.path = row["path"].toString(); file.state = row["state"].toString();
            operations.insert(file.id.value);
        }
        files.push_back(std::move(file));
    }
    d->moving = std::make_shared<Private::Moving>();
    d->movingTotal = int(files.size());
    d->movingTick.start();
    emit movingChanged();
    return d->act("trashAll", std::move(operations), [files = std::move(files), moving = d->moving, directory = d->opener->directory()](OperationJournal& journal, QVariantMap& result, const std::stop_token&) {
        const std::stop_token stop = moving->stop.get_token();
        int moved = 0, notTried = 0;
        struct Stay { const File* file; QString code, reason; };
        std::vector<Stay> stayed;
        // When the trash took none of a folder's first files and didn't say why, its last one decides whether the others are tried.
        struct Folder { int moved{0}, refused{0}, skipped{0}; };
        QHash<QString, Folder> folders;
        const auto folderOf = [](const File& file) { return QFileInfo(QDir::fromNativeSeparators(file.path)).path(); };
        const auto inDoubt = [&](const QString& folder) { const Folder f = folders.value(folder); return f.moved == 0 && f.refused == RestartReport::kTrashTries; };
        const auto takesNone = [&](const QString& folder) { const Folder f = folders.value(folder); return f.moved == 0 && f.refused > RestartReport::kTrashTries; };
        std::vector<const File*> round, busy;       // whose record is in use at its turn gets a second one after all the others
        for (const File& file : files) round.push_back(&file);
        std::optional<OperationId> last;
        journal::Status read;
        OperationJournal::StillHeld held;
        const auto take = [&](const File& file, bool second) {
            QVariantMap answer;
            journal::Status status;
            if (!stop.stop_requested() && last != file.id) {        // the whole record once, and then each file by itself
                held = journal.stillHeld(file.id, &read, stop, std::size_t(RestartReport::kMaxKept));
                last = file.id;
            }
            if (!stop.stop_requested()) status = read.code == Code::Ok ? asShown(held, file.index, file.path, file.state, answer) : read.code == Code::Conflict ? changed(answer) : read;
            if (!stop.stop_requested() && status.code == Code::Ok) status = mayGoWithOthers(journal, directory, file.id, file.index, file.path, answer);
            if (stop.stop_requested()) { ++notTried; return; }      // right before the move, which isn't interrupted
            const QString folder = folderOf(file);
            if (status.code == Code::Ok && !takesNone(folder)) {
                status = trashOne(journal, file.id, file.index, file.path, answer);
                if (status.code == Code::Ok) ++folders[folder].moved;
                else if (answer.value("code").toString() == QLatin1String("notTrashed") && !answer.contains("reason")) ++folders[folder].refused;
            } else if (status.code == Code::Ok) {
                ++folders[folder].skipped;
                answer.insert(QStringLiteral("code"), QStringLiteral("notTrashed"));
                status = {Code::Unwritable, {}};
            }
            if (status.code == Code::Busy && !second) { busy.push_back(&file); return; }
            ++moving->done;
            if (status.code == Code::Ok) ++moved;
            else stayed.push_back({&file, answer.value("code", codeName(status.code)).toString(), answer.value("reason").toString()});
        };
        const auto takeAll = [&](bool second) {
            const mutation_journal::ManyOfARecord together;     // what is known of a record ends with the round, also after Cancel
            std::vector<bool> taken(round.size(), false);
            for (std::size_t i = 0; i < round.size(); ++i) {
                if (taken[i]) continue;
                take(*round[i], second);
                const QString folder = folderOf(*round[i]);
                for (std::size_t end = round.size(); inDoubt(folder) && --end > i;) if (!taken[end] && folderOf(*round[end]) == folder) {
                    taken[end] = true;
                    take(*round[end], second);
                }
            }
        };
        takeAll(false);
        if (!busy.empty()) {
            std::mutex mutex;                       // whoever has it gets a moment to end, and Cancel doesn't wait for that
            std::unique_lock lock(mutex);
            std::condition_variable_any().wait_for(lock, stop, std::chrono::milliseconds(RestartReport::inUseWaitMs.load()), [] { return false; });
            last.reset();
            round.swap(busy);
            takeAll(true);
        }
        QVariantList said;
        for (const Stay& s : stayed) {
            const bool none = s.code == QLatin1String("notTrashed") && s.reason.isEmpty() && folders.value(folderOf(*s.file)).skipped > 0;
            said.append(QVariantMap{{"mark", s.file->mark}, {"code", none ? QStringLiteral("noTrash") : s.code}, {"reason", s.reason}});
        }
        result.insert(QStringLiteral("moved"), moved);
        result.insert(QStringLiteral("notTried"), notTried);
        const bool all = said.isEmpty() && notTried == 0;
        result.insert(QStringLiteral("stayed"), std::move(said));
        return all ? journal::Status{Code::Ok, {}} : journal::Status{notTried > 0 ? Code::Cancelled : Code::Conflict, QStringLiteral("not all of them were moved")};
    });
}
void RestartReport::stopMoving() {
    if (!d->moving || d->moving->stop.stop_requested()) return;
    d->moving->stop.request_stop();
    emit movingChanged();
}
int RestartReport::movingTotal() const { return d->movingTotal; }
int RestartReport::movingDone() const { return d->movingDone; }
bool RestartReport::movingStops() const { return d->moving && d->moving->stop.stop_requested(); }
// Nothing but the mark: the record stays, and with it all that it protects.
quint64 RestartReport::dontShowAgain(const QString& mark) {
    const auto id = Private::parse(mark.section(QLatin1Char(' '), 0, 0));
    if (!id) return 0;
    return d->act("dontShowAgain", {id->value}, [id = *id, about = mark.toLatin1(), opener = d->opener, shared = d->shared](OperationJournal& journal, QVariantMap& result, const std::stop_token& cancel) {
        Marks lines = readMarks(opener->directory());
        look(journal, shared->memory, {false, {id.value}}, cancel);
        if (cancel.stop_requested()) return journal::Status{Code::Cancelled, {}};
        const Kept kept = assemble(shared->memory.pieces, lines);
        if (!kept.marks.contains(about)) {
            result.insert(QStringLiteral("code"), QStringLiteral("changed"));
            return journal::Status{Code::Conflict, QStringLiteral("it isn't what the row said any more")};
        }
        // The row's own, and that its operation ended early. Another file of the same operation is still announced.
        lines.insert(about);
        for (const char* what : {"damaged", "unclear", "waiting"}) if (const QByteArray line = ::glancelot::mark(id, 0, what); kept.marks.contains(line)) lines.insert(line);
        return writeMarks(opener->directory(), lines) ? journal::Status{Code::Ok, {}} : journal::Status{Code::Unwritable, QStringLiteral("it can't be written down")};
    });
}
quint64 RestartReport::saveCopy(const QString& operation, int index, const QUrl& target) {
    const auto id = Private::parse(operation);
    if (!id || !target.isLocalFile()) return 0;
    return d->act("saveCopy", {id->value}, [id = *id, index, path = target.toLocalFile(), folder = d->opener ? d->opener->directory() : QString()](OperationJournal& journal, QVariantMap& result, const std::stop_token&) {
        const journal::Status status = journal.saveCopy(id, quint32(index), path);
        result.insert(QStringLiteral("path"), QDir::toNativeSeparators(path));
        result.insert(QStringLiteral("verified"), status.code == Code::Ok && status.detail.isEmpty());
        if (status.code == Code::Conflict) {
            const auto copies = journal.keptCopies(id);
            const bool there = std::any_of(copies.begin(), copies.end(), [index](const auto& c) { return int(c.index) == index; });
            result.insert(QStringLiteral("code"), name_guard::ambiguous({path}) ? QStringLiteral("name")
                : QDir::cleanPath(QFileInfo(path).path()).compare(folder, Qt::CaseInsensitive) == 0 ? QStringLiteral("folder") : there ? QStringLiteral("taken") : QStringLiteral("gone"));
        }
        return status;
    });
}
quint64 RestartReport::discard(const QString& operation, int copies, int openCopies, bool acceptUnreadable) {
    const auto id = Private::parse(operation);
    if (!id) return 0;
    return d->act("discard", {id->value}, [id = *id, copies, openCopies, acceptUnreadable](OperationJournal& journal, QVariantMap& result, const std::stop_token& cancel) {
        using Consent = OperationJournal::DiscardConsent;
        std::vector<BackupFinding> found;
        const journal::Status status = journal.discard(id, acceptUnreadable ? Consent::AcceptUnreadable : Consent::Safe, &found, cancel, quint32(copies), quint32(openCopies));   // -1 fits nothing
        const bool there = status.code == Code::Conflict && !found.empty();
        if (status.code == Code::Conflict && !there) result.insert(QStringLiteral("code"), QStringLiteral("changed"));      // gone, or it keeps more or fewer copies
        result.insert(QStringLiteral("refused"), status.code == Code::Corrupt ? QStringLiteral("unreadable") : status.code == Code::Unwritable && !found.empty() ? QStringLiteral("away")
            : there ? QStringLiteral("found") : QString());
        result.insert(QStringLiteral("otherDrive"), std::any_of(found.begin(), found.end(), [](const BackupFinding& f) { return f.otherDrive; }));
        QStringList paths;
        for (const BackupFinding& f : found) if (paths.size() < 20) paths << QDir::toNativeSeparators(f.backupPath);
        result.insert(QStringLiteral("found"), paths);
        return status;
    });
}
quint64 RestartReport::showInFolder(const QString& path) {
    const quint64 id = ++d->nextId;
    PlatformIntegration::revealInFileManager(QDir::fromNativeSeparators(path)).then(this, [this, id](bool opened) {
        QMetaObject::invokeMethod(this, [this, id, opened] { emit shown(id, opened); }, Qt::QueuedConnection); // a refusal is there at once
    });
    return id;
}
QUrl RestartReport::folderUrl(const QString& path) const { return path.isEmpty() ? QUrl() : QUrl::fromLocalFile(QFileInfo(QDir::fromNativeSeparators(path)).path()); }
QUrl RestartReport::suggestedCopy(const QString& original, const QString& pattern, const QString& fallback) const {
    if (original.isEmpty()) return QUrl::fromLocalFile(QDir::home().filePath(fallback));
    const QFileInfo info(QDir::fromNativeSeparators(original));
    const QString extension = info.suffix().isEmpty() ? QString() : QLatin1Char('.') + info.suffix();
    return QUrl::fromLocalFile(info.dir().filePath(pattern.arg(info.completeBaseName()) + extension));
}
}
