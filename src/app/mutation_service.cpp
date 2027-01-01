#include "glancelot/mutation_service.hpp"
#include "../core/read_target.hpp"
#include "glancelot/seen_files.hpp"
#include "name_guard.hpp"
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"
#include "mutation_journal.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QSet>
#include <QThreadPool>
#include <QUuid>
#include <QRegularExpression>
#include <QtConcurrent/QtConcurrentRun>
#include "../core/same_file.hpp"
#include <optional>
#include <stop_token>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace glancelot {

namespace {

QString clean(const QString& path) {
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

bool isWindowsReservedStem(const QString& stem) {
    static const QStringList reserved = {
        QStringLiteral("CON"),  QStringLiteral("PRN"),  QStringLiteral("AUX"),  QStringLiteral("NUL"),
        QStringLiteral("COM1"), QStringLiteral("COM2"), QStringLiteral("COM3"), QStringLiteral("COM4"),
        QStringLiteral("COM5"), QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"), QStringLiteral("COM9"),
        QStringLiteral("LPT1"), QStringLiteral("LPT2"), QStringLiteral("LPT3"), QStringLiteral("LPT4"),
        QStringLiteral("LPT5"), QStringLiteral("LPT6"), QStringLiteral("LPT7"), QStringLiteral("LPT8"), QStringLiteral("LPT9")
    };
    return reserved.contains(stem.toUpper());
}

// Why the item at this path isn't renamed, whatever the new name is. Empty when nothing speaks against it.
QString renameRefusal(const QString& path) {
    if (const QString why = name_guard::refusal({path}); !why.isEmpty()) return why;
    return glancelot::detail::tooLongForCommands(assets::detail::nativePath(path))
        ? QCoreApplication::translate("Rename", "The path is too long to rename this here. Shorten the name of a folder above it, then try again.") : QString();
}
QVariantMap validateName(const QString& parentDirectory, const QString& newName, const QString& currentPath);
// Never: a call that returns its result at once, perhaps on the GUI thread, where the journal must not be used. Required: nothing runs
// when it can't be recorded. IfPossible: the user has seen the notice.
enum class Journaling { Never, Required, IfPossible };
// `confirmed`: what the preview named. It must still have the name right before the rename, after the journal was written.
QVariantMap performRename(const QString& sourcePath, const QString& newName, Journaling journaling, const MutationTarget* confirmed = nullptr);
QVariantMap makeFolder(const QString& parentDirectory, const QString& folderName, Journaling journaling);

struct RenamePlan {
    QVariantMap summary;
    QString source, newName;
    std::optional<MutationTarget> snapshot;
    bool executable{}; // file scope, a valid changed name, no collision
    bool cancelled{};
};

// Why the item at this path isn't the one the preview named. Empty: it is.
QString notThePreviewed(const MutationTarget& snapshot) {
    switch (assets::detail::compareToSnapshot(snapshot)) {
    case assets::detail::SnapshotState::Same: return {};
    case assets::detail::SnapshotState::Missing: return QStringLiteral("Missing: it no longer exists.");
    case assets::detail::SnapshotState::Unknown: return QStringLiteral("Unreadable: it couldn't be checked, so it wasn't renamed.");
    case assets::detail::SnapshotState::Changed: break;
    }
    return QStringLiteral("Changed: it changed after the preview, so it wasn't renamed.");
}

// Worker: the preview of a rename. Reads only.
RenamePlan buildRenamePlan(const QString& sourcePath, const QString& newName, assets::Scope scope, const SeenFiles& seen, std::stop_token cancel) {
    namespace fs = std::filesystem;
    RenamePlan plan;
    plan.source = clean(sourcePath);
    plan.newName = newName;
    const fs::path source = assets::detail::nativePath(plan.source);
    const auto expansion = assets::expand({source}, scope, assets::Operation::Rename, nullptr, cancel);
    if (expansion.cancelled || cancel.stop_requested()) { plan.cancelled = true; return plan; }

    QVariantMap summary;
    assets::detail::addCompanionSummary(summary, expansion, scope);
    QVariantList excluded;
    bool collisionFallback = false;
    for (const auto& row : summary.value(QStringLiteral("companions")).toList()) {
        const QVariantMap companion = row.toMap();
        if (companion.value(QStringLiteral("included")).toBool()) continue;
        excluded.append(companion);
        const QString why = companion.value(QStringLiteral("exclusion")).toString();
        collisionFallback = collisionFallback || why == QLatin1String("collision") || why == QLatin1String("ambiguous");
    }
    summary.insert(QStringLiteral("excluded"), excluded);
    summary.insert(QStringLiteral("source"), plan.source);
    summary.insert(QStringLiteral("newName"), newName);

    std::error_code probeError;
    plan.snapshot = snapshotTarget(source, probeError);
    QString error;
    if (error = renameRefusal(plan.source); !error.isEmpty()) {}
    else if (probeError || !plan.snapshot) error = QStringLiteral("Source item does not exist.");
    else if (const SeenFile was = seen.find(plan.source); assets::detail::requestedByName(was, *plan.snapshot)) {}
    else if (const auto match = glancelot::detail::matchSeen(was, *plan.snapshot); match != glancelot::detail::SeenMatch::Same) {
        summary.insert(QStringLiteral("notShown"), true);
        error = match == glancelot::detail::SeenMatch::Changed ? QCoreApplication::translate("Rename", "It changed after it was shown here, so it wasn't renamed. Cancel, check it, then try again.")
            : plan.snapshot->kind == TargetKind::Folder ? QCoreApplication::translate("Rename", "It's another folder by now, so it wasn't renamed. Cancel, check it, then try again.")
                                                        : QCoreApplication::translate("Rename", "It's another file by now, so it wasn't renamed. Cancel, check it, then try again.");
    }

    QVariantList renames, collisions;
    const QFileInfo sourceInfo(plan.source);
    const QString parent = clean(sourceInfo.dir().absolutePath());
    bool asset = scope == assets::Scope::Asset && !expansion.included.empty();
    if (asset) {
        // One new stem for every member, from what was typed for this file. The extension typed, if any, is ignored:
        // every member keeps its own.
        const auto& requested = expansion.included.front().member;
        const QString own = assets::detail::splitAssetName(sourceInfo.fileName(), requested.sidecar).suffix;
        const QString stem = !own.isEmpty() && newName.endsWith(own, Qt::CaseInsensitive)
            ? newName.chopped(own.size()) : assets::detail::splitAssetName(newName, assets::SidecarStyle::None).stem;
        std::vector<std::pair<fs::path, fs::path>> pairs;
        if (error.isEmpty()) pairs = assets::renameAsset(expansion, stem.toStdString());
        if (pairs.empty() && error.isEmpty() && MutationService::isValidFileName(stem, &error)) error = QStringLiteral("Name cannot exceed 255 characters.");
        QSet<QString> froms, tos;
        for (const auto& [from, to] : pairs) froms.insert(clean(assets::detail::displayPath(from)).toCaseFolded());
        for (const auto& [from, to] : pairs) {
            const QString target = clean(assets::detail::displayPath(to));
            renames.append(QVariantMap{{"from", assets::detail::displayPath(from)}, {"to", target}});
            // Case folding included: a target that is only another member's old name is fine, because it moves away.
            const QString key = target.toCaseFolded();
            const bool repeated = tos.contains(key);
            tos.insert(key);
            if (repeated || (!froms.contains(key) && (QFileInfo::exists(target) || QFileInfo(target).isSymLink()))) {
                collisions.append(QVariantMap{{"path", assets::detail::displayPath(from)}, {"target", target}});
            }
        }
    } else if (error.isEmpty()) {
        const QVariantMap validation = validateName(parent, newName, plan.source);
        const QString target = clean(QDir(parent).filePath(newName));
        if (!validation.value(QStringLiteral("valid")).toBool()) {
            error = validation.value(QStringLiteral("error")).toString();
            if (QFileInfo::exists(target)) collisions.append(QVariantMap{{"path", plan.source}, {"target", target}});
        }
        renames.append(QVariantMap{{"from", plan.source}, {"to", target}});
        plan.executable = error.isEmpty() && newName != sourceInfo.fileName();
    }
    summary.insert(QStringLiteral("renames"), renames);
    summary.insert(QStringLiteral("collisions"), collisions);
    summary.insert(QStringLiteral("valid"), error.isEmpty());
    summary.insert(QStringLiteral("error"), error);
    summary.insert(QStringLiteral("collisionFallback"), scope == assets::Scope::Asset && collisionFallback);
    summary.insert(QStringLiteral("refused"), scope == assets::Scope::Asset);
    if (scope == assets::Scope::Asset) {
        summary.insert(QStringLiteral("refusal"), QCoreApplication::translate("Rename", "Renaming a whole set of files together isn't available yet. If one file failed partway, the others couldn't be put back automatically."));
    }
    plan.summary = std::move(summary);
    return plan;
}

} // namespace

struct MutationService::Private {
    QThreadPool* pool = new QThreadPool; // heap-allocated so a worker wedged on a dead share can be abandoned at teardown
    std::stop_source planStop;
    quint64 nextId{}, planningId{}, readyId{}, runningId{};
    std::optional<RenamePlan> ready;
    quint64 folderId{};                     // the folder being created
    QString unrecordedFolder;               // could not be recorded; asking for it again accepts that

