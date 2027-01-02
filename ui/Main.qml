import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQml.Models
import Glancelot

ApplicationWindow {
    id: app
    objectName: "viewerWindow"
    width: 1180
    height: 780
    minimumWidth: 540
    minimumHeight: 360
    visible: true
    title: comparing ? qsTr("%1 — Glancelot").arg(qsTr("Comparing photos")) : viewer.fileName ? qsTr("%1 — Glancelot").arg(displayNames.of(viewer.fileName)) : "Glancelot" // the product name stays as is
    color: Theme.background
    // F054: layouts mirror when the application layout direction is right-to-left (Arabic, Hebrew, Persian, Urdu locales).
    readonly property bool rtl: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.enabled: rtl
    LayoutMirroring.childrenInherit: true
    property bool frameless: false
    property bool hudVisible: true
    property int presetCursor: -1           // F049: the last preset the cycle command applied
    // F049: each cycle-command press is a request; presetPendingRequest is the press whose write still waits for the
    // settings file (0: none). Only that write's own outcome reaches the main window (see the Connections below).
    property int presetRequest: 0
    property int presetPendingRequest: 0
    property bool focusMode: false          // F049: content only; Escape or the command returns the bars
    property bool navigatorOn: false        // F037 zoom navigator overview
    property rect navRect: Qt.rect(0, 0, 0, 0) // the visible part of the photo, in source pixels
    property bool gridMode: false
    property bool layoutEditing: false
    property var resizePreview: ({})
    // ---- GRID-PREVIEW-01 content modes. `gridMode` keeps meaning "grid only" and mirrors paneLayout.contentMode,
    // so the existing grid toggle, Escape and tests keep their behaviour; combined mode shows grid and preview.
    readonly property bool combinedMode: paneLayout.contentMode === "combined" && !gridMode
    readonly property bool comparing: paneLayout.contentMode.indexOf("compare") === 0 // C3: CompareFlow is in charge
    property string focusedPane: "grid"        // combined mode: the content pane that owns keys
    property real splitDrag: -1                // transient split ratio while the handle is dragged (never persisted)
    // Both view: what the preview shows. "opened": the viewer's photo, and the grid's cursor goes to it whenever it is listed.
    // "cursor": the item under the grid's cursor. The controller's photoOpened and the grid's cursorMoved set it, whichever came
    // last. Without an open photo it is "cursor"; the photo on its own (Photo view) counts as opened.
    property string previewSource: "cursor"
    readonly property bool previewFollowsCursor: previewSource === "cursor"
    property string splitMessage: ""
    readonly property bool modeCompact: width < 760 || !topPanel.horizontalBar || topPanel.yieldLevel > 0 || topPanel.modeSpace < modeSelector.implicitWidth + barGridtopbar.columnSpacing
    readonly property var contentModes: [
        { id: "preview", command: "view-preview", label: qsTr("Photo"), icon: "image", tip: qsTr("Photo only") },
        { id: "grid", command: "view-grid", label: qsTr("Grid"), icon: "grid", tip: qsTr("Folder grid only") },
        { id: "combined", command: "view-combined", label: qsTr("Both"), icon: "split", tip: qsTr("Grid and photo together") }
    ]
    // Explicit state of the combined preview: "" shows the decoded photo; "loading" keeps the canvas under a delayed
    // indicator; every other state covers the canvas so a stale photo is never presented as the cursor's item.
    readonly property string previewState: {
        if (!combinedMode) return openFailed ? "failed" : ""
        const follow = previewFollowsCursor && paneAvailable("grid") && !cursorWaits()
        if (follow) {
            if (viewer.recovery.asking && viewer.recovery.waitingFolder.length) return "loading-folder" // E4: what is on screen stays until the next folder is there
            if (fileGrid.directory.length === 0) return "no-folder"
            const grid = photoGrid.stateName
            if (grid === "loading") return "loading-folder"
            if (grid === "nomatch" || grid === "marks") return "empty" // nothing to preview either; the detail says why
            if (grid === "inaccessible" || grid === "empty") return grid
            const row = fileGrid.cursorRow, count = fileGrid.count
            if (row < 0 || row >= count) return "none"
            const kind = fileGrid.kindAt(row)
            if (kind === "folder") return "folder"
            if (kind !== "image") return "unsupported"
            if (pathKey(viewer.filePath) !== pathKey(fileGrid.pathAt(row)) || (viewer.loading && !openFailed)) return "loading"
            return viewer.imageReady || viewer.imageWidth > 0 ? "" : "failed"
        }
        if (viewer.filePath.length === 0) return viewer.directory.length === 0 && fileGrid.directory.length === 0 ? "no-folder" : "none"
        if (viewer.loading && !openFailed) return "loading"
        return viewer.imageReady || viewer.imageWidth > 0 ? "" : "failed"
    }
    // Who judges how sharp a RAW file is must know that the picture is only its preview. It is said where that photo is on screen,
    // before any message, so that none takes its place. Only RAW files are ever shown in the tier "preview".
    readonly property bool rawPreviewShown: !gridMode && paneAvailable("preview") && previewState === "" && viewer.imageReady && viewer.imageTier === "preview"
    function withRawPreview(text) { return !rawPreviewShown ? text : text.length > 0 ? qsTr("RAW preview · %1").arg(text) : qsTr("RAW preview") }
    // FAILED-OPEN-CLEAR: the file that could not be opened and why. The reason is kept here because a later note replaces
    // viewer.status. A re-read of the same file keeps the error until it succeeds, so the canvas never blinks.
    property string failurePath: ""
    property string failureStatus: ""
    readonly property string failureReason: {
        const item = viewer.recovery.formatItem // E4: a format that this copy can't read isn't the file's fault
        if (item.length && capabilityModel && capabilityModel.decoderSummary !== undefined && capabilityModel.support(item) === "unsupported")
            return fillText(qsTr("This copy of Glancelot can't open %1 photos, because the part that reads them is missing. Install Glancelot again, or open another photo."), [capabilityModel.item(item).label])
        return plainStatus(failureStatus)
    }
    readonly property bool openFailed: failurePath.length > 0 && failurePath === viewer.filePath && !viewer.imageReady && viewer.imageWidth === 0
    // The photo on screen changed on disk and the new version cannot be read: the picture stays, under this message.
    property string changedPath: ""
    property string changedStatus: ""
    readonly property bool changedUnread: changedPath.length > 0 && changedPath === viewer.filePath && !viewer.imageReady && viewer.imageWidth > 0
    // CLOUD-FILES: the photo whose content is being downloaded. Escape stops that before anything else.
    property string fetchPath: ""
    readonly property bool fetching: viewer.loading && fetchPath.length > 0 && fetchPath === viewer.filePath
    // Where this window shows the download. Messages with a place at the bottom stay above it. Null: nowhere here.
    readonly property var downloadRect: progressBox.downloading && !isDetached("preview") ? Qt.rect(progressBox.boxX, progressBox.boxY, progressBox.width, progressBox.height) : null
    function stopDownload() {
        if (!fetching || comparing || gridMode && !isDetached("preview")) return false // where it doesn't show, Escape does what it always does
        stopSlideshow(); viewer.trigger("stop-download")
        return true
    }
    property real keptZoom: 0 // zoom lock: the magnification from before a failed open, for the next photo that opens
    readonly property var pictureCommands: ["fit", "actual", "zoom-in", "zoom-out", "rotate", "zoom-50", "zoom-200", "zoom-400", "hold-actual"]
    // Only after a failed open: while a photo loads, or with none open, keys and chords work as always.
    function needsPicture(id) { return openFailed && !comparing && pictureCommands.indexOf(id) >= 0 }
    function plainStatus(text) { return text.replace(/^Safe mode · /, "") }
    function noteFailure() { failureStatus = viewer.status; failurePath = viewer.filePath }
    Connections {
        target: viewer
        function onViewCommand(id) {
            if (id === "open-failed") {
                if (canvas.zoomLock && viewer.imageWidth > 0 && canvas.fitMode === "") app.keptZoom = canvas.zoom
                app.noteFailure()
            } else if (id === "fetch-begins") {
                app.failurePath = ""; app.fetchPath = viewer.filePath
                if (!app.focusMode && !app.slideshowOn) app.wakeHud() // now, so that the Stop button doesn't move for them later
            } else if (id === "fetch-ends") app.fetchPath = ""
            else if (id === "reload-failed") { app.changedStatus = viewer.status; app.changedPath = viewer.filePath }
        }
        function onStateChanged() {
            if (!viewer.loading) app.fetchPath = "" // a download that was stopped or failed is over too
            if (app.changedPath.length && (viewer.imageReady || viewer.filePath !== app.changedPath)) app.changedPath = ""
        }
    }
    // The message belongs to that photo. In the Both view the preview may show another item, or none. A re-read of the photo
    // ("loading") keeps the message, so it does not blink.
    readonly property bool changedShown: changedUnread && paneAvailable("preview") && (previewState === "" || (previewState === "loading" && pathKey(previewSubject) === pathKey(changedPath)))
    // INCOMPLETE-PHOTO: what is missing of the photo on screen. It goes and comes with that photo, and with the bars while a
    // slideshow runs or only the photo is shown. The two messages that ask for something have the place first.
    readonly property bool incompleteShown: viewer.recovery.incomplete && !changedUnread && !viewer.recovery.folderLost && !gridMode && !comparing
        && paneAvailable("preview") && (hudVisible || !(slideshowOn || focusMode))
        && (previewState === "" || (previewState === "loading" && pathKey(previewSubject) === pathKey(viewer.filePath)))
    readonly property string previewSubject: combinedMode && previewFollowsCursor && paneAvailable("grid") && fileGrid.cursorRow >= 0 && !cursorWaits() ? fileGrid.pathAt(fileGrid.cursorRow) : viewer.filePath
    function pathKey(path) { const p = String(path).replace(/\\/g, "/"); return Qt.platform.os === "windows" ? p.toLowerCase() : p }
    function leafName(path) { const p = String(path).replace(/\\/g, "/").replace(/\/+$/, ""); return p.slice(p.lastIndexOf("/") + 1) }
    function shownName(path) { return displayNames.of(leafName(path)) } // for a text; what works with the name takes leafName()
    // What a file command acts on when the preview is the target: the item the preview shows or names, never the photo opened
    // before it. Empty while the preview shows no item. It is built from what the preview panel itself draws from.
    readonly property string previewItem: comparing ? viewer.compare.activePath : ["loading-folder", "no-folder", "inaccessible", "empty", "none"].indexOf(previewState) >= 0 ? "" : previewSubject
    function syncMode() {
        gridMode = paneLayout.contentMode === "grid"
        if (paneLayout.contentMode === "preview" && viewer.filePath.length) previewSource = "opened"
    }
    onGridModeChanged: { if (gridMode) stopSlideshow(); if (gridMode !== (paneLayout.contentMode === "grid")) paneLayout.setContentMode(gridMode ? "grid" : "preview") }
    onCombinedModeChanged: {
        previewDebounce.stop(); splitDrag = -1
        if (combinedMode) { focusedPane = "grid"; Qt.callLater(schedulePreview) }
    }
    Component.onCompleted: {
        syncMode()
        if (viewer.filePath.length && !viewer.loading && !viewer.imageReady && viewer.imageWidth === 0) noteFailure() // failed before the window loaded
    }
    Connections {
        target: paneLayout
        function onChanged() { app.syncMode(); if (paneLayout.locked) app.splitDrag = -1 }
    }
    function setContentMode(mode) {
        canvas.endLoupe()
        paneLayout.setContentMode(mode); syncMode(); wakeHud()
        Qt.callLater(focusContent)
    }
    function toggleOrientation() {
        const next = paneLayout.centerSplit.orientation === "vertical" ? "horizontal" : "vertical"
        if (!paneLayout.setCenterOrientation(next)) showSplitMessage(paneLayout.feedback)
        else if (!combinedMode) showSplitMessage(next === "vertical" ? qsTr("Grid and photo will be stacked in the Both view.") : qsTr("Grid and photo will sit side by side in the Both view."))
    }
    function showSplitMessage(text) { splitMessage = text; splitMessageTimer.restart() }
    // Moves keys between the grid and the preview. A pane revealed by the single-pane fallback becomes visible
    // with the binding update, so focus is retried once on the next turn.
    function focusPane(name) {
        focusedPane = name
        const go = () => { if (!app.combinedMode) return; if (name === "grid") photoGrid.focusGrid(); else canvas.forceActiveFocus(Qt.TabFocusReason) }
        go(); Qt.callLater(go)
    }
    // Tab in the Both view: photo, its message, a notice that stays, the divider, grid.
    function focusAfterPreview() { if (isDetached("preview") || !deleteFlow.focusNotice(Qt.TabFocusReason)) focusAfterNotice() }
    function focusAfterNotice() { if (splitHandle.visible) splitHandle.forceActiveFocus(Qt.TabFocusReason); else focusPane("grid") }
    function focusBeforeNotice() { if (!recoveryState.focusLast(Qt.BacktabFocusReason) && !changedNotice.focusText(Qt.BacktabFocusReason) && !leftOutPhoto.focusButton(Qt.BacktabFocusReason)) focusPane("preview") }
    // Over the photo lie, in the order of Tab: the button of a photo that is left out (D3), then the buttons under or over it (E4).
    function focusAfterLeftOut() { return recoveryState.focusFirst(Qt.TabFocusReason) || focusAfterPhoto() }
    function focusBackToPhoto() { if (!leftOutPhoto.focusButton(Qt.BacktabFocusReason)) canvas.forceActiveFocus(Qt.BacktabFocusReason) }
    // Tab from the photo, or from the last button over it. False: the window's own order goes on.
    function focusAfterPhoto() {
        if (combinedMode) { if (!changedNotice.focusText(Qt.TabFocusReason)) focusAfterPreview(); return true }
        if (!(viewer.filmstripVisible && filmstrip.count > 0)) return false
        hudVisible = true; hideHud.restart()
        Qt.callLater(filmstripPanel.focusCurrent)
        return true
    }
    // E4: the button that had the keys is gone. Somebody else who has them already keeps them.
    function keepKeys() {
        const item = inputFocusItem
        if (!modalOpen && (!item || !item.visible || item === contentItem || item === contentItem.parent || Object.keys(detachedHosts).some(id => detachedHosts[id] && (item === detachedHosts[id].contentItem || item === detachedHosts[id].contentItem.parent)))) focusContent()
    }
    onInputFocusItemChanged: {
        if (inputFocusItem) {
            const host = Object.keys(detachedHosts).find(hostHasKeys)
            if (host) keysHost = host
            else if (!modalOpen && (inputFocusItem === canvas || [photoGrid, treePanel, topPanel, filmstripPanel, bottomPanel, metadataPanel, changedNotice, recoveryState, leftOutPhoto, compareFlow].some(focusWithin))) keysHost = ""
            if (focusWithin(treePanel)) { focusRegion = "tree"; treeFocusItem = inputFocusItem }
            else if (focusWithin(photoGrid)) focusRegion = "grid"
            else if (inputFocusItem === canvas || focusWithin(compareFlow) || focusWithin(changedNotice) || focusWithin(recoveryState) || focusWithin(leftOutPhoto) || focusWithin(topPanel) || focusWithin(filmstripPanel) || focusWithin(bottomPanel) || focusWithin(metadataPanel)) focusRegion = "canvas"
            else if (host) focusRegion = host === "preview" ? "canvas" : host // a button of that window
            // Something in this window that belongs to no pane, such as the divider. The tree in its own window doesn't have the keys any more.
            else if (!modalOpen && focusRegion === "tree" && isDetached("tree")) focusRegion = gridScope ? "grid" : "canvas"
        }
        if (!combinedMode || !inputFocusItem) return
        if (focusWithin(photoGrid)) focusedPane = "grid"
        else if (inputFocusItem === canvas || focusWithin(changedNotice) || focusWithin(recoveryState) || focusWithin(leftOutPhoto)) focusedPane = "preview"
    }
    // Debounced so a held arrow key issues one decode for the item it stops on; the controller's generation drops
    // any result that a newer open has replaced.
    function cursorPhoto() {
        const row = fileGrid.cursorRow
        return combinedMode && previewFollowsCursor && paneAvailable("grid") && row >= 0
            && row < fileGrid.count && fileGrid.kindAt(row) === "image" ? fileGrid.pathAt(row) : ""
    }
    function cursorImage() { return viewer.directoryPending ? "" : cursorPhoto() }
    // E4: while a move of the person is open, the cursor opens nothing. Until that has ended the preview shows the photo that is open and
    // says so; commands act on that one.
    function cursorWaits() {
        const row = fileGrid.cursorRow
        return viewer.recovery.moving && viewer.filePath.length > 0 && row >= 0 && row < fileGrid.count && fileGrid.kindAt(row) === "image"
            && pathKey(fileGrid.pathAt(row)) !== pathKey(viewer.filePath)
    }
    Connections {
        target: viewer.recovery
        function onStayed() { if (viewer.filePath.length > 0) Qt.callLater(app.schedulePreview) }
    }
    // Also a photo whose changed file can't be read: its picture is still there, and opening it again would drop it.
    function previewHolds(path) { return pathKey(viewer.filePath) === pathKey(path) && (viewer.loading || viewer.imageReady || viewer.imageWidth > 0) }
    // The photo a person has put the cursor on. Only that is downloaded for the preview, if its content is only online: not the
    // one that the app puts the cursor on in a folder that opens, or after a delete. A pick while a folder is waited for is
    // remembered, and counts if the view stays here after all (onStayed).
    property string pickedPath: ""
    function pickPreview() { pickedPath = cursorPhoto(); schedulePreview() }
    function schedulePreview() {
        const path = cursorImage()
        if (path.length && !previewHolds(path)) { previewDebounce.restart(); return }
        previewDebounce.stop()
        if (viewer.directoryPending) return
        const picked = path.length > 0 && path === pickedPath
        pickedPath = ""
        if (picked) viewer.trigger("download-photo") // it is open already
    }
    Connections {
        target: fileGrid
        function onSelectionChanged() { Qt.callLater(app.schedulePreview) }
    }
    Connections {
        target: viewer
        function onStateChanged() {
            if (viewer.directoryPending) previewDebounce.stop() // a folder change discards a pending preview
            if (viewer.filePath.length === 0) app.previewSource = "cursor"
        }
        // A folder that the user enters from the grid opens its first photo too, behind the grid's own cursor. This doesn't clear
        // enteredFolder: if a photo opens there by itself again without a navigation (a subfolder stepped into is deleted), the
        // preview stays on the cursor's item too. Shown and taken agree either way.
        function onPhotoOpened(path, automatic) {
            const entered = photoGrid.enteredFolder
            if (!automatic || entered.length === 0 || app.pathKey(photoGrid.parentOf(path)) !== app.pathKey(entered)) app.previewSource = "opened"
        }
    }
    Timer {
        id: previewDebounce
        objectName: "previewDebounce"
        interval: 120
        onTriggered: {
            const path = app.cursorImage(), picked = path === app.pickedPath
            if (!path.length || app.previewHolds(path)) return
            app.pickedPath = ""
            viewer.preview(path, picked)
        }
    }
    Timer { id: splitMessageTimer; interval: 5000; onTriggered: app.splitMessage = "" }
    // F049: a preset whose write had to wait reports how it ended here too, not only in Settings. Only the end of that
    // write counts: "saved" (no message), "could not be saved" or "a newer saved layout was preserved". Any other layout
    // message (a refusal from Settings, say) means the write's own outcome will not come, so the request disarms silently.
    function presetWriteSaving(feedback) { return feedback === qsTranslate("Layout", "Saving layout preferences…") }
    function presetWriteOutcome(feedback) {
        return feedback === qsTranslate("Layout", "Layout changed for this session; settings could not be saved.")
            || feedback === qsTranslate("Layout", "Layout changed for this session; a newer saved layout was preserved.")
    }
    Connections {
        target: paneLayout
        enabled: app.presetPendingRequest > 0 && app.presetPendingRequest === app.presetRequest
        function onChanged() {
            const feedback = paneLayout.feedback
            if (app.presetWriteSaving(feedback)) return
            app.presetPendingRequest = 0; presetOutcomeTimer.stop()
            if (app.presetWriteOutcome(feedback)) app.showSplitMessage(feedback)
        }
    }
    // Bounds the wait: a write gives up after about four seconds, so a request still armed later is stale.
    Timer { id: presetOutcomeTimer; interval: 6000; onTriggered: app.presetPendingRequest = 0 }
    property bool previewLoadingShown: false
    onPreviewStateChanged: { previewLoadingShown = false; if (previewState === "loading") previewLoadingDelay.restart(); else previewLoadingDelay.stop() }
    Timer { id: previewLoadingDelay; interval: 200; onTriggered: app.previewLoadingShown = true }
    // ---- end GRID-PREVIEW-01 state
    // INFO-PANE-FIX: viewer.metadataVisible alone decides whether the docked inspector shows. The layout remembers it: a restart, a
    // preset or a reset brings its saved value, and a change is saved unless the layout is locked, when it lasts for the session.
    readonly property bool inspectorSaved: !!paneLayout.panes.metadata && paneLayout.panes.metadata.visible
    onInspectorSavedChanged: viewer.metadataVisible = inspectorSaved
    readonly property bool inspectorShown: viewer.metadataVisible || isDetached("metadata") // in its own window it always shows
    Connections {
        target: viewer
        function onMetadataVisibleChanged() {
            const pane = paneLayout.panes.metadata
            if (pane && pane.visible !== viewer.metadataVisible && !paneLayout.locked && !pane.frozen) paneLayout.setVisible("metadata", viewer.metadataVisible)
        }
    }
    function closeInspector() { // from the pane's own button, and from the Info command while the pane has its own window
        if (isDetached("metadata") && !monitor.redockPane("metadata")) return // a locked layout keeps the window
        viewer.metadataVisible = false; focusContent()
    }
    readonly property var workspace: {
        const state=JSON.parse(JSON.stringify(paneLayout.panes))
        // F054 right-to-left: the saved "left" and "right" mean the start and end side, so a mirrored window swaps them (display only).
        if(rtl)for(const id of Object.keys(state)){const r=state[id].region;if(r==="left")state[id].region="right";else if(r==="right")state[id].region="left"}
        // Content panes fill the center wherever they are saved. In the combined view the grid's saved edge decides
        // which side (left/top) or end (right/bottom) of the split it takes.
        const gridEdge=state.grid.region,gridOn=gridMode||combinedMode,previewOn=!gridMode
        state.grid.region="center";state.preview.region="center"
        const all=["topbar","statusbar","filmstrip","tree","preview","grid","metadata"]
        // shown: present whenever the HUD is awake. docked: stays up regardless of auto-hide and so reserves canvas
        // space. Auto-hiding bars overlay the photo (as before PANES-01) so the canvas never reflows with the HUD.
        // F049 focus mode: a session-only state that hides every bar and panel without touching the saved layout.
        const shown={tree:!focusMode&&(viewer.treeVisible||state.tree.frozen)&&state.tree.visible,
            topbar:!focusMode&&(state.topbar.visible||frameless), statusbar:!focusMode&&state.statusbar.visible&&!comparing,
            filmstrip:!focusMode&&state.filmstrip.visible&&!gridOn&&!comparing&&(viewer.filmstripVisible||state.filmstrip.frozen)&&filmstrip.count>0,
            metadata:!focusMode&&!!state.metadata&&viewer.metadataVisible&&!comparing,
            preview:previewOn,grid:gridOn}
        for (const id of ["tree","grid","preview","metadata"]) if(isDetached(id)) shown[id]=false
        // Beside a grid an open folder panel has its own space, pinned or not: over it, it would hide names, tiles and the way up.
        // Over a photo an unpinned one floats, so that the photo stays where it is.
        const treeHolds=viewer.treePinned||(shown.grid&&width>=720)
        const docked={tree:shown.tree&&(treeHolds||state.tree.frozen),
            topbar:shown.topbar&&(gridOn||comparing||state.topbar.frozen),
            statusbar:shown.statusbar&&(gridOn||state.statusbar.frozen),
            filmstrip:shown.filmstrip&&state.filmstrip.frozen,
            metadata:shown.metadata,
            preview:shown.preview,grid:shown.grid}
        const active={tree:shown.tree&&(docked.tree||hudVisible||frameless),
            topbar:shown.topbar&&(docked.topbar||hudVisible||frameless),
            statusbar:shown.statusbar&&(docked.statusbar||hudVisible),
            filmstrip:shown.filmstrip&&(docked.filmstrip||hudVisible||frameless),
            metadata:shown.metadata&&(docked.metadata||hudVisible),
            preview:shown.preview,grid:shown.grid}
        const ids=all.filter(id=>active[id])
        function horizontal(id) { return ["top","bottom"].indexOf(state[id].region)>=0 }
        function overlay(id) { return id==="tree"&&(width<720||!treeHolds)&&["left","right"].indexOf(state[id].region)>=0 }
        function minimum(id) {
            if(id==="topbar"||id==="statusbar")return horizontal(id)?48:200
            if(id==="tree")return 200
            if(id==="metadata")return 260
            if(id==="filmstrip")return horizontal(id)?68:100
            return 120
        }
        function group(list,horizontalAxis) { return list.filter(id=>state[id].region!=="center"&&!overlay(id)&&horizontal(id)===horizontalAxis) }
        const shownIds=all.filter(id=>shown[id])
        const reservedCenter=shownIds.some(id=>overlay(id))?320:120
        // Decided on the HUD-independent set so recovery cannot flip on and off with auto-hide.
        let recovered=group(shownIds,true).reduce((n,id)=>n+minimum(id),0)>height-120 || group(shownIds,false).reduce((n,id)=>n+minimum(id),0)>width-reservedCenter
        if(recovered) {
            const defaults={topbar:["top",0,48],statusbar:["bottom",0,48],filmstrip:["top",1,92],tree:["left",0,280],preview:["center",0,640],grid:["center",1,640],metadata:["right",0,320]}
            for(const id of Object.keys(defaults)) {
                state[id].region=defaults[id][0];state[id].order=defaults[id][1];state[id].extent=defaults[id][2]
            }
        }
        function preferred(id) { return Math.max(minimum(id),!recovered&&resizePreview[id]!==undefined?resizePreview[id]:state[id].extent) }
        // Stacks edge panes outward-in by order (ties keep the stable id order) and returns the remaining center.
        function place(list) {
            const extents={}
            for(const axis of [true,false]) {
                const members=group(list,axis),budget=axis?height-120:width-reservedCenter
                const base=members.reduce((n,id)=>n+minimum(id),0)
                const extra=members.reduce((n,id)=>n+preferred(id)-minimum(id),0)
                const scale=Math.min(1,Math.max(0,budget-base)/Math.max(1,extra))
                for(const id of members)extents[id]=minimum(id)+(preferred(id)-minimum(id))*scale
            }
            const bounds={x:0,y:0,width:width,height:height},rects={}
            // Docked panes stack outermost so they keep the place the canvas reserved for them while auto-hiding
            // bars come and go; within each group, saved order then the stable id order.
            const ordered=list.slice().sort((a,b)=>(docked[a]?0:1)-(docked[b]?0:1)||state[a].order-state[b].order||all.indexOf(a)-all.indexOf(b))
            for(const region of ["top","bottom","left","right"]) {
                for(const id of ordered.filter(id=>state[id].region===region&&!overlay(id))) {
                    const h=horizontal(id),extent=extents[id]
                    const rect={x:bounds.x,y:bounds.y,width:h?bounds.width:extent,height:h?extent:bounds.height}
                    if(region==="bottom")rect.y+=bounds.height-extent
                    if(region==="right")rect.x+=bounds.width-extent
                    rects[id]=rect
                    if(h){if(region==="top")bounds.y+=extent;bounds.height-=extent}
                    else{if(region==="left")bounds.x+=extent;bounds.width-=extent}
                }
            }
            return {rects:rects,bounds:bounds}
        }
        const live=place(ids),bounds=place(all.filter(id=>docked[id])).bounds
        const result=live.rects
        // The inspector keeps the height it has between the bars while they hide, so its text stays where it is. metadataBackdrop
        // fills the rest of its column.
        result._metadataColumn=Object.assign({},result.metadata||{x:0,y:0,width:0,height:0})
        if(result.metadata&&!horizontal("metadata")) { const steady=place(shownIds).rects.metadata; result.metadata=Object.assign({},result.metadata,{y:steady.y,height:steady.height}) }
        for(const id of ids.filter(id=>state[id].region==="center"))result[id]=Object.assign({},bounds)
        // Combined view (GRID-PREVIEW-01): split the center using the saved orientation and ratio (the grid's share).
        // Minimum extents win; a center too small for the saved orientation tries the other one, then shows
        // only the focused pane. These fallbacks are display-only and are never persisted.
        const split={fallback:"",orientation:"",gridFirst:gridEdge!=="right"&&gridEdge!=="bottom",origin:0,lead:0,total:0,gridShare:0.5,
            handle:{x:0,y:0,width:0,height:0}}
        if(combinedMode&&result.grid&&result.preview) {
            const mins={grid:{width:280,height:200},preview:{width:240,height:160}}
            const fits=o=>o==="horizontal"?bounds.width>=mins.grid.width+mins.preview.width&&bounds.height>=mins.grid.height
                :bounds.height>=mins.grid.height+mins.preview.height&&bounds.width>=mins.grid.width
            let o=paneLayout.centerSplit.orientation==="vertical"?"vertical":"horizontal"
            if(!fits(o)) { const other=o==="horizontal"?"vertical":"horizontal"; o=fits(other)?other:""; split.fallback=o.length?"reoriented":"single" }
            if(o.length) {
                const h=o==="horizontal",first=split.gridFirst?"grid":"preview",second=split.gridFirst?"preview":"grid"
                const total=h?bounds.width:bounds.height,gridMin=h?mins.grid.width:mins.grid.height,previewMin=h?mins.preview.width:mins.preview.height
                // `ratio` is the grid's share, so moving the grid to the other edge keeps its size.
                const share=split.fallback===""&&splitDrag>=0?splitDrag:paneLayout.centerSplit.ratio
                const gridExtent=Math.round(Math.max(gridMin,Math.min(total-previewMin,total*share)))
                const lead=split.gridFirst?gridExtent:total-gridExtent
                split.gridShare=gridExtent/total
                result[first]=h?{x:bounds.x,y:bounds.y,width:lead,height:bounds.height}:{x:bounds.x,y:bounds.y,width:bounds.width,height:lead}
                result[second]=h?{x:bounds.x+lead,y:bounds.y,width:total-lead,height:bounds.height}:{x:bounds.x,y:bounds.y+lead,width:bounds.width,height:total-lead}
                split.handle=h?{x:bounds.x+lead-4,y:bounds.y,width:8,height:bounds.height}:{x:bounds.x,y:bounds.y+lead-4,width:bounds.width,height:8}
                split.orientation=o;split.origin=h?bounds.x:bounds.y;split.lead=lead;split.total=total
            } else result[focusedPane==="preview"?"grid":"preview"]={x:0,y:0,width:0,height:0}
        }
        // content: the canvas area minus an overlay tree. clear: what is unobstructed right now (also minus the
        // auto-hiding bars that are visible), for notices and toasts that must not cover controls.
        const contentId=gridMode||(combinedMode&&result.preview&&result.preview.width===0)?"grid":"preview"
        let content=Object.assign({},result[contentId]||bounds),clear=Object.assign({},live.bounds)
        function uncover(area,cover) {
            const intersection=Math.max(0,Math.min(area.x+area.width,cover.x+cover.width)-Math.max(area.x,cover.x))
            if(cover.y<area.y+area.height && cover.y+cover.height>area.y && intersection>0) {
                if(cover.x<=area.x)area.x+=intersection
                area.width-=intersection
            }
        }
        for(const id of ids.filter(id=>overlay(id))) {
            // Overlays sit beside the bars that are visible now, not only the docked ones.
            const area=live.bounds,extent=Math.min(preferred(id),Math.max(0,area.width-120))
            result[id]={x:state[id].region==="right"?area.x+area.width-extent:area.x,y:area.y,width:extent,height:area.height}
            uncover(content,result[id]);uncover(clear,result[id])
        }
        for(const id of Object.keys(active))if(!active[id])result[id]={x:0,y:0,width:0,height:0}
        result._state=state;result._recovered=recovered;result._content=content;result._clear=clear;result._split=split
        result._gridShown=gridOn&&result.grid.width>0&&result.grid.height>0
        result._previewShown=previewOn&&result.preview.width>0&&result.preview.height>0
        return result
    }
    // MONITOR-CUSTOM-01: migrate existing visual items; never duplicate models/decoders.
    readonly property var monitor: typeof monitorCustomization !== "undefined" ? monitorCustomization : null
    readonly property var capabilityModel: typeof capabilities !== "undefined" ? capabilities : null // D2
    property var detachedHosts: ({})
    property double monitorGeneration: 0
    readonly property var inputFocusItem: {
        for (const id of Object.keys(detachedHosts)) if(hostHasKeys(id)) return detachedHosts[id].activeFocusItem
        return app.activeFocusItem
    }
    // A detached window counts as active whenever this window is, because it belongs to it. Only the one with the keys has a focus item.
    function hostHasKeys(id) { const host = detachedHosts[id]; return !!host && host.active && host.activeFocusItem !== null }
    property string keysHost: "" // the detached pane that had the keys last, or "" for this window; a dialog here doesn't change it
    function isDetached(id) { return monitor && monitor.paneRoutes[id] && monitor.paneRoutes[id].detached === true }
    function paneAvailable(id) { return isDetached(id) || (id === "grid" ? workspace._gridShown : workspace._previewShown) }
    function paneRect(id) {
        const window=detachedHosts[id]
        if(isDetached(id) && window) return {x:0,y:0,width:window.paneContent.width,height:window.paneContent.height}
        return workspace[id]||{x:0,y:0,width:0,height:0}
    }
    function paneItems(id) {
        if(id === "tree") return [treePanel]
        if(id === "grid") return [photoGrid]
        if(id === "metadata") return [metadataPanel]
        return [previewVisuals]
    }
    property string pendingPaneFocus: ""
    function focusDetachedPane(id) {
        const window=detachedHosts[id]
        if(!window)return
        window.requestActivate()
        if(id === "tree")treePanel.focusList()
        else if(id === "grid")photoGrid.focusGrid()
        else if(id === "preview")canvas.forceActiveFocus(Qt.OtherFocusReason)
        else metadataPanel.forceActiveFocus(Qt.OtherFocusReason)
    }
    property bool closingWorkspace: false
    property var paneMigrationStates: ({})
    function rememberPaneView(id, destination) {
        const root=paneItems(id)[0], rows=[], work=[root]
        let visited=0
        while(work.length && visited++<256 && rows.length<16) {
            const item=work.pop()
            if(typeof item.contentY === "number" && typeof item.contentHeight === "number")rows.push({item:item,x:item.contentX,y:item.contentY})
            for(const child of item.children)if(work.length<256)work.push(child)
        }
        let focused=inputFocusItem, inside=false
        for(let item=focused;item;item=item.parent)if(item===root){inside=true;break}
        const states=Object.assign({},paneMigrationStates)
        states[id]={destination:destination,rows:rows,focused:inside?focused:null,media:viewer.filePath,directory:fileGrid.directory,cursor:fileGrid.cursorRow>=0?fileGrid.pathAt(fileGrid.cursorRow):""}
        paneMigrationStates=states;paneMigrationRestore.restart()
    }
    onWorkspaceChanged: if(Object.keys(paneMigrationStates).length)paneMigrationRestore.restart()
    Timer {
        id: paneMigrationRestore; interval: 16
        onTriggered: {
            const waiting=({})
            for(const id of Object.keys(app.paneMigrationStates)) {
                const state=app.paneMigrationStates[id], item=app.paneItems(id)[0]
                if(app.closingWorkspace || item.parent!==state.destination || state.media!==viewer.filePath || state.directory!==fileGrid.directory || state.cursor!==(fileGrid.cursorRow>=0?fileGrid.pathAt(fileGrid.cursorRow):""))continue
                if(!item.visible || item.width<=0 || item.height<=0){waiting[id]=state;continue}
                for(const row of state.rows)if(row.item){row.item.contentX=Math.max(row.item.originX||0,Math.min(row.x,row.item.contentWidth-row.item.width));row.item.contentY=Math.max(row.item.originY||0,Math.min(row.y,row.item.contentHeight-row.item.height))}
                if(state.focused && state.focused.visible && !app.modalOpen){if(app.isDetached(id)&&app.detachedHosts[id])app.detachedHosts[id].requestActivate();else app.requestActivate();state.focused.forceActiveFocus(Qt.OtherFocusReason)}
            }
            app.paneMigrationStates=waiting
        }
    }
    function syncDetachedPanes() {
        if(!monitor || closingWorkspace) return
        const hosts=Object.assign({},detachedHosts)
        for(const id of ["tree","grid","preview","metadata"]) {
            if(isDetached(id)) {
                if(!hosts[id]) hosts[id]=detachedPaneComponent.createObject(app,{appHost:app,customization:monitor,paneId:id})
                if(hosts[id]) {
                    for(const item of paneItems(id)) {
                        if(item.parent!==hosts[id].paneContent){rememberPaneView(id,hosts[id].paneContent);item.parent=hosts[id].paneContent}
                    }
                    hosts[id].visible=true
                    if(pendingPaneFocus === id && !modalOpen){ pendingPaneFocus=""; Qt.callLater(() => app.focusDetachedPane(id)) }
                }
            } else if(hosts[id]) {
                for(const item of paneItems(id))if(item.parent!==app.contentItem){rememberPaneView(id,app.contentItem);item.parent=app.contentItem}
                hosts[id].hide(); hosts[id].destroy(); delete hosts[id]
            }
        }
        detachedHosts=hosts
    }
    onClosing: close => {
        const unseen=canvas.windowIsBlind(app) // D3: a question can't be seen here, so the message of the graphics card says it (UnseenClosing.qml)
        if((unseen && unseenClosing.tooSoon()) || (!transferFlow.mayClose() && !(unseen && unseenClosing.mayClose()))) { close.accepted=false; return } // files are being moved: ask first
        if(!savingMarks.mayClose() && !(unseen && unseenClosing.mayCloseMarks())) { close.accepted=false; return } // C2A
        closingWorkspace=true;paneMigrationRestore.stop();paneMigrationStates=({})
        for(const id of Object.keys(detachedHosts)) {
            for(const item of paneItems(id)) item.parent=app.contentItem
            detachedHosts[id].hide(); detachedHosts[id].destroy()
        }
        detachedHosts=({}); viewer.closePresentation()
    }
    property bool viewportSyncQueued: false
    function queueViewportSync() {
        if(viewportSyncQueued||comparing)return // the presentation goes on showing the open photo as it was
        viewportSyncQueued=true
        Qt.callLater(() => { viewportSyncQueued=false; if(app.monitor)app.monitor.syncControllerViewport(canvas.viewState(),app.monitorGeneration) })
    }
    // E4: a folder that takes its time. The view stays as it is, and so it does after Escape.
    function waitingText() { const folder = viewer.recovery.waitingFolder; return fillText(qsTr("Opening %1… Press Esc to cancel."), [shownName(folder) || displayNames.of(folder)]) }
    function stopWaiting() {
        if (!viewer.recovery.waitingFolder.length) return false
        viewer.cancelDirectoryNavigation()
        return true
    }
    function escapeContent() {
        if(chordPending) { chordCancel(); return } // the first Escape only abandons the pending chord
        if(stopDownload()) return
        if(stopWaiting())return
        if(filmstripPanel.visible && filmstripPanel.marked.length) { filmstripPanel.marked=[]; return } // C3: they keep the bars open
        if(slideshowOn) { stopSlideshow(); return }
        if(comparing) { viewer.compare.end(); return }
        if(focusMode) { focusMode=false; return }
        canvas.endLoupe()
        if(layoutEditing) { layoutEditing=false; return }
        if(viewer.metadataVisible) { viewer.metadataVisible=false; return }
        if(gridMode)showCanvas()
        else if(combinedMode && focusedPane === "preview" && visibility !== Window.FullScreen)focusPane("grid")
        else if(visibility === Window.FullScreen)showNormal()
        else wakeHud()
    }
    Component { id: detachedPaneComponent; DetachedPaneHost {} }
    Item { Component.onCompleted: ToolTip.toolTip.contentItem.textFormat = Text.PlainText } // one tooltip serves every ToolTip.text in all windows; names and paths stay literal
    Connections {
        target: app.monitor
        function onChanged() { app.syncDetachedPanes(); app.queueViewportSync() }
        function onCommandRequested(id) { app.invoke(id) }
        function onControllerViewportRequested(state,generation) { if(generation === app.monitorGeneration) canvas.setViewState(state) }
        Component.onCompleted: Qt.callLater(app.syncDetachedPanes)
    }
    Connections {
        target: viewer.displayManager
        function onImageRouted(path,generation) { app.monitorGeneration=generation; app.queueViewportSync() }
    }
    Connections {
        target: canvas
        function onViewChanged() { app.queueViewportSync() }
    }
    MonitorSettings { id: monitorSettings; host: app; customization: app.monitor }

    function paneState(id) { return workspace._state[id] }

    readonly property bool editingText: inputFocusItem !== null && typeof inputFocusItem.selectAll === "function" && typeof inputFocusItem.text === "string"
    property bool modalOpen: monitorSettings.opened || monitorSettings.visible || settingsDialog.opened || settingsDialog.visible || settingsDialog.asking || openDialog.visible || deleteFlow.modal || shortcutsCheatSheet.opened || shortcutsCheatSheet.visible || (renameFlow && renameFlow.modal) || (exportFlow.status === Loader.Ready && exportFlow.item.modal) || transferFlow.modal || savingMarks.modal || keptMarks.modal || treePanel.modal || (restartReport.status === Loader.Ready && restartReport.item.modal)
    readonly property bool closesAfterSaving: savingMarks.waiting // C2A: from the click on close on, so a second before its dialog opens. The keys go on working. OpenRequests reads it.
    property real pointerX: width / 2
    property real pointerY: height / 2
    property real wheelRemainder: 0
    flags: Qt.Window | (frameless ? Qt.FramelessWindowHint : 0)
    font.family: Theme.fontFamily
    font.pixelSize: Theme.textBody
    // Basic-style controls that are not restyled individually (tool tips, busy states) read these roles.
    palette.window: Theme.surface
    palette.windowText: Theme.text
    palette.base: Theme.background
    palette.alternateBase: Theme.surface
    palette.text: Theme.text
    palette.button: Theme.surface
    palette.buttonText: Theme.text
    palette.brightText: Theme.textOnPrimary
    palette.highlight: Theme.primary
    palette.highlightedText: Theme.textOnPrimary
    palette.light: Theme.hover
    palette.midlight: Theme.hover
    palette.mid: Theme.border
    palette.dark: Theme.muted
    palette.shadow: Theme.scrim
    palette.placeholderText: Theme.muted
    palette.toolTipBase: Theme.text
    palette.toolTipText: Theme.background
    palette.link: Theme.primary

    // Leaving arrangement returns keyboard focus to content so no hidden grip keeps editing the layout.
    onLayoutEditingChanged: { if(layoutEditing)wakeHud();else { resizePreview=({}); if(!modalOpen)Qt.callLater(focusContent) } }
    Connections { target: paneLayout; function onChanged() { if(paneLayout.locked)app.resizePreview=({}) } }
    function wakeHud() { hudVisible = true; hideHud.restart() }
    function focusWithin(item) {
        for (let focused = inputFocusItem; focused; focused = focused.parent)
            if (focused === item) return true
        return false
    }
    // Explicit routes (toolbar, command search) run canvas commands in the combined view whatever pane has focus;
    // window shortcuts follow the focused pane (`gridScope`).
    property var commandTarget: null
    function invokeTarget(id,value) { commandTarget={id:id,value:value}; try { invoke(id) } finally { commandTarget=null } }
    function invoke(id) {
        if (comparing && compareFlow.takes(id)) return
        if (holdsBack(id)) { deleteFlow.showNotice(heldBackText, "info"); return } // in the photo view too, where there is no status bar
        if (!routeAllows(id)) { const reason=commandBlockedReason(id); if(reason.length)showSplitMessage(reason); return }
        if (slideshowOn && ["next", "previous", "next-folder", "previous-folder"].indexOf(id) >= 0) stopSlideshow()
        viewer.trigger(id); wakeHud(); if(modalOpen)app.requestActivate()
    }
    readonly property bool gridScope: detachedHosts.grid && keysHost === "grid" ? true : detachedHosts.preview && keysHost === "preview" ? false : gridMode || (combinedMode && focusedPane === "grid")
    function focusContent() { if (comparing) { requestActivate(); compareFlow.focusPane(); return } const id=gridScope ? "grid" : "preview"; if(detachedHosts[id])detachedHosts[id].requestActivate(); if (gridMode || (combinedMode && focusedPane === "grid")) photoGrid.focusGrid(); else canvas.forceActiveFocus() }
    // After a window that can open from anywhere: to the folder tree, if the keyboard was there before.
    function focusBack() {
        const item = treeFocusItem
        if (!treeHadKeys || !treePanel.visible || !item) { focusContent(); return }
        focusRegion = "tree" // right already before the other window is active
        focusDetachedPane("tree") // brings its own window to the front, if it has one
        item.forceActiveFocus(Qt.PopupFocusReason)
    }
    function showCanvas() {
        if (comparing) viewer.compare.end()
        if (combinedMode) { focusPane("preview"); wakeHud(); return }
        gridMode = false; canvas.forceActiveFocus(); wakeHud()
    }

    // ---- INPUT-02 scoped command input. Precedence, highest first: modal, text editing, the focused pane (grid, tree,
    // canvas), the workspace, global. A command's scope comes from the registry (`viewer.commands`).
    readonly property var commandInfo: {
        const table = ({})
        for (const command of viewer.commands) table[command.id] = command
        return table
    }
    // The pane that last held keyboard focus; popups and dialogs do not change it, so a context menu opened from the
    // tree still counts as the tree's.
    property string focusRegion: "canvas"
    property var treeFocusItem: null // what in the tree had the keys last
    property bool treeHadKeys: false // when the dialog opened; closing it first gives the focus to this window's own pane
    readonly property var scopeRank: ({ tree: 0, grid: 1, compare: 1, canvas: 2, workspace: 3, global: 4 })
    function scopeOf(id) { return commandInfo[id] ? commandInfo[id].scope : "global" }
    readonly property bool heldBack: leftOutPhoto.waiting // D3: no command acts on the file of a photo that nobody sees
    readonly property string heldBackText: qsTr("Wait until the photo is shown again.")
    function holdsBack(id) {
        return heldBack && (["delete-current-file", "copy-image", "copy-path", "copy-file"].indexOf(id) >= 0
            || (!gridScope && focusRegion !== "tree" && (["delete-selection", "rename", "cut-selection", "copy-selection"].indexOf(id) >= 0 || viewer.culling.isMark(id))))
    }
    function commandBlockedReason(id) {
        if(id.indexOf("pane-") === 0 && app.monitor) {
            const pane=id.split("-").slice(2).join("-")
            if(app.monitor.layoutLocked) return qsTr("Unlock the layout before changing panes.")
            if(id.indexOf("pane-freeze-") !== 0 && app.monitor.paneRoutes[pane] && app.monitor.paneRoutes[pane].frozen) return qsTr("Unfreeze the pane before moving it.")
        }
        if (id === "kept-files") { const kept = viewer.restartReport; return !kept || (kept.state === "ready" && kept.empty) ? qsTr("There are no kept files.") : "" }
        if (id === "workspace-restore") return viewer.workspaceRestore().available ? "" : qsTr("There are no tabs to restore.")
        if (holdsBack(id)) return heldBackText // D3
        if (id === "kept-marks") return viewer.culling.keptOffered ? "" : qsTr("There are no marks that wait to be saved.")
        if (id !== "delete-selection") return ""
        if (fileOperations.busy) return qsTr("Wait for the current move to the %1 to finish.").arg(deleteFlow.trashName)
        if (focusRegion === "tree" && treePanel.cursorIsRoot()) return qsTr("Drives can't be moved to the %1.").arg(deleteFlow.trashName)
        return ""
    }
    // The one rule for what delete, rename, cut and copy act on: what the pane with the keys shows. That is the folder under the
    // tree's cursor, the grid's selection (else its cursor), or the item in the preview. A pane that shows nothing gives nothing:
    // another pane's item is never taken instead, because cut and copy don't ask first.
    // `paths` is empty when there is nothing to act on; `current` is the one item a command for a single item takes.
    // A command from the grid's menu acts on what the menu was opened for (gridMenu.run).
    readonly property string actionPane: focusRegion === "tree" ? "tree" : gridScope ? "grid" : "preview"
    function actionTarget() { return photoGrid.menuChoice || targetIn(actionPane) }
    function targetIn(pane) {
        const none = { origin: "", folder: "", current: "", paths: [] }
        if (pane === "tree") {
            const treeFolder = treePanel.currentSelectedFolder()
            return treeFolder.length > 0 ? { origin: "tree", folder: "", current: treeFolder, paths: [treeFolder] } : none // none: a drive
        }
        if (pane === "grid") {
            const picked = paneAvailable("grid") ? photoGrid.deletionTargets() : []
            // Several ticked files and a cursor that isn't on the opened photo: there is no one item.
            const one = picked.length === 1 ? picked[0] : photoGrid.targetPath().length > 0 ? photoGrid.targetPath() : photoGrid.awaitsPhoto() && picked.length > 1 ? "" : picked[0]
            return picked.length > 0 ? { origin: "command", folder: fileGrid.directory, current: one, paths: picked } : none
        }
        return paneAvailable("preview") && previewItem.length > 0 ? { origin: "command", folder: viewer.directory, current: previewItem, paths: [previewItem] } : none
    }
    // The same for Copy path, Copy file, Show in folder and export, which change no file. So a pane in which nothing is chosen leaves it
    // to the next one: the tree, while the keys are in its favourites or its address, and the grid, if there is a preview beside it.
    function namingPane() {
        if (actionPane === "tree" && (targetIn("tree").paths.length > 0 || treePanel.cursorIsRoot())) return "tree" // a drive: nothing
        return gridScope && targetIn("grid").paths.length > 0 ? "grid" : "preview"
    }
    function namedTarget() { return photoGrid.menuChoice || targetIn(namingPane()) }
    // The files that pane showed under those paths, for the service to compare with what has the names when it gets there. Asked for
    // together with actionTarget(), before any question: a question can stay open for long. The tree only shows names.
    // For the photo on screen its picture counts, for other files the grid's pictures, then what the folder had.
    function actionSeen() { return photoGrid.menuChoice ? photoGrid.menuChoice.seen : seenIn(actionPane) }
    function seenIn(pane) { return pane === "tree" ? undefined : pane === "grid" ? gridSeen() : previewSeen() }
    function previewSeen() { return viewer.seenFiles(fileGrid.seenFiles()) }
    function gridSeen() { return combinedMode ? previewSeen() : fileGrid.seenFiles() }
    function namedSeen() { return photoGrid.menuChoice ? photoGrid.menuChoice.seen : seenIn(namingPane()) }
    function copyFiles(paths, seen) { // for Paste here, and for other programs
        if (viewer.copyFileUrls(paths)) transferFlow.copied(paths, seen)
        else if (!fileClipboard.ours()) transferFlow.letGo() // the list before it is gone too, and with it the marks of a cut
    }
    function nothingToTake() { deleteFlow.showNotice(qsTr("Select a file first.")) }
    // Whether the focused pane lets a command's key act. This one predicate gates shortcuts and context-menu rows.
    function scopeAllows(id) { return !commandBlockedReason(id).length && scopeFits(id) }
    function scopeFits(id) {
        if (needsPicture(id)) return false
        const scope = scopeOf(id)
        if (scope === "compare") return comparing && focusRegion !== "tree" // in the info panel's own window too
        if (comparing && id.indexOf("animation-") === 0) return false // the other keys that can't work say why (CompareFlow)
        // A pane's commands act only while that pane owns keys: a tree that has focus keeps the canvas and grid keys quiet.
        if (scope === "canvas") return !gridScope && focusRegion !== "tree"
        if (scope === "grid") return gridScope && paneAvailable("grid") && focusRegion !== "tree"
        if (scope === "tree") return focusRegion === "tree" && treePanel.visible
        // C2A: the marks are for the canvas and the grid alike. Whoever types a folder's name in the tree rates nothing by that.
        if (id === "next-unreviewed" || viewer.culling.isMark(id)) return focusRegion !== "tree"
        return true
    }
    // Explicit routes (toolbar, command search, menus) are looser than keys only in the combined view, where a canvas
    // command runs whichever pane has focus.
    function routeAllows(id) {
        if (commandBlockedReason(id).length || needsPicture(id) || (comparing && compareFlow.blockedReason(id).length)) return false
        const scope = scopeOf(id)
        if (scope === "compare") return comparing
        if (scope === "canvas") return !gridMode || isDetached("preview")
        if (scope === "grid") return paneAvailable("grid")
        if (scope === "tree") return treePanel.visible
        return true
    }
    // Visible text for a command that cannot run from an explicit route right now.
    function routeBlockedReason(id) {
        const blocked = commandBlockedReason(id) || (comparing ? compareFlow.blockedReason(id) : "")
        if (blocked.length) return blocked
        const scope = scopeOf(id)
        if (scope === "compare") return comparing ? "" : qsTr("Only while you compare photos")
        if (needsPicture(id) && (!gridMode || isDetached("preview"))) return qsTr("No photo is shown")
        return scope === "canvas" ? qsTr("Not in grid view") : scope === "grid" ? qsTr("Needs the folder grid") : scope === "tree" ? qsTr("Needs the folder tree") : ""
    }
    // Keys the grid and tree handle themselves are unbound commands; menus still show them.
    readonly property var fixedKeys: ({ "grid-open": "Enter", "grid-up": "Backspace", "grid-select-all": "Ctrl+A", "tree-open-folder": "Enter",
        "compare-open": "Enter", "compare-remove-pane": "Delete", "compare-close": "Esc" })
    function keyHint(id) { const info = commandInfo[id]; return info && info.binding.length ? info.binding : (fixedKeys[id] || "") }
    function commandLabel(id) { const info = commandInfo[id]; return info ? info.label : id }
    // Commands grouped by first key (singles and chord starters share one Shortcut per key) and by second key.
    readonly property var keyTable: {
        const firsts = ({}), seconds = ({})
        const add = (table, key, id) => { (table[key] = table[key] || []).push(id) }
        for (const command of viewer.commands) {
            if (command.steps.length === 1 || command.steps.length === 2) add(firsts, command.steps[0], command.id)
            if (command.steps.length === 2) add(seconds, command.steps[1], command.id)
        }
        // C3: while photos are compared, these keys take one out of the comparison and never reach a file.
        for (const step of [viewer.keyStep(Qt.Key_Delete, 0), viewer.keyStep(Qt.Key_Backspace, 0)]) add(firsts, step, "compare-remove-pane")
        return { firsts: firsts, seconds: seconds }
    }
    // Space and Enter press the button that the keyboard has gone to, whatever command has such a key. Buttons take no other key, and one
    // that was only clicked leaves these to the photo too.
    readonly property bool onButton: !!inputFocusItem && inputFocusItem.visualFocus === true && typeof inputFocusItem.toggle === "function"
    function pressesButton(step) { return onButton && (step === "Space" || step === "Return" || step === "Enter") }
    // The command a key reaches right now ("" when none): scope-allowed candidates, narrowest scope first. With
    // `firstStep`, only chords that started with it. Two scopes that are never active together may share a key.
    // A key whose command D3 holds back still reaches it if nothing else has the key: invoke() then says why nothing happens.
    function resolveKey(ids, firstStep) {
        let best = "", rank = 99, heldId = ""
        for (const id of ids) {
            const info = commandInfo[id]
            if (!info || (firstStep !== undefined && (info.steps.length !== 2 || info.steps[0] !== firstStep))
                || pressesButton(info.steps[firstStep === undefined ? 0 : 1])) continue
            if (!scopeAllows(id)) {
                if (!heldId.length && holdsBack(id) && scopeFits(id)) heldId = id
                continue
            }
            const value = scopeRank[info.scope] === undefined ? 4 : scopeRank[info.scope]
            if (value < rank) { best = id; rank = value }
        }
        return best || heldId
    }
    // QWindow considers the transient controller active together with a detached host.
    // Only one window may register an enabled copy of the shared key table.
    readonly property bool controllerOwnsKeys: {
        for(const id of Object.keys(detachedHosts))if(detachedHosts[id].active)return false
        return true
    }
    // The shortcut recorder (F051) owns every key while it records, so no window shortcut may fire meanwhile.
    readonly property bool recordingKey: activeFocusItem !== null && activeFocusItem.recordingShortcut === true
    readonly property bool keysLive: !modalOpen && !editingText && !recordingKey
    // Two-step chords: the first key arms a pending state that the second key completes. It ends after 1.5 s, on
    // Escape, on losing focus or when a modal opens; commands in the same scope never share the first key alone.
    property string chordFirst: ""
    readonly property bool chordPending: chordFirst.length > 0
    function chordCancel() { chordFirst = ""; chordTimer.stop() }
    // pressKey() and beginChord() are where every shortcut of a command ends up, in each window. Neither runs for a key that is still down.
    function beginChord(step) { if (viewer.culling.isLeftover()) return; chordFirst = step; chordTimer.restart(); wakeHud() }
    onChordPendingChanged: if (chordPending) hudVisible = true
    onFocusRegionChanged: chordCancel() // a chord started in one pane never finishes in another
    // True when this key press is a live registered key of a grid or tree command (or the second step of a chord that
    // started there or on a pane command). The panes yield exactly those keys, so a pane command remapped onto a native key
    // works; global commands remapped onto native pane keys still lose to the pane, as before (grid keys beat global remaps).
    function remapped(event) {
        const step = viewer.keyStep(event.key, event.modifiers)
        if (step.length === 0) return false
        // Registered printable chord steps precede grid type-to-search; global single-key bindings do not.
        // Space and native navigation keys retain their pane precedence unless explicitly remapped in a pane scope.
        const printable = event.key >= 0x21 && event.key <= 0x7e
                          && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
        const paneCommand = id => id.length > 0 && (scopeOf(id) === "grid" || scopeOf(id) === "tree"
            || (printable && (chordPending || commandInfo[id].steps.length === 2)))
        if (chordPending) return !!keyTable.seconds[step] && paneCommand(resolveKey(keyTable.seconds[step], chordFirst))
        if (!keyTable.firsts[step]) return false
        const id = resolveKey(keyTable.firsts[step])
        return paneCommand(id)
    }
    Timer { id: chordTimer; objectName: "chordTimer"; interval: 1500; onTriggered: app.chordFirst = "" }
    onKeysLiveChanged: if (!keysLive) chordCancel()
    // A key reached its command. Holds start here and end when the key is released (see ImageCanvas::beginHold).
    function pressKey(id) {
        if (viewer.culling.isLeftover()) return // the rest of a key that was held with Ctrl or Shift, or that held the view
        chordCancel()
        const info = commandInfo[id]
        if (info && info.hold) startHold(info); else { heldStep.begin(id); invoke(id) }
    }
    HeldStep { id: heldStep; objectName: "heldStep"; host: app }
    function startHold(info) {
        if (!routeAllows(info.id)) return
        if (info.id === "hold-actual") { if (comparing) compareFlow.hold(info.steps[0]); else canvas.beginHold(pointerX, pointerY, info.steps[0]); wakeHud() }
    }
    // Wheel matrix (IN-03): one action per modifier. Ctrl outranks Shift, which outranks Alt. Navigation accumulates
    // high-resolution deltas into 120-unit detents; zoom and pan are continuous.
    function wheelModifierName(modifiers) {
        if (modifiers & Qt.ControlModifier) return "ctrl"
        if (modifiers & Qt.ShiftModifier) return "shift"
        if (modifiers & Qt.AltModifier) return "alt"
        return "none"
    }
    // How far a wheel or a trackpad moves a photo, each way for itself. With Alt the system turns a wheel's movement sideways, and here back.
    function wheelPan(wheel, sideways) {
        const pixels = wheel.pixelDelta.x !== 0 || wheel.pixelDelta.y !== 0
        const across = pixels ? wheel.pixelDelta.x : wheel.angleDelta.x / 3, down = pixels ? wheel.pixelDelta.y : wheel.angleDelta.y / 3
        const x = wheel.modifiers & Qt.AltModifier ? down : across, y = wheel.modifiers & Qt.AltModifier ? across : down
        return sideways ? Qt.point(Math.abs(x) > Math.abs(y) ? x : y, 0) : Qt.point(x, y)
    }
    function handleWheel(wheel) {
        const action = viewer.wheelModifiers[wheelModifierName(wheel.modifiers)] || "navigate"
        const delta = wheel.angleDelta.y || wheel.angleDelta.x
        const pixel = wheel.pixelDelta.y || wheel.pixelDelta.x
        if (action !== "navigate") wheelRemainder = 0
        if (action === "zoom") canvas.zoomAt(Math.pow(1.0015, pixel !== 0 ? pixel * 3 : delta), wheel.x, wheel.y)
        else if (action === "pan-horizontal" || action === "pan") { const by = wheelPan(wheel, action === "pan-horizontal"); canvas.panBy(by.x, by.y) }
        else {
            wheelIdle.restart()
            const step = pixel !== 0 ? pixel * 2 : delta
            if (wheelRemainder !== 0 && (step > 0) !== (wheelRemainder > 0)) wheelRemainder = 0 // a reversal starts afresh
            wheelRemainder += step
            if (Math.abs(wheelRemainder) >= 120) stopSlideshow()
            while (wheelRemainder >= 120) { viewer.previous(); wheelRemainder -= 120 }
            while (wheelRemainder <= -120) { viewer.next(); wheelRemainder += 120 }
        }
    }
    // A partial detent does not wait for the next gesture.
    Timer { id: wheelIdle; interval: 400; onTriggered: app.wheelRemainder = 0 }
    // ---- F031 slideshow. The timer only advances once the current photo has shown (never a queue of steps), honours the
    // folder boundary mode (a stop boundary ends it) and ends on any manual navigation, Escape, a modal or focus loss.
    property bool slideshowOn: false
    property int slideshowSeconds: 5
    property int slideshowTabs: 1
    // A photo that cannot be shown (undecodable, or gone since the listing) counts as shown: its failure stays in the
    // status bar for a moment and the slideshow steps on. After this many such photos in a row (or a whole pass of a
    // short folder) nothing is playable, so it stops with a notice instead of cycling through errors forever. Five is
    // enough to ride out a run of damaged files without making a hopeless folder spin for minutes at slow paces.
    readonly property int slideshowFailureLimit: 5
    property int slideshowFailures: 0
    // Manual navigation ends the slideshow: another tab, or another folder that its own step did not cross into.
    property string slideshowDirectory: ""
    property int slideshowTab: 0
    property string slideshowStepFrom: "" // the photo a step left; non-empty from the request until the step has settled
    property bool slideshowSteps: false // while the slideshow asks for its next photo (src/app/open_requests.cpp)
    property bool slideshowLanding: false // a step landed and its photo has not shown yet; the pace counts from when it does
    function startSlideshow() {
        if (viewer.fileCount < 2 || gridMode) return
        slideshowFailures = 0; slideshowStepFrom = ""; slideshowLanding = false
        slideshowDirectory = viewer.directory; slideshowTab = viewer.activeTab; slideshowTabs = Math.max(1, viewer.tabs.length)
        slideshowOn = true; slideshowTimer.restart(); wakeHud()
    }
    function stopSlideshow() { slideshowOn = false; slideshowTimer.stop(); slideshowSkipTimer.stop() }
    function setSlideshowSeconds(seconds) { slideshowSeconds = Math.max(1, Math.min(60, seconds)); if (slideshowOn) slideshowTimer.restart() }
    function slideshowStep() { slideshowGo(false) }
    // `late`: the photo is still being downloaded, and the slideshow has waited for it long enough. The step ends the download.
    function slideshowGo(late) {
        // A step of its own that is still running (listing a big folder, walking many folders) is not a dead end: wait for it.
        if (!slideshowOn || (viewer.loading && !late) || viewer.navigating || app.modalOpen) return
        // No folder-size check here: under "continue" the slideshow legitimately passes through folders with one photo.
        // The failure bound is flat under "continue" and "stop" (it must not depend on the folder the step landed in) and
        // is one full pass of a short folder only when the slideshow loops that folder.
        const failureBound = viewer.boundaryMode === "loop" ? Math.max(2, Math.min(slideshowFailureLimit, viewer.fileCount)) : slideshowFailureLimit
        if (viewer.imageReady) slideshowFailures = 0
        else if (++slideshowFailures >= failureBound) {
            stopSlideshow()
            deleteFlow.showNotice(qsTr("Slideshow stopped: the last %1 photos could not be opened.").arg(slideshowFailures), "info")
            return
        }
        const from = viewer.filePath
        slideshowSteps = true; viewer.next(); slideshowSteps = false
        slideshowStepFrom = from // set once the step is requested, so no observation in between reads it as settled
    }
    function slideshowObserve() {
        if (!slideshowOn) return
        // A change of the active tab is navigation; closing some other tab only renumbers it (the tab count drops).
        const tabs = Math.max(1, viewer.tabs.length)
        if (viewer.activeTab !== slideshowTab) {
            if (tabs < slideshowTabs) slideshowTab = viewer.activeTab
            else { stopSlideshow(); return }
        }
        slideshowTabs = tabs
        if (pathKey(viewer.directory) !== pathKey(slideshowDirectory)) {
            if (!slideshowStepFrom.length) { stopSlideshow(); return } // not the slideshow's own step across a folder boundary
            slideshowDirectory = viewer.directory
        }
        // The step has settled (the controller says so): if the photo is still the one it left, it went nowhere, a true
        // boundary, and the slideshow ends. By path, not index: a step from the only photo of one folder to the only photo of
        // the next lands on the same index. Otherwise the step landed and the next one may follow.
        if (slideshowStepFrom.length && !viewer.navigating) {
            if (viewer.filePath === slideshowStepFrom) { stopSlideshow(); return }
            slideshowStepFrom = ""; slideshowLanding = true
        }
        // Each photo gets the full pace, counted from when it shows (or failed), however long its step took.
        if (slideshowLanding && !viewer.loading && !viewer.navigating) { slideshowLanding = false; slideshowTimer.restart() }
        // A settled failure is not waiting for anything: step on shortly instead of holding the error for a whole interval.
        if (!viewer.loading && !viewer.navigating && !viewer.imageReady && slideshowStepFrom.length === 0) slideshowSkipTimer.start()
    }
    Connections {
        target: viewer
        function onStateChanged() { app.slideshowObserve() }
        function onTabsChanged() { app.slideshowObserve() }
        // The controller announces a folder opened by hand. Only needed while the slideshow's own step runs: then the directory
        // change that follows cannot be told from that step's own. At any other time slideshowObserve sees it.
        function onViewCommand(id) { if (id === "explicit-navigation" && app.slideshowStepFrom.length) app.stopSlideshow() }
    }
    Timer {
        id: slideshowTimer
        objectName: "slideshowTimer"
        interval: app.slideshowSeconds * 1000
        repeat: true
        onTriggered: if (!slideshowSkipTimer.running) app.slideshowStep()
    }
    Timer { // the time of the slide and a little more
        objectName: "slideshowDownloadTimer"
        interval: app.slideshowSeconds * 1000 + 3000
        repeat: true
        running: app.slideshowOn && app.fetching
        onTriggered: app.slideshowGo(true)
    }
    Timer {
        id: slideshowSkipTimer
        objectName: "slideshowSkipTimer"
        interval: Math.min(app.slideshowSeconds * 1000, 1200)
        onTriggered: { app.slideshowStep(); if (app.slideshowOn) slideshowTimer.restart() }
    }
    function fuzzyMatch(text, query) {
        text = text.toLowerCase(); query = query.toLowerCase()
        let offset = 0
        for (let i = 0; i < query.length; ++i) {
            offset = text.indexOf(query[i], offset)
            if (offset < 0) return false
            ++offset
        }
        return true
    }
    // A tooltip with the command's current shortcut, when it has one: "Open a photo (Ctrl+O)". One translatable pattern,
    // so a language can place the key sequence where it reads naturally.
    function withShortcut(text, id) { const binding = viewer.bindingFor(id); return binding.length ? qsTr("%1 (%2)").arg(text).arg(binding) : text }
    // Fills %1..%9 of a translated pattern in one pass. Chained .arg() calls rescan the whole string each time, so a file
    // name that contains "%2" would be filled in by the next value; here a value is never searched for markers. (QML's
    // String.arg() takes a single value, so arg(a, b) is not available.) A marker with no value is left as written.
    function fillText(pattern, values) {
        return pattern.replace(/%([1-9])/g, (marker, n) => n <= values.length ? String(values[n - 1]) : marker)
    }
    // Kept for --show-themes: appearance now lives in Settings.
    function openThemes() { settingsDialog.openSection("appearance", false) }
    function openSettings(section, focusSearch) { settingsDialog.openSection(section || "appearance", focusSearch || false) }
    function openShortcutsHelp() { shortcutsCheatSheet.open() }
    function handleViewCommand(id) {
        canvas.endLoupe()
        if(app.monitor && id === "monitor-settings") { app.requestActivate(); monitorSettings.openPage(0,"") }
        else if(app.monitor && id === "monitor-identify") app.monitor.identifyDisplays()
        else if(app.monitor && id === "monitor-move-output") { if(commandTarget && commandTarget.id === id)app.monitor.moveOutput(commandTarget.value); else {app.requestActivate();monitorSettings.openPage(0,"")} }
        else if(app.monitor && id === "monitor-swap") app.monitor.swapControllerAndOutput()
        else if(app.monitor && id === "monitor-enable") { const target=app.monitor.outputOptions.displayId; if(viewer.displayManager.displays.some(d => d.id === target))viewer.openPresentation(target,viewer.presentationMode); else {app.requestActivate();monitorSettings.openPage(0,"")} }
        else if(app.monitor && id === "monitor-disable") viewer.closePresentation()
        else if(app.monitor && id === "monitor-recover") app.monitor.recoverToController()
        else if(app.monitor && (id === "workspace-save" || id === "workspace-apply" || id === "workspace-reset")) { app.requestActivate(); monitorSettings.openPage(3,"") }
        else if(app.monitor && id.indexOf("pane-detach-") === 0) { if(commandTarget && commandTarget.id === id) { pendingPaneFocus=id.slice(12); if(!app.monitor.detachPane(id.slice(12),commandTarget.value))pendingPaneFocus=""; } else {app.requestActivate();monitorSettings.openPage(2,id.slice(12))} }
        else if(app.monitor && id.indexOf("pane-redock-") === 0) app.monitor.redockPane(id.slice(12))
        else if(app.monitor && id.indexOf("pane-freeze-") === 0) app.monitor.setPaneFrozen(id.slice(12),!app.monitor.paneRoutes[id.slice(12)].frozen)
        else if (id === "grid") { gridMode = !gridMode; wakeHud(); if (!gridMode) canvas.forceActiveFocus() }
        else if (id === "open") openDialog.open()
        else if (id === "fullscreen") visibility = visibility === Window.FullScreen ? Window.Windowed : Window.FullScreen
        else if (id === "palette") settingsDialog.openSection("controls", true)
        else if (id === "settings") settingsDialog.openSection(settingsDialog.section, false)
        else if (id === "about") settingsDialog.openSection("about", false)
        else if (id === "shortcuts-help") shortcutsCheatSheet.open()
        else if (id === "fit") canvas.fit("shrink")
        else if (id === "actual") canvas.actualSize()
        else if (id === "zoom-in") canvas.zoomAt(1.25, pointerX, pointerY)
        else if (id === "zoom-out") canvas.zoomAt(0.8, pointerX, pointerY)
        else if (id === "rotate") canvas.rotateClockwise()
        else if (id === "background") canvas.cycleBackground()
        else if (id === "frameless") { frameless = !frameless; wakeHud() }
        else if (id === "arrange-panes") layoutEditing = true // a locked layout explains itself inside arrangement
        else if (id === "layout-lock") { paneLayout.locked = !paneLayout.locked; wakeHud() }
        else if (id === "layout-reset") settingsDialog.askReset("layout")
        else if (id === "view-preview" || id === "view-grid" || id === "view-combined") setContentMode(id.slice(5))
        // toggle-metadata, animation-* and presentation-* run once in ViewerController::trigger; here they only end the loupe.
        // EN-07: so do the ids a feature component handles in its own Connections on this signal: PhotoGrid, FolderTree (including
        // navigate-back/-forward), DeleteFlow, RenameFlow, TransferFlow and the exportFlow Loader.
        else if (id === "combined-orientation") toggleOrientation()
        // F040
        else if (id === "reference-pin") {
            if (capabilityModel && capabilityModel.referenceWindow === "unsupported") { // D2
                deleteFlow.showNotice(qsTr("This display system can't show a second window, so the reference photo can't open."), "alert")
                return
            }
            // A decoded photo that is still refused hit the image budget; the status says what stayed and what to free.
            if (!viewer.pinReference())
                deleteFlow.showNotice(viewer.imageReady ? viewer.status : qsTr("Open a photo first to pin it as a reference."), viewer.imageReady ? "alert" : "info")
        }
        else if (id === "reference-close") viewer.clearReference()
        // F049
        else if (id === "layout-preset-next") {
            const names = paneLayout.presetNames
            if (names.length === 0) return
            // Wait for a display transaction that is saving the layout, as Settings does: when it lands it would replace the preset.
            if (app.monitor && app.monitor.saving) { showSplitMessage(qsTr("Display preferences are saving. Apply the preset when they finish.")); return }
            presetCursor = (presetCursor + 1) % names.length
            const request = ++presetRequest // a newer press replaces any earlier one still waiting
            presetPendingRequest = 0; presetOutcomeTimer.stop()
            if (!paneLayout.applyPreset(names[presetCursor])) { showSplitMessage(paneLayout.feedback); return }
            const feedback = paneLayout.feedback
            if (presetWriteSaving(feedback)) { presetPendingRequest = request; presetOutcomeTimer.restart() }
            // An immediate outcome (a newer saved layout was preserved) is shown now, with the preset, and arms nothing.
            showSplitMessage(feedback.length && !presetWriteSaving(feedback) ? fillText(qsTr("Layout: %1. %2"), [names[presetCursor], feedback])
                                                                             : qsTr("Layout: %1").arg(names[presetCursor]))
        }
        else if (id === "toggle-metadata") { if (isDetached("metadata")) closeInspector() } // the controller toggled the docked pane
        else if (id === "focus-mode") { focusMode = !focusMode; wakeHud() }
        // F031
        else if (id === "slideshow") { if (slideshowOn) stopSlideshow(); else startSlideshow() }
        else if (id === "slideshow-slower") setSlideshowSeconds(slideshowSeconds + (slideshowSeconds >= 10 ? 5 : 1))
        else if (id === "slideshow-faster") setSlideshowSeconds(slideshowSeconds - (slideshowSeconds > 10 ? 5 : 1))
        // F037
        else if (id === "zoom-50") canvas.zoomTo(0.5)
        else if (id === "zoom-200") canvas.zoomTo(2)
        else if (id === "zoom-400") canvas.zoomTo(4)
        else if (id === "zoom-lock") { canvas.zoomLock = !canvas.zoomLock; wakeHud() }
        else if (id === "navigator") navigatorOn = !navigatorOn
        // VIEW-07: at actual size and below nothing on screen changes, so the notice says what the key did.
        else if (id === "exact-pixels") { viewer.exactPixels = !viewer.exactPixels; deleteFlow.showNotice(viewer.exactPixels ? qsTr("Enlarged photos show exact pixels.") : qsTr("Enlarged photos are smooth."), "info") }
        // INPUT-02
        else if (id === "hold-actual") canvas.actualSize() // reached without its key: nothing to release, so just show 1:1
        else if (id === "copy-image") {
            viewer.copyImageBitmap()
        }
        else if (id === "quit") close()
    }
    onActiveChanged: if (!active) { canvas.endLoupe(); chordCancel(); stopSlideshow() }
    onModalOpenChanged: {
        if (modalOpen) treeHadKeys = focusRegion === "tree"
        if(modalOpen){canvas.endLoupe();chordCancel();stopSlideshow();if(!treePanel.modal)app.requestActivate()} // the alias dialog is in the window of its tree
        else if(pendingPaneFocus.length){const pane=pendingPaneFocus;pendingPaneFocus="";Qt.callLater(() => app.focusDetachedPane(pane))}
    }
    Connections {
        target: viewer
        function onTreeShown() { app.hudVisible = true; hideHud.restart(); Qt.callLater(treePanel.focusList) }
    }
    Instantiator { // one Shortcut per first key; a chord starter arms the pending state instead of running
        objectName: "firstKeys"
        model: Object.keys(app.keyTable.firsts)
        delegate: Shortcut {
            required property string modelData
            sequence: modelData
            context: Qt.WindowShortcut
            autoRepeat: false
            enabled: app.controllerOwnsKeys && app.keysLive && !app.chordPending && app.resolveKey(app.keyTable.firsts[modelData]).length > 0
            onActivated: {
                const id = app.resolveKey(app.keyTable.firsts[modelData])
                if (id.length === 0) return
                if (app.commandInfo[id].steps.length === 2 && app.commandInfo[id].steps[0] === modelData) app.beginChord(modelData); else app.pressKey(id)
            }
        }
    }
    Instantiator { // second keys are live only while a chord is pending, so they never compete with single keys
        objectName: "secondKeys"
        model: Object.keys(app.keyTable.seconds)
        delegate: Shortcut {
            required property string modelData
            sequence: modelData
            context: Qt.WindowShortcut
            autoRepeat: false
            enabled: app.controllerOwnsKeys && app.keysLive && app.chordPending && app.resolveKey(app.keyTable.seconds[modelData], app.chordFirst).length > 0
            onActivated: app.pressKey(app.resolveKey(app.keyTable.seconds[modelData], app.chordFirst))
        }
    }
    Shortcut {
        sequence: "Escape"
        autoRepeat: false // one press is one step
        // Text fields own Escape (the address field reverts, then leaves arrangement itself).
        enabled: app.controllerOwnsKeys && !app.modalOpen && !app.editingText
        onActivated: app.escapeContent()
    }
    Shortcut {
        sequence: "?"
        context: Qt.WindowShortcut
        autoRepeat: false
        enabled: app.controllerOwnsKeys && !app.modalOpen && !app.editingText
        onActivated: app.openShortcutsHelp()
    }
    Timer {
        id: hideHud
        objectName: "hideHud"
        interval: 2400
        running: true
        onTriggered: {
            if (!app.layoutEditing && !app.gridMode && !app.combinedMode && !app.comparing && viewer.fileCount > 0 && !app.modalOpen && !app.chordPending && !topBar.hovered && !bottomHover.hovered && !app.focusWithin(topPanel) && !app.focusWithin(bottomPanel) && !filmstripPanel.keepOpen && !treePanel.keepOpen && !cullingBar.inUse
                && (!progressBox.downloading || app.focusMode || app.slideshowOn)) // else the Stop button would move when the pointer brings them back
                app.hudVisible = false
            else restart()
        }
    }
    // The name in the bars. A folder has its icon in front, inside the label's own box, so nothing beside the label moves for it.
    component NameLabel: Label {
        id: nameLabel
        property bool folder: false
        readonly property bool marked: folder && text.length > 0
        readonly property real iconRoom: marked ? Theme.iconSize + Theme.gapXs : 0
        readonly property real textLeft: leftPadding + (width - leftPadding - rightPadding - contentWidth) * (effectiveHorizontalAlignment === Text.AlignHCenter ? 0.5 : effectiveHorizontalAlignment === Text.AlignRight ? 1 : 0)
        textFormat: Text.PlainText
        elide: Text.ElideMiddle
        leftPadding: app.rtl ? 0 : iconRoom
        rightPadding: app.rtl ? iconRoom : 0
        Accessible.name: marked ? qsTr("Folder %1").arg(text) : text
        UiIcon {
            objectName: "nameFolderIcon"
            visible: nameLabel.marked
            name: "folder"
            color: nameLabel.color
            x: app.rtl ? nameLabel.textLeft + nameLabel.contentWidth + Theme.gapXs : nameLabel.textLeft - nameLabel.iconRoom
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    component BarLabel: Label {
        textFormat: Text.PlainText
        color: Theme.muted
        font.pixelSize: Theme.textSmall
        font.features: { "tnum": 1 }
        verticalAlignment: Text.AlignVCenter
    }
    // Window controls for the application-drawn title bar (frameless or full screen). Glyphs follow the active state
    // like a native caption: text when the window is active, muted when it is not.
    component WindowControl: UiButton {
        iconOnly: true
        foreground: dangerFilled ? Theme.background : (app.active ? Theme.text : Theme.muted)
    }
    // The application owns the title bar when there is no system one: frameless mode, or full screen.
    readonly property bool ownsTitleBar: frameless || visibility === Window.FullScreen
    function toggleMaximized() { if (visibility === Window.Maximized) showNormal(); else showMaximized() }
    component ModeMenuItem: MenuItem { // compact content-mode menu row: check, icon, name and its shortcut
        id: modeItem
        required property var mode
        readonly property bool current: paneLayout.contentMode === mode.id
        objectName: "contentModeItem-" + mode.id
        implicitHeight: Theme.controlHeight
        leftPadding: Theme.gapSm; rightPadding: Theme.gapSm
        text: mode.tip
        indicator: null
        Accessible.role: Accessible.MenuItem
        Accessible.checked: current
        onTriggered: app.invoke(mode.command)
        contentItem: RowLayout {
            spacing: Theme.gapSm
            UiIcon { name: "check"; color: Theme.primary; opacity: modeItem.current ? 1 : 0 }
            UiIcon { name: modeItem.mode.icon; color: Theme.text }
            Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: modeItem.mode.tip; color: Theme.text; font.pixelSize: Theme.textBody; elide: Text.ElideRight }
            Label {
                textFormat: Text.PlainText
                visible: text.length > 0
                text: (viewer.commands, viewer.bindingFor(modeItem.mode.command)) // re-read when bindings change
                color: Theme.muted
                font.family: Theme.monoFamily
                font.pixelSize: Theme.textSmall
            }
        }
        background: CommandMenuItem.Back { row: modeItem }
    }
    component BarDivider: Rectangle {
        implicitWidth: Theme.borderWidth
        implicitHeight: Theme.iconSize + Theme.gapXs
        color: Theme.border
        Layout.leftMargin: Theme.gapXs
        Layout.rightMargin: Theme.gapXs
    }

    Item {
        id: previewVisuals
        z: -4 // Stable controller layer survives native reparenting.
        anchors.fill: parent
        enabled: !app.comparing // behind the comparison nothing takes the keyboard
        ImageCanvas {
            id: canvas
            objectName: "canvas"
            backdrop: canvasBackdrop.choice; onBackdropPicked: choice => canvasBackdrop.choice = choice // kept over a restart; takes the place of the plain background below
            x: app.paneRect("preview").x; y: app.paneRect("preview").y
            width: app.paneRect("preview").width; height: app.paneRect("preview").height
            // None while photos are compared, which frees its texture. It stays visible for that, behind them.
            image: app.comparing ? null : viewer.animationController && viewer.animationController.active && !viewer.animationController.frameImage.isNull ? viewer.animationController.frameImage : viewer.photo
            background: "#191919" // photo backdrop, deliberately independent of the interface palette
            nearest: viewer.exactPixels
            focus: !app.gridMode
            visible: app.paneAvailable("preview")
            onSilentPhotoLeftOut: deleteFlow.showNotice(qsTr("The graphics card stopped each time it showed the photo on the other screen, so that screen leaves it out. To try again, open the photo here."), "alert")
            // Keyboard route into the auto-hiding filmstrip: Tab wakes the HUD and focuses the current photo's cell.
            // Shift+Tab: keyboard route into the folder tree (shows it when hidden).
            Keys.onBacktabPressed: event => {
                if (!viewer.treeVisible) viewer.treeVisible = true
                else { app.hudVisible = true; hideHud.restart(); Qt.callLater(treePanel.focusList) }
                event.accepted = true
            }
            // Combined view: F6 returns to the grid; Tab continues to the split handle (its keyboard resize), then the grid.
            Keys.onPressed: event => {
                if (app.combinedMode && event.key === Qt.Key_F6) { app.focusPane("grid"); event.accepted = true; return }
                else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) { app.openCanvasMenu(app.pointerX, app.pointerY); event.accepted = true; return }
                if (!event.isAutoRepeat && viewer.animationController && viewer.animationController.active) {
                    if (event.key === Qt.Key_Space && viewer.animationController.isAnimated) {
                        viewer.animationController.togglePlayPause()
                        event.accepted = true
                        return
                    }
                    if (event.key === Qt.Key_Period) {
                        viewer.animationController.nextFrame()
                        event.accepted = true
                        return
                    }
                    if (event.key === Qt.Key_Comma) {
                        viewer.animationController.previousFrame()
                        event.accepted = true
                        return
                    }
                    if (event.key === Qt.Key_BracketRight) {
                        viewer.animationController.setSpeed(viewer.animationController.speed * 1.5)
                        event.accepted = true
                        return
                    }
                    if (event.key === Qt.Key_BracketLeft) {
                        viewer.animationController.setSpeed(viewer.animationController.speed / 1.5)
                        event.accepted = true
                        return
                    }
                }
            }
            // A handler for one key takes it unless it says otherwise; without the strip Tab goes on.
            Keys.onTabPressed: event => event.accepted = leftOutPhoto.focusButton(Qt.TabFocusReason) || app.focusAfterLeftOut()
            Accessible.name: qsTr("Photo canvas")
            Accessible.description: app.openFailed ? app.fillText(qsTr("%1. %2"), [displayNames.of(viewer.fileName), app.failureReason]) : viewer.fileName.length ? app.fillText(qsTr("%1, %2 by %3 pixels"), [displayNames.of(viewer.fileName), viewer.imageWidth, viewer.imageHeight]) : qsTr("Open or drop a photo to begin")
        }
        Binding {
            target: viewer.animationController
            property: "visible"
            value: canvas.visible && !app.comparing && canvas.Window.visibility !== Window.Hidden && canvas.Window.visibility !== Window.Minimized && Qt.application.state !== Qt.ApplicationSuspended
        }
        AnimationBar {
            id: animationBar
            anchors.horizontalCenter: canvas.horizontalCenter
            anchors.bottom: canvas.bottom
            anchors.bottomMargin: Theme.gapLg
            z: 20
            visible: viewer.animationController && viewer.animationController.active && app.paneAvailable("preview") && !app.gridMode && !previewLoadingPanel.downloading
        }
        LeftOutPhoto {
            id: leftOutPhoto
            view: canvas; covered: previewLoadingPanel.downloading; photoName: app.leafName(app.previewItem); z: 21
            leave: forward => { if (forward) return app.focusAfterLeftOut(); canvas.forceActiveFocus(Qt.BacktabFocusReason); return true }
        }
        MouseArea {
            id: interaction
            objectName: "canvasPointer"
            visible: app.paneAvailable("preview")
            anchors.fill: canvas
            acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton | Qt.BackButton | Qt.ForwardButton
            hoverEnabled: true
            property real lastX: 0
            property real lastY: 0
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.ArrowCursor
            onPositionChanged: mouse => {
                app.pointerX = mouse.x; app.pointerY = mouse.y
                if (pressed && !(pressedButtons & Qt.RightButton)) canvas.panBy(mouse.x-lastX, mouse.y-lastY)
                lastX=mouse.x; lastY=mouse.y
                app.wakeHud()
            }
            // A quick right click opens the canvas menu; holding the right button keeps the loupe. Only a pointer-started
            // loupe ends with the pointer, so a held key's actual-size view never stops when a mouse button is released.
            property bool pointerLoupe: false
            Timer {
                id: loupeDelay
                interval: 220
                onTriggered: {
                    if ((interaction.pressedButtons & Qt.RightButton) && !canvas.loupeActive) { interaction.pointerLoupe = true; canvas.beginLoupe(interaction.lastX, interaction.lastY) }
                }
            }
            function endPointerLoupe() { loupeDelay.stop(); if (pointerLoupe) { pointerLoupe = false; canvas.endLoupe() } }
            onPressed: mouse => {
                if (mouse.button === Qt.BackButton) { app.invoke("navigate-back"); mouse.accepted = true; return }
                if (mouse.button === Qt.ForwardButton) { app.invoke("navigate-forward"); mouse.accepted = true; return }
                canvas.forceActiveFocus(); lastX=mouse.x; lastY=mouse.y
                if (mouse.button === Qt.RightButton) loupeDelay.restart()
            }
            onReleased: mouse => {
                if (mouse.button !== Qt.RightButton) return
                const loupe = pointerLoupe
                endPointerLoupe()
                if (!loupe) app.openCanvasMenu(mouse.x, mouse.y)
            }
            onCanceled: { endPointerLoupe(); canvas.endLoupe() } // a cancelled grab restores a key hold too
            onDoubleClicked: mouse => { if (mouse.button === Qt.LeftButton) app.invoke("fullscreen") }
            onWheel: wheel => {
                app.wakeHud()
                app.handleWheel(wheel)
                wheel.accepted=true
            }
        }
        Rectangle { // explicit preview states: folder, unsupported file, no selection, empty/inaccessible/no folder, failure
            id: previewStatePanel
            objectName: "previewState"
            readonly property string stateName: app.previewState
            readonly property string subjectName: app.leafName(app.previewSubject)
            readonly property string extension: {
                const dot = subjectName.lastIndexOf(".")
                return dot > 0 && dot < subjectName.length - 1 ? subjectName.slice(dot + 1).toUpperCase().slice(0, 5) : ""
            }
            x: app.paneRect("preview").x; y: app.paneRect("preview").y
            width: app.paneRect("preview").width; height: app.paneRect("preview").height
            visible: app.paneAvailable("preview") && stateName.length > 0 && stateName !== "loading"
            color: Theme.background
            z: 1
            Accessible.role: stateName === "failed" ? Accessible.AlertMessage : Accessible.StaticText
            Accessible.name: stateDetail.text.length ? app.fillText(qsTr("%1. %2"), [stateTitle.text, stateDetail.text]) : stateTitle.text
            MouseArea { anchors.fill: parent; enabled: app.combinedMode; acceptedButtons: Qt.LeftButton; onPressed: app.focusPane("preview") } // photo view: the canvas below takes the pointer
            // An error keeps clear of the bars: in the middle of the pane if it fits there, else in the middle of what they leave.
            readonly property bool failedState: stateName === "failed"
            readonly property var room: {
                const clear = failedState && !app.combinedMode && !app.isDetached("preview") ? app.workspace._clear : null
                const below = recoveryState.actionsHeight // E4: the buttons under the message
                return clear ? Qt.rect(clear.x - x, clear.y - y, clear.width, Math.max(0, clear.height - below)) : Qt.rect(0, 0, width, Math.max(0, height - below))
            }
            readonly property bool tight: failedState && room.height < 140 * Theme.textScale
            ColumnLayout {
                id: stateColumn
                readonly property real drawnHeight: implicitHeight * scale
                x: previewStatePanel.room.x + (previewStatePanel.room.width - width) / 2
                y: Math.max(previewStatePanel.room.y + Theme.gapXs, Math.min((previewStatePanel.height - recoveryState.actionsHeight - drawnHeight) / 2, previewStatePanel.room.y + previewStatePanel.room.height - Theme.gapXs - drawnHeight))
                width: Math.max(0, Math.min(360 * (previewStatePanel.failedState ? Theme.textScale : 1), previewStatePanel.room.width - 2 * (previewStatePanel.tight ? Theme.gapMd : Theme.gapXl)))
                spacing: Theme.gapSm
                // Large text in a small window: the whole message, drawn smaller, rather than its middle.
                transformOrigin: Item.Top
                scale: previewStatePanel.failedState && implicitHeight > 0 ? Math.min(1, Math.max(0.5, (previewStatePanel.room.height - 2 * Theme.gapXs) / implicitHeight)) : 1
                Column {
                    visible: !previewStatePanel.tight
                    Layout.alignment: Qt.AlignHCenter
                    spacing: Theme.gapXs
                    UiIcon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        readonly property int glyph: previewStatePanel.height < 260 ? 32 : 48
                        name: ({ folder: "folder", unsupported: "file", failed: "file", inaccessible: "lock", empty: "folder",
                                 "loading-folder": "spinner" })[previewStatePanel.stateName] || "image"
                        size: glyph
                        lineWidth: 1.5 * 22 / glyph
                        color: previewStatePanel.stateName === "folder" ? Theme.text : Theme.muted
                    }
                    Label {
                        textFormat: Text.PlainText
                        objectName: "previewExtension"
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: previewStatePanel.stateName === "unsupported" && previewStatePanel.extension.length > 0
                        text: previewStatePanel.extension
                        color: Theme.muted
                        font.pixelSize: Theme.textCaption
                        font.weight: Font.Medium
                        font.letterSpacing: 0.4
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    id: stateTitle
                    objectName: "previewStateTitle"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideMiddle
                    readonly property string subject: displayNames.of(previewStatePanel.subjectName)
                    text: ({ folder: subject, unsupported: subject, failed: subject,
                             none: qsTr("Nothing selected"), empty: qsTr("Nothing to preview"), inaccessible: qsTr("Nothing to preview"),
                             "loading-folder": qsTr("Loading folder…"), "no-folder": qsTr("Nothing to preview") })[previewStatePanel.stateName] || ""
                    color: previewStatePanel.stateName === "no-folder" ? Theme.muted : Theme.text
                    font.pixelSize: Theme.textTitle
                    font.weight: Font.Medium
                    Accessible.role: Accessible.Heading
                }
                Label {
                    textFormat: Text.PlainText
                    id: stateDetail
                    objectName: "previewStateDetail"
                    Layout.fillWidth: true
                    visible: text.length > 0
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    lineHeight: previewStatePanel.tight ? 1.15 : 1.4
                    text: ({ folder: qsTr("Folder"), unsupported: qsTr("Glancelot can't preview this file type"),
                             failed: app.openFailed ? app.failureReason : qsTr("This photo could not be shown."),
                             none: qsTr("Select a photo in the grid to preview it here."), empty: ({ nomatch: qsTr("Nothing here matches the filter."), marks: qsTr("Reading the marks…") })[photoGrid.stateName] || qsTr("This folder is empty."), // with a filter the folder may be empty as well
                             inaccessible: qsTr("This folder can't be opened.") })[previewStatePanel.stateName] || ""
                    color: Theme.muted
                    font.pixelSize: Theme.textSmall
                }
                Label { // the one action a folder offers, worded as its key
                    textFormat: Text.PlainText
                    objectName: "previewStateHint"
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: Theme.gapXs
                    visible: previewStatePanel.stateName === "folder"
                    text: qsTr("Press Enter to open")
                    leftPadding: Theme.gapSm; rightPadding: Theme.gapSm; topPadding: Theme.gapXxs; bottomPadding: Theme.gapXxs
                    color: Theme.text
                    font.pixelSize: Theme.textSmall
                    background: Rectangle { radius: Theme.radiusSmall; color: Theme.surface; border.width: Theme.borderWidth; border.color: Theme.border }
                }
            }
        }
        Rectangle { // a pending photo keeps the previous one only behind a delayed scrim, so quick steps never flash
            id: previewLoadingPanel
            objectName: "previewLoading"
            x: app.paneRect("preview").x; y: app.paneRect("preview").y
            width: app.paneRect("preview").width; height: app.paneRect("preview").height
            visible: app.combinedMode && app.paneAvailable("preview") && app.previewState === "loading" && app.previewLoadingShown || downloading
            // A download can take long. The photo before it would pass for this one, so it goes.
            readonly property bool downloading: app.fetching && !app.comparing && app.paneAvailable("preview") && app.pathKey(app.previewSubject) === app.pathKey(viewer.filePath)
            color: Qt.alpha(Theme.background, viewer.imageWidth > 0 && !downloading ? 0.55 : 1)
            z: 1
            Rectangle {
                id: progressBox
                objectName: "previewProgress"
                readonly property bool downloading: previewLoadingPanel.downloading
                readonly property var area: app.combinedMode || app.isDetached("preview") ? app.paneRect("preview") : app.workspace._clear
                visible: app.combinedMode || downloading
                // Beside the button a narrow preview or large text leaves the sentence only a few letters. Then the button goes below it.
                // The numbers come later and grow. Their room is there from the start, so that the button keeps its place.
                readonly property real sentence: downloading ? Math.max(loadingText.implicitWidth, Math.ceil(longestSentence.implicitWidth)) : loadingText.implicitWidth
                readonly property real room: downloading ? Math.max(loadingText.implicitHeight, longestSentence.implicitHeight) : loadingText.implicitHeight // with large text they can need one more line
                readonly property real beside: area.width - 3 * Theme.gapMd - Theme.gapXs - Theme.iconSize - 2 * Theme.gapSm - stopDownloadButton.implicitWidth
                readonly property bool stacked: downloading && beside < Math.min(sentence, 14 * Theme.textSmall)
                readonly property int lines: Math.max(1, Math.floor((area.height - 2 * Theme.gapXs - 2 * Theme.gapMd - (stacked ? stopDownloadButton.implicitHeight + Theme.gapSm : 0)) / (1.5 * Theme.textSmall)))
                // In the window: above the progress of a copy, if that is in the same place, and above the marks and what a key did there.
                // In a low window there is no room above a high marks bar. That one goes meanwhile.
                readonly property real boxX: area.x + (area.width - width) / 2
                readonly property bool needsBarsPlace: downloading && cullingBar.y - Theme.gapSm - height < area.y + Theme.gapXs
                readonly property real lowest: Math.min(area.y + area.height - Theme.gapLg, downloading ? Math.max(area.y + Theme.gapXs + height, cullingBar.pressFloor - Theme.gapSm) : Infinity) - height
                readonly property bool overCopy: downloading && transferHud.visible && !app.isDetached("preview")
                    && boxX < transferHud.x + transferHud.width && boxX + width > transferHud.x && lowest < transferHud.y + transferHud.height && lowest + height > transferHud.y - Theme.gapSm
                readonly property real boxY: overCopy ? Math.max(area.y + Theme.gapXs, transferHud.y - Theme.gapSm - height) : lowest
                x: boxX - parent.x
                y: boxY - parent.y
                readonly property int end: downloading && !stacked ? Theme.gapXs : Theme.gapMd // beside the text, the button's own edge is the margin
                width: Math.min(area.width - 2 * Theme.gapMd, Math.ceil(loadingRow.implicitWidth) + 1 + Theme.gapMd + end) // the spare pixel keeps a whole line from wrapping
                height: !downloading ? Theme.controlHeight : stacked ? loadingRow.implicitHeight + 2 * Theme.gapMd
                    : Math.max(stopDownloadButton.implicitHeight + 2 * Theme.gapXs, room + 2 * Theme.gapSm)
                radius: downloading ? Theme.radiusCard : Theme.radiusControl // the button's corners are inside these
                color: Theme.surface
                border.width: Theme.borderWidth
                border.color: Theme.border
                Text { // never drawn, it only measures
                    id: longestSentence
                    visible: false
                    textFormat: Text.PlainText
                    width: loadingText.width
                    font: loadingText.font
                    wrapMode: loadingText.wrapMode
                    maximumLineCount: loadingText.maximumLineCount
                    text: qsTranslate("Status", "Downloading this photo: %1 of %2 MB. Press Esc to stop.").arg("888").arg("888")
                }
                GridLayout {
                    id: loadingRow
                    columns: progressBox.stacked ? 2 : 3
                    columnSpacing: Theme.gapSm
                    rowSpacing: Theme.gapSm
                    x: stopDownloadButton.mirrored ? parent.end : Theme.gapMd // x itself isn't mirrored
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - Theme.gapMd - parent.end
                    UiIcon { name: "spinner"; color: Theme.muted }
                    Label {
                        id: loadingText
                        objectName: "previewProgressText"
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        Layout.preferredWidth: progressBox.sentence
                        Layout.preferredHeight: progressBox.room
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: Text.AlignLeft // beside the icon, and mirrored with it
                        text: previewLoadingPanel.downloading ? viewer.status : qsTr("Loading %1…").arg(app.shownName(app.previewSubject))
                        wrapMode: progressBox.downloading ? Text.Wrap : Text.NoWrap
                        maximumLineCount: progressBox.downloading ? progressBox.lines : 1
                        elide: progressBox.downloading ? Text.ElideNone : Text.ElideMiddle
                        color: Theme.text
                        font.pixelSize: Theme.textSmall
                        Accessible.role: Accessible.AlertMessage
                    }
                    UiButton { // for mouse and touch. The keyboard has Escape, so the focus stays where it is.
                        id: stopDownloadButton
                        objectName: "stopDownload"
                        variant: "outline"
                        visible: previewLoadingPanel.downloading
                        Layout.columnSpan: progressBox.stacked ? 2 : 1
                        Layout.fillWidth: progressBox.stacked
                        focusPolicy: Qt.NoFocus
                        implicitHeight: Math.max(44, Theme.controlHeight)
                        text: qsTr("Stop")
                        Accessible.name: qsTr("Stop the download")
                        onClicked: app.stopDownload()
                    }
                }
            }
        }
        CullingBar { // C2A: above whatever else is at the bottom of the photo
            id: cullingBar
            readonly property bool detached: app.isDetached("preview")
            enabled: !(detached && app.modalOpen) // C2B: a question in the main window doesn't cover it there
            readonly property var clear: app.combinedMode || detached ? app.paneRect("preview") : app.workspace._clear
            readonly property real clearRight: navigatorPanel.visible ? Math.min(clear.x + clear.width, navigatorPanel.x) : clear.x + clear.width
            readonly property real clearBottom: Math.min(clear.y + clear.height, animationBar.visible ? animationBar.y : Infinity, transferHud.visible && !detached ? transferHud.y : Infinity)
            host: app
            area: Qt.rect(clear.x, clear.y, Math.max(0, clearRight - clear.x), Math.max(0, clearBottom - clear.y))
            allowed: app.hudVisible && !app.gridMode && !app.focusMode && !app.layoutEditing && !app.slideshowOn && !app.comparing && app.paneAvailable("preview") && !statusToast.needsBarsPlace && !progressBox.needsBarsPlace
                     && recoveryState.end + Theme.gapXs <= y
            pointed: interaction.containsMouse
            z: 20
            onNoticeRequested: (text, kind, keep, group) => {
                if (group) deleteFlow.joinNotice(text, kind, group); else if (keep) deleteFlow.keepNotice(text, kind); else deleteFlow.showNotice(text, kind)
            }
            onNoticeRestated: (group, say) => deleteFlow.restateNotice(group, say)
        }
        ChangedPhotoNotice {
            id: changedNotice
            readonly property var area: app.combinedMode || app.isDetached("preview") ? app.paneRect("preview") : app.workspace._clear
            x: area.x + (area.width - width) / 2
            readonly property real y0: area.height < 200 * Theme.textScale ? Theme.gapXs : Theme.gapLg
            y: area.y + y0
            z: 2
            availableWidth: area.width - 2 * Theme.gapMd
            availableHeight: area.height - 2 * y0
            calm: !app.changedUnread
            text: calm ? qsTr("This photo is incomplete: part of its picture data is missing. Look for another copy of the file.") : app.plainStatus(app.changedStatus)
            visible: (app.changedShown && !app.comparing) || app.incompleteShown
            ownTabOrder: app.combinedMode
            onKeyboardLeft: forward => { if (forward) app.focusAfterPreview(); else app.focusBackToPhoto() }
        }
        RecoveryState { // E4
            id: recoveryState
            readonly property var area: app.combinedMode || app.isDetached("preview") ? app.paneRect("preview") : app.workspace._clear
            anchors.fill: parent
            z: 2
            failed: app.openFailed && !app.comparing && previewStatePanel.visible && previewStatePanel.failedState
            lost: viewer.recovery.folderLost && viewer.imageWidth > 0 && canvas.visible && !app.comparing && app.previewState === "" && !app.changedShown
            folderLost: viewer.recovery.folderLost
            busy: viewer.loading
            retryHelps: viewer.recovery.retryHelps
            skip: viewer.recovery.skip
            canOpenFolder: !app.combinedMode && !app.gridMode
            room: Qt.rect(area.x, area.y, area.width, area.height)
            messageEnd: previewStatePanel.y + stateColumn.y + stateColumn.drawnHeight
            tipFor: (text, id) => app.withShortcut(text, id)
            leave: forward => { if (forward) return app.focusAfterPhoto(); app.focusBackToPhoto(); return true }
            onWanted: id => app.invoke(id)
            onKeysLost: app.keepKeys()
        }
        Rectangle { // with no photo there is nothing to protect, so the empty state sits on the interface background
            id: previewEmptyBackground
            anchors.fill: canvas
            // Also while the next photo loads after an error, so the canvas does not flash black in between.
            visible: emptyState.visible || (viewer.loading && viewer.imageWidth === 0)
            color: Theme.background
        }
        ColumnLayout { // empty state: one message, and what helps
            id: emptyState
            objectName: "emptyState"
            readonly property bool compactContent: app.paneRect("preview").width < 280 || app.paneRect("preview").height < 320
            // E6: between the bars, which lie over the photo's pane. Where not all of it fits, the picture goes first, then the line
            // under the name, then the name. What to do stays. The sums leave out what they decide about, so there is no binding loop.
            readonly property var area: app.isDetached("preview") ? app.paneRect("preview") : app.workspace._clear
            readonly property bool low: area.height < 384 // less air, so that a small window shows more of it
            readonly property real most: Math.max(0, area.height - 2 * Theme.gapXs)
            readonly property real spare: most - (emptyActions.visible ? emptyActions.implicitHeight + emptyActions.Layout.topMargin : 0)
                - (emptyHint.visible ? Math.ceil(emptyHint.implicitHeight) + emptyHint.Layout.topMargin + spacing : 0)
                - (emptyTitle.visible ? Math.ceil(emptyTitle.implicitHeight) + spacing : 0) - (emptyReason.visible ? Math.ceil(emptyReason.implicitHeight) + spacing : 0)
            readonly property real nameHeight: Math.ceil(displayMetrics.height * 1.1) + Theme.gapSm + spacing
            readonly property real lineHeight: Math.ceil(titleMetrics.height * Math.ceil(lineMetrics.advanceWidth / Math.max(1, width))) + spacing
            readonly property bool showsName: !compactContent && mode === "welcome" && spare >= nameHeight
            readonly property bool showsLine: showsName && spare >= nameHeight + lineHeight
            readonly property real pictureRoom: showsLine ? spare - nameHeight - lineHeight - spacing : 0
            readonly property real pathHeight: Math.ceil(smallMetrics.height) + spacing
            readonly property bool showsPath: unavailable && !compactContent && spare >= pathHeight
            readonly property bool showsIcon: named && !compactContent && spare - (unavailable ? pathHeight : 0) >= 2 * Theme.gapXl + spacing
            FontMetrics { id: displayMetrics; font: emptyName.font }
            FontMetrics { id: titleMetrics; font: emptyLine.font }
            FontMetrics { id: smallMetrics; font.family: Theme.fontFamily; font.pixelSize: Theme.textSmall }
            TextMetrics { id: lineMetrics; font: emptyLine.font; text: emptyLine.text }
            // F015 round 3: the active tab's folder is unavailable. The previous tab's photo is gone from the view, so this
            // state names the tab's folder and offers Retry (the same command as F5) instead of the welcome content.
            readonly property var unavailableTab: {
                const rows = viewer.tabs
                // Two or more tabs: the active row. One tab: tabs lists a row only while that tab's folder is unavailable.
                const row = rows.length > 0 ? rows[viewer.activeTab] : undefined
                return row && row.unavailable ? row : null
            }
            readonly property bool waits: viewer.recovery.asking && viewer.recovery.waitingFolder.length > 0
            readonly property bool unavailable: unavailableTab !== null && !waits
            // E4. "quiet": a folder has just been asked for, and this says nothing for a moment. "waiting": its drive takes its time.
            // "empty": a folder without photos.
            readonly property string mode: waits ? "waiting" : unavailable ? "unavailable"
                : viewer.directory.length > 0 && viewer.filePath.length === 0 ? "empty" : viewer.recovery.asking ? "quiet" : "welcome"
            readonly property bool named: mode !== "quiet" && mode !== "welcome" // it is about a folder
            readonly property bool leftOut: viewer.recovery.onlyHidden
            readonly property string folderPath: unavailable ? unavailableTab.folder : mode === "waiting" ? viewer.recovery.waitingFolder : viewer.directory
            x: area.x + (area.width - width) / 2
            // In the middle of the pane, like the photo, or of what the bars leave of it where it would be under one of them.
            y: {
                const pane = app.paneRect("preview"), drawn = height * scale, from = area.y + Theme.gapXs, to = area.y + area.height - Theme.gapXs - drawn
                return Math.max(from, Math.min(pane.y + (pane.height - drawn) / 2, to)) - (height - drawn) / 2
            }
            spacing: Theme.gapSm
            scale: implicitHeight <= most ? 1 : Math.max(0.5, most / implicitHeight) // E4: large text in a small window
            // Not over a photo: a folder that is lost has no list any more, and its photo stays on screen (RecoveryState says what is wrong).
            visible: !app.gridMode && !app.combinedMode && viewer.fileCount === 0 && !viewer.imageReady && !viewer.loading && !app.openFailed
            width: Math.max(0, Math.min(Math.round(440 * Math.max(1, Theme.textScale)), area.width - 2 * Theme.gapMd))
            UiIcon {
                objectName: "tabUnavailableIcon"
                visible: emptyState.showsIcon
                Layout.alignment: Qt.AlignHCenter
                name: "folder"
                size: 2 * Theme.gapXl
                lineWidth: 1.25
                color: Theme.muted
                Accessible.ignored: true
            }
            Label {
                id: emptyTitle
                textFormat: Text.PlainText
                objectName: "tabUnavailableTitle"
                visible: emptyState.named
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                readonly property string folderName: app.shownName(emptyState.folderPath) || displayNames.of(emptyState.folderPath) // a drive has no name
                text: emptyState.unavailable ? qsTr("%1 is unavailable").arg(displayNames.of(emptyState.unavailableTab.title)) : emptyState.mode === "waiting" ? qsTr("Opening %1…").arg(folderName) : emptyState.named ? folderName : ""
                color: Theme.text
                font.pixelSize: emptyState.compactContent ? Theme.textTitle : Theme.textHeading
                font.weight: Font.Medium
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            Label {
                textFormat: Text.PlainText
                objectName: "tabUnavailableFolder"
                visible: emptyState.showsPath
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: emptyState.unavailable ? displayNames.of(emptyState.unavailableTab.folder.replace(/\//g, Qt.platform.os === "windows" ? "\\" : "/")) : ""
                color: Theme.muted
                font.pixelSize: Theme.textSmall
                elide: Text.ElideMiddle
                Accessible.name: text
            }
            Label { // E4: what it means, above what helps
                id: emptyReason
                textFormat: Text.PlainText
                objectName: "emptyStateReason"
                visible: text.length > 0
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: emptyState.mode === "empty" ? (emptyState.leftOut ? qsTr("There are only hidden photos in this folder. You can show them in Settings, under Browsing.") : qsTr("There are no photos in this folder.")) : emptyState.mode === "waiting" ? qsTr("Glancelot is still waiting for its drive to answer.") : ""
                color: Theme.muted
                font.pixelSize: Theme.textSmall
                wrapMode: Text.Wrap
                lineHeight: 1.4
            }
            Image {
                objectName: "emptyStatePicture"
                readonly property int wanted: emptyState.low ? 72 : 144
                visible: emptyState.pictureRoom >= 72
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: emptyState.pictureRoom >= wanted ? wanted : 72
                Layout.preferredHeight: Layout.preferredWidth
                source: "qrc:/brand/mascots/transparent/01_mascot_standing.png"
                fillMode: Image.PreserveAspectFit
                sourceSize.width: 288; sourceSize.height: 288
                Accessible.ignored: true
            }
            Label {
                id: emptyName
                objectName: "emptyStateName"
                textFormat: Text.PlainText
                visible: emptyState.showsName
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: Theme.gapSm
                text: qsTr("Glancelot")
                color: Theme.text
                font.pixelSize: Theme.textDisplay
                font.weight: Font.Light
                font.letterSpacing: -0.02 * Theme.textDisplay
                lineHeight: 1.1
                Accessible.role: Accessible.Heading
            }
            Label {
                id: emptyLine
                objectName: "emptyStateLine"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                visible: emptyState.showsLine
                text: qsTr("Your photographs, front and center.")
                color: Theme.muted
                font.pixelSize: Theme.textTitle
                wrapMode: Text.Wrap
            }
            GridLayout {
                id: emptyActions
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: emptyState.compactContent ? 0 : emptyState.low ? Theme.gapSm : Theme.gapLg
                Layout.maximumWidth: emptyState.width
                visible: emptyState.mode !== "quiet"
                columns: !emptyOpen.wanted || emptyAction.implicitWidth + emptyOpen.implicitWidth + columnSpacing <= emptyState.width ? 2 : 1
                columnSpacing: Theme.gapSm
                rowSpacing: Theme.gapSm
                UiButton {
                    id: emptyAction
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: emptyState.width
                    Layout.minimumWidth: 0
                    objectName: "emptyStateAction"
                    variant: "primary"
                    ignoreKeyRepeat: true
                    // Space is a command on the photo; it must not take the press from the button that has the keys.
                    Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter
                    readonly property bool retrying: emptyState.unavailable && viewer.directoryPending && !viewer.recovery.asking // not for another folder
                    onVisibleChanged: if (!visible && activeFocus) Qt.callLater(app.keepKeys)
                    text: retrying ? qsTr("Trying again…") : emptyState.unavailable ? qsTr("Retry") : emptyState.mode === "empty" ? qsTr("Open folder") : emptyState.compactContent ? qsTr("Open") : qsTr("Open a photo")
                    Accessible.name: retrying ? text : emptyState.unavailable ? qsTr("Retry this tab's folder") : emptyState.mode === "empty" ? text : qsTr("Open a photo")
                    tip: emptyState.unavailable ? app.withShortcut(qsTr("Retry this tab's folder"), "refresh") : emptyState.mode === "empty" ? app.withShortcut(qsTr("Show this folder in the grid"), "view-grid") : app.withShortcut(qsTr("Open a photo"), "open")
                    onClicked: app.invoke(emptyState.unavailable ? "refresh" : emptyState.mode === "empty" ? "view-grid" : "open")
                }
                UiButton { // E4: another way on
                    id: emptyOpen
                    objectName: "emptyStateOpen"
                    readonly property bool wanted: emptyState.unavailable || emptyState.mode === "empty"
                    visible: wanted
                    onVisibleChanged: if (!visible && activeFocus) Qt.callLater(app.keepKeys)
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: emptyState.width
                    Layout.minimumWidth: 0
                    variant: "outline"
                    ignoreKeyRepeat: true
                    // Space is a command on the photo; it must not take the press from the button that has the keys.
                    Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter
                    text: qsTr("Open a photo")
                    tip: app.withShortcut(text, "open")
                    onClicked: app.invoke("open")
                }
            }
            Label {
                id: emptyHint
                textFormat: Text.PlainText
                objectName: "emptyStateHint"
                Layout.fillWidth: true
                Layout.topMargin: emptyState.low ? 0 : Theme.gapSm
                horizontalAlignment: Text.AlignHCenter
                visible: !emptyState.compactContent && (emptyState.unavailable || emptyState.mode === "welcome")
                // The last tab left has no other tabs to reassure about.
                text: viewer.recovery.folderDenied ? qsTr("Glancelot isn't allowed to read this folder, or it is a link. Check its permissions, then retry.")
                    : emptyState.unavailable ? (viewer.tabs.length > 1 ? qsTr("Reconnect the drive or network share, then retry. Your other tabs keep their places.")
                                                                       : qsTr("Reconnect the drive or network share, then retry."))
                                             : qsTr("or drop a JPEG, PNG or camera RAW file here. Arrow keys browse the folder.")
                color: Theme.muted
                font.pixelSize: Theme.textSmall
                wrapMode: Text.Wrap
                lineHeight: 1.4
            }
        }
    }
    // F037 navigator: a map of the photo with the visible part outlined; click or drag recentres the view. It appears only
    // while zoomed in past the whole photo, so a fitted photo never carries extra chrome.
    Connections { target: canvas; function onViewChanged() { app.navRect = canvas.visibleImageRect() } function onImageChanged() {
        if (app.keptZoom > 0 && viewer.imageWidth > 0) { const zoom = app.keptZoom; app.keptZoom = 0; if (canvas.zoomLock) canvas.zoomTo(zoom) }
        app.navRect = canvas.visibleImageRect()
    } }
    Rectangle {
        id: navigatorPanel
        objectName: "zoomNavigator"
        // STACK-F049: the navigator follows the preview wherever it is available, including a detached preview window.
        parent: app.isDetached("preview") && app.detachedHosts.preview ? app.detachedHosts.preview.paneContent : app.contentItem
        readonly property real scaleFactor: viewer.imageWidth > 0 ? Math.min(160 / viewer.imageWidth, 120 / viewer.imageHeight) : 1
        readonly property bool zoomedIn: viewer.imageWidth > 0 && (app.navRect.width < viewer.imageWidth - 1 || app.navRect.height < viewer.imageHeight - 1)
        visible: app.navigatorOn && !app.comparing && app.paneAvailable("preview") && zoomedIn && !app.layoutEditing && !previewLoadingPanel.downloading
        width: Math.round(viewer.imageWidth * scaleFactor) + 2 * Theme.borderWidth
        height: Math.round(viewer.imageHeight * scaleFactor) + 2 * Theme.borderWidth
        x: canvas.x + canvas.width - width - Theme.gapMd
        y: canvas.y + canvas.height - height - Theme.gapLg - 2 * Theme.controlHeight
        z: 4
        color: Qt.alpha(Theme.surface, 0.9)
        border.width: Theme.borderWidth
        border.color: Theme.border
        radius: Theme.radiusSmall
        Accessible.role: Accessible.Pane
        Accessible.name: qsTr("Zoom navigator")
        Accessible.description: qsTr("Click or drag to move the visible area of the photo")
        Rectangle {
            objectName: "navigatorViewport"
            x: Theme.borderWidth + app.navRect.x * navigatorPanel.scaleFactor
            y: Theme.borderWidth + app.navRect.y * navigatorPanel.scaleFactor
            width: Math.max(2, app.navRect.width * navigatorPanel.scaleFactor)
            height: Math.max(2, app.navRect.height * navigatorPanel.scaleFactor)
            color: Qt.alpha(Theme.primary, 0.18)
            border.width: Theme.focusWidth
            border.color: Theme.primary
        }
        MouseArea {
            anchors.fill: parent
            function go(mouse) { canvas.centerOn((mouse.x - Theme.borderWidth) / navigatorPanel.scaleFactor, (mouse.y - Theme.borderWidth) / navigatorPanel.scaleFactor) }
            onPressed: mouse => go(mouse)
            onPositionChanged: mouse => { if (pressed) go(mouse) }
        }
    }
    PhotoGrid {
        id: photoGrid
        z: -3 // Stable controller layer survives native reparenting.
        objectName: "photoGrid"
        host: app
        goTo: app.combinedMode && app.previewSource === "opened" ? viewer.filePath : ""
        onCursorMoved: { app.previewSource = "cursor"; app.pickPreview() }
        x: app.paneRect("grid").x; y: app.paneRect("grid").y
        width: app.paneRect("grid").width; height: app.paneRect("grid").height
        visible: app.paneAvailable("grid")
        inputEnabled: !app.modalOpen
        // Combined view: Enter on a photo moves keys to the preview and stays combined; Escape does the same.
        onItemActivated: { previewDebounce.stop(); if (app.combinedMode) app.focusPane("preview"); else app.showCanvas() }
        onDismissed: { if(app.stopDownload()||app.stopWaiting())return;if(app.layoutEditing)app.layoutEditing=false;else if(app.combinedMode)app.focusPane("preview");else app.showCanvas() }
        onFoldersRequested: { if (!viewer.treeVisible) viewer.treeVisible = true; else treePanel.focusList() }
        onContextRequested: (x, y, row) => app.openGridMenu(x, y, row)
        yields: app.remapped
        chordPending: app.chordPending
        tabHandler: app.combinedMode ? (() => app.focusPane("preview")) : null
        Keys.onPressed: event => { if (app.combinedMode && event.key === Qt.Key_F6) { app.focusPane("preview"); event.accepted = true } }
        deleteBlocked: deleteFlow.isReadOnly(fileGrid.directory)
        onDeleteRequested: paths => { if (paths.length) deleteFlow.requestSeen(paths, "grid", fileGrid.directory, app.gridSeen()); else app.nothingToTake() }
    }
    CompareFlow { // C3: two to four photos side by side, in the part of the window that no bar or panel covers
        id: compareFlow
        objectName: "compareFlow"
        z: -3
        host: app; photoCanvas: canvas; grid: photoGrid; strip: filmstripPanel; notices: deleteFlow
        x: app.workspace._clear.x; y: app.workspace._clear.y
        width: app.workspace._clear.width; height: app.workspace._clear.height
        visible: app.comparing
    }
    // ---- INPUT-02 context menus (F055): canvas and grid here; the tree row and path bar menus live in FolderTree.
    // Every row is a registered command with its live binding. Right click, the Menu key and Shift+F10 open them.
    component ContextMenu: Menu {
        id: menu
        // Closing a menu without choosing returns keys to the pane that had them (a choice that opens a dialog keeps the dialog's).
        onClosed: Qt.callLater(() => { if (!app.modalOpen && !deleteFlow.modal) app.focusContent() })
        margins: Theme.gapSm // stays inside a narrow window
        padding: Theme.gapXs
        // Taller than a compact window: the rows scroll instead of running off the screen.
        height: Math.min(implicitHeight, app.height - 2 * Theme.gapSm)
        contentItem: ListView {
            implicitHeight: contentHeight
            model: menu.contentModel
            currentIndex: menu.currentIndex
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain) // keyboard navigation keeps the current row visible
            clip: true
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: UiScrollBar {}
        }
        background: CommandMenuItem.Backdrop { menu: menu }
    }
    component MenuRule: CommandMenuItem.Rule {}
    function openCanvasMenu(x, y) {
        if (!paneAvailable("preview") || modalOpen) return
        canvasMenu.popup(canvas, Math.max(0, Math.min(x, canvas.width - 1)), Math.max(0, Math.min(y, canvas.height - 1)))
    }
    function openCompareMenu(item, x, y) { if (!modalOpen) { const at = item.mapToItem(contentItem, x, y); compareMenu.popup(contentItem, at.x, at.y) } }
    // `row` is the item under the pointer or cursor (-1: empty area). A click outside the selection selects that item
    // first, like a file manager, so "Move to the Recycle Bin" always names what it will move.
    function openGridMenu(x, y, row) {
        if (modalOpen) return
        if (row >= 0) photoGrid.chooseForMenu(row)
        photoGrid.focusGrid()
        gridMenu.row = row
        gridMenu.path = row >= 0 ? fileGrid.pathAt(row) : ""
        gridMenu.targets = row >= 0 ? photoGrid.deletionTargets() : []
        let photos = 0
        for (const path of gridMenu.targets) if (fileGrid.kindAt(fileGrid.rowOf(path)) === "image" && ++photos > compareFlow.atMost) break
        gridMenu.photos = photos
        gridMenu.folder = fileGrid.directory
        gridMenu.seen = gridSeen()
        gridMenu.popup(photoGrid, x, y)
    }
    ContextMenu {
        id: canvasMenu
        objectName: "canvasContextMenu"
        CommandMenuItem { host: app; commandId: "next" }
        CommandMenuItem { host: app; commandId: "previous" }
        MenuRule {}
        CommandMenuItem { host: app; commandId: "fit" }
        CommandMenuItem { host: app; commandId: "actual" }
        CommandMenuItem { host: app; commandId: "zoom-in" }
        CommandMenuItem { host: app; commandId: "zoom-out" }
        CommandMenuItem { host: app; commandId: "rotate" }
        CommandMenuItem { host: app; commandId: "background" }
        MenuRule {}
        CommandMenuItem { host: app; commandId: "grid" }
        CommandMenuItem { host: app; commandId: "fullscreen" }
        MenuRule {}
        CommandMenuItem {
            host: app; commandId: "delete-current-file"; iconName: "trash"; danger: true
            enabled: allowed && app.previewItem.length > 0
            label: app.previewItem.length ? "" : qsTr("Move the photo to the %1").arg(deleteFlow.trashName)
            pattern: qsTr("Move “%1” to the %2"); targetName: app.leafName(app.previewItem); destination: deleteFlow.trashName
        }
    }
    ContextMenu {
        id: gridMenu
        objectName: "gridContextMenu"
        // What it was opened for. Rows can arrive, leave and move while it is open, so its commands take nothing else: the file under
        // the pointer, or all that was selected with it, each as it was shown then. On empty space there is neither.
        property int row: -1
        property string path: ""
        property var targets: []
        property int photos: 0       // among them, counted no further than one more than can be compared
        property string folder: ""
        property var seen: undefined
        readonly property bool several: targets.length > 1
        readonly property string leaf: app.leafName(path)
        function run(id) {
            if (id === "grid-up" || id === "grid-select-all") { app.invoke(id); return }
            const wanted = ["grid-open", "rename", "reveal-in-file-manager"].indexOf(id) >= 0 ? [path] : targets
            const here = wanted.filter(path => fileGrid.rowOf(path) >= 0), gone = here.length < wanted.length
            if (here.length === 0) {
                deleteFlow.showNotice(wanted.length === 1 ? app.fillText(qsTr("“%1” isn't in this folder any more."), [app.shownName(wanted[0])])
                                                          : qsTr("These items aren't in this folder any more."))
                return
            }
            // The question about a deletion names those that are gone.
            photoGrid.menuChoice = { origin: "command", folder: folder, current: path, paths: id === "delete-selection" ? wanted : here, seen: seen }
            try { app.invoke(id) } finally { photoGrid.menuChoice = null }
            if (gone && id === "copy-path") deleteFlow.showNotice(qsTr("Some of these items aren't in this folder any more. The paths of the others were copied."))
        }
        readonly property QtObject rows: QtObject { // the host of its rows
            function scopeAllows(id) { return app.scopeAllows(id) }
            function keyHint(id) { return app.keyHint(id) }
            function commandLabel(id) { return app.commandLabel(id) }
            function invoke(id) { gridMenu.run(id) }
        }
        CommandMenuItem {
            host: gridMenu.rows; commandId: "grid-open"; available: gridMenu.row >= 0
            label: gridMenu.several ? "" : qsTr("Open")
            pattern: qsTr("Open “%1”"); targetName: gridMenu.leaf
        }
        CommandMenuItem { host: gridMenu.rows; commandId: "grid-up" }
        CommandMenuItem { host: gridMenu.rows; commandId: "grid-select-all" }
        MenuRule { visible: compareRow.available || compareOpenRow.available }
        CommandMenuItem {
            id: compareRow
            host: gridMenu.rows; commandId: "compare"; available: gridMenu.photos > 1
            label: gridMenu.photos > compareFlow.atMost ? "" : qsTr("Compare %1 photos").arg(gridMenu.photos)
        }
        CommandMenuItem {
            id: compareOpenRow
            host: gridMenu.rows; commandId: "compare-with-current"; available: gridMenu.photos > 0 && !app.combinedMode && viewer.imageWidth > 0
            label: gridMenu.photos === 1 ? qsTr("Compare with the open photo") : gridMenu.photos > compareFlow.atMost ? "" : qsTr("Compare %1 photos with the open one").arg(gridMenu.photos)
        }
        CommandMenuItem { // C2B: also for keyboards without an Insert key
            host: gridMenu.rows; commandId: "toggle-tag"; available: gridMenu.photos > 0
            label: gridMenu.several ? qsTr("Tag these photos, or remove the tag") : qsTr("Tag this photo, or remove the tag")
        }
        MenuRule { visible: gridMenu.targets.length > 0 }
        CommandMenuItem {
            host: gridMenu.rows; commandId: "rename"; available: gridMenu.row >= 0
            label: gridMenu.several ? "" : qsTr("Rename…")
            pattern: qsTr("Rename “%1”…"); targetName: gridMenu.leaf
        }
        CommandMenuItem {
            host: gridMenu.rows; commandId: "reveal-in-file-manager"; available: gridMenu.row >= 0
            label: gridMenu.several ? "" : qsTr("Show in folder")
            pattern: qsTr("Show “%1” in its folder"); targetName: gridMenu.leaf
        }
        CommandMenuItem {
            host: gridMenu.rows; commandId: "copy-path"; available: gridMenu.row >= 0
            label: gridMenu.several ? qsTr("Copy %1 paths").arg(gridMenu.targets.length) : qsTr("Copy path")
        }
        MenuRule { visible: gridMenu.targets.length > 0 }
        CommandMenuItem {
            host: gridMenu.rows; commandId: "delete-selection"; iconName: "trash"; danger: true
            available: gridMenu.targets.length > 0
            label: gridMenu.several ? qsTr("Move %1 items to the %2").arg(deleteFlow.number(gridMenu.targets.length)).arg(deleteFlow.trashName) : ""
            pattern: qsTr("Move “%1” to the %2"); targetName: gridMenu.targets.length ? app.leafName(gridMenu.targets[0]) : ""; destination: deleteFlow.trashName
        }
    }
    ContextMenu {
        id: compareMenu
        objectName: "compareContextMenu"
        CommandMenuItem { host: app; commandId: "compare-open" }
        CommandMenuItem { host: app; commandId: "compare-next-photo" }
        CommandMenuItem { host: app; commandId: "compare-previous-photo" }
        CommandMenuItem { host: app; commandId: "compare-swap" }
        CommandMenuItem { host: app; commandId: "compare-link" }
        MenuRule {}
        CommandMenuItem { host: app; commandId: "fit" }
        CommandMenuItem { host: app; commandId: "actual" }
        CommandMenuItem { host: app; commandId: "rotate" }
        MenuRule {}
        CommandMenuItem { host: app; commandId: "reveal-in-file-manager" }
        CommandMenuItem { host: app; commandId: "compare-remove-pane" }
        MenuRule {}
        CommandMenuItem {
            host: app; commandId: "delete-current-file"; iconName: "trash"; danger: true
            enabled: allowed && app.previewItem.length > 0
            label: app.previewItem.length ? "" : qsTr("Move the photo to the %1").arg(deleteFlow.trashName)
            pattern: qsTr("Move “%1” to the %2"); targetName: app.leafName(app.previewItem); destination: deleteFlow.trashName
        }
    }
    ContextMenu {
        id: filmstripMenu
        objectName: "filmstripContextMenu"
        onClosed: Qt.callLater(() => filmstripPanel.menuPath = "") // after the chosen row has run
        CommandMenuItem { host: app; commandId: "compare"; available: filmstripPanel.marked.length > 1 }
        CommandMenuItem { host: app; commandId: "compare-with-current" }
    }
    // ---- GRID-PREVIEW-01 combined view: split handle, explicit preview states, pane focus rings and notices.
    Item {
        id: splitHandle
        objectName: "contentSplitHandle"
        readonly property var split: app.workspace._split
        readonly property bool horizontal: split.orientation === "horizontal"
        // The split is geometry: locked layouts and frozen center panes keep it; display fallbacks never persist it.
        readonly property bool editable: !paneLayout.locked && !paneLayout.panes.preview.frozen && !paneLayout.panes.grid.frozen && split.fallback === ""
        readonly property real ratio: split.gridShare // the grid's share of the split, as shown
        // Pointer and arrow keys move the divider; converted to the grid's share whichever side the grid takes.
        function shareAt(leadShare) { return split.gridFirst ? leadShare : 1 - leadShare }
        x: split.handle.x; y: split.handle.y; width: split.handle.width; height: split.handle.height
        visible: app.combinedMode && split.orientation.length > 0
        z: 6
        Accessible.role: Accessible.Separator
        Accessible.name: qsTr("Resize grid and photo")
        Accessible.description: !editable ? qsTr("The layout is locked or the window is too small to resize the split.")
            : horizontal ? qsTr("Left and Right arrows move the divider. Home centres it.") : qsTr("Up and Down arrows move the divider. Home centres it.")
        function commit(value) {
            app.splitDrag = -1
            const next = Math.round(Math.max(0.1, Math.min(0.9, value)) * 1000) / 1000
            if (!paneLayout.setCenterRatio(next)) app.showSplitMessage(paneLayout.feedback)
        }
        Keys.onShortcutOverride: event => {
            if ([Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down, Qt.Key_Home, Qt.Key_Escape].indexOf(event.key) >= 0) event.accepted = true
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Escape) { if (splitMouse.pressed) app.splitDrag = -1; else app.focusPane(app.focusedPane); event.accepted = true; return }
            if (event.key === Qt.Key_F6) { app.focusPane(app.focusedPane === "grid" ? "preview" : "grid"); event.accepted = true; return }
            const step = { [Qt.Key_Left]: -0.05, [Qt.Key_Up]: -0.05, [Qt.Key_Right]: 0.05, [Qt.Key_Down]: 0.05 }[event.key]
            if (event.key === Qt.Key_Home) { commit(0.5); event.accepted = true }
            else if (step !== undefined) { commit(ratio + (split.gridFirst ? step : -step)); event.accepted = true }
        }
        Keys.onTabPressed: event => { app.focusPane("grid"); event.accepted = true }
        Keys.onBacktabPressed: event => { if (!deleteFlow.focusNotice(Qt.BacktabFocusReason)) app.focusBeforeNotice(); event.accepted = true }
        Rectangle { // the divider itself; a grip and the focus ring appear when it can be used
            x: splitHandle.horizontal ? (parent.width - width) / 2 : 0
            y: splitHandle.horizontal ? 0 : (parent.height - height) / 2
            width: splitHandle.horizontal ? Theme.borderWidth : parent.width
            height: splitHandle.horizontal ? parent.height : Theme.borderWidth
            color: splitMouse.pressed || splitHandle.activeFocus ? Theme.primary : Theme.border
        }
        Rectangle {
            anchors.centerIn: parent
            visible: splitHandle.editable && (splitMouse.containsMouse || splitMouse.pressed || splitHandle.activeFocus)
            // Keyboard focus enlarges the grip and draws it in the focus colour so the active divider is unmistakable.
            readonly property int length: splitHandle.activeFocus ? 3 * Theme.iconSize : 2 * Theme.iconSize
            readonly property int thickness: splitHandle.activeFocus ? Theme.gapXs + Theme.gapXxs : Theme.gapXs
            width: splitHandle.horizontal ? thickness : length
            height: splitHandle.horizontal ? length : thickness
            radius: thickness / 2
            color: splitHandle.activeFocus ? Theme.focusRing : splitMouse.pressed ? Theme.primary : Theme.muted
        }
        MouseArea {
            id: splitMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: splitHandle.editable
            cursorShape: splitHandle.horizontal ? Qt.SplitHCursor : Qt.SplitVCursor
            property bool moved: false
            onPressed: moved = false
            onPositionChanged: mouse => {
                if (!pressed) return
                const point = mapToItem(null, mouse.x, mouse.y), split = splitHandle.split
                moved = true
                app.splitDrag = Math.max(0.1, Math.min(0.9, splitHandle.shareAt(((splitHandle.horizontal ? point.x : point.y) - split.origin) / Math.max(1, split.total))))
            }
            // Persisted once, on release, as the ratio actually shown (minimum extents may have clamped it).
            onReleased: { if (moved && app.splitDrag >= 0) splitHandle.commit(splitHandle.ratio); else app.splitDrag = -1 }
            onCanceled: app.splitDrag = -1
            onDoubleClicked: splitHandle.commit(0.5)
        }
        ToolTip.visible: splitMouse.containsMouse && !splitMouse.pressed
        ToolTip.delay: 600
        ToolTip.text: editable ? qsTr("Drag to resize. Double-click to centre.") : paneLayout.locked ? qsTr("Unlock the layout to resize the split") : qsTr("Unfreeze the grid and photo panes to resize the split")
    }
    Repeater { // the pane that owns keys in the combined view carries the focus ring
        model: ["grid", "preview"]
        delegate: Rectangle {
            required property string modelData
            objectName: "paneFocusRing-" + modelData
            readonly property var rect: app.paneRect(modelData)
            x: rect.x + 1; y: rect.y + 1; width: Math.max(0, rect.width - 2); height: Math.max(0, rect.height - 2)
            visible: app.combinedMode && app.focusedPane === modelData && rect.width > 0
                     && (modelData === "grid" ? app.focusWithin(photoGrid) : app.inputFocusItem === canvas)
            color: "transparent"
            border.width: Theme.focusWidth
            border.color: Theme.focusRing
            z: 5
        }
    }
    Label {
        textFormat: Text.PlainText
        objectName: "combinedNotice"
        readonly property var split: app.workspace._split
        readonly property var area: app.paneRect("preview")
        // A fallback is announced when it starts or the shown pane changes, then gets out of the way.
        readonly property string fallbackKey: app.combinedMode && split.fallback.length ? split.fallback + "/" + split.orientation + "/" + app.focusedPane : ""
        onFallbackKeyChanged: if (fallbackKey.length) fallbackNoticeTimer.restart(); else fallbackNoticeTimer.stop()
        Timer { id: fallbackNoticeTimer; interval: 5000 }
        text: app.splitMessage.length ? app.splitMessage
            : !fallbackNoticeTimer.running ? ""
            : split.fallback === "single" ? (area.width < 320 ? (app.focusedPane === "grid" ? qsTr("Showing the grid. Tab switches.") : qsTr("Showing the photo. Tab switches."))
                : app.focusedPane === "grid" ? qsTr("Grid and photo don't both fit this window. Showing the grid; press Tab to switch.")
                : qsTr("Grid and photo don't both fit this window. Showing the photo; press Tab to switch."))
            : split.fallback === "reoriented" ? (split.orientation === "vertical" ? qsTr("Stacked to fit this window.") : qsTr("Placed side by side to fit this window."))
            : ""
        visible: text.length > 0 && !app.layoutEditing && !app.modalOpen
        x: area.x + (area.width - width) / 2
        y: (app.downloadRect ? app.downloadRect.y - Theme.gapSm : area.y + area.height - Theme.gapLg) - height
        width: Math.max(0, Math.min(implicitWidth, area.width - 2 * Theme.gapMd))
        wrapMode: Text.Wrap
        color: Theme.text
        font.pixelSize: Theme.textSmall
        padding: Theme.gapSm
        leftPadding: Theme.gapMd; rightPadding: Theme.gapMd
        background: Rectangle { color: Theme.surface; radius: Theme.radiusCard; border.width: Theme.borderWidth; border.color: Theme.border }
        z: 15
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
    // ---- end GRID-PREVIEW-01 combined view
    Label {
        textFormat: Text.PlainText
        objectName: "layoutRecoveryNotice"
        // Between open panels there can be less room than a word needs, and it would lie over them. Then it waits until there is more.
        readonly property bool fits: width >= 9 * Theme.textSmall && implicitHeight <= app.workspace._clear.height / 2
        visible: app.workspace._recovered && fits
        x: app.workspace._clear.x+Theme.gapSm
        y: app.workspace._clear.y+Theme.gapSm
        width: Math.max(0,app.workspace._clear.width-2*Theme.gapSm)
        font.pixelSize: Theme.textSmall
        text: app.workspace._clear.width < 280 * Theme.textScale ? qsTr("Layout adapted. Reset in Settings.") : qsTr("Layout adapted to fit this window. Saved preferences are kept. Change or reset it in Settings → Browsing.")
        wrapMode: Text.Wrap
        color: Theme.text
        padding: Theme.gapSm
        background: Rectangle { color: Theme.surface;radius: Theme.radiusControl }
        z: 15
        Accessible.name: text
    }
    PaneArrangement { anchors.fill: parent; host: app; visible: app.layoutEditing; z: 20 }
    DropArea {
        anchors.fill: parent
        onEntered: drag => { drag.accepted = drag.hasUrls }
        onDropped: drop => { if (drop.hasUrls && drop.urls.length) { const file = drop.urls[0].toString(); if (viewer.compare.place(file)) app.focusContent(); else { viewer.open(file); app.showCanvas() } drop.acceptProposedAction() } }
        Rectangle { anchors.fill: parent; visible: parent.containsDrag; color: Qt.alpha(Theme.primary, 0.15); border.width: Theme.focusWidth; border.color: Theme.primary }
    }
    Rectangle {
        id: topPanel
        objectName: "topBar"
        x: app.paneRect("topbar").x; y: app.paneRect("topbar").y
        width: app.paneRect("topbar").width; height: app.paneRect("topbar").height
        color: Theme.surface
        visible: width > 0 && height > 0
        HoverHandler { id: topBar }
        // A horizontal bar collapses optional items by measured fit rather than fixed window widths, so the window
        // controls and a minimum title (the frameless drag target) always keep their room. Yield order: the lock
        // label first, then "Show frame", then Sort. Implicit widths do not depend on visibility, so no binding loop.
        readonly property bool horizontalBar: barGridtopbar.columns !== 1
        // TAB-FILE-NAME: a file name cut any shorter than this says too little about which photo is open.
        readonly property real nameMinimum: Math.round(96 * Theme.textScale)
        // With folder tabs the strip needs room for one elided tab, its close button and New tab (N-5), so Sort yields sooner.
        readonly property real titleMinimum: !tabbed ? nameMinimum : nameMinimum + 2 * Theme.gapMd
            + (yieldLevel > 1 ? 0 : 2 * Theme.buttonWidth + 2 * barGridtopbar.columnSpacing)
        readonly property real modeSpace: {
            const gap = barGridtopbar.columnSpacing
            let need = 2 * Theme.gapMd + brandMark.Layout.preferredWidth + brandMark.Layout.rightMargin + gap
            if (yieldLevel > 1) need -= brandMark.Layout.preferredWidth + brandMark.Layout.rightMargin + gap
            for (const item of [openButton, foldersButton, settingsButton])
                need += item.implicitWidth + gap
            const divider = Theme.borderWidth + 2 * Theme.gapXs + gap // BarDivider carries its own side margins
            need += divider + titleMinimum + gap
            if (exitFullScreenButton.visible) need += exitFullScreenButton.implicitWidth + gap
            if (app.ownsTitleBar) {
                need += divider + minimizeButton.implicitWidth + gap + closeButton.implicitWidth + gap
                if (maximizeButton.visible) need += maximizeButton.implicitWidth + gap
            }
            if (paneLayout.locked) need += Theme.buttonWidth + gap
            return topbarScroll.availableWidth - need
        }
        readonly property real otherTabRoom: tabbed ? tabRoom + Theme.gapXxs : 0 // Sort and "Show frame" go before the tab beside the one that names the file
        readonly property real fitBudget: modeSpace - (app.modeCompact ? modeMenuButton.implicitWidth : modeSelector.implicitWidth) - barGridtopbar.columnSpacing
        readonly property bool fitSort: !horizontalBar || yieldLevel === 0 && fitBudget - otherTabRoom >= sortButton.implicitWidth + barGridtopbar.columnSpacing
        readonly property real afterSort: fitBudget - (fitSort ? sortButton.implicitWidth + barGridtopbar.columnSpacing : 0)
        readonly property bool fitShowFrame: !horizontalBar || yieldLevel === 0 && afterSort - otherTabRoom >= showFrameButton.implicitWidth + barGridtopbar.columnSpacing
        readonly property real afterShowFrame: afterSort - (app.frameless && fitShowFrame ? showFrameButton.implicitWidth + barGridtopbar.columnSpacing : 0)
        // TAB-FILE-NAME: once Sort and "Show frame" are gone the open file's name still needs its room, down to the smallest window and up
        // to the largest text. 1: the labelled buttons become icons. 2: so does the view menu, and the brand mark, New tab and the active
        // tab's close button go; their commands and shortcuts stay. The sums use text widths, not the buttons, so there is no binding loop.
        readonly property int yieldLevel: {
            if (!horizontalBar) return 0
            const gap = barGridtopbar.columnSpacing, divider = Theme.borderWidth + 2 * Theme.gapXs + gap, icon = Theme.buttonWidth, inner = 2 * openButton.contentItem.spacing // around a button's centred label
            const fullScreen = exitFullScreenButton.visible, labels = fullScreen ? 4 : 3
            let need = 2 * Theme.gapMd + divider + gap + nameMinimum + (tabbed ? 2 * Theme.gapMd : 0) + labels * gap
            if (app.ownsTitleBar) need += divider + (maximizeButton.visible ? 3 : 2) * (icon + gap)
            if (paneLayout.locked) need += icon + gap
            const optional = brandMark.Layout.preferredWidth + brandMark.Layout.rightMargin + gap + modeLabel.advanceWidth + 2 * (Theme.gapSm + Theme.gapXxs) + inner + (tabbed ? 2 * (icon + gap) : 0)
            const labelled = barLabels.advanceWidth + (fullScreen ? exitLabel.advanceWidth : 0) + labels * (2 * Theme.gapMd + inner)
            const room = topbarScroll.availableWidth - need - optional
            return room >= labelled ? 0 : room >= labels * icon ? 1 : 2
        }
        TextMetrics { id: barLabels; font: openButton.font; text: openButton.text + foldersButton.text + settingsButton.text }
        TextMetrics { id: exitLabel; font: openButton.font; text: exitFullScreenButton.text }
        TextMetrics { id: modeLabel; font: openButton.font; text: modeMenuButton.text }
        // With folder tabs the name stands beside them, or takes over the active tab's label where a bar has no room for both.
        // Neither depends on the name itself, so stepping through photos never moves a tab.
        readonly property bool tabbed: viewer.tabs.length > 1
        readonly property real nameWidth: Math.round(Theme.buttonWidth * 5.5 * Theme.textScale)
        readonly property real tabRoom: 4 * Theme.buttonWidth + Theme.gapXxs // a short tab with its close button
        readonly property real besideRoom: Math.max(nameWidth, 2 * tabRoom - 2 * Theme.buttonWidth) + Theme.gapSm + barGridtopbar.columnSpacing // what two tabs and the name need on top of titleMinimum
        readonly property bool nameInTab: tabbed && horizontalBar && (yieldLevel > 0 || afterShowFrame < besideRoom)
        // What the bars name: what Delete takes, by actionTarget(). When it takes nothing, that is the photo shown. The models'
        // methods don't notify, so their properties and signals are read here to follow every change.
        property int treeChanges: 0
        readonly property var targetReads: ({ count: 0 }) // how often the targets were listed for the name; a test reads it
        Connections {
            target: folderTree
            function onModelReset() { ++topPanel.treeChanges }
            function onRowsInserted() { ++topPanel.treeChanges }
            function onRowsRemoved() { ++topPanel.treeChanges }
        }
        readonly property var shownItem: {
            const changes = [fileGrid.selectedCount, fileGrid.cursorRow, fileGrid.count, fileGrid.epoch, fileGrid.directory, treeChanges]
            const shown = { name: app.combinedMode ? app.shownName(app.previewItem) : displayNames.of(app.comparing ? compareFlow.selectedName : viewer.fileName), folder: app.combinedMode && app.previewState === "folder" }
            const ticked = fileGrid.selectedCount
            // A huge selection is counted, never listed, so that selecting stays quick.
            if (ticked > 500 && app.focusRegion !== "tree" && app.gridScope && app.paneAvailable("grid")) return { folder: false, name: qsTr("%Ln items selected", "", ticked) }
            ++targetReads.count
            const target = app.actionTarget(), paths = target.paths
            if (paths.length === 0) return shown
            if (paths.length === 1) return { name: app.shownName(paths[0]), folder: target.origin === "tree" || (app.gridScope ? fileGrid.kindAt(fileGrid.rowOf(paths[0])) === "folder" : shown.folder) }
            const photos = paths.every(path => fileGrid.kindAt(fileGrid.rowOf(path)) === "image")
            return { folder: false, name: photos ? qsTr("%Ln photos selected", "", paths.length) : qsTr("%Ln items selected", "", paths.length) } // always two or more
        }
        readonly property string shownFile: shownItem.name
        // While a folder loads in the Both view a command takes nothing: no name, but its place stays, so nothing flashes or moves.
        readonly property bool nameComing: app.combinedMode && app.previewState === "loading-folder" && shownFile.length === 0
        readonly property bool shownFolder: shownItem.folder
        readonly property bool fitLockLabel: !horizontalBar || yieldLevel === 0 && afterShowFrame - (tabbed && !nameInTab ? besideRoom : 0) >= lockLabelMeasure.implicitWidth - Theme.buttonWidth
        UiButton { id: lockLabelMeasure; visible: false; iconName: "lock"; text: qsTr("Layout locked") } // width of the labelled lock
        Rectangle { // edge against the canvas when no filmstrip sits below
            objectName: "topBarEdge"
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: Theme.borderWidth
            color: Theme.border
            visible: !filmstripPanel.visible
        }
        ScrollView {
            id: topbarScroll
            anchors.fill: parent
            clip: true
            contentWidth: availableWidth
            contentHeight: barGridtopbar.implicitHeight
            ScrollBar.vertical: UiScrollBar {}
        Item { // in the frameless mode, empty bar space is the title bar: drag moves, double-click maximizes
            objectName: "titleBarDragArea"
            width: topbarScroll.availableWidth
            height: Math.max(topbarScroll.availableHeight, barGridtopbar.implicitHeight)
            enabled: app.frameless && app.visibility !== Window.FullScreen // full screen has no title bar to move
            DragHandler { target: null; onActiveChanged: if (active) app.startSystemMove() }
            TapHandler { onDoubleTapped: app.toggleMaximized() }
        }
        GridLayout {
            id: barGridtopbar
            columns: app.paneState("topbar").region === "left" || app.paneState("topbar").region === "right" ? 1 : children.length
            rowSpacing: Theme.gapXs; columnSpacing: Theme.gapXs
            width: topbarScroll.availableWidth-2*Theme.gapMd
            x: Theme.gapMd
            y: Math.max(0,(topbarScroll.availableHeight-implicitHeight)/2)
            Image {
                id: brandMark
                objectName: "brandMark"
                visible: topPanel.yieldLevel < 2
                Layout.preferredWidth: 24; Layout.preferredHeight: 24
                Layout.rightMargin: Theme.gapXs
                source: "qrc:/brand/icons/app/" + (Theme.dark ? "dark" : "light") + "/glancelot-64.png"
                sourceSize.width: 48; sourceSize.height: 48
                fillMode: Image.PreserveAspectFit
                Accessible.ignored: true
            }
            UiButton { id: openButton; objectName: "openButton"; text: qsTr("Open"); iconName: iconOnly ? "file" : ""; iconOnly: topPanel.yieldLevel > 0; tip: app.withShortcut(qsTr("Open a photo"), "open"); onClicked: app.invoke("open") }
            UiButton {
                id: foldersButton
                objectName: "foldersToggle"
                text: qsTr("Folders")
                iconName: iconOnly ? "folder" : ""
                iconOnly: topPanel.yieldLevel > 0
                checkable: true
                checked: viewer.treeVisible
                tip: app.withShortcut(viewer.treeVisible ? qsTr("Hide the folder tree") : qsTr("Show the folder tree"), "tree")
                Accessible.description: viewer.treeVisible ? qsTr("Hide the folder tree") : qsTr("Show the folder tree")
                onClicked: { checked = Qt.binding(() => viewer.treeVisible); app.invoke("tree") }
            }
            Rectangle { // content mode: one segmented choice (GRID-PREVIEW-01); a menu in narrow windows
                id: modeSelector
                objectName: "contentModeSegments"
                visible: !app.modeCompact
                implicitWidth: modeRow.implicitWidth + 2 * Theme.gapXxs
                implicitHeight: Theme.controlHeight
                radius: Theme.radiusControl
                color: "transparent"
                border.width: Theme.borderWidth
                border.color: Theme.border
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("View")
                Row {
                    id: modeRow
                    x: Theme.gapXxs
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.gapXxs
                    Repeater {
                        model: app.contentModes
                        delegate: ChoiceButton {
                            required property var modelData
                            objectName: "contentMode-" + modelData.id
                            implicitHeight: Theme.controlHeight - 2 * Theme.gapXxs
                            cornerRadius: Theme.radiusControl - Theme.gapXxs // concentric with the group outline
                            iconName: modelData.icon
                            text: modelData.label
                            selected: paneLayout.contentMode === modelData.id
                            tip: app.withShortcut(modelData.tip, modelData.command)
                            Accessible.name: modelData.tip
                            onClicked: app.invoke(modelData.command)
                        }
                    }
                }
            }
            UiButton {
                id: modeMenuButton
                objectName: "contentModeMenu"
                visible: app.modeCompact
                readonly property var current: app.comparing ? { label: qsTr("Compare"), icon: "split", tip: qsTr("Photos side by side") } : app.contentModes.find(mode => mode.id === paneLayout.contentMode) || app.contentModes[0]
                text: current.label
                iconName: iconOnly ? current.icon : ""
                iconOnly: topPanel.yieldLevel > 1
                leftPadding: iconOnly ? 0 : Theme.gapSm + Theme.gapXxs; rightPadding: leftPadding
                tip: modeMenu.visible ? "" : qsTr("Change view: photo, grid or both")
                Accessible.role: Accessible.ButtonMenu
                Accessible.name: qsTr("View: %1. Change view").arg(current.tip)
                onClicked: modeMenu.opened ? modeMenu.close() : modeMenu.open()
                Menu {
                    id: modeMenu
                    objectName: "contentModeMenuPopup"
                    y: parent.height + Theme.gapXs
                    margins: Theme.gapSm // kept inside narrow windows
                    padding: Theme.gapXs
                    background: Rectangle {
                        implicitWidth: 344 // the longest row (name and shortcut) never elides
                        radius: Theme.radiusControl
                        color: Theme.surface
                        border.width: Theme.borderWidth
                        border.color: Theme.border
                    }
                    ModeMenuItem { mode: app.contentModes[0] }
                    ModeMenuItem { mode: app.contentModes[1] }
                    ModeMenuItem { mode: app.contentModes[2] }
                }

            }
            UiButton {
                id: sortButton
                objectName: "sortButton"
                visible: topPanel.fitSort
                iconName: viewer.sortDescending ? "arrow-down" : "arrow-up"
                text: ({ name: qsTr("Name"), modified: qsTr("Date modified"), size: qsTr("Size"), shuffle: qsTr("Shuffle"), captured: qsTr("Date taken"), dimensions: qsTr("Dimensions") }[viewer.sortKey])
                enabled: viewer.fileCount > 0
                onClicked: app.invoke("sort")
                tip: viewer.bindingFor("sort-reverse").length
                     ? qsTr("%1; reverse with %2").arg(app.withShortcut(qsTr("Cycle file order"), "sort")).arg(viewer.bindingFor("sort-reverse"))
                     : app.withShortcut(qsTr("Cycle file order"), "sort")
                readonly property string orderName: ({ name: qsTr("name"), modified: qsTr("date modified"), size: qsTr("size"), shuffle: qsTr("shuffle"), captured: qsTr("date taken"), dimensions: qsTr("dimensions") }[viewer.sortKey]) || ""
                Accessible.name: viewer.sortDescending ? qsTr("File order: %1, descending").arg(orderName) : qsTr("File order: %1, ascending").arg(orderName)
                Accessible.description: qsTr("Changes the order of photos inside folders, not the folder order")
            }
            BarDivider { id: topBarDivider; objectName: "topBarDivider" }
            // F015 tab strip: shown while there are two or more tabs. Each tab is a saved location.
            Flickable {
                id: tabStrip
                objectName: "tabStrip"
                visible: viewer.tabs.length > 1
                Layout.fillWidth: visible
                Layout.preferredHeight: Theme.controlHeight
                Layout.preferredWidth: Theme.buttonWidth * 5 // the strip takes the room left over; its content never sets the bar's width
                Layout.minimumWidth: topPanel.tabbed && !topPanel.nameInTab && topPanel.horizontalBar ? 2 * topPanel.tabRoom : 0 // two tabs stay in view beside the name
                Layout.horizontalStretchFactor: visible ? 3 : -1 // next to the name
                Layout.maximumWidth: topPanel.nameInTab ? Number.POSITIVE_INFINITY : viewer.tabs.length * (Theme.buttonWidth * 7 + Theme.gapXxs) // the widest its tabs get; the name takes the rest
                clip: true
                contentWidth: tabRow.implicitWidth // not childrenRect: that shrinks for a moment when a photo step builds the tabs anew, and the strip would jump to its start
                rightMargin: interactive && !topPanel.nameInTab ? tabCap + Theme.buttonWidth : 0 // room to end on a tab boundary; beside a named tab the last one ends at the strip's edge
                interactive: contentWidth > width
                boundsBehavior: Flickable.StopAtBounds
                flickableDirection: Flickable.HorizontalFlick
                Accessible.role: Accessible.PageTabList
                Accessible.name: qsTr("Folder tabs")
                // N-5: a tab never takes more than this much of the strip (long folder names elide, the full name is the
                // tooltip and accessible name), the strip scrolls when the tabs still do not fit, and the active tab with
                // its close button is always scrolled into view. The New tab button sits outside the scrolling part.
                // A tab plus its close button always fits the strip, down to the narrowest window (R3-N1).
                // The active tab that names the file leaves room for one more tab while the name stays readable.
                readonly property real closeRoom: topPanel.yieldLevel > 1 ? 0 : Theme.buttonWidth
                readonly property real namedWidth: width - closeRoom
                readonly property real tabRoomLeft: topPanel.tabRoom + Theme.gapXxs
                // That tab stays in view however the strip is scrolled, at the side it would leave by, and is no wider than the name
                // needs meanwhile, so that the others show beside it.
                property bool scrolled: false // by the wheel or a drag; until the pointer leaves, the tabs change or a drag is some seconds past
                property int focusedTab: -1
                readonly property bool browsing: topPanel.nameInTab && (scrolled || (focusedTab >= 0 && focusedTab !== viewer.activeTab))
                onBrowsingChanged: Qt.callLater(revealActive)
                // A bar too narrow for the name and another tab gives the tab with the keys the strip; the status bar names the file meanwhile.
                readonly property real otherCap: width - namedMinimum - 2 * closeRoom - Theme.gapXxs // for the label of a tab beside the name
                readonly property bool nameAway: topPanel.nameInTab && focusedTab >= 0 && focusedTab !== viewer.activeTab && otherCap < 2 * Theme.buttonWidth && paneLayout.panes.statusbar.visible
                onNameAwayChanged: Qt.callLater(revealActive)
                onMovementStarted: { scrolled = true; scrolledRest.stop() }
                onMovementEnded: scrolledRest.restart()
                HoverHandler { id: stripHover; parent: tabStrip; onHoveredChanged: if (!hovered && !tabStrip.moving && !scrolledRest.running) tabStrip.scrolled = false }
                Timer { id: scrolledRest; interval: 3000; onTriggered: if (!stripHover.hovered) tabStrip.scrolled = false } // after a drag: time to tap the tab it brought
                readonly property real namedMinimum: topPanel.nameMinimum + 2 * Theme.gapMd
                readonly property real tabCap: topPanel.nameInTab ? Math.max(Theme.buttonWidth * 1.5, browsing ? Math.min(namedWidth, namedMinimum) : namedWidth - tabRoomLeft >= namedMinimum ? namedWidth - tabRoomLeft : namedWidth) : Math.max(Theme.buttonWidth * 1.5, Math.min(Math.max(Theme.buttonWidth * 3, Math.min(Theme.buttonWidth * 6, Math.floor((width - Theme.gapXxs) / 2) - Theme.buttonWidth)), width - Theme.buttonWidth))
                function reveal(item) {
                    if (!item || width <= 0) return
                    const left = item.x, right = item.x + item.width
                    const named = topPanel.nameInTab && !nameAway ? tabRepeater.itemAt(viewer.activeTab) : null
                    if (named && named !== item) { // at the side that the named tab doesn't cover
                        contentX = Math.max(0, left < named.x ? left : right - width)
                        return
                    }
                    if (left < contentX) contentX = Math.max(0, left)
                    else if (right > contentX + width) {
                        // Scroll no further than needed, then on to the next tab boundary so no tab shows as a clipped sliver
                        // at the left edge (the margin below leaves room for that last step).
                        let target = right - width
                        for (let i = 0; i < tabRepeater.count; ++i) {
                            const tab = tabRepeater.itemAt(i)
                            if (tab && tab.x >= target - 0.5) { target = tab.x; break }
                        }
                        target = Math.min(target, item.x) // never past the active tab itself (a row wider than the strip starts at its own left edge)
                        contentX = Math.min(Math.max(0, target), Math.max(0, contentWidth + rightMargin - width))
                    }
                }
                function noteFocus(index, focused, item) {
                    if (focused) { focusedTab = index; reveal(item) }
                    else if (focusedTab === index) focusedTab = -1
                }
                function revealActive() {
                    tabRow.forceLayout() // tabs that were just built all stand at 0 until the next frame
                    if (browsing && focusedTab < 0) contentX = Math.max(0, Math.min(contentX, contentWidth - width))
                    else reveal(tabRepeater.itemAt(browsing ? focusedTab : viewer.activeTab))
                }
                onWidthChanged: Qt.callLater(revealActive)
                onContentWidthChanged: Qt.callLater(revealActive)
                // tabsChanged comes with every change of the viewer's state, also in the middle of a drag. Only another tab or number of
                // tabs ends the scrolling at once; another photo does too, but not under a finger or before its tab could be tapped.
                readonly property string tabSet: viewer.tabs.length + "/" + viewer.activeTab
                onTabSetChanged: { scrolled = false; scrolledRest.stop() }
                readonly property string photo: viewer.filePath
                onPhotoChanged: if (!moving && !scrolledRest.running) scrolled = false
                Connections { target: viewer; function onTabsChanged() { Qt.callLater(tabStrip.revealActive) } }
                WheelHandler { // a wheel over the strip scrolls it sideways
                    target: null
                    enabled: tabStrip.interactive
                    onWheel: event => {
                        tabStrip.scrolled = true
                        if (!stripHover.hovered) scrolledRest.restart() // no pointer that could leave
                        tabStrip.contentX = Math.max(0, Math.min(tabStrip.contentWidth + tabStrip.rightMargin - tabStrip.width, tabStrip.contentX - (event.angleDelta.x || event.angleDelta.y)))
                    }
                }
                Row {
                    id: tabRow
                    spacing: Theme.gapXxs
                    Repeater {
                        id: tabRepeater
                        model: viewer.tabs
                        // Every photo step builds the tabs anew, and a tab that goes doesn't report that it lost the keys.
                        onItemRemoved: index => { if (index === tabStrip.focusedTab) tabStrip.focusedTab = -1 }
                        delegate: Row {
                            required property var modelData
                            required property int index
                            spacing: 0
                            readonly property real pinned: tabButton.namesFile ? Math.max(tabStrip.contentX - x, Math.min(0, tabStrip.contentX + tabStrip.width - x - width)) : 0
                            z: pinned === 0 ? 0 : 1
                            transform: Translate { x: pinned }
                            UiButton {
                                id: tabButton
                                objectName: "tab-" + index
                                readonly property bool namesFile: topPanel.nameInTab && !tabStrip.nameAway && modelData.active && (topPanel.shownFile.length > 0 || topPanel.nameComing)
                                readonly property string title: displayNames.of(modelData.title)
                                text: title
                                width: namesFile ? tabStrip.tabCap : Math.min(implicitWidth, !topPanel.nameInTab ? tabStrip.tabCap : tabStrip.nameAway ? Math.min(Theme.buttonWidth * 3, tabStrip.width - tabStrip.closeRoom) : Math.max(Theme.buttonWidth * 2, Math.min(Theme.buttonWidth * 3, tabStrip.otherCap)))
                                // The label elides inside the capped width (a layout would not shrink it); the natural width
                                // still comes from the text, so a short name keeps a short tab.
                                contentItem: Item {
                                    implicitWidth: tabLabel.implicitWidth
                                    implicitHeight: tabLabel.implicitHeight
                                    NameLabel {
                                        id: tabLabel
                                        folder: tabButton.namesFile && topPanel.shownFolder
                                        anchors.fill: parent
                                        text: tabButton.namesFile ? topPanel.shownFile : tabButton.text
                                        font: tabButton.font
                                        color: tabButton.foreground
                                        elide: tabButton.namesFile ? Text.ElideMiddle : Text.ElideRight
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                }
                                selected: modelData.active
                                Rectangle { z: -1; anchors.fill: parent; visible: pinned !== 0; color: Theme.surface } // over the tabs behind it
                                tip: namesFile ? topPanel.shownFile + "\n" + displayNames.of(modelData.folder) : displayNames.of(modelData.folder)
                                Accessible.description: !namesFile ? "" : topPanel.shownFolder ? qsTr("Folder %1").arg(topPanel.shownFile) : topPanel.shownFile
                                Accessible.role: Accessible.PageTab
                                Accessible.name: modelData.active ? qsTr("%1, selected").arg(title) : title
                                onClicked: viewer.activateTab(index)
                                onVisualFocusChanged: tabStrip.noteFocus(index, visualFocus, parent) // keys only: a strip that moves under a press loses the click
                            }
                            UiButton {
                                objectName: "tabClose-" + index
                                visible: topPanel.yieldLevel < 2
                                iconName: "close"
                                iconOnly: true
                                text: qsTr("Close tab %1").arg(displayNames.of(modelData.title))
                                Rectangle { z: -1; anchors.fill: parent; visible: pinned !== 0; color: Theme.surface } // over the tabs behind it
                                onClicked: viewer.closeTab(index)
                                onVisualFocusChanged: tabStrip.noteFocus(index, visualFocus, parent) // keys only: a strip that moves under a press loses the click
                            }
                        }
                    }
                }
            }
            UiButton { // outside the scrolling strip so it is never pushed out of view
                objectName: "tabNew"
                visible: topPanel.tabbed && topPanel.yieldLevel < 2
                iconOnly: true
                iconName: "folder-open"
                text: qsTr("New tab")
                onClicked: viewer.newTab()
            }
            NameLabel {
                id: fileTitle
                objectName: "topBarTitle"
                visible: !topPanel.nameInTab
                text: topPanel.shownFile || (topPanel.nameComing ? "" : qsTr("No photo open"))
                folder: topPanel.shownFolder
                horizontalAlignment: Text.AlignLeft // a right-to-left name stays beside the tabs
                Layout.fillWidth: true
                Layout.minimumWidth: topPanel.tabbed && topPanel.horizontalBar ? topPanel.nameMinimum : 0
                Layout.preferredWidth: topPanel.tabbed && topPanel.horizontalBar ? topPanel.nameWidth : -1
                Layout.horizontalStretchFactor: topPanel.tabbed ? 1 : -1
                Layout.leftMargin: topPanel.tabbed && topPanel.horizontalBar ? Theme.gapSm : 0
                HoverHandler { id: titleHover }
                ToolTip.visible: titleHover.hovered && truncated
                ToolTip.delay: 600
                ToolTip.text: text
                // Like a native caption, an inactive window shows its title in the muted role (still >= 4.5:1).
                color: topPanel.shownFile && app.active ? Theme.text : Theme.muted
                font.pixelSize: Theme.textBody
            }
            UiButton { // lock state stays visible outside Settings; activating it unlocks
                objectName: "layoutLockIndicator"
                visible: paneLayout.locked
                iconName: "lock"
                // In a narrow horizontal bar the label yields so the window controls keep their room; the name stays
                // the tooltip and accessible name.
                iconOnly: !topPanel.fitLockLabel
                text: qsTr("Layout locked")
                tip: app.withShortcut(qsTr("Workspace layout is locked. Select to unlock"), "layout-lock")
                Accessible.name: qsTr("Workspace layout locked. Unlock layout")
                onClicked: app.invoke("layout-lock")
            }
            UiButton {
                id: settingsButton
                objectName: "settingsButton"
                text: qsTr("Settings")
                iconName: iconOnly ? "settings" : ""
                iconOnly: topPanel.yieldLevel > 0
                tip: viewer.bindingFor("palette").length
                     ? qsTr("%1. Find a command: %2").arg(app.withShortcut(qsTr("Settings, palettes and shortcuts"), "settings")).arg(viewer.bindingFor("palette"))
                     : app.withShortcut(qsTr("Settings, palettes and shortcuts"), "settings")
                onClicked: app.invoke("settings")
            }
            UiButton { id: exitFullScreenButton; text: qsTr("Exit full screen"); iconName: iconOnly ? "restore" : ""; iconOnly: topPanel.yieldLevel > 0; visible: app.visibility === Window.FullScreen; tip: app.withShortcut(qsTr("Exit full screen"), "fullscreen"); onClicked: app.invoke("fullscreen") }
            // Window controls must never be pushed out of a narrow bar, so "Show frame" yields its room there; the
            // command stays in Settings and command search, with its shortcut.
            UiButton { id: showFrameButton; objectName: "showFrameButton"; text: qsTr("Show frame"); visible: app.frameless && topPanel.fitShowFrame; tip: app.withShortcut(qsTr("Restore the system title bar"), "frameless"); onClicked: app.invoke("frameless") }
            BarDivider { id: windowDivider; visible: app.ownsTitleBar }
            WindowControl { id: minimizeButton; objectName: "minimizeButton"; text: qsTr("Minimize"); iconName: "minimize"; visible: app.ownsTitleBar; onClicked: app.showMinimized() }
            WindowControl {
                id: maximizeButton
                objectName: "maximizeButton"
                readonly property bool maximized: app.visibility === Window.Maximized
                text: maximized ? qsTr("Restore") : qsTr("Maximize")
                iconName: maximized ? "restore" : "maximize"
                visible: app.frameless && app.visibility !== Window.FullScreen
                onClicked: app.toggleMaximized()
            }
            WindowControl { id: closeButton; objectName: "closeButton"; variant: "danger-quiet"; text: qsTr("Close window"); iconName: "close"; visible: app.ownsTitleBar; onClicked: app.close() }
        }
        }
    }
    Filmstrip {
        id: filmstripPanel
        objectName: "filmstrip"
        pathKey: app.pathKey
        compact: app.height < 480
        x: app.paneRect("filmstrip").x; y: app.paneRect("filmstrip").y
        width: app.paneRect("filmstrip").width; height: app.paneRect("filmstrip").height
        vertical: app.paneState("filmstrip").region === "left" || app.paneState("filmstrip").region === "right"
        visible: width > 0 && height > 0
        onItemActivated: canvas.forceActiveFocus()
        onStepped: by => app.invoke(by > 0 ? "next" : "previous")
        onMenuRequested: (path, cell, x, y) => { if (!app.modalOpen) { menuPath = path; const at = cell.mapToItem(app.contentItem, x, y); filmstripMenu.popup(app.contentItem, at.x, at.y) } }
    }
    FolderTree {
        id: treePanel
        z: -2 // Stable controller layer survives native reparenting.
        objectName: "folderTree"
        compact: app.width < 720 || app.height < 480
        x: app.paneRect("tree").x; y: app.paneRect("tree").y
        width: app.paneRect("tree").width; height: app.paneRect("tree").height
        maximumWidth: Math.max(200, Math.round(app.width * 0.45))
        layoutFrozen: true
        host: app
        arrangementMode: app.layoutEditing
        onResizeCommitted: extent => paneLayout.resize("tree", extent)
        visible: width > 0 && height > 0
        onDismissed: { if(app.stopDownload()||app.stopWaiting())return;if(app.layoutEditing)app.layoutEditing=false;app.focusContent() }
        // Hiding a focused panel must not strand keyboard input on an invisible item.
        onVisibleChanged: if (!visible && !app.modalOpen) app.focusContent()
    }
    Rectangle {
        id: metadataBackdrop
        objectName: "metadataBackdrop"
        z: -1
        x: app.workspace._metadataColumn.x; y: app.workspace._metadataColumn.y
        width: app.workspace._metadataColumn.width; height: app.workspace._metadataColumn.height
        visible: width > 0 && height > 0
        color: Theme.surface
        Rectangle { anchors.left: parent.left; width: Theme.borderWidth; height: parent.height; color: Theme.border } // the pane's own edge, continued
    }
    MetadataHud {
        id: metadataPanel
        z: -1 // Stable controller layer survives native reparenting.
        objectName: "metadataHud"
        x: app.paneRect("metadata").x; y: app.paneRect("metadata").y
        width: app.paneRect("metadata").width; height: app.paneRect("metadata").height
        visible: width > 0 && height > 0
        model: viewer.metadataModel
        capabilities: app.capabilityModel
        about: app.comparing ? displayNames.of(viewer.fileName) : ""
        onCloseRequested: app.closeInspector()
    }
    DeleteFlow { // DELETE-01 confirmation, progress, notice and results
        id: deleteFlow
        objectName: "deleteFlow"
        host: app
        noticeFloor: transferHud
        noticeClear: app.downloadRect
        ownTabOrder: app.combinedMode
        onNoticeLeft: forward => { if (forward) app.focusAfterNotice(); else app.focusBeforeNotice() }
        anchors.fill: parent
        z: 25
        // The preview's message too, such as the one that nothing matches the filter. Not "Loading folder…", which would make the notice blink.
        readonly property real previewSays: previewStatePanel.visible && previewStatePanel.stateName !== "loading-folder" ? recoveryState.messageEnd : 0
        noticeTop: Math.max(app.isDetached("preview") ? 0 : Math.max(recoveryState.end, previewSays, emptyState.visible ? emptyState.y + emptyState.height * (1 + emptyState.scale) / 2 : 0),
                            photoGrid.visible && !app.isDetached("grid") ? photoGrid.y + photoGrid.stateEnd : 0) // B9
        noticeBottom: Math.min(cullingBar.detached ? Infinity : cullingBar.noticeFloor, statusToast.visible && statusToast.waiting ? statusToast.y : Infinity)
        onFlowClosed: Qt.callLater(() => { if (!app.modalOpen) app.focusContent() }) // the results of a paste may open now
    }
    ShownPhotos { host: app; grid: photoGrid; deleteFlow: deleteFlow; transferFlow: transferFlow } // C2B
    RenameFlow { // RENAME-01 (F018) in-browser rename and new folder dialogs
        id: renameFlow
        objectName: "renameFlow"
        host: app
        treePane: treePanel
        mutationService: viewer.mutationService
        anchors.fill: parent
        z: 26
        onFlowClosed: if (!app.modalOpen) Qt.callLater(app.focusContent)
        onNoticeRequested: (text, keep, group) => {
            if (group) deleteFlow.joinNotice(text, "alert", group); else if (keep) deleteFlow.keepNotice(text, "alert"); else deleteFlow.showNotice(text, "warning")
        }
    }
    TransferFlow { // ASSET-GROUP (F022) the copy and move confirmation behind Paste; owns cut, copy and paste
        id: transferFlow
        objectName: "transferFlow"
        host: app
        treePane: treePanel
        service: viewer.copyMoveService
        trashFlow: deleteFlow
        renameFlow: renameFlow
        anchors.fill: parent
        z: 26
        onFlowClosed: if (!app.modalOpen) Qt.callLater(app.focusContent)
        onNoticeRequested: text => { // a refusal, or that copies couldn't be confirmed, which stays
            if (text === unconfirmedText) deleteFlow.keepNotice(text, "info"); else deleteFlow.showNotice(text, "info")
        }
    }
    WorkspaceRestore { host: app; notices: deleteFlow } // B9 (F057)
    KeptMarks { id: keptMarks; host: app; notices: deleteFlow; anchors.fill: parent; onClosed: if (!app.modalOpen) Qt.callLater(app.focusContent) } // MARKS-AT-FORCED-EXIT
    SavingMarks { // C2A: the window waits for marks that are being written
        id: savingMarks
        host: app
        shownAs: transferFlow.shownAs
        anchors.fill: parent
        onClosed: if (!app.modalOpen) Qt.callLater(app.focusContent)
    }
    UnseenClosing { id: unseenClosing; flow: transferFlow; trash: deleteFlow; marks: savingMarks; view: canvas; window: app } // D3
    TransferHud { // COPY-MOVE-01 (F020) async file copy and move progress HUD
        id: transferHud
        objectName: "transferHud"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.gapXl
        service: viewer.copyMoveService
        z: 23
    }
    Rectangle {
        id: bottomPanel
        x: app.paneRect("statusbar").x; y: app.paneRect("statusbar").y
        width: app.paneRect("statusbar").width; height: app.paneRect("statusbar").height
        visible: width > 0 && height > 0
        color: Theme.surface
        HoverHandler { id: bottomHover }
        Rectangle {
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: Theme.borderWidth
            color: Theme.border
        }
        ScrollView {
            id: statusbarScroll
            anchors.fill: parent
            clip: true
            contentWidth: availableWidth
            contentHeight: barGridstatusbar.implicitHeight
            ScrollBar.vertical: UiScrollBar {}
        GridLayout {
            id: barGridstatusbar
            columns: app.paneState("statusbar").region === "left" || app.paneState("statusbar").region === "right" ? 1 : children.length
            rowSpacing: Theme.gapXs; columnSpacing: Theme.gapXs
            width: statusbarScroll.availableWidth-2*Theme.gapMd
            x: Theme.gapMd
            y: Math.max(0,(statusbarScroll.availableHeight-implicitHeight)/2)
            // TAB-FILE-NAME: the bar that has to name the file keeps room for the name first. The other parts follow in the order of
            // this list as far as they fit. A wide bar shows them all; large text in a small window (E6) doesn't leave room for all.
            readonly property bool naming: columns !== 1 && statusTitle.held
            readonly property var fitted: {
                if (columns === 1) return null
                let room = width - (naming ? topPanel.nameMinimum + Theme.gapSm : 0), summary = gridSummary.most
                const around = item => item.Layout.leftMargin + item.Layout.rightMargin + columnSpacing
                const take = items => {
                    let need = 0
                    for (const item of items) if (item.wanted) need += Math.min(item.implicitWidth, item === gridSummary ? gridSummary.most : item.Layout.maximumWidth) + around(item)
                    if (need > room && !naming && items[0] === gridSummary && room - around(gridSummary) >= 120) need = summary = room // a status may end in "…"
                    if (need > room) return false
                    room -= need
                    return true
                }
                take([slideshowLabel, chordLabel])
                const items = [[statusOpen], [statusBack], [statusInfo], [statusPrevious, statusNext], [gridCounter], [statusZoom], [photoCounter], [statusFit], [statusRotate], [gridSummary], [photoSize]]
                    .filter(items => take(items)).reduce((all, items) => all.concat(items), [])
                return { items: items, summary: summary === gridSummary.most ? summary : summary - around(gridSummary) }
            }
            function keeps(item) { return item.wanted && (!fitted || fitted.items.indexOf(item) >= 0) }
            UiButton { id: statusPrevious; objectName: "statusPrevious"; text: qsTr("Previous"); readonly property bool wanted: !app.gridMode && !app.combinedMode; visible: barGridstatusbar.keeps(statusPrevious); enabled: viewer.fileCount > 0; tip: app.withShortcut(qsTr("Previous photo"), "previous"); onClicked: app.invoke("previous") }
            BarLabel {
                id: photoCounter
                objectName: "photoCounter"
                // The photo of a folder that is lost stays on screen, and nobody knows its place then.
                readonly property bool wanted: !app.gridMode && !app.combinedMode && (viewer.fileCount > 0 || !viewer.imageReady)
                visible: barGridstatusbar.keeps(photoCounter)
                text: viewer.fileCount > 0 ? qsTr("%1 of %2").arg(viewer.currentIndex.toLocaleString(Qt.locale(), "f", 0)).arg(viewer.fileCount.toLocaleString(Qt.locale(), "f", 0)) : qsTr("No photo")
                Layout.leftMargin: Theme.gapXs; Layout.rightMargin: Theme.gapXs
            }
            UiButton { id: statusNext; objectName: "statusNext"; text: qsTr("Next"); readonly property bool wanted: !app.gridMode && !app.combinedMode; visible: barGridstatusbar.keeps(statusNext); enabled: viewer.fileCount > 0; tip: app.withShortcut(qsTr("Next photo"), "next"); onClicked: app.invoke("next") }
            BarLabel {
                id: gridCounter
                readonly property bool wanted: app.paneAvailable("grid")
                visible: barGridstatusbar.keeps(gridCounter)
                font.features: { "tnum": 1 }
                text: fileGrid.arriving && photoGrid.selectedCount > 1 ? qsTr("%1 selected of %2 so far").arg(photoGrid.selectedCount.toLocaleString(Qt.locale(), "f", 0)).arg(fileGrid.count.toLocaleString(Qt.locale(), "f", 0))
                    : fileGrid.arriving && photoGrid.selectedIndex >= 0 ? qsTr("%1 of %2 so far").arg((photoGrid.selectedIndex + 1).toLocaleString(Qt.locale(), "f", 0)).arg(fileGrid.count.toLocaleString(Qt.locale(), "f", 0))
                    : photoGrid.selectedCount > 1 ? qsTr("%1 selected").arg(photoGrid.selectedCount.toLocaleString(Qt.locale(), "f", 0))
                    : photoGrid.selectedIndex >= 0 ? qsTr("%1 of %2").arg((photoGrid.selectedIndex + 1).toLocaleString(Qt.locale(), "f", 0)).arg(fileGrid.count.toLocaleString(Qt.locale(), "f", 0)) : qsTr("No selection")
                Layout.leftMargin: Theme.gapXs
            }
            BarLabel {
                id: gridSummary
                objectName: "gridSummary"
                readonly property bool wanted: app.paneAvailable("grid") && app.width > 680
                visible: barGridstatusbar.keeps(gridSummary)
                readonly property real most: Math.max(120, app.width - (app.combinedMode ? 760 : 520))
                Layout.maximumWidth: barGridstatusbar.fitted ? barGridstatusbar.fitted.summary : most
                Layout.leftMargin: Theme.gapMd
                elide: Text.ElideRight
                text: viewer.recovery.waitingFolder.length > 0 ? app.waitingText() : app.withRawPreview(fileGrid.selectedCount > 0 && fileGrid.selectedSummary.length > 0 ? fileGrid.selectedSummary : (viewer.status.length > 0 ? (app.openFailed && viewer.status === app.failureStatus ? app.failureReason : viewer.status) : qsTr("Arrow keys move · Shift or Ctrl selects · Enter opens · Backspace goes up")))
                color: (fileGrid.selectedCount > 0 && fileGrid.selectedSummary.length > 0) || viewer.status.length > 0 || app.rawPreviewShown ? Theme.text : Theme.muted
            }
            BarLabel { // F031: the slideshow state, with its pace
                objectName: "slideshowIndicator"
                id: slideshowLabel
                readonly property bool wanted: app.slideshowOn
                visible: wanted
                Layout.leftMargin: Theme.gapSm
                text: qsTr("Slideshow · %1 s").arg(app.slideshowSeconds)
                color: Theme.text
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Slideshow running, %1 seconds per photo. Escape stops it.").arg(app.slideshowSeconds)
            }
            BarLabel { // INPUT-02: the first key of a two-key shortcut was pressed; the second key or Escape ends it
                objectName: "chordPending"
                id: chordLabel
                readonly property bool wanted: app.chordPending
                visible: wanted
                Layout.leftMargin: Theme.gapSm
                text: qsTr("%1, …").arg(app.chordFirst)
                color: Theme.text
                font.family: Theme.monoFamily
                leftPadding: Theme.gapSm; rightPadding: Theme.gapSm; topPadding: Theme.gapXxs; bottomPadding: Theme.gapXxs
                background: Rectangle { radius: Theme.radiusSmall; color: Theme.surface; border.width: Theme.borderWidth; border.color: Theme.primary }
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Waiting for the next key after %1. Escape cancels.").arg(app.chordFirst)
            }
            NameLabel { // the bar's flexible space; it names the file when the top bar is hidden or has no room for the name
                id: statusTitle
                objectName: "statusBarTitle"
                Layout.fillWidth: true
                Layout.minimumWidth: barGridstatusbar.naming ? topPanel.nameMinimum : 0
                Layout.preferredHeight: held ? implicitHeight : 0
                Layout.leftMargin: held ? Theme.gapSm : 0
                readonly property bool here: !(paneLayout.panes.topbar.visible || app.frameless) || tabStrip.nameAway
                readonly property bool held: here && (topPanel.shownFile.length > 0 || topPanel.nameComing)
                text: here ? topPanel.shownFile : ""
                folder: topPanel.shownFolder
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignVCenter
                color: Theme.text
                font.pixelSize: Theme.textSmall
                font.features: { "tnum": 1 }
                Accessible.ignored: text.length === 0
            }
            UiButton { id: statusBack; readonly property bool wanted: app.gridMode; visible: barGridstatusbar.keeps(statusBack); text: qsTr("Back to photo"); tip: qsTr("Back to photo (Esc)"); onClicked: app.showCanvas() }
            UiButton { id: statusOpen; objectName: "gridOpenSelected"; readonly property bool wanted: app.paneAvailable("grid"); visible: barGridstatusbar.keeps(statusOpen); variant: "primary"; text: fileGrid.kindAt(photoGrid.selectedIndex) === "folder" ? qsTr("Open folder") : qsTr("Open"); enabled: photoGrid.selectedIndex >= 0 && fileGrid.kindAt(photoGrid.selectedIndex) !== "file"; tip: qsTr("Open the item under the cursor (Enter)"); onClicked: photoGrid.activate() }
            BarLabel { id: photoSize; objectName: "photoSize"; readonly property bool wanted: !app.gridMode && app.width > 780 && viewer.imageWidth > 0; visible: barGridstatusbar.keeps(photoSize); text: qsTr("%1 × %2").arg(viewer.imageWidth).arg(viewer.imageHeight); Layout.rightMargin: Theme.gapSm }
            UiButton {
                id: statusZoom
                readonly property bool wanted: !app.gridMode
                visible: barGridstatusbar.keeps(statusZoom)
                text: viewer.imageWidth > 0 ? qsTr("%1%").arg(Math.round(canvas.zoom*100)) : "–"
                font.features: { "tnum": 1 }
                enabled: viewer.imageWidth > 0
                onClicked: app.invoke("actual")
                tip: app.withShortcut(qsTr("Actual size: one image pixel per display pixel"), "actual")
                Accessible.name: viewer.imageWidth > 0 ? qsTr("Zoom %1 percent. Show actual size").arg(Math.round(canvas.zoom*100)) : qsTr("Actual size")
            }
            UiButton { id: statusFit; text: qsTr("Fit"); readonly property bool wanted: !app.gridMode; visible: barGridstatusbar.keeps(statusFit); enabled: viewer.imageWidth > 0; onClicked: app.invoke("fit"); tip: app.withShortcut(qsTr("Fit without enlarging"), "fit") }
            UiButton { id: statusRotate; text: qsTr("Rotate"); readonly property bool wanted: !app.gridMode && app.width > 680; visible: barGridstatusbar.keeps(statusRotate); enabled: viewer.imageWidth > 0; onClicked: app.invoke("rotate"); tip: app.withShortcut(qsTr("Rotate the view clockwise"), "rotate") }
            UiButton {
                id: statusInfo
                objectName: "infoButton"
                text: qsTr("Info")
                readonly property bool wanted: !app.gridMode
                visible: barGridstatusbar.keeps(statusInfo)
                checkable: true
                checked: app.inspectorShown
                tip: app.withShortcut(qsTr("Toggle metadata inspector"), "toggle-metadata")
                onClicked: { checked = Qt.binding(() => app.inspectorShown); app.invoke("toggle-metadata") }
            }
        }
        }
    }
    Rectangle { // status toast, centred on the part of the canvas no panel covers
        id: statusToast
        objectName: "statusToast"
        // In the grid and the combined view the status bar carries the status. Two things show here: a renderer failure, over the
        // preview, and a folder that is waited for (E4) when the bar has no room for that message or is hidden.
        readonly property bool paned: app.gridMode || app.combinedMode
        readonly property string rendererFault: app.gridMode || app.comparing || (app.combinedMode && !app.paneAvailable("preview")) ? "" : canvas.rendererError
        readonly property bool inBar: paned && gridSummary.visible && !gridSummary.truncated
        readonly property var area: app.combinedMode && rendererFault.length > 0 ? app.paneRect("preview") : app.workspace._clear
        x: area.x+(area.width-width)/2
        y: (app.downloadRect ? app.downloadRect.y-Theme.gapSm : cullingBar.shown && !cullingBar.detached ? cullingBar.y-Theme.gapSm : area.y+area.height-Theme.gapLg)-height
        width: Math.max(0,Math.min(area.width-2*Theme.gapMd,statusText.implicitWidth+2*Theme.gapLg))
        height: statusText.implicitHeight + 2 * Theme.gapSm + Theme.gapXxs
        radius: Theme.radiusCard
        color: Theme.surface
        border.width: Theme.borderWidth
        border.color: rendererFault.length > 0 ? Theme.danger : Theme.border
        // Only the controller's default "how to begin" hint is suppressed while the empty state says the same thing.
        // Every other status, including settings-load errors present at start-up, still shows (tested).
        readonly property bool defaultHint: viewer.status === "Open a photo to begin."
        // The canvas already says this, and keeps saying it when the bars hide.
        readonly property bool onCanvas: (app.openFailed && viewer.status === app.failureStatus) || (app.changedUnread && viewer.status === app.changedStatus)
            || (recoveryState.lost && (viewer.status === viewer.directoryError || viewer.status === viewer.recovery.lostFolderText))
            || app.downloadRect !== null // CLOUD-FILES: the box of the download says it
            || (emptyState.visible && emptyState.mode === "empty" && [qsTranslate("Status", "No supported images in this folder. Hidden photos were left out; you can show them in Settings, under Browsing."), "No supported images in this folder."].indexOf(viewer.status) >= 0) // E4
        readonly property bool waiting: viewer.recovery.waitingFolder.length > 0 && !emptyState.visible && !inBar // E4: also when the bars are hidden
        // Above a high marks bar in a low window there is no room for it. That bar goes meanwhile, because this says how to stop waiting.
        readonly property bool needsBarsPlace: waiting && !cullingBar.detached && cullingBar.y - Theme.gapSm - height < area.y
        // C2A: what a key did, or a notice above the bar, has this place meanwhile. Above a high bar in a low window there is none.
        // The message about a folder that is waited for only makes way for the moment that a key needs: a notice goes above it.
        readonly property bool stepsAside: rendererFault.length === 0 && !cullingBar.detached && (cullingBar.saying || (!waiting && cullingBar.shown && (deleteFlow.shownNotice.length > 0 || y < area.y)))
        visible: rendererFault.length > 0 || !stepsAside && (waiting || !paned && !app.comparing && (viewer.loading && app.downloadRect === null
                 || ((viewer.status.length > 0 || app.rawPreviewShown) && app.hudVisible && !onCanvas && !(emptyState.visible && defaultHint))))
        Label {
            textFormat: Text.PlainText
            id: statusText
            objectName: "statusText"
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width - 2 * Theme.gapLg)
            text: parent.rendererFault || (parent.waiting ? app.waitingText() : app.withRawPreview(viewer.status))
            color: parent.rendererFault.length > 0 ? Theme.danger : Theme.text
            wrapMode: Text.Wrap
            font.pixelSize: Theme.textSmall
            Accessible.role: Accessible.AlertMessage
        }
    }
    // F040 reference window: the pinned photo in its own window, with its own view (fit, wheel zoom, drag pan). It never
    // follows the main window's navigation; closing it, Escape or "Close the reference window" unpins.
    // D3: Qt never draws in a window again whose first try found no graphics card, so another one takes its place. This object
    // stays, the window doesn't: a delayed call goes with the object that it was written in.
    Instantiator { id: referenceMaker
    function renew() { active = false; Qt.callLater(() => { referenceMaker.active = true }) }
    Window {
        id: referenceWindow
        objectName: "referenceWindow"
        transientParent: app
        function graphicsAnew() { referenceMaker.renew() }
        width: 720; height: 520; minimumWidth: 320; minimumHeight: 240
        visible: viewer.referenceName.length > 0
        title: qsTr("Reference — %1").arg(displayNames.of(viewer.referenceName))
        color: Theme.background
    // F054: layouts mirror when the application layout direction is right-to-left (Arabic, Hebrew, Persian, Urdu locales).
    readonly property bool rtl: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.enabled: rtl
    LayoutMirroring.childrenInherit: true
        onClosing: viewer.clearReference()
        // D2: a display system can promise more than one window and then not show this one. Without this, a photo that nobody sees
        // would keep its memory.
        Timer {
            interval: app.capabilityModel ? app.capabilityModel.referenceWindowDeadline || 2000 : 2000
            running: viewer.referenceName.length > 0
            onTriggered: {
                if (!viewer.referenceName.length || referenceWindow.visibility !== Window.Hidden) return
                viewer.clearReference()
                if (app.capabilityModel) app.capabilityModel.referenceWindowFailed()
                deleteFlow.showNotice(qsTr("The reference window couldn't open on this display system."), "alert")
            }
        }
        // The budget released the reference for a newer frame: the one notice says so and how to reopen it.
        Connections {
            target: viewer.displayManager
            function onReferenceShed(path) {
                deleteFlow.showNotice(qsTr("Reference window closed to free image memory. To reopen it, open %1 and pin it again.").arg(app.shownName(path)), "info")
            }
        }
        ImageCanvas {
            id: referenceCanvas
            objectName: "referenceCanvas"
            anchors.fill: parent
            image: viewer.referenceImage
            // Closing or shedding the reference frees its renderer's pixel copy, texture and admission reservation now,
            // not at the next pin (Qt otherwise keeps a hidden window's scene graph).
            releaseWhenHidden: true
            background: "#191919"
            nearest: viewer.exactPixels
            focus: true
            Accessible.name: qsTr("Reference photo %1").arg(displayNames.of(viewer.referenceName))
            // The main window's keys work here too. These are for the reference, and a mark would go to a photo that isn't this one.
            Keys.onShortcutOverride: event => {
                const ids = app.keyTable.firsts[viewer.keyStep(event.key, event.modifiers)] || []
                event.accepted = event.key === Qt.Key_Escape || (event.key === Qt.Key_F && !(event.modifiers & Qt.ControlModifier)) || (event.key === Qt.Key_1 && !!(event.modifiers & Qt.ControlModifier))
                                 || ids.some(id => viewer.culling.isMark(id))
            }
            Keys.onEscapePressed: viewer.clearReference()
            Keys.onPressed: event => {
                if (event.key === Qt.Key_F && !(event.modifiers & Qt.ControlModifier)) { fit("shrink"); event.accepted = true }
                else if (event.key === Qt.Key_1 && (event.modifiers & Qt.ControlModifier)) { actualSize(); event.accepted = true }
            }
        }
        // A refused GPU texture admission is reported here instead of leaving a blank view; the main window is unaffected.
        Rectangle {
            objectName: "referenceStatus"
            visible: referenceCanvas.rendererError.length > 0
            z: 1
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Theme.gapLg
            width: Math.max(0, Math.min(parent.width - 2 * Theme.gapMd, referenceStatusText.implicitWidth + 2 * Theme.gapLg))
            height: referenceStatusText.implicitHeight + 2 * Theme.gapSm + Theme.gapXxs
            radius: Theme.radiusCard
            color: Theme.surface
            border.width: Theme.borderWidth
            border.color: Theme.danger
            Label {
                textFormat: Text.PlainText
                id: referenceStatusText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width - 2 * Theme.gapLg)
                text: referenceCanvas.rendererError
                color: Theme.danger
                wrapMode: Text.Wrap
                font.family: Theme.fontFamily // a plain Window gives it none
                font.pixelSize: Theme.textSmall
                Accessible.role: Accessible.AlertMessage
            }
        }
        MouseArea {
            anchors.fill: parent
            property real lastX: 0
            property real lastY: 0
            onPressed: mouse => { referenceCanvas.forceActiveFocus(); lastX = mouse.x; lastY = mouse.y }
            onPositionChanged: mouse => { if (pressed) referenceCanvas.panBy(mouse.x - lastX, mouse.y - lastY); lastX = mouse.x; lastY = mouse.y }
            onDoubleClicked: referenceCanvas.fit("shrink")
            onWheel: wheel => { referenceCanvas.zoomAt(Math.pow(1.0015, wheel.pixelDelta.y !== 0 ? wheel.pixelDelta.y * 3 : wheel.angleDelta.y), wheel.x, wheel.y); wheel.accepted = true }
        }
        LeftOutPhoto { view: referenceCanvas; photoName: viewer.referenceName; z: 2 }
    }
    }
    FileDialog {
        id: openDialog
        title: qsTr("Open a photo")
        // The patterns are not translated: only the labels in front of them are.
        nameFilters: [qsTr("Photos (%1)").arg(viewer.photoFormats.patterns.join(" ")), qsTr("All files (%1)").arg("*")]
        options: FileDialog.HideNameFilterDetails // or the list shows every pattern
        onAccepted: { viewer.open(selectedFile.toString()); app.showCanvas() }
        onRejected: app.focusContent()
    }
    Loader { // B3 (F070): the export dialog and its worker load on first use, by URL, so startup never pays for them
        id: exportFlow
        objectName: "exportFlow"
        active: false
        source: "ExportDialog.qml"
        anchors.fill: parent
        z: 27
        property string pane: "" // that had the keys at the command. The dialog asks again while it is open, and has them itself then
        property var folders: [] // in the tree, whose cursor is out of reach meanwhile
        function targets() {
            if (app.comparing) return app.previewItem.length ? [app.previewItem] : [] // never the selection of the grid, which is hidden
            return pane === "tree" ? folders : app.targetIn(pane || app.namingPane()).paths
        }
        function seen() { return app.comparing ? app.previewSeen() : app.seenIn(pane || app.namingPane()) }
        function request() {
            active = true
            pane = app.namingPane()
            folders = app.targetIn("tree").paths
            // A folder in the tree is listed relative to the folder that it is in.
            if (item) item.request(targets(), pane === "tree" && !app.comparing ? "" : fileGrid.directory.length ? fileGrid.directory : viewer.directory)
            if (!app.modalOpen) pane = "" // nothing to export, so no dialog
        }
        onLoaded: { item.host = app; item.targetsProvider = targets; item.seenProvider = seen }
        Connections { // here, not in ExportDialog.qml: the dialog does not exist until this first request
            target: viewer
            function onViewCommand(id) { if (id === "export-selection") exportFlow.request() }
        }
        Connections {
            target: exportFlow.item
            function onNotice(text) { deleteFlow.showNotice(text, "info") }
            function onFlowClosed() { exportFlow.pane = ""; if (!app.modalOpen) Qt.callLater(app.focusContent) }
        }
    }
    Loader { // B2-SLIM-B: what an interruption left. It loads when there is something to say, or when the command asks
        id: restartReport
        objectName: "restartReport"
        active: false
        source: "RestartReport.qml"
        anchors.fill: parent
        z: 28
        function request(why, found) {
            if (!viewer.restartReport) return
            active = true
            if (item) item.request(why, found)
        }
        onLoaded: { item.host = app; item.trashName = Qt.binding(() => deleteFlow.trashName) }
        Connections { // here, because the window doesn't exist until the first request
            target: viewer
            function onViewCommand(id) { if (id === "kept-files") restartReport.request("command", null) }
        }
        Connections {
            target: viewer.restartReport
            function onAnnounced(found) { restartReport.request("interrupted", found) }
            function onJournalFull() { restartReport.request("full", null) }
        }
        Connections {
            target: restartReport.item
            function onNotice(text, kind, keep) { if (keep) deleteFlow.keepNotice(text, kind); else deleteFlow.showNotice(text, kind) }
            function onOffer(what) { deleteFlow.offerNotice(what) }
            function onWithdraw(id) { deleteFlow.withdrawNotice(id) }
            function onFlowClosed() { if (!app.modalOpen) Qt.callLater(app.focusBack) }
        }
    }
    SettingsDialog {
        id: settingsDialog
        host: app
        photoCanvas: canvas
        anchors.centerIn: parent
        width: Math.min(800, app.width - 2 * Theme.gapLg)
        height: Math.min(640, app.height - 2 * Theme.gapLg)
        // Command search closes before it runs a command, so the tree gets the keys back: the command acts on its folder.
        onClosed: app.focusBack()
    }
    ShortcutCheatSheet {
        id: shortcutsCheatSheet
        host: app
        anchors.centerIn: parent
        onClosed: app.focusContent()
    }
    // Native system resizing remains available even in the optional frameless mode.
    Repeater {
        model: app.frameless && app.visibility !== Window.FullScreen && app.visibility !== Window.Maximized ? 8 : 0
        delegate: MouseArea {
            required property int index
            readonly property bool edgeLeft: index === 0 || index === 4 || index === 6
            readonly property bool edgeRight: index === 1 || index === 5 || index === 7
            readonly property bool edgeTop: index === 2 || index === 4 || index === 5
            readonly property bool edgeBottom: index === 3 || index === 6 || index === 7
            x: edgeRight ? app.width-6 : (edgeLeft ? 0 : 6)
            y: edgeBottom ? app.height-6 : (edgeTop ? 0 : 6)
            width: edgeLeft || edgeRight ? 6 : app.width-12
            height: edgeTop || edgeBottom ? 6 : app.height-12
            z: 20
            cursorShape: (edgeLeft && edgeTop) || (edgeRight && edgeBottom) ? Qt.SizeFDiagCursor : (edgeRight && edgeTop) || (edgeLeft && edgeBottom) ? Qt.SizeBDiagCursor : edgeLeft || edgeRight ? Qt.SizeHorCursor : Qt.SizeVerCursor
            onPressed: app.startSystemResize((edgeLeft ? Qt.LeftEdge : 0) | (edgeRight ? Qt.RightEdge : 0) | (edgeTop ? Qt.TopEdge : 0) | (edgeBottom ? Qt.BottomEdge : 0))
        }
    }
    // Declared last on purpose: QML connects a file's Connections in reverse declaration order (measured on Qt 6.8.3), so the
    // loupe ends here before any feature component's own handler runs, as it did when they were one chain.
    Connections {
        target: viewer
        function onViewCommand(id) { app.handleViewCommand(id) }
    }
}
