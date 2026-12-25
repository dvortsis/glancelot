#include "operation_journal_internal.hpp"
#include "copy_safety.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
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
QString shown(const QString& path) { return QDir::toNativeSeparators(path); }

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
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_READONLY) || linkCount(path) != 1) return false;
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

enum class Moved { Yes, Occupied, Failed };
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
// Never replaces what stands at `to`, whenever it appeared, and never copies.
Moved moveBack(const QString& from, const QString& to, bool folder, QString* error) {
    if (hook(Point::MoveBack, from)) { *error = QStringLiteral("access denied"); return Moved::Failed; }
#ifdef Q_OS_WIN
    (void)folder;
    if (MoveFileExW(nativePath(from).c_str(), nativePath(to).c_str(), MOVEFILE_WRITE_THROUGH)) return Moved::Yes;
    const DWORD code = GetLastError();
    *error = systemError(code);
    return code == ERROR_ALREADY_EXISTS || code == ERROR_FILE_EXISTS ? Moved::Occupied : Moved::Failed;
#else
    int code = 0;
    if (!folder && ::linkat(AT_FDCWD, nativePath(from).constData(), AT_FDCWD, nativePath(to).constData(), 0) == 0) {
        syncFolder(folderOf(to));
        hook(Point::MoveBackLinked, from);
        if (::unlink(nativePath(from).constData()) != 0) code = errno;      // both names stay; the next start removes the extra one
    } else {
        // Folders can't be hard-linked, and neither can files on some volumes.
        if (!folder) code = errno;
        if (folder || code == EPERM || code == EOPNOTSUPP || code == ENOSYS) code = renameNoReplace(from, to);
    }
    if (code == 0) { syncFolder(folderOf(to)); return Moved::Yes; }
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
// The recorded file with its recorded content, as far as a stat can tell.
bool untouched(const TargetSnapshot& recorded, const Look& now) {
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
        if (!readRecordAt(file_, item.intentAt, &o) || !readIntent(o, &intent, &folder_)) return false;
        if (!folder_ && folderOf(intent.target) == folderOf(intent.source.path)) folder_ = intent.source.identity.volume;
        if (item.outcomeAt >= 0 && (!readRecordAt(file_, item.outcomeAt, &o) || !readOutcome(o, &outcome, &before))) return false;
        outcome.index = item.index;
        const bool displaced = item.outcome == Outcome::OriginalDisplaced;
        const bool inPlace = intent.kind == Kind::SidecarWrite || intent.kind == Kind::LosslessTransform;
        const TargetSnapshot& original = intent.overwritten ? *intent.overwritten : intent.source;

        Held held = lookForHeld(intent, original, before);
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
            judged = true;
            break;
        default:        // never held, or gone since: no finding and no error
            if (open || displaced) decide();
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

    // The backup table. `before` is what an earlier pass reported: the move back is tried once, ever (decision line 7).
    Held lookForHeld(const ItemIntent& intent, const TargetSnapshot& original, std::optional<BackupState> before) {
        for (const QString& path : {intent.backupPath, intent.replacedPath}) {
            if (path.isEmpty()) continue;
            const Look held = look(path, original.identity.volume);
            if (held.seen == Seen::Unreachable) return {Held::Unreachable, {}, path, {}};
            if (held.seen == Seen::Absent) continue;
            const Look name = look(original.path, original.identity.volume);
            if (name.seen == Seen::Unreachable) return {Held::Unreachable, {}, path, {}};
            const QString file = QFileInfo(original.path).fileName();
            const Held occupied{Held::Kept, BackupState::TargetOccupied, path,
                                QStringLiteral("An older copy of %1 is still in this folder as %2.").arg(file, QFileInfo(path).fileName())};
            if (name.seen == Seen::Present) return extraName(path, held, original.path, name) && removeName(path) ? Held{Held::ExtraRemoved, {}, path, {}, true} : occupied;
            if (!isOriginal(original, held))
                return {Held::Kept, BackupState::IdentityMismatch, path, QStringLiteral("%1 is not the file that was recorded, so it was not moved.").arg(shown(path))};
            if (before && *before != BackupState::RestoreFailed)
                return {Held::Kept, BackupState::RestoreFailed, path, QStringLiteral("%1 is no longer in this folder. An older copy is kept as %2.").arg(file, shown(path))};
            QString error = QStringLiteral("it was tried before");
            const Moved moved = before ? Moved::Failed : moveBack(path, original.path, original.kind == TargetKind::Folder && !original.link, &error);
            if (moved == Moved::Yes) return {Held::Restored, BackupState::Restored, path, QStringLiteral("%1 was put back after an interrupted replace.").arg(file), true};
            if (moved == Moved::Occupied) return {occupied.what, occupied.state, path, occupied.message, true};
            return {Held::Kept, BackupState::RestoreFailed, path, QStringLiteral("%1 could not be put back (%2). It is kept as %3.").arg(file, error, shown(path))};
        }
        return {};
    }

    Verdict byKind(const ItemState& item, const ItemIntent& intent, bool inPlace) {
        Verdict verdict = judge(item, intent, inPlace);
        // For example after its folder was renamed: nothing looks for the hidden name again, so the report has to say it.
        if (verdict.resolved && verdict.outcome == Outcome::Unknown && !intent.backupPath.isEmpty() && look(intent.source.path, intent.source.identity.volume).seen == Seen::Absent)
            verdict.message += QStringLiteral("; if its folder was moved or renamed, look there for %1").arg(QFileInfo(intent.backupPath).fileName());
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
        const Look source = look(intent.source.path, intent.source.identity.volume);
        if (intent.kind == Kind::Trash) {
            if (source.seen == Seen::Unreachable) return tryLater();
            if (source.seen == Seen::Absent) return done(UndoCapability::None, {});
            return matches(intent.source, source.now, true) ? notStarted() : unknown(QStringLiteral("another item now has the name %1").arg(shown(intent.source.path)));
        }
        return byPlace(intent, source);
    }

    // Copy, Move, Rename.
    Verdict byPlace(const ItemIntent& intent, Look source) {
        if (intent.overwritten || intent.kind == Kind::BatchRename) return unknown(QStringLiteral("this version doesn't judge an interrupted replace or batch rename"));
        Look target = lookIn(intent.target, folder_);
        if (target.seen == Seen::Unreachable) return tryLater();
        if (intent.source.path != intent.target && intent.source.path.compare(intent.target, Qt::CaseInsensitive) == 0) {
            if (source.seen == Seen::Present && !storedAs(intent.source.path)) source.seen = Seen::Absent;
            if (target.seen == Seen::Present && !storedAs(intent.target)) target.seen = Seen::Absent;
        }
        const bool intact = source.seen == Seen::Present && matches(intent.source, source.now, true);
        if (!intent.partialPath.isEmpty()) {
            const Look partial = lookIn(intent.partialPath, folder_);
            if (partial.seen == Seen::Unreachable) return tryLater();
            if (partial.seen == Seen::Present) {
                const bool placed = target.seen == Seen::Present && extraName(intent.partialPath, partial, intent.target, target);
                if (!placed && source.seen == Seen::Unreachable) return tryLater();
                // Without its source a partial copy may be all that is left of the file, so it stays.
                if (!placed && !untouched(intent.source, source)) return unknown(QStringLiteral("the original is gone, replaced or changed; an unfinished copy is still at %1").arg(shown(intent.partialPath)));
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
            if (verdict.outcome != Outcome::Pending && !extraName(intent.partialPath, partial, intent.target, target))
                return unknown(QStringLiteral("something else changed the file before the new content was in place, which is still at %1").arg(shown(intent.partialPath)));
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
    const TargetSnapshot& original() const { return intent.overwritten ? *intent.overwritten : intent.source; }
    Status record(std::optional<Outcome> result, const QString& message) {
        if (result) { outcome.outcome = *result; outcome.undo = 0; }
        outcome.message = message;
        const Status written = claim->log.append(outcomeLine(outcome, std::nullopt, QDateTime::currentMSecsSinceEpoch(), outcome.outcome == Outcome::Unknown));
        return {Code::Ok, written.code == Code::Ok ? QString() : QStringLiteral("done, but not recorded: ") + written.detail};
    }
};
HeldItem openHeld(const Core& core, quint64 id, quint32 index) {
    HeldItem h;
    h.claim = claim(core, id);
    h.status = h.claim->status;
    if (!*h.claim) return h;
    const auto item = std::find_if(h.claim->scan.items.begin(), h.claim->scan.items.end(), [index](const ItemState& i) { return i.index == index; });
    if (item == h.claim->scan.items.end() || !item->holdsOriginal()) { h.status = {Code::Conflict, QStringLiteral("this item holds no file")}; return h; }
    QFile file(core.operationPath(id));
    QJsonObject o;
    std::optional<BackupState> state;
    if (!file.open(QIODevice::ReadOnly) || !readRecordAt(file, item->intentAt, &o) || !readIntent(o, &h.intent)
        || !readRecordAt(file, item->outcomeAt, &o) || !readOutcome(o, &h.outcome, &state)) { h.status = {Code::Corrupt, QStringLiteral("the record can't be read")}; return h; }
    for (const QString& path : {h.intent.backupPath, h.intent.replacedPath}) {
        if (path.isEmpty()) continue;
        h.held = look(path, h.original().identity.volume);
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
std::vector<HeldName> heldNames(const Core& core, quint64 id, const Scan& scan, std::size_t max) {
    std::vector<HeldName> found;
    QFile file(core.operationPath(id));
    if (!file.open(QIODevice::ReadOnly)) return found;
    const bool lost = scan.health != Health::Good || Core::cutShort(scan, core.preimages(id).value(id));     // later results are missing
    for (const ItemState& item : scan.items) {
        QJsonObject o;
        ItemIntent intent;
        if ((!lost && item.outcome != Outcome::Unknown && !item.holdsOriginal()) || !readRecordAt(file, item.intentAt, &o) || !readIntent(o, &intent)) continue;
        const TargetSnapshot& original = intent.overwritten ? *intent.overwritten : intent.source;
        for (const QString& path : {intent.backupPath, intent.replacedPath}) {
            if (found.size() >= max) return found;
            if (!path.isEmpty() && look(path, original.identity.volume).seen == Seen::Present) found.push_back({item.index, original.path, path});
        }
    }
    return found;
}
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

OperationJournal::ReconcileReport OperationJournal::reconcile(std::stop_token cancel) {
    ReconcileReport report;
    Core& core = *d->core;
    for (const quint64 id : core.ids()) {
        if (cancel.stop_requested()) break;
        const Core::Entry e = core.entry(id);
        const bool pending = !e.summary.reconciled && (!terminal(e.summary.state) || e.unresolved > 0);
        if (e.health == Health::Empty || (e.health != Health::Corrupt && !pending && e.summary.heldBackups == 0 && e.summary.displaced == 0)) continue;
        const auto owned = claim(core, id);
        if (!*owned) {                  // still running, another process is at it, or it can't be trusted
            if (owned->status.code != Code::Corrupt && !(e.health == Health::Corrupt && owned->scan.health == Health::Empty)) continue;
            report.damaged.push_back({id});
            for (const HeldName& held : heldNames(core, id, owned->scan, std::size_t(kMaxBackupFindings)))
                addFinding(report, {{id}, held.index, held.path, held.original, BackupState::RecordDamaged,
                                    QStringLiteral("%1 may be kept as %2. The record of it is damaged, so nothing was moved.").arg(QFileInfo(held.original).fileName(), shown(held.path))});
            continue;
        }
        const Scan& scan = owned->scan;
        const bool interrupted = !scan.reconciled && (!terminal(scan.state) || scan.unresolved() > 0);
        const bool holds = std::any_of(scan.items.begin(), scan.items.end(), [](const ItemState& item) { return item.holdsOriginal(); });
        if (interrupted || holds) Pass(core, id, *owned, cancel, report).run();
    }
    return report;
}

Status OperationJournal::restoreBackup(OperationId operation, quint32 index) {
    HeldItem h = openHeld(*d->core, operation.value, index);
    if (h.status.code != Code::Ok) return h.status;
    const TargetSnapshot& original = h.original();
    if (!isOriginal(original, h.held)) return {Code::Conflict, QStringLiteral("the file there is not the one that was recorded")};
    const Look name = look(original.path, original.identity.volume);
    if (name.seen == Seen::Unreachable) return {Code::Unwritable, QStringLiteral("the folder can't be read right now")};
    QString error = QStringLiteral("the name is taken");
    const Moved moved = name.seen == Seen::Present ? Moved::Occupied
        : moveBack(h.path, original.path, h.held.now.kind == TargetKind::Folder && !h.held.now.link, &error);
    if (moved != Moved::Yes) return {moved == Moved::Occupied ? Code::Conflict : Code::Unwritable, error};
    return h.proven ? h.record(Outcome::Pending, {})
                    : h.record(Outcome::Unknown, QStringLiteral("the file was put back, but it was changed while it was away")
                                                 + (QFileInfo::exists(d->core->preimagePath(operation.value, index)) ? QStringLiteral("; its earlier content is kept in the journal") : QString()));
}
Status OperationJournal::saveCopy(OperationId operation, quint32 index, const QString& path) const {
    const Core& core = *d->core;
    const auto fail = [](Code code, const QString& why) { return Status{code, why}; };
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
    QString error;
    if (const Moved moved = moveBack(to.fileName(), path, false, &error); moved != Moved::Yes)
        return drop(moved == Moved::Occupied ? Code::Conflict : Code::Unwritable, moved == Moved::Occupied ? QStringLiteral("the name is taken") : error);
    const Scan scan = scanFile(core.operationPath(operation.value));
    const auto item = std::find_if(scan.items.begin(), scan.items.end(), [index](const ItemState& i) { return i.index == index; });
    QFile record(core.operationPath(operation.value));
    QJsonObject seal;
    const bool checked = item != scan.items.end() && record.open(QIODevice::ReadOnly) && readRecordAt(record, item->preimageAt, &seal)
        && seal.value("sha256").toString().toLatin1() == hash.result().toHex();
    return {Code::Ok, checked ? QString() : QStringLiteral("the copy was saved, but it could not be checked")};
}
Status OperationJournal::trashBackup(OperationId operation, quint32 index) {
    HeldItem h = openHeld(*d->core, operation.value, index);
    if (h.status.code != Code::Ok) return h.status;
    MutationTarget target = h.held.now;
#ifdef Q_OS_WIN
    target.path = std::filesystem::path(QDir::toNativeSeparators(h.path).toStdWString());   // the shell takes no \\?\ prefix
#endif
    DeleteResult result;
    try { result = d->core->trash->moveToTrash(target); }
    catch (const std::exception& failure) { result = {target.path, DeleteOutcome::Failed, failure.what()}; }
    if (result.outcome != DeleteOutcome::Trashed || look(h.path, h.original().identity.volume).seen != Seen::Absent)
        return {Code::Unwritable, result.message.empty() ? QStringLiteral("the file could not be moved to the trash") : QString::fromStdString(result.message)};
    // Without its original the item is no longer displaced: it failed, and the user removed what was left. If that was another file,
    // the original is still missing and its preimage stays.
    const bool wasOriginal = isOriginal(h.original(), h.held) && h.proven;
    return h.record(h.outcome.outcome == Outcome::OriginalDisplaced ? std::optional(wasOriginal ? Outcome::Failed : Outcome::Unknown) : std::nullopt,
                    QStringLiteral("the held file was moved to the trash"));
}
}
