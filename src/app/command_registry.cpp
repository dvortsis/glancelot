#include "glancelot/command_registry.hpp"
#include "binding_validation.hpp"
#include "key_rules.hpp"
#include <vector>
#include <utility>

namespace glancelot {
std::span<const Command> commandRegistry() {
// The controller may call before main from another translation unit. A local
// static is initialized on that first use, rather than exposing an empty span.
static const std::vector<Command> registry {
    {"open","Open image","Ctrl+O"}, {"next","Next image","Right",true,"canvas"}, {"previous","Previous image","Left",true,"canvas"},
    {"next-folder","Next folder","PgDown",false,"canvas"}, {"previous-folder","Previous folder","PgUp",false,"canvas"},
    {"palette","Find a command","Ctrl+Shift+P"}, {"settings","Settings","Ctrl+,"},
    {"fullscreen","Toggle fullscreen","F11"}, {"fit","Fit image (shrink only)","F",false,"canvas"},
    {"actual","Actual size (physical 1:1)","Ctrl+1",false,"canvas"}, {"zoom-in","Zoom in","+",true,"canvas"}, {"zoom-out","Zoom out","-",true,"canvas"},
    {"rotate","Rotate view clockwise","R",false,"canvas"}, {"background","Cycle canvas background","B",false,"canvas"},
    {"grid","Toggle folder grid","G"}, {"frameless","Toggle window frame","Ctrl+F11"}, {"filmstrip","Toggle filmstrip","T",false,"canvas"}, {"tree","Toggle folder tree","Ctrl+B"}, {"sort","Cycle file sort (name, modified, size, shuffle)","S"}, {"sort-reverse","Reverse file sort direction","Shift+S"},
    // Layout commands start unbound so existing users' shortcuts never collide.
    {"arrange-panes","Arrange panes",""}, {"layout-lock","Lock or unlock workspace layout",""}, {"layout-reset","Reset workspace layout",""},
    // Content modes (GRID-PREVIEW-01). Ctrl+Shift+G was free; saved maps that already use it keep their choice.
    {"view-preview","Show photo preview only",""}, {"view-grid","Show folder grid only",""},
    {"view-combined","Show grid and preview together","Ctrl+Shift+G"}, {"combined-orientation","Switch grid and preview side by side or stacked",""},
    {"reveal-in-file-manager", "Reveal in File Manager", "Ctrl+Alt+R"},
    {"open-terminal", "Open Terminal", "Ctrl+Alt+T"},
    {"copy-path", "Copy file path", "Ctrl+Shift+C"},
    {"copy-file", "Copy file", "Ctrl+C"},
    {"copy-image", "Copy image", "Ctrl+Alt+C"},
    {"select-all", "Select all items in grid", "", false, "workspace"},
    {"clear-selection", "Clear grid selection", "Ctrl+D", false, "workspace"},
    {"invert-selection", "Invert grid selection", "Ctrl+I", false, "workspace"},
    {"grid-zoom-in", "Zoom in thumbnails", "Ctrl+=", false, "workspace"},
    {"grid-zoom-out", "Zoom out thumbnails", "Ctrl+-", false, "workspace"},
    {"grid-zoom-reset", "Reset thumbnail size", "Ctrl+0", false, "workspace"},
    // FS-WATCH-01: workspace command; generic routing preserves text/modal precedence.
    {"refresh", "Refresh", "F5"},
    // FAVORITES-01 (F003)
    {"add-to-favorites", "Add current folder to favorites", ""},
    // FOLDER-HISTORY-01 (F001)
    {"navigate-back", "Go back to previous folder", "Alt+Left"},
    {"navigate-forward", "Go forward to next folder", "Alt+Right"},
    // SHORTCUTS-HELP-01 (F056)
    {"shortcuts-help", "Keyboard shortcuts cheat sheet", "F1"},
    // IO-01 Storage Profile Commands
    {"storage-profile-auto", "Set storage profile to Auto", ""},
    {"storage-profile-ssd", "Set storage profile to SSD (Maximum concurrency)", ""},
    {"storage-profile-hdd", "Set storage profile to HDD (Serialized background I/O)", ""},
    {"storage-profile-network", "Set storage profile to Network (Throttled I/O)", ""},
    // FILTER-01
    {"filter", "Filter folder files", "Ctrl+F"},
    {"clear-filter", "Clear active filter", ""},
    {"toggle-filter-persistence", "Toggle filter persistence", ""},
    // META-HUD-01 (META-01 / UX-04)
    {"toggle-metadata", "Toggle metadata inspector", "I", false, "workspace"},
    // ANIM-01 (ADV-06 / FMT-03 / F036)
    {"animation-toggle-play-pause", "Play or pause animation", "Space", false, "canvas"},
    {"animation-next-frame", "Step to next frame / page", ".", true, "canvas"},
    {"animation-previous-frame", "Step to previous frame / page", ",", true, "canvas"},
    {"animation-speed-up", "Increase animation speed", "]", true, "canvas"},
    {"animation-speed-down", "Decrease animation speed", "[", true, "canvas"},
    {"animation-toggle-loop", "Toggle animation loop", "", false, "canvas"},
    // RENAME-01 (F018)
    {"rename", "Rename current file or folder", "F2"},
    {"new-folder", "Create new folder", "Ctrl+Shift+N"},
    // COPY-MOVE-01 (F020)
    {"cut-selection", "Cut selected files", "Ctrl+X"},
    {"copy-selection", "Copy selected files", ""},
    {"paste", "Paste files to current folder", "Ctrl+V"},
    // MONITOR-OUTPUT-01 (UX-10 / COLOR-01 / VIEW-04 / PERF-04 / SYS-02)
    // MONITOR-CUSTOM-01: routes share the registry and scope predicates.
    {"presentation-view-rotate", "Presentation: Rotate clockwise", ""},
    {"monitor-settings", "Displays and workspaces", ""},
    {"monitor-identify", "Identify displays", ""},
    {"monitor-move-output", "Move presentation to display", ""},
    {"monitor-swap", "Swap controller and presentation", ""},
    {"monitor-enable", "Enable presentation output", ""},
    {"monitor-disable", "Disable presentation output", ""},
    {"monitor-recover", "Recover all panes to controller", ""},
    {"workspace-save", "Save workspace preset", ""},
    {"workspace-apply", "Apply workspace preset", ""},
    {"workspace-reset", "Reset monitor workspace preferences", ""},
    {"pane-detach-tree", "Detach tree pane", ""},
    {"pane-redock-tree", "Re-dock tree pane", ""},
    {"pane-freeze-tree", "Freeze or unfreeze tree pane", ""},
    {"pane-detach-grid", "Detach grid pane", ""},
    {"pane-redock-grid", "Re-dock grid pane", ""},
    {"pane-freeze-grid", "Freeze or unfreeze grid pane", ""},
    {"pane-detach-preview", "Detach preview pane", ""},
    {"pane-redock-preview", "Re-dock preview pane", ""},
    {"pane-freeze-preview", "Freeze or unfreeze preview pane", ""},
    {"pane-detach-metadata", "Detach metadata pane", ""},
    {"pane-redock-metadata", "Re-dock metadata pane", ""},
    {"pane-freeze-metadata", "Freeze or unfreeze metadata pane", ""},
    {"presentation-toggle", "Toggle second display presentation", "F8"},
    {"presentation-mirror", "Presentation: Mirror current photo", ""},
    {"presentation-pin", "Presentation: Pin current photo", ""},
    {"presentation-compare", "Presentation: Comparison mode", ""},
    {"presentation-close", "Close presentation display", ""},
    {"presentation-fit", "Presentation: Cycle fit mode for this display", "Ctrl+Alt+F"},
    // MONITOR-OUTPUT-01 core correction: output viewport; never modifies the controller canvas.
    {"presentation-view-actual", "Presentation: Actual physical pixel size", ""},
    {"presentation-view-zoom-in", "Presentation: Zoom in", ""},
    {"presentation-view-zoom-out", "Presentation: Zoom out", ""},
    {"presentation-view-pan-left", "Presentation: Pan left", ""},
    {"presentation-view-pan-right", "Presentation: Pan right", ""},
    {"presentation-view-pan-up", "Presentation: Pan up", ""},
    {"presentation-view-pan-down", "Presentation: Pan down", ""},
    {"presentation-view-linked", "Presentation: Toggle linked comparison viewports", ""},
    {"presentation-view-reference", "Presentation: Switch active comparison viewport", ""},
#ifdef Q_OS_WIN
    {"delete-selection","Move selected items to the Recycle Bin","Delete"},
    {"delete-current-file","Move current photo to the Recycle Bin","Ctrl+Delete"},
    {"delete-current-folder","Move current folder to the Recycle Bin","Ctrl+Shift+Delete"},
#else
    {"delete-selection","Move selected items to the Trash","Delete"},
    {"delete-current-file","Move current photo to the Trash","Ctrl+Delete"},
    {"delete-current-folder","Move current folder to the Trash","Ctrl+Shift+Delete"},
#endif
    // INPUT-02: hold lifecycle, per-pane commands and context-menu routes. Keys the grid and tree handle themselves
    // (Enter, Backspace, Ctrl+A) stay unbound here; the menus show those fixed keys.
    {"hold-actual","Show actual size while held","Z",false,"canvas",true},
    // F037: presets (physical scale), zoom lock and the navigator overview. Unbound until the user asks.
    {"zoom-50","Zoom to 50%","",false,"canvas"}, {"zoom-200","Zoom to 200%","",false,"canvas"}, {"zoom-400","Zoom to 400%","",false,"canvas"},
    // F031 slideshow: advances only after the current photo has shown; any manual step, Escape, a modal or focus loss ends it.
    // F040: pin the current photo in its own window to compare against while browsing; pinning again replaces it.
    {"reference-pin","Pin this photo in a reference window","",false,"canvas"}, {"reference-close","Close the reference window","",false,"global"},
    // F049: content-only focus mode (session state; the saved layout is untouched).
    {"focus-mode","Focus mode: hide bars and panels","",false,"global"},
    {"layout-preset-next","Next layout preset","",false,"global"},
    // F015 tabs (shape A)
    {"tab-new","New tab","",false,"global"}, {"tab-close","Close tab","",false,"global"}, {"tab-next","Next tab","",false,"global"}, {"tab-previous","Previous tab","",false,"global"},
    // F009: details (list) mode for the folder grid; session state.
    {"view-details","Folder grid: details or thumbnails","",false,"grid"},
    {"slideshow","Start or stop the slideshow","",false,"canvas"}, {"slideshow-slower","Slideshow: longer per photo","",false,"canvas"},
    {"slideshow-faster","Slideshow: shorter per photo","",false,"canvas"},
    {"zoom-lock","Keep zoom when changing photos","",false,"canvas"}, {"navigator","Show or hide the zoom navigator","",false,"canvas"},
    // VIEW-05-07 (VIEW-07)
    {"exact-pixels","Enlarged photos: smooth or exact pixels","E",false,"canvas"},
    {"grid-open","Open the selected item","",false,"grid"}, {"grid-up","Up one folder","",false,"grid"},
    {"grid-select-all","Select all items","",false,"grid"},
    {"tree-open-folder","Open the focused folder","",false,"tree"},
    // C3 (F026): photos side by side. Enter, Delete, Backspace and Escape belong to the view (Main.qml's fixedKeys and keyTable).
    {"compare","Compare the selected photos","Alt+C",false,"workspace"},
    {"compare-with-current","Compare the selection with the open photo","Alt+Shift+C",false,"workspace"},
    {"compare-pane-right","Compare: go to the photo on the right","Right",false,"compare"},
    {"compare-pane-left","Compare: go to the photo on the left","Left",false,"compare"},
    {"compare-next-photo","Compare: show the next photo of the folder here","PgDown",false,"compare"},
    {"compare-previous-photo","Compare: show the previous photo of the folder here","PgUp",false,"compare"},
    {"compare-swap","Compare: swap places with the next photo","W",false,"compare"},
    {"compare-link","Compare: move all photos together, or each on its own","L",false,"compare"},
    {"compare-open","Compare: open this photo on its own","",false,"compare"},
    {"compare-remove-pane","Compare: remove this photo (the file stays)","",false,"compare"},
    {"compare-close","Close the comparison","",false,"compare"},
    {"focus-path","Edit the folder path","",false,"global"}, {"copy-folder-path","Copy the folder path","",false,"global"},
    // KEYBOARD-PAN: a zoomed photo, in the photo view, beside the grid and in a comparison. The grid has Shift+arrow for its selection.
    {"pan-left","Pan left","Shift+Left",true,"canvas"}, {"pan-right","Pan right","Shift+Right",true,"canvas"},
    {"pan-up","Pan up","Shift+Up",true,"canvas"}, {"pan-down","Pan down","Shift+Down",true,"canvas"},
    // B3 (F070)
    {"export-selection", "Export selection as CSV or path list", "Ctrl+Shift+E"},
    {"paste-path","Go to the folder path on the clipboard","",false,"global"},
    // DIAG-OPEN-FOLDER (SYS-05)
    {"open-diagnostics-folder","Open diagnostics folder","",false,"global"},
    // B2-SLIM-B
    {"kept-files","Show files kept after an interruption","",false,"global"},
    // C2A (META-05): rating and sorting. They act on the photo on the canvas or on the grid's selection.
    {"rate-1","Rate 1 star","1",false,"workspace"}, {"rate-2","Rate 2 stars","2",false,"workspace"}, {"rate-3","Rate 3 stars","3",false,"workspace"},
    {"rate-4","Rate 4 stars","4",false,"workspace"}, {"rate-5","Rate 5 stars","5",false,"workspace"}, {"rate-0","Remove the stars","0",false,"workspace"},
    {"flag-pick","Mark as pick","P",false,"workspace"}, {"flag-reject","Mark as rejected","X",false,"workspace"},
    {"flag-none","Remove pick or rejection","U",false,"workspace"},
    {"label-red","Add or remove the red label","6",false,"workspace"}, {"label-yellow","Add or remove the yellow label","7",false,"workspace"},
    {"label-green","Add or remove the green label","8",false,"workspace"}, {"label-blue","Add or remove the blue label","9",false,"workspace"},
    {"next-unreviewed","Go to the next unreviewed photo","N",false,"workspace"},
    // C2B: a tag for as long as the app runs. Insert is free in every pane, types nothing into a name search, and is what file managers use
    // for it. Space plays an animation.
    {"toggle-tag","Tag the photo for this session, or remove the tag","Insert",false,"workspace"},
    {"filter-marks","Show only tagged, picked, rejected, unreviewed or rated photos","Ctrl+Shift+M",false,"workspace"},
    {"clear-tags","Remove all tags of this session","",false,"workspace"},
#ifdef Q_OS_WIN
    {"delete-rejected","Move the rejected photos to the Recycle Bin","Ctrl+Backspace",false,"workspace"},
    {"delete-shown","Move all photos that the filter shows to the Recycle Bin","",false,"workspace"},
#else
    {"delete-rejected","Move the rejected photos to the Trash","Ctrl+Backspace",false,"workspace"},
    {"delete-shown","Move all photos that the filter shows to the Trash","",false,"workspace"},
#endif
    {"copy-shown","Copy all photos that the filter shows","",false,"workspace"},
    {"cut-shown","Cut all photos that the filter shows","",false,"workspace"},
    {"copy-shown-paths","Copy the paths of all photos that the filter shows","",false,"workspace"},
    // ABOUT-PAGE
    {"about","About Glancelot","",false,"global"},
    // B9 (F057)
    {"workspace-restore","Restore tabs after an interruption","",false,"global"},
    // MARKS-AT-FORCED-EXIT
    {"kept-marks","Marks that weren't saved","",false,"global"},
    {"quit","Quit","Ctrl+Q"}
};
    return {registry.data(),registry.size()};
}

BindingResolution resolveCommandBindings(const QJsonObject& saved) {
    const auto stored=bindings::migratedBindings(saved);
    using bindings::bindingsCollide;
    const auto registry=commandRegistry();
    QJsonObject defaultBindings;
    for (const auto& command: registry) defaultBindings[QString::fromStdString(command.id)] = QString::fromStdString(command.defaultBinding);
    auto candidate=defaultBindings;
    for (auto it=stored.begin();it!=stored.end();++it) {
        if (candidate.contains(it.key()) && it.value().isString()) candidate[it.key()]=QKeySequence::fromString(it.value().toString(),QKeySequence::PortableText).toString(QKeySequence::PortableText);
    }
    // A command added after the settings file was written gets its default only if that key is still free;
    // otherwise the user's explicit choice wins and the new command starts unassigned.
    for (auto it=candidate.begin();it!=candidate.end();++it) {
        if (stored.contains(it.key()) || it.value().toString().isEmpty()) continue;
        for (auto other=stored.begin();other!=stored.end();++other) {
            if (other.key()!=it.key() && candidate.contains(other.key()) && bindingsCollide(other.key(),QKeySequence::fromString(candidate.value(other.key()).toString(),QKeySequence::PortableText),it.key(),QKeySequence::fromString(it.value().toString(),QKeySequence::PortableText))) { it.value()=QString(); break; }
        }
    }
    // IN-01: an older "Shift+!" gets the name that a key press has now (key_rules.hpp), unless a command already has that one. The file
    // keeps its text. "?" belongs to the window: an old "Shift+?" stays as it is, which no press matches, and a "?" counts as no shortcut.
    for (auto it=candidate.begin();it!=candidate.end();++it) {
        const auto old=QKeySequence::fromString(it.value().toString(),QKeySequence::PortableText),now=keys::saved(old);
        if (keys::takenByTheWindow(old)) { it.value()=QString(); continue; }
        bool free=now!=old && !keys::takenByTheWindow(now);
        for (auto other=candidate.begin();free && other!=candidate.end();++other)
            free=other.key()==it.key() || !bindingsCollide(other.key(),QKeySequence::fromString(other.value().toString(),QKeySequence::PortableText),it.key(),now);
        if (free) it.value()=now.toString(QKeySequence::PortableText);
    }
    BindingResolution result;
    result.valid=bindings::usableBindings(candidate);
    result.effective=std::move(candidate);
    if(!result.valid)result.error="Saved shortcuts conflict or use reserved Escape; default shortcuts are active. Reset shortcuts in Settings to repair them.";
    return result;
}
}
