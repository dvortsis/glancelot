#pragma once
// Private app helper (not a public contract; the public header is frozen). E4: Back and Forward are moves of the person from the press
// on, but where they go is known only when the drive has answered. `tell` gets each press of navigateBack() and navigateForward() that
// makes a request, with the folder that it most likely goes to, and "" when the request has come to nothing: the other button took it
// back, or no folder is left that way. navigationRequested() follows with the folder itself.
#include <QString>
#include <functional>

class FolderHistory;
namespace folder_history { void whenPressed(const FolderHistory& history, std::function<void(const QString& folder)> tell); }
