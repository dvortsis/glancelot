#pragma once
// Private to src and tests: whether an item is still the one a snapshot describes, on volumes with and without file indexes.
#include "glancelot/file_operations.hpp"
#include <atomic>
#include <filesystem>

namespace glancelot::detail {
// Test-only: true makes the volume of `path` look like one that reports no file index, as some network redirectors do.
using NoFileIndex = bool (*)(const std::filesystem::path& path);
inline std::atomic<NoFileIndex> noFileIndexForTesting{nullptr};

// One item, proven. Without a file index every file on the volume has the same identity, which proves nothing.
inline bool provenSame(const FileIdentity& a, const FileIdentity& b) { return a.file != 0 && a == b; }

// Revalidation right before a mutation. The identity decides where the volume has one. Where it has none, neither at the snapshot
// nor now, size and modified time decide for a file, and kind and link for a folder. An index that only one of the two has is
// unknown, and never the same item.
inline bool stillTheSame(const MutationTarget& then, const MutationTarget& now) {
    const bool noIndex = then.identity.file == 0 && now.identity.file == 0 && then.identity.volume == now.identity.volume;
    return (provenSame(then.identity, now.identity) || noIndex) && now.kind == then.kind && now.link == then.link
        && (then.kind != TargetKind::File || (now.bytes == then.bytes && now.modified == then.modified));
}
}