    Private() { pool->setMaxThreadCount(3); } // a preview, a rename and a new folder; a wedged one never blocks another
    ~Private() {
        planStop.request_stop();
        if (pool->waitForDone(5000)) delete pool;
    }
};

MutationService::MutationService(QObject* parent)
    : QObject(parent), d(std::make_unique<Private>()) {}

MutationService::~MutationService() = default;

bool MutationService::isValidFileName(const QString& name, QString* error) {
    if (name.trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("Name cannot be empty.");
        return false;
    }

    if (name.length() > 255) {
        if (error) *error = QStringLiteral("Name cannot exceed 255 characters.");
        return false;
    }

    // ASCII control characters (< 32 or 127)
    for (const QChar& ch : name) {
        const ushort code = ch.unicode();
        if (code < 32 || code == 127) {
            if (error) *error = QStringLiteral("Name contains invalid control characters.");
            return false;
        }
    }

    // Forbidden filesystem characters: \ / : * ? " < > |
    static const QString forbidden = QStringLiteral("\\/:*?\"<>|");
    for (const QChar& ch : name) {
        if (forbidden.contains(ch)) {
            if (error) *error = QStringLiteral("Name cannot contain any of the following characters: \\ / : * ? \" < > |");
            return false;
        }
    }

    // Trailing period or space (invalid on Windows and causes issues in portable filesystems)
    if (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' '))) {
        if (error) *error = QStringLiteral("Name cannot end with a period or space.");
        return false;
    }

    // Windows reserved device names (e.g. CON, PRN, AUX, NUL, COM1-9, LPT1-9, or con.txt, aux.png)
    const int dotIndex = name.indexOf(QLatin1Char('.'));
    const QString baseStem = (dotIndex >= 0) ? name.left(dotIndex) : name;
    if (isWindowsReservedStem(baseStem)) {
        if (error) *error = QStringLiteral("\"%1\" is a reserved system device name.").arg(baseStem);
        return false;
    }

    return true;
}

