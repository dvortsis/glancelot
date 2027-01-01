#pragma once
// Private app helper (not a public contract): the single place that joins the folder history to the controller. app/main.cpp and the
// tests both call it. E4, the one rule: every move of the person is a request with a number (RecoveryUx), only the newest one
// changes the view, and the history moves when the view has arrived. One that fails, is cancelled or overtaken leaves it as it was.
#include "file_grid_wiring.hpp"
#include "glancelot/folder_history.hpp"
#include "recovery_ux.hpp"
#include <memory>
#include <utility>

namespace folder_history_wiring {
inline void follow(ViewerController& viewer, FolderHistory& history) {
    auto* moves = qobject_cast<glancelot::RecoveryUx*>(viewer.recovery());
    Q_ASSERT(moves);
    struct State { bool asking{}, own{}; }; // `own`: the newest move is the history's; `asking`: it is being handed over just now
    const auto state = std::make_shared<State>();
    const auto ended = [&history] { history.recordVisit(history.currentDirectory(), {}, {}, -1); }; // whatever was asked for, the view is where it was
    const auto arrived = [&viewer, &history, moves] {
        const QString folder = viewer.directory();
        if (moves->moving() || folder.isEmpty()) return;
        if (file_grid_wiring::directoryKey(folder) == file_grid_wiring::directoryKey(history.currentDirectory())) history.updateCurrent(viewer.filePath());
        else history.recordVisit(folder, viewer.filePath());
    };
    arrived();
    QObject::connect(&viewer, &ViewerController::stateChanged, &history, arrived);
    QObject::connect(moves, &glancelot::RecoveryUx::began, &history, [state, ended] {
        if (state->asking) return;
        state->own = false; ended();
    });
    QObject::connect(moves, &glancelot::RecoveryUx::ended, &history, [&viewer, &history, state, ended, arrived] {
        if (!std::exchange(state->own, false)) return arrived();
        if (viewer.directory().isEmpty()) ended(); else history.recordVisit(viewer.directory(), viewer.filePath(), {}, -1);
    });
    // The remembered photo goes with the request, and is asked for before its folder.
    QObject::connect(&history, &FolderHistory::navigationRequested, &viewer, [&viewer, &history, moves, state](const QString& directory, const QString& filePath) {
        if (directory.isEmpty()) return;
        if (file_grid_wiring::directoryKey(directory) == file_grid_wiring::directoryKey(history.currentDirectory())) { // Back, and then Forward
            if (moves->moving()) viewer.cancelDirectoryNavigation();
            return;
        }
        state->asking = true; moves->visit(directory, filePath); state->asking = false;
        state->own = moves->moving();
    });
}
}
