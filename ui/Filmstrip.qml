import QtQuick
import QtQuick.Controls
import Glancelot

// Virtualized strip for the current folder. Thumbnails are produced by the decoder worker process via
// image://thumb; delegates only exist near the viewport, so scrolling cancels work for items that left it.
Rectangle {
    id: strip
    property alias hovered: hover.hovered
    property int focusedCells: 0
    // The HUD must stay open while the pointer is over the strip or one of its cells has keyboard focus, and while photos in it are
    // chosen for a comparison: a choice that nobody sees would count for nothing. A strip that is switched off holds nothing open.
    readonly property bool keepOpen: hover.hovered || focusedCells > 0 || menuPath.length > 0 || (visible && marked.length > 0)
    // C3: the photos chosen for a comparison, with Ctrl+click or Ctrl+Space. The first one brings the open photo along.
    property var marked: []
    property string markedIn: "" // the folder
    property string menuPath: "" // the photo whose menu is open
    signal menuRequested(string path, Item cell, real x, real y)
    // On Windows the open photo's path can have other separators than the same photo's path in the strip. Set by the host.
    property var pathKey: path => String(path)
    function markOf(path, paths) { const key = pathKey(path); return paths.findIndex(one => pathKey(one) === key) }
    function isMarked(path) { return markOf(path, marked) >= 0 }
    function toggleMark(path) {
        const open = viewer.filePath, same = (a, b) => pathKey(a) === pathKey(b)
        const next = marked.length ? marked.slice() : open.length && !same(open, path) ? [open] : []
        const at = markOf(path, next)
        if (at >= 0) next.splice(at, 1); else next.push(path)
        marked = at >= 0 && next.length === 1 && same(next[0], open) ? [] : next // the open photo came along, and goes along
    }
    Connections { // another folder, or other photos in it
        target: filmstrip
        function onCountChanged() { strip.marked = [] }
    }
    Connections {
        target: viewer
        function onStateChanged() { if (strip.pathKey(viewer.directory) !== strip.pathKey(strip.markedIn)) { strip.markedIn = viewer.directory; strip.marked = [] } }
    }
    readonly property int thumbEdge: 160
    // Short windows get a smaller strip so it leaves the photo visible (set by the host layout).
    property bool compact: false
    property bool vertical: false
    function takesStep(event) { return vertical && (event.key === Qt.Key_Up || event.key === Qt.Key_Down) && !(event.modifiers & ~Qt.KeypadModifier) }
    signal itemActivated(string path)
    function centerCurrent() { if (filmstrip.currentRow >= 0) list.positionViewAtIndex(filmstrip.currentRow, ListView.Center) }
    signal stepped(int by) // Up and Down in a strip that stands at the side
    // Moves keyboard focus onto the current photo's cell (Tab from the canvas). The wheel may have scrolled it away, and then it has none.
    function focusCurrent() {
        const row = Math.max(0, filmstrip.currentRow)
        list.positionViewAtIndex(row, ListView.Contain)
        const cell = list.itemAtIndex(row)
        if (cell) cell.forceActiveFocus(Qt.TabFocusReason)
        else retryFocus.restart() // the strip was just revealed; delegates are created on the next layout pass
    }
    Item { // E6: the strip is one Tab stop, and this stands for the open photo's cell until the keys are there
        objectName: "filmstripEntry"
        activeFocusOnTab: strip.focusedCells === 0 && filmstrip.count > 0
        onActiveFocusChanged: if (activeFocus) strip.focusCurrent()
    }
    Timer {
        id: retryFocus
        interval: 80
        onTriggered: { const cell = list.itemAtIndex(Math.max(0, filmstrip.currentRow)); if (cell) cell.forceActiveFocus(Qt.TabFocusReason) }
    }
    onVisibleChanged: if (visible) Qt.callLater(centerCurrent)
    Rectangle { // edge against the canvas; surface-on-surface alone is too faint
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: Theme.borderWidth
        color: Theme.border
    }
    implicitHeight: compact ? 68 : 92
    color: Theme.surface
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Filmstrip")
    HoverHandler { id: hover }
    MouseArea { // swallow pointer input on blank strip space so it never reaches the canvas behind
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

    ListView {
        id: list
        objectName: "filmstripList"
        anchors.fill: parent
        leftMargin: Theme.gapMd // content starts on the top bar's leading edge but scrolls to the window edge
        rightMargin: Theme.gapMd
        anchors.topMargin: Theme.gapXs + Theme.gapXxs
        anchors.bottomMargin: Theme.gapXs + Theme.gapXxs
        orientation: strip.vertical ? ListView.Vertical : ListView.Horizontal
        spacing: Theme.gapXs + Theme.gapXxs
        clip: true
        // A hidden strip must not decode: with no model there are no delegates, so no thumbnail requests.
        model: strip.visible ? filmstrip : null
        cacheBuffer: 360
        boundsBehavior: Flickable.StopAtBounds
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Photos in this folder")
        Component.onCompleted: strip.centerCurrent()
        Connections {
            target: filmstrip
            enabled: strip.visible
            function onCurrentRowChanged() {
                strip.centerCurrent()
                // Keyboard focus follows the photo: arrow-key navigation must not strand the focus ring on an old cell.
                if (strip.focusedCells > 0) Qt.callLater(strip.focusCurrent)
            }
        }
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: event => {
                const delta = event.angleDelta.x !== 0 ? event.angleDelta.x : event.angleDelta.y
                list.cancelFlick()
                if(strip.vertical)list.contentY = Math.max(0,Math.min(list.contentHeight-list.height,list.contentY-delta))
                else list.contentX = Math.max(0, Math.min(list.contentWidth - list.width, list.contentX - delta))
            }
        }
        delegate: ItemDelegate {
            id: cell
            required property int index
            required property string name
            readonly property string shownName: displayNames.of(name)
            required property string path
            required property bool isCurrent
            width: strip.vertical ? list.width-2*Theme.gapMd : (strip.compact ? 68 : 84)
            // 3px of vertical room inside the list's clip keeps the outset focus ring whole.
            y: 3
            height: strip.vertical ? (strip.compact ? 68 : 84) : ListView.view.height - 6
            padding: 2
            // The way in with Tab is filmstripEntry, and Left and Right open the next photo with the focus. Only an item that Tab can reach
            // passes the key on from its own place, so the one that has the keys is such an item.
            focusPolicy: activeFocus ? Qt.StrongFocus : Qt.ClickFocus
            readonly property bool chosen: strip.isMarked(path)
            Accessible.name: shownName + (isCurrent ? qsTr(", current photo") : "") + (chosen ? qsTr(", selected to compare") : "")
            readonly property bool previewFailed: thumb.status === Image.Error
            Accessible.description: previewFailed ? qsTr("Preview unavailable. Open this photo") : qsTr("Open this photo")
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: previewFailed ? qsTr("%1 (preview unavailable)").replace("%1", () => shownName) : shownName
            onClicked: { strip.marked = []; viewer.open(path); strip.itemActivated(path) }
            Keys.onShortcutOverride: event => event.accepted = strip.takesStep(event)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Space && (event.modifiers & Qt.ControlModifier)) { if (!event.isAutoRepeat) strip.toggleMark(path); event.accepted = true }
                else if (strip.takesStep(event)) { strip.stepped(event.key === Qt.Key_Down ? 1 : -1); event.accepted = true }
                else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) { strip.menuRequested(path, cell, width / 2, height / 2); event.accepted = true }
            }
            MouseArea { // everything else goes on to the cell
                anchors.fill: parent
                z: 1
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onPressed: mouse => { mouse.accepted = mouse.button === Qt.RightButton || !!(mouse.modifiers & Qt.ControlModifier) }
                onClicked: mouse => { if (mouse.button === Qt.RightButton) strip.menuRequested(cell.path, cell, mouse.x, mouse.y); else strip.toggleMark(cell.path) }
            }
            onActiveFocusChanged: strip.focusedCells += activeFocus ? 1 : -1
            Component.onDestruction: if (activeFocus) strip.focusedCells -= 1
            Keys.onReturnPressed: clicked()
            Keys.onEnterPressed: clicked()
            background: Rectangle {
                radius: Theme.radiusControl
                color: cell.chosen ? Theme.selection : cell.hovered || cell.visualFocus ? Theme.hover : "transparent"
                // Current photo = inner primary ring; keyboard focus = outer text-colored ring (different geometry and color).
                border.width: cell.isCurrent ? Theme.focusWidth : 0
                border.color: Theme.primary
                Rectangle { // keyboard focus: a separate outset ring, so it reads even on the current photo
                    anchors.fill: parent; anchors.margins: -3
                    radius: Theme.radiusControl + 3; color: "transparent"
                    border.width: Theme.focusWidth; border.color: Theme.focusRing
                    visible: cell.visualFocus
                }
            }
            contentItem: Item {
                Rectangle { // chosen for a comparison
                    objectName: "filmstripMark"
                    z: 1
                    visible: cell.chosen
                    anchors { right: parent.right; top: parent.top; margins: Theme.gapXs }
                    width: Theme.iconSize + Theme.gapXs; height: width; radius: Theme.radiusSmall
                    color: Theme.primary
                    UiIcon { anchors.centerIn: parent; name: "check"; color: Theme.textOnPrimary }
                }
                Rectangle { // reserved space while loading, so cells never jump
                    anchors.fill: parent; anchors.margins: 2; radius: Theme.radiusSmall
                    visible: thumb.status !== Image.Ready
                    color: Theme.placeholder
                }
                Image {
                    id: thumb
                    anchors.fill: parent
                    anchors.margins: 2
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    source: filmstrip.thumbnailSource(cell.path, strip.thumbEdge, filmstrip.epoch)
                    opacity: status === Image.Ready ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Theme.durationFast; easing.type: Easing.OutCubic } }
                }
                Label {
                    textFormat: Text.PlainText
                    anchors.fill: parent
                    anchors.margins: 4
                    visible: thumb.status !== Image.Ready
                    text: thumb.status === Image.Error ? cell.shownName : ""
                    color: Theme.muted
                    font.pixelSize: Theme.textCaption
                    wrapMode: Text.WrapAnywhere
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }
}
