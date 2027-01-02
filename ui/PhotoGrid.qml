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
    function clearFilter() { // its name and its kind, and the field that it was typed into
        filterInput.text = ""
        fileGrid.clearFilter()
        viewer.culling.filter = "" // C2B
        filterExpanded = false
        focusGrid()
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
    // LOCALE: sizes, dates and times in the system's format. A year always has its four digits, because old photos are scanned too.
    function sizeText(bytes) { return Qt.locale().formattedDataSize(bytes, 1, Locale.DataSizeTraditionalFormat) }
    readonly property string dateFormat: Qt.locale().dateTimeFormat(Locale.ShortFormat).replace(/y+/, "yyyy")
    function dateText(date) { return date && !isNaN(date) ? date.toLocaleString(Qt.locale(), dateFormat) : "" }
    TextMetrics { id: dateSample; font.family: Theme.fontFamily; font.pixelSize: Theme.textSmall; font.features: { "tnum": 1 }; text: panel.dateText(new Date(2026, 11, 30, 22, 58)) }
    readonly property int targetWidth: compact ? Math.max(96, Math.floor(currentBucketSize * 0.85)) : (currentBucketSize + 16)
    readonly property int columns: detailsLayout ? 1 : Math.max(1, Math.min(24, Math.floor(grid.width / targetWidth)))
    readonly property int count: grid.count
    // Qt's software renderer paints a Shape that lies wholly outside a clip, so ratings and link icons there are hidden. No other
    // renderer needs that, and then nothing here follows the scrolling.
    property int renderer: GraphicsInfo.api // not readonly: the tests play another one
    readonly property bool softwareDrawn: renderer === GraphicsInfo.Software
    function inView(top, height) { return top + height - Theme.gapXs > grid.contentY && top + Theme.gapXs < grid.contentY + grid.height }
    readonly property int thumbEdge: currentBucketSize >= 220 ? 512 : 256
    // E6: the badges on the tiles are as high as their text needs. Measured once here, not in every tile.
    readonly property int badgeHeight: Math.max(Theme.iconSize, Math.ceil(captionMetrics.height)) + Theme.gapXs
    readonly property int linkIconWidth: 12 + 2 * Theme.gapXs
    readonly property int linkWordWidth: linkIconWidth + Theme.gapXxs + Math.ceil(linkMetrics.advanceWidth)
    FontMetrics { id: captionMetrics; font.family: Theme.fontFamily; font.pixelSize: Theme.textCaption }
    TextMetrics { id: linkMetrics; font: captionMetrics.font; text: qsTr("Link") }
    // DirectoryEntryModel::SelectMode (the model is a context property, so its enum type is not registered)
    readonly property int modeReplace: 0
    readonly property int modeToggle: 1
    readonly property int modeRange: 2
    readonly property int modeExtendRange: 3
    readonly property string folderPath: fileGrid.directory
    readonly property string parentPath: parentOf(folderPath)
    readonly property string directoryError: viewer.directoryError
    // "loading" | "inaccessible" | "marks" (none shows yet, and their marks are still being read) | "nomatch" (the filter hides everything) | "empty" | "none" | "" (entries showing)
    readonly property string stateName: !visible ? "" : folderPath.length === 0 ? "none"
        : (fileGrid.loading && fileGrid.count === 0) ? "loading" : !fileGrid.accessible ? "inaccessible"
        : (fileGrid.count === 0 && !fileGrid.loading) ? (!fileGrid.hasFilter ? "empty" : viewer.culling.filling ? "marks" : "nomatch") : ""
    signal itemActivated(string path)
    // The user moved the cursor: a key, type-ahead, a click, or a folder entered from here. Never sent when the grid places it.
    signal cursorMoved()
    property string goTo: ""          // the photo the host wants under the cursor whenever the listing has it
    property string enteredFolder: "" // the folder the user entered here last, until any other navigation
    property bool showGoTo: false     // it still has to come into view, unless the user scrolls first
    onGoToChanged: { showGoTo = goTo.length > 0; goToPhoto() }
    signal dismissed()
    signal foldersRequested()
    // INPUT-02: a context menu was asked for at (x, y) in this pane over `row` (-1: empty area). The host owns the menu.
    signal contextRequested(real x, real y, int row)
    // DELETE-01: the header action asks the host to confirm moving these paths to the trash; nothing happens here.
    signal deleteRequested(var paths)
    property bool deleteBlocked: false // every item here is on a read-only drive
    readonly property string trashName: Qt.platform.os === "windows" ? qsTr("Recycle Bin") : qsTr("Trash")
    // Whether the preview names an opened photo that the cursor isn't on: its row hasn't arrived, or a filter hides it. Then the
    // cursor's item is one that nobody chose, and no command takes it until the user moves the cursor or clicks.
    function awaitsPhoto() { return goTo.length > 0 && host.pathKey(goTo) !== host.pathKey(fileGrid.pathAt(fileGrid.cursorRow)) }
    // Whether nothing is ticked: at most the cursor's own item is selected.
    function onlyCursorSelected() {
        const picked = fileGrid.selectedPaths()
        return picked.length === 0 || (picked.length === 1 && picked[0] === fileGrid.pathAt(fileGrid.cursorRow))
    }
    // While a command of the grid's menu runs: what the menu was opened for, as actionTarget() says it, and how it was shown (`seen`).
    property var menuChoice: null
    // What a command in this pane takes. This is the one place that decides it: the selected paths, or the cursor's item when
    // nothing is selected. targetPath() is for commands that take one item.
    function deletionTargets() {
        if (menuChoice) return menuChoice.paths
        const selected = awaitsPhoto() && onlyCursorSelected() ? [] : fileGrid.selectedPaths()
        return selected.length ? selected : (targetPath().length ? [targetPath()] : [])
    }
    function targetPath() { return menuChoice ? menuChoice.current : awaitsPhoto() ? "" : fileGrid.pathAt(fileGrid.cursorRow) }
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Folder grid")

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
    function select(index, mode) { if (fileGrid.count > 0) { place(index, mode); cursorMoved() } }
    function place(index, mode) {
        if (fileGrid.count <= 0) return
        const row = Math.max(0, Math.min(fileGrid.count - 1, index))
        fileGrid.select(row, mode === undefined ? panel.modeReplace : mode)
        grid.positionViewAtIndex(row, GridView.Contain)
    }
    function moveCursorTo(row) { fileGrid.select(row, modeToggle); fileGrid.select(row, modeToggle) } // the selection stays
    // A right-click, or the menu key: a click on the item, except that a selection it belongs to stays.
    function chooseForMenu(row) {
        if (fileGrid.selectedPaths().indexOf(fileGrid.pathAt(row)) < 0) { select(row); return }
        if (row !== fileGrid.cursorRow) moveCursorTo(row)
        cursorMoved()
    }
    // Select all and Invert can leave just the cursor's item selected. The user did that, so it counts as chosen.
    function changeSelection(change) {
        settleByUser()
        change()
        if (awaitsPhoto() && fileGrid.selectedCount === 1 && onlyCursorSelected()) cursorMoved()
    }
    // The cursor's own single selection goes along; anything else that is selected stays as it is.
    function goToPhoto() {
        const row = goTo.length ? fileGrid.rowOf(goTo) : -1
        if (row < 0) return false
        if (row !== fileGrid.cursorRow) {
            if (fileGrid.cursorRow < 0 ? fileGrid.selectedPaths().length === 0 : fileGrid.selectedPaths().length === 1 && onlyCursorSelected()) fileGrid.select(row, modeReplace)
            else moveCursorTo(row)
        }
        if (showGoTo) grid.positionViewAtIndex(row, GridView.Contain)
        showGoTo = false
        return true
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
    // Using the grid before it has placed the cursor decides where it is: neither that placement nor a return to the browsed
    // position applies any more. The placement runs a moment after the listing has ended, so the end of the listing isn't the
    // limit. With no rows yet, a key or click has done nothing.
    function settleByUser() {
        if (fileGrid.count === 0) return
        recoveryViewport = null; showGoTo = false
        if (placeCursor) { placeCursor = false; entering = false; revealPath = "" }
    }
    // Places the cursor once a listing has landed: on the revealed photo, else keeps it, else the first entry.
    // Runs once per grid entry or folder change; an ordinary refresh (external change) never moves the cursor,
    // replaces the selection or scrolls the view.
    function reveal() {
        if (!visible || !placeCursor || folderPath.length === 0) return
        if (goTo.length) { revealPath = goTo; showGoTo = true }
        const row = revealPath.length ? fileGrid.rowOf(revealPath) : -1
        // Before the listing has landed only what has a row can be placed: the photo as soon as it arrives, or the cursor
        // once the order is final. A cursor with no row waits for the baseline, which may carry it across a rename.
        const cursorHasItsRow = !revealPath.length && !fileGrid.arriving && fileGrid.cursorRow >= 0
        if (fileGrid.loading && row < 0 && !cursorHasItsRow) return
        placeCursor = false; entering = false
        if (goToPhoto()) { revealPath = ""; return }
        if (revealPath.length) {
            revealPath = ""
            if (row >= 0) { place(row); return }
        }
        if (fileGrid.cursorRow < 0) { if (fileGrid.count > 0) place(0) }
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
    // Writing contentY would stop a flick and make a drag jump, so those run on untouched. A wheel notch is over in a
    // moment, and being thrown back a line is worse than losing the end of it.
    readonly property bool scrollRunsOn: grid.flicking || grid.dragging
    // A press may become a drag, so nothing is written under it, but it has not scrolled: the row goes back after it.
    readonly property bool pressIsHeld: presses.active // on an item, between them or on the scroll bar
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
        if (!visible || !(fileGrid.arriving || viewer.culling.filter.length) || placeCursor || fileGrid.count === 0 || scrollRunsOn) { arrivalAnchor = null; return }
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
        const row = menuChoice ? fileGrid.rowOf(menuChoice.current) : fileGrid.cursorRow
        if (!inputEnabled || row < 0) return
        if (!menuChoice && awaitsPhoto()) { host.nothingToTake(); return }
        const path = fileGrid.pathAt(row), kind = fileGrid.kindAt(row)
        if (kind === "folder") { enterFolder(path); return }
        if (kind === "image") {
            // CLOUD-FILES: a photo that shows, or that is being downloaded, goes on. One that is only offered is downloaded at once, and one that failed is read again.
            const isOpen = viewer.isOpenPhoto(path)
            if (!isOpen || (viewer.loading && !host.fetching)) viewer.open(path)
            else if (!viewer.loading && !viewer.imageReady) viewer.preview(path, true)
            itemActivated(path)
            return
        }
        // Unsupported files are never decoded, previewed or launched.
        const name = path.slice(path.lastIndexOf("/") + 1)
        // The name goes in last, because it can hold a "%1" of its own.
        showNotice(qsTr("“%2” isn't a photo Glancelot can open. It opens %1 files.").arg(viewer.photoFormats.names).arg(displayNames.of(name)))
    }
    // The menu key opens the menu on the cursor item, or the pane's corner when there is none.
    function contextAtCursor() {
        const row = awaitsPhoto() ? -1 : fileGrid.cursorRow
        if (row < 0) { contextRequested(grid.x + Theme.gapMd, grid.y + Theme.gapMd, -1); return }
        const column = row % columns, line = Math.floor(row / columns)
        const x = grid.x + (column + 0.5) * grid.cellWidth, y = grid.y + (line + 1) * grid.cellHeight - grid.contentY + grid.originY
        contextRequested(Math.max(grid.x, Math.min(x, grid.x + grid.width - 1)), Math.max(grid.y, Math.min(y, grid.y + grid.height - 1)), row)
    }
    function goUp() { if (inputEnabled && parentPath.length) enterFolder(parentPath) }
    function enterFolder(path) { noticeText = ""; viewer.navigateDirectory(path); enteredFolder = path; cursorMoved() }
    // A press decides everything. It stops the view, and the file under it, by path, is what the click acts on, and the
    // double-click that the click may begin, wherever the rows, the items or the view have gone by then.
    property var pressedOn: null // {path, and its item's place in the view and the view's layout at the press}
    property var clickedOn: null // the same, for the last click, and the cursor it left
    property int pressCount: 0 // anywhere in the window, so that a click knows whether the next press followed it
    readonly property string cellLayout: [grid.width, grid.cellWidth, grid.cellHeight].join()
    function forgetPresses() { pressedOn = null; clickedOn = null }
    // Both read the item that is drawn there. Until the view has laid out a tick's rows, its row numbers are older than the model's.
    function itemAt(x, y) { return grid.itemAtIndex(grid.indexAt(x + grid.contentX, y + grid.contentY)) }
    function fileAt(x, y) { const cell = itemAt(x, y); return cell ? cell.path : "" }
    // Before the view sees the press. While it moves it would keep the press, and a wheel notch would run on under it.
    // A finger's press stays with a view it flicked, as on any touch screen: it stops the view and selects nothing, and a
    // second flick from there goes faster. Qt starts no double-tap with it.
    function beginPress(byTouch) {
        if (!grid.moving || (byTouch && grid.flicking)) return
        grid.cancelFlick() // ends a wheel notch too
    }
    function notePress(x, y) {
        const cell = itemAt(x, y), at = cell ? cell.mapToItem(grid, 0, 0) : null
        const target = cell ? { path: cell.path, x: at.x, y: at.y, width: cell.width, height: cell.height, layout: cellLayout, press: pressCount } : null
        pressedOn = target && inPlaceOf(target, x, y) ? target : null // null between two items
    }
    // Whether (x, y) in the view is where the item was when it was pressed. A zoom or a resize leaves no such place.
    function inPlaceOf(target, x, y) {
        return target.layout === cellLayout && x >= target.x && x < target.x + target.width && y >= target.y && y < target.y + target.height
    }
    function releaseAt(x, y, modifiers) {
        const target = pressedOn
        forgetPresses()
        // Between two items, the end of a double-click, or let go elsewhere.
        if (!target || (!inPlaceOf(target, x, y) && fileAt(x, y) !== target.path)) return
        const row = fileGrid.rowOf(target.path)
        if (row >= 0) clickRow(row, modifiers)
        target.cursor = selectedPath
        clickedOn = target
    }
    // Comes with the second press, when the two are within the system's time and distance. It is for the first press's file,
    // whatever is under the second. Only a zoom, a resize or a key that chose another file makes the second a click of its own.
    // So does a first press that went to something else, such as a menu that it closed: the click noted here is an older one. While
    // a finger rests in the window or another button is held, pressCount stands still, and both presses have the same number.
    function doubleClick(modifiers) {
        const first = clickedOn
        if (!first || first.press < pressCount - 1) return
        const row = fileGrid.rowOf(first.path), sameFile = pressedOn && pressedOn.path === first.path
        if (row >= 0 && (first.cursor !== selectedPath || (!sameFile && first.layout !== cellLayout))) return
        forgetPresses()
        if (row < 0 || (modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) return // gone, or a selection already made
        select(row)
        activate()
    }
    function clickRow(row, modifiers) {
        settleByUser()
        const ctrl = (modifiers & Qt.ControlModifier) !== 0, shift = (modifiers & Qt.ShiftModifier) !== 0
        fileGrid.select(row, ctrl && shift ? panel.modeExtendRange : shift ? panel.modeRange
                        : ctrl ? panel.modeToggle : panel.modeReplace)
        cursorMoved()
        focusGrid()
    }
    // C2A (META-05): the rating keys in the grid. They act on the selected photos, else on the one under the cursor.
    function photoTargets() { return deletionTargets().filter(path => fileGrid.kindAt(fileGrid.rowOf(path)) === "image") }
    // Whether this press is a rating key rather than the beginning of a name. It is one while the cursor is on a photo and no name is
    // being typed: a search starts with any other key, and from then on every character belongs to it.
    function marksKey(event) {
        if (searchQuery.length || chordPending || !host || !host.keyTable) return false
        if (awaitsPhoto() || (fileGrid.selectedCount < 2 && fileGrid.kindAt(fileGrid.cursorRow) !== "image")) return false
        const step = viewer.keyStep(event.key, event.modifiers), ids = step.length ? host.keyTable.firsts[step] : undefined
        const id = ids ? host.resolveKey(ids) : ""
        return id === "next-unreviewed" || viewer.culling.isMark(id)
    }
    function markPhotos(id) {
        const photos = photoTargets()
        if (!photos.length) { showNotice(qsTr("Select a photo first.")); return }
        settleByUser()
        if (viewer.culling.mark(id, photos) < 2 || photos.length > 1) return
        for (let row = fileGrid.rowOf(photos[0]) + 1; row < fileGrid.count; ++row) // keyboard advance
            if (fileGrid.kindAt(row) === "image") { select(row); return }
    }
    function cursorPhoto() { return !awaitsPhoto() && fileGrid.kindAt(fileGrid.cursorRow) === "image" ? targetPath() : "" }
    function starsText(stars) { return !stars ? "" : stars < 0 ? qsTr("Rejected") : qsTr("Rated %1 of 5").arg(stars) }
    function markText(marks) {
        const words = []
        if (marks && marks.conflicting) words.push(qsTr("Saved marks contradict each other"))
        if (marks && marks.tagged) words.push(viewer.culling.filterName("tagged"))
        if (marks && marks.picked) words.push(qsTr("Picked"))
        if (marks && marks.label.length) words.push(qsTr("%1 label").arg(marks.label))
        return words.join(", ")
    }
    Connections {
        target: viewer.culling
        function onRatingsStale() { panel.wantMetadata() }
        // One photo's tile shows it. Of several, some may be out of view.
        function onMarked(text, path, count) { if (panel.host.gridScope && count > 1) panel.showNotice(panel.host.fillText(qsTr("%1: %2 photos"), [text, count.toLocaleString(Qt.locale(), "f", 0)])) }
        function onUnreviewedFound(path, from) {
            if (!panel.host.gridScope || panel.host.pathKey(from) !== panel.host.pathKey(panel.cursorPhoto())) return // the cursor has moved on
            const row = fileGrid.rowOf(path)
            if (row >= 0) panel.select(row)
            else panel.showNotice(qsTr("The next unreviewed photo is hidden here: %1").arg(panel.host.shownName(path)))
        }
        function onNoneUnreviewed(text) { if (panel.host.gridScope) panel.showNotice(text) }
    }
    // One table for both shortcut override and handling, so the grid claims exactly the keys it uses.
    function keyAction(event) {
        const mods = event.modifiers & ~Qt.KeypadModifier
        if ((yields && yields(event)) || marksKey(event)) return ""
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
        forgetPresses()
        searchQuery = ""
        preSearchPath = ""
        searchTimer.stop()
        if (visible) { wake(); Qt.callLater(enter) }
        else { noticeText = ""; Qt.callLater(rest) }
    }
    // Hidden: no listing, no rows, no thumbnail requests. A moment later, because between two views that both have the grid it can
    // be hidden and shown again in one go, and then it keeps its rows.
    property bool awake: false // the tiles go and come with the rows, not with `visible`
    function wake() { fileGrid.setActive(true); awake = true }
    function rest() { if (!visible) { awake = false; fileGrid.setActive(false) } }
    // A grid restored as visible at start-up (a saved grid or combined mode) never sees a visibility change.
    Component.onCompleted: if (visible) { wake(); Qt.callLater(enter) }
    onSelectedPathChanged: if (visible) viewer.culling.wentOn(selectedPath) // C2B
    onDirectoryErrorChanged: if (visible && directoryError.length) showNotice(directoryError)
    onInputEnabledChanged: forgetPresses() // a press on a dialog is not the first of two on the grid
    onFolderPathChanged: {
        forgetPresses()
        searchQuery = ""
        preSearchPath = ""
        searchTimer.stop()
        placeCursor = true
    }
    Connections {
        target: fileGrid
        function onLoadingChanged() { if (panel.visible && !fileGrid.loading) Qt.callLater(panel.reveal) }
        // Also sent at the end of every listing, so a photo that comes with a refresh is found.
        function onSelectionChanged() { if (panel.goTo.length) Qt.callLater(panel.goToPhoto) }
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
            if (panel.visible && fileGrid.arriving && panel.placeCursor && (panel.revealPath.length || panel.goTo.length)) Qt.callLater(panel.reveal)
        }
        // A reset (a filtered listing's definitive order, a refresh): the view only takes it after this handler, in the
        // delegate model's own one-shot modelReset connection, where it regenerates at the top and then announces its
        // count. The restore waits for that announcement, so it lands before any frame, as onLayoutChanged's does.
        function onModelAboutToBeReset() { grid.forceLayout(); panel.rememberViewport() }
        function onModelReset() {
            panel.arrivalAnchor = null
            panel.viewportAfterReset = { saved: panel.resetViewport, arriving: fileGrid.arriving || fileGrid.sortPartial }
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
    Timer { id: noticeTimer; objectName: "gridNoticeTimer"; interval: Math.max(4000, 60 * panel.noticeText.length); onTriggered: panel.noticeText = "" }
    Timer { id: searchTimer; interval: 3000; onTriggered: { searchQuery = ""; preSearchPath = "" } }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }

    // Location header: parent route, folder name, item count and multi-selection count.
    // No control here moves while the person works: what comes and goes with a selection stands between the folder's name, which
    // gives way, and the type chips, and the filter opens in a line of its own. What a narrow pane leaves out depends on the
    // width alone, never on the selection or the filter. The name keeps `nameRoom`.
    Item {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top }
        anchors.leftMargin: Theme.gapMd; anchors.rightMargin: Theme.gapMd
        readonly property real lineHeight: panel.compact ? Theme.controlHeight + 2 * Theme.gapXs : Theme.barHeight
        height: lineHeight + (filterBar.visible ? filterBar.height + Theme.gapSm : 0)
        readonly property int nameRoom: 120
        readonly property int chipWidth: Theme.buttonWidth - Theme.gapXs // without its text
        // The selection's count as a number, with Invert and Clear. A bigger number than this takes a little of the folder's name.
        readonly property real countRoom: Math.ceil(numberText.advanceWidth) + 2 * (Theme.controlHeight - Theme.gapSm) + Theme.gapSm + 3 * Theme.gapXxs
        readonly property real least: 3 * Theme.buttonWidth + countRoom + 4 * Theme.gapSm // Up, the count, trash and filter
        readonly property real spare: width - least - nameRoom - Theme.iconSize - Theme.gapSm
        // What the rest goes to, in this order. On a read-only drive the reason why nothing can be deleted comes first.
        readonly property real blockedRoom: panel.deleteBlocked ? Math.ceil(blockedText.advanceWidth) + Theme.gapSm : 0
        readonly property bool showBlocked: panel.deleteBlocked && spare >= blockedRoom
        readonly property real afterBlocked: spare - (showBlocked ? blockedRoom : 0)
        readonly property real chipsRoom: 3 * chipWidth + 2 * Theme.gapXxs + Theme.gapSm
        readonly property bool showChips: afterBlocked >= chipsRoom
        // C2B: the filter by marks. Where the chips have no room, it is in the filter's line.
        readonly property real marksRoom: chipWidth + Theme.gapSm
        readonly property bool showMarks: showChips && afterBlocked - chipsRoom >= marksRoom
        readonly property bool showMarksName: showTrashName && afterNames - trashNameRoom >= Math.ceil(marksText.advanceWidth) + 2 * Theme.gapMd + Theme.gapSm
        readonly property real afterChips: afterBlocked - (showChips ? chipsRoom : 0) - (showMarks ? marksRoom : 0)
        readonly property real wordRoom: Math.ceil(selectedText.advanceWidth - numberText.advanceWidth)
        readonly property bool showWord: afterChips >= wordRoom
        readonly property real chipNamesRoom: Math.ceil(chipsText.advanceWidth) + 3 * (2 * Theme.gapMd + 2 * (Theme.gapSm - Theme.gapXxs) - chipWidth)
        readonly property bool showChipNames: showChips && showWord && afterChips - wordRoom >= chipNamesRoom
        readonly property real afterNames: afterChips - wordRoom - chipNamesRoom
        readonly property bool showTrashName: showChipNames && afterNames >= trashNameRoom
        readonly property real trashNameRoom: Math.ceil(trashText.advanceWidth) + 2 * Theme.gapXxl + Theme.glyphSize - Theme.iconSize - Theme.buttonWidth
        TextMetrics { id: numberText; font.family: Theme.fontFamily; font.pixelSize: Theme.textSmall; font.weight: Font.Medium; text: Number(99999).toLocaleString(Qt.locale(), "f", 0) }
        TextMetrics { id: selectedText; font: numberText.font; text: qsTr("%1 selected").arg(numberText.text) }
        TextMetrics { id: blockedText; font.family: Theme.fontFamily; font.pixelSize: Theme.textSmall; text: blockedLabel.text }
        TextMetrics { id: chipsText; font.family: Theme.fontFamily; font.pixelSize: Theme.textBody; text: kindChips.kinds.map(kind => kind.label).join("") }
        TextMetrics { id: trashText; font: chipsText.font; text: trashButton.text }
        TextMetrics { id: marksText; font: chipsText.font; text: marksButton.text }
        RowLayout {
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: header.lineHeight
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
            UiIcon { name: "folder-open"; color: Theme.muted; visible: panel.folderPath.length > 0 && header.spare >= 0 }
            // The name and what is said about the folder share what the buttons leave, so no text here ever moves a button.
            RowLayout {
                id: folderLine
                readonly property real statusRoom: Math.max(0, (width - spacing) * 0.6)
                readonly property real countsRoom: Math.min(statusRoom, width - spacing - header.nameRoom)
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: Theme.gapSm
                Label {
                    textFormat: Text.PlainText
                    objectName: "gridFolderName"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: {
                        const p = panel.folderPath.replace(/\\/g, "/").replace(/\/+$/, "")
                        const leaf = p.slice(p.lastIndexOf("/") + 1)
                        return displayNames.of(leaf.length ? leaf : panel.folderPath)
                    }
                    elide: Text.ElideMiddle
                    color: Theme.text
                    font.pixelSize: Theme.textTitle
                    font.weight: Font.Medium
                    Accessible.name: qsTr("Folder %1").replace("%1", () => displayNames.of(panel.folderPath))
                }
                // META-ROLES: an order that needs every photo's header. Shown and spoken once, and only when it takes a while.
                Label {
                    id: sortNotice
                    textFormat: Text.PlainText
                    objectName: "gridSorting"
                    readonly property bool sorting: fileGrid.sortPending || fileGrid.sortPartial
                    property bool slow: false
                    onSortingChanged: if (!sorting) slow = false
                    visible: slow
                    Layout.preferredWidth: Math.min(implicitWidth, folderLine.statusRoom)
                    elide: Text.ElideRight
                    text: viewer.sortKey === "dimensions" ? qsTr("Sorting by dimensions…") : qsTr("Sorting by date taken…")
                    color: Theme.muted
                    font.pixelSize: Theme.textSmall
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                    Timer {
                        interval: 500
                        running: sortNotice.sorting && !sortNotice.slow
                        onTriggered: { sortNotice.slow = true; if (panel.visible) sortNotice.Accessible.announce(sortNotice.text) }
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    id: itemCount
                    objectName: "gridItemCount"
                    visible: fileGrid.count > 0 && !sortNotice.visible && implicitWidth <= folderLine.countsRoom // a cut number would be a wrong one
                    text: {
                        const n = fileGrid.count.toLocaleString(Qt.locale(), "f", 0)
                        if (fileGrid.arriving || viewer.culling.filling) return fileGrid.hasFilter ? (fileGrid.count === 1 ? qsTr("1 match so far") : qsTr("%1 matches so far").arg(n))
                                                                         : (fileGrid.count === 1 ? qsTr("1 item so far") : qsTr("%1 items so far").arg(n))
                        return fileGrid.hasFilter ? (fileGrid.count === 1 ? qsTr("1 match") : qsTr("%1 matches").arg(n))
                                                  : (fileGrid.count === 1 ? qsTr("1 item") : qsTr("%1 items").arg(n))
                    }
                    color: Theme.muted
                    font.pixelSize: Theme.textSmall
                    font.features: { "tnum": 1 }
                }
                Label { // C2A: once culling has begun in the folder
                    textFormat: Text.PlainText
                    objectName: "gridReviewed"
                    readonly property var culling: viewer.culling
                    visible: culling.progressKnown && fileGrid.count > 0 && !sortNotice.visible
                             && implicitWidth + (itemCount.visible ? itemCount.implicitWidth + folderLine.spacing : 0) <= folderLine.countsRoom
                    text: (culling.counting ? qsTr("%1 of %2 reviewed so far") : qsTr("%1 of %2 reviewed"))
                              .arg(culling.reviewed.toLocaleString(Qt.locale(), "f", 0)).arg(culling.total.toLocaleString(Qt.locale(), "f", 0))
                    color: Theme.muted
                    font.pixelSize: Theme.textSmall
                    font.features: { "tnum": 1 }
                }
            }
            Rectangle { // selection count: visible only for a multi-selection, with its clear action beside it
                objectName: "gridSelectionCount"
                visible: fileGrid.selectedCount > 1
                property string text: qsTr("%1 selected").arg(fileGrid.selectedCount.toLocaleString(Qt.locale(), "f", 0))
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
                        text: header.showWord ? parent.parent.text : fileGrid.selectedCount.toLocaleString(Qt.locale(), "f", 0)
                        color: Theme.text
                        font.pixelSize: Theme.textSmall
                        font.weight: Font.Medium
                        font.features: { "tnum": 1 }
                    }
                    UiButton {
                        objectName: "gridInvertSelection"
                        visible: header.width >= header.least
                        iconName: "swap"
                        iconOnly: true
                        text: qsTr("Invert selection")
                        tip: qsTr("Invert selection (Ctrl+I)")
                        focusPolicy: Qt.NoFocus
                        implicitHeight: Theme.controlHeight - Theme.gapSm
                        implicitWidth: implicitHeight
                        onClicked: { panel.changeSelection(() => fileGrid.invertSelection()); panel.focusGrid() }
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
            Label { // a known read-only drive: the action stays visible, disabled, with the reason beside it where that has room
                id: blockedLabel
                textFormat: Text.PlainText
                objectName: "gridTrashBlocked"
                visible: header.showBlocked && fileGrid.selectedCount > 0
                text: qsTr("Read-only drive")
                color: Theme.muted
                font.pixelSize: Theme.textSmall
            }
            UiButton {
                id: trashButton
                objectName: "gridMoveToTrash"
                visible: fileGrid.selectedCount > 0
                iconName: "trash"
                iconOnly: !header.showTrashName
                text: qsTr("Move to %1").arg(panel.trashName)
                tip: qsTr("Move the selected items to the %1. You can restore them from there.").arg(panel.trashName)
                Accessible.description: panel.deleteBlocked ? qsTr("Unavailable: this drive is read-only") : tip
                enabled: panel.inputEnabled && !panel.deleteBlocked && !fileOperations.busy
                focusPolicy: Qt.NoFocus
                onClicked: panel.deleteRequested(panel.deletionTargets())
            }
            Row { // F042 type chips: show only folders, photos or other files; a second click (or Esc) clears
                id: kindChips
                objectName: "gridKindChips"
                readonly property var kinds: [{ id: "folder", label: qsTr("Folders"), icon: "folder" }, { id: "image", label: qsTr("Photos"), icon: "image" }, { id: "file", label: qsTr("Other files"), icon: "file" }]
                visible: header.showChips && fileGrid.directory.length > 0
                spacing: Theme.gapXxs
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Show only")
                Repeater {
                    id: kindRepeater
                    model: kindChips.kinds
                    delegate: UiButton {
                        required property var modelData
                        required property int index
                        objectName: "gridKind-" + modelData.id
                        text: modelData.label
                        iconOnly: !header.showChipNames
                        iconName: iconOnly ? modelData.icon : ""
                        width: iconOnly ? header.chipWidth : implicitWidth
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
            UiButton { // C2B
                id: marksButton
                objectName: "gridMarkFilterButton"
                visible: header.showMarks && fileGrid.directory.length > 0
                selected: viewer.culling.filter.length > 0
                iconName: header.showMarksName ? "" : "star"
                iconOnly: !header.showMarksName
                text: qsTr("Marks")
                tip: panel.host ? panel.host.withShortcut(qsTr("Show only photos with a mark, or without one"), "filter-marks") : ""
                implicitHeight: Theme.controlHeight - Theme.gapSm
                Layout.preferredWidth: iconOnly ? header.chipWidth : implicitWidth
                focusPolicy: Qt.NoFocus
                Accessible.role: Accessible.ButtonMenu
                Accessible.name: selected ? qsTr("Marks: %1").arg(viewer.culling.filterName(viewer.culling.filter)) : text
                onClicked: panel.openMarkFilter(marksButton)
            }
            UiButton {
                id: openFilterBtn
                objectName: "gridOpenFilterButton"
                selected: filterBar.visible
                iconName: "search"
                iconOnly: true
                text: qsTr("Filter files")
                tip: qsTr("Filter files in folder (Ctrl+F)")
                focusPolicy: Qt.NoFocus
                Accessible.checkable: true
                Accessible.checked: selected
                // Again closes the line, if no filter keeps it there. Else every click ends in the field.
                onClicked: { if (filterBar.visible && !filterBar.kept) { panel.filterExpanded = false; panel.focusGrid() } else panel.openFilter() }
            }
        }
        // FILTER-01: the filter's line, below the other. A type chip doesn't open it, unless the chips have no room.
        Rectangle {
            id: filterBar
            objectName: "gridFilterBar"
            readonly property bool kept: fileGrid.filterPattern.length > 0 || (fileGrid.hasFilter && !kindChips.visible) || viewer.culling.filter.length > 0
            visible: kept || filterInput.activeFocus || panel.filterExpanded
            anchors.left: parent.left // mirrored like the line above it
            y: header.lineHeight
            height: Theme.controlHeight - Theme.gapXs
            width: Math.min(Math.round(360 * Theme.textScale), parent.width)
            // The words of a filter by marks stand here only where the field keeps room for a few letters beside them. Else its button has a
            // star, and says them in its tip. Measured, because what the row gives the button follows from this.
            readonly property real wordsRoom: Math.ceil(filterWords.advanceWidth) + 2 * Theme.gapMd
            readonly property int signs: unclearSign.photos > 0 ? 3 : 2 // the pin, and the cross that comes with the first letter
            readonly property bool showWords: width - 2 * Theme.gapXs - Theme.iconSize - wordsRoom - signs * (Theme.controlHeight - Theme.gapSm) - (signs + 2) * Theme.gapXxs >= 4 * Theme.textSmall
            TextMetrics { id: filterWords; font.family: Theme.fontFamily; font.pixelSize: Theme.textBody; text: marksName.text }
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
                UiButton { // C2B: what the marks filter shows, in words. Without one, the way to it where the line above has no room
                    id: marksName
                    objectName: "gridMarkFilterName"
                    readonly property string filter: viewer.culling.filter
                    visible: filter.length > 0 || !marksButton.visible
                    selected: filter.length > 0
                    readonly property bool worded: filter.length > 0 && filterBar.showWords
                    iconName: worded ? "" : "star"
                    iconOnly: !worded
                    text: filter.length ? viewer.culling.filterName(filter) : marksButton.text
                    tip: filter.length && !worded ? marksButton.Accessible.name : marksButton.tip
                    implicitHeight: Theme.controlHeight - Theme.gapSm
                    focusPolicy: Qt.NoFocus
                    Accessible.role: Accessible.ButtonMenu
                    Accessible.name: marksButton.Accessible.name
                    onClicked: panel.openMarkFilter(marksName)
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
                    Accessible.role: Accessible.EditableText
                    Accessible.name: qsTr("Filter by name")
                    onTextEdited: fileGrid.setFilter(text, fileGrid.filterPersistent)
                    Keys.onEscapePressed: {
                        if (panel.host.stopDownload() || panel.host.stopWaiting()) return // E4: a folder that is waited for goes first
                        panel.clearFilter()
                    }
                    Keys.onReturnPressed: panel.focusGrid()
                    Keys.onEnterPressed: panel.focusGrid()
                }
                UiButton { // C2B: what no filter by marks can show
                    id: unclearSign
                    objectName: "gridMarkFilterUnclear"
                    readonly property int photos: viewer.culling.unclear
                    visible: photos > 0
                    iconName: "alert"
                    iconOnly: true
                    text: photos === 1 ? qsTr("1 photo isn't shown, because its marks can't be read or contradict each other.")
                                       : qsTr("%1 photos aren't shown, because their marks can't be read or contradict each other.").arg(photos.toLocaleString(Qt.locale(), "f", 0))
                    focusPolicy: Qt.NoFocus
                    implicitHeight: Theme.controlHeight - Theme.gapSm
                    implicitWidth: implicitHeight
                    onClicked: panel.showNotice(text)
                }
                UiButton {
                    id: filterPinButton
                    objectName: "gridFilterPersistenceButton"
                    iconName: "pin"
                    iconOnly: true
                    text: fileGrid.filterPersistent ? qsTr("Persistent") : qsTr("Temporary")
                    tip: fileGrid.filterPersistent ? qsTr("Filter is persistent (pinned across folders). Click to make temporary.") : qsTr("Filter is temporary (clears on crossing folders). Click to pin.")
                    focusPolicy: Qt.NoFocus
                    implicitHeight: Theme.controlHeight - Theme.gapSm
                    implicitWidth: implicitHeight
                    selected: fileGrid.filterPersistent
                    onClicked: fileGrid.toggleFilterPersistence()
                }
                UiButton {
                    id: filterClearButton
                    objectName: "gridFilterClearButton"
                    visible: fileGrid.hasFilter || filterInput.text.length > 0
                    iconName: "close"
                    iconOnly: true
                    text: qsTr("Clear filter")
                    tip: qsTr("Clear filter (Esc)")
                    focusPolicy: Qt.NoFocus
                    implicitHeight: Theme.controlHeight - Theme.gapSm
                    implicitWidth: implicitHeight
                    onClicked: panel.clearFilter()
                }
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
    // META-ROLES: the photos on screen get their date, size and rating read in the background. At most ten requests a second
    // while the view moves, and the last one is for where it stopped. No delegate asks.
    Timer {
        id: metadataRequest
        interval: 100
        onTriggered: {
            if (!panel.visible || !grid.count || grid.cellHeight <= 0) return
            const top = Math.max(0, grid.contentY - grid.originY)
            fileGrid.requestMetadata(Math.floor(top / grid.cellHeight) * panel.columns,
                                     Math.ceil((top + grid.height) / grid.cellHeight) * panel.columns - 1)
        }
    }
    Connections {
        target: grid
        function onContentYChanged() { panel.wantMetadata() }
        function onCountChanged() { panel.wantMetadata() }
        function onHeightChanged() { panel.wantMetadata() }
        function onCellHeightChanged() { panel.wantMetadata() }
    }
    function wantMetadata() { if (!metadataRequest.running) metadataRequest.start() }
    onColumnsChanged: wantMetadata()
    GridView {
        id: grid
        objectName: "photoGridView"
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; top: truncatedBanner.visible ? truncatedBanner.bottom : header.bottom }
        anchors.leftMargin: Theme.gapMd; anchors.rightMargin: Theme.gapMd; anchors.bottomMargin: Theme.gapMd
        anchors.topMargin: truncatedBanner.visible ? Theme.gapSm : 0
        clip: true
        model: panel.awake ? fileGrid : null
        cellWidth: width / panel.columns
        // Bound rows as well as columns, including cache/partially visible rows. A very tall
        // viewport grows the cells instead of submitting hundreds of simultaneous previews.
        cellHeight: panel.detailsLayout ? Math.max(Theme.rowHeight, Math.ceil(Theme.textBody * 1.5)) + Theme.gapSm : panel.compact
                    ? (height >= 200 ? Math.floor(height / Math.max(2, Math.floor(height / Math.min(panel.currentBucketSize, cellWidth * 0.6 + 40))))
                                     : Math.max(100, height))
                    : Math.max(Math.floor(panel.currentBucketSize * 0.9), Math.min(Math.floor(panel.currentBucketSize * 1.4), cellWidth * 0.75 + 46),
                               Math.ceil(height / Math.max(1, Math.floor(panel.currentBucketSize / panel.columns) - 4)))
        cacheBuffer: cellHeight // one extra row; requests disappear with delegates and the hidden model
        boundsBehavior: Flickable.StopAtBounds
        onCountChanged: panel.restoreAfterReset() // after a reset the view announces its count once it has regenerated
        onMovementStarted: panel.settleByUser()
        keyNavigationEnabled: false
        activeFocusOnTab: true
        enabled: panel.inputEnabled
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Items in %1").replace("%1", () => displayNames.of(panel.folderPath))
        Accessible.description: qsTr("Arrow keys move. Shift extends, Ctrl+Space toggles, Ctrl+A selects all. Enter opens a folder or photo. Backspace goes up. Escape clears the selection, then returns to the photo. Ctrl+Shift+F moves to the type filters.")
        ScrollBar.vertical: UiScrollBar {
            id: gridScrollBar
            z: 1 // over the area that takes the clicks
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
            if (event.key >= 0x20 && event.key <= 0x7e && !mods && !(yields && yields(event)) && !panel.marksKey(event)) {
                event.accepted = true
                return
            }
            if (panel.keyAction(event).length) event.accepted = true
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Escape && event.isAutoRepeat) { event.accepted = true; return } // one press is one step
            // A modifier alone has not done anything yet.
            if ([Qt.Key_Control, Qt.Key_Shift, Qt.Key_Alt, Qt.Key_Meta].indexOf(event.key) < 0) panel.settleByUser()
            if ((event.modifiers & Qt.ControlModifier) && !(event.modifiers & Qt.ShiftModifier) && event.key === Qt.Key_F) {
                panel.openFilter()
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_Escape && !panel.chordPending && (panel.host.stopDownload() || panel.host.stopWaiting())) { event.accepted = true; return }
            if (event.key === Qt.Key_Escape && fileGrid.hasFilter) {
                fileGrid.clearFilter()
                viewer.culling.filter = "" // C2B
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
            if (action === "all") { panel.changeSelection(() => fileGrid.selectAll()); return }
            if (action === "invert") { panel.changeSelection(() => fileGrid.invertSelection()); return }
            if (action === "clear") { fileGrid.clearSelection(); return }
            if (action === "zoomIn") { panel.zoomIn(); return }
            if (action === "zoomOut") { panel.zoomOut(); return }
            if (action === "zoomReset") { panel.resetZoom(); return }
            if (action === "escape") { if (fileGrid.selectedCount > 1) fileGrid.clearSelection(); else panel.dismissed(); return }
            if (action === "toggle") {
                if (fileGrid.cursorRow >= 0) { fileGrid.select(fileGrid.cursorRow, panel.modeToggle); panel.cursorMoved() }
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
        // Right click: the item under the pointer, or the empty area. Left clicks belong to the area below.
        TapHandler {
            acceptedButtons: Qt.RightButton
            property string pressedPath: "" // "" for the empty area
            // The file that was pressed, as with the left button: rows can move before the release. A handler declared in a
            // Flickable belongs to its contentItem, so point.position includes the scroll offset. The scene position doesn't.
            onPressedChanged: if (pressed) {
                const at = grid.mapFromItem(null, point.scenePosition.x, point.scenePosition.y)
                pressedPath = panel.fileAt(at.x, at.y)
            }
            onTapped: point => {
                panel.settleByUser()
                const row = pressedPath.length ? fileGrid.rowOf(pressedPath) : -1
                if (pressedPath.length && row < 0) return // gone
                const at = panel.mapFromItem(null, point.scenePosition.x, point.scenePosition.y)
                panel.contextRequested(at.x, at.y, row)
            }
        }
        // One area for every left press, over the items and under the scroll bar. An item's own area would go with it when a
        // tick or the definitive order takes the item away, and the click with it.
        MouseArea {
            id: clicks
            objectName: "gridClicks"
            anchors.fill: parent // the view, not its content: it stays put while the items scroll under it
            acceptedButtons: Qt.LeftButton
            onPressed: mouse => panel.notePress(mouse.x, mouse.y)
            onReleased: mouse => panel.releaseAt(mouse.x, mouse.y, mouse.modifiers)
            onDoubleClicked: mouse => panel.doubleClick(mouse.modifiers)
            onCanceled: panel.forgetPresses() // it became a drag, a dialog opened, or the system took the touch back
        }
        Keys.onBacktabPressed: event => { panel.foldersRequested(); event.accepted = true }
        Keys.onTabPressed: event => { if (panel.tabHandler) panel.tabHandler(); event.accepted = panel.tabHandler !== null }
        delegate: ItemDelegate {
            id: cell
            required property int index
            required property string name
            readonly property string shownName: displayNames.of(name)
            required property string path
            required property string kind
            required property bool isLink
            required property bool onlineOnly // the content of this photo isn't on this computer, and only a person's wish downloads it
            required property bool isSelected
            required property bool isCursor
            required property var size
            required property var modified
            required property bool isCurrent
            required property var rating // -1 to 5; undefined until it is known, and for a photo without one
            required property var ownRating // the same, inside the photo
            readonly property bool selected: isSelected
            readonly property bool image: kind === "image"
            property bool pictureShown: false // set like the next one
            // A selected row that stood for an earlier file means what its tile shows once that is on screen. This point lies in
            // the picture also in the smallest tile with the largest text. At the tile's edge there can be nothing but the name.
            readonly property real middle: y + height * 0.4
            readonly property int ticksShown: fileGrid.ticksBehind && isSelected && pictureShown
                && middle > grid.contentY && middle < grid.contentY + grid.height ? fileGrid.ticksBehind : 0
            onTicksShownChanged: if (ticksShown) fileGrid.tileShown(path)
            property bool previewFailed: false // set by the tile's image (it lives in the tile component, absent in details mode)
            readonly property string extension: panel.fileExtension(name)
            // C2A: what the user marked shows here before it is written, and before the row's rating is read again.
            readonly property var marks: image ? (viewer.culling.revision, viewer.culling.marksOf(path)) : null
            // The row's rating may still be a sidecar's that has changed or gone since. Once it is known that none has a say, only the photo's counts.
            readonly property var rowRating: marks && marks.noneInSidecars ? ownRating : rating
            readonly property var knownRating: marks && marks.rating !== undefined && !(marks.onlyInside && rowRating !== undefined) ? marks.rating
                                              : rowRating < 0 && marks && marks.rejectionEnds ? undefined : rowRating
            readonly property string markText: panel.markText(marks)
            // 0: nothing to show. Another program's file can hold any number, and only -1 to 5 mean something.
            readonly property int stars: image && knownRating >= -1 && knownRating <= 5 ? knownRating : 0
            readonly property string ratingText: panel.starsText(stars)
            readonly property bool cut: fileClipboard.cuts > 0 && fileClipboard.isCut(path) // CLIPBOARD-FIX: it leaves with the next paste
            objectName: "photoGridCell"
            Component.onCompleted: ++panel.liveDelegateCount
            Component.onDestruction: --panel.liveDelegateCount
            width: grid.cellWidth - Theme.gapSm
            height: grid.cellHeight - Theme.gapSm
            padding: Theme.gapSm
            topPadding: panel.details ? 0 : Theme.gapSm // the list centres its line in the whole row, so that badges fit
            bottomPadding: topPadding
            focusPolicy: Qt.NoFocus
            Accessible.role: Accessible.ListItem
            Accessible.name: (kind === "folder" ? [shownName, qsTr("folder")]
                            : kind === "file" ? [shownName, extension.length ? qsTr("%1 file").arg(extension) : qsTr("file"), qsTr("not a supported photo")]
                            : [shownName, ratingText, markText, onlineOnly ? qsTr("online only") : "", isCurrent ? qsTr("current photo") : ""]).concat(isLink ? qsTr("link") : "", cut ? qsTr("cut") : "").filter(part => part.length > 0).join(", ")
            Accessible.description: kind === "folder" ? qsTr("Press Enter or double-click to open the folder.")
                                  : kind === "file" ? qsTr("Glancelot opens %1 files.").arg(viewer.photoFormats.names)
                                  : onlineOnly ? qsTr("Press Enter or double-click to download and open it.")
                                  : previewFailed ? qsTr("Preview unavailable. Press Enter or double-click to open.") : qsTr("Press Enter or double-click to open.")
            Accessible.selected: isSelected
            Accessible.focusable: true
            Accessible.focused: isCursor && grid.activeFocus
            Accessible.onPressAction: { panel.settleByUser(); panel.select(index); panel.activate() }
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: shownName + (kind === "folder" && isLink ? " " + qsTr("(link)") : "") + (kind === "file" ? " " + qsTr("(not a supported photo)") : "") + (previewFailed ? " " + qsTr("(preview unavailable)") : "") + (onlineOnly ? " " + qsTr("(online only)") : "") + (ratingText.length ? ", " + ratingText : "")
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
                    // Whether a mark of this height at the lower edge stays off the badges at the upper one.
                    function lowRowClear(markHeight) { return Theme.gapXs + panel.badgeHeight + Theme.gapXxs <= height - Theme.gapXs - markHeight }
                    Rectangle { anchors.fill: parent; color: Theme.placeholder; visible: !cell.image || thumb.status !== Image.Ready; radius: Theme.radiusSmall }
                    Image {
                        id: thumb
                        objectName: "gridThumb" + cell.index
                        anchors.fill: parent
                        asynchronous: true
                        // Only image rows have a source; the epoch term re-requests after an on-disk change,
                        // and the path term after a new order puts another row under this delegate.
                        source: cell.image && !askAgain ? (fileGrid.epoch, cell.path, fileGrid.thumbnailSource(cell.index, panel.thumbEdge)) : ""
                        sourceSize.width: panel.thumbEdge
                        sourceSize.height: panel.thumbEdge
                        fillMode: Image.PreserveAspectFit
                        visible: status === Image.Ready
                        opacity: cell.cut ? Theme.disabledOpacity : 1
                        // A photo that is only online may still have a preview from before. Without one it isn't a failure, and it
                        // is asked for once more when the content has come.
                        readonly property bool online: cell.onlineOnly
                        property bool askAgain: false
                        onOnlineChanged: if (status === Image.Error) { askAgain = true; askAgain = false }
                        onStatusChanged: { cell.previewFailed = cell.image && status === Image.Error && !online; cell.pictureShown = cell.image && status === Image.Ready }
                        Component.onDestruction: { cell.previewFailed = false; cell.pictureShown = false }
                    }
                    Label {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        width: parent.width - 12
                        visible: cell.image && !cell.onlineOnly && thumb.status !== Image.Ready && implicitHeight <= preview.height
                        text: cell.previewFailed ? qsTr("Preview unavailable") : qsTr("Loading preview…")
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: Theme.muted
                        font.pixelSize: Theme.textSmall
                    }
                    Column { // folder, generic-file and online-only glyphs: one outline family, a lighter stroke at tile size
                        objectName: "gridGlyph"
                        visible: !cell.image || (cell.onlineOnly && thumb.status !== Image.Ready)
                        opacity: cell.cut ? Theme.disabledOpacity : 1
                        anchors.centerIn: parent
                        spacing: Theme.gapXs
                        readonly property int glyph: Math.max(24, Math.min(48, Math.round(preview.height * 0.42)))
                        UiIcon { // with large text in a small tile the words alone
                            visible: !cell.onlineOnly || parent.glyph + parent.spacing + onlineWords.implicitHeight <= preview.height
                            anchors.horizontalCenter: parent.horizontalCenter
                            name: cell.kind === "folder" ? "folder" : cell.image ? "image" : "file"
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
                        Label {
                            id: onlineWords
                            textFormat: Text.PlainText
                            objectName: "gridOnlineOnly"
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Math.min(implicitWidth, preview.width - 2 * Theme.gapXs)
                            visible: cell.onlineOnly
                            text: qsTr("Online only")
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            color: Theme.muted
                            font.pixelSize: Theme.textSmall
                        }
                    }
                    // F014 badges from data the grid already has: the photo type, and a failed preview. Words, not colour
                    // alone; they sit on the left edge so the link badge (right) and the "Viewing" tag (bottom) stay clear.
                    Rectangle {
                        id: typeBadge
                        objectName: "gridTypeBadge"
                        // The name says the type too, so it goes where it would touch the link or what stands in the corner below it.
                        readonly property bool wanted: cell.image && cell.extension.length > 0 && preview.width >= 96
                            && (!cell.isLink || width + panel.linkIconWidth + 3 * Theme.gapXs <= preview.width)
                            && (!(cell.isCurrent || cell.previewFailed) || preview.lowRowClear(height))
                        visible: wanted && !ratingSlot.alone
                        anchors { left: parent.left; top: parent.top; margins: Theme.gapXs }
                        width: typeLabel.implicitWidth + 2 * Theme.gapXs
                        height: panel.badgeHeight
                        radius: Theme.radiusSmall
                        color: Theme.surface
                        border.width: Theme.borderWidth
                        border.color: Theme.border
                        Accessible.ignored: true // the extension is already in the cell's description
                        Label { textFormat: Text.PlainText; id: typeLabel; anchors.centerIn: parent; text: cell.extension; color: Theme.text; font.pixelSize: Theme.textCaption; font.weight: Font.Medium; font.letterSpacing: 0.4 }
                    }
                    Rectangle { // without its words where they have no room, and gone where the rating needs even the icon's place
                        id: errorBadge
                        objectName: "gridErrorBadge"
                        readonly property real wordy: errorIcon.width + Theme.gapXxs + errorWord.implicitWidth + 2 * Theme.gapXs
                        readonly property bool brief: cell.previewFailed && (preview.width < 96 || cell.isCurrent || wordy > preview.width - 2 * Theme.gapXs - marksSlot.taken || !ratingSlot.clears(wordy, height))
                        visible: cell.previewFailed && (!brief || ratingSlot.clears(errorIcon.width + 2 * Theme.gapXs, height))
                        anchors { left: parent.left; bottom: parent.bottom; margins: Theme.gapXs }
                        width: errorRow.implicitWidth + 2 * Theme.gapXs
                        height: panel.badgeHeight
                        radius: Theme.radiusSmall
                        color: Theme.surface
                        border.width: Theme.borderWidth
                        border.color: Theme.danger
                        RowLayout {
                            id: errorRow
                            anchors.centerIn: parent
                            spacing: Theme.gapXxs
                            UiIcon { id: errorIcon; name: "alert"; size: 12; lineWidth: 2; color: Theme.danger }
                            Label { id: errorWord; objectName: "gridErrorWord"; textFormat: Text.PlainText; text: qsTr("No preview"); visible: !errorBadge.brief; color: Theme.text; font.pixelSize: Theme.textCaption }
                        }
                    }
                    Rectangle { // link badge
                        id: linkBadge
                        objectName: "gridLinkBadge"
                        visible: cell.isLink
                        // The word goes before the file type or the rating has to: the icon says the same.
                        readonly property bool brief: preview.width < 96 || (typeBadge.wanted && typeBadge.width + panel.linkWordWidth + 3 * Theme.gapXs > preview.width)
                            || (ratingSlot.item !== null && !ratingSlot.item.fitsWith(panel.linkWordWidth))
                        anchors { right: parent.right; top: parent.top; margins: Theme.gapXs }
                        width: brief ? panel.linkIconWidth : panel.linkWordWidth
                        height: panel.badgeHeight
                        radius: Theme.radiusSmall
                        color: Theme.surface
                        border.width: Theme.borderWidth
                        border.color: Theme.border
                        RowLayout {
                            id: linkRow
                            anchors.centerIn: parent
                            spacing: Theme.gapXxs
                            UiIcon { name: "link"; size: 12; lineWidth: 2; color: Theme.text; visible: !panel.softwareDrawn || !cell.isLink || panel.inView(cell.y + cell.padding + linkBadge.y, linkBadge.height) }
                            Label { textFormat: Text.PlainText; text: linkMetrics.text; visible: !linkBadge.brief; color: Theme.text; font.pixelSize: Theme.textCaption }
                        }
                    }
                    // F014 rating, top right: beside the other badges; else under them; else in the top row without the file
                    // type, which the name says too. It never leaves the photo: with no room at all, only the tile's
                    // accessible name says it. Unrated photos, most of them, get no badge at all.
                    Loader {
                        id: ratingSlot
                        active: cell.ratingText.length > 0
                        readonly property bool alone: item !== null && item.spot === "alone"
                        // Whether a mark of this size in the bottom left corner stays off the rating, beside it or under it. Right to
                        // left both change sides, so the room beside it comes from its margin, not from its x.
                        function clears(markWidth, markHeight) {
                            if (markHeight + Theme.gapXs > preview.height) return false
                            if (cell.isLink && !preview.lowRowClear(markHeight) && 2 * Theme.gapXs + markWidth + Theme.gapXxs > preview.width - linkBadge.width) return false
                            if (!item || item.spot === "none") return true
                            return Theme.gapXs + markWidth + Theme.gapXxs <= preview.width - item.badge.width - item.badge.anchors.rightMargin
                                || item.badge.y + item.badge.height + Theme.gapXxs <= preview.height - Theme.gapXs - markHeight
                        }
                        sourceComponent: Item {
                            property alias badge: ratingBadge
                            readonly property real beside: cell.isLink ? linkBadge.width + Theme.gapXs : 0
                            readonly property real room: width - Theme.gapXs - beside // in the top row, without the file type
                            readonly property real under: typeBadge.height + Theme.gapXs + Theme.gapXxs
                            readonly property bool high: Theme.gapXs + ratingBadge.height <= height
                            readonly property bool fitsUnder: under + ratingBadge.height + marksSlot.reserved <= height && Theme.gapXs + ratingBadge.width <= width
                            function fitsWith(linkWidth) { return fitsUnder || (high && ratingBadge.width <= width - 2 * Theme.gapXs - linkWidth) }
                            readonly property string spot: high && ratingBadge.width <= room - (typeBadge.wanted ? typeBadge.width + 2 * Theme.gapXs : 0) ? "beside"
                                : fitsUnder ? "under"
                                : high && ratingBadge.width <= room ? "alone" : "none"
                            width: preview.width; height: preview.height
                            RatingBadge {
                                id: ratingBadge
                                visible: parent.spot !== "none"
                                anchors { right: parent.right; top: parent.top }
                                anchors.rightMargin: Theme.gapXs + (parent.spot === "under" ? 0 : parent.beside)
                                anchors.topMargin: parent.spot === "under" ? parent.under : Theme.gapXs
                                rating: cell.stars
                                description: cell.ratingText
                                drawn: !panel.softwareDrawn || panel.inView(cell.y + cell.padding + y, height)
                            }
                        }
                    }
                    // C2A: the pick and the colour label, bottom right. Where they would touch the rating, the tile's accessible name still
                    // says them, and so does the culling bar.
                    Loader {
                        id: marksSlot
                        active: cell.markText.length > 0
                        anchors { right: parent.right; bottom: parent.bottom; margins: Theme.gapXs }
                        readonly property real reserved: active && item ? item.height + Theme.gapXs + Theme.gapXxs : 0
                        readonly property bool shown: item !== null && item.width <= preview.width - 2 * Theme.gapXs
                            && (preview.lowRowClear(item.height) || (!cell.isLink && (!typeBadge.visible || typeBadge.width + item.width + 3 * Theme.gapXs <= preview.width)))
                            && (!ratingSlot.item || ratingSlot.item.spot === "none"
                                || ratingSlot.item.badge.y + ratingSlot.item.badge.height + Theme.gapXxs <= preview.height - Theme.gapXs - item.height)
                        readonly property real taken: shown ? item.width + Theme.gapXxs : 0 // of the bottom edge
                        visible: shown
                        sourceComponent: MarkChips { marks: cell.marks; drawn: !panel.softwareDrawn || panel.inView(cell.y + cell.padding + marksSlot.y, marksSlot.height) }
                    }
                    // The tag of the photo being viewed: the word, or an eye where the word has no room of its own.
                    Loader {
                        active: cell.isCurrent
                        id: viewingSlot
                        anchors { left: parent.left; bottom: parent.bottom; margins: Theme.gapXs; leftMargin: Theme.gapXs + past }
                        readonly property real past: errorBadge.visible ? errorBadge.width + Theme.gapXs : 0 // beside the sign that the preview failed
                        sourceComponent: Rectangle {
                            objectName: "gridViewingTag"
                            readonly property bool brief: viewingSlot.past + word.implicitWidth > preview.width - 2 * Theme.gapXs - marksSlot.taken || word.implicitHeight > preview.height - Theme.gapXs
                                || !ratingSlot.clears(viewingSlot.past + word.implicitWidth, word.implicitHeight)
                            width: brief ? eye.width + 2 * Theme.gapXxs : word.implicitWidth
                            height: brief ? eye.height + 2 * Theme.gapXxs : word.implicitHeight
                            visible: !brief || (viewingSlot.past + width <= preview.width - 2 * Theme.gapXs && ratingSlot.clears(viewingSlot.past + width, height)) // the rating stays
                            color: Theme.primary
                            radius: Theme.radiusSmall
                            Label {
                                id: word
                                objectName: "gridViewingWord"
                                textFormat: Text.PlainText
                                visible: !parent.brief
                                text: qsTr("Viewing")
                                leftPadding: Theme.gapXs + Theme.gapXxs; rightPadding: leftPadding
                                topPadding: Theme.gapXxs; bottomPadding: Theme.gapXxs
                                font.pixelSize: Theme.textCaption
                                font.weight: Font.Medium
                                color: Theme.textOnPrimary
                            }
                            UiIcon { id: eye; anchors.centerIn: parent; visible: parent.brief; name: "eye"; size: 12; lineWidth: 2; color: Theme.textOnPrimary }
                        }
                    }
                }
                Item {
                    width: parent.width
                    height: filename.height
                    Label {
                        textFormat: Text.PlainText
                        id: filename
                        anchors.left: parent.left
                        anchors.right: cutMark.left
                        anchors.rightMargin: cell.cut ? Theme.gapXs : 0
                        text: cell.shownName
                        elide: Text.ElideMiddle
                        color: Theme.text
                        font.pixelSize: Theme.textSmall
                    }
                    Loader { id: cutMark; width: active ? implicitWidth : 0; anchors.right: parent.right; anchors.verticalCenter: filename.verticalCenter; active: cell.cut; sourceComponent: cutWord }
                }
            }
            }
            Component { // a word, not only a paler picture
                id: cutWord
                Label { objectName: "gridCutMark"; textFormat: Text.PlainText; text: qsTr("Cut"); color: Theme.text; font.pixelSize: Theme.textCaption; font.weight: Font.Medium }
            }
            Component {
                id: detailsComp
                // F009 details row: name, size and modified time on one line; no thumbnail is requested in this mode.
                RowLayout {
                    spacing: Theme.gapMd
                    UiIcon { name: cell.kind === "folder" ? "folder" : cell.image ? "image" : "file"; color: cell.kind === "folder" ? Theme.text : Theme.muted }
                    Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: cell.shownName; elide: Text.ElideMiddle; color: Theme.text; font.pixelSize: Theme.textBody }
                    Loader { active: cell.cut; visible: active; sourceComponent: cutWord }
                    Loader { // C2A
                        active: cell.markText.length > 0
                        visible: active
                        sourceComponent: MarkChips { marks: cell.marks; drawn: !panel.softwareDrawn || panel.inView(cell.y, cell.height) }
                    }
                    Loader {
                        active: cell.ratingText.length > 0
                        visible: active
                        sourceComponent: RatingBadge { rating: cell.stars; description: cell.ratingText; drawn: !panel.softwareDrawn || panel.inView(cell.y, cell.height) }
                    }
                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: Math.round(84 * Theme.textScale); horizontalAlignment: Text.AlignRight
                        text: cell.kind === "folder" ? "" : panel.sizeText(cell.size)
                        color: Theme.muted; font.pixelSize: Theme.textSmall; font.features: { "tnum": 1 }
                    }
                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: visible ? Math.max(Math.round(150 * Theme.textScale), Math.ceil(dateSample.advanceWidth)) : 0; visible: panel.width >= 520 * Theme.textScale
                        text: panel.dateText(cell.modified)
                        color: Theme.muted; font.pixelSize: Theme.textSmall; font.features: { "tnum": 1 }
                    }
                }
            }
        }
    }
    // Folder states: one message and, where it helps, one action.
    // Where the lowest thing ends that a notice which can wait leaves free (B9): the message, or else the header with the filter's line.
    readonly property real stateEnd: Math.max(grid.y, gridState.visible && gridState.stateName !== "loading" ? gridState.y + gridState.height : 0)
    ColumnLayout {
        id: gridState
        objectName: "gridState"
        readonly property string stateName: panel.stateName
        visible: stateName.length > 0
        anchors.centerIn: grid
        width: Math.max(0, Math.min(420, grid.width - 2 * Theme.gapXl))
        spacing: Theme.gapSm
        UiIcon {
            Layout.alignment: Qt.AlignHCenter
            name: ({ loading: "spinner", inaccessible: "lock", nomatch: "search", marks: "spinner" })[panel.stateName] || "folder"
            size: 32
            lineWidth: 1.5 * 22 / 32
            color: Theme.muted
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            objectName: "gridStateTitle"
            readonly property string marks: viewer.culling.filterName(viewer.culling.filter) // C2B
            readonly property string noMatch: marks.length ? (fileGrid.filterPattern.length === 0 ? qsTr("No photos match “%1”").arg(marks)
                                                                                                 : panel.host.fillText(qsTr("No photos match “%1” and “%2”"), [marks, fileGrid.filterPattern]))
                : fileGrid.filterPattern.length === 0
                ? ({ folder: qsTr("No folders here"), image: qsTr("No photos here"), file: qsTr("No other files here") })[fileGrid.kindFilter] || ""
                : (({ folder: qsTr("No folders match “%1”"), image: qsTr("No photos match “%1”"), file: qsTr("No other files match “%1”") })[fileGrid.kindFilter]
                   || qsTr("Nothing matches “%1”")).arg(fileGrid.filterPattern)
            maximumLineCount: 3
            elide: Text.ElideRight
            text: ({ loading: qsTr("Loading folder…"), nomatch: noMatch, marks: qsTr("Reading the marks…"), inaccessible: qsTr("Can't open this folder"), empty: fileGrid.hiddenOnly ? qsTr("Nothing to show") : qsTr("This folder is empty"),
                     none: qsTr("No folder open") })[panel.stateName] || ""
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
            text: ({ nomatch: qsTr("Clear the filter to see everything in this folder."), marks: qsTr("Photos show here as soon as it is known that they match."), inaccessible: qsTr("It may have moved, or you may not have permission to read it."),
                     empty: fileGrid.hiddenOnly ? qsTr("It has only hidden files and folders, which you can show in Settings, under Browsing.")
                                                : qsTr("It has no files or folders. Go up a level or choose another folder."),
                     none: qsTr("Open a photo or choose a folder to browse.") })[panel.stateName] || ""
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
                objectName: "gridStateClearFilter"
                visible: panel.stateName === "nomatch" || panel.stateName === "marks"
                variant: "outline"
                text: qsTr("Clear filter")
                onClicked: panel.clearFilter()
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
        Accessible.name: panel.searchQuery.length > 0 ? panel.host.fillText(qsTr("Search: %1, %2"), [panel.searchQuery, searchCountText.text]) : ""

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
                      ? qsTr("%1 of %2").arg(fileGrid.matchIndex(panel.searchQuery, fileGrid.cursorRow).toLocaleString(Qt.locale(), "f", 0)).arg(fileGrid.matchCount(panel.searchQuery).toLocaleString(Qt.locale(), "f", 0))
                      : qsTr("No matches")
                color: fileGrid.matchCount(panel.searchQuery) > 0 ? Theme.muted : Theme.danger
                font.pixelSize: Theme.textSmall
                font.features: { "tnum": 1 }
            }
        }
    }

    // Over the view, so that it sees every press first. It takes none.
    Item {
        x: grid.x; y: grid.y; width: grid.width; height: grid.height
        PointHandler {
            id: presses
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onActiveChanged: if (active) panel.beginPress(point.device.type === PointerDevice.TouchScreen)
        }
    }
    // Over everything in the window, menus and dialogs too, so that it counts every press. It takes none.
    Item {
        parent: panel.Window.contentItem
        anchors.fill: parent
        z: 2000000 // Qt's layer for popups has 1000001
        visible: panel.visible
        PointHandler {
            acceptedButtons: Qt.AllButtons
            onActiveChanged: if (active) ++panel.pressCount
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

    // C2B. On the canvas alone there is no button to stand by, so it opens in the middle of the window.
    function openMarkFilter(button) {
        if (!host || host.modalOpen) return
        if (button) { markFilterMenu.popup(button, 0, button.height + Theme.gapXs); return }
        markFilterMenu.popup(host.contentItem, Math.max(0, (host.contentItem.width - markFilterMenu.width) / 2), Theme.barHeight)
    }
    MarkFilterMenu { id: markFilterMenu; host: panel.host }

    // The window, for the commands below that ask which pane owns keys. Declared here so the block stays one unit.
    property var host: null
    Connections {
        target: viewer
        function onViewCommand(id) {
            if (id === "explicit-navigation") panel.enteredFolder = "" // enterFolder sets its own after this
            if (id === "filter") {
                panel.openFilter()
            }
            else if (id === "filter-marks") panel.openMarkFilter(!panel.visible ? null : marksButton.visible ? marksButton : marksName.visible ? marksName : openFilterBtn)
            // F009
            else if (id === "view-details") panel.details = !panel.details
            // INPUT-02. A selection made from a menu or key is as explicit as one made with a click: it settles an arriving
            // listing's placement first (A1), as the Clear and Invert buttons do.
            else if (id === "grid-open") panel.activate()
            else if (id === "grid-up") panel.goUp()
            else if (id === "grid-select-all") panel.changeSelection(() => fileGrid.selectAll())
            else if (id === "select-all") { if (panel.host.paneAvailable("grid") || panel.host.gridScope) panel.changeSelection(() => fileGrid.selectAll()) }
            else if (id === "clear-selection") { if (panel.host.paneAvailable("grid") || panel.host.gridScope) { panel.settleByUser(); fileGrid.clearSelection() } }
            else if (id === "invert-selection") { if (panel.host.paneAvailable("grid") || panel.host.gridScope) panel.changeSelection(() => fileGrid.invertSelection()) }
            else if (id === "grid-zoom-in") { if (panel.host.paneAvailable("grid") || panel.host.gridScope) panel.zoomIn() }
            else if (id === "grid-zoom-out") { if (panel.host.paneAvailable("grid") || panel.host.gridScope) panel.zoomOut() }
            else if (id === "grid-zoom-reset") { if (panel.host.paneAvailable("grid") || panel.host.gridScope) panel.resetZoom() }
            // C2A. On the canvas they belong to CullingBar.
            else if (id === "next-unreviewed") { if (panel.host.gridScope) viewer.culling.findUnreviewed(panel.cursorPhoto()) }
            else if (viewer.culling.isMark(id)) { if (panel.host.gridScope) panel.markPhotos(id) }
            else if (id === "reveal-in-file-manager" || id === "copy-path" || id === "copy-file") {
                const target = panel.host.namedTarget(), none = target.paths.length === 0
                if (id === "reveal-in-file-manager" && (!none || panel.host.namingPane() !== "tree")) // with nothing there, the folder that is shown
                    viewer.revealInFileManager(!none ? target.current || target.paths[0] : panel.host.gridScope ? fileGrid.directory : "")
                else if (none) panel.host.nothingToTake()
                else if (id === "copy-path") viewer.copyFilePath(target.paths)
                else panel.host.copyFiles(target.paths, panel.host.namedSeen())
            }
        }
    }
}
