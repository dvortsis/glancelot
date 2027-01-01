#pragma once
// Private app helper (not a public contract): the platform Trash/Recycle Bin backend behind FileOperationService.
// Exposed so tests can exercise the real backend on generated files and the Windows refusal policy directly.
#include "glancelot/file_operations.hpp"
#include <memory>
#include <string>
#ifdef _WIN32
struct IShellItem;
#endif

namespace platform_trash {
// Windows: IFileOperation with FOFX_RECYCLEONDELETE and a progress sink that refuses (E_FAIL from PreDeleteItem)
// any item the shell would delete instead of recycle. Elsewhere: QFile::moveToTrash (freedesktop.org trash; a rename,
// never a copy-and-delete). A success is only reported after the original path is verified gone.
std::unique_ptr<glancelot::TrashBackend> make();
// "Recycle Bin" on Windows, "Trash" elsewhere.
std::string trashName();
#ifdef _WIN32
// Whether the item the shell found is the one that was checked: same volume and file, not only the same name. Never true when a
// name in the path that the shell found ends in a dot or a space, because the shell itself may reach another item with it.
// A drive that reports file number 0 for everything can't prove that two items are one. There only the kind is compared, and what
// protects a neighbour is that text check, here and before the plan. Between this check and the shell's own work is a small gap.
bool isTarget(IShellItem* item, const glancelot::MutationTarget& target);
// The PreDeleteItem decision: S_OK (0) only when the shell says the item will be recycled; otherwise E_FAIL.
long preDeleteDecision(unsigned long transferFlags);
#endif
}
