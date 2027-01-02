#include "glancelot/copy_move_service.hpp"
#include "../core/link_policy.hpp"
#include "../core/read_target.hpp"
#include "../core/same_file.hpp"
#include "glancelot/seen_files.hpp"
#include "name_guard.hpp"
#include "shared_file_read.hpp"
#include "asset_group_internal.hpp"
#include "numbered_name.hpp"
#include "copy_safety.hpp"
#include "make_folder.hpp"
#include "mutation_journal.hpp"
#include "sidecar_rule.hpp"
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>
#include <QRunnable>
#include <QPointer>
#include <QMutex>
#include <QMutexLocker>
#include <QWaitCondition>
#include <QThread>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <system_error>
#include <utility>
#include <optional>
#include <stop_token>

#ifdef Q_OS_WIN
#include <windows.h>
#include <winioctl.h>
#include <aclapi.h>
#include <fcntl.h>
#include <io.h>
#include <cstring>
#ifdef _MSC_VER
#pragma comment(lib, "advapi32.lib")
#endif
#else
#include <sys/file.h>
#include <sys/stat.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#ifdef Q_OS_LINUX
#include <sys/syscall.h>
#include <sys/vfs.h>
#endif
#endif

namespace glancelot {

namespace {

QString clean(const QString& path) {
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

bool isSameVolume(const QString& pathA, const QString& pathB) {
#ifdef Q_OS_WIN
    const QString cleanA = clean(pathA);
    const QString cleanB = clean(pathB);
    if (cleanA.length() >= 2 && cleanB.length() >= 2) {
        if (cleanA.at(1) == QLatin1Char(':') && cleanB.at(1) == QLatin1Char(':')) {
            return cleanA.at(0).toUpper() == cleanB.at(0).toUpper();
        }
    }
    // UNC or relative paths: check volume path root
    wchar_t volA[MAX_PATH] = {0};
    wchar_t volB[MAX_PATH] = {0};
    if (GetVolumePathNameW(cleanA.toStdWString().c_str(), volA, MAX_PATH) &&
        GetVolumePathNameW(cleanB.toStdWString().c_str(), volB, MAX_PATH)) {
        return _wcsicmp(volA, volB) == 0;
    }
    return true;
#else
    struct stat stA, stB;
    if (stat(QFile::encodeName(pathA).constData(), &stA) == 0 &&
        stat(QFile::encodeName(pathB).constData(), &stB) == 0) {
        return stA.st_dev == stB.st_dev;
    }
    return true;
#endif
}

// The folder that holds the name of `folder`. When `folder` was reached through a link, that is where the real folder is.
QString folderAbove(const QString& folder) {
#ifdef Q_OS_WIN
    return QFileInfo(clean(folder)).absolutePath(); // nothing is asked about it there
#else
    const QString real = QFileInfo(folder).canonicalFilePath();
    return QFileInfo(real.isEmpty() ? clean(folder) : real).absolutePath();
#endif
}

// Whether the system doesn't let us open `folder`. Then nobody can ask about it, today or later, and that is no error.
bool mayNotOpen(const QString& folder) {
#ifdef Q_OS_WIN
    Q_UNUSED(folder)
    return false;
#else
    return ::access(QFile::encodeName(folder).constData(), R_OK) != 0 && errno == EACCES;
#endif
}

// Whether something with a path of that length could never be deleted, moved or renamed there.
bool tooLongForTarget(qsizetype length) {
    if (const qsizetype limit = copy_safety::targetLimitForTesting.load()) return length >= limit;
#ifdef Q_OS_WIN
    return length >= MAX_PATH; // as tooLongForCommands
#else
    return false;
#endif
}
const QString kTargetTooLong = QStringLiteral("TargetTooLong: its path would be too long there.");

const QString kCannotWrite = QStringLiteral("Cannot open destination file for writing.");
const QString kNotSaved = QStringLiteral("Could not save the copy to disk. Source preserved.");
const QString kFolderNotSaved = QStringLiteral("FolderNotSaved: not moved, because the folder could not be saved to disk. Source preserved."); // of what wasn't tried any more
const QString kFolderNotChecked = QStringLiteral("FolderNotChecked: not moved, because it could not be checked whether the folder is saved. Source preserved."); // this too

// Whether a target's name is taken. Gone also when its folder is still to be made in a folder that opens.
copy_safety::Presence targetPresence(const QString& targetPath) {
    const auto presence = copy_safety::presenceOf(targetPath);
    if (presence != copy_safety::Presence::Unknown) return presence;
    const QString folder = QFileInfo(targetPath).absolutePath();
    if (folder.size() >= targetPath.size()) return presence;
    return targetPresence(folder) == copy_safety::Presence::Gone ? copy_safety::Presence::Gone : copy_safety::Presence::Unknown;
}

// The path an unplanned item (enqueueTransfer's, or one inside a copied folder) is written to. Empty under Skip when the name
// is taken, and empty with `failure` set when keep both finds no free number or the name can't be checked: never the taken
// path, so nothing is truncated. A link at the path counts as taken whether or not it resolves (F-007).
QString resolveCollision(const QString& targetPath, CopyMoveService::CollisionPolicy policy, QString& failure) {
    failure.clear();
    const auto presence = targetPresence(targetPath);
    if (presence == copy_safety::Presence::Gone) return targetPath;
    if (presence == copy_safety::Presence::Unknown) { failure = kCannotWrite; return QString(); }
    if (policy == CopyMoveService::CollisionPolicy::Overwrite) return targetPath;
    if (policy == CopyMoveService::CollisionPolicy::Skip) return QString();

    // RenameBoth: name (2).ext, name (3).ext...
    const QFileInfo info(targetPath);
    const QDir dir = info.dir();
    const auto parts = assets::detail::nameParts(info.fileName(), info.isDir() && !info.isSymLink());
    QString candidate;
    const int n = assets::detail::firstFreeNumber([&](int number) {
        candidate = dir.filePath(assets::detail::numberedName(parts, number));
        return !assets::detail::occupiedOnDisk(candidate);
    });
    if (n == 0) {
        failure = QStringLiteral("No numbered name is free for it in the destination.");
        return QString();
    }
    return candidate;
}

// Why an Overwrite of `targetPath` by the file `source` must not start, or an empty string when it may.
QString overwriteRefusal(const QFileInfo& source, const QString& targetPath) {
    const QFileInfo target(targetPath);
    if (!target.exists()) return QString();
    if (target.isDir()) return QStringLiteral("Destination is a folder.");
    if (target.canonicalFilePath() == source.canonicalFilePath()) {
        return QStringLiteral("Source and destination are the same file.");
    }
    // Path text misses aliases (subst letters, junctions, folder-mounted volumes, bind mounts) and hard links.
    switch (copy_safety::compareFileIdentity(source.absoluteFilePath(), targetPath)) {
    case copy_safety::FileIdentityMatch::Same:
        return QStringLiteral("Source and destination are the same file.");
    case copy_safety::FileIdentityMatch::Unknown:
        return QStringLiteral("Could not confirm that source and destination are different files.");
    case copy_safety::FileIdentityMatch::Different:
        break;
    }
    // The owner-write bit (Windows: the read-only attribute) marks a file the user protected; an administrator
    // or root account could otherwise replace it.
    if (!target.isWritable() || !target.permission(QFileDevice::WriteOwner)) {
        return QStringLiteral("Destination file is read-only.");
    }
    return QString();
}

// How many folders deep one item is copied or moved file by file. The recursion runs on a pool thread's stack, so it needs a
// bound; anything deeper is reported, not transferred. A rename moves a tree of any depth.
constexpr int kMaxFolderDepth = 100;
// Windows gives a thread 1 MB, which isn't enough for that depth. This is what Linux gives.
constexpr uint kFolderStackBytes = 8 * 1024 * 1024;

} // namespace

namespace copy_safety {

namespace {

QMutex& safetyMutex() {
    static QMutex& mutex = *new QMutex; // these are never destroyed: a worker left behind by closing may still use them
    return mutex;
}

// Temporaries a copy in this process is writing right now; removeStaleTemporaries() leaves them alone.
// Keyed by inFlightKey(), so two batches that spell the same folder differently still see each other.
QSet<QString>& inFlightTemporaries() {
    static QSet<QString>& paths = *new QSet<QString>;
    return paths;
}

QString inFlightKey(const QString& path) {
    const QString cleaned = clean(QFileInfo(path).absoluteFilePath());
#ifdef Q_OS_WIN
    return cleaned.toCaseFolded(); // Windows file names compare case-insensitively
#else
    return cleaned;
#endif
}

#ifdef Q_OS_WIN
// Absolute path with the \\?\ prefix (\\?\UNC\ for shares), so Win32 calls accept paths over MAX_PATH. By our own rule, because
// Qt makes "trip" of "trip." on a share.
std::wstring winPath(const QString& path) {
    QString native = QDir::toNativeSeparators(path);
    if (native.startsWith(QLatin1String("\\\\?\\")) || native.startsWith(QLatin1String("\\\\.\\"))) {
        return native.toStdWString();
    }
    native = QDir::toNativeSeparators(QDir::cleanPath(name_guard::absolutePath(path)));
    if (native.startsWith(QLatin1String("\\\\"))) {
        return (QLatin1String("\\\\?\\UNC\\") + native.mid(2)).toStdWString();
    }
    return (QLatin1String("\\\\?\\") + native).toStdWString();
}

QString windowsError(DWORD code) {
    return QStringLiteral("Windows error %1").arg(code);
}

bool pathExists(const std::wstring& path) {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// Whether the file at `path` carries permissions of its own: a protected DACL or any explicit (not
// inherited) entry. False on a volume without persistent ACLs (FAT, exFAT). Returns false on error.
bool readExplicitProtection(const std::wstring& path, bool& hasExplicit, QString* error) {
    hasExplicit = false;
    const HANDLE handle = CreateFileW(path.c_str(), READ_CONTROL | FILE_READ_ATTRIBUTES,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                      FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        if (error) *error = windowsError(GetLastError());
        return false;
    }
    DWORD fsFlags = 0;
    if (!GetVolumeInformationByHandleW(handle, nullptr, 0, nullptr, nullptr, &fsFlags, nullptr, 0)) {
        fsFlags = FILE_PERSISTENT_ACLS; // unknown volume: assume it has permissions to keep
    }
    bool ok = true;
    if (fsFlags & FILE_PERSISTENT_ACLS) {
        PACL dacl = nullptr;
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        const DWORD rc = GetSecurityInfo(handle, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl,
                                         nullptr, &descriptor);
        if (rc != ERROR_SUCCESS) {
            if (error) *error = windowsError(rc);
            ok = false;
        } else {
            SECURITY_DESCRIPTOR_CONTROL control = 0;
            DWORD revision = 0;
            if (!GetSecurityDescriptorControl(descriptor, &control, &revision) || (control & SE_DACL_PROTECTED)) {
                hasExplicit = true;
            }
            for (DWORD i = 0; dacl && i < dacl->AceCount && !hasExplicit; ++i) {
                void* ace = nullptr;
                if (!GetAce(dacl, i, &ace) || !(static_cast<ACE_HEADER*>(ace)->AceFlags & INHERITED_ACE)) {
                    hasExplicit = true;
                }
            }
            LocalFree(descriptor);
        }
    }
    CloseHandle(handle);
    return ok;
}

// MoveFileExW replace for volumes where ReplaceFileW does not work. Carries the target's hidden, system and
// not-indexed attributes over, and refuses (target untouched) when the target has permissions of its own,
// because the replacement would silently take the folder's inherited permissions instead.
// With `holdAs`, whatever has the target's name goes there first instead of being overwritten. `displaced` when it couldn't come back.
bool replaceWithoutMerge(const std::wstring& from, const std::wstring& to, QString* error, const std::wstring& holdAs, bool* displaced) {
    bool hasExplicit = false;
    if (!readExplicitProtection(to, hasExplicit, error)) return false;
    if (hasExplicit) {
        if (error) *error = QStringLiteral("the destination has its own permissions, which this volume cannot carry over");
        return false;
    }
    constexpr DWORD kept = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED;
    const DWORD targetAttributes = GetFileAttributesW(to.c_str());
    const DWORD replacementAttributes = GetFileAttributesW(from.c_str());
    if (targetAttributes == INVALID_FILE_ATTRIBUTES || replacementAttributes == INVALID_FILE_ATTRIBUTES) {
        if (error) *error = windowsError(GetLastError());
        return false;
    }
    DWORD wanted = (replacementAttributes & ~kept) | (targetAttributes & kept);
    if (wanted == 0) wanted = FILE_ATTRIBUTE_NORMAL;
    const bool changed = wanted != replacementAttributes;
    if (changed && !SetFileAttributesW(from.c_str(), wanted)) {
        if (error) *error = windowsError(GetLastError());
        return false;
    }
    const bool held = !holdAs.empty() && MoveFileExW(to.c_str(), holdAs.c_str(), MOVEFILE_WRITE_THROUGH);
    if ((!holdAs.empty() && !held) || !MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH | (held ? 0 : MOVEFILE_REPLACE_EXISTING))) {
        const DWORD code = GetLastError();
        if (held && !MoveFileExW(holdAs.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) *displaced = true;
        if (changed) SetFileAttributesW(from.c_str(), replacementAttributes);
        if (error) *error = windowsError(code);
        return false;
    }
    return true;
}
#endif

bool injectFault(FaultPoint point, const QString& path, qint64 bytes);

// Whether `info` is a Windows .lnk file. Qt answers for what a shortcut points to (its size, whether it exists, whether it is a
// folder), but the shortcut is an ordinary file and is copied as one.
bool isShortcut(const QFileInfo& info) {
#ifdef Q_OS_WIN
    if (info.suffix().compare(QLatin1String("lnk"), Qt::CaseInsensitive) != 0) return false;
    if (injectFault(FaultPoint::ReadState, info.filePath(), 0)) return false;
    const DWORD attributes = GetFileAttributesW(winPath(info.absoluteFilePath()).c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
    return !(attributes & FILE_ATTRIBUTE_REPARSE_POINT) || !glancelot::detail::isLink(std::filesystem::path(winPath(info.absoluteFilePath())));
#else
    Q_UNUSED(info)
    return false;
#endif
}

// Whether `info` is a link to a folder: a symbolic link, a junction, a mounted folder or any other name for a folder elsewhere. A folder
// that a cloud service keeps is none.
using glancelot::detail::Leads;
Leads whereItLeads(const QFileInfo& info) {
    if (isShortcut(info) || !info.isDir()) return Leads::Nowhere;
    if (info.isSymbolicLink() || info.isJunction()) return Leads::Elsewhere;
    if (injectFault(FaultPoint::CheckLink, info.filePath(), 0)) return Leads::Unknown;
    if (injectFault(FaultPoint::ServerFolder, info.filePath(), 0)) return Leads::ToServer;
#ifdef Q_OS_WIN
    if (QDir(info.absoluteFilePath()).isRoot()) return Leads::Nowhere; // the lookup below needs a folder above it
    return glancelot::detail::whereItLeads(std::filesystem::path(winPath(info.absoluteFilePath())));
#else
    return Leads::Nowhere;
#endif
}
// False too when it can't be told. A move asks whereItLeads().
bool isFolderLink(const QFileInfo& info) {
    const Leads leads = whereItLeads(info);
    return leads == Leads::Elsewhere || leads == Leads::ToServer;
}

// Whether the worker goes through the contents of `info`: a folder, or a junction to one, but not a symbolic link.
bool entersFolder(const QFileInfo& info) { return !isShortcut(info) && info.isDir() && !info.isSymbolicLink(); }

FaultHook& faultHook() {
    static FaultHook& hook = *new FaultHook;
    return hook;
}

bool injectFault(FaultPoint point, const QString& path, qint64 bytes) {
    FaultHook hook;
    {
        QMutexLocker locker(&safetyMutex());
        hook = faultHook();
    }
    return hook && hook(point, path, bytes);
}

// The paths of everything in `folder`: hidden and system entries, links whose target is gone and, on Linux, pipes, sockets and
// devices, so each is reported instead of left out without a word. Nothing, with `error` set, when the folder can't be opened
// or the listing stops partway: QDir would say it is empty, and the copy would look complete.
std::optional<QStringList> listFolder(const QString& folder, std::error_code& error) {
    namespace fs = std::filesystem;
    const QString base = QFileInfo(folder).absoluteFilePath();
#ifdef Q_OS_WIN
    fs::directory_iterator entry(fs::path(winPath(folder)), error);
#else
    fs::directory_iterator entry(fs::path(QFile::encodeName(folder).toStdString()), error);
#endif
    QStringList names;
    for (;;) {
        if (!error && injectFault(FaultPoint::ListFolder, folder, names.size())) error = std::make_error_code(std::errc::io_error);
        if (error) return std::nullopt;
        if (entry == fs::directory_iterator()) break;
#ifdef Q_OS_WIN
        names << QString::fromStdWString(entry->path().filename().wstring());
#else
        names << QFile::decodeName(entry->path().filename().c_str());
#endif
        entry.increment(error);
    }
    names.sort(Qt::CaseInsensitive);
    const QDir directory(base);
    for (QString& name : names) name = directory.filePath(name);
    return names;
}

// What the drive answered when it was told to write everything to the device.
enum class Saved {
    Yes,
    NotAsked,   // this file or folder couldn't be opened to ask, for example because a virus scanner has it. It says nothing about the drive
    CannotTell, // the drive has no such command, as some network drives and FUSE filesystems. It did not report an error
    No,
};
#ifdef Q_OS_WIN
Saved flushHandle(HANDLE file) {
    if (injectFault(FaultPoint::SyncUnsupported, QString(), 0)) return Saved::CannotTell;
    if (FlushFileBuffers(file)) return Saved::Yes;
    const DWORD code = GetLastError();
    return code == ERROR_INVALID_FUNCTION || code == ERROR_NOT_SUPPORTED || code == ERROR_CALL_NOT_IMPLEMENTED ? Saved::CannotTell : Saved::No;
}
#else
Saved flushDescriptor(int file) {
    if (injectFault(FaultPoint::SyncUnsupported, QString(), 0)) return Saved::CannotTell;
    int result;
    do result = ::fsync(file); while (result != 0 && errno == EINTR);
    return result == 0 ? Saved::Yes : errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP ? Saved::CannotTell : Saved::No;
}
#endif

// Flushes Qt's buffer and the operating system's cache for an open file to the device.
Saved syncToDisk(QFile& file) {
    if (!file.flush()) return Saved::No;
#ifdef Q_OS_WIN
    return flushHandle(reinterpret_cast<HANDLE>(_get_osfhandle(file.handle())));
#else
    return flushDescriptor(file.handle());
#endif
}

// What isInUnsavedFolder and askAboutFolder work with.
struct UnsavedFolders {
    QMutex mutex;
    QWaitCondition answered;
    QMultiHash<QString, QString> paths; // each with the drive that was there then
    QSet<QString> numbers, asking;
    bool all{false};                // more than can be told apart
    std::atomic<bool> any{false};   // so that nothing is looked up as long as there are none
};
UnsavedFolders& unsavedFolders() {
    static UnsavedFolders& value = *new UnsavedFolders; // never destroyed, as above
    return value;
}
#ifdef Q_OS_WIN
HANDLE openForIdentity(const QString& path);
#endif
// How a folder is remembered: by its path on that drive, and by what it is there. Some file systems give a folder another number later.
struct FolderNames {
    QString path, drive, number;    // the last two are empty when they can't be read
    QStringList all() const { return number.isEmpty() ? QStringList{path} : QStringList{path, number}; }
};
FolderNames namesOf(const QString& folder) {
    const QString real = QFileInfo(folder).canonicalFilePath();
    FolderNames names{inFlightKey(real.isEmpty() ? folder : real), {}, {}};
    const quint64 another = injectFault(FaultPoint::AnotherDrive, folder, 0) ? 1 : 0;
#ifdef Q_OS_WIN
    BY_HANDLE_FILE_INFORMATION info{};
    const HANDLE handle = openForIdentity(folder);
    if (handle == INVALID_HANDLE_VALUE) return names;
    if (GetFileInformationByHandle(handle, &info)) {
        names.drive = QString::number(info.dwVolumeSerialNumber + another);
        if (info.nFileIndexHigh != 0 || info.nFileIndexLow != 0)
            names.number = QStringLiteral("%1 %2").arg(names.drive).arg((quint64(info.nFileIndexHigh) << 32) | info.nFileIndexLow);
    }
    CloseHandle(handle);
#else
    struct stat info {};
    if (::stat(QFile::encodeName(folder).constData(), &info) == 0) {
        names.drive = QString::number(quint64(info.st_dev) + another);
        names.number = QStringLiteral("%1 %2").arg(names.drive).arg(quint64(info.st_ino));
    }
#endif
    return names;
}
bool hasOneOf(const QSet<QString>& set, const QStringList& names) {
    return std::any_of(names.begin(), names.end(), [&set](const QString& name) { return set.contains(name); });
}
// With the mutex held. Another drive at the same path is another folder. When either drive isn't known, the path decides.
bool isOneOf(const UnsavedFolders& unsaved, const FolderNames& names) {
    if (unsaved.all || unsaved.numbers.contains(names.number)) return true;
    const QStringList drives = unsaved.paths.values(names.path);
    return !drives.isEmpty() && (names.drive.isEmpty() || drives.contains(names.drive) || drives.contains(QString()));
}
bool isUnsaved(const QString& folder) {
    UnsavedFolders& unsaved = unsavedFolders();
    if (!unsaved.any.load()) return false;
    const FolderNames names = namesOf(folder);
    QMutexLocker locker(&unsaved.mutex);
    return isOneOf(unsaved, names);
}

// Makes the names in `folder` durable: on POSIX, syncing a file doesn't sync the entry that names it. A folder that can't be opened
// can't be asked about. Windows has no equivalent call; there the flush of a file covers its name.
// In an unsaved folder nothing is confirmed any more: the answer is NotAsked then, or No without `askAgain`, and there it isn't asked about.
Saved syncFolder(const QString& folder, bool askAgain = true) {
#ifdef Q_OS_WIN
    const bool known = isInUnsavedFolder(folder);
    if (known && !askAgain) return Saved::No;
    if (injectFault(FaultPoint::SyncFolder, folder, 0)) {
        askAboutFolder(folder, [](bool) { return true; });
        return Saved::No;
    }
    return known ? Saved::NotAsked : Saved::Yes;
#else
    Saved saved = Saved::No;
    askAboutFolder(folder, [&](bool known) {
        if (known && !askAgain) return false;
        if (injectFault(FaultPoint::SyncFolder, folder, 0)) return true;
        saved = Saved::NotAsked;
        if (injectFault(FaultPoint::OpenFolder, folder, 0)) return false;
        const int fd = ::open(QFile::encodeName(folder).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd < 0) return false;
        saved = flushDescriptor(fd);
        ::close(fd);
        if (saved == Saved::No) return true;
        if (saved == Saved::Yes && isInUnsavedFolder(folder)) saved = askAgain ? Saved::NotAsked : Saved::No;
        return false;
    });
    return saved;
#endif
}

// Runs `attempt`, which returns a Windows error code, again while another program has the file open, for patienceMs at most. Not after
// `cancelled`. True when it worked.
#ifdef Q_OS_WIN
template <class Attempt> bool patiently(Attempt attempt, const std::atomic<bool>* cancelled = nullptr) {
    QElapsedTimer waited;
    waited.start();
    for (unsigned long pause = 5;; pause = (std::min)(pause * 2, 100ul)) {
        const DWORD code = attempt();
        if (code == ERROR_SUCCESS) return true;
        if ((code != ERROR_SHARING_VIOLATION && code != ERROR_LOCK_VIOLATION) || waited.hasExpired(patienceMs.load()) || (cancelled && cancelled->load())) return false;
        QThread::msleep(pause);
    }
}
#endif

// What tells whether a file is still the one that was read: which file it is, its size, its modified time and its change time,
// which a program can't put back after an edit as it can the modified time (0 where the volume has none). Follows links;
// a Windows shortcut is itself. `known` is false when it couldn't be read, which says nothing about the file.
struct FileState {
    bool known{false};
    quint64 volume{0}, file{0};
    qint64 size{-1}, modified{0}, changed{0};
    bool readOnly{false};
    bool operator==(const FileState&) const = default;
    // The same file or folder, whatever happened to its contents. Some volumes report no file number.
    bool sameItem(const FileState& other) const {
        return known && other.known && volume == other.volume && (file == 0 || other.file == 0 || file == other.file);
    }
    bool sameContents(const FileState& other) const { return sameItem(other) && size == other.size && modified == other.modified; }
};

// The temporary file one item is copied into. Removes the file on destruction unless released. `chosen` is a name the operation
// journal knows already; without one, the first free name is taken.
class TemporaryCopy {
public:
    explicit TemporaryCopy(const QString& targetPath, const QString& chosen = {}) {
        for (int attempt = 0; attempt < (chosen.isEmpty() ? 8 : 1) && path_.isEmpty(); ++attempt) {
            const QString candidate = chosen.isEmpty() ? temporaryPathFor(targetPath) : chosen;
            // Never opens (and so never truncates) an existing file, including another copy's temporary.
            if (create(candidate)) {
                path_ = candidate;
                QMutexLocker locker(&safetyMutex());
                inFlightTemporaries().insert(inFlightKey(path_));
            } else if (QFileInfo::exists(candidate)) {
                continue;
            } else {
                break;
            }
        }
    }
    ~TemporaryCopy() {
        if (path_.isEmpty()) return;
        if (!discard() && may_ && !may_()) keepUnnamed();
        QMutexLocker locker(&safetyMutex());
        inFlightTemporaries().remove(inFlightKey(path_));
    }
    TemporaryCopy(const TemporaryCopy&) = delete;
    TemporaryCopy& operator=(const TemporaryCopy&) = delete;

    bool isOpen() const { return !path_.isEmpty(); }
    QFile& file() { return file_; }
    const QString& path() const { return path_; }
    void release() { released_ = true; }
    // The finished copy got no name of its own, and it may be the only one left. It keeps this one, marked so that no sweep takes it for a
    // leftover, whichever journal that sweep asks. Not before the last try to name it: a read-only file can't be flushed after that.
    void keepUnnamed() {
        makeReadOnly(path_);
        release();
    }
    // Gives the finished copy its name, as placeNew does. While it is open, nobody else can keep it from being renamed.
    bool place(const QString& target, const std::atomic<bool>* cancelled = nullptr);
    // Whether that name is on the device. Always Yes on POSIX, where the caller syncs the folder.
    Saved nameSaved() const { return nameSaved_; }
    // What the copy was right after it got its name, if it was still open then.
    const std::optional<FileState>& placedState() const { return placedState_; }
    // From now on the file is removed only while `may` says so. It is asked right before each try, since waiting for another program takes time.
    // When it says no at once, the file stays open, so that it can still be saved.
    void removeOnlyWhile(std::function<bool()> may) { may_ = std::move(may); }
    // Removes the file now. False when it is still there.
    bool discard() {
        const bool allowed = released_ || !injectFault(FaultPoint::RemovePartial, path_, 0);
        if (!released_ && allowed && may_ && !may_()) return false;
#ifdef Q_OS_WIN
        if (!released_ && allowed && file_.isOpen()) {
            FILE_DISPOSITION_INFO gone{TRUE};
            released_ = SetFileInformationByHandle(handle(), FileDispositionInfo, &gone, sizeof(gone)) != 0; // when it is closed
        }
#endif
        file_.close();
        if (released_ || !allowed) return released_;
#ifdef Q_OS_WIN
        released_ = patiently([&]() -> DWORD {
            if (may_ && !may_()) return ERROR_ACCESS_DENIED;
            return DeleteFileW(winPath(path_).c_str()) ? ERROR_SUCCESS : GetLastError();
        });
#else
        released_ = QFile::remove(path_);
#endif
        return released_ = released_ || presenceOf(path_) == Presence::Gone;
    }

private:
#ifdef Q_OS_WIN
    HANDLE handle() const { return reinterpret_cast<HANDLE>(_get_osfhandle(file_.handle())); }
    // QFile asks for no right to delete, which a rename needs too: another program that opened the file could then refuse both.
    bool create(const QString& path) {
        const HANDLE made = CreateFileW(winPath(path).c_str(), GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                        nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (made == INVALID_HANDLE_VALUE) return false;
        const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(made), _O_BINARY | _O_NOINHERIT);
        if (fd < 0) CloseHandle(made);
        else if (file_.open(fd, QIODevice::WriteOnly, QFileDevice::AutoCloseHandle)) return true;
        else _close(fd);
        QFile::remove(path);
        return false;
    }
#else
    bool create(const QString& path) {
        file_.setFileName(path);
        if (!file_.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
        (void)::flock(file_.handle(), LOCK_EX | LOCK_NB); // tells another window's sweep that this copy is still being made
        return true;
    }
#endif
    QFile file_;
    QString path_;
    std::optional<FileState> placedState_;
    Saved nameSaved_{Saved::Yes};
    std::function<bool()> may_;
    bool released_{false};
};

} // namespace

QString temporaryPathFor(const QString& targetPath) {
    const QString suffix = QString::number(QRandomGenerator::global()->generate(), 16).rightJustified(8, QLatin1Char('0'));
    return clean(QFileInfo(targetPath).dir().filePath(QStringLiteral(".~gl%1.tmp").arg(suffix)));
}

bool isTemporaryName(const QString& fileName) {
    static const QRegularExpression& pattern = *new QRegularExpression(QStringLiteral("^\\.~gl[0-9a-f]{8}\\.tmp$")); // never destroyed, as above
    return pattern.match(fileName).hasMatch();
}

namespace {

#ifdef Q_OS_WIN
struct FileIdentity {
    bool open{false};
    bool hasFileIdInfo{false};
    FILE_ID_INFO idInfo{};
    bool hasHandleInfo{false};
    BY_HANDLE_FILE_INFORMATION handleInfo{};
};

// No data access, so the share mode of other openers does not matter; follows links and junctions.
HANDLE openForIdentity(const QString& path) {
    return CreateFileW(winPath(path).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
}

FileIdentity identify(const QString& path) {
    FileIdentity id;
    if (injectFault(FaultPoint::Identify, path, 0)) return id;
    const HANDLE handle = openForIdentity(path);
    if (handle == INVALID_HANDLE_VALUE) return id;
    id.open = true;
    if (GetFileInformationByHandleEx(handle, FileIdInfo, &id.idInfo, sizeof(id.idInfo))) {
        static const FILE_ID_128 zero{};
        id.hasFileIdInfo = std::memcmp(&id.idInfo.FileId, &zero, sizeof(zero)) != 0;
    }
    id.hasHandleInfo = GetFileInformationByHandle(handle, &id.handleInfo) != 0;
    CloseHandle(handle);
    return id;
}

FileIdentityMatch compareIdentities(const FileIdentity& a, const FileIdentity& b) {
    if (!a.open || !b.open) return FileIdentityMatch::Unknown;
    if (a.hasFileIdInfo && b.hasFileIdInfo) {
        if (a.idInfo.VolumeSerialNumber != b.idInfo.VolumeSerialNumber) return FileIdentityMatch::Different;
        return std::memcmp(&a.idInfo.FileId, &b.idInfo.FileId, sizeof(FILE_ID_128)) == 0 ? FileIdentityMatch::Same
                                                                                          : FileIdentityMatch::Different;
    }
    if (a.hasHandleInfo && b.hasHandleInfo) {
        if (a.handleInfo.dwVolumeSerialNumber != b.handleInfo.dwVolumeSerialNumber) return FileIdentityMatch::Different;
        const quint64 indexA = (quint64(a.handleInfo.nFileIndexHigh) << 32) | a.handleInfo.nFileIndexLow;
        const quint64 indexB = (quint64(b.handleInfo.nFileIndexHigh) << 32) | b.handleInfo.nFileIndexLow;
        if (indexA == 0 || indexB == 0) return FileIdentityMatch::Unknown; // some redirectors report no index
        return indexA == indexB ? FileIdentityMatch::Same : FileIdentityMatch::Different;
    }
    return FileIdentityMatch::Unknown;
}
#else
struct FileIdentity {
    bool open{false};
    struct stat info {};
};

FileIdentity identify(const QString& path) {
    FileIdentity id;
    if (injectFault(FaultPoint::Identify, path, 0)) return id;
    id.open = ::stat(QFile::encodeName(path).constData(), &id.info) == 0;
    return id;
}

FileIdentityMatch compareIdentities(const FileIdentity& a, const FileIdentity& b) {
    if (!a.open || !b.open) return FileIdentityMatch::Unknown;
    if (a.info.st_dev != b.info.st_dev) return FileIdentityMatch::Different;
    return a.info.st_ino == b.info.st_ino ? FileIdentityMatch::Same : FileIdentityMatch::Different;
}
#endif

// `state` of the file at `path`, as a test may make its volume give it.
FileState asKept(FileState state, const QString& path) {
    if (looksWithoutChangeTime(path)) state.changed = 0;
    return state;
}

#ifdef Q_OS_WIN
FileState stateOf(HANDLE handle) {
    BY_HANDLE_FILE_INFORMATION info{};
    if (handle == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(handle, &info)) return {};
    FILE_BASIC_INFO times{};
    if (!GetFileInformationByHandleEx(handle, FileBasicInfo, &times, sizeof(times))) times.ChangeTime.QuadPart = 0;
    return {true, info.dwVolumeSerialNumber, (quint64(info.nFileIndexHigh) << 32) | info.nFileIndexLow,
            qint64((quint64(info.nFileSizeHigh) << 32) | info.nFileSizeLow),
            qint64((quint64(info.ftLastWriteTime.dwHighDateTime) << 32) | info.ftLastWriteTime.dwLowDateTime), times.ChangeTime.QuadPart,
            (info.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0};
}

FileState stateOf(const QString& path) {
    if (injectFault(FaultPoint::ReadState, path, 0)) return {};
    const HANDLE handle = openForIdentity(path);
    const FileState state = asKept(stateOf(handle), path);
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    return state;
}
#else
FileState stateFrom(const struct stat& info) {
#ifdef Q_OS_DARWIN
    const timespec& modified = info.st_mtimespec;
    const timespec& changed = info.st_ctimespec;
#else
    const timespec& modified = info.st_mtim;
    const timespec& changed = info.st_ctim;
#endif
    return {true, quint64(info.st_dev), quint64(info.st_ino), qint64(info.st_size),
            qint64(modified.tv_sec) * 1000000000 + modified.tv_nsec, qint64(changed.tv_sec) * 1000000000 + changed.tv_nsec, !(info.st_mode & S_IWUSR)};
}
FileState stateOf(const QString& path) {
    if (injectFault(FaultPoint::ReadState, path, 0)) return {};
    struct stat info {};
    return ::stat(QFile::encodeName(path).constData(), &info) == 0 ? asKept(stateFrom(info), path) : FileState{};
}
FileState stateOf(int file) { // of an ordinary file only
    struct stat info {};
    return file >= 0 && ::fstat(file, &info) == 0 && S_ISREG(info.st_mode) ? stateFrom(info) : FileState{};
}
#endif

FileState stateOf(const QFile& file, const QString& path) { // an open one
    const int handle = file.handle();
    if (handle < 0) return {};
#ifdef Q_OS_WIN
    return asKept(stateOf(reinterpret_cast<HANDLE>(_get_osfhandle(handle))), path);
#else
    return asKept(stateOf(handle), path);
#endif
}

#ifdef Q_OS_WIN
struct FileSystem {
    wchar_t name[MAX_PATH + 1]{}; // empty: it couldn't be read
    bool remote{false};
    bool is(const wchar_t* other) const { return _wcsicmp(name, other) == 0; }
};
FileSystem fileSystemOf(const QString& path) {
    FileSystem found;
    const HANDLE handle = openForIdentity(path);
    if (handle == INVALID_HANDLE_VALUE) return found;
    if (!GetVolumeInformationByHandleW(handle, nullptr, 0, nullptr, nullptr, nullptr, found.name, MAX_PATH + 1)) found.name[0] = L'\0';
    FILE_REMOTE_PROTOCOL_INFO server{};
    found.remote = GetFileInformationByHandleEx(handle, FileRemoteProtocolInfo, &server, sizeof(server));
    CloseHandle(handle);
    return found;
}
#endif

// Whether the volume `path` is on keeps a change time of its own for each file, as FAT and exFAT don't. Only file systems known to keep
// one count. A server may have any file system behind it, so there `state`, the file's own, has to show that the two times are kept apart.
bool keepsChangeTime(const QString& path, const FileState& state) {
    if (state.changed == 0) return false;
    const bool apart = state.changed != state.modified;
#ifdef Q_OS_WIN
    const FileSystem on = fileSystemOf(path);
    return (apart || !on.remote) && (on.is(L"NTFS") || on.is(L"ReFS"));
#elif defined(Q_OS_LINUX)
    struct statfs info {};
    if (::statfs(QFile::encodeName(path).constData(), &info) != 0) return false;
    switch (quint32(info.f_type)) {
    case 0xEF53:     // ext2, ext3, ext4
    case 0x58465342: // XFS
    case 0x9123683E: // Btrfs
    case 0xCA451A4E: // bcachefs
    case 0xF2F52010: // F2FS
    case 0x2FC12FC1: // ZFS
    case 0x01021994: // tmpfs
    case 0x794C7630: // overlayfs
    case 0x7366746E: // NTFS
        return true;
    case 0x6969:     // NFS
    case 0xFF534D42: // SMB
    case 0xFE534D42:
        return apart;
    default: return false;
    }
#else
    Q_UNUSED(path) Q_UNUSED(apart)
    return false;
#endif
}

#ifdef Q_OS_WIN
// Whether the volume `path` is on can name the disk it is on. Asked without any access to it, so it needs no rights.
bool namesItsDisk(const QString& path) {
    const HANDLE file = openForIdentity(path);
    if (file == INVALID_HANDLE_VALUE) return false;
    std::wstring name(32768, L'\0'); // \\?\Volume{...}\ and the path on it
    const DWORD length = GetFinalPathNameByHandleW(file, name.data(), DWORD(name.size()), FILE_NAME_OPENED | VOLUME_NAME_GUID);
    CloseHandle(file);
    const auto end = length > 0 && length < name.size() ? name.find(L'}') : std::wstring::npos;
    if (end == std::wstring::npos) return false;
    name.resize(end + 1); // without the backslash: the volume, not its top folder
    const HANDLE volume = CreateFileW(name.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (volume == INVALID_HANDLE_VALUE) return false;
    STORAGE_DEVICE_NUMBER disk{};
    DWORD size = 0;
    const bool named = DeviceIoControl(volume, IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0, &disk, sizeof(disk), &size, nullptr) && disk.DeviceType == FILE_DEVICE_DISK;
    CloseHandle(volume);
    return named;
}
#endif
// Opens a source so that nobody can write to it until `file` is closed; reading it stays possible. Only on a volume that calls its file
// system FAT, FAT32 or exFAT, isn't on a server, and can name its disk: behind a server or another driver, a file can change without Windows
// being asked. That is what the volume says of itself; it doesn't prove whose driver runs it. False when the source can't be had, for one
// because another program has it open for writing.
bool openHeld([[maybe_unused]] QFile& file, [[maybe_unused]] const QString& path) {
#ifdef Q_OS_WIN
    const FileSystem on = fileSystemOf(path);
    if (!looksWithoutChangeTime(path) && (on.remote || !(on.is(L"FAT") || on.is(L"FAT32") || on.is(L"exFAT")) || !namesItsDisk(path))) return false;
    const HANDLE handle = CreateFileW(winPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    const int descriptor = _open_osfhandle(reinterpret_cast<intptr_t>(handle), _O_RDONLY | _O_BINARY | _O_NOINHERIT);
    if (descriptor < 0) CloseHandle(handle);
    else if (file.open(descriptor, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) return true;
    else _close(descriptor);
#endif
    return false;
}
// Notices when a held source went unread for long, as in a pause or while the computer slept: its card could have been away meanwhile.
class Rest {
public:
    void ends() {
        const quint64 now = clock();
        tooLong_ = tooLong_ || qint64(now - last_) > heldRestLimitForTesting.load();
        last_ = now;
    }
    bool tooLong() const { return tooLong_; }
private:
#ifdef Q_OS_WIN
    static quint64 clock() { return GetTickCount64(); } // goes on while the computer sleeps
#else
    static quint64 clock() { return 0; }                // nothing is held
#endif
    quint64 last_{clock()};
    bool tooLong_{false};
};

// The size of the file `info` names; for a shortcut, its own.
qint64 sizeOf(const QFileInfo& info) { return isShortcut(info) ? stateOf(info.absoluteFilePath()).size : info.size(); }

// Whether nothing has the name `path`, proven by the folder it stood in: that folder still opens, and is the folder `was`
// describes if that is known. Another card in the reader, or the empty folder a drive was mounted on, proves nothing.
Presence presenceIn(const QString& path, const FileState& was) {
    if (injectFault(FaultPoint::ReadState, path, 0)) return Presence::Unknown;
#ifdef Q_OS_WIN
    // The folder is held open while the name is looked up, so its drive was there for both.
    const HANDLE folder = openForIdentity(QFileInfo(path).absolutePath());
    const FileState now = stateOf(folder);
    const HANDLE item = CreateFileW(winPath(path).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    const DWORD code = item == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    if (item != INVALID_HANDLE_VALUE) CloseHandle(item);
    if (folder != INVALID_HANDLE_VALUE) CloseHandle(folder);
    if (code == ERROR_SUCCESS) return Presence::Present;
    // A file still being deleted answers "access denied".
    const bool notFound = code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND;
#else
#ifdef O_PATH
    constexpr int kOpenFolder = O_PATH | O_DIRECTORY | O_CLOEXEC;
#else
    constexpr int kOpenFolder = O_RDONLY | O_DIRECTORY | O_CLOEXEC;
#endif
    const QFileInfo info(path);
    const int folder = ::open(QFile::encodeName(info.absolutePath()).constData(), kOpenFolder);
    if (folder < 0) return Presence::Unknown;
    struct stat about {}, item {};
    FileState now;
    if (::fstat(folder, &about) == 0) now = {true, quint64(about.st_dev), quint64(about.st_ino), 0, 0, 0};
    const QByteArray name = info.fileName().isEmpty() ? QByteArray(".") : QFile::encodeName(info.fileName());
    const int code = ::fstatat(folder, name.constData(), &item, AT_SYMLINK_NOFOLLOW) == 0 ? 0 : errno;
    ::close(folder);
    if (code == 0) return Presence::Present;
    const bool notFound = code == ENOENT;
#endif
    return notFound && now.known && (!was.known || now.sameItem(was)) ? Presence::Gone : Presence::Unknown;
}

// A file or folder as it was before the first read, with the folder it stands in.
struct Recorded {
    FileState item, parent;
    bool folder{false}; // moving its files out changes a folder's times, so only which folder it is counts
};
Recorded record(const QString& path, bool folder) {
    return {stateOf(path), stateOf(QFileInfo(path).absolutePath()), folder};
}

// What can be said about it now. Unknown is never treated as any of the others: nothing is removed because of it.
enum class Condition {
    Unchanged,
    Changed, // read, and it differs
    Gone,    // proven, see presenceIn
    Unknown,
};
Condition conditionOf(const QString& path, const Recorded& before) {
    const FileState now = stateOf(path);
    if (before.folder ? now.sameItem(before.item) : now.known && now == before.item) return Condition::Unchanged;
    if (!now.known) return presenceIn(path, before.parent) == Presence::Gone ? Condition::Gone : Condition::Unknown;
    // Something else has the name. If it stands in another folder, the original may still be in the first one.
    const FileState parent = stateOf(QFileInfo(path).absolutePath());
    return !before.parent.known || parent.sameItem(before.parent) ? Condition::Changed : Condition::Unknown;
}

// How the contents of a source are compared with the copy made of it.
struct Recheck {
    QString copy;               // empty: they aren't compared
    bool always{false};         // the source's volume keeps no change time
    std::function<bool()> goOn; // asked before each read; false ends it, and nothing is known then
};
// Compares what `read` gives, the source from its start, with the copy. Unknown when either can't be read to its end.
Condition compareWithCopy(const QString& source, const Recheck& recheck, const std::function<qint64(char*, qint64)>& read) {
    QFile copy;
    if (!glancelot::detail::openSharedRead(copy, recheck.copy)) return Condition::Unknown;
    constexpr qint64 kPart = 256 * 1024;
    const auto one = std::make_unique<char[]>(kPart), other = std::make_unique<char[]>(kPart);
    for (qint64 compared = 0;;) {
        if (injectFault(FaultPoint::ReadAgain, source, compared) || (recheck.goOn && !recheck.goOn())) return Condition::Unknown;
        const qint64 size = read(one.get(), kPart);
        if (size < 0) return Condition::Unknown;
        const qint64 copied = copy.read(other.get(), size > 0 ? size : 1); // at the end of one, the other ends too
        if (copied < 0) return Condition::Unknown;
        if (copied != size || std::memcmp(one.get(), other.get(), std::size_t(size)) != 0) return Condition::Changed;
        if (size == 0) return Condition::Unchanged;
        compared += size;
    }
}
Condition compareWithCopy(const QString& source, const Recheck& recheck) {
    QFile file;
    if (!glancelot::detail::openSharedRead(file, source)) return Condition::Unknown;
    return compareWithCopy(source, recheck, [&file](char* to, qint64 most) { return file.read(to, most); });
}
// What can be said about a source now, when its contents have to be compared as well.
Condition conditionOf(const QString& source, const Recorded& before, const Recheck& recheck) {
    const Condition now = conditionOf(source, before);
    if (now != Condition::Unchanged || recheck.copy.isEmpty()) return now;
    const Condition compared = compareWithCopy(source, recheck);
    return compared == Condition::Unchanged ? conditionOf(source, before) : compared; // the times once more: reading takes a while
}

// Whether a program has the file open for writing. Windows may move a file's times only when that program closes it, elsewhere they move
// with each write.
bool isOpenForWriting([[maybe_unused]] const QString& path) {
#ifdef Q_OS_WIN
    const HANDLE file = CreateFileW(winPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_SHARING_VIOLATION;
    CloseHandle(file);
#endif
    return false;
}

// Compares a source that was read to its end with `opened`, its state before the first read, through the handle it was read with. When only
// its change time moved, its contents decide: a new name, an attribute, or a cloud service that fetched the file moves that time too, and
// the copy is as good as before.
Condition conditionAfterReading(QFile& file, const QString& path, const FileState& opened, const Recheck& recheck) {
    if (injectFault(FaultPoint::LastLook, path, opened.size)) return Condition::Unknown;
    const bool busy = isOpenForWriting(path); // asked first: once nobody has it open any more, the times have moved
    const FileState now = stateOf(file, path);
    if (!now.known || !opened.known) return Condition::Unknown;
    if (!now.sameContents(opened)) return Condition::Changed;
    if (now.changed == opened.changed && !busy) return Condition::Unchanged;
    if (!file.seek(0)) return Condition::Unknown;
    const Condition compared = compareWithCopy(path, recheck, [&file](char* to, qint64 most) { return file.read(to, most); });
    if (compared != Condition::Unchanged) return compared;
    const FileState last = stateOf(file, path);
    return !last.known ? Condition::Unknown : last.sameContents(opened) ? Condition::Unchanged : Condition::Changed;
}

// Removes `path` only while it is still the file `before` describes: a move's source, so an edit made during the copy is never
// lost, or a copy of ours that is taken back. With `recheck`, a source can be compared with its copy as well.
enum class Removal {
    Removed, // or proven gone: then a move's copy may be the only one left, and stays
    Changed,
    Kept,    // unchanged, but it couldn't be removed
    Unknown, // nothing was removed, and nothing can be said about it
};
Removal removeIfUnchanged(const QString& source, const Recorded& before, const Recheck& recheck = {}) {
    const FileState& copied = before.item;
#ifdef Q_OS_WIN
    // Checked and removed through one handle that lets nobody else write, so nothing can change in between. It opens a link
    // itself, not what the link points to.
    const HANDLE handle = injectFault(FaultPoint::ReadState, source, 0) ? INVALID_HANDLE_VALUE
        : CreateFileW(winPath(source).c_str(), DELETE | FILE_READ_ATTRIBUTES | (recheck.always ? GENERIC_READ : 0), FILE_SHARE_READ | FILE_SHARE_DELETE,
                      nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    const bool opened = handle != INVALID_HANDLE_VALUE;
    const bool busy = !opened && GetLastError() == ERROR_SHARING_VIOLATION;
    if (opened) {
        BY_HANDLE_FILE_INFORMATION info{};
        const bool link = !GetFileInformationByHandle(handle, &info) || glancelot::detail::leadsElsewhere(handle, info.dwFileAttributes);
        const bool same = asKept(stateOf(handle), source) == copied;
        const bool compare = !link && same && copied.known && recheck.always;
        const Condition compared = !compare ? Condition::Unchanged : compareWithCopy(source, recheck, [handle](char* to, qint64 most) {
            DWORD size = 0;
            return ReadFile(handle, to, DWORD(most), &size, nullptr) ? qint64(size) : qint64(-1);
        });
        // POSIX semantics free the name at once, as DeleteFileW does, even while an indexer or a virus scanner still has the
        // file open; otherwise its folder couldn't be removed. A volume without them gets the older form.
        // A read-only file goes too, as in a rename: the user asked to move it, and its copy is read-only again.
        FILE_DISPOSITION_INFO_EX atOnce{FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS | FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE};
        FILE_DISPOSITION_INFO onClose{TRUE};
        const bool removed = !link && same && copied.known && compared == Condition::Unchanged
            && (SetFileInformationByHandle(handle, FileDispositionInfoEx, &atOnce, sizeof(atOnce))
                || SetFileInformationByHandle(handle, FileDispositionInfo, &onClose, sizeof(onClose)));
        CloseHandle(handle);
        if (removed) return Removal::Removed;
        if (compared == Condition::Changed) return Removal::Changed;
        if (compared == Condition::Unknown) return Removal::Unknown;
        // It can't be removed through the handle it was compared through, so it stays.
        if (compare) return conditionOf(source, before) == Condition::Unknown ? Removal::Unknown : Removal::Kept; // the drive may have gone away
    }
#else
    constexpr bool opened = true, busy = false;
#endif
    Condition now = recheck.always || busy ? conditionOf(source, before, recheck) : conditionOf(source, before);
    if (now == Condition::Unchanged && opened) { // not opened: another program has it open for writing, or it can't be deleted
        if (QFile::remove(source)) return Removal::Removed;
        now = conditionOf(source, before); // it may have failed because the drive went away
    }
    switch (now) {
    case Condition::Unchanged: return Removal::Kept;
    case Condition::Changed: return Removal::Changed;
    case Condition::Gone: return Removal::Removed;
    case Condition::Unknown: break;
    }
    return Removal::Unknown;
}

// What is at a copied file's place now. A copy of ours that is whole goes only while the original is there.
enum class Original {
    Unchanged,
    Edited,  // proven to be the same file, with other contents
    Another, // another file has the name, or nobody can tell: a changed file where the drive's numbers prove nothing, or a changed link
    Gone,    // proven, see presenceIn
    Unknown,
};
constexpr bool isThere(Original now) { return now == Original::Unchanged || now == Original::Edited; }
// `seen` is the same file as `before`, by the rule in same_file.hpp. The number alone isn't enough: many drives give it to the next file.
Original originalAt(const QString& path, const Recorded& before, const std::optional<MutationTarget>& seen) {
    const Condition condition = conditionOf(path, before);
    if (condition == Condition::Gone) return Original::Gone;
    if (condition == Condition::Unknown) return Original::Unknown;
    if (condition == Condition::Unchanged) {
        // Without a change time, another file with the same number, size and modified time looks the same. Its creation time can tell.
        if (before.item.changed != 0 || !seen) return Original::Unchanged;
        std::error_code error;
        const auto now = glancelot::detail::readTarget(assets::detail::nativePath(path), error);
        return !now || glancelot::detail::matchSeen(glancelot::detail::seenOf(*seen), *now) == glancelot::detail::SeenMatch::Other ? Original::Another : Original::Unchanged;
    }
    if (!seen || before.item.file == 0 || seen->identity != glancelot::FileIdentity{before.item.volume, before.item.file}) return Original::Another;
    std::error_code error;
    const auto now = glancelot::detail::readTarget(assets::detail::nativePath(path), error);
    if (!now || now->identity != seen->identity) return Original::Another;
#ifdef Q_OS_WIN
    const bool link = now->link && glancelot::detail::whereItLeads(now->path) != glancelot::detail::Leads::Nowhere; // a cloud service marks its files too
#else
    const bool link = now->link;
#endif
    return !link && glancelot::detail::matchSeen(glancelot::detail::seenOf(*seen), *now) == glancelot::detail::SeenMatch::Same ? Original::Edited : Original::Another;
}

// Why `path` couldn't be read, or removed, in the operation journal's words. Asked after it failed.
journal::Outcome whyNot(const QString& path, bool remove) {
#ifdef Q_OS_WIN
    const std::wstring native = winPath(path);
    const HANDLE handle = CreateFileW(native.c_str(), remove ? DELETE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    const DWORD code = handle == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    if (code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION) return journal::Outcome::InUse;
    if (code == ERROR_ACCESS_DENIED || code == ERROR_WRITE_PROTECT) return journal::Outcome::Denied;
#else
    const QString asked = remove ? QFileInfo(path).absolutePath() : path;
    if (::access(QFile::encodeName(asked).constData(), remove ? W_OK : R_OK) != 0) return journal::Outcome::Denied;
#endif
    return journal::Outcome::Failed;
}

// Where an existing path really is, with links, junctions and subst drives resolved. Empty when the system can't say.
// Qt 6.8.3's canonicalFilePath() resolves neither junctions nor subst drives on Windows.
QString realLocation(const QString& path) {
#ifdef Q_OS_WIN
    const HANDLE handle = openForIdentity(path);
    if (handle == INVALID_HANDLE_VALUE) return QString();
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetFinalPathNameByHandleW(handle, buffer.data(), DWORD(buffer.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    CloseHandle(handle);
    if (length == 0 || length >= buffer.size()) return QString();
    QString real = QString::fromWCharArray(buffer.data(), int(length));
    if (real.startsWith(QLatin1String("\\\\?\\UNC\\"))) real = QLatin1String("\\\\") + real.mid(8);
    else if (real.startsWith(QLatin1String("\\\\?\\"))) real = real.mid(4);
    return clean(real);
#else
    return QFileInfo(path).canonicalFilePath();
#endif
}

// The folders a destination stands in, itself included, each known by identity, so a folder is recognised as one of them
// through any alias (path case, links, junctions, subst drives, mounted folders).
class EnclosingFolders {
public:
    explicit EnclosingFolders(const QString& destination) {
        QString at = clean(QFileInfo(destination).absoluteFilePath());
        while (!QFileInfo::exists(at)) { // a destination still to be created stands in its nearest existing folder
            const QString up = QFileInfo(at).path();
            if (up.size() >= at.size()) return;
            at = up;
        }
        const QString real = realLocation(at);
        // As written, for folders mounted from another volume, whose real location names only that volume.
        addFrom(at);
        if (!real.isEmpty() && real != at) addFrom(real);
    }
    bool contains(const QString& folder) const {
        if (injectFault(FaultPoint::SelfCheck, folder, 0)) return false;
        const FileIdentity id = identify(folder);
        QString real;
        for (const Entry& entry : folders_) {
            const FileIdentityMatch match = compareIdentities(id, entry.id);
            if (match == FileIdentityMatch::Same) return true;
            if (match != FileIdentityMatch::Unknown) continue;
            // A volume with no usable file IDs: the resolved path text is all there is. An unknown is never a refusal by
            // itself, or no folder could be copied to such a volume.
            if (real.isEmpty()) real = realLocation(folder);
            if (inFlightKey(real.isEmpty() ? folder : real) == inFlightKey(entry.path)) return true;
        }
        return false;
    }

private:
    struct Entry { QString path; FileIdentity id; };
    void addFrom(QString at) {
        for (;;) {
            folders_.push_back({at, identify(at)});
            if (QFileInfo(at).isSymbolicLink()) return; // what is above a link doesn't hold what the link points to
            const QString up = QFileInfo(at).path();
            if (up.size() >= at.size()) return;
            at = up;
        }
    }
    std::vector<Entry> folders_;
};

} // namespace

namespace {
// Whether something has the name, in one cheap look; the rename that follows decides.
bool isTaken(const QString& path) {
#ifdef Q_OS_WIN
    return pathExists(winPath(path));
#else
    struct stat info {};
    return ::lstat(QFile::encodeName(path).constData(), &info) == 0;
#endif
}

} // namespace

void makeReadOnly(const QString& copy) {
    if (name_guard::ambiguous({copy})) return;
#ifdef Q_OS_WIN
    const std::wstring to = winPath(copy);
    const DWORD now = GetFileAttributesW(to.c_str());
    if (now != INVALID_FILE_ATTRIBUTES) SetFileAttributesW(to.c_str(), (now & ~FILE_ATTRIBUTE_NORMAL) | FILE_ATTRIBUTE_READONLY);
#else
    struct stat now {};
    const QByteArray to = QFile::encodeName(copy);
    if (::stat(to.constData(), &now) == 0) ::chmod(to.constData(), now.st_mode & 07777 & ~mode_t(S_IWUSR | S_IWGRP | S_IWOTH));
#endif
}

namespace {

#ifdef Q_OS_WIN
// The flush of a file covers its name, so an error there counts for the folder that it is in.
Saved rememberFolder(Saved saved, const QString& path) {
    if (saved == Saved::No) askAboutFolder(QFileInfo(path).absolutePath(), [](bool) { return true; });
    return saved;
}
// Makes a file's new name safe on the device. The flush of its contents came before it had that name. A file that can't be opened for
// writing, because it is read-only or a virus scanner has it, can't be flushed; the rename itself was written through. `denied` is set when
// we aren't allowed to open it.
Saved syncName(const QString& path, bool* denied = nullptr) {
    if (injectFault(FaultPoint::SyncName, path, 0)) return rememberFolder(Saved::No, path);
    HANDLE file = INVALID_HANDLE_VALUE;
    DWORD code = ERROR_SUCCESS;
    patiently([&] {
        file = CreateFileW(winPath(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        return code = file == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    });
    if (denied) *denied = code == ERROR_ACCESS_DENIED;
    if (file == INVALID_HANDLE_VALUE) return Saved::NotAsked;
    const Saved saved = flushHandle(file);
    CloseHandle(file);
    return rememberFolder(saved, path);
}
#endif

// Gives a finished copy its name, and never replaces anything that has it. `saved` tells whether that name is on the device; on POSIX
// the caller syncs the folder. False when the name is taken, and on any other error; the copy still has its temporary name then.
bool giveName(const QString& partial, const QString& target, const std::atomic<bool>* cancelled, Saved* saved) {
    if (name_guard::ambiguous({partial, target})) return false;
#ifdef Q_OS_WIN
    const std::wstring from = winPath(partial), to = winPath(target);
    if (!patiently([&] { return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH) ? ERROR_SUCCESS : GetLastError(); }, cancelled)) return false;
    const Saved name = syncName(target);
    if (saved) *saved = name;
    return true;
#else
    Q_UNUSED(cancelled)
    if (saved) *saved = Saved::Yes;
    const QByteArray from = QFile::encodeName(partial), to = QFile::encodeName(target);
#if defined(Q_OS_LINUX) && defined(SYS_renameat2)
    if (!injectFault(FaultPoint::NoReplaceUnsupported, target, 0)) {
        if (::syscall(SYS_renameat2, AT_FDCWD, from.constData(), AT_FDCWD, to.constData(), 1u) == 0) return true; // RENAME_NOREPLACE
        if (errno != EINVAL && errno != ENOSYS && errno != EOPNOTSUPP) return false;
    }
#endif
    // The filesystem has no such rename. A second name for the copy fails when the name is taken.
    if (::link(from.constData(), to.constData()) == 0) {
        ::unlink(from.constData());
        return true;
    }
    if (errno == EEXIST) return false;
    // It has no hard links either: take the name with an empty file of our own, and rename over that.
    const int placeholder = ::open(to.constData(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (placeholder < 0) return false;
    ::close(placeholder);
    if (::rename(from.constData(), to.constData()) == 0) return true;
    ::unlink(to.constData());
    return false;
#endif
}
bool placeNew(const QString& partial, const QString& target, Saved* saved = nullptr) {
    return !injectFault(FaultPoint::Place, target, 0) && giveName(partial, target, nullptr, saved);
}
// The file is in place, and that can't be taken back. Says so in `error` when its name may not survive a power cut.
bool inPlace(Saved name, QString* error) {
    if (name == Saved::No && error) *error = QStringLiteral("the file is in place, but the drive reported an error when it was saved");
    return true;
}

// The same after a replace that left the old file under a name that the caller chose. The caller removes that one when nothing is said, so
// it is also said when the new name can't count as confirmed: after an earlier error for the folder, and when nobody could ask. Not being
// allowed to ask is no such reason; the caller goes on then, as without the question.
bool inPlaceBeside(Saved name, bool denied, const QString& target, QString* error) {
    if (name != Saved::No && error && ((name == Saved::NotAsked && !denied) || isInUnsavedFolder(QFileInfo(target).absolutePath())))
        *error = QStringLiteral("the file is in place, but it could not be checked whether it is saved");
    return inPlace(name, error);
}

#ifdef Q_OS_WIN
// Renames an open file, which needs the right to delete it. Never replaces anything.
DWORD renameOpen(HANDLE file, const QString& target) {
    const std::wstring to = winPath(target);
    const std::size_t bytes = to.size() * sizeof(wchar_t);
    std::vector<std::byte> buffer(sizeof(FILE_RENAME_INFO) + bytes); // its own array of one character leaves room for the null
    auto* const info = reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    info->FileNameLength = DWORD(bytes);
    std::memcpy(info->FileName, to.c_str(), bytes);
    return SetFileInformationByHandle(file, FileRenameInfo, info, DWORD(buffer.size())) ? ERROR_SUCCESS : GetLastError();
}
#endif
bool TemporaryCopy::place(const QString& target, const std::atomic<bool>* cancelled) {
    if (injectFault(FaultPoint::Place, target, 0)) return false;
#ifdef Q_OS_WIN
    if (file_.isOpen()) {
        const DWORD code = injectFault(FaultPoint::RenameOpen, target, 0) ? ERROR_NOT_SUPPORTED : renameOpen(handle(), target);
        if (code == ERROR_SUCCESS) {
            released_ = true;
            nameSaved_ = rememberFolder(injectFault(FaultPoint::SyncName, target, 0) ? Saved::No : flushHandle(handle()), target);
            placedState_ = injectFault(FaultPoint::ReadState, target, 0) ? FileState{} : stateOf(handle());
            file_.close();
            return true;
        }
        if (code == ERROR_ALREADY_EXISTS || code == ERROR_FILE_EXISTS) return false;
        file_.close();
        injectFault(FaultPoint::RenameClosed, path_, 0);
    }
#endif
    file_.close();
    return released_ = giveName(path_, target, cancelled, &nameSaved_);
}
}

FileIdentityMatch compareFileIdentity(const QString& pathA, const QString& pathB) {
    return compareIdentities(identify(pathA), identify(pathB));
}

Presence presenceOf(const QString& path) { return presenceIn(path, {}); }

bool placeNewFile(const QString& partial, const QString& target, QString* error) {
    if (const QString why = name_guard::refusal({partial, target}); !why.isEmpty()) {
        if (error) *error = why;
        return false;
    }
    if (error) error->clear();
    Saved name{};
    if (!injectFault(FaultPoint::Replace, target, 0) && placeNew(partial, target, &name))
        return inPlace((std::max)(name, syncFolder(QFileInfo(target).absolutePath())), error);
    if (error) *error = presenceOf(target) == Presence::Present ? QStringLiteral("another file has the name now") : QStringLiteral("the new file couldn't get its name");
    return false;
}

bool copyToTemporary(const QString& source, const QString& partial) {
    if (name_guard::ambiguous({source, partial})) return false;
    QFile from(source);
    if (!from.open(QIODevice::ReadOnly)) return false;
    const FileState before = stateOf(from, source);
    TemporaryCopy copy(partial, partial);
    if (!copy.isOpen()) return false;
    QByteArray block(64 * 1024, Qt::Uninitialized);
    qint64 copied = 0;
    for (;;) {
        const qint64 read = injectFault(FaultPoint::Read, source, copied) ? -1 : from.read(block.data(), block.size());
        if (read < 0) return false;
        if (read == 0) break;
        if (injectFault(FaultPoint::Write, partial, copied) || copy.file().write(block.constData(), read) != read) return false;
        copied += read;
    }
    if (!copy.file().flush()) return false;
    if (const QDateTime modified = from.fileTime(QFileDevice::FileModificationTime); modified.isValid()) copy.file().setFileTime(modified, QFileDevice::FileModificationTime);
    const Saved saved = injectFault(FaultPoint::Sync, partial, copied) ? Saved::No : syncToDisk(copy.file());
    if (saved == Saved::No || saved == Saved::NotAsked || copied != before.size || !stateOf(from, source).sameContents(before)) return false;
    copy.release();
    return true;
}

bool renameNoReplace(const QString& from, const QString& to, int* osError) {
    int ignored = 0;
    int& failed = osError ? *osError : ignored;
#ifdef Q_OS_WIN
    failed = ERROR_INVALID_NAME;
    if (name_guard::ambiguous({from, to})) return false;
    failed = ERROR_ACCESS_DENIED;
    if (injectFault(FaultPoint::BeforeRename, to, 0)) return false;
    // No flags: neither replaces an existing name nor copies to another volume.
    const std::wstring source = winPath(from), target = winPath(to);
    if (MoveFileExW(source.c_str(), target.c_str(), 0)) return true;
    failed = int(GetLastError());
    return false;
#else
    failed = EACCES;
    if (injectFault(FaultPoint::BeforeRename, to, 0)) return false;
#endif
#if defined(Q_OS_LINUX) && defined(SYS_renameat2)
    constexpr unsigned int noReplace = 1; // RENAME_NOREPLACE, which older C libraries don't define
    int failure = EINVAL;
    if (!injectFault(FaultPoint::NoReplaceUnsupported, to, 0)) {
        const QByteArray source = QFile::encodeName(from), target = QFile::encodeName(to);
        if (::syscall(SYS_renameat2, AT_FDCWD, source.constData(), AT_FDCWD, target.constData(), noReplace) == 0) return true;
        failure = errno;
    }
    failed = failure;
    if (failure != EINVAL && failure != ENOSYS && failure != EOPNOTSUPP) return false;
#endif
#ifndef Q_OS_WIN
    // The filesystem has no such rename. A folder can still be renamed safely, links in it included: rename(2) puts it over
    // the empty folder made here, and fails if anything has been put in that folder. For a file, the caller copies instead.
    struct stat info {};
    if (::lstat(QFile::encodeName(from).constData(), &info) != 0 || !S_ISDIR(info.st_mode)) return false;
    if (!createNewFolder(to)) { failed = errno; return false; }
    if (::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0) return true;
    failed = errno;
    ::rmdir(QFile::encodeName(to).constData()); // leaves it alone if it isn't empty
    return false;
#endif
}

bool createNewFolder(const QString& path) {
    if (name_guard::ambiguous({path})) return false;
    injectFault(FaultPoint::BeforeCreateFolder, path, 0);
#ifdef Q_OS_WIN
    return CreateDirectoryW(winPath(path).c_str(), nullptr) != 0;
#else
    return ::mkdir(QFile::encodeName(path).constData(), 0777) == 0;
#endif
}

bool saveNamesIn(const QString& folder) { return syncFolder(folder) != Saved::No; }

bool isInUnsavedFolder(const QString& folder) {
    if (!unsavedFolders().any.load()) return false;
    QString at = clean(folder);
    for (;;) {
        if (isUnsaved(at)) return true;
        const QString real = QFileInfo(at).canonicalFilePath(); // empty when it doesn't exist yet
        if (!real.isEmpty()) at = clean(real);
        const QString above = QFileInfo(at).absolutePath();
        if (above == at || (!real.isEmpty() && !isSameVolume(at, above))) return false;
        at = above;
    }
}

void askAboutFolder(const QString& folder, const std::function<bool(bool known)>& flush) {
    const FolderNames folderNames = namesOf(folder);
    const QStringList names = folderNames.all();
    UnsavedFolders& unsaved = unsavedFolders();
    QMutexLocker locker(&unsaved.mutex);
    while (hasOneOf(unsaved.asking, names)) unsaved.answered.wait(&unsaved.mutex);
    const bool known = isOneOf(unsaved, folderNames);
    for (const QString& name : names) unsaved.asking.insert(name);
    locker.unlock();
    const bool failed = flush(known);
    locker.relock();
    for (const QString& name : names) unsaved.asking.remove(name);
    if (failed) {
        if (!unsaved.paths.contains(folderNames.path, folderNames.drive)) unsaved.paths.insert(folderNames.path, folderNames.drive);
        if (!folderNames.number.isEmpty()) unsaved.numbers.insert(folderNames.number);
        unsaved.all = unsaved.all || unsaved.paths.size() + unsaved.numbers.size() > 2 * kMostUnsavedFolders; // each one has up to two names
        if (unsaved.all) { unsaved.paths.clear(); unsaved.numbers.clear(); }
        unsaved.any.store(true);
    }
    unsaved.answered.wakeAll();
}

void forgetUnsavedFoldersForTesting() {
    UnsavedFolders& unsaved = unsavedFolders();
    QMutexLocker locker(&unsaved.mutex);
    unsaved.paths.clear();
    unsaved.numbers.clear();
    unsaved.all = false;
    unsaved.any.store(false);
}

QString backupPathFor(const QString& targetPath) {
    // An existing ".~gb" may be the only copy of an earlier original (COPY-SAFETY-01 review N2): never reuse one.
    for (int attempt = 0; attempt < 9; ++attempt) {
        const QString suffix = QString::number(QRandomGenerator::global()->generate(), 16).rightJustified(8, QLatin1Char('0'));
        const QString path = clean(QFileInfo(targetPath).dir().filePath(QStringLiteral(".~gb%1.tmp").arg(suffix)));
        if (presenceOf(path) == Presence::Gone) return path;
    }
    return QString();
}

#ifndef Q_OS_WIN
namespace {
enum class HoldResult { Replaced, Unchanged, Displaced };
// Sets the target aside as `backup` and gives the replacement its name. Neither step overwrites anything. Exchanging the two names in
// one step would leave the original under the temporary name for a moment, where a crash or a cleanup could cost it.
// `saved` is what the drive said about both steps, the worse answer of the two.
HoldResult holdAndReplace(const QString& replacement, const QString& target, const QString& backup, Saved& saved) {
    if (presenceOf(backup) != Presence::Gone) return HoldResult::Unchanged;
    // rename(2), not a second name and an unlink: that could unlink a version another program put there in between. The name is a random
    // one that nothing has.
    if (::rename(QFile::encodeName(target).constData(), QFile::encodeName(backup).constData()) != 0) return HoldResult::Unchanged;
    const QString folder = QFileInfo(target).absolutePath();
    const Saved setAside = syncFolder(folder);
    if (!injectFault(FaultPoint::ReplacePartial, target, 0) && placeNew(replacement, target)) {
        saved = (std::max)(setAside, syncFolder(folder));
        return HoldResult::Replaced;
    }
    return !injectFault(FaultPoint::RestoreBackup, target, 0) && placeNew(backup, target) ? HoldResult::Unchanged : HoldResult::Displaced;
}
}
#endif

bool replaceFileAtomically(const QString& replacementPath, const QString& targetPath, QString* error,
                           bool* originalDisplaced, const QString& chosenBackup) {
    if (originalDisplaced) *originalDisplaced = false;
    if (error) error->clear();
    if (const QString why = name_guard::refusal({replacementPath, targetPath, chosenBackup}); !why.isEmpty()) { if (error) *error = why; return false; }
    if (injectFault(FaultPoint::Replace, targetPath, 0)) {
        if (error) *error = QStringLiteral("injected replace failure");
        return false;
    }
#ifdef Q_OS_WIN
    const std::wstring from = winPath(replacementPath);
    const std::wstring to = winPath(targetPath);
    if (!pathExists(to)) {
        // Nothing to replace (the target vanished meanwhile): a plain rename, which never overwrites anything.
        if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) {
            if (error) *error = windowsError(GetLastError());
            return false;
        }
        bool denied = false;
        const Saved name = syncName(targetPath, &denied);
        return chosenBackup.isEmpty() ? inPlace(name, error) : inPlaceBeside(name, denied, targetPath, error);
    }

    // ReplaceFileW keeps the replaced file's attributes, DACL and streams. With a backup name every partial
    // failure leaves the original under a known name: 1175 and 1176 leave both files where they were, and
    // 1177 leaves the original as the backup, which is moved back below.
    const QString backupPath = chosenBackup.isEmpty() ? backupPathFor(targetPath) : chosenBackup;
    if (backupPath.isEmpty() || (!chosenBackup.isEmpty() && presenceOf(backupPath) != Presence::Gone)) {
        if (error) *error = QStringLiteral("no free backup name beside the target");
        return false;
    }
    const std::wstring backup = winPath(backupPath);
    DWORD code = ERROR_SUCCESS;
    if (injectFault(FaultPoint::ReplaceUnsupported, targetPath, 0)) {
        code = ERROR_NOT_SUPPORTED;
    } else if (injectFault(FaultPoint::ReplacePartial, targetPath, 0)) {
        code = MoveFileExW(to.c_str(), backup.c_str(), MOVEFILE_WRITE_THROUGH) ? ERROR_UNABLE_TO_MOVE_REPLACEMENT_2
                                                                               : GetLastError();
    } else if (!ReplaceFileW(to.c_str(), from.c_str(), backup.c_str(), 0, nullptr, nullptr)) {
        code = GetLastError();
    }
    if (code == ERROR_SUCCESS) {
        bool denied = false;
        const Saved name = syncName(targetPath, &denied);
        // The backup is the old target; the user asked to replace it. If it cannot be deleted now (for
        // example another program holds it), it stays as a hidden-by-name ".~gb*.tmp" file. A caller that chose
        // the name first compares what is there with what it meant to replace.
        if (!chosenBackup.isEmpty()) return inPlaceBeside(name, denied, targetPath, error);
        DeleteFileW(backup.c_str());
        return inPlace(name, error);
    }

    const Presence original = presenceOf(targetPath), setAside = presenceOf(backupPath);
    switch (code) {
    case ERROR_INVALID_FUNCTION:
    case ERROR_NOT_SUPPORTED:
    case ERROR_INVALID_PARAMETER:
    case ERROR_CALL_NOT_IMPLEMENTED:
        if (setAside == Presence::Gone && original == Presence::Present) {
            bool displaced = false;
            if (replaceWithoutMerge(from, to, error, chosenBackup.isEmpty() ? std::wstring() : backup, &displaced)) {
                bool denied = false;
                const Saved name = syncName(targetPath, &denied);
                return chosenBackup.isEmpty() ? inPlace(name, error) : inPlaceBeside(name, denied, targetPath, error);
            }
            if (displaced) {
                if (originalDisplaced) *originalDisplaced = true;
                if (error) *error += QStringLiteral("; the original file is kept as %1").arg(QDir::toNativeSeparators(backupPath));
            }
            return false;
        }
        break;
    default:
        break;
    }

    if (setAside != Presence::Gone) {
        if (setAside == Presence::Unknown || original != Presence::Present) {
            // The original was renamed to the backup name and the replacement did not take its place: put it back. When
            // that can't be read, only say where the original may be. The rename never replaces anything.
            const bool restored = setAside == Presence::Present && !injectFault(FaultPoint::RestoreBackup, targetPath, 0)
                && MoveFileExW(backup.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH);
            if (!restored) {
                if (originalDisplaced) *originalDisplaced = true;
                if (error) {
                    *error = (setAside == Presence::Present ? QStringLiteral("%1; the original file is kept as %2")
                                                            : QStringLiteral("%1; the original file may be kept as %2"))
                                 .arg(windowsError(code), QDir::toNativeSeparators(backupPath));
                }
                return false;
            }
        } else if (error) {
            *error = QStringLiteral("%1; a copy of the original also remains as %2")
                         .arg(windowsError(code), QDir::toNativeSeparators(backupPath));
            return false;
        }
    }
    if (error) *error = windowsError(code);
    return false;
#else
    // The replacement takes the target's permission bits, so a target the user restricted stays restricted.
    // Only rwx bits: never carry a set-id or sticky bit onto new content.
    const QByteArray from = QFile::encodeName(replacementPath);
    const QByteArray to = QFile::encodeName(targetPath);
    struct stat targetStat {};
    struct stat replacementStat {};
    bool modeChanged = false;
    const bool targetRead = ::stat(to.constData(), &targetStat) == 0;
    if (!targetRead && errno != ENOENT) { // rename(2) would replace a target nobody could look at
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    if (targetRead && ::stat(from.constData(), &replacementStat) == 0) {
        const mode_t wanted = targetStat.st_mode & 0777;
        if ((replacementStat.st_mode & 07777) != wanted) {
            if (::chmod(from.constData(), wanted) != 0) {
                if (error) *error = QStringLiteral("could not keep the destination's permissions: %1")
                                        .arg(QString::fromLocal8Bit(std::strerror(errno)));
                return false;
            }
            modeChanged = true;
        }
    }
    if (!chosenBackup.isEmpty()) {
        // Whatever has the name at that moment is set aside, not only what the caller looked at.
        Saved saved{};
        HoldResult result = HoldResult::Unchanged;
        if (targetRead) result = holdAndReplace(replacementPath, targetPath, chosenBackup, saved);
        else if (placeNew(replacementPath, targetPath)) { result = HoldResult::Replaced; saved = syncFolder(QFileInfo(targetPath).absolutePath()); }
        if (result == HoldResult::Replaced) return inPlaceBeside(saved, mayNotOpen(QFileInfo(targetPath).absolutePath()), targetPath, error);
        if (result == HoldResult::Displaced) {
            if (originalDisplaced) *originalDisplaced = true;
            if (error) *error = QStringLiteral("the original file is kept as %1").arg(chosenBackup);
        } else {
            if (modeChanged) ::chmod(from.constData(), replacementStat.st_mode & 07777);
            if (error) *error = QStringLiteral("the file could not be replaced safely");
        }
        return false;
    }
    if (::rename(from.constData(), to.constData()) != 0) {
        const int code = errno;
        if (modeChanged) ::chmod(from.constData(), replacementStat.st_mode & 07777);
        if (error) *error = QString::fromLocal8Bit(std::strerror(code));
        return false;
    }
    // Make the rename itself durable; the data was synced before the rename.
    return inPlace(syncFolder(QFileInfo(targetPath).absolutePath()), error);
#endif
}

namespace {
constexpr qint64 kLeftoverAgeMs = 24LL * 60 * 60 * 1000;
// Whether the file itself was made or changed so long ago, whatever modified time it was given. Not when that can't be told.
#ifdef Q_OS_WIN
bool isOld(HANDLE file) {
    FILE_BASIC_INFO times{};
    if (file == INVALID_HANDLE_VALUE || !GetFileInformationByHandleEx(file, FileBasicInfo, &times, sizeof(times))) return false;
    if ((times.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) || glancelot::detail::leadsElsewhere(file, times.FileAttributes)) return false;
    const qint64 newest = (std::max)(times.ChangeTime.QuadPart, times.CreationTime.QuadPart);
    return newest > 0 && QDateTime::currentMSecsSinceEpoch() + sweepClockAheadForTesting.load() - (newest / 10000 - 11644473600000) >= kLeftoverAgeMs;
}
#else
bool isOld(const FileState& state) {
    return state.known && state.changed > 0 && QDateTime::currentMSecsSinceEpoch() + sweepClockAheadForTesting.load() - state.changed / 1000000 >= kLeftoverAgeMs;
}
#endif
bool isInFlight(const QString& path) {
    QMutexLocker locker(&safetyMutex());
    return inFlightTemporaries().contains(inFlightKey(path));
}
// The state of a temporary that nobody can still need by its age alone. Looks without keeping another window from anything.
std::optional<FileState> oldTemporary(const QString& path) {
#ifdef Q_OS_WIN
    const HANDLE file = CreateFileW(winPath(path).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    const FileState state = stateOf(file);
    const bool old = state.known && isOld(file);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
#else
    const int file = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    const FileState state = stateOf(file);
    const bool old = isOld(state);
    if (file >= 0) ::close(file);
#endif
    // A read-only one is a finished copy that is being kept, see TemporaryCopy::keepUnnamed.
    return old && !state.readOnly ? std::optional(state) : std::nullopt;
}
// Removes a leftover only while everything that made it one is still true: `path` is the very file that was looked at, unchanged and as
// old, no transfer of this process uses it, and no other window has it open for writing. When in doubt it stays.
bool removeLeftover(const QString& path, const FileState& seen) {
    if (isInFlight(path)) return false;
#ifdef Q_OS_WIN
    // Not sharing the right to write: this fails while a copy into it runs, in any process, and none can start before it is gone.
    const HANDLE file = CreateFileW(winPath(path).c_str(), DELETE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    FILE_DISPOSITION_INFO gone{TRUE};
    const bool removed = stateOf(file) == seen && isOld(file) && SetFileInformationByHandle(file, FileDispositionInfo, &gone, sizeof(gone));
    CloseHandle(file);
    return removed;
#else
    // A running copy holds a lock on its temporary, see TemporaryCopy::create. The name is looked at again right before it goes; POSIX
    // can't remove a file through its descriptor.
    const QByteArray name = QFile::encodeName(path);
    const int file = ::open(name.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (file < 0) return false;
    const FileState state = stateOf(file);
    struct stat now {};
    const bool removed = ::flock(file, LOCK_EX | LOCK_NB) == 0 && state == seen && isOld(state) && ::lstat(name.constData(), &now) == 0
        && quint64(now.st_dev) == seen.volume && quint64(now.st_ino) == seen.file && ::unlink(name.constData()) == 0;
    ::close(file);
    return removed;
#endif
}
}

int removeStaleTemporaries(const QString& directory, const Unnamed& unnamed, std::stop_token stop) {
    QStringList old;
    if (name_guard::ambiguous({directory})) return 0;
    QHash<QString, FileState> seen;
    for (QDirIterator files(directory, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot); !stop.stop_requested() && files.hasNext();) {
        const QFileInfo entry = files.nextFileInfo();
        if (!isTemporaryName(entry.fileName())) continue;
        const QString path = clean(entry.absoluteFilePath());
        if (isInFlight(path)) continue;
        if (const auto state = oldTemporary(path)) {
            old.append(path);
            seen.insert(path, *state);
        }
    }
    if (old.isEmpty() || stop.stop_requested()) return 0;
    // Asked after the listing, and other windows record a name before they create the file. So whatever is recorded later isn't about a
    // file that was here, a day old, before the question.
    if (unnamed) old = unnamed(old, stop);
    int removed = 0;
    for (const QString& path : std::as_const(old)) {
        if (stop.stop_requested()) break;
        injectFault(FaultPoint::RemoveLeftover, path, 0);
        if (stop.stop_requested()) break;
        removed += removeLeftover(path, seen.value(path));
    }
    return removed;
}

void setFaultHookForTesting(FaultHook hook) {
    if (!hook) forgetUnsavedFoldersForTesting();
    QMutexLocker locker(&safetyMutex());
    faultHook() = std::move(hook);
}

} // namespace copy_safety

namespace {
#ifdef Q_OS_WIN
// For a copy out of a folder whose name ends in a dot or a space. False unless `file`, now open, is the very file the confirmation
// showed, unchanged, and is still the one `recorded` describes, so it can't be the neighbour's.
bool isPlanned(const QFile& file, const MutationTarget& target, const copy_safety::FileState& recorded) {
    if (target.identity.file == 0) return false;
    const copy_safety::FileState opened = copy_safety::stateOf(reinterpret_cast<HANDLE>(_get_osfhandle(file.handle())));
    return opened.known && opened == recorded && opened.volume == target.identity.volume && opened.file == target.identity.file
        && opened.size == qint64(target.bytes) && opened.modified == qint64(target.modified);
}
#else
bool isPlanned(const QFile&, const MutationTarget&, const copy_safety::FileState&) { return false; }
#endif
// Whether the file about to be read is the one that the confirmation named. A link's snapshot is of the link itself.
bool isConfirmed(const copy_safety::FileState& now, const MutationTarget& target) {
    return target.link || (now.volume == target.identity.volume && (now.file == 0 || target.identity.file == 0 || now.file == target.identity.file)
        && now.size == qint64(target.bytes) && now.modified == qint64(target.modified));
}
// Whether `id` is one of the folders already entered on the way here. A junction can lead back to a folder around it, and
// following it would go through the same files again and again.
bool alreadyEntered(const std::vector<copy_safety::FileIdentity>& entered, const copy_safety::FileIdentity& id) {
    return std::any_of(entered.begin(), entered.end(), [&](const copy_safety::FileIdentity& folder) {
        return copy_safety::compareIdentities(id, folder) == copy_safety::FileIdentityMatch::Same;
    });
}

// `inside`: how much longer `path` is than what was picked. `longest` becomes the most of that, of all that would go along.
void collectStats(const QString& path, bool move, int& itemCount, qint64& byteCount, quint64& pathBytes, qsizetype inside, qsizetype& longest, std::vector<copy_safety::FileIdentity>& entered, const std::atomic<bool>& cancelled) {
    QFileInfo info(path);
    if (cancelled.load() || (!info.exists() && !copy_safety::isShortcut(info)) || entered.size() > std::size_t(kMaxFolderDepth)) return;

    ++itemCount;
    pathBytes += mutation_journal::pathBytes(path);
    if (!move && !entered.empty() && copy_safety::isFolderLink(info)) return; // left out
    longest = (std::max)(longest, inside);
    if (move && copy_safety::whereItLeads(info) != copy_safety::Leads::Nowhere) return; // moved as a link or left where it is, never entered
    if (!copy_safety::entersFolder(info)) {
        byteCount += copy_safety::sizeOf(info);
        return;
    }
    const auto id = copy_safety::identify(path);
    if (alreadyEntered(entered, id)) return;
    entered.push_back(id);
    std::error_code error; // a folder that can't be listed is reported when its turn comes
    for (const QString& entry : copy_safety::listFolder(path, error).value_or(QStringList()))
        collectStats(entry, move, itemCount, byteCount, pathBytes, inside + 1 + QFileInfo(entry).fileName().size(), longest, entered, cancelled);
    entered.pop_back();
}
} // namespace

struct TransferTask {
    quint64 batchId{0};
    QStringList sourcePaths;
    QString destDirectory;
    CopyMoveService::TransferMode mode;
    CopyMoveService::CollisionPolicy collisionPolicy;
};

namespace {
// One top-level source of a batch. A planned item carries the name the confirmation showed and its snapshot, checked right
// before the item starts, so what runs is what was confirmed. enqueueTransfer's items carry neither.
struct BatchItem {
    QString source;
    QString targetName;
    std::optional<MutationTarget> snapshot;
    int asset{-1}; // planned items of one asset share it, and all of them run or none; -1 for enqueueTransfer's items
    bool copy{};   // a sidecar in a move that another file still needs: the original stays
    bool picked{}; // a sidecar that was asked for itself, where the others go along with their photos
    bool describesAll{};   // an IMG.xmp, which every file called IMG shares
    QStringList besides{}; // the files at the destination that the person said it may share marks with
};
struct PlannedItem {
    BatchItem item;
    bool skippedBySkip{}; // it collides or would share its marks, or under asset scope another member of its asset does
    QString keptName{};    // its name when the marks are shared
    QStringList besides{}; // and the files that it then shares them with
};
struct TransferPlan {
    CopyMoveService::TransferMode mode{CopyMoveService::TransferMode::Copy};
    std::vector<PlannedItem> items;
    QVariantMap summary;
    bool cancelled{};
};
QString transferKey(const QString& path) {
#ifdef Q_OS_WIN
    return clean(path).toCaseFolded();
#else
    return clean(path);
#endif
}
QVariantMap rejection(const std::filesystem::path& path, const QString& reason) {
    const QString shown = assets::detail::displayPath(path);
    return {{"path", shown}, {"name", QFileInfo(shown).fileName()}, {"reason", reason}};
}

// Worker: the immutable snapshot a transfer confirmation shows. Reads only. One asset keeps one name: when any of its
// members collide, every member takes the same " (n)" under keep-both and none is copied under skip, because a sidecar that
// lands beside a different photo of the same name would describe the wrong picture. Members of one group are one asset in
// either scope; anything ungrouped is its own (contract, "What counts as one asset"). The destination is read once, and every
// collision below is a lookup in that set (contract, "Plan cost and cancel").
TransferPlan buildTransferPlan(const std::vector<std::filesystem::path>& requested, const QString& destination,
                               CopyMoveService::TransferMode mode, const QString& scopeName, const SeenFiles& seen, std::stop_token cancel,
                               assets::detail::LeftInPlace left = {}) { // `left`: what stays by an earlier pass
    namespace fs = std::filesystem;
    using namespace assets::detail;
    const bool ownSidecars = scopeName == QLatin1String(kSidecarsScope);
    const assets::Scope scope = ownSidecars ? assets::Scope::Asset : scopeFromName(scopeName);
    TransferPlan plan;
    plan.mode = mode;
    const auto stopped = [&] {
        if (!cancel.stop_requested()) return false;
        plan = TransferPlan{};
        plan.cancelled = true;
        return true;
    };
    auto keyed = expandWithAssetKeys(requested, scope,
        mode == CopyMoveService::TransferMode::Move ? assets::Operation::Move : assets::Operation::Copy, nullptr, cancel);
    const assets::Expansion& expansion = keyed.expansion;
    if (expansion.cancelled) { plan.cancelled = true; return plan; }
    if (ownSidecars) onlyOwnSidecars(keyed.expansion, &keyed.assetKeys);
    const auto picked = [&](const assets::Planned& one) { return ownSidecars && !one.companion && one.member.role == assets::Role::Sidecar; };
    QVariantMap summary;
    addCompanionSummary(summary, expansion, scope);
    if (ownSidecars) {
        summary.insert(QStringLiteral("scope"), scopeName);
        if (!expansion.excluded.empty()) summary.insert(QStringLiteral("otherCompanions"), true);
    }
    const QString destinationDir = clean(destination);
    const QString destinationKey = transferKey(destinationDir);
    QVariantList rejected, targets, collisions;
    const bool destinationExists = QFileInfo(destinationDir).isDir();
    if (!destinationExists) summary.insert(QStringLiteral("error"), QStringLiteral("destinationMissing"));

    struct Candidate { assets::Planned planned; MutationTarget snapshot; QString name; bool sameFolder{};
                       QString chosen; bool taken{}; // the name it gets there, and whether its own is taken
                       QString neededBy{};           // the file that the original of a copied sidecar stays for
                       QString kept{};               // the name it gets when the marks are shared
                       // Under its own name it would share marks: with these files there, or with one that the command brings from
                       // another folder (`arriving`). `ratings`: the sidecar, if that isn't this one. `users`: whose it is.
                       QStringList besides{}, users{};
                       QString ratings{};
                       bool arriving{};
                       bool shares() const { return arriving || !besides.isEmpty(); }
                       bool describesAll() const { return assets::detail::isSidecar(snapshot) && planned.member.sidecar != assets::SidecarStyle::FullName; } };
    std::vector<std::vector<Candidate>> assetsInOrder;
    std::map<std::string, std::size_t> assetOfKey;
    std::optional<copy_safety::EnclosingFolders> enclosing; // read once, for the first folder
    std::set<fs::path> refused; // requested files that aren't the ones that were seen
    QVariantList refusals;
    std::vector<fs::path> hereToo; // .xmp files that would only go along with a photo that is there already
    for (std::size_t i = 0; i < expansion.included.size(); ++i) {
        if (stopped()) return plan;
        const assets::Planned& planned = expansion.included[i];
        const bool move = mode == CopyMoveService::TransferMode::Move, oddSource = name_guard::ambiguous({displayPath(planned.member.path)});
        if (name_guard::ambiguous({destinationDir, displayPath(planned.member.path.filename())})) { rejected.append(rejection(planned.member.path, QStringLiteral("unsupportedPath"))); continue; }
        if (move && glancelot::detail::tooLongForCommands(planned.member.path)) { rejected.append(rejection(planned.member.path, QStringLiteral("pathTooLong"))); continue; }
        std::error_code error;
        const auto snapshot = glancelot::detail::readTarget(planned.member.path, error);
        if (error) { rejected.append(rejection(planned.member.path, QStringLiteral("inaccessible"))); continue; }
        if (!snapshot) {
            const bool gone = copy_safety::presenceOf(displayPath(planned.member.path)) == copy_safety::Presence::Gone;
            rejected.append(rejection(planned.member.path, gone ? QStringLiteral("missing") : QStringLiteral("inaccessible")));
            continue;
        }
        const SeenFile was = goesByName(planned) ? SeenFile{} : seen.find(displayPath(planned.member.path));
        if (const auto match = requestedByName(was, *snapshot) ? glancelot::detail::SeenMatch::Same : glancelot::detail::matchSeen(was, *snapshot); match != glancelot::detail::SeenMatch::Same) {
            rejected.append(rejection(planned.member.path, match == glancelot::detail::SeenMatch::Changed ? QStringLiteral("changedSinceSeen")
                : snapshot->kind == TargetKind::Folder ? QStringLiteral("anotherFolder") : QStringLiteral("anotherFile")));
            if (!planned.companion && refused.insert(planned.member.path).second) refusals.append(rejected.last());
            continue;
        }
        // Out of such a folder only files are copied, each proven by its identity (isPlanned).
        if (oddSource && (snapshot->kind == TargetKind::Folder || snapshot->link || snapshot->identity.file == 0)) { rejected.append(rejection(planned.member.path, QStringLiteral("unsupportedPath"))); continue; }
        if (oddSource && move) { rejected.append(rejection(planned.member.path, QStringLiteral("copyOnly"))); continue; }
        const QString name = displayPath(planned.member.path.filename());
        const bool sameFolder = transferKey(displayPath(planned.member.path.parent_path())) == destinationKey;
        if (move && sameFolder) {
            if (ownSidecars && planned.companion) { hereToo.push_back(planned.member.path); continue; } // said with its photo
            rejected.append(rejection(planned.member.path, QStringLiteral("sameFolder")));
            continue;
        }
        if (snapshot->kind == TargetKind::Folder && copy_safety::entersFolder(QFileInfo(displayPath(planned.member.path)))) {
            if (!enclosing) enclosing.emplace(destinationDir);
            if (enclosing->contains(displayPath(planned.member.path))) {
                rejected.append(rejection(planned.member.path, QStringLiteral("insideItself")));
                continue;
            }
        }
        const auto [slot, added] = assetOfKey.try_emplace(keyed.assetKeys[i], assetsInOrder.size());
        if (added) assetsInOrder.emplace_back();
        assetsInOrder[slot->second].push_back({planned, *snapshot, name, sameFolder, name});
    }

    // A move takes no sidecar away from a photo that stays, also none that was asked for itself. A copy parts nothing, so it takes them
    // all. Whether any stays now.
    const auto leaveSidecars = [&] {
        std::size_t stay = 0;
        if (mode != CopyMoveService::TransferMode::Move) return false;
        for (auto& asset : assetsInOrder)
            stay += std::erase_if(asset, [&](const Candidate& item) {
                return !cancel.stop_requested() && item.snapshot.kind == TargetKind::File && item.planned.member.role == assets::Role::Sidecar
                    && left.sidecar(item.planned.member.path);
            });
        return stay > 0;
    };
    // The companions of a refused file stay with it: they belong to the photo that was meant. The rest is planned anew, because a
    // companion may belong to another requested file as well.
    if (!refused.empty() && std::any_of(expansion.included.begin(), expansion.included.end(), [&](const assets::Planned& p) { return p.companion && refused.contains(p.requestedBy); })) {
        std::set<QString> others;
        for (const auto& path : refused) others.insert(displayPath(path));
        const auto plain = [](fs::path path) { // as the expansion has it
            path = path.lexically_normal();
            if (!path.has_filename() && path.has_relative_path()) path = path.parent_path();
            return displayPath(path);
        };
        std::vector<fs::path> rest; // of all that was asked for, also what the limit left out above
        for (const auto& path : requested) {
            if (stopped()) return plan;
            if (!others.contains(plain(path))) rest.push_back(path);
        }
        if (rest.size() == requested.size()) { // a spelling that plain() doesn't know: by the expansion's own, or this would never end
            rest.clear();
            for (const auto& item : expansion.included) if (!item.companion && !refused.contains(item.member.path)) rest.push_back(item.member.path);
        }
        for (const auto& path : refused) left.photo(path, true);
        leaveSidecars(); // for their names
        plan = buildTransferPlan(rest, destination, mode, scopeName, seen, cancel, left);
        if (plan.cancelled) return plan;
        const QVariantList again = plan.summary.value(QStringLiteral("rejected")).toList(); // also one that is a companion of what is left
        std::set<QString> named;
        for (const auto& refusal : again) named.insert(refusal.toMap().value(QStringLiteral("path")).toString());
        erase_if(refusals, [&](const QVariant& refusal) { return named.contains(refusal.toMap().value(QStringLiteral("path")).toString()); });
        plan.summary.insert(QStringLiteral("rejected"), refusals + again);
        left.describe(plan.summary);
        return plan;
    }
    for (const auto& row : rejected) // the companions that stay, and what can't be moved for another reason
        if (row.toMap().value(QStringLiteral("reason")).toString() != QLatin1String("missing")) left.photo(nativePath(row.toMap().value(QStringLiteral("path")).toString()));
    for (const fs::path& path : hereToo) left.sidecar(path);
    leaveSidecars();
    if (stopped()) return plan;

    const QDir target(destinationDir);
    const fs::path destinationPath = nativePath(destinationDir);
    const auto arrival = [&](const Candidate& member, const QString& name) { return Arrival{destinationPath / nativePath(name), member.snapshot.path, isSidecar(member.snapshot), member.describesAll()}; };
    const auto isFile = [](const Candidate& member) { return member.snapshot.kind == TargetKind::File; };
    Namesakes namesakes; // found in the same read
    for (const auto& asset : assetsInOrder) for (const auto& member : asset) if (isFile(member)) namesakes.expect(arrival(member, member.name));
    const NameSet present = destinationExists ? NameSet::read(destinationPath, cancel, [&](const assets::ListingInput& entry) { namesakes.add(destinationPath, entry); }) : NameSet(true);
    if (stopped()) return plan;
    // The asset under the names that it would get, and the members that share marks there: with what is there, else with what the command
    // brings from another folder under the names given out so far (`given`).
    const auto arrivalsOf = [&](const std::vector<Candidate>& asset, const auto& nameOf) {
        std::vector<Arrival> arrivals;
        for (const Candidate& member : asset) if (isFile(member)) arrivals.push_back(arrival(member, nameOf(member)));
        return arrivals;
    };
    const auto meets = [&](const Arrival& one, const std::vector<Arrival>& arrivals, const Namesakes& given) {
        auto there = namesakes.metBy(one, arrivals, given.hasPhoto(one.at));
        const bool arriving = there.empty();
        if (arriving) there = given.metBy(one, arrivals, namesakes.hasPhoto(one.at));
        return std::pair(std::move(there), arriving);
    };
    const auto findShared = [&](std::vector<Candidate>& asset, const Namesakes& given) {
        const auto names = [](const std::vector<fs::path>& paths) { QStringList list; for (const fs::path& path : paths) list << displayPath(path.filename()); return list; };
        const auto arrivals = arrivalsOf(asset, [](const Candidate& member) { return member.name; });
        for (Candidate& member : asset) if (isFile(member)) {
            const auto [found, arriving] = meets(arrival(member, member.name), arrivals, given);
            if (found.empty()) continue;
            member.arriving = arriving;
            if (!arriving) member.besides = names(found);
            if (isSidecar(member.snapshot)) { member.users = names(found); continue; }
            const Namesakes& where = arriving ? given : namesakes;
            for (const fs::path& sidecar : found) { // the question names one. Rather one that another file uses
                const QStringList users = names(where.of(sidecar, sidecarKeyOf(sidecar) == sidecarKeysOf(destinationPath / nativePath(member.name))[1], where.hasPhoto(sidecar)));
                if (!member.ratings.isEmpty() && users.isEmpty()) continue;
                member.ratings = displayPath(sidecar.filename());
                member.users = users;
                if (!users.isEmpty()) break;
            }
        }
    };
    const auto partsOf = [](const std::vector<Candidate>& asset, const Candidate& member) {
        const bool folder = member.snapshot.kind == TargetKind::Folder;
        return asset.size() > 1 && !folder ? splitAssetName(member.name, member.planned.member.sidecar) : nameParts(member.name, folder);
    };
    // The first number with which no name of the asset is taken and no other photo shares its marks.
    const auto freeNumber = [&](const std::vector<Candidate>& asset, const NameSet& names, const Namesakes& given) {
        return firstFreeNumber([&](int n) {
            const auto nameOf = [&](const Candidate& member) { return numberedName(partsOf(asset, member), n); };
            if (std::any_of(asset.begin(), asset.end(), [&](const Candidate& member) { return names.contains(nameOf(member)); })) return false;
            const auto arrivals = arrivalsOf(asset, nameOf);
            return std::all_of(arrivals.begin(), arrivals.end(), [&](const Arrival& one) { return meets(one, arrivals, given).first.empty(); });
        }, cancel);
    };
    // The names. An asset stays as a whole when one of its names is too long there or has no free number, and so does every sidecar that
    // may belong to it, also one of another asset. Then the names are chosen again, without those.
    for (bool again = true; again;) {
        bool stays = false;
        NameSet names = present; // those this plan gives out join the set, so two sources can't aim at one target
        Namesakes given;         // and these, so that two from different folders don't share marks unasked
        for (auto& asset : assetsInOrder) {
            if (stopped()) return plan;
            for (auto& member : asset) member.taken = names.contains(member.name);
            const bool taken = std::any_of(asset.begin(), asset.end(), [](const Candidate& member) { return member.taken; });
            for (auto& member : asset) { member.besides.clear(); member.users.clear(); member.ratings.clear(); member.arriving = false; }
            if (!taken) findShared(asset, given); // with a name that is taken it gets another one anyway
            const bool collides = taken || std::any_of(asset.begin(), asset.end(), [](const Candidate& member) { return member.shares(); });
            const int shared = collides ? freeNumber(asset, names, given) : 0;
            if (stopped()) return plan;
            for (auto& member : asset) member.chosen = shared ? numberedName(partsOf(asset, member), shared) : member.name;
            const bool unnamed = collides && !shared; // keep both can't name it, and skip leaves it: either way it doesn't run
            if (unnamed || std::any_of(asset.begin(), asset.end(), [&](const Candidate& member) { return tooLongForTarget(clean(target.filePath(member.chosen)).size()); })) {
                for (const auto& member : asset) {
                    rejected.append(rejection(member.planned.member.path, unnamed ? QStringLiteral("noFreeName") : QStringLiteral("targetTooLong")));
                    left.photo(member.planned.member.path);
                }
                asset.clear();
                stays = true;
            }
            for (const auto& member : asset) {
                names.insert(member.chosen);
                if (isFile(member)) given.arrives(arrival(member, member.chosen));
            }
        }
        again = stays && leaveSidecars();
        if (stopped()) return plan;
    }
    // The names once more for the answer that the marks may be shared. Then only a name that is taken gets a number.
    const bool shares = std::any_of(assetsInOrder.begin(), assetsInOrder.end(), [](const auto& asset) {
        return std::any_of(asset.begin(), asset.end(), [](const Candidate& member) { return member.shares(); }); });
    if (shares) {
        NameSet names = present;
        Namesakes given;
        for (auto& asset : assetsInOrder) {
            bool taken = std::any_of(asset.begin(), asset.end(), [&](const Candidate& member) { return names.contains(member.name); });
            if (!taken && std::none_of(asset.begin(), asset.end(), [](const Candidate& member) { return member.shares(); })) { // nobody was asked about it
                const auto arrivals = arrivalsOf(asset, [](const Candidate& member) { return member.name; });
                taken = std::any_of(arrivals.begin(), arrivals.end(), [&](const Arrival& one) { return !meets(one, arrivals, given).first.empty(); });
            }
            const int number = taken ? freeNumber(asset, names, given) : 0;
            if (stopped()) return plan;
            // Without a number there, the name from above. What is taken is never replaced.
            for (auto& member : asset) member.kept = !taken ? member.name : number ? numberedName(partsOf(asset, member), number) : member.chosen;
            for (const auto& member : asset) {
                names.insert(member.kept);
                if (isFile(member)) given.arrives(arrival(member, member.kept));
            }
        }
    }
    // A move with all that belongs to the files leaves a sidecar where another file may need it, as a delete does. The photo that goes gets a
    // copy of it, so both keep their marks. What can't be read here is looked at again when it runs.
    std::map<QString, QString> copied; // for which file the original stays
    if (mode == CopyMoveService::TransferMode::Move && scope == assets::Scope::Asset) {
        std::vector<MutationTarget> going;
        for (const auto& asset : assetsInOrder) for (const auto& member : asset) if (!picked(member.planned)) going.push_back(member.snapshot);
        SidecarRule rule(going, true);
        LeftInPlace staying;
        for (const auto& folder : rule.folders()) if (!rule.look(folder.first, true, staying, cancel)) summary.insert(QStringLiteral("companionsIncomplete"), true);
        if (stopped()) return plan;
        for (auto& asset : assetsInOrder) {
            for (auto& member : asset) {
                if (!isSidecar(member.snapshot) || picked(member.planned)) continue;
                const fs::path& path = member.snapshot.path;
                member.neededBy = staying.neededBy(path).section(QLatin1Char('/'), -1);
                if (member.neededBy.isEmpty()) continue;
                if (rule.hasAsked(path)) { copied.emplace(displayPath(path), member.neededBy); continue; }
                QVariantMap row = rejection(path, QStringLiteral("needed")); // none of its files goes
                row.insert(QStringLiteral("neededBy"), member.neededBy);
                rejected.append(row);
            }
            std::erase_if(asset, [&](const Candidate& member) { return !member.neededBy.isEmpty() && !rule.hasAsked(member.snapshot.path); });
        }
    }
    std::erase_if(assetsInOrder, [](const auto& asset) { return asset.empty(); });

    int files = 0, folders = 0, nextAsset = 0;
    double bytes = 0;
    for (const auto& asset : assetsInOrder) {
        if (stopped()) return plan;
        const bool collides = std::any_of(asset.begin(), asset.end(), [](const Candidate& member) { return member.taken || member.shares(); });
        const int assetIndex = nextAsset++;
        const Candidate* said = nullptr; // an asset shares marks as a whole, so it is one row, and rather one that names another file
        for (const auto& member : asset) if (member.shares() && (!said || (said->users.isEmpty() && !member.users.isEmpty()))) said = &member;
        for (const auto& member : asset) {
            const QString& chosen = member.chosen;
            const QString source = displayPath(member.planned.member.path);
            if (member.taken) {
                // A copy into the source's own folder collides only with itself (contract, November 12).
                collisions.append(QVariantMap{{"path", source}, {"target", clean(target.filePath(member.name))},
                                              {"requestedBy", displayPath(member.planned.requestedBy)}, {"name", member.name},
                                              {"self", member.sameFolder}});
            }
            if (&member == said) { // no name is taken, but the two would share their marks
                QVariantMap row{{"path", source}, {"target", clean(target.filePath(member.arriving ? member.name : member.besides.front()))}, {"requestedBy", displayPath(member.planned.requestedBy)},
                                {"name", member.name}, {"self", false}, {"sharedWith", member.users}};
                if (!member.ratings.isEmpty()) row.insert(QStringLiteral("ratings"), member.ratings);
                if (member.arriving) {
                    const auto photo = std::find_if(asset.begin(), asset.end(), [](const Candidate& one) { return !isSidecar(one.snapshot); });
                    row.insert(QStringLiteral("arriving"), photo == asset.end() ? member.name : photo->name);
                }
                collisions.append(row);
            }
            QVariantMap row{{"path", source}, {"name", member.name}, {"kind", member.snapshot.kind == TargetKind::Folder ? "folder" : "file"},
                            {"link", member.snapshot.link}, {"bytes", double(member.snapshot.bytes)}, {"renamedTo", chosen == member.name ? QString() : chosen}, {"copied", !member.neededBy.isEmpty()}};
            if (ownSidecars && member.planned.companion) {
                row.insert(QStringLiteral("alongside"), true);
                row.insert(QStringLiteral("requestedBy"), displayPath(member.planned.requestedBy));
                if (!member.neededBy.isEmpty()) row.insert(QStringLiteral("neededBy"), member.neededBy);
            }
            if (shares) row.insert(QStringLiteral("renamedIfShared"), member.kept == member.name ? QString() : member.kept);
            targets.append(row);
            plan.items.push_back({{source, chosen, member.snapshot, assetIndex, !member.neededBy.isEmpty(), picked(member.planned), member.describesAll()}, collides, member.kept, member.besides});
            (member.snapshot.kind == TargetKind::Folder ? folders : files) += 1;
            bytes += double(member.snapshot.bytes);
        }
    }
    summary.insert(QStringLiteral("mode"), mode == CopyMoveService::TransferMode::Move ? QStringLiteral("move") : QStringLiteral("copy"));
    summary.insert(QStringLiteral("destination"), destinationDir);
    summary.insert(QStringLiteral("targets"), targets);
    summary.insert(QStringLiteral("rejected"), rejected);
    left.describe(summary);
    if (!copied.empty()) {
        QVariantList companions = summary.value(QStringLiteral("companions")).toList();
        for (QVariant& value : companions) {
            QVariantMap row = value.toMap();
            const auto one = copied.find(row.value(QStringLiteral("path")).toString());
            if (one == copied.end()) continue;
            row.insert(QStringLiteral("exclusion"), QStringLiteral("copied"));
            row.insert(QStringLiteral("neededBy"), one->second);
            value = row;
        }
        summary.insert(QStringLiteral("companions"), companions);
    }
    if (mode == CopyMoveService::TransferMode::Move) putInOrder(plan.items, [](const PlannedItem& planned) -> const MutationTarget& { return *planned.item.snapshot; },
        [](const MutationTarget& target) { return isSidecar(target) ? std::array{sidecarKeyOf(target.path), std::string()} : sidecarKeysOf(target.path); });
    summary.insert(QStringLiteral("collisions"), collisions);
    summary.insert(QStringLiteral("fileCount"), files);
    summary.insert(QStringLiteral("folderCount"), folders);
    summary.insert(QStringLiteral("totalBytes"), bytes);
    plan.summary = std::move(summary);
    return plan;
}
}

struct CopyMoveService::Private {
    CopyMoveService* q;
    std::atomic<bool> active{false};
    std::atomic<bool> paused{false};
    std::atomic<bool> cancelled{false};

    std::atomic<int> totalItems{0};
    std::atomic<int> completedItems{0};
    std::atomic<qint64> totalBytes{0};
    std::atomic<qint64> transferredBytes{0};

    mutable QMutex stateMutex;
    QString currentItem;
    QString statusMessage;

    // Clipboard state
    QString clipboardMode; // "cut" | "copy"
    QStringList clipboardTargets;

    quint64 nextBatchId{1};

    // The batch's worker uses this object, never the service, which may go first: ~CopyMoveService waits for it, but not forever.
    // Its reports are posted to `relay`, and `owner` is only read where they arrive, on the service's own thread.
    QThreadPool* batchPool = new QThreadPool;
    QObject relay;
    const QPointer<CopyMoveService> owner;

    // Transfer plans. One newest plan: a later request supersedes it, and it can be confirmed once.
    QThreadPool* planPool = new QThreadPool; // heap-allocated so a worker wedged on a dead share can be abandoned at teardown
    std::stop_source planStop;
    quint64 nextPlanId{}, planningId{}, readyId{};
    std::optional<TransferPlan> ready;

    // Removes what crashed copies left behind, in every folder that a transfer wrote into, once. The viewer has one service, so once
    // per session. Never in the way of a copy: listing a folder with many files takes longer than copying one photo into it.
    QThreadPool* sweepPool = new QThreadPool; // abandoned like planPool
    std::stop_source sweepStop;
    QSet<QString> sweptFolders; // under stateMutex

    explicit Private(CopyMoveService* parent) : q(parent), owner(parent) {
        batchPool->setStackSize(kFolderStackBytes);
        planPool->setStackSize(kFolderStackBytes);
        planPool->setMaxThreadCount(1);
        sweepPool->setMaxThreadCount(1);
        sweepPool->setThreadPriority(QThread::LowestPriority);
    }
    ~Private() {
        delete batchPool; // idle: see ~CopyMoveService
        planStop.request_stop();
        sweepStop.request_stop();
        if (planPool->waitForDone(5000)) delete planPool;
        if (sweepPool->waitForDone(1000)) delete sweepPool;
    }

    void sweepLater(const QSet<QString>& folders) {
        for (const QString& folder : folders) {
            {
                QMutexLocker locker(&stateMutex);
                if (sweptFolders.contains(folder) || sweepStop.stop_requested()) continue;
                sweptFolders.insert(folder);
            }
            ++copy_safety::sweepsPendingForTesting;
            // What a record names stays; reconcile takes care of it. Without a journal nothing is removed. This owns all it uses, so it can outlive the service and the journal.
            sweepPool->start([folder, unnamed = mutation_journal::unnamedNow(), stop = sweepStop.get_token()] {
                copy_safety::removeStaleTemporaries(folder, unnamed, stop);
                --copy_safety::sweepsPendingForTesting;
            });
        }
    }

    // `plan`: the confirmed one, which is offered again when it can't be recorded. Without one, or once its confirmation has said that
    // it can't be, the batch runs either way.
    quint64 startBatch(const QList<BatchItem>& items, const QString& destinationDirectory, TransferMode mode, CollisionPolicy collision,
                       std::shared_ptr<const TransferPlan> plan = nullptr);
    void offerAgain(quint64 batchId, const TransferPlan& plan, const QString& reason);

    void resetProgress(int items, qint64 bytes) {
        totalItems = items;
        completedItems = 0;
        totalBytes = bytes;
        transferredBytes = 0;
        {
            QMutexLocker locker(&stateMutex);
            currentItem.clear();
            statusMessage = QStringLiteral("Preparing transfer...");
        }
    }

    void updateStatus(const QString& item, const QString& status) {
        {
            QMutexLocker locker(&stateMutex);
            currentItem = item;
            statusMessage = status;
        }
        QMetaObject::invokeMethod(&relay, [self = owner]() {
            if (self) emit self->progressChanged();
        }, Qt::QueuedConnection);
    }
};

CopyMoveService::CopyMoveService(QObject* parent)
    : QObject(parent), d(std::make_unique<Private>(this)) {}

CopyMoveService::~CopyMoveService() {
    // The worker sees this at its next chunk, removes the unfinished copy and stops. If it is stuck in a system call, on a dead
    // share for example, it keeps the state it uses and is left behind, so that closing never waits longer than this.
    constexpr int kStopWaitMs = 5000;
    cancel();
    d->planStop.request_stop();
    d->sweepStop.request_stop();
    if (!d->batchPool->waitForDone(kStopWaitMs)) (void)d.release();
}

bool CopyMoveService::active() const {
    return d->active.load();
}

bool CopyMoveService::paused() const {
    return d->paused.load();
}

int CopyMoveService::totalItems() const {
    return d->totalItems.load();
}

int CopyMoveService::completedItems() const {
    return d->completedItems.load();
}

qint64 CopyMoveService::totalBytes() const {
    return d->totalBytes.load();
}

qint64 CopyMoveService::transferredBytes() const {
    return d->transferredBytes.load();
}

qreal CopyMoveService::progress() const {
    const qint64 total = d->totalBytes.load();
    if (total <= 0) {
        const int items = d->totalItems.load();
        if (items <= 0) return 0.0;
        return qBound(0.0, static_cast<qreal>(d->completedItems.load()) / items, 1.0);
    }
    return qBound(0.0, static_cast<qreal>(d->transferredBytes.load()) / total, 1.0);
}

QString CopyMoveService::currentItem() const {
    QMutexLocker locker(&d->stateMutex);
    return d->currentItem;
}

QString CopyMoveService::statusMessage() const {
    QMutexLocker locker(&d->stateMutex);
    return d->statusMessage;
}

bool CopyMoveService::hasClipboardTargets() const {
    QMutexLocker locker(&d->stateMutex);
    return !d->clipboardTargets.isEmpty();
}

QString CopyMoveService::clipboardMode() const {
    QMutexLocker locker(&d->stateMutex);
    return d->clipboardMode;
}

QStringList CopyMoveService::clipboardTargets() const {
    QMutexLocker locker(&d->stateMutex);
    return d->clipboardTargets;
}

void CopyMoveService::pause() {
    if (!d->active.load()) return;
    d->paused.store(true);
    emit pausedChanged();
}

void CopyMoveService::resume() {
    if (!d->active.load()) return;
    d->paused.store(false);
    emit pausedChanged();
}

void CopyMoveService::cancel() {
    d->cancelled.store(true);
    d->paused.store(false);
    emit pausedChanged();
}

void CopyMoveService::markCut(const QStringList& paths) {
    if (paths.isEmpty()) return;
    {
        QMutexLocker locker(&d->stateMutex);
        d->clipboardMode = QStringLiteral("cut");
        d->clipboardTargets = paths;
    }
    emit clipboardChanged();
}

void CopyMoveService::markCopy(const QStringList& paths) {
    if (paths.isEmpty()) return;
    {
        QMutexLocker locker(&d->stateMutex);
        d->clipboardMode = QStringLiteral("copy");
        d->clipboardTargets = paths;
    }
    emit clipboardChanged();
}

void CopyMoveService::pasteTo(const QString& destinationDirectory) {
    QStringList targets;
    QString mode;
    {
        QMutexLocker locker(&d->stateMutex);
        targets = d->clipboardTargets;
        mode = d->clipboardMode;
    }

    if (targets.isEmpty() || destinationDirectory.isEmpty()) return;

    const TransferMode tMode = (mode == QStringLiteral("cut")) ? TransferMode::Move : TransferMode::Copy;
    enqueueTransfer(targets, destinationDirectory, tMode, CollisionPolicy::RenameBoth);

    if (mode == QStringLiteral("cut")) {
        clearClipboard();
    }
}

void CopyMoveService::clearClipboard() {
    {
        QMutexLocker locker(&d->stateMutex);
        d->clipboardMode.clear();
        d->clipboardTargets.clear();
    }
    emit clipboardChanged();
}

quint64 CopyMoveService::enqueueTransfer(const QStringList& sourcePaths,
                                       const QString& destinationDirectory,
                                       TransferMode mode,
                                       CollisionPolicy collision) {
    if (sourcePaths.isEmpty() || destinationDirectory.isEmpty()) return 0;
    QList<BatchItem> items;
    items.reserve(sourcePaths.size());
    for (const auto& path : sourcePaths) items.append({path, {}, std::nullopt});
    return d->startBatch(items, destinationDirectory, mode, collision);
}

quint64 CopyMoveService::planTransfer(const QStringList& sourcePaths, const QString& destinationDirectory, TransferMode mode, const QString& scope, const QVariant& seen) {
    // A newer request supersedes the plan being built and the one waiting for confirmation.
    d->planStop.request_stop();
    d->planStop = std::stop_source{};
    d->ready.reset();
    d->readyId = d->planningId = 0;
    if (sourcePaths.isEmpty() || destinationDirectory.isEmpty()) return 0; // an empty request only withdraws
    const quint64 id = ++d->nextPlanId;
    d->planningId = id;
    std::vector<std::filesystem::path> requested;
    requested.reserve(std::size_t(sourcePaths.size()));
    for (const auto& path : sourcePaths) requested.push_back(assets::detail::nativePath(path));
    auto* watcher = new QFutureWatcher<TransferPlan>(this);
    connect(watcher, &QFutureWatcher<TransferPlan>::finished, this, [this, watcher, id] {
        TransferPlan plan = watcher->result();
        watcher->deleteLater();
        if (id != d->planningId) return; // superseded: nothing stale reaches the confirmation
        d->planningId = 0;
        if (plan.cancelled) return;
        plan.summary.insert(QStringLiteral("id"), id);
        d->ready = std::move(plan);
        d->readyId = id;
        const QVariantMap summary = d->ready->summary; // a receiver may withdraw the plan while the next one still reads this
        emit transferPlanReady(id, summary);
    });
    watcher->setFuture(QtConcurrent::run(d->planPool, [requested = std::move(requested), destinationDirectory, mode,
                                                       scope, expected = SeenFiles::from(seen), cancel = d->planStop.get_token()] {
        TransferPlan plan = buildTransferPlan(requested, destinationDirectory, mode, scope, expected, cancel);
        if (!plan.cancelled && !plan.items.empty()) mutation_journal::markUnrecorded(plan.summary, mutation_journal::cannotRecord());
        return plan;
    }));
    return id;
}

bool CopyMoveService::confirmTransfer(quint64 id, CollisionPolicy collision, bool permanentReplaceConsent) {
    Q_UNUSED(permanentReplaceConsent) // takes effect with B2's Overwrite
    if (collision == CollisionPolicy::Overwrite) return false; // needs B2's journal and trash probe; the plan stays confirmable
    if (id == 0 || id != d->readyId || !d->ready || d->ready->items.empty() || d->active.load()) return false;
    if (d->ready->summary.contains(QStringLiteral("error"))) return false;
    const QString destination = d->ready->summary.value(QStringLiteral("destination")).toString();
    const TransferMode mode = d->ready->mode;
    QList<BatchItem> items;
    for (const auto& planned : d->ready->items) {
        if (collision == CollisionPolicy::Skip && planned.skippedBySkip) continue;
        items.append(planned.item);
        if (collision == CollisionPolicy::KeepNames && !planned.keptName.isEmpty()) {
            items.last().targetName = planned.keptName;
            items.last().besides = planned.besides;
        }
    }
    if (collision == CollisionPolicy::KeepNames) collision = CollisionPolicy::RenameBoth; // the names are chosen
    auto plan = std::make_shared<const TransferPlan>(std::move(*d->ready));
    d->ready.reset();
    d->readyId = 0; // one confirmation per plan
    d->startBatch(items, destination, mode, collision, std::move(plan));
    return true;
}

// Nothing was touched. Back to the confirmation once, which now says that this can't be recorded.
void CopyMoveService::Private::offerAgain(quint64 batchId, const TransferPlan& plan, const QString& reason) {
    if (planningId || readyId) { // something newer was asked for meanwhile, so this one is over
        const QString why = QStringLiteral("NotRecorded: ") + mutation_journal::unrecordedText(reason);
        for (const PlannedItem& planned : plan.items) emit q->itemFinished(planned.item.source, QString(), false, why);
        emit q->batchFinished(batchId, 0, int(plan.items.size()));
        return;
    }
    const quint64 before = plan.summary.value(QStringLiteral("id")).toULongLong();
    ready = plan;
    readyId = ++nextPlanId;
    ready->summary.insert(QStringLiteral("id"), readyId);
    ready->summary.insert(QStringLiteral("replaces"), before);
    mutation_journal::markUnrecorded(ready->summary, reason);
    const QVariantMap summary = ready->summary; // a receiver may withdraw the plan while the next one still reads this
    emit q->transferPlanReady(readyId, summary);
}

quint64 CopyMoveService::Private::startBatch(const QList<BatchItem>& items, const QString& destinationDirectory, TransferMode mode, CollisionPolicy collision,
                                             std::shared_ptr<const TransferPlan> plan) {
    const quint64 batchId = nextBatchId++;
    active.store(true);
    paused.store(false);
    cancelled.store(false);
    emit q->activeChanged();
    emit q->pausedChanged();

    batchPool->start([state = this, self = owner, batchId, items, destinationDirectory, batchMode = mode, collision, plan = std::move(plan)]() {
        TransferMode mode = batchMode; // of the item that runs: a sidecar that another file still needs is copied in a move, and recorded so
        // 1. Collect statistics (items and total bytes)
        int totalItemsCount = 0;
        qint64 totalBytesCount = 0;
        quint64 sourcePathBytes = 0;
        QHash<QString, qsizetype> longestInside; // for each item: how much longer than its own the longest path in it is
        for (const auto& item : items) {
            if (item.snapshot && name_guard::ambiguous({item.source})) {
                ++totalItemsCount;
                totalBytesCount += qint64(item.snapshot->bytes);
                sourcePathBytes += mutation_journal::pathBytes(item.source);
                continue;
            }
            std::vector<copy_safety::FileIdentity> entered;
            qsizetype& longest = longestInside[item.source];
            collectStats(item.source, mode == TransferMode::Move, totalItemsCount, totalBytesCount, sourcePathBytes, 0, longest, entered, state->cancelled);
        }

        state->resetProgress(totalItemsCount, totalBytesCount);
        QMetaObject::invokeMethod(&state->relay, [self]() {
            if (self) emit self->progressChanged();
        }, Qt::QueuedConnection);

        // Every copy, move and new folder is recorded in the operation journal before it starts. An Overwrite, which no confirmation
        // offers yet, isn't.
        using mutation_journal::Recording;
        Recording recording;
        if (collision != CollisionPolicy::Overwrite) {
            journal::OperationHeader header;
            header.kind = mode == TransferMode::Move ? journal::Kind::Move : journal::Kind::Copy;
            header.destination = clean(destinationDirectory);
            if (plan) header.scope = plan->summary.value(QStringLiteral("scope")).toString();
            header.itemCount = quint32((std::max)(totalItemsCount, 1));
            // Each item names its source, its target and a temporary beside the target.
            header.totalPathBytes = 2 * sourcePathBytes + quint64(header.itemCount) * (2 * mutation_journal::pathBytes(destinationDirectory) + 32);
            const bool mayRunUnrecorded = !plan || plan->summary.value(QStringLiteral("unrecorded")).toBool();
            if (recording.begin(header) == Recording::Begin::Failed && !mayRunUnrecorded) {
                state->active.store(false);
                state->paused.store(false);
                QMetaObject::invokeMethod(&state->relay, [self, batchId, plan, why = recording.why()]() {
                    if (!self) return;
                    emit self->activeChanged();
                    emit self->pausedChanged();
                    if (self->d->cancelled.load()) { // that is an answer too, so nothing is offered. It ends like any other that was cancelled
                        emit self->progressChanged();
                        emit self->batchFinished(batchId, 0, 0);
                        return;
                    }
                    self->d->offerAgain(batchId, *plan, why);
                }, Qt::QueuedConnection);
                return;
            }
        }
        QSet<QString> copies; // the sidecars that a move copies, because another file still needs them
        for (const auto& item : items) if (item.copy) copies.insert(item.source);
        struct Entry { Recording::Item item; QString target, partial; journal::TargetSnapshot source; journal::Kind kind; };
        QHash<QString, Entry> ahead;  // recorded and not started yet, by source
        QString stopWhy;              // once set, nothing more runs, and this is the reason: an item couldn't be recorded, or a move wasn't confirmed
        const QString notRecorded = QStringLiteral("NotRecorded: ") + mutation_journal::stoppedText();
        const QString cannotConfirm = QStringLiteral("CannotConfirm: this drive can't confirm that a file is saved, so nothing is moved to it. Source preserved.");
        bool unconfirmed = false; // something was copied, and nobody could say whether it is saved
        bool afterError = false;  // the drive reported an error, now or for that folder before
        // One small notice for the whole batch, sent with the first copy that it is about, and once more when an error of the drive comes later.
        auto notice = [&unconfirmed, &afterError, told = 0]() mutable {
            const int now = !unconfirmed ? 0 : afterError ? 2 : 1;
            if (now <= std::exchange(told, (std::max)(told, now))) return QString();
            return afterError ? QStringLiteral("SavedUnconfirmed: FolderNotSaved: copied, but the drive reported an error for the folder.")
                              : QStringLiteral("SavedUnconfirmed: copied, but it could not be confirmed that it is saved.");
        };
        // What the drive says about something new. A copy counts as finished when it reported no error; a move removes its original, so the
        // drive has to confirm it. When it never can, the rest isn't tried either: each file would be copied only to be removed again.
        // When only this one couldn't be checked, the next one may be confirmed.
        const auto isSaved = [&stopWhy, &unconfirmed, &afterError, &cannotConfirm, &mode](copy_safety::Saved answer) {
            if (mode == TransferMode::Move) {
                if (answer == copy_safety::Saved::CannotTell && stopWhy.isEmpty()) stopWhy = cannotConfirm;
                return answer == copy_safety::Saved::Yes;
            }
            unconfirmed |= answer == copy_safety::Saved::CannotTell || answer == copy_safety::Saved::NotAsked;
            afterError |= answer == copy_safety::Saved::No;
            return answer != copy_safety::Saved::No;
        };
        const QString notConfirmed = QStringLiteral("NotConfirmed: it could not be checked whether the copy is saved. Source preserved.");
        const auto whyNotSaved = [&cannotConfirm, &notConfirmed](copy_safety::Saved answer) {
            return answer == copy_safety::Saved::CannotTell ? cannotConfirm
                 : answer == copy_safety::Saved::NotAsked ? notConfirmed : kNotSaved;
        };
        // Confirms the names in `folder`. When the drive reports an error for a folder, or did so before, the rest of a move isn't tried.
        const auto folderSaved = [&stopWhy, &afterError, &mode](const QString& folder, bool lastCopy = false) {
            const auto answer = copy_safety::syncFolder(folder, mode == TransferMode::Copy || lastCopy);
            afterError |= answer == copy_safety::Saved::NotAsked && copy_safety::isInUnsavedFolder(folder);
            if (mode == TransferMode::Move && answer == copy_safety::Saved::No && stopWhy.isEmpty()) stopWhy = kFolderNotSaved;
            return answer;
        };
        // A move confirms the destination folder's own name too, with the first thing that it puts there. The folder above isn't ours, and
        // may be one that we aren't allowed to open. Any other reason why it couldn't be asked about ends the move, like an error. For each
        // thing after that, it looks whether an error was reported meanwhile. `name` is the answer for the new thing in `folder`.
        auto destinationSaved = [&, aboveAsked = false](copy_safety::Saved name, const QString& folder) mutable {
            if (mode != TransferMode::Move || name != copy_safety::Saved::Yes) return name;
            if (const QString above = aboveAsked ? QString() : folderAbove(destinationDirectory); !above.isEmpty() && isSameVolume(clean(destinationDirectory), above)) {
                const auto answer = folderSaved(above);
                if (answer == copy_safety::Saved::No) return answer;
                if (answer == copy_safety::Saved::NotAsked && !mayNotOpen(above)) {
                    if (stopWhy.isEmpty()) stopWhy = kFolderNotChecked;
                    return answer;
                }
            }
            aboveAsked = true;
            if (!copy_safety::isInUnsavedFolder(folder)) return name;
            if (stopWhy.isEmpty()) stopWhy = kFolderNotSaved;
            return copy_safety::Saved::No;
        };
        const auto intentFor = [&](const QString& source, const QString& target, journal::Kind kind, const QString& partial) {
            journal::ItemIntent intent;
            intent.kind = kind;
            intent.target = target;
            intent.partialPath = partial;
            if (kind == journal::Kind::CreateFolder) {
                intent.source.path = target;
                intent.source.kind = TargetKind::Folder;
                return intent;
            }
            std::error_code error;
            if (const auto now = glancelot::detail::readTarget(assets::detail::nativePath(source), error)) intent.source = mutation_journal::snapshotOf(*now);
            intent.source.path = source;
            return intent;
        };
        const auto recordItems = [&](const QStringList& sources, std::vector<journal::ItemIntent> intents) {
            std::vector<Recording::Item> recorded;
            if (!recording.plan(intents, recorded)) { stopWhy = notRecorded; return false; }
            for (qsizetype i = 0; i < sources.size(); ++i) ahead.insert(sources[i], {recorded[std::size_t(i)], intents[std::size_t(i)].target, intents[std::size_t(i)].partialPath, intents[std::size_t(i)].source, intents[std::size_t(i)].kind});
            return true;
        };
        // Records the files from `from` on together, up to the next folder, whose contents are recorded when its turn comes. Returns
        // the first index it didn't look at. What it leaves out, because it isn't a file or its name is taken, is recorded by
        // itself if it does run.
        const auto recordAhead = [&](qsizetype from, qsizetype count, const std::function<std::pair<QString, QString>(qsizetype)>& at) {
            if (!recording.on() || !stopWhy.isEmpty() || state->cancelled.load()) return from + 1;
            QStringList sources;
            std::vector<journal::ItemIntent> intents;
            qsizetype index = from;
            for (; index < count && index - from < qsizetype(journal::kMaxIntentBatch); ++index) {
                const auto [source, target] = at(index);
                if (name_guard::ambiguous({source, target})) continue; // such a target would have the journal refuse all of them, so this one is recorded when its turn comes, or refused
                const QFileInfo info(source);
                if (copy_safety::entersFolder(info)) { if (index == from) ++index; break; }
                if ((!info.isFile() && !copy_safety::isShortcut(info)) || ahead.contains(source) || sources.contains(source)
                    || copy_safety::presenceOf(target) != copy_safety::Presence::Gone) continue;
                sources << source;
                intents.push_back(intentFor(source, target, batchMode == TransferMode::Move && !copies.contains(source) ? journal::Kind::Move : journal::Kind::Copy, copy_safety::temporaryPathFor(target)));
            }
            if (!intents.empty()) recordItems(sources, std::move(intents));
            return index;
        };

        const auto identityAt = [](const QString& path) {
            std::error_code error;
            const auto now = glancelot::detail::readTarget(assets::detail::nativePath(path), error);
            return now ? now->identity : FileIdentity{};
        };

        int successfulCount = 0;
        int failedCount = 0;
        QStringList mutatedSources;
        QStringList mutatedDestinations;
        QSet<QString> targetFolders; // cleared of crash leftovers afterwards (COPY-SAFETY-01)
        QString recordedFolder; // the source folder looked at last, so that it isn't opened again for every file in it
        copy_safety::FileState recordedState;
        QString copiedInstead; // why the item that runs is copied, when the confirmation said that it moves
        bool originalStays = false; // a file was moved, and its original is still there
        QString plannedName; // the confirmed name of the top-level item about to start
        std::optional<MutationTarget> plannedFile; // and what it was
        const QString insideItself = QStringLiteral("InsideItself: a folder can't be copied or moved into itself.");
        std::vector<copy_safety::FileIdentity> entered; // the source folders on the way to the current item, outermost first
        std::optional<copy_safety::FileIdentity> createdRoot; // the folder the current top-level folder is copied into
        copy_safety::FlushStep step(copy_safety::firstFlushBytes); // how much is written between two flushes; follows the drive, from file to file
        constexpr qint64 ChunkSize = 64 * 1024;
        const auto buffer = std::make_unique<char[]>(ChunkSize); // not on the stack, which processItem's recursion shares

        const auto waitWhilePaused = [&] {
            while (state->paused.load() && !state->cancelled.load()) QThread::msleep(50);
        };
        // Helper: recursive copy/move
        std::function<bool(const QString&, const QString&)> processItem;
        processItem = [&](const QString& src, const QString& dstDir) -> bool {
            if (state->cancelled.load() || !stopWhy.isEmpty()) return false;

            waitWhilePaused();
            if (state->cancelled.load()) return false;

            QFileInfo srcInfo(src);
            // A planned item runs under the name its confirmation showed, or not at all; anything else resolves its name here.
            const bool planned = !plannedName.isEmpty();
            const QString targetName = planned ? std::exchange(plannedName, QString()) : srcInfo.fileName();
            const auto confirmed = std::exchange(plannedFile, std::nullopt);
            QString destPath = clean(QDir(dstDir).filePath(targetName));
            // This item in the operation journal. Its outcome is recorded before anything it left behind is cleaned up.
            std::optional<Entry> entry;
            if (ahead.contains(src)) entry = ahead.take(src);
            const auto settle = [&](journal::Outcome outcome, const QString& message = {}, const FileIdentity& result = {}, journal::UndoCapability undo = journal::UndoCapability::None) {
                if (!entry) return;
                recording.outcome(entry->item, {0, outcome, result, {}, {}, std::uint32_t(undo), message});
                entry.reset();
            };
            // Records that it is about to go to destPath, unless that is recorded already. False: it must not run. `copied` is the source as it
            // was first looked at. The record of a copy names that file, whatever has its name by now.
            const auto claim = [&](journal::Kind kind, const QString& partial = {}, const journal::TargetSnapshot* copied = nullptr) {
                const auto names = [](const journal::TargetSnapshot& a, const journal::TargetSnapshot& b) {
                    return a.kind == b.kind && a.link == b.link && a.identity == b.identity && a.bytes == b.bytes && a.modified == b.modified;
                };
                if (!recording.on() || (entry && entry->target == destPath && entry->kind == kind && (!copied || names(entry->source, *copied)))) return true;
                // The new intent is on the disk before the old one is closed: a finished copy under its temporary name always has an
                // open record, since it may be the only one left.
                journal::ItemIntent intent = intentFor(src, destPath, kind, kind == journal::Kind::CreateFolder || !partial.isEmpty() ? partial : copy_safety::temporaryPathFor(destPath));
                if (copied) intent.source = *copied;
                if (!recordItems({src}, {std::move(intent)})) return false;
                const Entry next = ahead.take(src);
                settle(journal::Outcome::Collision, entry && entry->target == destPath ? QStringLiteral("it goes on with another record") : QStringLiteral("it goes on under another name"));
                entry = next;
                return true;
            };
            const journal::Kind transferKind = mode == TransferMode::Move ? journal::Kind::Move : journal::Kind::Copy;
            const auto outcomeOf = [&](const QString& message) {
                const auto is = [&](const char* code) { return message.startsWith(QLatin1String(code)); };
                return is("Cancelled") || is("NotRecorded") || is("FolderNotSaved") ? journal::Outcome::Cancelled : is("Changed") ? journal::Outcome::Changed
                    : is("InUse") ? journal::Outcome::InUse : is("DestinationChanged") ? journal::Outcome::Collision : is("Missing") ? journal::Outcome::Missing
                    : is("Cannot open source") ? copy_safety::whyNot(src, false) : journal::Outcome::Failed;
            };
            const auto fail = [&](const QString& message) {
                if (entry) settle(outcomeOf(message), message);
                ++failedCount;
                QMetaObject::invokeMethod(&state->relay, [self, src, destPath, message]() {
                    if (self) emit self->itemFinished(src, destPath, false, message);
                }, Qt::QueuedConnection);
                return false;
            };
            // A confirmed copy out of a folder whose name ends in a dot or a space. Qt would describe the neighbour's file, so
            // `srcInfo` isn't asked about it: isPlanned proves the file instead.
            const bool proven = mode == TransferMode::Copy && collision != CollisionPolicy::Overwrite && confirmed && name_guard::ambiguous({src}) && !name_guard::ambiguous({destPath});
            if (!proven && name_guard::ambiguous({src, destPath})) return fail(QStringLiteral("UnsupportedPath: ") + name_guard::text());
            // Nothing is moved into a folder that the drive reported an error for, or below one. Items for another folder go on.
            if (mode == TransferMode::Move && copy_safety::isInUnsavedFolder(dstDir)) {
                state->completedItems.fetch_add(1);
                return fail(kFolderNotSaved);
            }
            const auto skip = [&] {
                settle(journal::Outcome::Skipped);
                state->completedItems.fetch_add(1);
                QMetaObject::invokeMethod(&state->relay, [self]() { if (self) emit self->progressChanged(); }, Qt::QueuedConnection);
                return true;
            };
            // A move never takes files out of a linked folder: a link that couldn't be renamed stays where it is. In a folder
            // being moved that isn't a failure of the folder, which then stays, with its warning, because the link is in it.
            // A copy doesn't follow a link inside a folder either, and the folder is copied without it. Only a link that was picked itself is.
            // What can't be told counts as a link.
            using copy_safety::Leads;
            const auto whyKept = [&](Leads leads) {
                return leads == Leads::Unknown ? QStringLiteral("LinkUnknown: it couldn't be checked whether this folder is a link.")
                     : mode == TransferMode::Move ? QStringLiteral("LinkKept: a link to a folder is not moved file by file.")
                                                  : QStringLiteral("LinkKept: a link inside a copied folder is not followed.");
            };
            const auto keepLink = [&](Leads leads = Leads::Elsewhere) {
                fail(whyKept(leads));
                return !entered.empty();
            };
            // The original, or what it links to, couldn't be reached or read. That says nothing about whether it is still there.
            const QString unreadable = QStringLiteral("Unreadable: it couldn't be checked.");
            const QString anotherFile = QStringLiteral("Changed: it isn't the file you confirmed.");
            // Right before a rename, after the journal was written: what has the name must still be what the confirmation named.
            // Empty: it is.
            const auto whyNotConfirmed = [&] {
                const auto now = confirmed ? assets::detail::compareToSnapshot(*confirmed) : assets::detail::SnapshotState::Same;
                return now == assets::detail::SnapshotState::Same ? QString() : now == assets::detail::SnapshotState::Changed ? anotherFile
                    : now == assets::detail::SnapshotState::Missing ? QStringLiteral("Missing: it no longer exists.") : unreadable;
            };
            const QString notComparable = QStringLiteral("Unreadable: it couldn't be compared with its copy."); // whichever of the two it was
            const QString brokenLink = QStringLiteral("BrokenLink: what this link points to no longer exists.");
            const auto linkIsBroken = [&] {
                const QString pointsTo = srcInfo.isJunction() ? srcInfo.junctionTarget() : srcInfo.symLinkTarget();
                return !pointsTo.isEmpty() && copy_safety::presenceOf(pointsTo) == copy_safety::Presence::Gone;
            };
            if (!proven && !srcInfo.exists() && !copy_safety::isShortcut(srcInfo)) {
                if (srcInfo.isSymLink() || srcInfo.isJunction()) return fail(linkIsBroken() ? brokenLink : unreadable);
                return fail(copy_safety::presenceOf(src) == copy_safety::Presence::Gone ? QStringLiteral("Missing: it no longer exists.") : unreadable);
            }
            // Said before anything is written: no command could delete, move or rename it there again. Nor what is in it, which the move of a
            // whole folder in one step wouldn't look at. What an Overwrite replaces has such a path already.
            const auto whyTooLong = [&]() -> QString {
                if (collision == CollisionPolicy::Overwrite && targetPresence(destPath) == copy_safety::Presence::Present) return {};
                if (tooLongForTarget(destPath.size())) return kTargetTooLong;
                if (entered.empty() && tooLongForTarget(destPath.size() + longestInside.value(src))) return QStringLiteral("TargetInsideTooLong: the path of something in it would be too long there.");
                return {};
            };
            const QString destinationChanged = QStringLiteral("DestinationChanged: skipped because the destination changed after you confirmed.");
            const QString sourceChanged = mode == TransferMode::Move ? QStringLiteral("Changed: it changed while it was being moved, so it was left in place.")
                                                                     : QStringLiteral("Changed: it changed while it was being copied, so it was not copied.");
            const QString changedCopyLeft = QStringLiteral("ChangedCopyLeft: it changed while it was being moved, so it was left in place. An older copy may be in the destination."); // only after an Overwrite
            // Nothing was removed: the copy couldn't be read, or isn't the one that was made, or it may be the only one left.
            const QString copyUnconfirmed = QStringLiteral("CopyUnconfirmed: the copy could not be confirmed. Source and copy were not removed.");

            if (mode == TransferMode::Copy && !entered.empty() && copy_safety::isFolderLink(srcInfo)) return keepLink();

            // Collision check
            if (planned) {
                const auto taken = collision == CollisionPolicy::Overwrite ? copy_safety::Presence::Gone : copy_safety::presenceOf(destPath);
                if (taken == copy_safety::Presence::Present) return fail(destinationChanged);
                if (taken == copy_safety::Presence::Unknown) return fail(kCannotWrite);
            } else {
                QString failure;
                const QString resolved = resolveCollision(destPath, collision, failure);
                if (!failure.isEmpty()) return fail(failure);
                if (resolved.isEmpty()) return skip(); // Policy was Skip
                destPath = resolved;
            }
            if (const QString why = whyTooLong(); !why.isEmpty()) return fail(why);

            state->updateStatus(targetName, QStringLiteral("%1 %2...").arg(mode == TransferMode::Move ? QStringLiteral("Moving") : QStringLiteral("Copying"), targetName));
            QMetaObject::invokeMethod(&state->relay, [self, src, destPath]() {
                if (self) emit self->itemStarted(src, destPath);
            }, Qt::QueuedConnection);

            // 1. Directory processing
            if (!proven && copy_safety::entersFolder(srcInfo)) {
                // The check before the item started refuses this. If an alias it can't see got past it, never go into the
                // folder being made, or the copy would copy itself without end.
                const auto sourceId = copy_safety::identify(src);
                if (entered.empty()) createdRoot.reset();
                else if (createdRoot && copy_safety::compareIdentities(sourceId, *createdRoot) == copy_safety::FileIdentityMatch::Same) {
                    return fail(insideItself);
                }
                // An existing destination folder that is the source folder through an alias (subst letter,
                // junction, mount): merging it into itself would copy files onto themselves and remove the
                // source's empty subfolders (COPY-SAFETY-01).
                const bool nameIsFree = targetPresence(destPath) == copy_safety::Presence::Gone;
                if (!nameIsFree) {
                    const auto match = copy_safety::compareFileIdentity(src, destPath);
                    if (match != copy_safety::FileIdentityMatch::Different) {
                        const QString refusal = match == copy_safety::FileIdentityMatch::Same
                            ? QStringLiteral("Source and destination are the same folder.")
                            : QStringLiteral("Could not confirm that source and destination are different folders.");
                        ++failedCount;
                        QMetaObject::invokeMethod(&state->relay, [self, src, destPath, refusal]() {
                            if (self) emit self->itemFinished(src, destPath, false, refusal);
                        }, Qt::QueuedConnection);
                        return false;
                    }
                }
                // A folder that a server marked as being elsewhere is never moved, not even its name: others reach it by that.
                if (mode == TransferMode::Move && copy_safety::whereItLeads(srcInfo) == Leads::ToServer) return keepLink();
                const bool sameVol = isSameVolume(src, dstDir);
                if (mode == TransferMode::Move && sameVol && nameIsFree) {
                    // Fast atomic directory rename on same volume
                    if (!claim(journal::Kind::Move)) return fail(notRecorded);
                    if (const QString why = whyNotConfirmed(); !why.isEmpty()) return fail(why);
                    if (copy_safety::renameNoReplace(src, destPath)) {
                        settle(journal::Outcome::Done, {}, identityAt(destPath), journal::UndoCapability::ReverseMove);
                        state->completedItems.fetch_add(1);
                        mutatedSources.append(src);
                        mutatedDestinations.append(destPath);
                        ++successfulCount;
                        QMetaObject::invokeMethod(&state->relay, [self, src, destPath]() {
                            if (self) emit self->itemFinished(src, destPath, true, QString());
                        }, Qt::QueuedConnection);
                        return true;
                    }
                    settle(journal::Outcome::Skipped, QStringLiteral("its files are moved one by one"));
                }

                if (const Leads leads = mode == TransferMode::Move ? copy_safety::whereItLeads(srcInfo) : Leads::Nowhere; leads != Leads::Nowhere) return keepLink(leads);
                if (alreadyEntered(entered, sourceId)) return fail(QStringLiteral("Loop: this link leads back to a folder it is in."));
                if (entered.size() >= std::size_t(kMaxFolderDepth)) return fail(QStringLiteral("TooDeep: its folders are nested too deeply."));

                const copy_safety::Recorded sourceFolder = copy_safety::record(src, true);
                // Listed before anything is created or removed: a folder that can't be read, or only partly, is a failure.
                std::error_code listError;
                const auto entries = copy_safety::listFolder(src, listError);
                if (!entries) {
                    if (srcInfo.isJunction() && linkIsBroken()) return fail(brokenLink);
                    const auto now = copy_safety::conditionOf(src, sourceFolder);
                    const bool there = now == copy_safety::Condition::Unchanged || now == copy_safety::Condition::Changed;
                    return fail(there ? QStringLiteral("Cannot open source folder.") : unreadable);
                }
                // A move removes what it listed, so it looks at the folder again first, and before each thing in it: the folder must still
                // be the same one, and no link. Empty: it is.
                Leads leadsNow = Leads::Nowhere;
                const auto whyAnother = [&]() -> QString {
                    leadsNow = copy_safety::whereItLeads(QFileInfo(src));
                    if (leadsNow != Leads::Nowhere) return whyKept(leadsNow);
                    const auto now = copy_safety::conditionOf(src, sourceFolder);
                    if (now == copy_safety::Condition::Unchanged) return {};
                    if (now == copy_safety::Condition::Gone) return QStringLiteral("Missing: it no longer exists.");
                    return now == copy_safety::Condition::Unknown || !sourceFolder.item.known ? unreadable : sourceChanged;
                };
                if (mode == TransferMode::Move)
                    if (const QString why = whyAnother(); !why.isEmpty()) return leadsNow == Leads::Nowhere ? fail(why) : keepLink(leadsNow);

                // Create the destination folder. Like a file, it is created new or not at all, so a folder that took the
                // name since the check above is never merged into; only Overwrite merges.
                // A confirmed destination was there; if it no longer is, its drive may be gone, so it isn't made again.
                if (entered.empty() && !planned) makeFolder(dstDir);
                bool folderReady = false, created = false;
                for (int attempt = 0; attempt < 3; ++attempt) {
                    if (!claim(journal::Kind::CreateFolder)) return fail(notRecorded);
                    folderReady = created = copy_safety::createNewFolder(destPath);
                    if (folderReady || copy_safety::presenceOf(destPath) != copy_safety::Presence::Present) break;
                    if (planned) return fail(destinationChanged);
                    if (collision == CollisionPolicy::Overwrite) { folderReady = QFileInfo(destPath).isDir(); break; }
                    QString failure;
                    const QString next = resolveCollision(destPath, collision, failure);
                    if (!failure.isEmpty()) return fail(failure);
                    if (next.isEmpty()) return skip();
                    destPath = next;
                    if (const QString why = whyTooLong(); !why.isEmpty()) return fail(why); // the number made it longer
                }
                if (!folderReady) return fail(QStringLiteral("Could not create destination folder."));
                // Takes our own folder back while it is empty: rmdir takes no other. One that was there before stays.
                const auto removeNewFolder = [&] { return created && QDir().rmdir(destPath); };
                // What is copied into it is only as safe as the folder's own name.
                const QString parent = QFileInfo(destPath).absolutePath();
                if (const auto saved = destinationSaved(folderSaved(parent), parent); !isSaved(saved)) {
                    settle(journal::Outcome::Failed, whyNotSaved(saved)); // before the folder goes, as for a file
                    removeNewFolder();
                    return fail(whyNotSaved(saved));
                }
                settle(journal::Outcome::Done, {}, identityAt(destPath));
                if (entered.empty()) createdRoot = copy_safety::identify(destPath);

                bool allChildrenOk = true;
                QString another; // why the rest of this folder stays
                entered.push_back(sourceId);
                const auto child = [&](qsizetype i) { return std::pair(entries->at(i), clean(QDir(destPath).filePath(QFileInfo(entries->at(i)).fileName()))); };
                for (qsizetype i = 0, recordedTo = 0; i < entries->size(); ++i) {
                    if (i >= recordedTo) recordedTo = recordAhead(i, entries->size(), child);
                    waitWhilePaused(); // before the look, which would be an old one otherwise
                    if (mode == TransferMode::Move && !state->cancelled.load() && stopWhy.isEmpty()) another = whyAnother();
                    if (!another.isEmpty()) {
                        allChildrenOk = false;
                        break;
                    }
                    if (!processItem(entries->at(i), destPath)) {
                        allChildrenOk = false;
                    }
                }
                entered.pop_back();

                QString warning;
                if (mode == TransferMode::Move && allChildrenOk) {
                    // Remove the source folder after a verified move. rmdir takes only an empty one.
                    using copy_safety::Condition;
                    Condition original = copy_safety::conditionOf(src, sourceFolder);
                    if (original == Condition::Unchanged) original = QDir().rmdir(src) ? Condition::Gone : copy_safety::conditionOf(src, sourceFolder);
                    // Everything listed was moved, but the folder still holds something, or couldn't be removed.
                    if (original == Condition::Unchanged) warning = QStringLiteral("SourceKept: the original folder could not be removed.");
                    // Unreachable, or another folder has its name.
                    else if (original != Condition::Gone) warning = QStringLiteral("SourceUnknown: the original folder could not be checked.");
                }

                state->completedItems.fetch_add(1);
                // Nothing of it was moved, because the drive or the journal stopped it: no empty folder stays behind.
                // Without a stopWhy, this folder may still be one that nothing is moved into.
                const QString why = mode == TransferMode::Move && !allChildrenOk && stopWhy.isEmpty() && copy_safety::isInUnsavedFolder(destPath) ? kFolderNotSaved : stopWhy;
                const bool stopped = !allChildrenOk && !state->cancelled.load() && (why == cannotConfirm || why == kFolderNotSaved || why == kFolderNotChecked || why == notRecorded);
                if (!another.isEmpty() && removeNewFolder()) return fail(another); // nothing of it was moved
                if (stopped && removeNewFolder()) return fail(why == kFolderNotSaved ? kNotSaved : why == kFolderNotChecked ? notConfirmed : why == notRecorded ? notRecorded : cannotConfirm);
                mutatedSources.append(src);
                mutatedDestinations.append(destPath);
                // A child failed, or Cancel stopped the rest: never a clean success, for a copy or a move (N-7).
                // When something stopped the rest, the files in here that didn't run are not reported one by one, so this says why.
                const QString stop = another.isEmpty() && stopped ? why : another;
                if (!allChildrenOk) return fail(QStringLiteral("Incomplete: %1not everything in this folder was transferred.").arg(stop.isEmpty() ? QString() : stop.section(QLatin1Char(' '), 0, 0) + QLatin1Char(' ')));
                ++successfulCount;
                QMetaObject::invokeMethod(&state->relay, [self, src, destPath, message = warning.isEmpty() ? notice() : warning]() {
                    if (self) emit self->itemFinished(src, destPath, true, message);
                }, Qt::QueuedConnection);
                return true;
            }

            // 2. Regular File processing
            // Overwrite never writes into the existing target: it copies into a temporary beside it and replaces
            // the target atomically only after a complete, synced and verified copy (COPY-SAFETY-01).
            const bool replaceTarget = collision == CollisionPolicy::Overwrite;
            if (replaceTarget) {
                const QString refusal = overwriteRefusal(srcInfo, destPath);
                if (!refusal.isEmpty()) {
                    ++failedCount;
                    QMetaObject::invokeMethod(&state->relay, [self, src, destPath, refusal]() {
                        if (self) emit self->itemFinished(src, destPath, false, refusal);
                    }, Qt::QueuedConnection);
                    return false;
                }
            }

            const bool sameVol = isSameVolume(src, dstDir);
            if (mode == TransferMode::Move && sameVol && (replaceTarget || targetPresence(destPath) == copy_safety::Presence::Gone)) {
                // Fast atomic rename on same volume (under Overwrite it replaces the target in one step)
                if (!claim(transferKind)) return fail(notRecorded);
                if (const QString why = replaceTarget ? QString() : whyNotConfirmed(); !why.isEmpty()) return fail(why);
                QString replaceError;
                bool originalDisplaced = false;
                const bool renamed = replaceTarget
                    ? copy_safety::replaceFileAtomically(src, destPath, &replaceError, &originalDisplaced)
                    : copy_safety::renameNoReplace(src, destPath); // on failure, the copy below decides
                if (originalDisplaced) {
                    // Windows left the original under its backup name and could not move it back: stop here
                    // rather than write a new file at the target's name.
                    ++failedCount;
                    const QString message = QStringLiteral("Could not replace the destination file (%1).").arg(replaceError);
                    QMetaObject::invokeMethod(&state->relay, [self, src, destPath, message]() {
                        if (self) emit self->itemFinished(src, destPath, false, message);
                    }, Qt::QueuedConnection);
                    return false;
                }
                if (renamed) {
                    settle(journal::Outcome::Done, {}, identityAt(destPath), journal::UndoCapability::ReverseMove);
                    state->completedItems.fetch_add(1);
                    state->transferredBytes.fetch_add(copy_safety::sizeOf(srcInfo));
                    mutatedSources.append(src);
                    mutatedDestinations.append(destPath);
                    ++successfulCount;
                    QMetaObject::invokeMethod(&state->relay, [self, src, destPath]() {
                        if (self) emit self->itemFinished(src, destPath, true, QString());
                    }, Qt::QueuedConnection);
                    return true;
                }
            }

            if (mode == TransferMode::Move && copy_safety::isFolderLink(srcInfo)) return keepLink(); // a symbolic link

            // Chunked copy (works across volumes and for Copy mode)
#ifndef Q_OS_WIN
            // Opening a pipe would wait for a writer that may never come.
            if (!srcInfo.isFile()) return fail(QStringLiteral("Cannot open source file."));
#endif
            // Before the first read; a move compares it at the end. Without it nothing could be checked, so nothing is made.
            // The file first and then its folder, as in record(), so that whatever happens after the first look is noticed.
            const copy_safety::FileState firstLook = copy_safety::stateOf(src);
            const QString sourceFolder = srcInfo.absolutePath();
            if (!recordedState.known || recordedFolder != sourceFolder) {
                recordedFolder = sourceFolder;
                recordedState = copy_safety::stateOf(sourceFolder);
            }
            const copy_safety::Recorded before{firstLook, recordedState, false};
            const copy_safety::FileState& sourceState = before.item;
            if (!sourceState.known) return fail(unreadable);
            if (!replaceTarget && confirmed && !isConfirmed(sourceState, *confirmed)) return fail(anotherFile); // from here on, `before` proves it
            std::error_code unseen;
            const auto seen = glancelot::detail::readTarget(assets::detail::nativePath(src), unseen); // with its creation time
            const auto original = [&] { return copy_safety::originalAt(src, before, seen); };
            using copy_safety::Original;
            // A move from a drive without a change time holds its source from before the first read until it is removed, where that can be
            // had. Then nobody can have changed it, and it isn't read again.
            const bool noChangeTime = mode == TransferMode::Move && !copy_safety::keepsChangeTime(src, sourceState);
            QFile srcFile(src);
            const bool held = noChangeTime && copy_safety::openHeld(srcFile, src);
            copy_safety::Rest rest;
            const auto untouched = [&] { // and still the file that has the name, by its number
                if (!held) return false;
                rest.ends();
                return !rest.tooLong() && sourceState.file != 0 && copy_safety::stateOf(srcFile, src) == sourceState;
            };
            if (!held && !(proven ? glancelot::detail::openSharedRead(srcFile, src) : srcFile.open(QIODevice::ReadOnly))) {
                const auto now = original();
                return fail(now == Original::Gone || now == Original::Unknown ? unreadable : QStringLiteral("Cannot open source file."));
            }

            if (proven && !isPlanned(srcFile, *confirmed, sourceState)) return fail(anotherFile);

            const copy_safety::FileState opened = copy_safety::stateOf(srcFile, src); // a copy compares it after the last read
            const QDateTime modified = srcFile.fileTime(QFileDevice::FileModificationTime);
            // For the record. When it isn't sure that `seen` is what is being read, as for a link, only the path: recovery then keeps the copy.
            journal::TargetSnapshot copied;
            if (seen && seen->identity == glancelot::FileIdentity{sourceState.volume, sourceState.file} && opened.sameItem(sourceState)) copied = mutation_journal::snapshotOf(*seen);
            copied.path = src;

            // Copied into a temporary beside the target, so that nothing unfinished ever has the target's name, not even after a
            // crash. A name taken since the check above (a file, a folder, a link whether or not it resolves) is never written
            // to (F-007): an unplanned item looks for the next free name; a planned one runs under its confirmed name or not at
            // all. Looked at now, so that a long copy isn't made for nothing, and again when the finished copy takes the name.
            enum class NextName { Found, Skip, Failed };
            QString nameFailure;
            const auto nextName = [&] {
                nameFailure.clear();
                if (planned) { nameFailure = destinationChanged; return NextName::Failed; }
                const QString next = resolveCollision(destPath, collision, nameFailure);
                if (!nameFailure.isEmpty()) return NextName::Failed;
                if (next.isEmpty()) return NextName::Skip;
                destPath = next;
                nameFailure = whyTooLong();
                return nameFailure.isEmpty() ? NextName::Found : NextName::Failed;
            };
            if (!replaceTarget) {
                for (int attempt = 0; attempt < 3; ++attempt) {
                    copy_safety::injectFault(copy_safety::FaultPoint::BeforeOpen, destPath, 0);
                    if (!copy_safety::isTaken(destPath)) break;
                    const NextName next = nextName();
                    if (next == NextName::Failed) return fail(nameFailure);
                    if (next == NextName::Skip) return skip();
                }
            }
            const QString targetDir = QFileInfo(destPath).absolutePath();
            targetFolders.insert(targetDir);
            if (!claim(transferKind, {}, &copied)) return fail(notRecorded);
            const auto temporary = std::make_unique<copy_safety::TemporaryCopy>(destPath, entry ? entry->partial : QString());
            if (!temporary->isOpen()) return fail(kCannotWrite);
            QFile* const destFile = &temporary->file();
            const QString writePath = replaceTarget ? temporary->path() : destPath; // as faults are injected

            // Set when the copy was given up on the way because of what the drive said.
            std::optional<copy_safety::Saved> gaveUp;
            bool copyFailed = false;
            qint64 bytesCopied = 0, bytesSaved = 0;
            QElapsedTimer sinceSaved;
            sinceSaved.start();
            const auto measureFlush = [&] {
                step.measured(bytesCopied - bytesSaved, sinceSaved.restart());
                bytesSaved = bytesCopied;
            };

            while (!srcFile.atEnd()) {
                if (state->cancelled.load()) {
                    copyFailed = true;
                    break;
                }
                while (state->paused.load() && !state->cancelled.load()) {
                    QThread::msleep(50); // counts as slow writing below, which only makes the next step smaller
                }

                if (copy_safety::injectFault(copy_safety::FaultPoint::Read, src, bytesCopied)) {
                    copyFailed = true;
                    break;
                }
                rest.ends();
                const qint64 bytesRead = srcFile.read(buffer.get(), ChunkSize);
                if (bytesRead < 0) {
                    copyFailed = true;
                    break;
                }
                if (copy_safety::injectFault(copy_safety::FaultPoint::Write, writePath, bytesCopied)) {
                    copyFailed = true;
                    break;
                }
                const qint64 bytesWritten = destFile->write(buffer.get(), bytesRead);
                if (bytesWritten != bytesRead) {
                    copyFailed = true;
                    break;
                }
                bytesCopied += bytesWritten;
                state->transferredBytes.fetch_add(bytesWritten);
                QMetaObject::invokeMethod(&state->relay, [self]() {
                    if (self) emit self->progressChanged();
                }, Qt::QueuedConnection);
                copy_safety::injectFault(copy_safety::FaultPoint::AfterChunk, writePath, bytesCopied);
                // The system would take in a large file much faster than a slow drive writes it. The progress would then be ahead of the
                // drive, and cancelling would wait for all of it. So it is flushed on the way.
                if (bytesCopied - bytesSaved >= step.bytes() && !srcFile.atEnd() && !state->cancelled.load()) {
                    const auto saved = copy_safety::injectFault(copy_safety::FaultPoint::Sync, writePath, bytesCopied) ? copy_safety::Saved::No : copy_safety::syncToDisk(*destFile);
                    if (!isSaved(saved)) {
                        gaveUp = saved;
                        copyFailed = true;
                        break;
                    }
                    measureFlush();
                }
            }

            // The copy keeps the original's modified time, so sorting by date still holds. After the last write, which would
            // set it again, and before the sync. A volume that refuses it still has a good copy.
            const bool flushed = !copyFailed && destFile->flush();
            if (flushed && modified.isValid()) destFile->setFileTime(modified, QFileDevice::FileModificationTime);

            // Every byte was read and written, so this may be the only copy left if the original can't be found again. It is complete when that
            // was as much as the source had at the start. An edit can have made it longer or shorter; a drive that fails can only seem to end early.
            const bool complete = flushed && bytesCopied == sourceState.size;
            const bool whole = complete || (flushed && (bytesCopied > sourceState.size || copy_safety::stateOf(srcFile, src).size == bytesCopied));
            if (whole) temporary->removeOnlyWhile([&original] { return copy_safety::isThere(original()); });
            copy_safety::FileState copyState; // our copy, once it is closed
            bool placed = false; // under its own name, no longer the temporary's
            // Before it gets its name, so that a file with that name is always whole, also after a power cut.
            std::optional<copy_safety::Saved> contents;
            // Not once cancelled: the copy goes then, and a slow drive could take long.
            const auto saveContents = [&] {
                if (!contents) {
                    contents = !whole || copy_safety::injectFault(copy_safety::FaultPoint::Sync, writePath, bytesCopied) ? copy_safety::Saved::No : copy_safety::syncToDisk(*destFile);
                    measureFlush(); // many files are smaller than a step, and this is their only flush
                }
                return *contents;
            };
            const QString inUse = QStringLiteral("InUse: another program is using the new copy. Source preserved.");
            const QString mismatch = QStringLiteral("Copy verification failed. Source preserved.");
            const auto itIs = [&] { return QStringLiteral(" It is %1.").arg(QDir::toNativeSeparators(temporary->path())); }; // or nobody could find it
            // Neither message vouches for the copy or for what has the source's name.
            const auto copyDiffers = [](bool unsaved) {
                return unsaved ? QStringLiteral("CopyDiffers: NotSaved: what has the source's name now isn't what was copied. The copy stays. The drive reported an error when it was saved.")
                               : QStringLiteral("CopyDiffers: what has the source's name now isn't what was copied. The copy stays.");
            };
            const auto copyNotCompared = [](bool unsaved) {
                return unsaved ? QStringLiteral("CopyNotCompared: NotSaved: source and copy could not be compared. The copy stays. The drive reported an error when it was saved.")
                               : QStringLiteral("CopyNotCompared: source and copy could not be compared. The copy stays.");
            };
            // A whole copy that may be all that is left never stays under a temporary's name, which a later sweep would remove.
            const auto keepCopy = [&](const QString& why, Original now) {
                bool unsaved = why == kNotSaved;
                if (!placed) {
                    if (temporary->file().isOpen()) saveContents(); // kept whatever the drive says
                    placed = temporary->place(destPath);
                    QString failure;
                    if (!placed) {
                        const QString free = resolveCollision(destPath, CollisionPolicy::RenameBoth, failure);
                        if (!free.isEmpty()) {
                            const QString first = std::exchange(destPath, free);
                            claim(transferKind, temporary->path(), &copied); // it gets the name in any case: it may be the only copy left
                            placed = temporary->place(free);
                            if (!placed) destPath = first;
                        }
                    }
                    if (placed) {
                        temporary->release();
                        unsaved |= temporary->nameSaved() == copy_safety::Saved::No;
                        unsaved |= folderSaved(targetDir, true) == copy_safety::Saved::No;
                    } else temporary->keepUnnamed();
                }
                unsaved |= contents == copy_safety::Saved::No;
                const bool there = copy_safety::isThere(now);
                const QString said = (there ? copyNotCompared(unsaved) : now == Original::Another ? copyDiffers(unsaved) : copyUnconfirmed) + (placed ? QString() : itIs());
                // This keeps the record, and with it the name: the sweep leaves a recorded file alone. Not when the original is there, only
                // unreadable: recovery would take the copy for one that can go.
                if (!placed && !there) settle(journal::Outcome::Unknown, said);
                return fail(said);
            };
            // Reports `why`, and takes our own copy back. A whole one goes only while the original is there, and could be compared if it had to be.
            const auto takeBack = [&](const QString& why) {
                auto now = original();
                const auto stays = [&] { return whole && (!copy_safety::isThere(now) || why == notComparable); };
                if (stays()) return keepCopy(why, now);
                if (entry) settle(outcomeOf(why), why); // before the copy goes: while it is there, it shows that this item didn't finish
                // Looked at again right before it goes, since recording that can take a while. discard() does so itself.
                const bool removed = placed ? copy_safety::isThere(original()) && copy_safety::removeIfUnchanged(destPath, {copyState, {}, false}) == copy_safety::Removal::Removed
                                            : temporary->discard();
                if (!removed) now = original();
                if (!removed && stays()) return keepCopy(why, now);
                const bool gone = now == Original::Gone, there = copy_safety::isThere(now);
                if (!removed) {
                    // The source is known to differ from a whole copy. Then the message vouches for neither, and the copy is kept, as reconcile
                    // keeps one: no second try to remove it, and no sweep.
                    const bool differs = complete && (why == sourceChanged || now == Original::Edited);
                    if (!placed && differs) temporary->keepUnnamed();
                    const bool sound = complete && why != mismatch; // all bytes are there. That doesn't say that they are saved, or still what the source holds
                    return fail((differs ? copyDiffers(why == kNotSaved)
                              : there && why == inUse ? QStringLiteral("CopyInUse: another program is using the new copy, so it could not be finished or removed. Source not removed.")
                              : there && placed && (why == notConfirmed || why == cannotConfirm) ? QStringLiteral("CopyNotChecked: the copy is complete, but it could not be checked whether it is saved, and it could not be removed. Source not removed.")
                              : there && sound && why == kNotSaved ? QStringLiteral("CopyNotSaved: the drive reported an error when the copy was saved, and it could not be removed. Source not removed.")
                              : there && sound ? QStringLiteral("CopyStays: all of it was copied, but the copy was not finished and checked, and it could not be removed. Source not removed.")
                              : there ? QStringLiteral("CopyLeft: an unfinished copy could not be removed. Source not removed.")
                              : gone  ? QStringLiteral("PartialLeftSourceGone: an unfinished copy could not be removed, and the source was not found.")
                                      : QStringLiteral("PartialLeft: an unfinished copy could not be removed, and the source could not be checked.")) + (placed ? QString() : itIs()));
                }
                return fail(there ? why
                          : gone  ? QStringLiteral("InterruptedSourceGone: the source was not found. The unfinished copy was removed.")
                                  : QStringLiteral("Interrupted: the source could not be checked. The unfinished copy was removed."));
            };

            // Reading a large file again takes time too, so it can be paused and cancelled.
            bool stoppedComparing = false;
            const auto goOnComparing = [&] {
                while (state->paused.load() && !state->cancelled.load()) QThread::msleep(50);
                return !(stoppedComparing = state->cancelled.load());
            };
            const QString checking = QStringLiteral("Checking %1...").arg(targetName);
            // A copy compares its source at the end, before it is saved and gets its name. A move does so before it
            // replaces a file, and right before its source goes.
            if (mode == TransferMode::Copy && complete && !state->cancelled.load()) {
                const auto compareOn = [&, said = false]() mutable { // only asked when the contents have to be compared
                    if (!std::exchange(said, true)) state->updateStatus(targetName, checking);
                    return goOnComparing();
                };
                const auto now = copy_safety::conditionAfterReading(srcFile, src, opened, {temporary->path(), false, compareOn});
                if (now != copy_safety::Condition::Unchanged && !state->cancelled.load()) {
                    srcFile.close();
                    return takeBack(now == copy_safety::Condition::Changed ? sourceChanged : notComparable);
                }
            }

            if (replaceTarget) {
                const bool synced = !state->cancelled.load() && isSaved(saveContents());
                if (!contents && whole && !copy_safety::isThere(original())) saveContents(); // cancelled, but the copy stays
                destFile->close();
                if (!held) srcFile.close();

                // For a move, checked here too: once the target is replaced, an outdated copy can't be taken back. When the contents had
                // to be compared and couldn't be, nothing is replaced. Otherwise a source that is gone or can't be read doesn't stop
                // it: the copy is good, and may be the only one left.
                const bool compare = mode == TransferMode::Move && synced && !state->cancelled.load() && ((noChangeTime && !untouched()) || copy_safety::isOpenForWriting(src));
                if (compare) state->updateStatus(targetName, checking);
                const auto now = mode != TransferMode::Move ? copy_safety::Condition::Unchanged
                    : compare ? copy_safety::conditionOf(src, before, {writePath, noChangeTime, goOnComparing}) : copy_safety::conditionOf(src, before);
                const bool changed = now == copy_safety::Condition::Changed;
                const bool notCompared = compare && !changed && now != copy_safety::Condition::Unchanged;
                const bool verified = synced && !state->cancelled.load() && !changed && !notCompared
                    && complete && copy_safety::stateOf(writePath).size == sourceState.size;
                QString replaceError;
                bool originalDisplaced = false;
                if (!verified || !copy_safety::replaceFileAtomically(writePath, destPath, &replaceError, &originalDisplaced)) {
                    // The target was never opened: discard the temporary and leave target and source untouched. A whole copy whose original
                    // isn't there, or couldn't be compared with it, gets a name of its own instead, since temporaries are swept.
                    auto nowThere = original();
                    const auto stays = [&] { return whole && (!copy_safety::isThere(nowThere) || (notCompared && !state->cancelled.load())); };
                    bool kept = stays();
                    if (!kept && !temporary->discard()) {
                        nowThere = original();
                        kept = stays();
                    }
                    QString keptAs;
                    if (kept) {
                        if (!contents) { // cancelled before it was saved, and the source went only then
                            QFile closed(writePath);
                            contents = closed.open(QIODevice::ReadWrite | QIODevice::ExistingOnly) ? copy_safety::syncToDisk(closed) : copy_safety::Saved::NotAsked;
                        }
                        QString failure;
                        keptAs = resolveCollision(destPath, CollisionPolicy::RenameBoth, failure);
                        if (keptAs.isEmpty() || !copy_safety::renameNoReplace(writePath, keptAs)) keptAs = writePath;
                        if (keptAs == writePath) temporary->keepUnnamed();
                        else temporary->release();
                    }
                    ++failedCount;
                    // Said of the copy, not of the file that it was to replace. When that one lost its name, the message has to say so as well.
                    const bool aboutTheCopy = kept && !originalDisplaced && (copy_safety::isThere(nowThere) || nowThere == Original::Another);
                    const bool unsaved = contents == copy_safety::Saved::No;
                    const QString message = aboutTheCopy ? (nowThere == Original::Another ? copyDiffers(unsaved) : copyNotCompared(unsaved)) + (keptAs == writePath ? itIs() : QString())
                        : kept ? QStringLiteral("Could not replace the destination file, and the source could not be checked. The copy is kept as %1.%2")
                              .arg(QDir::toNativeSeparators(keptAs), originalDisplaced ? QStringLiteral(" (%1)").arg(replaceError) : QString())
                        : !verified
                        ? (state->cancelled.load() ? QStringLiteral("Cancelled: stopped before it finished. Source and destination preserved.")
                           : changed                 ? sourceChanged
                           : stopWhy == cannotConfirm ? cannotConfirm
                           : gaveUp || (complete && !synced) ? QStringLiteral("Could not save the copy to disk. Source and destination preserved.")
                                                     : QStringLiteral("Copy verification failed. Source and destination preserved."))
                        : originalDisplaced
                            ? QStringLiteral("Could not replace the destination file (%1).").arg(replaceError)
                            : QStringLiteral("Could not replace the destination file (%1). Original kept.").arg(replaceError);
                    QMetaObject::invokeMethod(&state->relay, [self, src, where = aboutTheCopy ? keptAs : destPath, message]() {
                        if (self) emit self->itemFinished(src, where, false, message);
                    }, Qt::QueuedConnection);
                    return false;
                }
                temporary->release();
                placed = true;
                copyState = copy_safety::stateOf(destPath);
                if (!replaceError.isEmpty()) return fail(copyUnconfirmed); // the old file is gone, so the new one stays
            } else {
                // On the device, not only in the system's cache, before anything says that it is done: a move deletes its source next, and
                // after a copy the user may erase the card it came from.
                const bool synced = !state->cancelled.load() && isSaved(saveContents());
                if (!held) srcFile.close();

                // Verification (META-07). Whatever fails before the copy has its name leaves nothing in the destination.
                if (!synced || state->cancelled.load() || !complete) {
                    return takeBack(state->cancelled.load() ? QStringLiteral("Cancelled: stopped before it finished. Source preserved.")
                                  : gaveUp ? whyNotSaved(*gaveUp) : complete ? whyNotSaved(*contents) : mismatch);
                }
                for (int attempt = 0; attempt < 3 && !placed; ++attempt) {
                    placed = temporary->place(destPath, &state->cancelled);
                    if (placed || copy_safety::presenceOf(destPath) != copy_safety::Presence::Present) break;
                    const NextName next = nextName();
                    const bool recorded = next != NextName::Found || claim(transferKind, temporary->path(), &copied);
                    if (next == NextName::Found && recorded) continue;
                    if (next == NextName::Skip && copy_safety::isThere(original())) {
                        settle(journal::Outcome::Skipped);
                        if (temporary->discard()) return skip();
                    }
                    return takeBack(!recorded ? notRecorded : next == NextName::Failed ? nameFailure : kCannotWrite);
                }
                if (!placed) {
                    return takeBack(state->cancelled.load() ? QStringLiteral("Cancelled: stopped before it finished. Source preserved.")
                                  : copy_safety::whyNot(temporary->path(), true) == journal::Outcome::InUse ? inUse : kCannotWrite);
                }
                temporary->release();
                if (sourceState.readOnly) copy_safety::makeReadOnly(destPath);
                // Read before the copy was closed, if it could be: opening a new file again can mean waiting for a virus scanner. A move
                // looks at the name again, because the original goes next.
                if (mode == TransferMode::Copy && temporary->placedState()) copyState = *temporary->placedState();
                else copyState = copy_safety::stateOf(destPath);
                if (!copyState.known) return fail(copyUnconfirmed); // unreadable isn't a mismatch
                if (copyState.size != sourceState.size) return takeBack(mismatch);
                auto name = temporary->nameSaved();
                if (name != copy_safety::Saved::No) name = (std::max)(name, folderSaved(targetDir));
                name = destinationSaved(name, targetDir);
                if (!isSaved(name)) {
                    const auto now = copy_safety::stateOf(destPath); // it may have been made read-only since
                    if (now.sameContents(copyState)) copyState = now;
                    return takeBack(whyNotSaved(name));
                }
            }

            // Cross-volume Move: source deletion ONLY AFTER verified copy (META-07)
            QString warning; // a success that isn't clean: reported once, with the item, so the flow can say so (F-008)
            if (mode == TransferMode::Move) {
                // Second guard (COPY-SAFETY-01): never delete a source that is, or may be, the file now at the
                // destination, e.g. the same file reached through two drive letters.
                const auto match = copy_safety::compareFileIdentity(src, destPath);
                if (match == copy_safety::FileIdentityMatch::Same) return fail(QStringLiteral("Source and destination are the same file. Source kept."));
                const bool refused = copy_safety::injectFault(copy_safety::FaultPoint::RemoveSource, src, bytesCopied);
                // The source goes only while the copy that replaces it was just seen, whole.
                if (copyState.size != sourceState.size || !copy_safety::stateOf(destPath).sameContents(copyState)) return fail(copyUnconfirmed);
                const QString sourceUnknown = QStringLiteral("SourceUnknown: copied successfully, but the original source could not be checked.");
                const QString stopped = QStringLiteral("Cancelled: stopped before it finished. Source preserved."); // while it was compared
                // Ours is older than the source now. A replaced target can't be put back, so there it stays.
                const auto outdated = [&] {
                    if (!replaceTarget) return takeBack(sourceChanged);
                    const auto now = original();
                    return copy_safety::isThere(now) ? fail(changedCopyLeft) : keepCopy(sourceChanged, now);
                };
                const bool sure = untouched();
                const copy_safety::Recheck recheck{sure ? QString() : destPath, noChangeTime && !sure, goOnComparing};
                if (recheck.always) state->updateStatus(targetName, checking);
                if (match == copy_safety::FileIdentityMatch::Unknown) {
                    const auto now = recheck.always || copy_safety::isOpenForWriting(src) ? copy_safety::conditionOf(src, before, recheck) : copy_safety::conditionOf(src, before);
                    if (now == copy_safety::Condition::Changed) return outdated();
                    if (now == copy_safety::Condition::Unknown && stoppedComparing && !replaceTarget) return takeBack(stopped);
                    if (now == copy_safety::Condition::Unknown) warning = sourceUnknown;
                    else if (now != copy_safety::Condition::Gone) {
                        warning = QStringLiteral("SourceKept: copied successfully, but the original source was kept because it could not be confirmed as a separate file.");
                    }
                } else {
                    switch (refused ? copy_safety::Removal::Kept : copy_safety::removeIfUnchanged(src, before, recheck)) {
                    case copy_safety::Removal::Removed: srcFile.close(); break; // a held one keeps its name until then
                    case copy_safety::Removal::Changed: return outdated();
                    case copy_safety::Removal::Kept:
                        warning = QStringLiteral("SourceKept: copied successfully, but could not delete original source.");
                        break;
                    case copy_safety::Removal::Unknown:
                        if (stoppedComparing && !replaceTarget) return takeBack(stopped);
                        warning = sourceUnknown;
                        break;
                    }
                }
            }

            // A move whose original stayed has a copy, but isn't done.
            if (!warning.isEmpty()) settle(copy_safety::whyNot(src, true), warning);
            settle(journal::Outcome::Done, {}, {copyState.volume, copyState.file}, mode == TransferMode::Move ? journal::UndoCapability::ReverseMove : journal::UndoCapability::TrashCopy);
            state->completedItems.fetch_add(1);
            originalStays = !warning.isEmpty();
            if (mode == batchMode) { // the original of a copied sidecar is still where it was
                mutatedSources.append(src);
                mutatedDestinations.append(destPath);
            }
            ++successfulCount;
            QString message = warning.isEmpty() ? notice() : warning;
            if (message.isEmpty()) message = copiedInstead;
            QMetaObject::invokeMethod(&state->relay, [self, src, destPath, message]() {
                if (self) emit self->itemFinished(src, destPath, true, message);
            }, Qt::QueuedConnection);
            return true;
        };

        std::optional<copy_safety::EnclosingFolders> enclosing; // read once, for the first folder
        std::unordered_map<int, std::vector<qsizetype>> members; // of each asset. They aren't always in a row (putInOrder)
        for (qsizetype i = 0; i < items.size(); ++i) if (items[i].asset >= 0) members[items[i].asset].push_back(i);
        std::unordered_map<int, QString> skippedWhy; // of each asset that was looked at. Not empty: its destination changed after the plan, and none of it runs
        // Which sidecars a move takes (SidecarRule). The plan said so, and it is asked again right before each goes, which is when all of its
        // files have run: one of these can have failed, and another file can have come. The folder is read again now and then, never for
        // more than a small part of the time.
        // One that was asked for itself stays only for a file of the command that didn't go, as in scope "file".
        const bool wholeSets = plan && plan->summary.value(QStringLiteral("scope")).toString() != assets::detail::scopeName(assets::Scope::FileOnly);
        std::vector<MutationTarget> targets;
        if (batchMode == TransferMode::Move) for (const auto& item : items) if (item.snapshot) targets.push_back(*item.snapshot);
        assets::detail::SidecarRule rule(targets, wholeSets);
        struct Seen { assets::detail::LeftInPlace notMoved, left; bool read{true}; QElapsedTimer since; qint64 took{}; }; // of the command, and by the last looks
        std::map<std::filesystem::path, Seen> folders;  // what stays in each
        std::unordered_set<std::string> gone;           // what the sidecars of the files that moved are called
        const auto ran = [&](const MutationTarget& file, bool moved) {
            if (rule.empty() || file.kind != TargetKind::File || assets::detail::isSidecar(file)) return;
            if (moved) for (const std::string& key : assets::detail::sidecarKeysOf(file.path)) gone.insert(key);
            if (!moved || originalStays) folders[file.path.parent_path()].notMoved.photo(file.path, true);
        };
        // Nothing: it moves. Else the file that it stays for, or no name when that isn't known. A copy of it goes if one of its files did.
        const auto staysFor = [&](const BatchItem& item) -> std::optional<QString> {
            const std::filesystem::path& path = item.snapshot->path;
            Seen& now = folders[path.parent_path()];
            const bool whole = wholeSets && !item.picked;
            if (whole && (!now.since.isValid() || now.since.elapsed() > 1000 + 20 * now.took)) {
                now.since.start();
                now.read = rule.look(path.parent_path(), true, now.left, {});
                now.took = now.since.restart();
            }
            QString name = now.notMoved.neededBy(path).section(QLatin1Char('/'), -1);
            if (whole && name.isEmpty()) name = now.left.neededBy(path).section(QLatin1Char('/'), -1);
            const bool sure = name.isEmpty() && (!whole || (now.read && rule.listed(path)));
            if (sure && !item.copy && (!rule.hasAsked(path) || gone.contains(assets::detail::sidecarKeyOf(path)))) return std::nullopt;
            return name;
        };
        // Nor does a file come to share marks with one that nobody was asked about. What this command put there itself doesn't count: the plan
        // knew it. The folder is read again now and then, as above. One that can't be listed says nothing, as for the plan.
        assets::detail::Namesakes namesakes;
        const std::filesystem::path destinationPath = assets::detail::nativePath(clean(destinationDirectory));
        const auto arrival = [&](const BatchItem& item) { return assets::detail::Arrival{destinationPath / assets::detail::nativePath(item.targetName), item.snapshot->path, assets::detail::isSidecar(*item.snapshot), item.describesAll}; };
        const auto isFile = [](const BatchItem& item) { return item.snapshot && item.snapshot->kind == TargetKind::File; };
        for (const auto& item : items) if (isFile(item)) namesakes.expect(arrival(item));
        QSet<QString> placed;
        QElapsedTimer destinationRead;
        qint64 destinationTook = 0;
        const auto landsBeside = [&](const std::vector<qsizetype>& asset) -> QString {
            std::vector<assets::detail::Arrival> arrivals;
            for (const qsizetype i : asset) if (isFile(items[i])) arrivals.push_back(arrival(items[i]));
            if (namesakes.empty() || arrivals.empty()) return {};
            if (!destinationRead.isValid() || destinationRead.elapsed() > 1000 + 20 * destinationTook) {
                destinationRead.start();
                namesakes.forget();
                assets::detail::activeLookupBackend().readDirectory(destinationPath, [&](const assets::ListingInput& entry) { namesakes.add(destinationPath, entry); return !state->cancelled.load(); });
                destinationTook = destinationRead.restart();
            }
            for (const qsizetype i : asset) if (isFile(items[i]))
                for (const auto& path : namesakes.metBy(arrival(items[i]), arrivals, false))
                    if (const QString name = assets::detail::displayPath(path.filename()); !placed.contains(name) && !items[i].besides.contains(name)) return name;
            return {};
        };
        const auto topLevel = [&](qsizetype i) {
            const QString name = items[i].targetName.isEmpty() ? QFileInfo(items[i].source).fileName() : items[i].targetName;
            return std::pair(items[i].source, clean(QDir(destinationDirectory).filePath(name)));
        };
        for (qsizetype index = 0, recordedTo = 0; index < items.size(); ++index) {
            const BatchItem& item = items[index];
            if (state->cancelled.load()) break;
            if (index >= recordedTo) recordedTo = recordAhead(index, items.size(), topLevel);
            const auto report = [&](const QString& why, journal::Outcome outcome = journal::Outcome::Failed) {
                const QString dest = topLevel(index).second;
                if (ahead.contains(item.source)) recording.outcome(ahead.take(item.source).item, {0, outcome, {}, {}, {}, 0, why});
                ++failedCount;
                state->completedItems.fetch_add(1);
                if (item.snapshot && outcome != journal::Outcome::Missing) ran(*item.snapshot, false);
                QMetaObject::invokeMethod(&state->relay, [self, source = item.source, dest, why]() {
                    if (self) emit self->itemFinished(source, dest, false, why);
                }, Qt::QueuedConnection);
            };
            if (!stopWhy.isEmpty()) { report(stopWhy, journal::Outcome::Cancelled); continue; }
            // Before an asset's first member: every member's confirmed name must still be free, or the whole asset stays
            // where it is. A name that appeared after the plan never splits an asset (contract, November 12).
            if (item.asset >= 0 && collision != CollisionPolicy::Overwrite) {
                const auto [why, first] = skippedWhy.try_emplace(item.asset);
                if (first) for (const qsizetype member : members[item.asset]) {
                    const auto taken = copy_safety::presenceOf(clean(QDir(destinationDirectory).filePath(items[member].targetName)));
                    if (taken == copy_safety::Presence::Present) why->second = QStringLiteral("DestinationChanged: skipped because the destination changed after you confirmed.");
                    else if (taken == copy_safety::Presence::Unknown) why->second = kCannotWrite;
                    if (!why->second.isEmpty()) break;
                }
                if (first && why->second.isEmpty())
                    if (const QString name = landsBeside(members[item.asset]); !name.isEmpty()) why->second = QStringLiteral("DestinationShares: ") + name;
                if (!why->second.isEmpty()) {
                    report(why->second, journal::Outcome::Collision);
                    continue;
                }
            }
            if (item.snapshot) {
                // Reported, never substituted; the other members proceed (ASSET-GROUP, failure table).
                const auto state = assets::detail::compareToSnapshot(*item.snapshot);
                if (state != assets::detail::SnapshotState::Same) {
                    report(state == assets::detail::SnapshotState::Missing ? QStringLiteral("Missing: it no longer exists.")
                        : state == assets::detail::SnapshotState::Unknown ? QStringLiteral("Unreadable: it couldn't be checked.")
                        : QStringLiteral("Changed: it changed after you confirmed, so it was left in place."),
                        state == assets::detail::SnapshotState::Missing ? journal::Outcome::Missing
                        : state == assets::detail::SnapshotState::Unknown ? journal::Outcome::Failed : journal::Outcome::Changed);
                    continue;
                }
            }
            if (copy_safety::entersFolder(QFileInfo(item.source))) { // enqueueTransfer has no plan, and a link may have changed since one
                if (!enclosing) enclosing.emplace(destinationDirectory);
                if (enclosing->contains(item.source)) { report(insideItself); continue; }
            }
            copiedInstead.clear();
            if (!rule.empty() && item.snapshot && assets::detail::isSidecar(*item.snapshot)) {
                if (const auto name = staysFor(item)) {
                    if (!gone.contains(assets::detail::sidecarKeyOf(item.snapshot->path))) {
                        report(QStringLiteral("SidecarKept: ") + *name, journal::Outcome::Cancelled);
                        continue;
                    }
                    if (!item.copy) copiedInstead = QStringLiteral("SidecarCopied: ") + *name;
                    copies.insert(item.source);
                }
            }
            plannedName = item.targetName;
            plannedFile = item.snapshot;
            mode = copies.contains(item.source) ? TransferMode::Copy : batchMode;
            originalStays = false;
            const bool done = processItem(item.source, destinationDirectory);
            mode = batchMode;
            plannedName.clear();
            if (done) placed.insert(item.targetName);
            if (item.snapshot) ran(*item.snapshot, done);
        }

        recording.finish(state->cancelled.load() ? journal::State::Cancelled : journal::State::Completed, stopWhy); // files in a folder were recorded ahead
        state->sweepLater(targetFolders);
        state->active.store(false);
        state->paused.store(false);
        QMetaObject::invokeMethod(&state->relay, [self, batchId, successfulCount, failedCount, mutatedSources, mutatedDestinations, batchMode]() {
            if (!self) return;
            emit self->activeChanged();
            emit self->pausedChanged();
            emit self->progressChanged();
            emit self->batchFinished(batchId, successfulCount, failedCount);
            if (!mutatedSources.isEmpty()) {
                emit self->pathsMutated(mutatedSources, mutatedDestinations, batchMode == TransferMode::Move);
            }
        }, Qt::QueuedConnection);
    });

    return batchId;
}

} // namespace glancelot