QVariantMap MutationService::validateTargetName(const QString& parentDirectory,
                                               const QString& newName,
                                               const QString& currentPath) const {
    return validateName(parentDirectory, newName, currentPath);
}

namespace {
QVariantMap validateName(const QString& parentDirectory, const QString& newName, const QString& currentPath) {
    QVariantMap result;
    result[QStringLiteral("valid")] = false;
    result[QStringLiteral("error")] = QString();
    result[QStringLiteral("isCaseOnly")] = false;

    QString syntaxError;
    if (!MutationService::isValidFileName(newName, &syntaxError)) {
        result[QStringLiteral("error")] = syntaxError;
        return result;
    }

    if (const QString why = name_guard::refusal({parentDirectory, currentPath}); !why.isEmpty()) {
        result[QStringLiteral("error")] = why;
        return result;
    }
    const QString cleanParent = clean(parentDirectory);
    const QString targetPath = clean(QDir(cleanParent).filePath(newName));

    if (!currentPath.isEmpty()) {
        const QString cleanCurrent = clean(currentPath);
        if (const QString why = renameRefusal(cleanCurrent); !why.isEmpty()) {
            result[QStringLiteral("error")] = why;
            result[QStringLiteral("isFolder")] = QFileInfo(cleanCurrent).isDir(); // the dialog still says what it is
            return result;
        }
        if (glancelot::detail::tooLongForCommands(assets::detail::nativePath(targetPath))) {
            result[QStringLiteral("error")] = QCoreApplication::translate("Rename", "This name makes the path too long. Choose a shorter one.");
            return result;
        }
        if (cleanCurrent == targetPath) {
            // Name is unchanged - valid
            result[QStringLiteral("valid")] = true;
            result[QStringLiteral("isFolder")] = QFileInfo(cleanCurrent).isDir(); // what the dialog is renaming, asked once as it opens
            return result;
        }

        if (cleanCurrent.compare(targetPath, Qt::CaseInsensitive) == 0) {
            // Case-only rename of the current item - valid!
            result[QStringLiteral("valid")] = true;
            result[QStringLiteral("isCaseOnly")] = true;
            return result;
        }
    } else if (glancelot::detail::tooLongForCommands(assets::detail::nativePath(targetPath))) { // a new folder, which no command could change again
        const bool anyName = glancelot::detail::tooLongForCommands(assets::detail::nativePath(cleanParent + QStringLiteral("/x")));
        result[QStringLiteral("error")] = anyName ? QCoreApplication::translate("Rename", "The path is too long to add a folder here. Shorten the name of a folder above it, then try again.") : QCoreApplication::translate("Rename", "This name makes the path too long. Choose a shorter one.");
        return result;
    }

    // Check collision with another item in parent directory
    if (QFileInfo::exists(targetPath) || QDir(targetPath).exists()) {
        result[QStringLiteral("error")] = QStringLiteral("An item with this name already exists.");
        return result;
    }

    result[QStringLiteral("valid")] = true;
    return result;
}
}

