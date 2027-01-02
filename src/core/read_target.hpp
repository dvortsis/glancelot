#pragma once
// Private core helper (not a public contract).
#include "glancelot/file_operations.hpp"
#include <atomic>

namespace glancelot::detail {
// Messages of PlanRejection::UnsupportedPath, for the app to tell the cases apart. Any other message with that reason is the path
// inside a folder that is too long, relative to the folder.
inline constexpr const char* kPathTooLong = "its path is too long";
inline constexpr const char* kNotChecked = "not everything in it could be checked";
// The message of PlanRejection::AnotherFile when the name belongs to a folder now.
inline constexpr const char* kAnotherFolder = "it is another folder than the one that was shown";
// Starts the message of a folder that stays because a file in it is only online (Windows). The file's path in the folder follows.
inline constexpr const char* kOnlineInside = "only online: ";
// Test-only: called with each folder that the look into a folder comes to (Windows). True makes that one unreadable.
using FolderHook = bool (*)(const std::filesystem::path& folder);
inline std::atomic<FolderHook> folderHookForTesting{nullptr};
// Messages of PlanRejection::Duplicate. Any other message with that reason is an item in a folder that goes.
inline constexpr const char* kListedTwice = "it is already in the list";
inline constexpr const char* kAnotherName = "it is another name of a file in the list";
// snapshotTarget() for what only reads an item, such as a copy or a list: it also finds very long paths. The commands that change
// the item itself use snapshotTarget(), which doesn't, so that such an item can't reach them by accident.
std::optional<MutationTarget> readTarget(const std::filesystem::path& path, std::error_code& error);
}
