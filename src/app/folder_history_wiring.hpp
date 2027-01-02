#pragma once
// Private app helper (not a public contract): the single place that joins the folder history to the controller. app/main.cpp and the
// tests both call it. E4, the one rule: every move of the person is a request with a number (RecoveryUx), only the newest one
// changes the view, and the history moves when the view has arrived. One that fails, is cancelled or overtaken leaves it as it was.
#include "file_grid_wiring.hpp"
#include "folder_history_press.hpp"
#include "glancelot/folder_history.hpp"
#include "recovery_ux.hpp"

namespace folder_history_wiring {
inline void follow(ViewerController& viewer, FolderHistory& history) {
    using glancelot::RecoveryUx;
    auto* moves = qobject_cast<RecoveryUx*>(viewer.recovery());
    Q_ASSERT(moves);
    const auto stays = [&history] { history.recordVisit(history.currentDirectory(), {}, {}, -1); }; // whatever was asked for, the view is where it was
    const auto stands = [&viewer, &history, moves] {
        const QString folder = viewer.directory();
        if (folder.isEmpty()) return;
        if (file_grid_wiring::directoryKey(folder) == file_grid_wiring::directoryKey(history.currentDirectory())) history.updateCurrent(viewer.filePath());
        else if (!moves->moving()) history.recordVisit(folder, viewer.filePath());
    };
    stands();
    QObject::connect(&viewer, &ViewerController::stateChanged, &history, stands);
    QObject::connect(moves, &RecoveryUx::began, &history, [moves, stays] { if (moves->newest().kind != RecoveryUx::Move::Kind::History) stays(); });
    QObject::connect(moves, &RecoveryUx::ended, &history, [stays](RecoveryUx::End how) { if (how == RecoveryUx::End::Failed || how == RecoveryUx::End::Cancelled) stays(); });
    folder_history::whenPressed(history, [moves](const QString& folder) {
        if (!folder.isEmpty()) moves->press(folder);
        else if (moves->newest().kind == RecoveryUx::Move::Kind::History) moves->end(RecoveryUx::End::Cancelled);
    });
    // The remembered photo goes with the request, and is asked for before its folder.
    QObject::connect(&history, &FolderHistory::navigationRequested, moves, [moves](const QString& directory, const QString& filePath) { moves->visit(directory, filePath); });
}
}
