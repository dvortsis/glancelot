#include "../core/revalidation.hpp"
#include "../core/read_target.hpp"
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"

// Not in asset_group.cpp, which the decoder links: presenceOf() would bring the copy service along.
namespace glancelot::assets::detail {
SnapshotState compareToSnapshot(const MutationTarget& snapshot) {
    std::error_code error;
    const auto now = glancelot::detail::readTarget(snapshot.path, error);
    if (error) return SnapshotState::Unknown; // can't confirm it is the same item, so it isn't touched
    if (!now) return copy_safety::presenceOf(displayPath(snapshot.path)) == copy_safety::Presence::Gone ? SnapshotState::Missing : SnapshotState::Unknown;
    return glancelot::detail::stillTheSame(snapshot, *now) ? SnapshotState::Same : SnapshotState::Changed;
}
}
