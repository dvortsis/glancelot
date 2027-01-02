#pragma once
#include <QString>
#include <QtGlobal>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <optional>
#include <stop_token>

// COPY-SAFETY-01: Overwrite never destroys the existing target.
// CopyMoveService copies an Overwrite item into a uniquely named temporary file beside the target (same
// directory, so same volume), flushes, syncs and size-verifies it, and only then replaces the target
// atomically. Implemented in copy_move_service.cpp; internal to the app, not a shared contract.
namespace glancelot::copy_safety {

// Temporary name for `targetPath`: ".~gl<8 hex>.tmp" in the target's directory. Short and independent of the
// target's name, so a target with a long name or a long path can still be replaced.
QString temporaryPathFor(const QString& targetPath);

// True when `fileName` (a bare name, no directory) has the temporaryPathFor() shape. Only these names are
// swept as crash leftovers; the replace backups (".~gb<8 hex>.tmp") never are.
bool isTemporaryName(const QString& fileName);

// Whether two paths name the same file, by file identity rather than by path text, so aliases (subst drive
// letters, junctions, symbolic links, folder-mounted volumes, bind mounts) and hard links are recognised.
// Windows: volume serial number plus file ID (FILE_ID_INFO, else BY_HANDLE_FILE_INFORMATION) from handles
// opened with backup semantics. POSIX: st_dev plus st_ino. Symbolic links are followed.
// Unknown: either file cannot be opened, or both are on one volume that reports no usable file ID.
enum class FileIdentityMatch { Different, Same, Unknown };
FileIdentityMatch compareFileIdentity(const QString& pathA, const QString& pathB);

// Whether something has the name `path`; a link counts, wherever it points. Gone is only said when it is proven: nothing has the
// name, and the folder it stood in still opens. A drive, share or folder that can't be reached, and a file that is still being
// deleted, are Unknown, and Unknown is never treated as either of the others.
enum class Presence { Present, Gone, Unknown };
Presence presenceOf(const QString& path);

// Replaces (or creates) `targetPath` with `replacementPath`, which must be on the same volume. The result keeps
// the replaced target's protection:
// - Windows: ReplaceFileW with a backup name, which keeps the target's attributes (hidden, system,
//   not-indexed), its DACL, alternate data streams, creation time and short name. A partial failure that
//   left the target under the backup name is undone. Only when the volume does not support ReplaceFileW
//   (ERROR_INVALID_FUNCTION, ERROR_NOT_SUPPORTED, ERROR_INVALID_PARAMETER, ERROR_CALL_NOT_IMPLEMENTED)
//   does it fall back to MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) after copying the
//   hidden, system and not-indexed attributes; that fallback refuses a target with explicit or protected
//   permissions rather than loosen them, and loses streams, creation time, short name and object ID.
// - POSIX: the replacement takes the target's permission bits (rwx only, never set-id or sticky), then
//   rename(2) and an fsync of the directory. With a chosen backup name the target is renamed to
//   that first, so its name is free for a moment.
// Paths longer than MAX_PATH are passed to Windows with the \\?\ prefix.
// `backupPath`, when given, is that backup's name, chosen and journaled by the caller before the replace starts: a name from
// backupPathFor that nothing has. Whatever has the target's name at the moment of the replace is then kept there, on every
// system, and it is the caller's to remove: another program may have saved the file after the caller last looked at it.
// True with a text in `error`: the new file is in place, but the drive reported an error when it was told to save it, so the caller must
// not report it as done. With `backupPath` this also comes when it can't count as confirmed: the drive reported an error for that folder
// before, or nobody could ask for another reason than a missing permission. On failure the target is unchanged and `error` says why. `originalDisplaced` is set only if Windows left the
// original under the backup name and it could not be moved back (with `backupPath`, POSIX too); `error` then names that file.
bool replaceFileAtomically(const QString& replacementPath, const QString& targetPath, QString* error = nullptr,
                           bool* originalDisplaced = nullptr, const QString& backupPath = {});
// The first free ".~gb<8 hex>.tmp" beside `targetPath`, or empty when there is none or its folder can't be read. Never swept.
QString backupPathFor(const QString& targetPath);

// Renames `from` (a file, folder or link) to `to` on the same volume, and never replaces anything that stands there, whenever
// it appeared: the system checks and renames in one step. False when the name is taken, and on any other error, including a
// filesystem that has no such rename; nothing has changed then. QFile::rename checks first and, when the name is taken after
// that, copies over it. Windows: MoveFileExW with no flags, long paths included. Linux: renameat2 with RENAME_NOREPLACE; where the
// filesystem has none, a folder is renamed over an empty one made for it, and a file isn't renamed.
// `osError`, when given, takes the system's error code (GetLastError or errno) if it failed.
bool renameNoReplace(const QString& from, const QString& to, int* osError = nullptr);

// Gives the finished file `partial` the name `target`, durably, and never replaces what has that name: false then, and `partial` stays.
// True with a text in `error` means the same as in replaceFileAtomically.
bool placeNewFile(const QString& partial, const QString& target, QString* error = nullptr);

// Copies the small file `source` into a new file `partial` (temporaryPathFor), with its modified time and saved to the drive. False when it couldn't be
// read or written whole, or when it was changed meanwhile, and nothing is left then. Worker only.
bool copyToTemporary(const QString& source, const QString& partial);

// Makes a file read-only. Best effort. A copy takes this over from its original. On a file with a temporary name it means that this is a
// copy to be kept: it may be all that is left of a file, and no sweep removes it.
void makeReadOnly(const QString& path);

// How long a finished copy waits for a program, such as a virus scanner, that has it open and doesn't let it be renamed or removed.
// Worker threads only. Tests shorten it.
inline std::atomic<int> patienceMs{2000};

// How much a transfer writes before its first flush. Tests change it before a transfer starts.
inline std::atomic<qint64> firstFlushBytes{1 << 20};
// How much a transfer writes before its next flush. Cancel and closing wait for a flush that is running, so a step is what the drive takes
// in within about a tenth of a second, between 1 and 32 MB. A flush also has a cost of its own, whatever its size: 0.1 s on some drives. Small
// steps would mostly wait for that, so the step may take twice this cost longer, but aims at no more than a second in all. The cost shows
// when two flushes of different sizes are compared. So a whole step is doubled now and then, unless it took long. A stick whose fast part
// is full can be many times slower from one flush to the next, and then the step is small again at once.
class FlushStep {
public:
    explicit FlushStep(qint64 first) : bytes_(first) {}
    qint64 bytes() const { return bytes_; }
    // Writing and flushing the last `written` bytes took `ms`. Less than a step is the end of a file.
    void measured(qint64 written, qint64 ms) {
        constexpr double least = 1 << 20, most = 32 << 20;
        constexpr int slow = 500, tries = 4;
        const bool whole = written >= bytes_;
        if (!whole && written < (256 << 10) && ms < slow) return;       // most of it is what any flush takes, and it says nothing
        const double bytes = double(written), took = double(ms > 0 ? ms : 1);
        if (now_.bytes > 0 && std::abs(bytes - now_.bytes) > now_.bytes / 4) before_ = now_;
        now_ = {bytes, took};
        if (before_.bytes > 0 && std::abs(bytes - before_.bytes) > bytes / 4) {
            const double perByte = (took - before_.took) / (bytes - before_.bytes);
            const double fixed = std::clamp(took - perByte * bytes, 0.0, (std::min)(took, before_.took));
            fixed_ = fixed_ ? *fixed_ + (fixed - *fixed_) * 0.3 : fixed;                // one uneven flush doesn't decide it
        }
        const double fixed = (std::min)(fixed_.value_or(0), took * 0.9);
        const double aim = (std::max)(100.0, (std::min)(100 + 2 * fixed, 1000 - fixed));
        double wanted = bytes * aim / (took - fixed);
        if (whole && ms <= slow && wanted < 1.25 * double(bytes_) && ++waited_ >= tries) {
            waited_ = 0;
            wanted = 2.0 * double(bytes_);
        }
        wanted = (std::min)(wanted, double(bytes_) * (whole && ms <= slow ? 2 : 1));
        if (ms <= slow || bytes < least) wanted = (std::max)(wanted, double(bytes_) / 2);
        bytes_ = qint64(std::clamp(wanted, least, most));
    }
private:
    struct Flush { double bytes{}, took{}; };
    qint64 bytes_;
    Flush before_, now_;            // the last two of clearly different sizes
    std::optional<double> fixed_;   // the cost of any flush, in milliseconds, once two could be compared
    int waited_{3};                 // whole steps since the last doubling; the first one is tried at once
};

// Creates the one folder `path`. False when anything already stands there, unlike QDir::mkpath.
bool createNewFolder(const QString& path);
// Saves the names in `folder`, after something was created there. False only when the drive reported an error. Waits for the drive.
// Windows has no such call, and nothing is done.
bool saveNamesIn(const QString& folder);

// The folders for which the drive reported an error in this run of the program, when it was told to save the names in them. What is in
// one or below it doesn't count as confirmed until the program is started again. A folder is recognised by what it is on its drive, so
// the way to it (a link, another mount) makes no difference, and by its path as long as the same drive is there. Only the drive's own
// error counts, not a folder that can't be opened. For any thread but the GUI's: these look at the disk.
// Whether `folder` is one of them, or is below one on the same drive. It need not exist yet.
bool isInUnsavedFolder(const QString& folder);
// Runs `flush`, which asks the drive about the names in `folder`, and remembers the folder when that returns true: the drive reported an
// error. `known` tells whether it had done so before. For one folder, one question at a time: a second one waits for the first.
void askAboutFolder(const QString& folder, const std::function<bool(bool known)>& flush);
// More than this many aren't told apart: then every folder counts as one of them.
inline constexpr int kMostUnsavedFolders = 1000;
// Test-only: as after a new start of the program. Taking the fault hook away does the same.
void forgetUnsavedFoldersForTesting();

using Unnamed = std::function<QStringList(const QStringList& files, const std::stop_token& stop)>;
// Removes leftover temporaries (isTemporaryName) in `directory` that are older than 24 hours, e.g. after a crash. Another window may
// be writing a younger one. The age is that of the file itself, by its creation and change times: its modified time is the
// original's. One whose age can't be told stays, and so does a read-only one (makeReadOnly). Never touches any other file. Returns how many it removed. `unnamed` is asked
// only when there is something to remove, and answers which of these files may go: a record of the operation journal may name one.
// What made it a leftover is checked again on the open file right before it goes. `stop` is looked at before every file and record.
// CopyMoveService asks for this once per folder and session, after a transfer and on a thread of its own, since a folder with many
// files takes long to list.
int removeStaleTemporaries(const QString& directory, const Unnamed& unnamed = {}, std::stop_token stop = {});
// Test-only: how many of those are still to be done.
inline std::atomic<int> sweepsPendingForTesting{0};
// Test-only: how much later than now the sweep believes it is, in milliseconds.
inline std::atomic<qint64> sweepClockAheadForTesting{0};

// Test-only fault injection. A hook returning true makes the copy fail at that point as if the operating
// system had reported an error. Called on the copy worker thread; set it before enqueueing and clear it
// after the batch finishes. Unset in production.
enum class FaultPoint {
    Read,        // before each chunk read of the source (bytes = source bytes read so far)
    Write,       // before each chunk write (bytes = bytes written so far)
    AfterChunk,  // after each chunk was written; returning true is ignored (use it to cancel or inspect)
    Sync,        // flush/fsync of a copy's contents, before it gets its name, and on the way through a large file (bytes = written so far);
                 // true makes it fail (simulates a full volume at flush)
    SyncFolder,  // the sync of a folder's entries, before a copy counts as done; true makes it fail
    OpenFolder,  // POSIX: right before that, when the folder is opened; true makes it fail as if too many files were open
    SyncUnsupported, // inside each of these three (no path): true makes the drive have no such command
    AnotherDrive, // reading what a folder is, to remember it or to look it up; true makes it one on another drive
    Replace,     // the atomic replace of the target (simulates access denied or a sharing violation)
    BeforeOpen,  // before a new (non-Overwrite) copy is started; returning true is ignored (use it to take the name)
    Place,       // before a finished copy takes its (non-Overwrite) name; true makes that fail (use it to take the name)
    RemovePartial, // before an unfinished copy is removed; true makes that fail (path = the partial's own name)
    RenameOpen,  // Windows, inside that: true makes the volume unable to rename a file that is still open, so it is closed first
    RenameClosed, // Windows: right after that close, when other programs can open the copy (path = the partial's own name); returning true is ignored
    SyncName,    // Windows: the flush of a copy's new name, before the copy counts as done; true makes it fail
    BeforeRename, // inside renameNoReplace, right before the system call; true makes the rename fail (use it to take the name,
                  // or to send a same-volume move through the file-by-file copy that another volume needs)
    NoReplaceUnsupported, // Linux only, inside renameNoReplace: true makes the filesystem have no no-replace rename
    RemoveLeftover, // before the sweep opens a leftover again to remove it; returning true is ignored
    ListFolder,  // when a source folder is opened for listing, and after each entry (bytes = entries read so far); true makes it fail
    ReadState,   // reading a file's or folder's state, or whether it is there; true makes it unknown
    Identify,    // reading a file's or folder's identity; true makes it unknown
    BeforeCreateFolder, // inside createNewFolder, right before the system call; returning true is ignored
    CheckLink,   // asking whether a folder is a link; true makes it impossible to tell
    ServerFolder, // right after that; true makes it a folder that a server marked as being elsewhere (DFS, NFS)
    SelfCheck,   // the check that a folder isn't copied into itself; true makes it find nothing (an alias it can't see)
    RemoveSource, // a move's removal of its source after a verified cross-volume copy (simulates a locked original); before
                  // the last look at the source and the copy
    // Inside replaceFileAtomically. On POSIX the last two only happen with a chosen backup name.
    ReplaceUnsupported,  // Windows: ReplaceFileW reports ERROR_NOT_SUPPORTED, so the MoveFileExW fallback runs
    ReplacePartial,      // the target has its backup name, and the replacement did not get the target's (Windows error 1177)
    RestoreBackup,       // moving that backup back to the target name fails too
    LastLook,    // a copy's last look at its source, after the last read (bytes = bytes read); true makes the source's state unknown
    ReadAgain,   // before each read when a source is compared with its copy (bytes = compared so far); true makes that read fail
};
using FaultHook = std::function<bool(FaultPoint point, const QString& path, qint64 bytes)>;
void setFaultHookForTesting(FaultHook hook);

// Test-only: a hook that returns true for a path makes its volume look like one that reports no file index, as some network
// redirectors do. Set before the work starts, clear it after. The operation journal asks; compareFileIdentity does not yet.
using NoFileIndexHook = bool (*)(const QString& path);
inline std::atomic<NoFileIndexHook> noFileIndexHookForTesting{nullptr};
inline bool reportsNoFileIndex(const QString& path) {
    const NoFileIndexHook hook = noFileIndexHookForTesting.load();
    return hook && hook(path);
}

// From this length on a path is no target for a copy or a move, because no command could delete, move or rename it there again
// (tooLongForCommands). 0: the limit of the system, and only Windows has one. Tests set another.
inline std::atomic<qsizetype> targetLimitForTesting{0};

// Test-only: a hook that returns true for a path makes its volume look like one that keeps no change time, as FAT and exFAT.
using NoChangeTimeHook = bool (*)(const QString& path);
inline std::atomic<NoChangeTimeHook> noChangeTimeHookForTesting{nullptr};
inline bool looksWithoutChangeTime(const QString& path) {
    const NoChangeTimeHook hook = noChangeTimeHookForTesting.load();
    return hook && hook(path);
}

// How long a source that is held open may go unread, in ms, before it is compared with its copy after all.
inline std::atomic<qint64> heldRestLimitForTesting{10000};

} // namespace glancelot::copy_safety