QString MutationService::suggestNewFolderName(const QString& parentDirectory,
                                             const QString& baseName) const {
    const QString cleanParent = clean(parentDirectory);
    const QString initial = baseName.trimmed().isEmpty() ? QStringLiteral("New Folder") : baseName.trimmed();

    QString candidate = initial;
    QString targetPath = clean(QDir(cleanParent).filePath(candidate));
    if (!QFileInfo::exists(targetPath) && !QDir(targetPath).exists()) {
        return candidate;
    }

    int suffix = 2;
    while (suffix < 10000) {
        candidate = QStringLiteral("%1 (%2)").arg(initial).arg(suffix);
        targetPath = clean(QDir(cleanParent).filePath(candidate));
        if (!QFileInfo::exists(targetPath) && !QDir(targetPath).exists()) {
            return candidate;
        }
        ++suffix;
    }

    return candidate;
}

QVariantMap MutationService::renamePath(const QString& sourcePath, const QString& newName) {
    QVariantMap result = performRename(sourcePath, newName, Journaling::Never);
    const bool unchanged = result.take(QStringLiteral("unchanged")).toBool();
    if (result.value(QStringLiteral("success")).toBool() && !unchanged) {
        emit pathRenamed(result.value(QStringLiteral("oldPath")).toString(), result.value(QStringLiteral("newPath")).toString());
    }
    return result;
}

quint64 MutationService::planRename(const QString& sourcePath, const QString& newName, const QString& scope, const QVariant& seen) {
    // A newer preview supersedes the one being built and the one waiting. Empty only withdraws.
    d->planStop.request_stop();
    d->planStop = std::stop_source{};
    d->ready.reset();
    d->readyId = d->planningId = 0;
    if (sourcePath.isEmpty()) return 0;
    const quint64 id = ++d->nextId;
    d->planningId = id;
    auto* watcher = new QFutureWatcher<RenamePlan>(this);
    connect(watcher, &QFutureWatcher<RenamePlan>::finished, this, [this, watcher, id] {
        RenamePlan plan = watcher->result();
        watcher->deleteLater();
        if (id != d->planningId) return; // superseded: an older name can't replace a newer preview
        d->planningId = 0;
        if (plan.cancelled) return;
        plan.summary.insert(QStringLiteral("id"), id);
        d->ready = std::move(plan);
        d->readyId = id;
        const QVariantMap summary = d->ready->summary; // a receiver may withdraw the plan while the next one still reads this
        emit renamePlanReady(id, summary);
    });
    watcher->setFuture(QtConcurrent::run(d->pool, [sourcePath, newName, scope = assets::detail::scopeFromName(scope), expected = SeenFiles::from(seen), cancel = d->planStop.get_token()] {
        RenamePlan plan = buildRenamePlan(sourcePath, newName, scope, expected, cancel);
        if (plan.executable && !plan.cancelled) mutation_journal::markUnrecorded(plan.summary, mutation_journal::cannotRecord());
        return plan;
    }));
    return id;
}

