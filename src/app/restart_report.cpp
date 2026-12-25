#include "restart_report.hpp"
#include "mutation_journal.hpp"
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

struct Kept {
    QVariantList rows;
    bool more{};
    QVariantList unclear;
};
QVariantMap row(OperationId id, const char* type, const char* state, quint32 index, const QString& original, const QString& path, int copies) {
    return {{"operation", idText(id)}, {"index", int(index)}, {"type", QLatin1String(type)}, {"state", QLatin1String(state)}, {"name", fileNameOf(original)},
            {"path", QDir::toNativeSeparators(path)}, {"original", QDir::toNativeSeparators(original)},
            {"canPutBack", false}, {"canTrash", false}, {"canSaveCopy", false}, {"copies", copies}};
}
QVariantMap fileRow(const BackupFinding& f, bool damaged, int copies) {
    if (copy_safety::isTemporaryName(fileNameOf(f.backupPath))) return row(f.operation, "partial", damaged ? "damaged" : "", f.index, f.targetPath, f.backupPath, copies);
    const char* state = "later";
    switch (f.state) {
    case BackupState::RestoreFailed: state = "free"; break;
    case BackupState::TargetOccupied: case BackupState::TrashFailed: state = "occupied"; break;
    case BackupState::IdentityMismatch: state = "changed"; break;
    default: if (damaged) state = "damaged"; break;
    }
    QVariantMap r = row(f.operation, "file", state, f.index, f.targetPath, f.backupPath, copies);
    r["canPutBack"] = f.state == BackupState::RestoreFailed;
    r["canTrash"] = f.state != BackupState::RecordDamaged;      // only an item of a healthy record can be acted on
    return r;
}
// Without a result, or away from its own name when somebody last looked.
bool isOpen(const OperationJournal::ItemRecord& item) {
    return !item.outcome || item.outcome->outcome == journal::Outcome::Unknown || item.outcome->outcome == journal::Outcome::OriginalDisplaced;
}
// A record that names no file that is there now, but leaves a result open.
QVariantMap unclearRow(const OperationJournal& journal, const journal::OperationSummary& s) {
    QVariantMap r = row(s.id, "unclear", "", 0, {}, {}, 0);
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
// Everything that is kept now, from the records that say so.
Kept look(OperationJournal& journal, std::stop_token cancel) {
    Kept kept;
    const auto add = [&kept](QVariantMap value) {
        if (kept.rows.size() >= RestartReport::kMaxRows) kept.more = true; else kept.rows.append(std::move(value));
    };
    for (const journal::OperationSummary& s : journal.list()) {
        if (cancel.stop_requested()) break;
        if (!s.needsAttention && s.heldBackups == 0 && s.displaced == 0) continue;
        journal::Status status;
        const auto held = journal.stillHeld(s.id, &status, cancel);
        const auto copies = journal.keptCopies(s.id);
        const int count = int(copies.size());
        if (status.code == Code::Conflict) continue;            // gone meanwhile, or a newer version's
        if (status.code == Code::Busy && !s.damaged && !count) continue;    // a window runs it
        if (status.code != Code::Ok) { add(row(s.id, "record", s.damaged ? "damaged" : "busy", 0, {}, {}, count)); continue; }
        const bool damaged = s.damaged || held.partLost;
        for (const BackupFinding& f : held.files) add(fileRow(f, damaged, count));
        kept.more |= held.more;
        for (const auto& c : copies) {
            QVariantMap r = row(s.id, "copy", "", c.index, c.original, {}, count);
            r["canSaveCopy"] = true;
            add(std::move(r));
        }
        if (held.away) add(row(s.id, "record", "away", held.away->index, held.away->targetPath, held.away->backupPath, count));
        else if (damaged && held.files.empty() && !count) add(row(s.id, "record", "damaged", 0, {}, {}, count));
        else if (!damaged && s.reconciled && (s.unknown || s.displaced) && held.files.empty() && !count) {
            if (kept.unclear.size() >= RestartReport::kMaxRows) kept.more = true; else kept.unclear.append(unclearRow(journal, s));
        }
    }
    return kept;
}

// What was announced, so that the next start doesn't say the same again. One line for each thing; without the file everything is new.
QString announcedPath(const QString& directory) { return directory + QStringLiteral("/announced.txt"); }
QByteArray fingerprint(OperationId id, quint32 index, const char* what, const QString& path) {
    const QString text = QStringLiteral("%1 %2 %3 %4").arg(idText(id)).arg(index).arg(QLatin1String(what), path);
    return QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex().first(32);
}
QSet<QByteArray> readAnnounced(const QString& directory) {
    QSet<QByteArray> lines;
    QFile file(announcedPath(directory));
    if (file.open(QIODevice::ReadOnly)) for (const QByteArray& line : file.read(1 << 20).split('\n')) if (!line.isEmpty()) lines.insert(line);
    return lines;
}
bool writeAnnounced(const QString& directory, const QSet<QByteArray>& lines) {
    QSaveFile file(announcedPath(directory));
    if (!file.open(QIODevice::WriteOnly)) return false;
    for (const QByteArray& line : lines) file.write(line + '\n');
    return file.commit();
}

struct Checked {
    QVariantMap report;             // empty when there is nothing new
    QSet<QByteArray> announced;     // what to remember once it was shown
};
Checked describe(OperationJournal& journal, const OperationJournal::ReconcileReport& report, const Kept& kept, const QSet<QByteArray>& before) {
    constexpr int kMaxPaths = 20;
    Checked checked;
    QVariantList operations, restored;
    for (const BackupFinding& f : report.backups) {
        if (f.state != BackupState::Restored) { checked.announced.insert(fingerprint(f.operation, f.index, "held", f.backupPath)); continue; }
        if (restored.size() < RestartReport::kMaxRows) restored.append(QVariantMap{{"name", fileNameOf(f.targetPath)}, {"path", QDir::toNativeSeparators(f.targetPath)}});
    }
    for (const OperationId id : report.damaged) checked.announced.insert(fingerprint(id, 0, "damaged", {}));
    // A result that stayed unclear is said until somebody has seen it; the engine tells it only once.
    std::vector<OperationJournal::Reconciled> interrupted = report.operations;
    QHash<quint64, journal::OperationSummary> known;
    for (auto& s : journal.list()) {
        if (s.reconciled && s.needsAttention && !s.damaged && s.unknown > 0) {
            checked.announced.insert(fingerprint(s.id, 0, "unclear", {}));
            const bool told = std::any_of(interrupted.begin(), interrupted.end(), [&s](const auto& r) { return r.id == s.id; });
            if (!told && !before.contains(fingerprint(s.id, 0, "unclear", {}))) {
                OperationJournal::Reconciled again;
                again.id = s.id;
                again.stillUnknown = s.unknown;
                interrupted.push_back(again);
            }
        }
        known.insert(s.id.value, std::move(s));
    }
    if (interrupted.empty() && before.contains(checked.announced)) return {};    // a file that was put back comes with its operation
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
                                      {"done", listed ? s->done : r.resolvedDone}, {"notStarted", listed ? s->notStarted : r.notStarted},
                                      {"unknown", r.stillUnknown}, {"unreachable", r.unreachable}, {"unknownPaths", r.stillUnknown ? paths : QStringList()}});
    }
    checked.report = {{"operationsNotListed", int(interrupted.size()) - int(operations.size())}, {"operations", operations}, {"restored", restored},
                      {"kept", int(kept.rows.size())}};
    return checked;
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
    std::optional<QSet<QByteArray>> toRemember;
    quint64 newest{}, nextId{};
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
    static Looked lookNow(OperationJournal* journal, const std::stop_token& cancel) {
        Looked looked;
        looked.usable = journal != nullptr;
        if (journal) looked.kept = look(*journal, cancel);
        looked.finished = !cancel.stop_requested();
        return looked;
    }
    void take(Looked looked, quint64 request) {
        if (!looked.finished || request != newest) return;      // a newer look is on its way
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
        run([opener = opener, action = std::move(action), name = QString::fromLatin1(name), cancel = stop.get_token()] {
            const auto journal = opener->get();
            Answer answer;
            answer.result.insert(QStringLiteral("action"), name);
            answer.result.insert(QStringLiteral("ok"), false);
            answer.result.insert(QStringLiteral("code"), QStringLiteral("unavailable"));
            answer.result.insert(QStringLiteral("detail"), QString());
            if (journal) {
                const journal::Status status = action(*journal, answer.result, cancel);
                answer.result.insert(QStringLiteral("ok"), status.code == Code::Ok);
                answer.result.insert(QStringLiteral("code"), codeName(status.code));
                answer.result.insert(QStringLiteral("detail"), status.detail);
            }
            answer.looked = lookNow(journal.get(), cancel);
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
    d->run([opener = d->opener, cancel = d->stop.get_token()] {
        Answer answer;
        const auto journal = opener->get();
        // Only operations whose window is gone: a running one, here or in another window, holds its lock.
        const auto report = journal ? journal->reconcile(cancel) : OperationJournal::ReconcileReport{};
        answer.looked = Private::lookNow(journal.get(), cancel);
        if (journal && answer.looked.finished) answer.checked = describe(*journal, report, answer.looked.kept, readAnnounced(opener->directory()));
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
    if (!d->opener) return;
    const quint64 request = ++d->newest;
    d->run([opener = d->opener, cancel = d->stop.get_token()] { return Private::lookNow(opener->get().get(), cancel); },
           [this, request](Private::Looked looked) { d->take(std::move(looked), request); });
}
void RestartReport::announcementShown() {
    if (!d->opener || !d->toRemember) return;
    // When it can't be written, the next start says it again.
    d->run([opener = d->opener, lines = *std::exchange(d->toRemember, std::nullopt)] { return writeAnnounced(opener->directory(), lines); }, [](bool) {});
}
QString RestartReport::state() const { return d->state; }
QVariantList RestartReport::kept() const { return d->now.rows; }
bool RestartReport::more() const { return d->now.more; }
QVariantList RestartReport::unclear() const { return d->now.unclear; }
bool RestartReport::busy() const { return d->running > 0; }

quint64 RestartReport::putBack(const QString& operation, int index) {
    const auto id = Private::parse(operation);
    if (!id) return 0;
    return d->act("putBack", [id = *id, index](OperationJournal& journal, QVariantMap&, const std::stop_token&) { return journal.restoreBackup(id, quint32(index)); });
}
quint64 RestartReport::moveToTrash(const QString& operation, int index) {
    const auto id = Private::parse(operation);
    if (!id) return 0;
    return d->act("trash", [id = *id, index](OperationJournal& journal, QVariantMap&, const std::stop_token&) { return journal.trashBackup(id, quint32(index)); });
}
quint64 RestartReport::saveCopy(const QString& operation, int index, const QUrl& target) {
    const auto id = Private::parse(operation);
    if (!id || !target.isLocalFile()) return 0;
    return d->act("saveCopy", [id = *id, index, path = target.toLocalFile()](OperationJournal& journal, QVariantMap& result, const std::stop_token&) {
        const journal::Status status = journal.saveCopy(id, quint32(index), path);
        result.insert(QStringLiteral("path"), QDir::toNativeSeparators(path));
        result.insert(QStringLiteral("verified"), status.code == Code::Ok && status.detail.isEmpty());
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
        result.insert(QStringLiteral("refused"), status.code == Code::Corrupt ? QStringLiteral("unreadable") : status.code == Code::Unwritable ? QStringLiteral("away")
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
