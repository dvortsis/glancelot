#pragma once
// Private core helper (not a public contract).
#include "glancelot/file_operations.hpp"

namespace glancelot::detail {
// snapshotTarget() for what only reads an item, such as a copy or a list: it also finds very long paths. The commands that change
// the item itself use snapshotTarget(), which doesn't, so that such an item can't reach them by accident.
std::optional<MutationTarget> readTarget(const std::filesystem::path& path, std::error_code& error);
}