bool MutationService::confirmRename(quint64 id) {
    // Asset scope is never executable until B2: it needs the journal to recover from a partial failure.
    if (id == 0 || id != d->readyId || !d->ready || !d->ready->executable || d->runningId) return false;
    const auto plan = std::make_shared<const RenamePlan>(std::move(*d->ready));
    d->ready.reset();
    d->readyId = 0; // one confirmation per plan
    d->runningId = id;
    using Outcome = QVariantMap;
    auto* watcher = new QFutureWatcher<Outcome>(this);
    connect(watcher, &QFutureWatcher<Outcome>::finished, this, [this, watcher, id, plan] {
        const QVariantMap result = watcher->result();
        watcher->deleteLater();
        d->runningId = 0;
        if (result.value(QStringLiteral("unrecorded")).toBool() && !d->planningId && !d->readyId) {
            // Nothing was renamed. Back to the prompt once, which now says that this can't be recorded. Once something newer was
            // asked for, it is a failure like any other, whose error is the whole notice.
            d->ready = *plan;
            d->readyId = ++d->nextId;
            d->ready->summary.insert(QStringLiteral("id"), d->readyId);
            d->ready->summary.insert(QStringLiteral("replaces"), id);
            mutation_journal::markUnrecorded(d->ready->summary, result.value(QStringLiteral("unrecordedReason")).toString());
            const QVariantMap summary = d->ready->summary; // as above
            emit renamePlanReady(d->readyId, summary);
            return;
        }
        const bool success = result.value(QStringLiteral("success")).toBool();
        const QString from = result.value(QStringLiteral("oldPath")).toString(), to = result.value(QStringLiteral("newPath")).toString();
        if (success && !result.value(QStringLiteral("unchanged")).toBool()) emit pathRenamed(from, to);
        emit renameFinished(id, QVariantList{QVariantMap{{"from", from}, {"to", to}, {"success", success}, {"error", result.value(QStringLiteral("error"))},
                                                        {"stranded", result.value(QStringLiteral("stranded")).toBool()}}});
    });
    watcher->setFuture(QtConcurrent::run(d->pool, [plan]() -> QVariantMap {
        // What the preview named or nothing: a replaced or vanished source is reported, never substituted.
        if (const QString why = plan->snapshot ? notThePreviewed(*plan->snapshot) : QStringLiteral("Missing: it no longer exists."); !why.isEmpty())
            return {{"success", false}, {"oldPath", plan->source}, {"newPath", QString()}, {"error", why}};
        return performRename(plan->source, plan->newName, plan->summary.value(QStringLiteral("unrecorded")).toBool() ? Journaling::IfPossible : Journaling::Required, &*plan->snapshot);
    }));
    return true;
}

