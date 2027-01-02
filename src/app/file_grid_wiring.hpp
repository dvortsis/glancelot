#pragma once
// Private app helper (not a public contract): the single place that wires the mixed file grid to the controller
// and the filmstrip. app/main.cpp and the grid UI test harness both call it, so tests exercise the shipped wiring.
#include "culling_controller.hpp"
#include "glancelot/directory_entry_model.hpp"
#include "glancelot/filmstrip_model.hpp"
#include "glancelot/thumbnail_service.hpp"
#include "glancelot/viewer_controller.hpp"
#include <QDir>
#include <QPointer>

namespace file_grid_wiring {
inline QString directoryKey(const QString& path) {
    QString key = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
    key = key.toCaseFolded();
#endif
    return key;
}
// The grid follows the controller's folder (compared by key, so stepping between photos never relists), its sort
// and seed, its switch for hidden items, and the opened photo. An on-disk change refreshes the listing in place.
inline void followViewer(ViewerController& viewer, DirectoryEntryModel& grid) {
    const auto sync = [&viewer, &grid] {
        grid.setSort(viewer.sortKey(), viewer.sortDescending(), viewer.sortSeed());
        grid.setIncludeHidden(viewer.hiddenItemsShown());
        if (directoryKey(viewer.directory()) != directoryKey(grid.directory())) grid.setDirectory(viewer.directory());
        grid.setCurrentImage(viewer.filePath());
    };
    QObject::connect(&viewer, &ViewerController::stateChanged, &grid, sync);
    QObject::connect(&viewer, &ViewerController::filesInvalidated, &grid, [&grid] { grid.refresh(); });
    QObject::connect(&viewer, &ViewerController::filterChanged, &grid, [&viewer, &grid] {
        if (grid.filterPattern() != viewer.filterPattern() || grid.isFilterPersistent() != viewer.isFilterPersistent()) {
            grid.setFilter(viewer.filterPattern(), viewer.isFilterPersistent());
        }
    });
    QObject::connect(&grid, &DirectoryEntryModel::filterChanged, &viewer, [&viewer, &grid] {
        if (viewer.filterPattern() != grid.filterPattern() || viewer.isFilterPersistent() != grid.isFilterPersistent()) {
            viewer.setFilter(grid.filterPattern(), grid.isFilterPersistent());
        }
    });
    if (auto* culling = qobject_cast<glancelot::CullingController*>(viewer.culling())) { // C2B
        culling->setSeen([&viewer, shown = QPointer<DirectoryEntryModel>(&grid)] { return glancelot::SeenFiles::from(viewer.seenFiles(shown ? shown->seenFiles() : QVariant())); });
        QObject::connect(culling, &glancelot::CullingController::passChanged, &grid, [culling, &grid] {
            const auto pass = culling->pass();
            grid.setPhotoPass(pass ? pass->keys : nullptr);
        });
    }
}
// ThumbnailService accepts exactly one content epoch, which the filmstrip drives (folder changes and on-disk
// invalidation). The grid's thumbnail URLs must carry the same epoch or every grid request is rejected.
inline void lockThumbnailEpoch(FilmstripModel& filmstrip, DirectoryEntryModel& grid) {
    QObject::connect(&filmstrip, &FilmstripModel::epochChanged, &grid, [&filmstrip, &grid] {
        while (grid.epoch() < filmstrip.epoch()) grid.invalidate();
    });
    while (grid.epoch() < filmstrip.epoch()) grid.invalidate();
}
// All of the grid's thumbnails: their epoch, which file each one was read from, and new ones when the listing disagrees.
inline void followThumbnails(ThumbnailService& thumbnails, FilmstripModel& filmstrip, DirectoryEntryModel& grid) {
    lockThumbnailEpoch(filmstrip, grid);
    QObject::connect(&filmstrip, &FilmstripModel::epochChanged, &thumbnails, [&thumbnails, &filmstrip] { thumbnails.setEpoch(filmstrip.epoch()); });
    QObject::connect(&thumbnails, &ThumbnailService::pictureRead, &grid, &DirectoryEntryModel::pictureRead);
    QObject::connect(&grid, &DirectoryEntryModel::picturesBehind, &filmstrip, &FilmstripModel::invalidate);
}
}
