#include "restore_offer.hpp"
#include "display_text.hpp"
#include "fs_revision.hpp"
#include "glancelot/viewer_controller.hpp"
#include <QDir>
#include <QFileInfo>
#include <utility>

namespace glancelot {
RestoreOffer::RestoreOffer(ViewerController* viewer, Host host) : QObject(viewer), host_(std::move(host)) {
    connect(viewer, &ViewerController::stateChanged, this, &RestoreOffer::look);
}

void RestoreOffer::recovered(const recovery::ResumeState& previous) {
    forget();
    heard_ = true;
    if (!previous.priorDirty || !previous.hasPosition) return; // closed as usual, or nothing was open
    tabs_ = previous.tabs;
    active_ = previous.activeTab;
    if (tabs_.size() < 2) {
        tabs_ = {{previous.folder.isEmpty() ? QFileInfo(previous.image).absolutePath() : previous.folder, previous.image}};
        active_ = 0;
    }
    look();
}

void RestoreOffer::settingsReset(const QString& movedTo) {
    resetFile_ = QFileInfo(movedTo).fileName();
    emit changed();
}

void RestoreOffer::presetsAside(const QString& text) {
    presetsText_ = text;
    emit changed();
}
QString RestoreOffer::takePresetsText() { return std::exchange(presetsText_, {}); }

// The question comes once the person has arrived where they wanted to go, never while that is still being opened.
void RestoreOffer::look() {
    if (tabs_.isEmpty()) return; // nearly always
    const Now now = host_.now();
    if (now.safeMode || now.resumed) { forget(); return; }
    if (!now.explicitOpen || !now.atRest) return;
    const auto& last = tabs_.first();
    if (tabs_.size() == 1 && fs_watch::key(now.here.folder) == fs_watch::key(last.folder)
        && (last.image.isEmpty() || fs_watch::key(now.here.image) == fs_watch::key(last.image))) { forget(); return; } // they are there already
    if (available_) return;
    available_ = true;
    emit changed();
}

void RestoreOffer::forget() {
    tabs_.clear();
    active_ = 0;
    noRoom_ = false;
    if (std::exchange(available_, false)) emit changed();
}

void RestoreOffer::restore() {
    if (!available_) return;
    const auto tabs = tabs_;
    const int active = active_;
    forget(); // first, because the tabs that come tell everybody
    const auto left = host_.add(tabs, active);
    if (left.isEmpty()) return;
    tabs_ = left;
    active_ = int(qMax(qsizetype(0), left.indexOf(tabs.at(active))));
    available_ = noRoom_ = true;
    emit changed();
}

QString RestoreOffer::name() const {
    if (tabs_.isEmpty()) return {};
    const QString folder = tabs_.at(active_).folder, leaf = QFileInfo(folder).fileName();
    return glancelot::detail::displayName(leaf.isEmpty() ? QDir::toNativeSeparators(folder) : leaf); // a drive has no name
}
}