namespace {
bool renameItem(const QString& from, const QString& to, int& code) {
    if (copy_safety::renameNoReplace(from, to, &code)) return true;
#ifndef Q_OS_WIN
    // A filesystem without a no-replace rename, for a file: take the name with an empty file of our own, which fails if anything
    // has it, and rename over that.
    if (code != EINVAL && code != ENOSYS && code != EOPNOTSUPP) return false;
    const QByteArray source = QFile::encodeName(from), target = QFile::encodeName(to);
    struct stat info {};
    if (::lstat(source.constData(), &info) != 0 || S_ISDIR(info.st_mode)) return false;
    const int placeholder = ::open(target.constData(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (placeholder < 0) { code = errno; return false; }
    ::close(placeholder);
    if (::rename(source.constData(), target.constData()) == 0) return true;
    code = errno;
    ::unlink(target.constData());
#endif
    return false;
}
enum class RenameFailure { Taken, InUse, Denied, Other };
RenameFailure renameFailure(int code) {
#ifdef Q_OS_WIN
    const bool taken = code == ERROR_ALREADY_EXISTS || code == ERROR_FILE_EXISTS;
    const bool inUse = code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION;
    const bool denied = code == ERROR_ACCESS_DENIED || code == ERROR_WRITE_PROTECT;
#else
    const bool taken = code == EEXIST || code == ENOTEMPTY;
    const bool inUse = code == EBUSY;
    const bool denied = code == EACCES || code == EPERM || code == EROFS;
#endif
    return taken ? RenameFailure::Taken : inUse ? RenameFailure::InUse : denied ? RenameFailure::Denied : RenameFailure::Other;
}
// What the system said, in words that help where they can.
QString renameError(int code) {
    switch (renameFailure(code)) {
    case RenameFailure::Taken: return QStringLiteral("An item with this name already exists.");
    case RenameFailure::InUse: return QCoreApplication::translate("Rename", "It's open in another app. Close it there and try again.");
    case RenameFailure::Denied: return QCoreApplication::translate("Rename", "It couldn't be renamed. You may not have permission, or it may be open in another app.");
    case RenameFailure::Other: break;
    }
    return QCoreApplication::translate("Rename", "It couldn't be renamed: %1").arg(qt_error_string(code).trimmed());
}
journal::Outcome journalOutcome(int code) {
    switch (renameFailure(code)) {
    case RenameFailure::Taken: return journal::Outcome::Collision;
    case RenameFailure::InUse: return journal::Outcome::InUse;
    case RenameFailure::Denied: return journal::Outcome::Denied;
    case RenameFailure::Other: break;
    }
    return journal::Outcome::Failed;
}
// Records an operation of one item. False when it must not run; `result` then says why.
bool recordOne(mutation_journal::Recording& recording, journal::ItemIntent intent, Journaling journaling, QVariantMap& result, mutation_journal::Recording::Item& item) {
    using mutation_journal::Recording;
    if (journaling == Journaling::Never) return true;
    journal::OperationHeader header;
    header.kind = intent.kind;
    header.itemCount = 1;
    header.totalPathBytes = mutation_journal::pathBytes(intent.source.path) + mutation_journal::pathBytes(intent.target) + mutation_journal::pathBytes(intent.backupPath);
    if (recording.begin(header) == Recording::Begin::Failed && journaling == Journaling::Required) {
        mutation_journal::markUnrecorded(result, recording.why());
        result[QStringLiteral("error")] = mutation_journal::unrecordedText(recording.why()); // the reason too, for whoever is no longer asked
        return false;
    }
    if (!recording.on()) return true;
    std::vector<journal::ItemIntent> intents{std::move(intent)};
    std::vector<Recording::Item> items;
    if (!recording.plan(intents, items)) {
        result[QStringLiteral("error")] = mutation_journal::stoppedText();
        return false;
    }
    item = items.front();
    return true;
}
journal::TargetSnapshot journalSnapshot(const QString& path) {
    std::error_code error;
    const auto now = glancelot::detail::readTarget(assets::detail::nativePath(path), error);
    journal::TargetSnapshot snapshot = now ? mutation_journal::snapshotOf(*now) : journal::TargetSnapshot{};
    snapshot.path = path;
    return snapshot;
}
// Performs the rename and reports it, without touching the service, so a worker can run it too. Only a worker may record it.
QVariantMap performRename(const QString& sourcePath, const QString& newName, Journaling journaling, const MutationTarget* confirmed) {
    QVariantMap result;
    result[QStringLiteral("success")] = false;
    result[QStringLiteral("oldPath")] = clean(sourcePath);
    result[QStringLiteral("newPath")] = QString();
    result[QStringLiteral("error")] = QString();

    const QString cleanSource = clean(sourcePath);
    const QString unsupported = renameRefusal(cleanSource);
    QFileInfo srcInfo(cleanSource);
    if (!unsupported.isEmpty() || !srcInfo.exists()) {
        result[QStringLiteral("error")] = !unsupported.isEmpty() ? unsupported : QStringLiteral("Source item does not exist.");
        return result;
    }

    const QString parentDir = clean(srcInfo.dir().absolutePath());
    const QVariantMap validation = validateName(parentDir, newName, cleanSource);
    if (!validation.value(QStringLiteral("valid")).toBool()) {
        result[QStringLiteral("error")] = validation.value(QStringLiteral("error")).toString();
        return result;
    }

    const QString cleanTarget = clean(QDir(parentDir).filePath(newName));
    if (cleanSource == cleanTarget) {
        result[QStringLiteral("success")] = true;
        result[QStringLiteral("newPath")] = cleanTarget;
        result[QStringLiteral("unchanged")] = true;
        return result;
    }

    // The name a case-only rename may go through is recorded before the first step: after a crash, nothing else tells whose it is.
    const bool caseOnly = validation.value(QStringLiteral("isCaseOnly")).toBool();
    const QString tempName = QStringLiteral(".tmp_rename_%1").arg(QUuid::createUuid().toString(QUuid::Id128));
    const QString tempPath = clean(QDir(parentDir).filePath(tempName));
    mutation_journal::Recording recording;
    mutation_journal::Recording::Item item;
    if (journaling != Journaling::Never) {
        journal::ItemIntent intent;
        intent.kind = journal::Kind::Rename;
        intent.source = journalSnapshot(cleanSource);
        intent.target = cleanTarget;
        if (caseOnly) intent.backupPath = tempPath;
        if (!recordOne(recording, std::move(intent), journaling, result, item)) return result;
    }
    const auto finish = [&](journal::Outcome outcome, const QString& message = {}) {
        if (!recording.on()) return;
        journal::ItemOutcome done;
        done.outcome = outcome;
        done.message = message;
        if (outcome == journal::Outcome::Done) {
            done.resultIdentity = journalSnapshot(cleanTarget).identity;
            done.undo = std::uint32_t(journal::UndoCapability::ReverseRename);
        }
        recording.outcome(item, std::move(done));
        recording.finish(journal::State::Completed);
    };

    if (const QString why = confirmed ? notThePreviewed(*confirmed) : QString(); !why.isEmpty()) {
        result[QStringLiteral("error")] = why;
        finish(why.startsWith(QLatin1String("Missing")) ? journal::Outcome::Missing : why.startsWith(QLatin1String("Changed")) ? journal::Outcome::Changed : journal::Outcome::Failed, why);
        return result;
    }
    // Never over anything that stands at the new name, whenever it appeared: the check above only gives an early answer.
    int code = 0;
    if (!renameItem(cleanSource, cleanTarget, code)) {
        // Where names ignore case, a new name that differs only in case can count as taken by the item itself. It then goes
        // through a name of its own. Anything else at the new name is another item.
        if (!caseOnly
            || (copy_safety::presenceOf(cleanTarget) == copy_safety::Presence::Present
                && copy_safety::compareFileIdentity(cleanSource, cleanTarget) != copy_safety::FileIdentityMatch::Same)) {
            result[QStringLiteral("error")] = renameError(code);
            finish(journalOutcome(code), renameError(code));
            return result;
        }
        if (!renameItem(cleanSource, tempPath, code)) {
            result[QStringLiteral("error")] = renameError(code);
            finish(journalOutcome(code), renameError(code));
            return result;
        }
        if (!renameItem(tempPath, cleanTarget, code)) {
            int back = 0;
            if (renameItem(tempPath, cleanSource, back)) {
                result[QStringLiteral("error")] = renameError(code);
            } else {
                result[QStringLiteral("stranded")] = true; // the item is under neither name
                result[QStringLiteral("error")] = QCoreApplication::translate("Rename", "The rename stopped halfway, and the old name couldn't be put back. The item is now called “%1”, in “%2”. Nothing in it was changed.")
                    .arg(tempName, QDir::toNativeSeparators(parentDir));
            }
            finish(result.contains(QStringLiteral("stranded")) ? journal::Outcome::OriginalDisplaced : journalOutcome(code), result.value(QStringLiteral("error")).toString());
            return result;
        }
    }

    finish(journal::Outcome::Done);
    result[QStringLiteral("success")] = true;
    result[QStringLiteral("newPath")] = cleanTarget;
    return result;
}

QVariantMap makeFolder(const QString& parentDirectory, const QString& folderName, Journaling journaling) {
    QVariantMap result;
    result[QStringLiteral("success")] = false;
    result[QStringLiteral("path")] = QString();
    result[QStringLiteral("error")] = QString();

    const QString cleanParent = clean(parentDirectory);
    const QString unsupported = name_guard::refusal({cleanParent});
    QDir parentDir(cleanParent);
    if (!unsupported.isEmpty() || !parentDir.exists()) {
        result[QStringLiteral("error")] = !unsupported.isEmpty() ? unsupported : QStringLiteral("Parent directory does not exist.");
        return result;
    }

    const QVariantMap validation = validateName(cleanParent, folderName, {});
    if (!validation.value(QStringLiteral("valid")).toBool()) {
        result[QStringLiteral("error")] = validation.value(QStringLiteral("error")).toString();
        return result;
    }

    const QString cleanTarget = clean(parentDir.filePath(folderName));
    mutation_journal::Recording recording;
    mutation_journal::Recording::Item item;
    journal::ItemIntent intent;
    intent.kind = journal::Kind::CreateFolder;
    intent.source.path = intent.target = cleanTarget;
    intent.source.kind = TargetKind::Folder;
    if (!recordOne(recording, std::move(intent), journaling, result, item)) return result;
    bool made = parentDir.mkdir(folderName);
    if (!made) result[QStringLiteral("error")] = QStringLiteral("The system didn't allow it. Check that you can write to this folder.");
    // Not in a call that answers at once: it would wait for the drive, perhaps on the GUI thread.
    const bool saved = !made || journaling == Journaling::Never || copy_safety::saveNamesIn(cleanParent);
    if (!saved) {
        made = false;
        result[QStringLiteral("error")] = QStringLiteral("The drive reported an error.");
    }
    if (recording.on()) {
        journal::ItemOutcome outcome;
        outcome.outcome = made ? journal::Outcome::Done : journal::Outcome::Failed;
        outcome.message = result.value(QStringLiteral("error")).toString();
        if (made) outcome.resultIdentity = journalSnapshot(cleanTarget).identity;
        recording.outcome(item, std::move(outcome));
        recording.finish(journal::State::Completed);
    }
    if (!saved && !parentDir.rmdir(folderName)) { // our own, and only while it is empty
        result[QStringLiteral("left")] = true;
        result[QStringLiteral("error")] = QStringLiteral("The drive reported an error, and the new folder couldn't be removed again.");
    }
    if (!made) return result;

    result[QStringLiteral("success")] = true;
    result[QStringLiteral("path")] = cleanTarget;
    // After an earlier error for the place the drive isn't believed any more, so the person is told.
    if (journaling != Journaling::Never && copy_safety::isInUnsavedFolder(cleanParent)) result[QStringLiteral("unconfirmed")] = true;
    return result;
}
}

QVariantMap MutationService::createFolder(const QString& parentDirectory, const QString& folderName) {
    const QVariantMap result = makeFolder(parentDirectory, folderName, Journaling::Never);
    if (result.value(QStringLiteral("success")).toBool()) emit folderCreated(result.value(QStringLiteral("path")).toString());
    return result;
}

quint64 MutationService::startCreateFolder(const QString& parentDirectory, const QString& folderName) {
    if (folderName.isEmpty()) { d->unrecordedFolder.clear(); return 0; } // only withdraws the offer, as an empty planRename does
    if (d->folderId) return 0;
    const quint64 id = d->folderId = ++d->nextId;
    const QString wanted = clean(QDir(clean(parentDirectory)).filePath(folderName));
    const Journaling journaling = std::exchange(d->unrecordedFolder, QString()) == wanted ? Journaling::IfPossible : Journaling::Required;
    auto* watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, id, wanted] {
        const QVariantMap result = watcher->result();
        watcher->deleteLater();
        d->folderId = 0;
        if (result.value(QStringLiteral("unrecorded")).toBool()) d->unrecordedFolder = wanted;
        if (result.value(QStringLiteral("success")).toBool()) emit folderCreated(result.value(QStringLiteral("path")).toString());
        emit folderFinished(id, result);
    });
    watcher->setFuture(QtConcurrent::run(d->pool, [parentDirectory, folderName, journaling] { return makeFolder(parentDirectory, folderName, journaling); }));
    return id;
}

} // namespace glancelot

