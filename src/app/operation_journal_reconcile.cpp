#include "operation_journal_internal.hpp"
#include "copy_safety.hpp"
#include "display_text.hpp"
#include "name_guard.hpp"
#include "../core/link_policy.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

// What the disk says about an interrupted operation, and the few things reconcile may do about it: remove a partial copy, a
// preimage that is no longer needed or an extra hard link, and move an original back to its own empty name. Whenever the
// evidence is incomplete the file stays where it is and the item is reported.
namespace glancelot::journal {
using namespace detail;
namespace {
QString folderOf(const QString& path) { return QDir::cleanPath(QFileInfo(path).path()); }
// For sentences only.
QString shown(const QString& path) { return glancelot::detail::displayName(QDir::toNativeSeparators(path)); }
QString shownName(const QString& path) { return glancelot::detail::displayName(QFileInfo(path).fileName()); }

#ifdef Q_OS_WIN
// With the \\?\ prefix, so that a path over MAX_PATH isn't reported as missing.
std::wstring nativePath(const QString& path) {
    const QString native = QDir::toNativeSeparators(QDir::cleanPath(path));
    if (native.startsWith(QLatin1String("\\\\?\\"))) return native.toStdWString();
    if (native.startsWith(QLatin1String("\\\\"))) return (QLatin1String("\\\\?\\UNC\\") + native.mid(2)).toStdWString();
    return (QLatin1String("\\\\?\\") + native).toStdWString();
}
QString systemError(DWORD code) { return QStringLiteral("Windows error %1").arg(code); }
#else
QByteArray nativePath(const QString& path) { return QFile::encodeName(path); }
QString systemError(int code) { return QString::fromLocal8Bit(std::strerror(code)); }
#endif

quint64 linkCount(const QString& path) {
#ifdef Q_OS_WIN
    const HANDLE handle = CreateFileW(nativePath(path).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return 0;
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileInformationByHandle(handle, &info);
    CloseHandle(handle);
    return ok ? info.nNumberOfLinks : 0;
#else
    struct stat info {};
    return ::lstat(nativePath(path).constData(), &info) == 0 ? quint64(info.st_nlink) : 0;
#endif
}
// A read-only file goes too: a partial takes the attribute over from its source. It is the file's own attribute, shared by all its
// names, so it is never cleared while another name exists.
bool removeName(const QString& path) {
#ifdef Q_OS_WIN
    const std::wstring name = nativePath(path);
    if (DeleteFileW(name.c_str())) return true;
    const DWORD attributes = GetFileAttributesW(name.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_READONLY)) return false;
    if (linkCount(path) > 1) {      // 0: the volume counts none
        const HANDLE handle = CreateFileW(name.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE) return false;
        FILE_DISPOSITION_INFO_EX one{FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS | FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE};
        const bool gone = SetFileInformationByHandle(handle, FileDispositionInfoEx, &one, sizeof(one)) != 0;
        CloseHandle(handle);
        return gone;
    }
    if (!SetFileAttributesW(name.c_str(), attributes & ~DWORD(FILE_ATTRIBUTE_READONLY))) return false;
    if (DeleteFileW(name.c_str())) return true;
    SetFileAttributesW(name.c_str(), attributes);
    return false;
#else
    return ::unlink(nativePath(path).constData()) == 0;
#endif
}

// Two names of one file, proven: removing one of them loses nothing.
bool extraName(const QString& held, const Look& heldLook, const QString& name, const Look& nameLook) {
    const MutationTarget &a = heldLook.now, &b = nameLook.now;
    return a.kind == TargetKind::File && b.kind == TargetKind::File && !a.link && !b.link && a.identity.file != 0 && a.identity == b.identity
        && copy_safety::compareFileIdentity(held, name) == copy_safety::FileIdentityMatch::Same && linkCount(held) >= 2;
}

// A copy under a temporary name that may be all that is left of its original. Marked, so that a sweep that asks another journal leaves it
// alone too. Not while it has a second name: that is the finished file then, and the mark would be on both. Some volumes count no names (0).
void keepPartial(const QString& path, const MutationTarget& now) {
    if (now.kind == TargetKind::File && !now.link && copy_safety::isTemporaryName(QFileInfo(path).fileName()) && linkCount(path) < 2) copy_safety::makeReadOnly(path);
}

// Whether the new name of a file is on the device. `reported` is set when the drive reported an error.
Synced askForName(const QString& path, bool* reported) {
    if (const Synced folder = syncFolder(folderOf(path), reported); folder != Synced::Yes) return folder;
#ifdef Q_OS_WIN
    // One that can't be opened for writing, because it is read-only or in use, can't be asked about. For a folder there is nothing to ask.
    const HANDLE handle = CreateFileW(nativePath(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        const DWORD attributes = GetFileAttributesW(nativePath(path).c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) ? Synced::Yes : Synced::CannotTell;
    }
    const bool ok = FlushFileBuffers(handle);
    const DWORD code = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(handle);
    if (!ok) {
        *reported = code != ERROR_INVALID_FUNCTION && code != ERROR_NOT_SUPPORTED && code != ERROR_CALL_NOT_IMPLEMENTED;
        return *reported ? Synced::No : Synced::CannotTell;
    }
#endif
    return Synced::Yes;
}
// The same, and No without asking when the drive reported an error for the folder, or for one above it, since the program was started.
Synced syncName(const QString& path) {
    const QString folder = folderOf(path);
    Synced answer = Synced::No;
    if (copy_safety::isInUnsavedFolder(folder)) return answer;
    copy_safety::askAboutFolder(folder, [&](bool known) {
        bool reported = false;
        if (!known) answer = askForName(path, &reported);
        return reported;
    });
    return answer;
}
// No folder between the operation's destination and `path` is a link. The operation made those folders itself, so a link there came later
// and leads somewhere else. The destination itself may be one, or be below one.
bool withoutLinks(const QString& destination, const QString& path) {
    if (destination.isEmpty() || !inside(destination, path)) return true;
    for (QString folder = folderOf(path); inside(destination, folder); folder = folderOf(folder)) {
        const QFileInfo info(folder);
        if (info.isSymLink() || info.isJunction()) return false;
    }
    return true;
}

// Unconfirmed: the file has its name again, but the drive reported an error when it was told to save that. The next start looks again.
enum class Moved { Yes, Unconfirmed, Occupied, Failed };
#ifndef Q_OS_WIN
int renameNoReplace(const QString& from, const QString& to) {
#if defined(Q_OS_LINUX)
    return ::renameat2(AT_FDCWD, nativePath(from).constData(), AT_FDCWD, nativePath(to).constData(), RENAME_NOREPLACE) == 0 ? 0 : errno;
#elif defined(Q_OS_MACOS)
    return ::renamex_np(nativePath(from).constData(), nativePath(to).constData(), RENAME_EXCL) == 0 ? 0 : errno;
#else
    (void)from; (void)to;
    return ENOSYS;
#endif
}
#endif
// Gives a file the name `to` beside the one it has. It takes nothing away, and nothing that stands at `to` is replaced. 0, or the
// system's error, for example on a volume that has no second names.
#ifdef Q_OS_WIN
DWORD addName(const QString& from, const QString& to) {
    if (hook(Point::AddName, from)) return ERROR_INVALID_FUNCTION;
    return CreateHardLinkW(nativePath(to).c_str(), nativePath(from).c_str(), nullptr) ? DWORD(ERROR_SUCCESS) : GetLastError();
}
#else
int addName(const QString& from, const QString& to) {
    if (hook(Point::AddName, from)) return EPERM;
    return ::linkat(AT_FDCWD, nativePath(from).constData(), AT_FDCWD, nativePath(to).constData(), 0) == 0 ? 0 : errno;
}
#endif
// Never replaces what stands at `to`, whenever it appeared, and never copies. `ask` finds out whether the new name is on the device.
Moved moveBack(const QString& from, const QString& to, bool folder, QString* error, const std::function<Synced(const QString&)>& ask = syncName) {
    const auto confirmed = [&] {
        if (ask(to) != Synced::No) return true;
        *error = QStringLiteral("the drive reported an error");
        return false;
    };
    if (name_guard::ambiguous({from, to})) { *error = name_guard::text(); return Moved::Failed; }
    if (hook(Point::MoveBack, from)) { *error = QStringLiteral("access denied"); return Moved::Failed; }
#ifdef Q_OS_WIN
    (void)folder;
    if (MoveFileExW(nativePath(from).c_str(), nativePath(to).c_str(), MOVEFILE_WRITE_THROUGH)) return confirmed() ? Moved::Yes : Moved::Unconfirmed;
    const DWORD code = GetLastError();
    *error = systemError(code);
    return code == ERROR_ALREADY_EXISTS || code == ERROR_FILE_EXISTS ? Moved::Occupied : Moved::Failed;
#else
    // Folders have one name only, and two names of a file can't be told from two files where files have no number.
    const bool oneName = folder || look(from).now.identity.file == 0;
    int code = oneName ? 0 : addName(from, to);
    if (!oneName && code == 0) {
        if (!confirmed()) return Moved::Unconfirmed;    // with both names, until a start that can save the first one
        hook(Point::MoveBackLinked, from);
        // The drive may have taken long, and another program may have used the name meanwhile.
        const Look first = look(from), second = look(to);
        if (first.seen != Seen::Present || second.seen != Seen::Present) { *error = QStringLiteral("the file or its name can't be read any more"); return Moved::Failed; }
        if (first.now.identity.file == 0 || second.now.identity.file == 0) { *error = QStringLiteral("it couldn't be checked whether both names are one file"); return Moved::Failed; }
        if (first.now.identity != second.now.identity) { *error = systemError(EEXIST); return Moved::Occupied; }
        if (::unlink(nativePath(from).constData()) == 0) return Moved::Yes;
        code = errno;       // both names stay; the next start removes the extra one
    } else {
        // Some volumes have no second names.
        if (oneName || code == EPERM || code == EOPNOTSUPP || code == ENOSYS) code = renameNoReplace(from, to);
    }
    if (code == 0) return confirmed() ? Moved::Yes : Moved::Unconfirmed;
    *error = systemError(code);
    return code == EEXIST ? Moved::Occupied : Moved::Failed;
#endif
}

// Whether the folder lists exactly this spelling. On a volume that ignores case, "a.jpg" and "A.jpg" both open the same file.
bool storedAs(const QString& path) {
    const QString name = QFileInfo(path).fileName();
    QDirIterator it(folderOf(path), QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    while (it.hasNext()) if (QFileInfo(it.next()).fileName() == name) return true;
    return false;
}

// What is at a path in the folder whose volume was recorded with the intent. Another card at the same place is not that folder.
Look lookIn(const QString& path, quint64 volume) {
    Look at = look(path, volume);
    quint64 now{};
    if (at.seen == Seen::Present && volume && (folderVolume(folderOf(path), &now) != Seen::Present || now != volume)) at.seen = Seen::Unreachable;
    return at;
}
// The recorded file with its recorded content, as far as a stat can tell. A record that has only the file's path says nothing of it: its
// zeros would match an empty file of the year 1970.
bool untouched(const TargetSnapshot& recorded, const Look& now) {
    if (recorded.kind == TargetKind::File && !recorded.link && recorded.identity.file == 0 && recorded.bytes == 0 && recorded.modified == 0) return false;
    return now.seen == Seen::Present && matches(recorded, now.now, true)
        && (recorded.kind != TargetKind::File || (qint64(now.now.bytes) == recorded.bytes && now.now.modified == recorded.modified));
}
// The original by identity and size: what the backup table asks before anything is moved back.
bool isOriginal(const TargetSnapshot& original, const Look& held) {
    return matches(original, held.now) && (original.kind != TargetKind::File || qint64(held.now.bytes) == original.bytes);
}

struct Verdict {
    bool resolved{true};            // false: something can't be read now, so the next start looks again
    Outcome outcome{Outcome::Unknown};
    std::uint32_t undo{};
    FileIdentity result;
    QString message;
    bool dropPreimage{};
};
Verdict notStarted() { return {true, Outcome::Pending, 0, {}, {}, false}; }
Verdict unknown(const QString& evidence) { return {true, Outcome::Unknown, 0, {}, evidence, false}; }
Verdict tryLater() { return {false, Outcome::Unknown, 0, {}, {}, false}; }
Verdict done(UndoCapability undo, const Look& at) { return {true, Outcome::Done, std::uint32_t(undo), at.now.identity, {}, false}; }

void addFinding(OperationJournal::ReconcileReport& report, BackupFinding finding) {
    if (report.backups.size() >= std::size_t(kMaxBackupFindings)) ++report.backupsNotListed;
    else report.backups.push_back(std::move(finding));
}

// What the user reads about a file at a held name. An in-place write removes its own older copy, so what it leaves may be another
// program's newer one.
QString stillThere(const ItemIntent& intent, const TargetSnapshot& original, const QString& path) {
    return (intent.preimagePath.isEmpty() ? QStringLiteral("An older copy of %1 is still in this folder as %2.")
                                          : QStringLiteral("Another version of %1 is still in this folder as %2.")).arg(shownName(original.path), shownName(path));
}
QString notTheOriginal(const QString& path) { return QStringLiteral("%1 is not the file that was recorded, so it was not moved.").arg(shown(path)); }
QString nameIsFree(const TargetSnapshot& original, const QString& path) {
    return QStringLiteral("%1 is no longer in this folder. An older copy is kept as %2.").arg(shownName(original.path), shown(path));
}

// One pass over one operation whose owner is gone.
class Pass {
public:
    Pass(const Core& core, quint64 id, Claim& claim, std::stop_token cancel, OperationJournal::ReconcileReport& report)
        : core_(core), id_(id), claim_(claim), cancel_(std::move(cancel)), report_(report),
          interrupted_(!claim.scan.reconciled && (!terminal(claim.scan.state) || claim.scan.unresolved() > 0)), file_(core.operationPath(id)) {
        counts_.id = {id};
    }
    void run() {
        waiting_.addData(QByteArrayView("waiting"));
        if (!file_.open(QIODevice::ReadOnly)) return;
        for (const ItemState& item : claim_.scan.items) {
            if (cancel_.stop_requested()) { complete_ = false; break; }
            const bool open = interrupted_ && item.outcome == Outcome::Unknown && !item.final;
            if (interrupted_ && item.final) ++counts_.stillUnknown;
            if (!open && !interrupted_ && !item.holdsOriginal()) continue;
            if (!resolve(item, open)) { complete_ = false; break; }
        }
        const bool written = flush();
        const bool learned = counts_.resolvedDone || counts_.notStarted || counts_.backupsRestored || counts_.partialsRemoved;
        // Reported once: what is out of reach now was already out of reach at an earlier start, and nothing else happened.
        const QString waiting = counts_.unreachable ? QString::fromLatin1(waiting_.result().toHex().first(16)) : QString();
        const bool news = waiting.isEmpty() || waiting != claim_.scan.waiting || learned;
        if (written) {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if ((interrupted_ || (gaveUp_ && !claim_.scan.reconciled)) && complete_) claim_.log.append(stateLine(std::nullopt, true, now));
            else if (waiting != claim_.scan.waiting && !cancel_.stop_requested()) claim_.log.append(stateLine(std::nullopt, false, now, waiting));
        }
        if (!news) return;
        for (BackupFinding& finding : away_) add(std::move(finding));
        if (interrupted_ || learned || counts_.stillUnknown) report_.operations.push_back(counts_);
    }
private:
    struct Held { enum What { None, Unreachable, Restored, ExtraRemoved, Kept } what{None}; BackupState state{}; QString path, message;
                  bool notLanded{}; };      // the original was seen where it can only be if the new content never took its name

    // False when the pass can't go on: the record is damaged or can't be written.
    bool resolve(const ItemState& item, bool open) {
        ItemIntent intent;
        ItemOutcome outcome;
        std::optional<BackupState> before;
        QJsonObject o;
        Where where;
        if (!readRecordAt(file_, item.intentAt, &o) || !readIntent(o, &intent, &where)) return false;
        folder_ = where.volume;
        if (!folder_ && folderOf(intent.target) == folderOf(intent.source.path)) folder_ = intent.source.identity.volume;
        if (item.outcomeAt >= 0 && (!readRecordAt(file_, item.outcomeAt, &o) || !readOutcome(o, &outcome, &before))) return false;
        outcome.index = item.index;
        const bool displaced = item.outcome == Outcome::OriginalDisplaced;
        const bool inPlace = intent.kind == Kind::SidecarWrite || intent.kind == Kind::LosslessTransform;
        const TargetSnapshot& original = intent.overwritten ? *intent.overwritten : intent.source;

        // Through a link nothing is judged, moved or removed. An item that holds a file waits until the folder is one again.
        const QString& hidden = intent.backupPath.isEmpty() ? intent.replacedPath : intent.backupPath;
        const bool direct = reached(folderOf(intent.target.isEmpty() ? intent.source.path : intent.target));
        Held held = direct ? lookForHeld(intent, original, before) : hidden.isEmpty() ? Held{} : Held{Held::Unreachable, {}, hidden, {}};
        // Why the move back failed is known only from the start that tried it. Any other recorded message is about the item, not the file.
        if (before == BackupState::RestoreFailed && held.what == Held::Kept && held.state == *before && !outcome.message.isEmpty()) held.message = outcome.message;
        if (held.what == Held::Unreachable) {
            later(item);
            if (before) away_.push_back(finding(intent, original, {Held::Kept, *before, held.path, QStringLiteral("Its folder can't be read right now.")}));
            if (open || (displaced && !before)) ++counts_.stillUnknown;
            return true;
        }
        Verdict verdict{true, item.outcomeAt >= 0 ? item.outcome : Outcome::Unknown, item.undo, outcome.resultIdentity, outcome.message, false};
        bool judged = false;
        const auto decide = [&] { verdict = byKind(item, intent, inPlace); judged = true; };
        switch (held.what) {
        case Held::ExtraRemoved:
            if (!interrupted_ && (!inPlace || item.outcome == Outcome::Done)) { if (item.outcome != Outcome::Done) verdict = notStarted(); break; }    // nothing to report
            [[fallthrough]];
        case Held::Restored:
            // For an in-place write the checksums decide what happens to the preimage (R3-N6).
            if (inPlace) decide(); else { verdict = notStarted(); judged = true; }
            break;
        case Held::Kept:
            if (open && inPlace && held.state == BackupState::TargetOccupied && !held.notLanded) { decide(); break; }
            if (!open && !(displaced && (!before || held.state != *before))) break;     // already reported; only the finding is repeated
            verdict = unknown(held.message);
            if (held.state == BackupState::RestoreFailed) verdict.outcome = Outcome::OriginalDisplaced;
            verdict.resolved = !waits(held.path);
            judged = true;
            break;
        default:        // never held, or gone since: no finding and no error
            if (open && !direct) { verdict = unknown(QStringLiteral("a folder on the way to %1 is a link now, so nothing there was looked at").arg(shown(intent.target))); judged = true; }
            else if (open || displaced) {
                decide();
                // It was put back, or was never away. Its name has to be saved in the first case, and nothing tells the two apart.
                if (verdict.resolved && verdict.outcome == Outcome::Pending && !intent.backupPath.isEmpty() && syncName(original.path) == Synced::No) verdict = tryLater();
            }
            break;
        }
        // The replace is known not to have landed, so other content at the name is someone else's and not a result to undo.
        if (inPlace && judged && (displaced || held.notLanded) && verdict.outcome == Outcome::Done)
            verdict = unknown(QStringLiteral("the file is not the original") + earlierContent(item));
        if (held.what == Held::Restored) ++counts_.backupsRestored;
        if (held.what == Held::Restored || held.what == Held::Kept) add(finding(intent, original, held));
        const std::optional<BackupState> after = held.what == Held::Kept ? std::optional(held.state) : std::nullopt;
        if (!verdict.resolved) {
            later(item);
            ++counts_.stillUnknown;
            // Nothing was learned about the result, so the record keeps what it knows. Only new knowledge is added to an open item.
            if (item.outcome != Outcome::Unknown || item.final || before || (!after && !held.notLanded)) return true;
            if (held.notLanded) verdict.outcome = Outcome::OriginalDisplaced;
        }
        else if (judged) ++(verdict.outcome == Outcome::Done ? counts_.resolvedDone : verdict.outcome == Outcome::Pending ? counts_.notStarted : counts_.stillUnknown);
        const bool final = verdict.outcome == Outcome::Unknown && (judged ? verdict.resolved : item.final);
        if (item.outcomeAt >= 0 && after == before && verdict.outcome == item.outcome && final == item.final) return true;     // nothing new to record
        outcome.outcome = verdict.outcome; outcome.undo = verdict.undo; outcome.resultIdentity = verdict.result; outcome.message = verdict.message;
        gaveUp_ |= final;
        lines_ += outcomeLine(outcome, after, QDateTime::currentMSecsSinceEpoch(), final);
        if (verdict.dropPreimage) preimages_.append(core_.preimagePath(id_, item.index));
        return ++pending_ < int(kMaxIntentBatch) || flush();
    }
    bool flush() {
        if (lines_.isEmpty()) return true;
        if (claim_.log.append(lines_).code != Code::Ok) return complete_ = false;
        lines_.clear(); pending_ = 0;
        hook(Point::OutcomeDurable, file_.fileName());
        // Only after the result is on the disk: without it, a missing preimage would make the item unknown.
        for (const QString& path : std::as_const(preimages_)) removeName(path);
        preimages_.clear();
        return true;
    }
    // Something about the item can't be read now.
    void later(const ItemState& item) {
        complete_ = false;
        ++counts_.unreachable;
        waiting_.addData(QByteArray::number(item.index) + ' ');
    }
    BackupFinding finding(const ItemIntent& intent, const TargetSnapshot& original, const Held& held) const {
        return {{id_}, intent.index, held.path, original.path, held.state, held.message};
    }
    void add(BackupFinding finding) { addFinding(report_, std::move(finding)); }

    // After the drive reported an error for a folder, nothing more in it or below is settled until the program is started again.
    static bool waits(const QString& path) { return copy_safety::isInUnsavedFolder(folderOf(path)); }
    // One look for each folder is enough; items of one folder come together.
    bool reached(const QString& folder) {
        if (folder != lastFolder_) { lastFolder_ = folder; lastDirect_ = withoutLinks(claim_.scan.header.destination, folder + QStringLiteral("/x")); }
        return lastDirect_;
    }
    // The backup table. `before` is what an earlier pass reported: the move back is tried once, ever (decision line 7).
    Held lookForHeld(const ItemIntent& intent, const TargetSnapshot& original, std::optional<BackupState> before) {
        for (const QString& path : {intent.backupPath, intent.replacedPath}) {
            if (path.isEmpty()) continue;
            const Look held = look(path, original.identity.volume);
            if (held.seen == Seen::Unreachable) return {Held::Unreachable, {}, path, {}};
            if (held.seen == Seen::Absent) continue;
            const Look name = look(original.path, original.identity.volume);
            if (name.seen == Seen::Unreachable) return {Held::Unreachable, {}, path, {}};
            const QString file = shownName(original.path);
            const Held occupied{Held::Kept, BackupState::TargetOccupied, path, stillThere(intent, original, path)};
            const Held alsoHas{Held::Kept, BackupState::TargetOccupied, path, QStringLiteral("%1 also has the name %2, which couldn't be removed. Glancelot tries again when it next starts.").arg(file, shown(path))};
            if (name.seen == Seen::Present) {
                if (!extraName(path, held, original.path, name)) return occupied;
                if (syncName(original.path) == Synced::No) return {Held::Unreachable, {}, path, {}};      // the next start looks again
                // The drive may have taken long, so both names are compared once more right before one goes.
                const Look still = look(path, original.identity.volume), own = look(original.path, original.identity.volume);
                if (!extraName(path, still, original.path, own))
                    return still.seen == Seen::Present && own.seen == Seen::Present ? occupied : Held{Held::Unreachable, {}, path, {}};
                if (removeName(path)) return {Held::ExtraRemoved, {}, path, {}, true};
                return alsoHas;
            }
            if (!isOriginal(original, held))
                return {Held::Kept, BackupState::IdentityMismatch, path, notTheOriginal(path)};
            if (before && *before != BackupState::RestoreFailed)
                return {Held::Kept, BackupState::RestoreFailed, path, nameIsFree(original, path)};
            // Nothing is moved there until the next start. A file gets its own name beside this one, if it can have two and the next
            // start can tell that both are one file.
            if (!before && waits(original.path)) {
                if (held.now.kind == TargetKind::File && !held.now.link && held.now.identity.file != 0 && !name_guard::ambiguous({path, original.path})) addName(path, original.path);
                return {Held::Unreachable, {}, path, {}};
            }
            QString error = QStringLiteral("it was tried before");
            const Moved moved = before ? Moved::Failed : moveBack(path, original.path, original.kind == TargetKind::Folder && !original.link, &error);
            if (moved == Moved::Yes) return {Held::Restored, BackupState::Restored, path, QStringLiteral("%1 was put back after an interrupted replace.").arg(file), true};
            if (moved == Moved::Unconfirmed) return {Held::Unreachable, {}, path, {}};     // the next start looks again
            if (moved == Moved::Occupied) return {occupied.what, occupied.state, path, occupied.message, true};
            // It has its own name again, and only the other one couldn't go.
            if (!before && extraName(path, look(path, original.identity.volume), original.path, look(original.path, original.identity.volume)))
                return {alsoHas.what, alsoHas.state, path, alsoHas.message, true};
            return {Held::Kept, BackupState::RestoreFailed, path, QStringLiteral("%1 could not be put back (%2). It is kept as %3.").arg(file, error, shown(path))};
        }
        return {};
    }

    Verdict byKind(const ItemState& item, const ItemIntent& intent, bool inPlace) {
        Verdict verdict = judge(item, intent, inPlace);
        // The same rule as for the item that ran: it is done once its name is on the drive. After an error the next start looks again.
        const QString name = intent.target.isEmpty() ? intent.source.path : intent.target;
        if (verdict.resolved && (waits(name) || (verdict.outcome == Outcome::Done && intent.kind != Kind::Trash && syncName(name) == Synced::No))) return tryLater();
        // For example after its folder was renamed: nothing looks for the hidden name again, so the report has to say it.
        if (verdict.resolved && verdict.outcome == Outcome::Unknown && !intent.backupPath.isEmpty() && look(intent.source.path, intent.source.identity.volume).seen == Seen::Absent)
            verdict.message += QStringLiteral("; if its folder was moved or renamed, look there for %1").arg(shownName(intent.backupPath));
        return verdict;
    }
    Verdict judge(const ItemState& item, const ItemIntent& intent, bool inPlace) {
        if (inPlace) return byContent(item, intent);
        if (intent.kind == Kind::CreateFolder) {
            const Look folder = lookIn(intent.target.isEmpty() ? intent.source.path : intent.target, folder_);
            if (folder.seen == Seen::Unreachable) return tryLater();
            if (folder.seen == Seen::Absent) return notStarted();
            return folder.now.kind == TargetKind::Folder ? done(UndoCapability::None, folder) : unknown(QStringLiteral("a file has the folder's name"));
        }
        // `own`: on the recorded volume. Only there it can be the recorded file, whatever its size and time say.
        const Look own = lookIn(intent.source.path, intent.source.identity.volume);
        const Look source = own.seen == Seen::Unreachable ? look(intent.source.path, intent.source.identity.volume) : own;
        if (intent.kind == Kind::Trash) {
            if (source.seen == Seen::Unreachable) return tryLater();
            if (source.seen == Seen::Absent) return done(UndoCapability::None, {});
            return own.seen == Seen::Present && matches(intent.source, own.now, true) ? notStarted() : unknown(QStringLiteral("another item now has the name %1").arg(shown(intent.source.path)));
        }
        return byPlace(intent, source, own);
    }

    // Copy, Move, Rename.
    Verdict byPlace(const ItemIntent& intent, Look source, Look own) {
        if (intent.overwritten || intent.kind == Kind::BatchRename) return unknown(QStringLiteral("this version doesn't judge an interrupted replace or batch rename"));
        Look target = lookIn(intent.target, folder_);
        if (target.seen == Seen::Unreachable) {     // nothing is decided, but the partial has a name of its own and may be readable
            const Look partial = lookIn(intent.partialPath, folder_);
            if (partial.seen == Seen::Present && !untouched(intent.source, own)) keepPartial(intent.partialPath, partial.now);
            return tryLater();
        }
        if (intent.source.path != intent.target && intent.source.path.compare(intent.target, Qt::CaseInsensitive) == 0) {
            if (source.seen == Seen::Present && !storedAs(intent.source.path)) source.seen = own.seen = Seen::Absent;
            if (target.seen == Seen::Present && !storedAs(intent.target)) target.seen = Seen::Absent;
        }
        const bool intact = own.seen == Seen::Present && matches(intent.source, own.now, true);
        if (!intent.partialPath.isEmpty()) {
            const Look partial = lookIn(intent.partialPath, folder_);
            if (partial.seen == Seen::Unreachable) return tryLater();
            if (partial.seen == Seen::Present) {
                const bool placed = target.seen == Seen::Present && extraName(intent.partialPath, partial, intent.target, target);
                // Without its source a partial copy may be all that is left of the file, so it stays.
                if (!placed && !untouched(intent.source, own)) {
                    keepPartial(intent.partialPath, partial.now);
                    if (source.seen == Seen::Unreachable) return tryLater();
                    return unknown(QStringLiteral("the original is gone, replaced or changed; an unfinished copy is still at %1").arg(shown(intent.partialPath)));
                }
                if (placed && !(syncName(intent.target) != Synced::No && stillPlaced(intent))) return tryLater();
                if (!removePartial(intent, partial)) return tryLater();
                if (!placed) return notStarted();
            }
        }
        const bool leaves = intent.kind != Kind::Copy;      // the source goes away when the item is done
        if (leaves && source.seen == Seen::Unreachable) return tryLater();
        if (target.seen == Seen::Present && target.now.kind == intent.source.kind && target.now.link == intent.source.link && (!leaves || source.seen == Seen::Absent)) {
            const auto undo = intent.kind == Kind::Copy ? UndoCapability::TrashCopy : intent.kind == Kind::Move ? UndoCapability::ReverseMove : UndoCapability::ReverseRename;
            // A folder has no size to compare, so a folder that is there doesn't prove that its copy finished.
            if (intent.source.kind == TargetKind::File ? qint64(target.now.bytes) == intent.source.bytes : leaves) return done(undo, target);
        }
        if (source.seen == Seen::Unreachable) return tryLater();
        if (intact && target.seen == Seen::Absent) return notStarted();
        if (leaves && intact && target.seen == Seen::Present && intent.source.kind == TargetKind::File && qint64(target.now.bytes) == intent.source.bytes)
            return unknown(QStringLiteral("%1 is still there, and a file of the same size is at %2").arg(shown(intent.source.path), shown(intent.target)));
        return unknown(QStringLiteral("%1 is %2 and %3 is %4").arg(shown(intent.source.path),
            source.seen == Seen::Absent ? QStringLiteral("gone") : intact ? QStringLiteral("still there") : QStringLiteral("a different item"),
            shown(intent.target), target.seen == Seen::Absent ? QStringLiteral("not there") : QStringLiteral("there, but not proven complete")));
    }
    // Whether the partial is still a second name of the file at the target, right before it goes: the drive may have taken long.
    bool stillPlaced(const ItemIntent& intent) const {
        return extraName(intent.partialPath, lookIn(intent.partialPath, folder_), intent.target, lookIn(intent.target, folder_));
    }
    // Only a regular file with a temporary name beside the target, and never the original itself.
    bool removePartial(const ItemIntent& intent, const Look& partial) {
        if (!copy_safety::isTemporaryName(QFileInfo(intent.partialPath).fileName()) || folderOf(intent.partialPath) != folderOf(intent.target)
            || partial.now.kind != TargetKind::File || partial.now.link
            || (partial.now.identity.file != 0 && partial.now.identity == intent.source.identity) || !removeName(intent.partialPath)) return false;
        ++counts_.partialsRemoved;
        return true;
    }

    QString earlierContent(const ItemState& item) const {
        const bool kept = QFileInfo::exists(core_.preimagePath(id_, item.index));       // also when its seal is missing from the record
        return kept ? QStringLiteral("; its earlier content is kept in the journal") : QStringLiteral("; there is no copy of its earlier content");
    }
    // SidecarWrite and LosslessTransform: decided by content, because a write often keeps the size.
    Verdict byContent(const ItemState& item, const ItemIntent& intent) {
        const Look target = lookIn(intent.target, folder_), partial = intent.partialPath.isEmpty() ? Look{Seen::Absent, {}} : lookIn(intent.partialPath, folder_);
        if (target.seen == Seen::Unreachable || partial.seen == Seen::Unreachable) return tryLater();
        if (target.seen == Seen::Present && (target.now.kind != TargetKind::File || target.now.link)) return unknown(QStringLiteral("another item now has the file's name"));
        Verdict verdict;
        const QString preimage = core_.preimagePath(id_, item.index);
        QJsonObject seal;
        if (item.preimageAt >= 0 && !readRecordAt(file_, item.preimageAt, &seal)) return tryLater();
        const QByteArray result = seal.value("result").toString().toLatin1();
        // Content at the name is ours only if it is the content that was sealed. Anything else is another program's work, whatever the
        // disk looks like, and then the kept copy may be the last one.
        if (intent.preimagePath.isEmpty()) {
            if (target.seen == Seen::Absent) {
                verdict = notStarted();
            } else {
                const auto current = result.isEmpty() ? QByteArray() : hashFile(intent.target, cancel_);
                if (!current) return tryLater();
                verdict = !result.isEmpty() && *current == result ? done(UndoCapability::TrashCopy, target) : unknown(QStringLiteral("something else wrote the file"));
            }
        } else if (intent.preimagePath != preimage) {
            return unknown(QStringLiteral("the recorded preimage is not in the journal"));
        } else if (target.seen == Seen::Absent) {
            return unknown(QStringLiteral("the file is gone") + earlierContent(item));
        } else if (item.preimageAt >= 0) {
            const QByteArray sealed = seal.value("sha256").toString().toLatin1();
            const auto kept = hashFile(preimage, cancel_);
            if (cancel_.stop_requested() || (!kept && QFileInfo::exists(preimage))) return tryLater();      // it may be open elsewhere
            if (!kept || *kept != sealed) return unknown(QStringLiteral("the kept copy of the earlier content is missing or damaged"));
            const auto current = hashFile(intent.target, cancel_);
            if (!current) return tryLater();
            verdict = *current == sealed ? notStarted() : !result.isEmpty() && *current == result ? done(UndoCapability::RestorePreimage, target)
                    : unknown(QStringLiteral("something else changed the file") + earlierContent(item));
            verdict.dropPreimage = verdict.outcome == Outcome::Pending;
        } else {
            // Never sealed, and nothing touches the file before the seal.
            if (!untouched(intent.source, target))
                return unknown(QStringLiteral("the file changed, and there is no copy of its earlier content"));
            verdict = notStarted();
            verdict.dropPreimage = true;
        }
        if (partial.seen == Seen::Present) {
            // The replace uses the partial up. While it is there, the content at the name came from somewhere else.
            const bool placed = extraName(intent.partialPath, partial, intent.target, target);
            if (verdict.outcome != Outcome::Pending && !placed)
                return unknown(QStringLiteral("something else changed the file before the new content was in place, which is still at %1").arg(shown(intent.partialPath)));
            if (placed && !(syncName(intent.target) != Synced::No && stillPlaced(intent))) return tryLater();
            if (!removePartial(intent, partial)) return tryLater();
        }
        return verdict;
    }

    const Core& core_;
    quint64 id_;
    Claim& claim_;
    std::stop_token cancel_;
    OperationJournal::ReconcileReport& report_;
    OperationJournal::Reconciled counts_;
    bool interrupted_, complete_{true}, gaveUp_{};
    QCryptographicHash waiting_{QCryptographicHash::Sha256};        // which items can't be read now
    std::vector<BackupFinding> away_;                               // their held files
    QString lastFolder_;
    bool lastDirect_{true};
    quint64 folder_{};          // of the item being resolved: the volume of the folder it changes
    QFile file_;
    QByteArray lines_;
    int pending_{};
    QStringList preimages_;
};

// A held file the user acts on. The outcome is recorded after the action; if that fails the next start sees that nothing is held.
struct HeldItem {
    std::unique_ptr<Claim> claim;
    Status status;
    ItemIntent intent;
    ItemOutcome outcome;
    QString path;           // where the original sits now
    Look held;
    bool proven{};          // the held file still has the content the preimage was made from, or there is no preimage
    QByteArray entry;       // what record() has added to the record
    const TargetSnapshot& original() const { return intent.overwritten ? *intent.overwritten : intent.source; }
    Status record(std::optional<Outcome> result, const QString& message) {
        if (result) { outcome.outcome = *result; outcome.undo = 0; }
        outcome.message = message;
        const QByteArray line = outcomeLine(outcome, std::nullopt, QDateTime::currentMSecsSinceEpoch(), outcome.outcome == Outcome::Unknown);
        const Status written = claim->log.append(line);
        if (written.code == Code::Ok) entry = line;
        return {Code::Ok, written.code == Code::Ok ? QString() : QStringLiteral("done, but not recorded: ") + written.detail};
    }
};
// `known`: whether this thread's KnownRecord may be used. The item's own lines are read from the record in any case.
HeldItem openHeld(const Core& core, quint64 id, quint32 index, bool known = false) {
    HeldItem h;
    h.claim = claim(core, id, nullptr, nullptr, known ? std::optional(index) : std::nullopt);
    h.status = h.claim->status;
    if (!*h.claim) return h;
    const auto item = std::find_if(h.claim->scan.items.begin(), h.claim->scan.items.end(), [index](const ItemState& i) { return i.index == index; });
    if (item == h.claim->scan.items.end() || !item->holdsOriginal()) { h.status = {Code::Conflict, QStringLiteral("this item holds no file")}; return h; }
    hook(Point::ReadPart, core.operationPath(id));
    QFile file(core.operationPath(id));
    QJsonObject o;
    std::optional<BackupState> state;
    if (!file.open(QIODevice::ReadOnly) || !readRecordAt(file, item->intentAt, &o) || !readIntent(o, &h.intent)
        || !readRecordAt(file, item->outcomeAt, &o) || !readOutcome(o, &h.outcome, &state)) { h.status = {Code::Corrupt, QStringLiteral("the record can't be read")}; return h; }
    for (const QString& path : {h.intent.backupPath, h.intent.replacedPath}) {
        if (path.isEmpty()) continue;
        if (!withoutLinks(h.claim->scan.header.destination, path)) { h.status = {Code::Unwritable, QStringLiteral("a folder on the way is a link now")}; return h; }
        h.held = lookIn(path, h.original().identity.volume);
        h.path = path;
        if (h.held.seen != Seen::Absent) break;
    }
    if (h.path.isEmpty() || h.held.seen == Seen::Absent) h.status = {Code::Conflict, QStringLiteral("the held file is gone")};
    else if (h.held.seen == Seen::Unreachable) h.status = {Code::Unwritable, QStringLiteral("the folder can't be read right now")};
    else h.proven = h.intent.preimagePath.isEmpty() || untouched(h.original(), h.held)
        || (item->preimageAt >= 0 && readRecordAt(file, item->preimageAt, &o) && hashFile(h.path, {}) == o.value("sha256").toString().toLatin1());
    return h;
}
}

namespace detail {
namespace {
// The strings under `key` in a line whose checksum is wrong. Its JSON may not parse, and a lost line end joins two lines.
QStringList salvage(const QString& line, const char* key) {
    const QRegularExpression pattern(QStringLiteral("\"%1\":\"((?:[^\"\\\\]++|\\\\.)*+)\"").arg(QLatin1String(key)));
    QStringList values;
    for (auto it = pattern.globalMatch(line); it.hasNext();) {
        const QString value = QJsonDocument::fromJson("[\"" + it.next().captured(1).toUtf8() + "\"]").array().at(0).toString();
        if (QDir::isAbsolutePath(value)) values.append(value);
    }
    return values;
}
// Every line has its own checksum, so an intent after the damage is as good as one before it. Of a line that is damaged itself, the
// paths that can still be made out are passed on one by one, with `sure` false: enough to look for a file, not to judge one.
// Foreign: a line breaks the path rules. It is read like a damaged one.
enum class Rest { Whole, Lost, Foreign, Unreadable };
Rest readPastDamage(const QString& path, qint64 from, const std::function<void(const ItemIntent&, const Where& where, bool sure)>& each) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return Rest::Unreadable;
    if (file.size() > 2 * limits().operationBytes) return Rest::Lost;
    OperationHeader header;         // stays empty when it is what is damaged; then only the rules without it hold
    if (QJsonObject first; readRecordAt(file, 0, &first) && !readHeader(first, &header)) header = {};
    if (!file.seek(from)) return Rest::Unreadable;
    Rest rest = Rest::Whole;
    while (!file.atEnd()) {
        QByteArray line = file.readLine(kMaxLineBytes + 1);
        if (line.isEmpty()) return Rest::Unreadable;
        const bool whole = line.endsWith('\n');
        if (whole) line.chop(1);
        QJsonObject o;
        const bool good = whole && openLine(line, &o);
        if (good && o.value("type").toString() != QLatin1String("intent")) continue;
        ItemIntent intent;
        Where where;
        const bool complete = good && readIntent(o, &intent, &where);
        if (complete && !intentProblem(intent, header, path)) { each(intent, where, true); continue; }
        if (complete) rest = Rest::Foreign;
        else if (rest != Rest::Foreign && (whole || !file.atEnd())) rest = Rest::Lost;      // a torn last line was never confirmed, so nothing was changed under it
        const QString text = QString::fromUtf8(line);
        const QStringList paths = salvage(text, "path");
        const auto pass = [&](const char* key, QString ItemIntent::*field) {
            for (const QString& value : salvage(text, key)) {
                ItemIntent guess;
                guess.source.path = paths.value(0);
                guess.*field = value;
                each(guess, {}, false);
            }
        };
        pass("backup", &ItemIntent::backupPath);
        pass("replaced", &ItemIntent::replacedPath);
        pass("partial", &ItemIntent::partialPath);
        pass("target", &ItemIntent::target);
        for (const QString& value : paths) { ItemIntent guess; guess.source.path = value; each(guess, {}, false); }
    }
    return rest;
}
QString key(const QString& path) {
#ifdef Q_OS_WIN
    return QDir::cleanPath(path).toCaseFolded();
#else
    return QDir::cleanPath(path);
#endif
}
// A name that only Glancelot gives a file it holds or hasn't finished.
bool ownName(const QString& name) {
    static const QRegularExpression& ours = *new QRegularExpression(QStringLiteral("^(\\.~g[lb][0-9a-f]{8}\\.tmp|\\.tmp_rename_[0-9a-f]+)$")); // never destroyed: the check can outlive the window
    return ours.match(name).hasMatch();
}
}

namespace {
// Absent only when the folder is gone and its drive is there. Without the volume's number, any folder above it stands for the drive.
// `otherDrive`: a volume with another number is mounted at the same place. `seen` is about that one then. It can be the same drive, mounted
// again, or another one, and nothing here can tell.
struct FolderNow { Seen seen{Seen::Unreachable}; bool otherDrive{}; };
FolderNow folderNow(const QString& folder, quint64 volume, const QString& mount) {
    if (hook(Point::Look, folder)) return {};
    for (QString at = folder;;) {
        quint64 actual{};
        const Seen seen = folderVolume(at, &actual);
        if (seen == Seen::Present) {
            const bool other = volume && actual != volume;
            if (other && mountPoint(at) != mount) return {};        // the drive isn't there, and this is the folder that it was mounted in
            return {at == folder ? Seen::Present : Seen::Absent, other};
        }
        const QString up = folderOf(at);
        if (seen == Seen::Unreachable || up == at) return {};
        at = up;
    }
}
// `at`, unless that look failed only because the volume has another number. Only for an item's own names, and only for a list and Discard:
// it says whether something is there, and not which file it is. A hidden name isn't asked like this. On another drive it can't be found, and
// that says nothing about the file. On Windows a volume keeps its number, so another number is another drive.
Look lookPast(Look at, const QString& path, quint64 volume, const QString& mount, bool* renumbered) {
    if (at.seen != Seen::Unreachable || !volume || mount.isEmpty()) return at;
    const FolderNow folder = folderNow(folderOf(path), volume, mount);
    if (!folder.otherDrive) return at;
    *renumbered = true;
    if (folder.seen == Seen::Present) return look(path);
    at.seen = folder.seen;
    return at;
}
// `own`: the first item whose own name can't be looked at now.
HeldNames search(const Core& core, quint64 id, const Scan& scan, const std::stop_token& cancel, const Core::Preimages* listed, std::optional<HeldName>& own) {
    QSet<std::pair<QString, quint64>> reached;      // folders that can be read, on which volume: one look for each is enough
    HeldNames names;
    const QString record = core.operationPath(id);
    if (scan.health == Health::Unreadable) { names.unreadable = true; return names; }
    const auto consider = [&](const ItemIntent& intent, const Where& where, bool sure) {
        const quint64 folder = where.volume;
        if (cancel.stop_requested()) return;
        // Without the volume's number a folder that is gone looks the same as a drive that is.
        if (sure && !own && !names.away) {
            const auto away = [&](const QString& path, quint64 volume, const QString& mount, const auto& ask) {
                const std::pair in{folderOf(path), volume};
                if (path.isEmpty() || reached.contains(in)) return false;
                if (ask() != Seen::Unreachable) { reached.insert(in); return false; }
                own = HeldName{intent.index, intent.source.path, path, false, true, folderNow(folderOf(path), volume, mount).otherDrive};
                return true;
            };
            const quint64 from = intent.source.identity.volume;
            const bool gone = from && away(intent.source.path, from, where.sourceMount, [&] { return lookPast(look(intent.source.path, from), intent.source.path, from, where.sourceMount, &names.renumbered).seen; });
            if (!gone && folder) away(intent.target, folder, where.mount, [&] { return lookPast(lookIn(intent.target, folder), intent.target, folder, where.mount, &names.renumbered).seen; });
        }
        const TargetSnapshot& original = intent.overwritten ? *intent.overwritten : intent.source;
        const QString& heldMount = intent.overwritten ? where.mount : where.sourceMount;
        for (const QString& path : {intent.backupPath, intent.replacedPath}) {
            if (path.isEmpty()) continue;
            // A damaged line can name anything, such as the folder that a cut path ends at. Only a file under a name of ours counts;
            // the rest is part of what can't be read, and the second look finds a file whose name was damaged.
            if (!sure && !ownName(QFileInfo(path).fileName()) && !(path == intent.replacedPath && path.contains(QLatin1String("(replaced")))) continue;
            const quint64 volume = original.identity.volume;
            const Look at = lookIn(path, volume);           // a file on another drive isn't the one that was recorded, whatever its name
            const Seen seen = at.seen;
            if (!sure && seen == Seen::Present && at.now.kind != TargetKind::File && !at.now.link) continue;
            if (seen == Seen::Present) names.found.push_back({intent.index, original.path, path, false});
            else if (seen == Seen::Unreachable && !names.away) names.away = HeldName{intent.index, original.path, path, false, false, folderNow(folderOf(path), volume, heldMount).otherDrive};
        }
        if (intent.partialPath.isEmpty() || (!sure && !copy_safety::isTemporaryName(QFileInfo(intent.partialPath).fileName()))) return;
        const Look partial = lookIn(intent.partialPath, folder);
        if (partial.seen == Seen::Absent || (partial.seen == Seen::Unreachable && names.away)) return;
        // An unfinished copy of a file that is still as it was can go, whether it can be looked at or not.
        const bool harmless = sure && untouched(intent.source, lookIn(intent.source.path, intent.source.identity.volume));
        const HeldName name{intent.index, intent.source.path, intent.partialPath, true};
        if (partial.seen == Seen::Unreachable) {
            if (harmless) return;
            names.away = name;
            names.away->otherDrive = folderNow(folderOf(intent.partialPath), folder, where.mount).otherDrive;
            return;
        }
        if (partial.now.kind != TargetKind::File || partial.now.link) return;
        if (harmless) names.harmless.append(intent.partialPath);
        else names.found.push_back(name);
    };
    bool whole = true;
    const auto kept = listed ? listed->value(id) : core.preimages(id, &whole).value(id);
    if (!whole) { names.unreadable = true; return names; }
    const bool cut = Core::cutShort(scan, kept);
    Rest rest = Rest::Lost;
    if (scan.health == Health::Good && !cut && (rest = readPastDamage(record, scan.goodBytes, consider)) == Rest::Whole) {
        QFile file(record);
        if (!file.open(QIODevice::ReadOnly)) { names.unreadable = true; return names; }
        for (const ItemState& item : scan.items) {
            if (cancel.stop_requested()) return names;
            if (item.outcome != Outcome::Unknown && !item.holdsOriginal()) continue;
            QJsonObject o;
            ItemIntent intent;
            Where where;
            if (readRecordAt(file, item.intentAt, &o) && readIntent(o, &intent, &where)) consider(intent, where, true);
            else names.unreadable = true;       // it was read a moment ago
        }
    } else if (rest != Rest::Unreadable) {      // later results may be missing, so every item counts
        names = {};
        rest = readPastDamage(record, 0, consider);
    }
    names.foreign = rest == Rest::Foreign;
    names.lost = cut || rest == Rest::Lost || names.foreign || scan.health == Health::Corrupt;     // a whole line can be missing too
    names.unreadable |= rest == Rest::Unreadable;
    names.copies = quint32(kept.size());
    names.openCopies = names.lost ? names.copies : quint32(std::count_if(kept.begin(), kept.end(), [&scan](const Core::Preimage& p) { return Core::openItem(scan, p.index); }));
    return names;
}
}
HeldNames heldNames(const Core& core, quint64 id, const Scan& scan, std::stop_token cancel, const Core::Preimages* listed) {
    std::optional<HeldName> own;
    HeldNames names = search(core, id, scan, cancel, listed, own);
    if (!names.away) names.away = std::move(own);       // a hidden name says more
    return names;
}
std::vector<HeldName> unclaimedFiles(const Core& core, quint64 id, const Scan& scan, const QStringList& harmless, std::size_t max, std::optional<HeldName>* away, std::stop_token cancel) {
    QHash<QString, std::pair<quint64, QString>> folders;        // with the volume's number, or 0, and where it was mounted
    QSet<QString> claimed;
    const auto add = [&folders](const QString& path, quint64 volume, const QString& mount) {
        if (!QDir::isAbsolutePath(path)) return;
        auto& known = folders[folderOf(path)];
        if (volume) known = {volume, mount};
    };
    if (QDir::isAbsolutePath(scan.header.destination)) folders.insert(QDir::cleanPath(scan.header.destination), {});
    readPastDamage(core.operationPath(id), 0, [&](const ItemIntent& i, const Where& where, bool) {
        for (const QString& path : {i.target, i.partialPath}) add(path, where.volume, where.mount);
        const TargetSnapshot& original = i.overwritten ? *i.overwritten : i.source;
        for (const QString& path : {original.path, i.backupPath, i.replacedPath}) add(path, original.identity.volume, i.overwritten ? where.mount : where.sourceMount);
        add(i.source.path, i.source.identity.volume, where.sourceMount);
    });
    std::vector<HeldName> found;
    for (auto each = folders.cbegin(); each != folders.cend() && !cancel.stop_requested(); ++each) {
        const QString& folder = each.key();
        const FolderNow now = folderNow(folder, each.value().first, each.value().second);
        const Seen seen = now.otherDrive ? Seen::Unreachable : now.seen;        // what is hidden on the drive that was here can't be looked for on this one
        if (seen == Seen::Unreachable && !*away) *away = HeldName{0, {}, folder, false, false, now.otherDrive};
        if (seen != Seen::Present) continue;
        QDirIterator it(folder, {QStringLiteral(".~g*.tmp"), QStringLiteral(".tmp_rename_*")}, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        while (!cancel.stop_requested() && it.hasNext()) {
            const QString path = it.next(), name = it.fileName();
            if (ownName(name)) found.push_back({0, {}, path, copy_safety::isTemporaryName(name)});
        }
    }
    if (found.empty()) return found;
    // After the listing: other windows record a name before they create the file.
    for (const QString& path : harmless) claimed.insert(key(path));
    for (const quint64 other : core.ids())
        if (other != id && !cancel.stop_requested()) readPastDamage(core.operationPath(other), 0, [&](const ItemIntent& i, const Where&, bool) {
            for (const QString& path : {i.partialPath, i.backupPath, i.replacedPath}) if (!path.isEmpty()) claimed.insert(key(path));
        });
    std::erase_if(found, [&](const HeldName& f) { return claimed.contains(key(f.path)); });
    if (found.size() > max) found.resize(max);
    return found;
}

QStringList unnamedFiles(const QString& journalDirectory, const QStringList& files, const std::stop_token& stop) {
    Core core;
    core.dir = QDir::cleanPath(QDir::fromNativeSeparators(journalDirectory));
    if (!QDir(core.dir).isReadable()) return {};
    // By file name, which is random: the folder may have been renamed since, or be reached through a junction or another drive letter.
    // Two files with one such name are both kept.
    const auto nameOf = [](const QString& path) { return QFileInfo(path).fileName().toCaseFolded(); };
    QSet<QString> named;
    bool whole = false;
    const Core::Preimages kept = core.preimages({}, &whole);
    if (!whole) return {};
    for (const quint64 id : core.ids()) {
        if (stop.stop_requested()) return {};
        const QString record = core.operationPath(id);
        const Scan scan = scanFile(record);
        if (scan.health == Health::Missing) continue;       // pruned since the listing
        if ((scan.health != Health::Good && scan.health != Health::Empty) || Core::cutShort(scan, kept.value(id))) return {};
        const Rest rest = readPastDamage(record, 0, [&named, &nameOf](const ItemIntent& intent, const Where&, bool) {
            for (const QString& path : {intent.partialPath, intent.backupPath, intent.replacedPath}) if (!path.isEmpty()) named.insert(nameOf(path));
        });
        if (rest != Rest::Whole) return {};
    }
    QStringList unnamed = files;
    unnamed.removeIf([&named, &nameOf](const QString& file) { return named.contains(nameOf(file)); });
    return unnamed;
}

#ifdef Q_OS_WIN
Status removeIfContent(const QString& path, const QByteArray& sha256) {
    // Opened without sharing writes: that fails while another program still has the file open for writing, and nobody can start to
    // write between the comparison and the removal, which both go through this handle.
    const HANDLE handle = CreateFileW(nativePath(path).c_str(), GENERIC_READ | DELETE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return {Code::Busy, systemError(GetLastError())};
    const auto close = qScopeGuard([handle] { CloseHandle(handle); });
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || glancelot::detail::leadsElsewhere(handle, info.dwFileAttributes))
        return {Code::Conflict, QStringLiteral("another item has the held name")};
    if (glancelot::detail::contentIsRemote(info.dwFileAttributes)) return {Code::Busy, QStringLiteral("its content is only online")};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray chunk(1 << 20, Qt::Uninitialized);
    for (DWORD read = 0;;) {
        if (!ReadFile(handle, chunk.data(), DWORD(chunk.size()), &read, nullptr)) return {Code::Busy, systemError(GetLastError())};
        if (read == 0) break;
        hash.addData(QByteArrayView(chunk.constData(), qsizetype(read)));
        hook(Point::Compare, path);
    }
    if (hash.result().toHex() != sha256) return {Code::Conflict, QStringLiteral("another program changed the file")};
    FILE_DISPOSITION_INFO gone{TRUE};
    return SetFileInformationByHandle(handle, FileDispositionInfo, &gone, sizeof gone) ? Status{Code::Ok, {}} : Status{Code::Busy, systemError(GetLastError())};
}
Deletable::Deletable(const QString& path) {
    const HANDLE handle = CreateFileW(nativePath(path).c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    ok_ = handle != INVALID_HANDLE_VALUE;
    if (ok_) handle_ = handle;
}
Deletable::~Deletable() { if (handle_) CloseHandle(handle_); }
#else
Status removeIfContent(const QString& path, const QByteArray& sha256) {
    struct stat before {}, after {}, named {};
    const int fd = ::open(nativePath(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return {errno == ELOOP ? Code::Conflict : Code::Busy, systemError(errno)};
    const auto close = qScopeGuard([fd] { ::close(fd); });
    if (::fstat(fd, &before) != 0 || !S_ISREG(before.st_mode)) return {Code::Conflict, QStringLiteral("another item has the held name")};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray chunk(1 << 20, Qt::Uninitialized);
    for (;;) {
        const auto read = ::read(fd, chunk.data(), size_t(chunk.size()));
        if (read < 0 && errno == EINTR) continue;
        if (read < 0) return {Code::Busy, systemError(errno)};
        if (read == 0) break;
        hash.addData(QByteArrayView(chunk.constData(), qsizetype(read)));
        hook(Point::Compare, path);
    }
    if (hash.result().toHex() != sha256) return {Code::Conflict, QStringLiteral("another program changed the file")};
    // An edit of the same size in the same second shows only in the nanoseconds.
    const auto unchanged = [&before](const struct stat& now) {
        const auto same = [](const timespec& a, const timespec& b) { return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec; };
#ifdef Q_OS_DARWIN
        const bool times = same(now.st_mtimespec, before.st_mtimespec) && same(now.st_ctimespec, before.st_ctimespec);
#else
        const bool times = same(now.st_mtim, before.st_mtim) && same(now.st_ctim, before.st_ctim);
#endif
        return times && now.st_size == before.st_size && now.st_dev == before.st_dev && now.st_ino == before.st_ino;
    };
    // Nothing here can keep another program from writing, so what is left is the moment between this look and the unlink.
    if (::fstat(fd, &after) != 0 || !unchanged(after) || ::lstat(nativePath(path).constData(), &named) != 0 || !unchanged(named)) return {Code::Conflict, QStringLiteral("another program changed the file")};
    return ::unlink(nativePath(path).constData()) == 0 ? Status{Code::Ok, {}} : Status{Code::Busy, systemError(errno)};
}
Deletable::Deletable(const QString&) {}
Deletable::~Deletable() = default;
#endif
Seen folderVolume(const QString& path, quint64* volume) {
#ifdef Q_OS_WIN
    const HANDLE handle = CreateFileW(nativePath(path).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? Seen::Absent : Seen::Unreachable;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileInformationByHandle(handle, &info) && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    CloseHandle(handle);
    *volume = info.dwVolumeSerialNumber;
    return ok ? Seen::Present : Seen::Unreachable;
#else
    struct stat info {};
    if (::stat(nativePath(path).constData(), &info) != 0) return errno == ENOENT ? Seen::Absent : Seen::Unreachable;
    *volume = quint64(info.st_dev);
    return S_ISDIR(info.st_mode) ? Seen::Present : Seen::Unreachable;
#endif
}
QString mountPoint(const QString& folder) {
#ifdef Q_OS_WIN
    (void)folder;       // a volume keeps its number there
    return {};
#else
    quint64 here{}, above{};
    if (folderVolume(folder, &here) != Seen::Present) return {};
    for (QString at = folder;;) {
        const QString up = folderOf(at);
        if (up == at || folderVolume(up, &above) != Seen::Present || above != here) return at;
        at = up;
    }
#endif
}
Look look(const QString& path, quint64 volume) {
    Look at;
    if (path.isEmpty() || hook(Point::Look, path)) return at;
    std::error_code error;
#ifdef Q_OS_WIN
    const auto now = snapshotTarget(std::filesystem::path(nativePath(path)), error);
#else
    const auto now = snapshotTarget(std::filesystem::path(nativePath(path).toStdString()), error);
#endif
    if (now) {
        at.seen = Seen::Present;
        at.now = *now;
        if (copy_safety::reportsNoFileIndex(path)) at.now.identity.file = 0;
        return at;
    }
    if (error) return at;
    QString folder = folderOf(path);
    for (bool parent = true;; parent = false) {
        quint64 actual{};
        const Seen seen = folderVolume(folder, &actual);
        if (seen == Seen::Present) { if (volume ? actual == volume : parent) at.seen = Seen::Absent; return at; }
        const QString up = folderOf(folder);
        if (seen == Seen::Unreachable || up == folder) return at;
        folder = up;
    }
}
bool matches(const TargetSnapshot& recorded, const MutationTarget& now, bool folderByKind) {
    if (recorded.link != now.link || (!now.link && recorded.kind != now.kind)) return false;
    if (recorded.identity.file != 0 && now.identity.file != 0) return recorded.identity == now.identity;
    if (recorded.kind == TargetKind::Folder) return folderByKind;
    return recorded.bytes == qint64(now.bytes) && recorded.modified == now.modified;
}
}

namespace detail {
BackupFinding damagedFinding(quint64 id, const HeldName& name, bool away) {
    const QString file = name.original.isEmpty() ? QStringLiteral("A file") : shownName(name.original);
    if (away && name.otherDrive)
        return {{id}, name.index, name.path, name.original, BackupState::RecordDamaged,
                QStringLiteral("%1 can't be checked, because another drive is in its place now, or the drive has another number since it was connected again. The drive has to be back as it was.").arg(shown(name.path)), true};
    if (name.own) return {{id}, name.index, name.path, name.original, BackupState::RecordDamaged, QStringLiteral("%1 can't be read right now.").arg(shown(name.path))};
    const QString text = away ? QStringLiteral("%1 may be kept as %2, which can't be read right now.")
        : name.partial ? QStringLiteral("An unfinished copy of %1 is still at %2. It may be all that is left of the file.")
                       : QStringLiteral("%1 may be kept as %2. Nothing was moved, because its record is damaged.");
    return {{id}, name.index, name.path, name.original, BackupState::RecordDamaged,
            text.arg(name.partial && !away && name.original.isEmpty() ? QStringLiteral("a file") : file, shown(name.path))};
}
}

OperationJournal::ReconcileReport OperationJournal::reconcile(std::stop_token cancel) {
    ReconcileReport report;
    Core& core = *d->core;
    // One listing for all: one for each record takes longer with the square of their number.
    Core::Folder folder = core.folder();
    if (!folder.whole) { folder.records.clear(); for (const quint64 id : core.ids()) folder.records.push_back({id}); }
    for (const Core::Folder::Record& listed : folder.records) {
        if (cancel.stop_requested()) break;
        const quint64 id = listed.id;
        const Core::Entry e = core.entry(id);
        const bool pending = !e.summary.reconciled && (!terminal(e.summary.state) || e.unresolved > 0);
        if (e.health == Health::Empty || (e.health != Health::Corrupt && !pending && e.summary.heldBackups == 0 && e.summary.displaced == 0)) continue;
        const auto owned = claim(core, id, &listed, &folder);
        if (!*owned) {                  // still running, another process is at it, or it can't be trusted
            // Nothing can be recorded now, and nobody runs it. A later start decides; until then its partials are kept like any other.
            if (owned->status.code == Code::Unwritable && owned->scan.health == Health::Good)
                for (const HeldName& name : heldNames(core, id, owned->scan, cancel).found) if (name.partial && withoutLinks(owned->scan.header.destination, name.path)) keepPartial(name.path, look(name.path).now);
            if (owned->status.code != Code::Corrupt && !(e.health == Health::Corrupt && owned->scan.health == Health::Empty)) continue;
            report.damaged.push_back({id});
            const HeldNames held = heldNames(core, id, owned->scan, cancel);
            if (cancel.stop_requested()) break;
            for (const HeldName& name : held.found) {
                if (name.partial && !held.foreign && withoutLinks(owned->scan.header.destination, name.path)) keepPartial(name.path, look(name.path).now);
                addFinding(report, damagedFinding(id, name, false));
            }
            if (held.away) addFinding(report, damagedFinding(id, *held.away, true));
            if (held.lost) addFinding(report, {{id}, 0, {}, {}, BackupState::RecordDamaged,
                                               QStringLiteral("Part of the record can't be read. It may have named a file that is kept under another name.")});
            continue;
        }
        const Scan& scan = owned->scan;
        const bool interrupted = !scan.reconciled && (!terminal(scan.state) || scan.unresolved() > 0);
        const bool holds = std::any_of(scan.items.begin(), scan.items.end(), [](const ItemState& item) { return item.holdsOriginal(); });
        if (interrupted || holds) Pass(core, id, *owned, cancel, report).run();
    }
    return report;
}

OperationJournal::StillHeld OperationJournal::stillHeld(OperationId operation, Status* status, std::stop_token cancel, std::size_t max, const Listing* listing) const {
    Core& core = *d->core;
    const quint64 id = operation.value;
    const auto end = [status](Code code, const QString& why, StillHeld held = {}) { if (status) *status = {code, why}; return held; };
    if (!QFileInfo::exists(core.operationPath(id))) return end(Code::Conflict, QStringLiteral("no such operation"));
    Status locked;
    const auto owner = core.own(id, &locked);           // nobody changes the record meanwhile
    if (!owner) return end(locked.code, locked.detail);
    const auto known = core.scanned(id);
    const Scan& scan = *known;
    const QString notNow = QStringLiteral("the operation's record can't be read right now");
    if (scan.health == Health::Unreadable) return end(Code::Busy, notNow);
    if (!core.mayRemove(id, scan, Core::Why::Discard)) return end(Code::Conflict, QStringLiteral("a newer version wrote this record"));
    const HeldNames names = heldNames(core, id, scan, cancel, listed(listing));
    if (names.unreadable) return end(Code::Busy, notNow);
    StillHeld held;
    held.partLost = names.lost; held.renumbered = names.renumbered; held.copies = names.copies; held.openCopies = names.openCopies;
    if (names.away) held.away = damagedFinding(id, *names.away, true);
    QFile file(core.operationPath(id));
    const bool healthy = scan.health == Health::Good && !names.lost && file.open(QIODevice::ReadOnly);
    for (const HeldName& name : names.found) {
        if (cancel.stop_requested()) break;
        if (held.files.size() >= max) { held.notListed = quint32(names.found.size() - held.files.size()); break; }
        BackupFinding finding = damagedFinding(id, name, false);
        const auto item = std::lower_bound(scan.items.begin(), scan.items.end(), name.index, [](const ItemState& i, quint32 wanted) { return i.index < wanted; });
        QJsonObject o;
        ItemIntent intent;
        if (healthy && !name.partial && item != scan.items.end() && item->index == name.index && readRecordAt(file, item->intentAt, &o) && readIntent(o, &intent)) {
            const TargetSnapshot& original = intent.overwritten ? *intent.overwritten : intent.source;
            const Look at = look(name.path, original.identity.volume), own = look(original.path, original.identity.volume);
            const auto say = [&finding](BackupState state, const QString& message) { finding.state = state; finding.message = message; };
            // A file with both names is not two versions: the next start takes the second name away.
            if (!item->holdsOriginal() || (own.seen == Seen::Present && at.seen == Seen::Present && extraName(name.path, at, original.path, own))) finding.message = QStringLiteral("%1 is kept as %2. Glancelot looks at it again when it next starts.").arg(shownName(original.path), shown(name.path));
            else if (own.seen == Seen::Present) say(BackupState::TargetOccupied, stillThere(intent, original, name.path));
            else if (at.seen == Seen::Present && !isOriginal(original, at)) say(BackupState::IdentityMismatch, notTheOriginal(name.path));
            else say(BackupState::RestoreFailed, nameIsFree(original, name.path));
        }
        held.files.push_back(std::move(finding));
    }
    if (cancel.stop_requested()) return end(Code::Cancelled, {});
    return end(Code::Ok, {}, std::move(held));
}

Status OperationJournal::restoreBackup(OperationId operation, quint32 index) {
    HeldItem h = openHeld(*d->core, operation.value, index);
    if (h.status.code != Code::Ok) return h.status;
    const TargetSnapshot& original = h.original();
    if (!isOriginal(original, h.held)) return {Code::Conflict, QStringLiteral("the file there is not the one that was recorded")};
    const Look name = look(original.path, original.identity.volume);
    if (name.seen == Seen::Unreachable) return {Code::Unwritable, QStringLiteral("the folder can't be read right now")};
    QString error = QStringLiteral("the name is taken");
    const bool both = name.seen == Seen::Present && extraName(h.path, h.held, original.path, name);     // it has its own name again already
    const auto keepOne = [&] {
        if (syncName(original.path) == Synced::No) return Moved::Unconfirmed;
        const Look own = look(original.path, original.identity.volume);     // once more, because the drive may have taken long
        if (!extraName(h.path, look(h.path, original.identity.volume), original.path, own)) {
            if (own.seen == Seen::Present) return Moved::Occupied;
            error = QStringLiteral("the file or its name can't be read any more");
            return Moved::Failed;
        }
        if (removeName(h.path)) return Moved::Yes;
        error = QStringLiteral("the file has its name again, but its other name, %1, can't be removed").arg(shown(h.path));
        return Moved::Failed;
    };
    const Moved moved = both ? keepOne() : name.seen == Seen::Present ? Moved::Occupied
        : moveBack(h.path, original.path, h.held.now.kind == TargetKind::Folder && !h.held.now.link, &error);
    if (moved == Moved::Unconfirmed) return {Code::Unconfirmed, QStringLiteral("the file has its name again, but the drive reported an error when that was saved. Glancelot looks at it again when it next starts")};
    if (moved == Moved::Failed && extraName(h.path, look(h.path, original.identity.volume), original.path, look(original.path, original.identity.volume)))
        return {Code::Unconfirmed, both ? error : QStringLiteral("the file has its name again, but its other name, %1, can't be removed").arg(shown(h.path))};
    if (moved != Moved::Yes) return {moved == Moved::Occupied ? Code::Conflict : Code::Unwritable, error};
    return h.proven ? h.record(Outcome::Pending, {})
                    : h.record(Outcome::Unknown, QStringLiteral("the file was put back, but it was changed while it was away")
                                                 + (QFileInfo::exists(d->core->preimagePath(operation.value, index)) ? QStringLiteral("; its earlier content is kept in the journal") : QString()));
}
Status OperationJournal::saveCopy(OperationId operation, quint32 index, const QString& path) const {
    const Core& core = *d->core;
    const auto fail = [](Code code, const QString& why) { return Status{code, why}; };
    if (const QString why = name_guard::refusal({path}); !why.isEmpty()) return fail(Code::Conflict, why);
    if (!QDir::isAbsolutePath(path) || folderOf(path).compare(core.dir, Qt::CaseInsensitive) == 0) return fail(Code::Conflict, QStringLiteral("choose another folder"));
    QFile from(core.preimagePath(operation.value, index)), to(copy_safety::temporaryPathFor(path));
    if (!from.open(QIODevice::ReadOnly)) return fail(from.exists() ? Code::Unwritable : Code::Conflict, QStringLiteral("the kept copy can't be read"));
    if (look(path).seen == Seen::Present) return fail(Code::Conflict, QStringLiteral("the name is taken"));
    if (!to.open(QIODevice::ReadWrite | QIODevice::NewOnly | QIODevice::Unbuffered)) return fail(Code::Unwritable, to.errorString());
    const auto drop = [&](Code code, const QString& why) { to.close(); to.remove(); return fail(code, why); };
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray chunk(1 << 20, Qt::Uninitialized);
    for (qint64 read = 0; (read = from.read(chunk.data(), chunk.size())) != 0;) {
        if (read < 0) return drop(Code::Unwritable, from.errorString());
        if (to.write(chunk.constData(), read) != read) return drop(Code::Unwritable, to.errorString());
        hash.addData(QByteArrayView(chunk.constData(), read));
    }
    if (!syncFile(to)) return drop(Code::Unwritable, QStringLiteral("the copy can't be synced to the disk"));
    to.close();
    const FileIdentity copy = look(to.fileName()).now.identity;
    QString error;
    Synced saved{};
    const Moved moved = moveBack(to.fileName(), path, false, &error, [&saved](const QString& name) { return saved = syncName(name); });
    if (moved == Moved::Unconfirmed) {
        // The drive may have taken long, and another program may have used the name meanwhile.
        const Look own = look(path);
        if (own.seen != Seen::Present || own.now.identity.file == 0 || copy.file == 0) return drop(Code::Unwritable, QStringLiteral("the drive reported an error, and the copy couldn't be checked"));
        if (own.now.identity != copy) return drop(Code::Conflict, QStringLiteral("the name is taken"));
        to.remove();                                    // only the temporary name, where the copy has both
    } else if (moved != Moved::Yes)
        return drop(moved == Moved::Occupied ? Code::Conflict : Code::Unwritable, moved == Moved::Occupied ? QStringLiteral("the name is taken") : error);
    const Scan scan = scanFile(core.operationPath(operation.value));
    const auto item = std::find_if(scan.items.begin(), scan.items.end(), [index](const ItemState& i) { return i.index == index; });
    QFile record(core.operationPath(operation.value));
    QJsonObject seal;
    if (item == scan.items.end() || !record.open(QIODevice::ReadOnly) || !readRecordAt(record, item->preimageAt, &seal))
        return {Code::Ok, QStringLiteral("the copy was saved, but it could not be checked")};
    if (seal.value("sha256").toString().toLatin1() != hash.result().toHex())
        return {Code::Ok, QStringLiteral("the copy was saved, but it is damaged: it is not the content that was recorded")};
    if (saved != Synced::Yes) return {Code::Ok, QStringLiteral("the copy was written, but the drive couldn't confirm that it is saved")};
    return {Code::Ok, {}};
}
Status OperationJournal::trashBackup(OperationId operation, quint32 index) {
    HeldItem h = openHeld(*d->core, operation.value, index, true);
    KnownRecord* const known = KnownRecord::here();
    if (known && (!*h.claim || h.status.code == Code::Corrupt)) known->forget();
    if (h.status.code != Code::Ok) return h.status;
    const TargetSnapshot& original = h.original();
    const Look name = look(original.path, original.identity.volume);
    if (name.seen == Seen::Unreachable) return {Code::Unwritable, QStringLiteral("the folder can't be read right now")};
    if (extraName(h.path, h.held, original.path, name))
        return {Code::Conflict, QStringLiteral("the file has its own name again, and this is only its other name. Glancelot looks at it again when it next starts")};
    // The same path as Delete. It shows the plan first; here the file has only just been looked at.
    DeletionPlan plan;
    plan.targets.push_back(h.held.now);
    MutationTarget& target = plan.targets.back();
#ifdef Q_OS_WIN
    target.path = std::filesystem::path(QDir::toNativeSeparators(h.path).toStdWString());   // the shell takes no \\?\ prefix
#endif
    if (target.identity.file == 0) {                    // a drive without lasting file numbers: the one of this moment, as in Delete's plan
        std::error_code error;
        if (const auto now = snapshotTarget(target.path, error)) target.identity = now->identity;
    }
    const DeleteResult result = executeDeletion(plan, *d->core->trash).at(0);
    if (result.outcome != DeleteOutcome::Trashed || look(h.path, h.original().identity.volume).seen != Seen::Absent)
        return {result.outcome == DeleteOutcome::Changed || result.outcome == DeleteOutcome::Missing ? Code::Conflict : Code::Unwritable, result.message.empty() ? QStringLiteral("the file could not be moved to the trash") : QString::fromStdString(result.message)};
    // Without its original the item is no longer displaced: it failed, and the user removed what was left. If that was another file,
    // the original is still missing and its preimage stays.
    const bool wasOriginal = isOriginal(h.original(), h.held) && h.proven;
    const bool asRead = known && sameFile(look(d->core->operationPath(operation.value)).now, h.claim->at);      // the trash may have taken long
    if (known) known->forget();                         // until the entry is written
    const Status recorded = h.record(h.outcome.outcome == Outcome::OriginalDisplaced ? std::optional(wasOriginal ? Outcome::Failed : Outcome::Unknown) : std::nullopt,
                                     QStringLiteral("the held file was moved to the trash"));
    if (asRead && !h.entry.isEmpty()) {
        h.claim->log.close();                           // Windows can change the file's time then
        known->wasAdded(*d->core, operation.value, *h.claim, h.entry);
    }
    return recorded;
}
Status OperationJournal::releaseBackup(OperationId operation, quint32 index, const QByteArray& sha256) {
    const Core& core = *d->core;
    HeldItem h = openHeld(core, operation.value, index);
    const bool gone = *h.claim && !h.path.isEmpty() && h.held.seen == Seen::Absent;
    if (h.status.code != Code::Ok && !gone) return h.status;
    const ItemIntent& intent = h.intent;
    if (!inPlace(intent.kind) || h.outcome.outcome == Outcome::OriginalDisplaced || h.outcome.outcome == Outcome::Unknown) return {Code::Conflict, QStringLiteral("the held file is not an earlier version of a file that is there")};
    if (!gone) {
        const auto item = std::find_if(h.claim->scan.items.begin(), h.claim->scan.items.end(), [index](const ItemState& i) { return i.index == index; });
        QFile record(core.operationPath(operation.value));
        QJsonObject seal;
        if (item->preimageAt < 0 || !record.open(QIODevice::ReadOnly) || !readRecordAt(record, item->preimageAt, &seal)) return {Code::Corrupt, QStringLiteral("the record can't be read")};
        // The same rule as Operation::removeBackup: only while the new content has the name, and only the content that was copied.
        const Look name = lookIn(intent.target, intent.source.identity.volume);
        if (name.seen == Seen::Unreachable) return {Code::Unwritable, QStringLiteral("the folder can't be read right now")};
        if (name.seen != Seen::Present || name.now.kind != TargetKind::File || name.now.link || extraName(h.path, h.held, intent.target, name))
            return {Code::Conflict, QStringLiteral("the new file is not at its name")};
        const auto content = hashFile(intent.target, {});
        if (!content) return {Code::Busy, QStringLiteral("the file at the name can't be read now")};
        if (*content != sha256) return {Code::Conflict, QStringLiteral("the new file is not at its name")};
        if (const Status removed = removeIfContent(h.path, seal.value("sha256").toString().toLatin1()); removed.code != Code::Ok) return removed;
    }
    const Status recorded = h.record(std::nullopt, QStringLiteral("a later write was saved, so the held file is no longer needed"));
    if (!recorded.detail.isEmpty()) return recorded;
    auto owner = std::move(h.claim->lock);
    h.claim.reset();                                    // it has the record open, and Windows doesn't delete an open file
    const Scan now = scanFile(core.operationPath(operation.value));
    // Otherwise it stays in the history like any other, also for what it says of its other files, until it is pruned. So it does when it
    // can't be removed now.
    bool whole = false;
    const auto copies = core.preimages(operation.value, &whole).value(operation.value);
    const bool alone = whole && std::all_of(copies.begin(), copies.end(), [index](const Core::Preimage& p) { return p.index == qint64(index); });
    if (alone && std::none_of(now.items.begin(), now.items.end(), [](const ItemState& i) { return i.outcome == Outcome::Done; })) d->core->remove(operation.value, std::move(owner), Core::Why::Dismiss);
    return recorded;
}
}
