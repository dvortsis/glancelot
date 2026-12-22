import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// File-manager grid of the current folder: folders first, then every regular file. The cursor and the
// multi-selection live in `fileGrid` as stable path keys; the opened photo ("Viewing") is separate.
// Only activation acts: folders navigate through the controller, photos open, other files only explain.
Rectangle {
    id: panel
    color: Theme.background
    readonly property int selectedIndex: fileGrid.cursorRow
    readonly property string selectedPath: fileGrid.cursorRow >= 0 ? fileGrid.pathAt(fileGrid.cursorRow) : ""
    readonly property int selectedCount: fileGrid.selectedCount
    property string entryCurrentPath: ""
    property string revealPath: ""
    property bool placeCursor: false
    property bool inputEnabled: true
    // INPUT-02: while the host has a chord pending, Escape is its to cancel, not the grid's.
    property bool chordPending: false
    // INPUT-02: a function(event) -> bool; true when a registered remap owns this key, so the native handling steps aside.
    property var yields: null
    property int liveDelegateCount: 0
    property string noticeText: ""
    property var resetViewport: null
    property string searchQuery: ""
    property string preSearchPath: "" // the file type-ahead started from: rows move while a listing arrives
    property bool filterExpanded: false
    function openFilter() {
        filterExpanded = true
        filterInput.forceActiveFocus()
        filterInput.selectAll()
    }
    // A host that pairs the grid with another pane takes Tab (GRID-PREVIEW-01); null keeps the focus chain.
    property var tabHandler: null
    // Thumbnail size buckets (F010): 96, 128, 160 (default), 220, 320
    readonly property var sizeBuckets: [96, 128, 160, 220, 320]
    property int bucketIndex: 2
    readonly property int currentBucketSize: sizeBuckets[bucketIndex]
    function zoomIn() {
        if (bucketIndex < sizeBuckets.length - 1) {
            bucketIndex++
            Qt.callLater(panel.reveal)
        }
    }
    function zoomOut() {
        if (bucketIndex > 0) {
            bucketIndex--
            Qt.callLater(panel.reveal)
        }
    }
    function resetZoom() {
        if (bucketIndex !== 2) {
            bucketIndex = 2
            Qt.callLater(panel.reveal)
        }
    }
    // Short panes (minimum window, docked bars) use a smaller header and tiles so more than one row shows.
    readonly property bool compact: height < 420
    // F009: one row per item with name, size and modified time instead of thumbnail tiles.
    property bool details: false
    // What the cell geometry is built from. It follows `details` from onDetailsChanged, after the first visible item has been
    // read from the old geometry, so changing mode can put that item back in view (F009: the visible anchor survives).
    property bool detailsLayout: false
    onDetailsChanged: {
        if (!visible || fileGrid.count === 0 || grid.cellHeight <= 0) { detailsLayout = details; return }
        const offset = Math.max(0, grid.contentY - grid.originY)
        const first = Math.min(fileGrid.count - 1, Math.floor(offset / grid.cellHeight) * columns)
        const cursorTop = Math.floor(Math.max(0, fileGrid.cursorRow) / columns) * grid.cellHeight
        const cursorVisible = fileGrid.cursorRow >= 0 && cursorTop < offset + grid.height && cursorTop + grid.cellHeight > offset
        detailsLayout = details
        grid.forceLayout()
        keepAnchor(first, cursorVisible)
        Qt.callLater(keepAnchor, first, cursorVisible) // a layout that settles a frame later (rows realised, bounds clamped) lands on it too
    }
    function keepAnchor(first, cursorVisible) {
        if (!visible || fileGrid.count === 0 || details !== detailsLayout) return
        const top = Math.floor(Math.min(first, fileGrid.count - 1) / columns) * grid.cellHeight
        grid.contentY = grid.originY + Math.max(0, Math.min(top, grid.contentHeight - grid.height))
        if (cursorVisible && fileGrid.cursorRow >= 0) grid.positionViewAtIndex(fileGrid.cursorRow, GridView.Contain)
    }
    function sizeText(bytes) { return bytes < 1024 ? bytes + " B" : bytes < 1048576 ? (bytes / 1024).toFixed(0) + " KB" : bytes < 1073741824 ? (bytes / 1048576).toFixed(1) + " MB" : (bytes / 1073741824).toFixed(2) + " GB" }
    readonly property int targetWidth: compact ? Math.max(96, Math.floor(currentBucketSize * 0.85)) : (currentBucketSize + 16)
    readonly property int columns: detailsLayout ? 1 : Math.max(1, Math.min(24, Math.floor(grid.width / targetWidth)))
    readonly property int count: grid.count
    readonly property int thumbEdge: currentBucketSize >= 220 ? 512 : 256
    // DirectoryEntryModel::SelectMode (the model is a context property, so its enum type is not registered)
    readonly property int modeReplace: 0
    readonly property int modeToggle: 1
    readonly property int modeRange: 2
    readonly property int modeExtendRange: 3
    readonly property string folderPath: fileGrid.directory
    readonly property string parentPath: parentOf(folderPath)
    readonly property string directoryError: viewer.directoryError
    // "loading" | "inaccessible" | "empty" | "none" | "" (entries showing)
    readonly property string stateName: !visible ? "" : folderPath.length === 0 ? "none"
        : (fileGrid.loading && fileGrid.count === 0) ? "loading" : !fileGrid.accessible ? "inaccessible"
        : (fileGrid.count === 0 && !fileGrid.loading) ? "empty" : ""
    signal itemActivated(string path)
    signal dismissed()
    signal foldersRequested()
    // INPUT-02: a context menu was asked for at (x, y) in this pane over `row` (-1: empty area). The host owns the menu.
    signal contextRequested(real x, real y, int row)
    // DELETE-01: the header action asks the host to confirm moving these paths to the trash; nothing happens here.
    signal deleteRequested(var paths)
    property bool deleteBlocked: false // every item here is on a read-only drive
    readonly property string trashName: Qt.platform.os === "windows" ? "Recycle Bin" : "Trash"
    // MENU-TARGET. What the context menu was opened on, for as long as it is open: {file, kind, files}. `file` is the one under
    // the pointer and `files` the whole selection. Every command issued then acts on these paths, whatever the cursor, the
    // selection or the rows have become. Null for a menu on the empty area.
    property var menuTarget: null
    readonly property bool menuHasFile: menuTarget !== null
    // For a command on one file. "" when it has gone, after saying so. A listing in progress can't tell yet.
    function menuFile() {
        const file = menuTarget.file
        if (fileGrid.rowOf(file) >= 0 || fileGrid.loading || fileGrid.arriving) return file
        showNotice(qsTr("“%1” is no longer in this folder.").arg(file.slice(file.lastIndexOf("/") + 1)))
        return ""
    }
    // For Copy: the menu's files without those that have gone, after saying so.
    function menuFilesLeft() {
        const files = menuTarget.files
        const left = fileGrid.loading || fileGrid.arriving ? files : files.filter(file => fileGrid.rowOf(file) >= 0)
        const gone = files.length - left.length
        if (gone > 0) showNotice(gone === 1 ? qsTr("1 selected item is no longer in this folder.")
                                            : qsTr("%1 selected items are no longer in this folder.").arg(gone.toLocaleString(Qt.locale(), "f", 0)))
        return left
    }
    // The menu's files, else the selected paths, or the cursor item when nothing is selected.
    function deletionTargets() {
        if (menuTarget) return menuTarget.files
        const selected = fileGrid.selectedPaths()
        return selected.length ? selected : (selectedPath.length ? [selectedPath] : [])
    }
    Accessible.role: Accessible.Pane
    Accessible.name: "Folder grid"

    // Pure text: the parent of a cleaned path, or "" at a drive, share or filesystem root. Never touches the disk.
    function parentOf(path) {
        let p = path.replace(/\\/g, "/")
        while (p.length > 1 && p.endsWith("/") && !/^[A-Za-z]:\/$/.test(p)) p = p.slice(0, -1)
        if (/^[A-Za-z]:\/?$/.test(p) || p === "/" || p.length === 0) return ""
        if (p.startsWith("//") && p.split("/").filter(s => s.length).length <= 2) return "" // \\server\share
        const cut = p.lastIndexOf("/")
        if (cut < 0) return ""
        let parent = p.slice(0, cut)
        if (/^[A-Za-z]:$/.test(parent)) parent += "/"
        if (parent.length === 0) parent = "/"
        return parent
    }
    function fileExtension(name) {
        const dot = name.lastIndexOf(".")
        return dot > 0 && dot < name.length - 1 ? name.slice(dot + 1).toUpperCase().slice(0, 5) : ""
    }
    function select(index, mode) {
        if (fileGrid.count <= 0) return
        const row = Math.max(0, Math.min(fileGrid.count - 1, index))
        fileGrid.select(row, mode === undefined ? panel.modeReplace : mode)
        grid.positionViewAtIndex(row, GridView.Contain)
    }
    function focusGrid() { if (visible && inputEnabled) grid.forceActiveFocus(Qt.TabFocusReason) }
    // N-1: moves the keyboard to the type chips (the active one, else the first). False when they are not shown.
    function focusKindChips() {
        if (!visible || !inputEnabled || !kindChips.visible) return false
        let target = kindRepeater.itemAt(0)
        for (let i = 0; i < kindRepeater.count; ++i) if (kindRepeater.itemAt(i).selected) target = kindRepeater.itemAt(i)
        if (!target) return false
        target.forceActiveFocus(Qt.TabFocusReason)
        return true
    }
    function enter() {
        const current = fileGrid.currentImage
        // Re-entering keeps the browsing cursor unless the viewed photo changed meanwhile.
        if (current !== entryCurrentPath) revealPath = current
        entryCurrentPath = current
        placeCursor = true
        entering = true
        reveal()
        focusGrid()
    }
    // True from entering the grid until its first listing places the cursor: a photo opened meanwhile (the grid
    // restored visible at start-up, before the start-up photo opens) becomes the cursor's target.
    property bool entering: false
    // Set while rows come back to a folder that failed: where the user was, until the rows have landed.
    property var recoveryViewport: null
    // Using the grid before its listing has landed decides where it is: neither the placement waiting for the listing
    // nor a return to the browsed position applies any more. With no rows yet, a key or click has done nothing.
    function settleByUser() {
        if (fileGrid.count === 0) return
        recoveryViewport = null
        if (fileGrid.loading && placeCursor) { placeCursor = false; entering = false; revealPath = "" }
    }
    // Places the cursor once a listing has landed: on the revealed photo, else keeps it, else the first entry.
    // Runs once per grid entry or folder change; an ordinary refresh (external change) never moves the cursor,
    // replaces the selection or scrolls the view.
    function reveal() {
        if (!visible || !placeCursor || folderPath.length === 0) return
        const row = revealPath.length ? fileGrid.rowOf(revealPath) : -1
        // Before the listing has landed only what has a row can be placed: the photo as soon as it arrives, or the cursor
        // once the order is final. A cursor with no row waits for the baseline, which may carry it across a rename.
        const cursorHasItsRow = !revealPath.length && !fileGrid.arriving && fileGrid.cursorRow >= 0
        if (fileGrid.loading && row < 0 && !cursorHasItsRow) return
        placeCursor = false; entering = false
        if (revealPath.length) {
            revealPath = ""
            if (row >= 0) { select(row); return }
        }
        if (fileGrid.cursorRow < 0) { if (fileGrid.count > 0) select(0) }
        else grid.positionViewAtIndex(fileGrid.cursorRow, GridView.Contain)
    }
    function showNotice(text) { noticeText = text; noticeTimer.restart() }
    function rememberViewport() {
        // A failed or empty relisting of the same folder keeps the viewport saved before it, so a transient error
        // followed by recovery returns to the browsed position.
        if (fileGrid.count === 0 && resetViewport && resetViewport.directory === folderPath) return
        resetViewport = null
        if (!visible || placeCursor || fileGrid.count === 0) return
        const offset = Math.max(0, grid.contentY - grid.originY)
        const first = Math.min(fileGrid.count - 1, Math.floor(offset / grid.cellHeight) * columns)
        const cursorTop = Math.floor(fileGrid.cursorRow / columns) * grid.cellHeight
        // The row kept while rows arrived is the user's place; the first of its line may have come from outside the view.
        const kept = fileGrid.arriving && followArrivalAnchor(offset) ? arrivalAnchor : null
        resetViewport = { directory: folderPath, path: kept ? kept.path : fileGrid.pathAt(first), offset: kept ? kept.offset : offset % grid.cellHeight,
                          scroll: offset, cursorVisible: fileGrid.cursorRow >= 0 && cursorTop < offset + grid.height
                          && cursorTop + grid.cellHeight > offset }
    }
    function restoreViewport(saved) {
        if (!saved || !visible || placeCursor || saved.directory !== folderPath) return
        if (saved.cursorVisible && fileGrid.cursorRow >= 0) {
            grid.positionViewAtIndex(fileGrid.cursorRow, GridView.Contain)
            return
        }
        // Mouse-wheel browsing need not move the keyboard cursor. Preserve the visible item when a
        // scattered refresh resets the model, rather than pulling the viewport back to that cursor.
        const row = fileGrid.rowOf(saved.path)
        grid.forceLayout() // rows that arrived since the last frame count towards contentHeight
        const offset = row >= 0 ? Math.floor(row / columns) * grid.cellHeight + saved.offset : saved.scroll
        grid.contentY = grid.originY + Math.max(0, Math.min(offset, grid.contentHeight - grid.height))
    }
    // Set by a model reset until the view has regenerated over the new rows; restoreAfterReset consumes it once.
    property var viewportAfterReset: null
    function restoreAfterReset() {
        const pending = viewportAfterReset
        if (!pending) return
        viewportAfterReset = null
        const saved = pending.saved
        if (pending.arriving && saved && saved.scroll <= 0 && !saved.cursorVisible) return // at the top stays at the top, as in onLayoutChanged
        restoreViewport(saved)
    }
    // Rows arriving above the view: GridView makes room for them in whole lines, so the remainder of every tick would add
    // up. One row keeps its place on screen instead, for as long as it shows and the cursor and layout stay the same.
    // Choosing afresh whenever the view moves would lose the remainder again on every tick of a slow scroll.
    // The work depends on the rows in view, not on the rows in the folder.
    property var arrivalAnchor: null
    property bool holdingAnchor: false // between a tick's first insert and its countChanged
    property Item pressedCell: null
    // Writing contentY would stop a flick and make a drag jump, so those run on untouched. A wheel notch is over in a
    // moment, and being thrown back a line is worse than losing the end of it.
    readonly property bool scrollRunsOn: grid.flicking || grid.dragging
    // A press may become a drag, so nothing is written under it, but it has not scrolled: the row goes back after it.
    readonly property bool pressIsHeld: gridScrollBar.pressed || pressedCell !== null
    // Whether the row kept so far is still the user's place with the view at y, taking up where the user scrolled it to.
    function followArrivalAnchor(y) {
        const anchor = arrivalAnchor
        if (!anchor || anchor.cursor !== selectedPath || anchor.columns !== columns || anchor.cellHeight !== grid.cellHeight) return false
        // GridView makes room by moving originY: with contentY as it was, whatever moved the rows was not the user.
        if (Math.abs(anchor.y - y) < 0.5 || Math.abs(anchor.contentY - grid.contentY) < 0.5) return true
        if (y < 0.5 && anchor.path !== selectedPath) return false // scrolled to the top
        const row = fileGrid.rowOf(anchor.path), top = Math.floor(row / columns) * grid.cellHeight
        if (row < 0 || top >= y + grid.height || top + grid.cellHeight <= y) return false
        anchor.offset = y - top; anchor.y = y; anchor.contentY = grid.contentY
        return true
    }
    function holdArrivalAnchor() {
        if (holdingAnchor) return // the same tick's second insert
        if (!visible || !fileGrid.arriving || placeCursor || fileGrid.count === 0 || scrollRunsOn) { arrivalAnchor = null; return }
        holdingAnchor = true
        grid.forceLayout() // rows an earlier tick left to the next frame, when nothing was held
        const y = grid.contentY - grid.originY
        if (followArrivalAnchor(y)) return
        // selectedIndex, not fileGrid.cursorRow: the model's index already counts the rows about to be inserted.
        const cursorTop = Math.floor(selectedIndex / columns) * grid.cellHeight
        const onCursor = selectedIndex >= 0 && cursorTop < y + grid.height && cursorTop + grid.cellHeight > y
        if (y < 0.5 && !onCursor) { arrivalAnchor = null; return } // at the top stays at the top
        const row = onCursor ? selectedIndex : Math.min(fileGrid.count - 1, Math.floor((y + 0.5) / grid.cellHeight) * columns)
        arrivalAnchor = { path: fileGrid.pathAt(row), offset: y - Math.floor(row / columns) * grid.cellHeight, y: y, contentY: grid.contentY,
                          cursor: selectedPath, columns: columns, cellHeight: grid.cellHeight }
    }
    function keepArrivalAnchor() {
        if (!holdingAnchor) return
        holdingAnchor = false
        if (!pressIsHeld) returnToAnchor()
    }
    function returnToAnchor() {
        const row = arrivalAnchor ? fileGrid.rowOf(arrivalAnchor.path) : -1
        if (row < 0) { arrivalAnchor = null; return }
        grid.forceLayout()
        const wanted = Math.floor(row / columns) * grid.cellHeight + arrivalAnchor.offset
        const y = Math.max(0, Math.min(wanted, grid.contentHeight - grid.height))
        if (Math.abs(grid.contentY - grid.originY - y) > 0.5) grid.contentY = grid.originY + y
        arrivalAnchor.y = grid.contentY - grid.originY // where the view is, so that only the user can make it differ
        arrivalAnchor.contentY = grid.contentY
    }
    // Failing again leaves no rows to return to, so the position waits for the next try.
    function settleRecovery(saved) {
        if (fileGrid.count === 0) resetViewport = saved
        else restoreViewport(saved)
    }
    function activate() {
        if (!inputEnabled) return
        const path = menuHasFile ? menuFile() : fileGrid.pathAt(fileGrid.cursorRow)
        if (!path.length) return
        const kind = menuHasFile ? menuTarget.kind : fileGrid.kindAt(fileGrid.cursorRow)
        if (kind === "folder") { noticeText = ""; viewer.navigateDirectory(path); return }
        if (kind === "image") { if (!viewer.isCurrentImage(path)) viewer.open(path); itemActivated(path); return }
        // Unsupported files are never decoded, previewed or launched.
        const name = path.slice(path.lastIndexOf("/") + 1)
        showNotice("“" + name + "” isn't a photo Glancelot can open. Supported formats are JPEG and PNG.")
    }
    // The menu key opens the menu on the cursor item, or the pane's corner when there is none.
    function contextAtCursor() {
        const row = fileGrid.cursorRow
        if (row < 0) { contextRequested(grid.x + Theme.gapMd, grid.y + Theme.gapMd, -1); return }
        const column = row % columns, line = Math.floor(row / columns)
        const x = grid.x + (column + 0.5) * grid.cellWidth, y = grid.y + (line + 1) * grid.cellHeight - grid.contentY + grid.originY
        contextRequested(Math.max(grid.x, Math.min(x, grid.x + grid.width - 1)), Math.max(grid.y, Math.min(y, grid.y + grid.height - 1)), row)
    }
    function goUp() { if (inputEnabled && parentPath.length) { noticeText = ""; viewer.navigateDirectory(parentPath) } }
    // Rows can move, and items can be given other files, while a button is down or between two clicks. The file that was
    // pressed is the one the user chose, so clicks act on its path and never on what is under the pointer by then.
    property var pressedOn: null // {path, and the item's place in the view and the view's layout when it was pressed}
    property var clickedOn: null // the same, for the last click: a double-click's first; `scrolled` if the user moved the view since
    property var stoppedOn: null // the same, for a press the view kept to stop a movement: the item under it never gets one
    readonly property string cellLayout: [grid.width, grid.cellWidth, grid.cellHeight].join()
    function pressRecord(cell) {
        const at = cell.mapToItem(grid, 0, 0)
        return { path: cell.path, x: at.x, y: at.y, width: cell.width, height: cell.height, layout: cellLayout }
    }
    function notePress(cell) { pressedOn = pressRecord(cell); stoppedOn = null }
    // Every press comes here first, before the view or an item takes it.
    function beginPress(x, y) {
        const cell = grid.itemAtIndex(grid.indexAt(x + grid.contentX, y + grid.contentY)), target = cell ? pressRecord(cell) : null
        pressedOn = null
        stoppedOn = target && inPlaceOf(target, x, y) ? target : null
    }
    // A click that only stopped the view selects nothing, but it can be the first of a double-click.
    function endPress(x, y, modifiers) {
        if (!stoppedOn) { releaseAt(x, y, modifiers); return }
        const target = stoppedOn
        target.cursor = selectedPath
        clickedOn = fileAt(x, y) === target.path ? target : null; stoppedOn = null
    }
    // Whether (x, y) in the view is where the item was when it was pressed. A zoom or a resize leaves no such place.
    function inPlaceOf(target, x, y) {
        return target.layout === cellLayout && x >= target.x && x < target.x + target.width && y >= target.y && y < target.y + target.height
    }
    function fileAt(x, y) { return fileGrid.pathAt(grid.indexAt(x + grid.contentX, y + grid.contentY)) }
    // Whether the pointer is still on the item that was pressed: at its place then, or on the file wherever it is now.
    function stillOn(target, x, y) {
        return inPlaceOf(target, x, y) || fileAt(x, y) === target.path
    }
    function releaseAt(x, y, modifiers) {
        const target = pressedOn
        if (!target) return // already handled, or the end of a double-click
        pressedOn = null; clickedOn = null
        if (!inputEnabled || !stillOn(target, x, y)) return // a dialog opened, or let go elsewhere
        const row = fileGrid.rowOf(target.path)
        if (row < 0) return // gone
        target.cursor = target.path
        clickedOn = target
        clickRow(row, modifiers)
    }
    // Comes with the second press. Left alone, that press's release makes a single click of it. Two presses on one file are
    // a double-click whatever the view did. On two files they are one only if the rows moved and the user didn't scroll.
    function doubleClickAt(x, y, modifiers) {
        const first = clickedOn, row = first ? fileGrid.rowOf(first.path) : -1
        const sameFile = first && pressedOn && pressedOn.path === first.path
        if (!first || (!sameFile && (first.scrolled || !inPlaceOf(first, x, y))) || (row >= 0 && first.cursor !== selectedPath)) return
        pressedOn = null; clickedOn = null
        if (row < 0 || (modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) return
        select(row)
        activate()
    }
    function clickRow(row, modifiers) {
        settleByUser()
        const ctrl = (modifiers & Qt.ControlModifier) !== 0, shift = (modifiers & Qt.ShiftModifier) !== 0
        fileGrid.select(row, ctrl && shift ? panel.modeExtendRange : shift ? panel.modeRange
                        : ctrl ? panel.modeToggle : panel.modeReplace)
        focusGrid()
    }
    // One table for both shortcut override and handling, so the grid claims exactly the keys it uses.
    function keyAction(event) {
        const mods = event.modifiers & ~Qt.KeypadModifier
        if (yields && yields(event)) return ""
        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && mods === Qt.ShiftModifier)) return "menu"
        const navigation = [Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down, Qt.Key_Home, Qt.Key_End, Qt.Key_PageUp, Qt.Key_PageDown]
        if (navigation.indexOf(event.key) >= 0) {
            if (mods === Qt.NoModifier) return "move"
            if (mods === Qt.ShiftModifier) return "extend"
            if (mods === Qt.AltModifier && event.key === Qt.Key_Up) return "up"
            return ""
        }
        if (mods === Qt.NoModifier) {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) return "activate"
            if (event.key === Qt.Key_Escape) return panel.chordPending ? "" : "escape"
            if (event.key === Qt.Key_Backspace) return "up"
        }
        if (mods === (Qt.ControlModifier | Qt.ShiftModifier) && event.key === Qt.Key_F && kindChips.visible) return "kinds"
        if (mods === Qt.ControlModifier) {
            if (event.key === Qt.Key_A) return "all"
            if (event.key === Qt.Key_I) return "invert"
            if (event.key === Qt.Key_D) return "clear"
            if (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal) return "zoomIn"
            if (event.key === Qt.Key_Minus) return "zoomOut"
            if (event.key === Qt.Key_0) return "zoomReset"
            if (event.key === Qt.Key_Space) return "toggle"
        }
        return ""
    }
    onVisibleChanged: {
        searchQuery = ""
        preSearchPath = ""
        searchTimer.stop()
        fileGrid.setActive(visible) // hidden: no listing, no rows, no thumbnail requests
        if (visible) Qt.callLater(enter)
        else noticeText = ""
    }
    // A grid restored as visible at start-up (a saved grid or combined mode) never sees a visibility change.
    Component.onCompleted: if (visible) { fileGrid.setActive(true); Qt.callLater(enter) }
    onDirectoryErrorChanged: if (visible && directoryError.length) showNotice(directoryError)
    onFolderPathChanged: {
        searchQuery = ""
        preSearchPath = ""
        searchTimer.stop()
        placeCursor = true
    }
    Connections {
        target: fileGrid
        function onLoadingChanged() { if (panel.visible && !fileGrid.loading) Qt.callLater(panel.reveal) }
        function onArrivingChanged() {
            panel.arrivalAnchor = null
            if (!panel.visible) return
            if (fileGrid.arriving) {
                const saved = panel.resetViewport
                panel.recoveryViewport = fileGrid.count === 0 && saved && saved.directory === panel.folderPath ? saved : null
                return
            }
            Qt.callLater(panel.reveal)
            const recovery = panel.recoveryViewport
            panel.recoveryViewport = null
            if (recovery) Qt.callLater(panel.settleRecovery, recovery) // with or without a layout change
        }
        function onRowsAboutToBeInserted() { panel.holdArrivalAnchor() }
        function onCountChanged() {
            panel.keepArrivalAnchor()
            if (panel.visible && fileGrid.arriving && panel.placeCursor && panel.revealPath.length) Qt.callLater(panel.reveal)
        }
        // A reset (a filtered listing's definitive order, a refresh): the view only takes it after this handler, in the
        // delegate model's own one-shot modelReset connection, where it regenerates at the top and then announces its
        // count. The restore waits for that announcement, so it lands before any frame, as onLayoutChanged's does.
        function onModelAboutToBeReset() { grid.forceLayout(); panel.rememberViewport() }
        function onModelReset() {
            panel.arrivalAnchor = null
            panel.viewportAfterReset = { saved: panel.resetViewport, arriving: fileGrid.arriving }
            Qt.callLater(panel.restoreAfterReset) // in case the view did not take the reset
        }
        // The definitive order of a listing that arrived: same rows, same delegates, same visible item.
        // The last rows and this can come in one call, and the view applies rows in a frame: lay them out first, so the
        // position read here and the rows it is read against agree.
        function onLayoutAboutToBeChanged() { grid.forceLayout(); panel.rememberViewport() }
        function onLayoutChanged() {
            const saved = panel.resetViewport
            if (saved && (saved.scroll > 0 || saved.cursorVisible)) panel.restoreViewport(saved) // now, before a frame can show the old position over the new rows; at the top stays at the top
        }
        function onCurrentImageChanged() { if (panel.entering && panel.placeCursor) { panel.revealPath = fileGrid.currentImage; panel.entryCurrentPath = fileGrid.currentImage } }
    }
    Timer { id: noticeTimer; interval: 4000; onTriggered: panel.noticeText = "" }
    Timer { id: searchTimer; interval: 3000; onTriggered: { searchQuery = ""; preSearchPath = "" } }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }

    // Location header: parent route, folder name, item count and multi-selection count.
    Item {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top }
        anchors.leftMargin: Theme.gapMd; anchors.rightMargin: Theme.gapMd
        height: panel.compact ? Theme.controlHeight + 2 * Theme.gapXs : Theme.barHeight
        RowLayout {
            anchors.fill: parent
            spacing: Theme.gapSm
            UiButton {
                objectName: "gridParent"
                iconName: "corner-up"
                iconOnly: true
                text: qsTr("Up one folder")
                tip: qsTr("Up one folder (Backspace or Alt+Up)")
                enabled: panel.parentPath.length > 0 && panel.inputEnabled
                focusPolicy: Qt.NoFocus
                onClicked: panel.goUp()
            }
            UiIcon { name: "folder-open"; color: Theme.muted; visible: panel.folderPath.length > 0 }
            Label {
                textFormat: Text.PlainText
                objectName: "gridFolderName"
                Layout.fillWidth: true
                Layout.minimumWidth: 40
                text: {
                    const p = panel.folderPath.replace(/\\/g, "/").replace(/\/+$/, "")
                    const leaf = p.slice(p.lastIndexOf("/") + 1)
                    return leaf.length ? leaf : panel.folderPath
                }
                elide: Text.ElideMiddle
                color: Theme.text
                font.pixelSize: Theme.textTitle
                font.weight: Font.Medium
                Accessible.name: "Folder " + panel.folderPath
            }
            Row { // F042 type chips: show only folders, photos or other files; a second click (or Esc) clears
                id: kindChips
                objectName: "gridKindChips"
                visible: panel.width >= 600 && fileGrid.directory.length > 0
                spacing: Theme.gapXxs
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Show only")
                Repeater {
                    id: kindRepeater
                    model: [{ id: "folder", label: qsTr("Folders") }, { id: "image", label: qsTr("Photos") }, { id: "file", label: qsTr("Other files") }]
                    delegate: UiButton {
                        required property var modelData
                        required property int index
                        objectName: "gridKind-" + modelData.id
                        text: modelData.label
                        selected: fileGrid.kindFilter === modelData.id
                        implicitHeight: Theme.controlHeight - Theme.gapSm
                        // N-1: a keyboard user reaches the chips with Ctrl+Shift+F from the grid (Tab and Shift+Tab then walk them) and switches one with
                        // Space or Enter; the button's own focus ring shows where they are.
                        focusPolicy: Qt.StrongFocus
                        tip: qsTr("Show only %1. Select again to clear. Ctrl+Shift+F moves here from the grid.").arg(modelData.label)
                        Accessible.role: Accessible.CheckBox
                        Accessible.checkable: true
                        Accessible.checked: selected
                        Accessible.focusable: true
                        Accessible.name: qsTr("Show only %1").arg(modelData.label)
                        Accessible.description: qsTr("Type filter. Press Space to switch it, Left or Right to move to another type, Escape to return to the items.")
                        onClicked: {
                            fileGrid.kindFilter = (fileGrid.kindFilter === modelData.id ? "" : modelData.id)
                            if (!visualFocus) panel.focusGrid() // a pointer click leaves the keyboard where it was: on the items
                        }
                        // The window's Escape (leave the grid) must not run while the chip owns the key.
                        Keys.onShortcutOverride: event => { if (event.key === Qt.Key_Escape || event.key === Qt.Key_Left || event.key === Qt.Key_Right) event.accepted = true }
                        Keys.onEscapePressed: event => { panel.focusGrid(); event.accepted = true }
                        // Left and Right move along the group (they stop at its ends), as in any segmented choice.
                        Keys.onLeftPressed: event => { const other = kindRepeater.itemAt(index - 1); if (other) other.forceActiveFocus(Qt.TabFocusReason); event.accepted = true }
                        Keys.onRightPressed: event => { const other = kindRepeater.itemAt(index + 1); if (other) other.forceActiveFocus(Qt.TabFocusReason); event.accepted = true }
                    }
                }
            }
            Label {
                textFormat: Text.PlainText
                objectName: "gridItemCount"
                visible: fileGrid.count > 0 && panel.width >= 480
                text: {
                    const n = fileGrid.count.toLocaleString(Qt.locale(), "f", 0)
                    if (fileGrid.arriving) return fileGrid.hasFilter ? (fileGrid.count === 1 ? qsTr("1 match so far") : qsTr("%1 matches so far").arg(n))
                                                                     : (fileGrid.count === 1 ? qsTr("1 item so far") : qsTr("%1 items so far").arg(n))
                    return fileGrid.hasFilter ? (fileGrid.count === 1 ? qsTr("1 match") : qsTr("%1 matches").arg(n))
                                              : (fileGrid.count === 1 ? qsTr("1 item") : qsTr("%1 items").arg(n))
                }
                color: Theme.muted
                font.pixelSize: Theme.textSmall
                font.features: { "tnum": 1 }
            }
            // FILTER-01: Filter bar / pill
            Rectangle {
                id: filterBar
                objectName: "gridFilterBar"
                visible: fileGrid.hasFilter || filterInput.activeFocus || panel.filterExpanded
                Layout.preferredHeight: Theme.controlHeight - Theme.gapXs
                Layout.preferredWidth: Math.min(260, Math.max(160, filterRow.implicitWidth + Theme.gapSm))
                radius: Theme.radiusControl
                color: Theme.surface
                border.width: Theme.borderWidth
                border.color: filterInput.activeFocus ? Theme.focusRing : (fileGrid.hasFilter ? Theme.primary : Theme.controlBorder)
                RowLayout {
                    id: filterRow
                    anchors.fill: parent
                    anchors.leftMargin: Theme.gapXs
                    anchors.rightMargin: Theme.gapXs
                    spacing: Theme.gapXxs
                    UiIcon {
                        name: "search"
                        size: Theme.iconSize
                        color: fileGrid.hasFilter ? Theme.primary : Theme.muted
                    }
                    TextInput {
                        id: filterInput
                        objectName: "gridFilterInput"
                        Layout.fillWidth: true
                        text: fileGrid.filterPattern
                        color: Theme.text
                        font.pixelSize: Theme.textSmall
                        selectByMouse: true
                        clip: true
                        onTextEdited: fileGrid.setFilter(text, fileGrid.filterPersistent)
                        Keys.onEscapePressed: {
                            fileGrid.clearFilter()
                            panel.filterExpanded = false
                            panel.focusGrid()
                        }
                        Keys.onReturnPressed: panel.focusGrid()
                        Keys.onEnterPressed: panel.focusGrid()
                    }
                    UiButton {
                        id: filterPinButton
                        objectName: "gridFilterPersistenceButton"
                        iconName: "pin"
                        iconOnly: true
                        text: fileGrid.filterPersistent ? "Persistent" : "Temporary"
                        tip: fileGrid.filterPersistent ? "Filter is persistent (pinned across folders). Click to make temporary." : "Filter is temporary (clears on crossing folders). Click to pin."
                        focusPolicy: Qt.NoFocus
                        implicitHeight: Theme.controlHeight - Theme.gapSm
                        implicitWidth: implicitHeight
                        background: Rectangle {
                            radius: Theme.radiusControl
                            color: fileGrid.filterPersistent ? Theme.selection : (filterPinButton.hovered ? Theme.hover : "transparent")
                        }
                        onClicked: fileGrid.toggleFilterPersistence()
                    }
                    UiButton {
                        id: filterClearButton
                        objectName: "gridFilterClearButton"
                        visible: fileGrid.hasFilter || filterInput.text.length > 0
                        iconName: "close"
                        iconOnly: true
                        text: "Clear filter"
                        tip: "Clear filter (Esc)"
                        focusPolicy: Qt.NoFocus
                        implicitHeight: Theme.controlHeight - Theme.gapSm
                        implicitWidth: implicitHeight
                        onClicked: {
                            filterInput.text = ""
                            fileGrid.clearFilter()
                            panel.filterExpanded = false
                            panel.focusGrid()
                        }
                    }
                }
            }
            UiButton {
                id: openFilterBtn
                objectName: "gridOpenFilterButton"
                visible: !filterBar.visible
                iconName: "search"
                iconOnly: true
                text: "Filter files"
                tip: "Filter files in folder (Ctrl+F)"
                focusPolicy: Qt.NoFocus
                onClicked: panel.openFilter()
            }
            Rectangle { // selection count: visible only for a multi-selection, with its clear action beside it
                objectName: "gridSelectionCount"
                visible: fileGrid.selectedCount > 1
                property string text: fileGrid.selectedCount.toLocaleString(Qt.locale(), "f", 0) + " selected"
                Layout.preferredHeight: Theme.controlHeight - Theme.gapXs
                Layout.preferredWidth: countRow.implicitWidth + Theme.gapSm + Theme.gapXxs
                radius: Theme.radiusControl
                color: Theme.selection
                Accessible.role: Accessible.StaticText
                Accessible.name: text
                RowLayout {
                    id: countRow
                    anchors.verticalCenter: parent.verticalCenter
                    x: Theme.gapSm
                    spacing: Theme.gapXxs
                    Label {
                        textFormat: Text.PlainText
                        text: parent.parent.text
                        color: Theme.text
                        font.pixelSize: Theme.textSmall
                        font.weight: Font.Medium
                        font.features: { "tnum": 1 }
                    }
                    UiButton {
                        objectName: "gridInvertSelection"
                        iconName: "refresh"
                        iconOnly: true
                        text: qsTr("Invert selection")
                        tip: qsTr("Invert selection (Ctrl+I)")
                        focusPolicy: Qt.NoFocus
                        implicitHeight: Theme.controlHeight - Theme.gapSm
                        implicitWidth: implicitHeight
                        onClicked: { panel.settleByUser(); fileGrid.invertSelection(); panel.focusGrid() }
                    }
                    UiButton {
                        objectName: "gridClearSelection"
                        iconName: "close"
                        iconOnly: true
                        text: qsTr("Clear selection")
                        tip: qsTr("Clear selection (Esc)")
                        focusPolicy: Qt.NoFocus
                        implicitHeight: Theme.controlHeight - Theme.gapSm
                        implicitWidth: implicitHeight
                        onClicked: { panel.settleByUser(); fileGrid.clearSelection(); panel.focusGrid() }
                    }
                }
            }
            Label { // a known read-only drive: the action stays visible, disabled, with the reason beside it
                textFormat: Text.PlainText
                objectName: "gridTrashBlocked"
                visible: panel.deleteBlocked && fileGrid.selectedCount > 0
                text: qsTr("Read-only drive")
                color: Theme.muted
                font.pixelSize: Theme.textSmall
            }
            UiButton {
                objectName: "gridMoveToTrash"
                visible: fileGrid.selectedCount > 0
                iconName: "trash"
                iconOnly: panel.width < 640
                text: "Move to " + panel.trashName
                tip: "Move the selected items to the " + panel.trashName + ". You can restore them from there."
                Accessible.description: panel.deleteBlocked ? "Unavailable: this drive is read-only" : tip
                enabled: panel.inputEnabled && !panel.deleteBlocked && !fileOperations.busy
                focusPolicy: Qt.NoFocus
                onClicked: panel.deleteRequested(panel.deletionTargets())
            }
        }
    }
    Rectangle {
        id: truncatedBanner
        objectName: "gridTruncated"
        visible: fileGrid.truncated && fileGrid.count > 0
        anchors { left: parent.left; right: parent.right; top: header.bottom; leftMargin: Theme.gapMd; rightMargin: Theme.gapMd }
        height: visible ? truncatedText.implicitHeight + 2 * Theme.gapSm : 0
        radius: Theme.radiusControl
        color: Theme.surface
        border.width: Theme.borderWidth
        border.color: Theme.border
        Label {
            textFormat: Text.PlainText
            id: truncatedText
            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: Theme.gapMd }
            // The limit keeps enumeration order, not display order, so this must not claim "the first" items.
            text: qsTr("Showing 100,000 items. This folder has more that are not listed here.")
            wrapMode: Text.Wrap
            color: Theme.text
            font.pixelSize: Theme.textSmall
            Accessible.role: Accessible.AlertMessage
        }
    }
    GridView {
        id: grid
        objectName: "photoGridView"
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; top: truncatedBanner.visible ? truncatedBanner.bottom : header.bottom }
        anchors.leftMargin: Theme.gapMd; anchors.rightMargin: Theme.gapMd; anchors.bottomMargin: Theme.gapMd
        anchors.topMargin: truncatedBanner.visible ? Theme.gapSm : 0
        clip: true
        model: panel.visible ? fileGrid : null
        cellWidth: width / panel.columns
        // Bound rows as well as columns, including cache/partially visible rows. A very tall
        // viewport grows the cells instead of submitting hundreds of simultaneous previews.
        cellHeight: panel.detailsLayout ? Theme.rowHeight + Theme.gapSm : panel.compact
                    ? (height >= 200 ? Math.floor(height / Math.max(2, Math.floor(height / Math.min(panel.currentBucketSize, cellWidth * 0.6 + 40))))
                                     : Math.max(100, height))
                    : Math.max(Math.floor(panel.currentBucketSize * 0.9), Math.min(Math.floor(panel.currentBucketSize * 1.4), cellWidth * 0.75 + 46),
                               Math.ceil(height / Math.max(1, Math.floor(panel.currentBucketSize / panel.columns) - 4)))
        cacheBuffer: cellHeight // one extra row; requests disappear with delegates and the hidden model
        boundsBehavior: Flickable.StopAtBounds
        onCountChanged: panel.restoreAfterReset() // after a reset the view announces its count once it has regenerated
        onMovementStarted: { panel.pressedOn = null; panel.stoppedOn = null; if (panel.clickedOn) panel.clickedOn.scrolled = true; panel.settleByUser() }
        keyNavigationEnabled: false
        activeFocusOnTab: true
        enabled: panel.inputEnabled
        Accessible.role: Accessible.List
        Accessible.name: "Items in " + panel.folderPath
        Accessible.description: qsTr("Arrow keys move. Shift extends, Ctrl+Space toggles, Ctrl+A selects all. Enter opens a folder or photo. Backspace goes up. Escape clears the selection, then returns to the photo. Ctrl+Shift+F moves to the type filters.")
        ScrollBar.vertical: UiScrollBar {
            id: gridScrollBar
            property real pressedAt: 0
            property real pressedContentY: 0
            onPressedChanged: {
                if (pressed) { panel.settleByUser(); pressedAt = visualPosition; pressedContentY = grid.contentY; return }
                // Letting go applies the thumb's place to a list that has grown meanwhile. A thumb that was not moved
                // has not scrolled. visualPosition, because Qt rescales position as a short thumb's list grows; 2 px, because
                // the bar widens under the pointer, and its shortest thumb with it. The anchor has the press's contentY only if a tick came during it.
                if (Math.abs(visualPosition - pressedAt) * height <= 2 && panel.arrivalAnchor && panel.arrivalAnchor.contentY === pressedContentY)
                    panel.returnToAnchor()
            }
        }
        WheelHandler {
            acceptedModifiers: Qt.ControlModifier
            onWheel: event => {
                if (event.angleDelta.y > 0) panel.zoomIn()
                else if (event.angleDelta.y < 0) panel.zoomOut()
            }
        }
        // Grid keys beat remapped window shortcuts while the grid has focus (same key, correct scope).
        Keys.onShortcutOverride: event => {
            if (panel.searchQuery.length > 0) {
                if (event.key === Qt.Key_Escape || event.key === Qt.Key_Return || event.key === Qt.Key_Enter ||
                    event.key === Qt.Key_Backspace || event.key === Qt.Key_F3 || event.key === Qt.Key_Down || event.key === Qt.Key_Up) {
                    event.accepted = true
                    return
                }
            }
            if (event.key === Qt.Key_F3) { event.accepted = true; return }
            const mods = event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)
            // Registered pane commands must reach the window before printable type-to-search.
            if (event.key >= 0x20 && event.key <= 0x7e && !mods && !(yields && yields(event))) {
                event.accepted = true
                return
            }
            if (panel.keyAction(event).length) event.accepted = true
        }
        Keys.onPressed: event => {
            // A modifier alone has not done anything yet.
            if ([Qt.Key_Control, Qt.Key_Shift, Qt.Key_Alt, Qt.Key_Meta].indexOf(event.key) < 0) panel.settleByUser()
            if ((event.modifiers & Qt.ControlModifier) && !(event.modifiers & Qt.ShiftModifier) && event.key === Qt.Key_F) {
                panel.openFilter()
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_Escape && fileGrid.hasFilter) {
                fileGrid.clearFilter()
                panel.filterExpanded = false
                event.accepted = true
                return
            }
            const mods = event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)

            // Printable character (key >= 0x20 and key <= 0x7e, without Ctrl/Alt/Meta modifiers)
            if (event.key >= 0x20 && event.key <= 0x7e && !mods && event.text.length > 0) {
                if (panel.searchQuery.length === 0) {
                    panel.preSearchPath = fileGrid.pathAt(fileGrid.cursorRow)
                }
                panel.searchQuery += event.text
                const match = fileGrid.findMatch(panel.searchQuery, fileGrid.cursorRow >= 0 ? fileGrid.cursorRow : 0, true)
                if (match >= 0) {
                    panel.select(match, panel.modeReplace)
                    searchTimer.restart()
                } else {
                    searchTimer.restart()
                }
                event.accepted = true
                return
            }

            // F3 or Down/Up while searching
            if (event.key === Qt.Key_F3 || ((event.key === Qt.Key_Down || event.key === Qt.Key_Up) && panel.searchQuery.length > 0)) {
                if (panel.searchQuery.length > 0 && fileGrid.count > 0) {
                    const forward = !(event.modifiers & Qt.ShiftModifier) && event.key !== Qt.Key_Up
                    const start = forward ? (fileGrid.cursorRow + 1) % fileGrid.count : (fileGrid.cursorRow - 1 + fileGrid.count) % fileGrid.count
                    const next = fileGrid.findMatch(panel.searchQuery, start, forward)
                    if (next >= 0) {
                        panel.select(next, panel.modeReplace)
                        searchTimer.restart()
                    }
                }
                event.accepted = true
                return
            }

            // Backspace while searching
            if (event.key === Qt.Key_Backspace && panel.searchQuery.length > 0) {
                panel.searchQuery = panel.searchQuery.slice(0, -1)
                if (panel.searchQuery.length === 0) {
                    panel.preSearchPath = ""
                    searchTimer.stop()
                } else {
                    const match = fileGrid.findMatch(panel.searchQuery, fileGrid.cursorRow >= 0 ? fileGrid.cursorRow : 0, true)
                    if (match >= 0) {
                        panel.select(match, panel.modeReplace)
                    }
                    searchTimer.restart()
                }
                event.accepted = true
                return
            }

            // Escape while searching
            if (event.key === Qt.Key_Escape && panel.searchQuery.length > 0) {
                const preSearch = panel.preSearchPath.length ? fileGrid.rowOf(panel.preSearchPath) : -1
                if (preSearch >= 0) panel.select(preSearch, panel.modeReplace)
                panel.searchQuery = ""
                panel.preSearchPath = ""
                searchTimer.stop()
                event.accepted = true
                return
            }

            // Return / Enter while searching
            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && panel.searchQuery.length > 0) {
                panel.searchQuery = ""
                panel.preSearchPath = ""
                searchTimer.stop()
                panel.activate()
                event.accepted = true
                return
            }

            const action = panel.keyAction(event)
            if (!action.length) return
            event.accepted = true
            if (action === "activate") { panel.activate(); return }
            if (action === "up") { panel.goUp(); return }
            if (action === "menu") { panel.contextAtCursor(); return }
            if (action === "kinds") { panel.focusKindChips(); return }
            if (action === "all") { fileGrid.selectAll(); return }
            if (action === "invert") { fileGrid.invertSelection(); return }
            if (action === "clear") { fileGrid.clearSelection(); return }
            if (action === "zoomIn") { panel.zoomIn(); return }
            if (action === "zoomOut") { panel.zoomOut(); return }
            if (action === "zoomReset") { panel.resetZoom(); return }
            if (action === "escape") { if (fileGrid.selectedCount > 1) fileGrid.clearSelection(); else panel.dismissed(); return }
            if (action === "toggle") {
                if (fileGrid.cursorRow >= 0) fileGrid.select(fileGrid.cursorRow, panel.modeToggle)
                else panel.select(0)
                return
            }
            const page = Math.max(1, Math.floor(height / cellHeight)) * panel.columns
            const last = fileGrid.count - 1
            let next = fileGrid.cursorRow
            if (next < 0) next = 0
            else switch (event.key) {
            case Qt.Key_Left: --next; break
            case Qt.Key_Right: ++next; break
            case Qt.Key_Up: next -= panel.columns; break
            case Qt.Key_Down: next += panel.columns; break
            case Qt.Key_Home: next = 0; break
            case Qt.Key_End: next = last; break
            case Qt.Key_PageUp: next -= page; break
            case Qt.Key_PageDown: next += page; break
            }
            panel.select(next, action === "extend" ? panel.modeRange : panel.modeReplace)
        }
        // Right click: the item under the pointer, or the empty area. Left clicks stay with the delegates.
        TapHandler {
            acceptedButtons: Qt.RightButton
            property string pressedPath: "" // "" for the empty area
            // A handler declared in a Flickable belongs to its contentItem, so point.position already includes the scroll offset.
            // The scene position doesn't depend on that: map it for the item lookup and for the menu's place.
            function rowUnder(point) {
                const inContent = grid.contentItem.mapFromItem(null, point.scenePosition.x, point.scenePosition.y)
                return grid.indexAt(inContent.x, inContent.y)
            }
            // The file that was pressed, as with the left button: rows can move before the release.
            onPressedChanged: if (pressed) pressedPath = fileGrid.pathAt(rowUnder(point))
            onTapped: point => {
                panel.settleByUser()
                const row = pressedPath.length ? fileGrid.rowOf(pressedPath) : -1
                if (pressedPath.length && row < 0) return // gone
                const at = panel.mapFromItem(null, point.scenePosition.x, point.scenePosition.y)
                panel.contextRequested(at.x, at.y, row)
            }
        }
        // A press between the items, which take their own: the next one is not the second click on the last file.
        PointHandler { onActiveChanged: if (active) panel.clickedOn = null }
        Keys.onBacktabPressed: event => { panel.foldersRequested(); event.accepted = true }
        Keys.onTabPressed: event => { if (panel.tabHandler) panel.tabHandler(); event.accepted = panel.tabHandler !== null }
        delegate: ItemDelegate {
            id: cell
            required property int index
            required property string name
            required property string path
            required property string kind
            required property bool isLink
            required property bool isSelected
            required property bool isCursor
            required property var size
            required property var modified
            required property bool isCurrent
            readonly property bool selected: isSelected
            readonly property bool image: kind === "image"
            property bool previewFailed: false // set by the tile's image (it lives in the tile component, absent in details mode)
            readonly property string extension: panel.fileExtension(name)
            objectName: "photoGridCell"
            Component.onCompleted: ++panel.liveDelegateCount
            Component.onDestruction: --panel.liveDelegateCount
            width: grid.cellWidth - Theme.gapSm
            height: grid.cellHeight - Theme.gapSm
            padding: Theme.gapSm
            focusPolicy: Qt.NoFocus
            Accessible.role: Accessible.ListItem
            Accessible.name: kind === "folder" ? name + ", folder" + (isLink ? ", link" : "")
                           : kind === "file" ? name + ", " + (extension.length ? extension + " file" : "file") + ", not a supported photo" + (isLink ? ", link" : "")
                           : name + (isCurrent ? ", current photo" : "") + (isLink ? ", link" : "")
            Accessible.description: kind === "folder" ? "Press Enter or double-click to open the folder."
                                  : kind === "file" ? "Glancelot opens JPEG and PNG photos only."
                                  : (previewFailed ? "Preview unavailable. " : "") + "Press Enter or double-click to open."
            Accessible.selected: isSelected
            Accessible.focusable: true
            Accessible.focused: isCursor && grid.activeFocus
            Accessible.onPressAction: { panel.settleByUser(); panel.select(index); panel.activate() }
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: name + (kind === "folder" && isLink ? " (link)" : "") + (kind === "file" ? " (not a supported photo)" : "") + (previewFailed ? " (preview unavailable)" : "")
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                onPressedChanged: panel.pressedCell = pressed ? cell : null // it may become a drag, from where the view is now
                onPressed: panel.notePress(cell)
                onCanceled: if (fileGrid.pathAt(cell.index) === cell.path) panel.pressedOn = null // not when the rows took the item away
                // Not onClicked: a file that moved away gets none.
                onReleased: mouse => { const at = mapToItem(grid, mouse.x, mouse.y); panel.releaseAt(at.x, at.y, mouse.modifiers) }
                onDoubleClicked: mouse => { const at = mapToItem(grid, mouse.x, mouse.y); panel.doubleClickAt(at.x, at.y, mouse.modifiers) }
            }
            // Selected = selection fill plus a primary ring; the keyboard cursor adds the focus ring while the grid has focus.
            background: Rectangle {
                radius: Theme.radiusCard
                color: cell.isSelected ? Theme.selection : (cell.hovered ? Theme.hover : Theme.surface)
                readonly property bool cursorRing: cell.isCursor && grid.activeFocus
                border.width: cursorRing || cell.isSelected ? Theme.focusWidth : 0
                border.color: cursorRing ? Theme.focusRing : Theme.primary
            }
            contentItem: Loader { sourceComponent: panel.details ? detailsComp : tileComp }
            Component {
                id: tileComp
            Column {
                spacing: Theme.gapXs + Theme.gapXxs
                Item {
                    id: preview
                    width: parent.width
                    height: cell.availableHeight - filename.height - parent.spacing
                    Rectangle { anchors.fill: parent; color: Theme.placeholder; visible: !cell.image || thumb.status !== Image.Ready; radius: Theme.radiusSmall }
                    Image {
                        id: thumb
                        objectName: "gridThumb" + cell.index
                        anchors.fill: parent
                        asynchronous: true
                        // Only image rows have a source; the epoch term re-requests after an on-disk change,
                        // and the path term after a new order puts another row under this delegate.
                        source: cell.image ? (fileGrid.epoch, cell.path, fileGrid.thumbnailSource(cell.index, panel.thumbEdge)) : ""
                        sourceSize.width: panel.thumbEdge
                        sourceSize.height: panel.thumbEdge
                        fillMode: Image.PreserveAspectFit
                        visible: status === Image.Ready
                        onStatusChanged: cell.previewFailed = cell.image && status === Image.Error
                        Component.onDestruction: cell.previewFailed = false
                    }
                    Label {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        width: parent.width - 12
                        visible: cell.image && thumb.status !== Image.Ready
                        text: cell.previewFailed ? "Preview unavailable" : "Loading preview…"
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: Theme.muted
                        font.pixelSize: Theme.textSmall
                    }
                    Column { // folder and generic-file glyphs: one outline family, a lighter stroke at tile size
                        visible: !cell.image
                        anchors.centerIn: parent
                        spacing: Theme.gapXs
                        readonly property int glyph: Math.max(24, Math.min(48, Math.round(preview.height * 0.42)))
                        UiIcon {
                            anchors.horizontalCenter: parent.horizontalCenter
                            name: cell.kind === "folder" ? "folder" : "file"
                            size: parent.glyph
                            lineWidth: 1.5 * 22 / parent.glyph
                            color: cell.kind === "folder" ? Theme.text : Theme.muted
                        }
                        Label {
                            textFormat: Text.PlainText
                            objectName: "gridExtension"
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: cell.kind === "file" && cell.extension.length > 0
                            text: cell.extension
                            color: Theme.muted
                            font.pixelSize: Theme.textCaption
                            font.weight: Font.Medium
                            font.letterSpacing: 0.4
                        }
                    }
                    // F014 badges from data the grid already has: the photo type, and a failed preview. Words, not colour
                    // alone; they sit on the left edge so the link badge (right) and the "Viewing" tag (bottom) stay clear.
                    Rectangle {
                        objectName: "gridTypeBadge"
                        visible: cell.image && cell.extension.length > 0 && preview.width >= 96
                        anchors { left: parent.left; top: parent.top; margins: Theme.gapXs }
                        width: typeLabel.implicitWidth + 2 * Theme.gapXs
                        height: Theme.iconSize + Theme.gapXs
                        radius: Theme.radiusSmall
                        color: Theme.surface
                        border.width: Theme.borderWidth
                        border.color: Theme.border
                        Accessible.ignored: true // the extension is already in the cell's description
                        Label { textFormat: Text.PlainText; id: typeLabel; anchors.centerIn: parent; text: cell.extension; color: Theme.text; font.pixelSize: Theme.textCaption; font.weight: Font.Medium; font.letterSpacing: 0.4 }
                    }
                    Rectangle {
                        objectName: "gridErrorBadge"
                        visible: cell.previewFailed
                        anchors { left: parent.left; bottom: parent.bottom; margins: Theme.gapXs }
                        width: errorRow.implicitWidth + 2 * Theme.gapXs
                        height: Theme.iconSize + Theme.gapXs
                        radius: Theme.radiusSmall
                        color: Theme.surface
                        border.width: Theme.borderWidth
                        border.color: Theme.danger
                        RowLayout {
                            id: errorRow
                            anchors.centerIn: parent
                            spacing: Theme.gapXxs
                            UiIcon { name: "alert"; size: 12; lineWidth: 2; color: Theme.danger }
                            Label { textFormat: Text.PlainText; text: qsTr("No preview"); visible: preview.width >= 96; color: Theme.text; font.pixelSize: Theme.textCaption }
                        }
                    }
                    Rectangle { // link badge
                        objectName: "gridLinkBadge"
                        visible: cell.isLink
                        anchors { right: parent.right; top: parent.top; margins: Theme.gapXs }
                        width: linkRow.implicitWidth + 2 * Theme.gapXs
                        height: Theme.iconSize + Theme.gapXs
                        radius: Theme.radiusSmall
                        color: Theme.surface
                        border.width: Theme.borderWidth
                        border.color: Theme.border
                        RowLayout {
                            id: linkRow
                            anchors.centerIn: parent
                            spacing: Theme.gapXxs
                            UiIcon { name: "link"; size: 12; lineWidth: 2; color: Theme.text }
                            Label { textFormat: Text.PlainText; text: qsTr("Link"); visible: preview.width >= 96; color: Theme.text; font.pixelSize: Theme.textCaption }
                        }
                    }
                    Label { // tag
                        textFormat: Text.PlainText
                        anchors { left: parent.left; bottom: parent.bottom; margins: Theme.gapXs }
                        visible: cell.isCurrent
                        text: qsTr("Viewing")
                        leftPadding: Theme.gapXs + Theme.gapXxs; rightPadding: leftPadding
                        topPadding: Theme.gapXxs; bottomPadding: Theme.gapXxs
                        font.pixelSize: Theme.textCaption
                        font.weight: Font.Medium
                        color: Theme.textOnPrimary
                        background: Rectangle { color: Theme.primary; radius: Theme.radiusSmall }
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    id: filename
                    width: parent.width
                    text: cell.name
                    elide: Text.ElideMiddle
                    color: Theme.text
                    font.pixelSize: Theme.textSmall
                }
            }
            }
            Component {
                id: detailsComp
                // F009 details row: name, size and modified time on one line; no thumbnail is requested in this mode.
                RowLayout {
                    spacing: Theme.gapMd
                    UiIcon { name: cell.kind === "folder" ? "folder" : cell.image ? "image" : "file"; color: cell.kind === "folder" ? Theme.text : Theme.muted }
                    Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: cell.name; elide: Text.ElideMiddle; color: Theme.text; font.pixelSize: Theme.textBody }
                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 84; horizontalAlignment: Text.AlignRight
                        text: cell.kind === "folder" ? "" : panel.sizeText(cell.size)
                        color: Theme.muted; font.pixelSize: Theme.textSmall; font.features: { "tnum": 1 }
                    }
                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: panel.width >= 520 ? 150 : 0; visible: panel.width >= 520
                        text: cell.modified ? Qt.formatDateTime(cell.modified, "yyyy-MM-dd HH:mm") : ""
                        color: Theme.muted; font.pixelSize: Theme.textSmall; font.features: { "tnum": 1 }
                    }
                }
            }
        }
    }
    // Folder states: one message and, where it helps, one action.
    ColumnLayout {
        objectName: "gridState"
        readonly property string stateName: panel.stateName
        visible: stateName.length > 0
        anchors.centerIn: grid
        width: Math.max(0, Math.min(420, grid.width - 2 * Theme.gapXl))
        spacing: Theme.gapSm
        UiIcon {
            Layout.alignment: Qt.AlignHCenter
            name: panel.stateName === "loading" ? "spinner" : panel.stateName === "inaccessible" ? "lock" : "folder"
            size: 32
            lineWidth: 1.5 * 22 / 32
            color: Theme.muted
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: ({ loading: "Loading folder…", inaccessible: "Can't open this folder", empty: "This folder is empty",
                     none: "No folder open" })[panel.stateName] || ""
            color: Theme.text
            font.pixelSize: Theme.textTitle
            font.weight: Font.Medium
            wrapMode: Text.Wrap
            Accessible.role: Accessible.Heading
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: text.length > 0
            horizontalAlignment: Text.AlignHCenter
            text: ({ inaccessible: "It may have moved, or you may not have permission to read it.",
                     empty: "It has no files or folders. Go up a level or choose another folder.",
                     none: "Open a photo or choose a folder to browse." })[panel.stateName] || ""
            color: Theme.muted
            font.pixelSize: Theme.textSmall
            wrapMode: Text.Wrap
            lineHeight: 1.4
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: Theme.gapXs
            spacing: Theme.gapSm
            UiButton { // a share or permission error may be transient
                objectName: "gridRetry"
                visible: panel.stateName === "inaccessible"
                variant: "outline"
                text: qsTr("Try again")
                onClicked: fileGrid.refresh()
            }
            UiButton {
                visible: (panel.stateName === "empty" || panel.stateName === "inaccessible") && panel.parentPath.length > 0
                variant: "outline"
                iconName: "corner-up"
                text: qsTr("Up one folder")
                onClicked: panel.goUp()
            }
        }
    }
    Rectangle { // inline explanation (unsupported file, folder that could not be entered)
        objectName: "gridNotice"
        readonly property string text: panel.noticeText
        visible: text.length > 0
        anchors { horizontalCenter: grid.horizontalCenter; bottom: grid.bottom; bottomMargin: Theme.gapMd }
        width: Math.min(grid.width - 2 * Theme.gapMd, noticeLabel.implicitWidth + 2 * Theme.gapLg)
        height: noticeLabel.implicitHeight + 2 * Theme.gapSm + Theme.gapXxs
        radius: Theme.radiusCard
        color: Theme.surface
        border.width: Theme.borderWidth
        border.color: Theme.border
        Label {
            textFormat: Text.PlainText
            id: noticeLabel
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width - 2 * Theme.gapLg)
            text: panel.noticeText
            color: Theme.text
            wrapMode: Text.Wrap
            font.pixelSize: Theme.textSmall
            Accessible.role: Accessible.AlertMessage
        }
    }

    // Instant search (F004): floating chip overlay showing current query and match position
    Rectangle {
        id: searchChip
        objectName: "gridSearchChip"
        visible: panel.searchQuery.length > 0
        anchors {
            top: grid.top
            right: grid.right
            topMargin: Theme.gapMd
            rightMargin: Theme.gapMd
        }
        z: 10
        height: Theme.controlHeight
        implicitWidth: searchChipRow.implicitWidth + 2 * Theme.gapSm
        radius: Theme.radiusControl
        color: Qt.alpha(Theme.surface, 0.94)
        border.width: Theme.borderWidth
        border.color: Theme.border
        Accessible.role: Accessible.StaticText
        Accessible.name: panel.searchQuery.length > 0 ? ("Search: " + panel.searchQuery + ", " + searchCountText.text) : ""

        RowLayout {
            id: searchChipRow
            anchors.fill: parent
            anchors.leftMargin: Theme.gapSm
            anchors.rightMargin: Theme.gapSm
            spacing: Theme.gapXs

            UiIcon {
                name: "search"
                size: Theme.iconSize
                color: Theme.muted
            }

            Label {
                textFormat: Text.PlainText
                id: searchQueryText
                objectName: "gridSearchQuery"
                text: panel.searchQuery
                color: Theme.text
                font.pixelSize: Theme.textSmall
                font.weight: Font.Medium
            }

            Rectangle {
                width: 1
                height: 12
                color: Theme.border
            }

            Label {
                textFormat: Text.PlainText
                id: searchCountText
                objectName: "gridSearchCount"
                text: fileGrid.matchCount(panel.searchQuery) > 0
                      ? (fileGrid.matchIndex(panel.searchQuery, fileGrid.cursorRow) + " of " + fileGrid.matchCount(panel.searchQuery))
                      : "No matches"
                color: fileGrid.matchCount(panel.searchQuery) > 0 ? Theme.muted : Theme.danger
                font.pixelSize: Theme.textSmall
                font.features: { "tnum": 1 }
            }
        }
    }

    // The definitive order can destroy the item that was pressed, and Qt then gives its release to nothing. This sees every
    // press on the grid without taking it. With the button still down, the press was cancelled, not let go.
    Item {
        x: grid.x; y: grid.y; width: grid.width; height: grid.height
        PointHandler {
            onActiveChanged: {
                if (active) { panel.beginPress(point.position.x, point.position.y); return }
                if (panel.pressedCell || (point.pressedButtons & Qt.LeftButton)) return
                panel.endPress(point.position.x, point.position.y, point.modifiers)
            }
        }
    }

    Connections {
        target: fileGrid
        function onFilterChanged() {
            if (filterInput.text !== fileGrid.filterPattern && !filterInput.activeFocus) {
                filterInput.text = fileGrid.filterPattern
            }
            if (!fileGrid.hasFilter && !filterInput.activeFocus) {
                panel.filterExpanded = false
            }
        }
    }

    // The window, for the commands below that ask which pane owns keys. Declared here so the block stays one unit.
    property var host: null
    Connections {
        target: viewer
        function onViewCommand(id) {
            if (id === "filter") {
                panel.openFilter()
            }
            // F009
            else if (id === "view-details") panel.details = !panel.details
            // INPUT-02. A selection made from a menu or key is as explicit as one made with a click: it settles an arriving
            // listing's placement first (A1), as the Clear and Invert buttons do.
            else if (id === "grid-open") panel.activate()
            else if (id === "grid-up") panel.goUp()
            else if (id === "grid-select-all") { panel.settleByUser(); fileGrid.selectAll() }
            else if (id === "select-all") { if (panel.host.paneAvailable("grid") || panel.host.gridScope) { panel.settleByUser(); fileGrid.selectAll() } }
            else if (id === "clear-selection") { if (panel.host.paneAvailable("grid") || panel.host.gridScope) { panel.settleByUser(); fileGrid.clearSelection() } }
            else if (id === "invert-selection") { if (panel.host.paneAvailable("grid") || panel.host.gridScope) { panel.settleByUser(); fileGrid.invertSelection() } }
            else if (id === "grid-zoom-in") { if (panel.host.paneAvailable("grid") || panel.host.gridScope) panel.zoomIn() }
            else if (id === "grid-zoom-out") { if (panel.host.paneAvailable("grid") || panel.host.gridScope) panel.zoomOut() }
            else if (id === "grid-zoom-reset") { if (panel.host.paneAvailable("grid") || panel.host.gridScope) panel.resetZoom() }
            else if (panel.menuHasFile && (id === "reveal-in-file-manager" || id === "copy-path")) {
                const file = panel.menuFile()
                if (file.length) { if (id === "copy-path") viewer.copyFilePath([file]); else viewer.revealInFileManager(file) }
            }
            else if (panel.menuHasFile && id === "copy-file") {
                const files = panel.menuFilesLeft()
                if (files.length > 0) viewer.copyFileUrls(files)
            }
            else if (id === "reveal-in-file-manager") {
                let target = ""
                const hasGridFocusOrSelection = panel.host.focusWithin(panel) || panel.host.gridScope || panel.selectedCount > 0
                const targets = panel.deletionTargets()
                if (hasGridFocusOrSelection && (panel.selectedPath.length > 0 || targets.length > 0)) {
                    target = panel.selectedPath.length > 0 ? panel.selectedPath : targets[0]
                } else if (viewer.filePath.length > 0) {
                    target = viewer.filePath
                } else {
                    target = viewer.directory.length > 0 ? viewer.directory : fileGrid.directory
                }
                viewer.revealInFileManager(target)
            }
            else if (id === "copy-path" || id === "copy-file") {
                let targets = []
                const gridActive = panel.host.focusWithin(panel) || panel.host.gridScope || panel.host.gridMode || (panel.host.paneAvailable("grid") && fileGrid.count > 0) || panel.selectedCount > 0
                if (gridActive) {
                    const dt = panel.deletionTargets()
                    if (dt.length > 0) targets = dt
                    else if (panel.selectedPath.length > 0) targets = [panel.selectedPath]
                }
                if (targets.length === 0 && viewer.filePath.length > 0) {
                    targets = [viewer.filePath]
                }
                if (id === "copy-path") viewer.copyFilePath(targets)
                else viewer.copyFileUrls(targets)
            }
        }
    }
}
