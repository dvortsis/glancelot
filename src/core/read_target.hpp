#pragma once
// Private core helper (not a public contract).
#include "glancelot/file_operations.hpp"

namespace glancelot::detail {
// Messages of PlanRejection::UnsupportedPath, for the app to tell the cases apart. Any other message with that reason is the path
// inside a folder that is too long, relative to the folder.
inline constexpr const char* kPathTooLong = "its path is too long";
inline constexpr const char* kNotChecked = "not everything in it could be checked";
// The message of PlanRejection::AnotherFile when the name belongs to a folder now.
inline constexpr const char* kAnotherFolder = "it is another folder than the one that was shown";
// Messages of PlanRejection::Duplicate. Any other message with that reason is an item in a folder that goes.
inline constexpr const char* kListedTwice = "it is already in the list";
inline constexpr const char* kAnotherName = "it is another name of a file in the list";
// snapshotTarget() for what only reads an item, such as a copy or a list: it also finds very long paths. The commands that change
// the item itself use snapshotTarget(), which doesn't, so that such an item can't reach them by accident.
std::optional<MutationTarget> readTarget(const std::filesystem::path& path, std::error_code& error);
}
