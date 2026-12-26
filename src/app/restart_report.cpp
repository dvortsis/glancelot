#include "restart_report.hpp"
#include "mutation_journal.hpp"
#include "name_guard.hpp"
#include "glancelot/operation_journal.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QSaveFile>
#include <QSet>
#include <QThreadPool>
#include <QtConcurrentRun>
#include <algorithm>
#include <limits>
#include <mutex>
#include <stop_token>
#include <utility>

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
private:
    const QString directory_;
    const std::shared_ptr<TrashBackend> trash_;                 // before the journal, which uses it
    std::mutex mutex_;
    std::shared_ptr<OperationJournal> journal_;
};
class OpenedOnFirstUse final : public mutation_journal::Journal {
public:
    explicit OpenedOnFirstUse(std::shared_ptr<Opener> opener) : opener_(std::move(opener)) {}
    journal::Status probe() override { return now()->probe(); }
    std::unique_ptr<mutation_journal::Record> begin(const journal::OperationHeader& header, journal::Status* status) override { return now()->begin(header, status); }
    QString reason(const journal::Status& refusal) const override { return now()->reason(refusal); }
    copy_safety::Unnamed unnamedNow() const override { return now()->unnamedNow(); }
private:
    std::shared_ptr<mutation_journal::Journal> now() const { return mutation_journal::adapt(opener_->get(), opener_->directory()); }
    std::shared_ptr<Opener> opener_;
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

struct Kept {
    QVariantList rows, unclear;
    int files{}, versions{};        // not listed
    int allVersions{};
    Marks marks;                    // everything in the list, also what isn't listed
    QSet<QByteArray> waiting;       // prefixes of operations that can't be looked at now: what was seen of them before still counts
};
QVariantMap row(OperationId id, const char* type, const char* state, quint32 index, const QString& original, const QString& path, int copies) {
    return {{"operation", idText(id)}, {"index", int(index)}, {"type", QLatin1String(type)}, {"state", QLatin1String(state)}, {"name", fileNameOf(original)},
            {"path", QDir::toNativeSeparators(path)}, {"original", QDir::toNativeSeparators(original)},
            {"canPutBack", false}, {"canTrash", false}, {"canSaveCopy", false}, {"copies", copies}, {"seen", false}, {"mark", QString()}};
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
QVariantMap fileRow(const BackupFinding& f, bool damaged, int copies) {
    const bool partial = copy_safety::isTemporaryName(fileNameOf(f.backupPath));
    QVariantMap r = row(f.operation, partial ? "partial" : "file", fileState(f, damaged), f.index, f.targetPath, f.backupPath, copies);
    r["canPutBack"] = !partial && f.state == BackupState::RestoreFailed;
    r["canTrash"] = !partial && f.state != BackupState::RecordDamaged;      // only an item of a healthy record can be acted on
    return r;
}
// Without a result, or away from its own name when somebody last looked.
bool isOpen(const OperationJournal::ItemRecord& item) {
    return !item.outcome || item.outcome->outcome == journal::Outcome::Unknown || item.outcome->outcome == journal::Outcome::OriginalDisplaced;
}
// A record that names no file that is there now, but leaves a result open.
QVariantMap unclearRow(const OperationJournal& journal, const journal::OperationSummary& s) {
    QVariantMap r = row(s.id, "unclear", s.reconciled ? "" : "later", 0, {}, {}, 0);
    r["kind"] = kindName(s.header.kind);
    for (quint32 first = 0; first < s.header.itemCount;) {
        const auto page = journal.items(s.id, first, journal::kMaxIntentBatch, nullptr);
        if (page.empty()) break;
        for (const auto& item : page) {
            if (!isOpen(item)) continue;
            const QString hidden = !item.intent.backupPath.isEmpty() ? item.intent.backupPath : item.intent.partialPath;
            if (r["original"].toString().isEmpty() || !hidden.isEmpty()) {
                r["index"] = int(item.intent.index);
                r["name"] = fileNameOf(item.intent.source.path);
                r["original"] = QDir::toNativeSeparators(item.intent.source.path);
                r["path"] = QDir::toNativeSeparators(hidden);
            }
            if (!hidden.isEmpty()) return r;
        }
        first = page.back().intent.index + 1;
    }
    return r;
}
// Everything that is kept now, from the records that say so. `checked`: the start-up check has run, so what it left open couldn't be settled.
Kept look(OperationJournal& journal, bool checked, const Marks& seen, const std::stop_token& cancel) {
    Kept kept;
    QVariantList versions;
    const auto put = [&](QVariantList& list, QVariantMap value, const QByteArray& about) {
        value["seen"] = !about.isEmpty() && seen.contains(about);
        value["mark"] = QString::fromLatin1(about);
        list.append(std::move(value));
    };
    const auto add = [&](QVariantMap value, const QByteArray& about) {
        if (!about.isEmpty()) kept.marks.insert(about);
        if (kept.rows.size() < RestartReport::kMaxKept) put(kept.rows, std::move(value), about); else ++kept.files;
    };
    for (const journal::OperationSummary& s : journal.list(std::numeric_limits<std::size_t>::max())) {
        if (cancel.stop_requested()) break;
        if (!s.needsAttention && s.heldBackups == 0 && s.displaced == 0) continue;
        journal::Status status;
        const auto held = journal.stillHeld(s.id, &status, cancel, std::size_t(RestartReport::kMaxKept));
        if (status.code == Code::Conflict) continue;                        // gone meanwhile, or a newer version's
        if (status.code == Code::Busy && !s.needsAttention) continue;       // a window runs it
        const auto copies = journal.keptCopies(s.id);
        const int count = int(copies.size());
        const bool damaged = s.damaged || held.partLost, settled = s.reconciled || damaged;
        const QByteArray broken = damaged ? mark(s.id, 0, "damaged") : QByteArray(), open = settled ? mark(s.id, 0, "unclear") : mark(s.id, 0, "waiting");
        if (status.code != Code::Ok) {
            kept.waiting.insert(markPrefix(s.id));
            QVariantMap r = row(s.id, "record", s.damaged ? "damaged" : "busy", 0, {}, {}, count);
            r["kind"] = kindName(s.header.kind);
            add(std::move(r), broken);
            continue;
        }
        if (damaged) kept.marks.insert(broken);
        else if (s.unknown > 0 && (settled || checked)) kept.marks.insert(open);
        for (const BackupFinding& f : held.files) add(fileRow(f, damaged, count), mark(s.id, f.index, "held", f.backupPath));
        kept.files += int(held.notListed);
        for (const auto& c : copies) {
            QVariantMap r = row(s.id, "copy", c.open ? "open" : "done", c.index, c.original, {}, count);
            r["canSaveCopy"] = true;
            if (!c.open) versions.append(std::move(r)); else add(std::move(r), damaged ? broken : open);
        }
        if (held.away) {
            kept.waiting.insert(markPrefix(s.id));
            QVariantMap r = row(s.id, "record", "away", held.away->index, held.away->targetPath, held.away->backupPath, count);
            r["kind"] = kindName(s.header.kind);
            // Its own mark, so that the file is announced when the drive is back; one that was seen as a file stays seen.
            const QByteArray file = mark(s.id, held.away->index, "held", held.away->backupPath);
            add(std::move(r), seen.contains(file) ? file : mark(s.id, held.away->index, "away", held.away->backupPath));
            continue;
        }
        if (!held.files.empty() || count) continue;
        if (damaged) {
            QVariantMap r = row(s.id, "record", "damaged", 0, {}, {}, count);
            r["kind"] = kindName(s.header.kind);
            add(std::move(r), broken);
        }
        else if ((s.unknown || s.displaced) && (s.reconciled || checked)) {
            if (kept.unclear.size() < RestartReport::kMaxKept) put(kept.unclear, unclearRow(journal, s), open); else ++kept.files;
        }
    }
    // Last, and only as far as there is room.
    kept.allVersions = int(versions.size());
    for (QVariant& version : versions) {
        if (kept.rows.size() < RestartReport::kMaxRows) kept.rows.append(std::move(version)); else ++kept.versions;
    }
    return kept;
}

struct Checked {
    QVariantMap report;             // empty when there is nothing new
    Marks announced;                // what to remember once it was shown
};
Checked describe(OperationJournal& journal, const OperationJournal::ReconcileReport& report, const Kept& kept, const Marks& before) {
    constexpr int kMaxPaths = 20;
    Checked checked;
    QVariantList operations, restored;
    for (const BackupFinding& f : report.backups)
        if (f.state == BackupState::Restored && restored.size() < RestartReport::kMaxRows) restored.append(QVariantMap{{"name", fileNameOf(f.targetPath)}, {"path", QDir::toNativeSeparators(f.targetPath)}});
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
        if (operations.size() >= RestartReport::kMaxOperations) break;
        const auto s = known.constFind(r.id.value);
        const bool listed = s != known.constEnd();
        QStringList paths;
        QString folder = listed ? s->header.destination : QString();
        for (quint32 first = 0; listed && first < s->header.itemCount;) {
            const auto page = journal.items(r.id, first, journal::kMaxIntentBatch, nullptr);
            if (page.empty()) break;
            for (const auto& item : page) {
                if (folder.isEmpty()) folder = QFileInfo(item.intent.source.path).path();
                if (isOpen(item) && paths.size() < kMaxPaths) paths << QDir::toNativeSeparators(item.intent.source.path);
            }
            if (r.stillUnknown == 0 || paths.size() >= kMaxPaths) break;        // then only the folder was wanted
            first = page.back().intent.index + 1;
        }
        operations.append(QVariantMap{{"kind", listed ? kindName(s->header.kind) : QString()}, {"folder", QDir::toNativeSeparators(folder)},
                                      {"done", listed ? s->done : r.resolvedDone}, {"failed", listed ? s->failed : 0}, {"notStarted", listed ? s->notStarted : r.notStarted},
                                      {"unknown", r.stillUnknown}, {"unreachable", r.unreachable}, {"unknownPaths", r.stillUnknown ? paths : QStringList()}});
    }
    checked.report = {{"operationsNotListed", int(interrupted.size()) - int(operations.size())}, {"operations", operations}, {"restored", restored},
                      {"kept", int(kept.rows.size()) - (kept.allVersions - kept.versions) + kept.files}, {"versions", kept.allVersions}};
    return checked;
}
// The file that a row was about, and in the state that it said. Anything else is for the person to look at again.
journal::Status stillAsShown(OperationJournal& journal, OperationId id, quint32 index, const QString& path, const QString& state, QVariantMap& result, const std::stop_token& cancel) {
    journal::Status status;
    const auto held = journal.stillHeld(id, &status, cancel, std::size_t(RestartReport::kMaxKept));
    if (status.code != Code::Ok) return status;
    // An action takes the first file of an item, so that is the only one it may be meant for.
    const auto f = std::find_if(held.files.begin(), held.files.end(), [index](const BackupFinding& f) { return f.index == index; });
    if (f != held.files.end() && QDir::toNativeSeparators(f->backupPath) == path && QLatin1String(fileState(*f, held.partLost)) == state) return status;
    result.insert(QStringLiteral("code"), QStringLiteral("changed"));
    return {Code::Conflict, QStringLiteral("it isn't what the row said any more")};
}
}

