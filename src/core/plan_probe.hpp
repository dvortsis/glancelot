#pragma once
// Private to src/core and tests: a deletion planned without a disk.
#include "glancelot/file_operations.hpp"

namespace glancelot::detail {
// Test-only.
struct PlanProbe {
    // Answers for the disk: the item at a path, or nothing when there is none. Every folder above it counts as an ordinary one, and no
    // folder is looked into.
    std::function<std::optional<MutationTarget>(const std::filesystem::path&)> item;
    // Called for each piece of work: an item that is read, a comparison or lookup, a folder that is looked into.
    std::function<void()> step;
};
// planDeletion() itself. `probe` null: the disk.
DeletionPlan planDeletion(const std::vector<std::filesystem::path>& requested, std::stop_token cancel, std::uint64_t contentLimit,
                          const std::vector<SeenFile>& seen, const PlanProbe* probe);
}
