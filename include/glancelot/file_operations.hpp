#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

// Lead-frozen DELETE-01 core contract: explicit, user-initiated deletion to the Trash/Recycle Bin.
// Worker-thread only; never called from UI/render code. Viewing never reaches this code path.
//  * Targets are snapshotted (identity + metadata) when the user asks, and revalidated immediately before each
//    mutation. A target that was replaced, changed or vanished in between is reported, never deleted.
//  * Links are targets in their own right: the link itself is trashed, its target never is, and directory links
//    are never followed when counting folder contents.
//  * There is no permanent-delete path. A TrashBackend that cannot move an item to the trash must fail that item.
namespace glancelot {
// Stable on-disk identity, read without following links: (volume serial, file index) on Windows, (dev, ino) on POSIX.
struct FileIdentity {
    std::uint64_t volume{}, file{};
    bool operator==(const FileIdentity&) const = default;
};
enum class TargetKind { File, Folder };
struct MutationTarget {
    std::filesystem::path path;      // absolute, lexically normal; as shown to the user
    TargetKind kind{TargetKind::File};
    bool link{};                     // symlink / junction / other reparse point: the link alone is the target
    FileIdentity identity;
    std::int64_t modified{};         // file_time ticks; revalidated for File targets only
    std::uintmax_t bytes{};          // File targets only
    // Folder targets: bounded recursive count of contents without following links (for the confirmation).
    std::uint64_t contentFiles{}, contentFolders{};
    bool contentCountComplete{true}; // false when the bound or an unreadable subfolder stopped the count
    std::uint64_t born{}, changed{}; // creation and change time in the system's own units; 0: the volume has none or doesn't say
};
// The file whose picture or thumbnail the person saw, as it was when that was read. A command takes it along with the path, and
// leaves the file alone if the name belongs to another one by now. `known` false: nothing to compare, so the path alone decides.
// The rule is in src/core/same_file.hpp.
struct SeenFile {
    FileIdentity identity;           // file 0: the volume has no numbers
    std::uint64_t born{}, changed{}; // as in MutationTarget, and so are the next two
    std::int64_t modified{};
    std::uintmax_t bytes{};
    bool folder{}, link{}, known{};
    bool operator==(const SeenFile&) const = default;
};
enum class PlanRejection {
    Missing, Root, Duplicate, Inaccessible, ReadOnlyVolume, Special,
    UnsupportedPath, // Windows: a name in the path ends in a dot or a space, so the shell may take a neighbour instead,
                     // or the path (or one inside the folder) is too long for the Recycle Bin, or not everything in the
                     // folder could be checked for that; nothing is done
    AnotherFile,     // the name belongs to another file than the one that was seen
    ChangedSinceSeen // the drive can't tell files apart, and its size or modified time isn't the one that was seen
};
struct RejectedTarget { std::filesystem::path path; PlanRejection reason; std::string message; };
struct DeletionPlan {
    std::vector<MutationTarget> targets;   // deduplicated: a descendant of another target is dropped (Duplicate)
    std::vector<RejectedTarget> rejected;  // shown in the confirmation; never mutated
    bool cancelled{};
};
// Snapshot `requested` paths. Filesystem roots (drive roots, UNC share roots, "/") are rejected. Paired/sidecar
// files are never added implicitly: the plan contains exactly the requested items (explicit paired-file policy).
// `contentLimit` bounds the count of each folder's contents. On Windows the look for paths that are too long goes on after it.
// `seen`, when given, says for each requested path, in the same order, which file was seen under it. It is compared with the very
// snapshot that execution proves again right before the move, so from what was seen to what is moved it is one file.
DeletionPlan planDeletion(const std::vector<std::filesystem::path>& requested, std::stop_token cancel = {},
                          std::uint64_t contentLimit = 100000, const std::vector<SeenFile>& seen = {});

enum class DeleteOutcome {
    Trashed,          // moved to the Trash/Recycle Bin
    Missing,          // gone before the mutation; nothing done
    Changed,          // identity or (file) size/modified differs from the snapshot; nothing done
    Denied,           // permission / read-only
    InUse,            // locked or sharing violation
    TrashUnavailable, // the volume has no usable trash; NOT deleted permanently
    Cancelled,        // not attempted because cancellation was requested first
    Failed            // any other error; message carries the reason
};
struct DeleteResult { std::filesystem::path path; DeleteOutcome outcome{DeleteOutcome::Failed}; std::string message;
                      std::string trashToken{}; };  // POSIX: path in the trash; Windows: Recycle Bin item parsing name; empty if none
enum class TrashAvailability { Unknown, Available, Unavailable };

// Platform trash. Implementations must never fall back to permanent deletion and must not follow links.
// Tests substitute a backend to simulate unavailable trash, locks and failures.
struct TrashBackend {
    virtual ~TrashBackend() = default;
    virtual DeleteResult moveToTrash(const MutationTarget& target) = 0;
    // Worker only. Whether `directory`'s volume has a usable trash. Windows: SHQueryRecycleBinW on the volume root.
    // POSIX: the home trash on the same device, or a usable .Trash-$uid. Unknown when it can't be told.
    virtual TrashAvailability probeTrash(const std::filesystem::path& directory) { (void)directory; return TrashAvailability::Unknown; }
};
// Current identity/metadata for revalidation; std::nullopt when the path no longer exists.
std::optional<MutationTarget> snapshotTarget(const std::filesystem::path& path, std::error_code& error);
// Revalidates and trashes each target in order. Cancellation is honoured between items (an item already handed to
// the backend completes). Returns one result per plan target, in plan order. `progress(done, total)` is optional.
std::vector<DeleteResult> executeDeletion(const DeletionPlan& plan, TrashBackend& backend, std::stop_token cancel = {},
                                          const std::function<void(std::size_t, std::size_t)>& progress = {});
}