struct RestartReport::Private {
    // Null: the journal's folder can't be used.
    struct Looked { bool finished{}, usable{}; Kept kept; };
    RestartReport* q{};
    std::shared_ptr<Opener> opener;
    std::shared_ptr<mutation_journal::Journal> installed;
    QThreadPool* pool = new QThreadPool;                        // left behind when its thread is stuck
    std::stop_source stop;
    QString state{QStringLiteral("unchecked")};
    Kept now;
    std::optional<Marks> toRemember;
    // For the worker, which can outlive this object.
    struct Shared { std::atomic<bool> checked{false}, lookWaiting{false}; };
    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    quint64 newest{}, shown{}, nextId{};
    int running{};
    bool checked{}, checking{}, acting{};

    explicit Private(RestartReport* owner) : q(owner) { pool->setMaxThreadCount(1); }
    ~Private() {
        stop.request_stop();
        if (installed && mutation_journal::installed() == installed) mutation_journal::install(nullptr);
        if (pool->waitForDone(1000)) delete pool;
    }
    template <class Work, class Done> void run(Work work, Done done) {
        using Result = std::invoke_result_t<Work>;
        auto* watcher = new QFutureWatcher<Result>(q);
        QObject::connect(watcher, &QFutureWatcher<Result>::finished, q, [this, watcher, done = std::move(done)] {
            Result result = watcher->result();
            watcher->deleteLater();
            --running;
            done(std::move(result));
            if (running == 0) emit q->busyChanged();
        });
        if (running++ == 0) emit q->busyChanged();
        ++jobsForTesting;
        watcher->setFuture(QtConcurrent::run(pool, [work = std::move(work)]() mutable {
            Result result = work();
            --jobsForTesting;
            return result;
        }));
    }
    static Looked lookNow(Opener& opener, const Shared& shared, const std::stop_token& cancel) {
        const auto journal = opener.get();
        Looked looked;
        looked.usable = journal && QFileInfo(opener.directory()).isDir();
        if (looked.usable) looked.kept = look(*journal, shared.checked, readMarks(opener.directory()), cancel);
        looked.finished = !cancel.stop_requested();
        return looked;
    }
    void take(Looked looked, quint64 request) {
        if (!looked.finished || request < shown) return;        // a newer look is shown already
        shown = request;
        now = std::move(looked.kept);
        state = !looked.usable ? QStringLiteral("unavailable") : checked ? QStringLiteral("ready") : QStringLiteral("unchecked");
        emit q->keptChanged();
    }
    // Runs one action, then looks again in the same turn, so that the list never shows what the action has just removed.
    template <class Action> quint64 act(const char* name, Action action) {
        if (!opener || acting) return 0;
        acting = true;
        const quint64 id = ++nextId, request = ++newest;
        struct Answer { QVariantMap result; Looked looked; };
        run([opener = opener, shared = shared, action = std::move(action), name = QString::fromLatin1(name), cancel = stop.get_token()] {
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
            answer.looked = lookNow(*opener, *shared, cancel);
            return answer;
        }, [this, id, request](Answer answer) {
            acting = false;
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
    d->installed = std::make_shared<OpenedOnFirstUse>(d->opener);
    mutation_journal::install(d->installed);
}
void RestartReport::check() {
    if (!d->opener || d->checking) return;
    d->checking = true;
    const quint64 request = ++d->newest;
    struct Answer { Checked checked; Private::Looked looked; };
    d->run([opener = d->opener, shared = d->shared, cancel = d->stop.get_token()] {
        Answer answer;
        const auto journal = opener->get();
        // Only operations whose window is gone: a running one, here or in another window, holds its lock.
        const auto report = journal ? journal->reconcile(cancel) : OperationJournal::ReconcileReport{};
        if (journal && !cancel.stop_requested()) shared->checked = true;
        answer.looked = Private::lookNow(*opener, *shared, cancel);
        if (answer.looked.usable && answer.looked.finished) answer.checked = describe(*journal, report, answer.looked.kept, readMarks(opener->directory()));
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
        return Private::lookNow(*opener, *shared, cancel);
    }, [this, request](Private::Looked looked) { d->take(std::move(looked), request); });
}
QString RestartReport::state() const { return d->state; }
QVariantList RestartReport::kept() const { return d->now.rows; }
int RestartReport::filesNotListed() const { return d->now.files; }
int RestartReport::versionsNotListed() const { return d->now.versions; }
QVariantList RestartReport::unclear() const { return d->now.unclear; }
bool RestartReport::busy() const { return d->running > 0; }

quint64 RestartReport::putBack(const QString& operation, int index, const QString& path, const QString& state) {
    const auto id = Private::parse(operation);
    if (!id) return 0;
    return d->act("putBack", [id = *id, index, path, state](OperationJournal& journal, QVariantMap& result, const std::stop_token& cancel) {
        const journal::Status same = stillAsShown(journal, id, quint32(index), path, state, result, cancel);
        return same.code == Code::Ok ? journal.restoreBackup(id, quint32(index)) : same;
    });
}
quint64 RestartReport::moveToTrash(const QString& operation, int index, const QString& path, const QString& state) {
    const auto id = Private::parse(operation);
    if (!id) return 0;
    return d->act("trash", [id = *id, index, path, state](OperationJournal& journal, QVariantMap& result, const std::stop_token& cancel) {
        const journal::Status same = stillAsShown(journal, id, quint32(index), path, state, result, cancel);
        return same.code == Code::Ok ? journal.trashBackup(id, quint32(index)) : same;
    });
}
// Nothing but the mark: the record stays, and with it all that it protects.
quint64 RestartReport::dontShowAgain(const QString& mark) {
    const auto id = Private::parse(mark.section(QLatin1Char(' '), 0, 0));
    if (!id) return 0;
    return d->act("dontShowAgain", [id = *id, about = mark.toLatin1(), opener = d->opener, shared = d->shared](OperationJournal& journal, QVariantMap& result, const std::stop_token& cancel) {
        Marks lines = readMarks(opener->directory());
        const Kept kept = look(journal, shared->checked, lines, cancel);
        if (cancel.stop_requested()) return journal::Status{Code::Cancelled, {}};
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
    return d->act("saveCopy", [id = *id, index, path = target.toLocalFile(), folder = d->opener ? d->opener->directory() : QString()](OperationJournal& journal, QVariantMap& result, const std::stop_token&) {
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
quint64 RestartReport::discard(const QString& operation, bool acceptUnreadable) {
    const auto id = Private::parse(operation);
    if (!id) return 0;
    return d->act("discard", [id = *id, acceptUnreadable](OperationJournal& journal, QVariantMap& result, const std::stop_token& cancel) {
        using Consent = OperationJournal::DiscardConsent;
        std::vector<BackupFinding> found;
        const journal::Status status = journal.discard(id, acceptUnreadable ? Consent::AcceptUnreadable : Consent::Safe, &found, cancel);
        const bool there = status.code == Code::Conflict && !found.empty();
        result.insert(QStringLiteral("refused"), status.code == Code::Corrupt ? QStringLiteral("unreadable") : status.code == Code::Unwritable && !found.empty() ? QStringLiteral("away")
            : there ? QStringLiteral("found") : QString());
        QStringList paths;
        for (const BackupFinding& f : found) if (paths.size() < 20) paths << QDir::toNativeSeparators(f.backupPath);
        result.insert(QStringLiteral("found"), paths);
        return status;
    });
}
QUrl RestartReport::folderUrl(const QString& path) const { return path.isEmpty() ? QUrl() : QUrl::fromLocalFile(QFileInfo(QDir::fromNativeSeparators(path)).path()); }
QUrl RestartReport::suggestedCopy(const QString& original, const QString& pattern, const QString& fallback) const {
    if (original.isEmpty()) return QUrl::fromLocalFile(QDir::home().filePath(fallback));
    const QFileInfo info(QDir::fromNativeSeparators(original));
    const QString extension = info.suffix().isEmpty() ? QString() : QLatin1Char('.') + info.suffix();
    return QUrl::fromLocalFile(info.dir().filePath(pattern.arg(info.completeBaseName()) + extension));
}
}
