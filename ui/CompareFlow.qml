import QtQuick
import Glancelot

// C3 (F026): comparing two to four photos in the main window. This part is always there: how a comparison begins and ends, and what
// each command does meanwhile. CompareView.qml, which it loads for as long as photos are compared, shows them.
//
// No command may act on another photo than the selected one (the active pane). So Main.qml's invoke() asks takes() first, and every
// command of the registry is in one of the lists below. One that is in none of them does nothing (compare_panes_ui_tests finds it).
Item {
    id: flow
    required property var host
    required property var photoCanvas // the open photo's, which shows nothing meanwhile
    required property var grid
    required property var strip
    required property var notices   // showNotice(text, kind)
    readonly property var session: viewer.compare
    readonly property var view: loader.item
    readonly property int atMost: 4
    property var kept: null         // the photo that was open, and how it was shown

    // ---- what the commands do while photos are compared ----
    readonly property var onPanes: ({ "fit": "fit:shrink", "actual": "actual", "hold-actual": "actual", "zoom-in": "zoom-in", "zoom-out": "zoom-out", "rotate": "rotate" })
    readonly property var zooms: ({ "zoom-50": 0.5, "zoom-200": 2, "zoom-400": 4 })
    readonly property var steps: ({ "next": 1, "previous": -1 }) // the selected pane's photo
    readonly property var pans: ["pan-left", "pan-right", "pan-up", "pan-down"] // the selected pane's too; KeyboardPan.qml runs them
    // They take the file of the selected pane: some here in takes(), the others through Main's previewItem and the export's targets().
    readonly property var onFile: ["copy-path", "copy-file", "copy-image", "reveal-in-file-manager", "rename", "cut-selection", "copy-selection",
        "delete-selection", "delete-current-file", "export-selection",
        // C2A's marks, which CullingBar.qml gives to `viewer.culling.shown`: that is the selected photo while photos are compared.
        "rate-0", "rate-1", "rate-2", "rate-3", "rate-4", "rate-5", "flag-pick", "flag-reject", "flag-none", "label-red", "label-yellow", "label-green", "label-blue", "toggle-tag"]
    // They are about no photo, or they leave the comparison for another view, folder or tab.
    readonly property var asAlways: ["open", "palette", "settings", "fullscreen", "background", "exact-pixels", "grid", "frameless", "tree", "sort", "sort-reverse", "layout-lock", "layout-reset",
        "layout-preset-next", "view-preview", "view-grid", "view-combined", "combined-orientation", "open-terminal", "refresh", "add-to-favorites", "navigate-back",
        "navigate-forward", "next-folder", "previous-folder", "shortcuts-help", "storage-profile-auto", "storage-profile-ssd", "storage-profile-hdd", "storage-profile-network",
        "clear-filter", "toggle-filter-persistence", "new-folder", "paste", "clear-tags", "delete-current-folder", "focus-mode", "tab-new", "tab-close", "tab-next", "tab-previous",
        "tree-open-folder", "focus-path", "copy-folder-path", "paste-path", "open-diagnostics-folder", "kept-files", "workspace-restore", "kept-marks", "about", "quit", "reference-close",
        "monitor-settings", "monitor-identify", "monitor-move-output", "monitor-swap", "monitor-disable", "monitor-recover", "workspace-save", "workspace-apply", "workspace-reset",
        "pane-detach-tree", "pane-redock-tree", "pane-freeze-tree", "presentation-close", "presentation-fit", "presentation-view-rotate", "presentation-view-actual",
        "presentation-view-zoom-in", "presentation-view-zoom-out", "presentation-view-pan-left", "presentation-view-pan-right", "presentation-view-pan-up", "presentation-view-pan-down",
        "presentation-view-linked", "presentation-view-reference",
        "compare-pane-right", "compare-pane-left", "compare-next-photo", "compare-previous-photo", "compare-swap", "compare-link", "compare-open", "compare-remove-pane", "compare-close"]
    // They would act on the grid's selection, which can't be seen, or on the photo that is open, which may not be the selected one.
    readonly property var notNow: ["compare", "compare-with-current", "arrange-panes", "filmstrip", "select-all", "clear-selection", "invert-selection", "grid-zoom-in", "grid-zoom-out",
        "grid-zoom-reset", "grid-open", "grid-up", "grid-select-all", "view-details", "filter", "toggle-metadata", "animation-toggle-play-pause", "animation-next-frame",
        "animation-previous-frame", "animation-speed-up", "animation-speed-down", "animation-toggle-loop", "reference-pin", "slideshow", "slideshow-slower", "slideshow-faster",
        "zoom-lock", "navigator", "monitor-enable", "pane-detach-grid", "pane-redock-grid", "pane-freeze-grid", "pane-detach-preview", "pane-redock-preview", "pane-freeze-preview",
        "pane-detach-metadata", "pane-redock-metadata", "pane-freeze-metadata", "presentation-toggle", "presentation-mirror", "presentation-pin", "presentation-compare", "next-unreviewed",
        "filter-marks", "delete-rejected", "delete-shown", "copy-shown", "cut-shown", "copy-shown-paths"]
    function useOf(id) {
        return onPanes[id] !== undefined || zooms[id] !== undefined || steps[id] !== undefined || pans.indexOf(id) >= 0 ? "panes" : onFile.indexOf(id) >= 0 ? "file"
            : asAlways.indexOf(id) >= 0 ? "always" : notNow.indexOf(id) >= 0 ? "not" : ""
    }
    // Why a command can't run while photos are compared; empty if it can.
    function blockedReason(id) {
        const use = useOf(id)
        if (use === "panes" || use === "always") return ""
        if (use !== "file") return id === "compare" || id === "compare-with-current" ? qsTr("These photos are being compared already. Close the comparison (Esc) to choose others.")
                                                                                : qsTr("This doesn't work while you compare photos. Close the comparison first (Esc).")
        if (host.focusRegion === "tree" && ["delete-selection", "rename", "cut-selection", "copy-selection"].indexOf(id) >= 0) return "" // the folder there
        if (session.activePath.length === 0) return qsTr("The selected photo isn't shown. Wait for it, or select another one.")
        const canvas = canvasAt(session.activePane)
        if (canvas && canvas.photoHeldBack && id !== "reveal-in-file-manager" && id !== "export-selection") return host.heldBackText // D3
        if (id === "copy-image" && host.pathKey(session.activePath) !== host.pathKey(viewer.filePath)) return qsTr("Open this photo on its own first (Enter), then copy it.")
        return ""
    }
    // Runs what a command means here. False: it runs as always.
    function takes(id) {
        const reason = blockedReason(id)
        if (reason.length) { say(reason); return true }
        const pane = shownCanvas()
        if (onPanes[id] !== undefined) session.command(onPanes[id])
        else if (zooms[id] !== undefined) { if (pane) pane.zoomTo(zooms[id]) }
        else if (steps[id] !== undefined) step(steps[id])
        else if (id === "copy-path" || id === "copy-file") copy(id)
        else if (id === "reveal-in-file-manager") viewer.revealInFileManager(session.activePath)
        else return false
        return true
    }
    function canvasAt(pane) { const item = view ? view.paneAt(pane) : null; return item ? item.photo : null }
    function copy(id) {
        if (view) view.heard = "" // a second copy gives the same answer, and is told again
        if (id === "copy-path") viewer.copyFilePath([session.activePath]); else host.copyFiles([session.activePath], host.previewSeen())
    }
    // The selected photo's. While all move together and it isn't shown, another one's: the rest follow that as well.
    function shownCanvas() {
        if (shows(session.activePane)) return canvasAt(session.activePane)
        const other = session.linked ? shownCanvases() : []
        return other.length ? other[0] : null
    }
    function shows(pane) { return session.candidates.length > pane && session.candidates[pane].state === "ready" }
    function shownCanvases() { return view ? view.taken.filter(pane => shows(pane)).map(pane => canvasAt(pane)).filter(item => item) : [] }
    function hold(key) { const pane = shownCanvas(); if (pane) pane.beginHold(pane.width / 2, pane.height / 2, key) }
    readonly property string selectedName: host.comparing && session.candidates.length > session.activePane ? session.candidates[session.activePane].name : ""

    // ---- choosing photos ----
    // What is selected where the person is. One photo more than can be compared is enough to know that there are too many.
    function chosen() {
        if (strip.menuPath.length) return strip.isMarked(strip.menuPath) ? strip.marked : [strip.menuPath]
        if (strip.visible && strip.marked.length) return strip.marked
        const found = []
        if (host.paneAvailable("grid")) for (const path of grid.deletionTargets()) {
            if (fileGrid.kindAt(fileGrid.rowOf(path)) === "image") found.push(path)
            if (found.length > atMost) break
        }
        return found
    }
    // Where the person is: a pane with a window of its own shows such a text itself.
    function say(text) { if (host.detachedHosts[host.keysHost]) host.showSplitMessage(text); else notices.showNotice(text, "info") }
    function compareSelected() {
        const paths = chosen()
        if (paths.length > atMost) say(qsTr("You can compare up to 4 photos. Select fewer, then compare them."))
        else if (paths.length < 2) say(host.paneAvailable("grid") ? qsTr("Select 2 to 4 photos to compare them (Ctrl+click adds one).")
                                                                 : qsTr("Select 2 to 4 photos in the grid to compare them, or Ctrl+click them in the filmstrip."))
        else begin(paths)
    }
    function compareWithOpen() {
        const open = viewer.filePath
        if (open.length === 0 || viewer.imageWidth === 0) { say(qsTr("Open a photo first. Then select the photos to compare it with.")); return }
        const others = chosen().filter(path => host.pathKey(path) !== host.pathKey(open))
        if (others.length === 0) say(qsTr("Select 1 to 3 other photos to compare with the open one."))
        else if (others.length >= atMost) say(qsTr("You can compare up to 4 photos. Select no more than 3 to compare with the open one."))
        else begin([open].concat(others))
    }
    function begin(paths) {
        if (host.isDetached("grid") || host.isDetached("preview")) { say(qsTr("Put the grid and the preview back into this window to compare photos.")); return }
        host.stopSlideshow()
        host.layoutEditing = false
        photoCanvas.endLoupe()
        kept = { path: viewer.filePath, view: photoCanvas.viewState() }
        strip.marked = []
        paneLayout.setContentMode(paths.length === 2 ? "compare2" : "compare4") // the view is there when this returns
        if (view) session.paneEdge = view.paneEdge(paths.length)
        if (!view || !session.start(paths)) {
            kept = null
            paneLayout.exitCompare()
            say(qsTr("These photos can't be compared now. Select them again."))
            return
        }
        host.wakeHud()
        Qt.callLater(host.focusContent)
    }

    // ---- while it lasts ----
    function step(direction) { if (!session.step(direction)) say(direction > 0 ? qsTr("There is no later photo in this folder to show here.") : qsTr("There is no earlier photo in this folder to show here.")) }
    // Never a file operation. The last photo stays, so that pressing Delete once too often doesn't reach the grid, where it deletes.
    function remove(pane) {
        if (session.photoCount > 1) session.remove(pane)
        else say(qsTr("This is the last photo. Press Esc to close the comparison, or Enter to open the photo."))
    }
    function swap() {
        if (!view || view.taken.length < 2) return
        const at = view.taken.indexOf(session.activePane)
        session.swap(session.activePane, view.taken[(at + 1) % view.taken.length])
    }
    function openAlone(pane) {
        const row = session.candidates[pane]
        if (!row || row.path.length === 0) return
        const there = viewer.isCurrentImage(row.path) // it comes back as it was, and nothing is decoded again
        session.end()
        if (!there) viewer.open(row.path)
        host.showCanvas()
    }
    function enter(pane) { // Enter, and the button under a message
        const row = session.candidates[pane], canvas = canvasAt(pane)
        if (!row) return
        if (canvas && canvas.photoLeftOut) { canvas.tryPhotoAgain(); return } // D3: what its own button does
        if (row.state === "failed" || row.state === "refused") session.retry(pane)
        else if (row.state === "ready" || (row.state === "tooLarge" && row.opens !== false)) openAlone(pane)
    }
    function focusPane() { if (view) view.focusPane() }
    // E4: a folder that was asked for meanwhile and can't be reached. The place where the window says so otherwise is behind the photos.
    readonly property string folderError: viewer.directoryError
    onFolderErrorChanged: if (host.comparing && folderError.length) say(folderError)

    Loader { // the textures go with it
        id: loader
        objectName: "compareLoader"
        anchors.fill: parent
    }
    readonly property bool shown: host.comparing
    onShownChanged: if (shown) loader.setSource("CompareView.qml", { flow: flow, most: paneLayout.contentMode === "compare2" ? 2 : 4 }); else loader.source = ""
    Connections {
        target: viewer
        function onViewCommand(id) {
            if (id === "compare") flow.compareSelected()
            else if (id === "compare-with-current") flow.compareWithOpen()
            else if (!flow.session.open) return
            else if (id === "compare-pane-right" || id === "compare-pane-left") { if (flow.view) flow.view.go((id === "compare-pane-right") === !flow.host.rtl ? 1 : -1) }
            else if (id === "compare-next-photo" || id === "compare-previous-photo") flow.step(id === "compare-next-photo" ? 1 : -1)
            else if (id === "compare-swap") flow.swap()
            else if (id === "compare-link") flow.session.linked = !flow.session.linked
            else if (id === "compare-open") flow.openAlone(flow.session.activePane)
            else if (id === "compare-remove-pane") flow.remove(flow.session.activePane)
            else if (id === "compare-close") flow.session.end()
        }
    }
    Connections {
        target: flow.session
        function onEnded() { // also by itself: another photo, folder or tab
            const before = flow.kept
            flow.kept = null
            paneLayout.exitCompare()
            Qt.callLater(() => {
                if (flow.host.comparing) return
                if (before && before.path === viewer.filePath && viewer.imageReady) flow.photoCanvas.setViewState(before.view)
                if (!flow.host.modalOpen) flow.host.focusContent()
            })
        }
    }
    Connections { // another view was chosen, or a preset
        target: paneLayout
        function onChanged() { if (flow.session.open && paneLayout.contentMode.indexOf("compare") !== 0) flow.session.end() }
    }
    Connections {
        target: flow.host.monitor
        function onChanged() { if (flow.session.open && (flow.host.isDetached("grid") || flow.host.isDetached("preview"))) flow.session.end() }
    }
}
