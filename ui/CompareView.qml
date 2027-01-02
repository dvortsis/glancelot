import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import Glancelot

// C3 (F026): two to four photos side by side. CompareFlow.qml loads it while photos are compared and unloads it afterwards, which
// frees the textures. What is in which pane, decoding and memory: viewer.compare (src/app/compare_controller.hpp).
// Keyboard: each pane is one stop of Tab, and the buttons inside a pane are none, because every one of them has a key (Delete, Enter).
Rectangle {
    id: view
    objectName: "compareView"
    required property var flow
    required property int most // panes of this comparison: 2 or 4
    readonly property var host: flow.host
    readonly property var session: viewer.compare
    readonly property var rows: session.candidates
    readonly property var taken: { // the panes with a photo, in order
        const found = []
        for (const row of rows) if (row.state !== "empty") found.push(row.pane)
        return found
    }
    readonly property real captionHeight: Math.max(Theme.rowHeight, Math.ceil(captionSize.height) + 2 * Theme.gapXs)
    readonly property var culling: viewer.culling
    color: Theme.background
    FontMetrics { id: captionSize; font.pixelSize: Theme.textSmall; font.family: Theme.fontFamily }

    // One photo has all of the room, two stand beside each other (in a tall window one above the other), three and four in two rows.
    function slot(place, count) {
        const gap = Theme.gapXs, w = panes.width, h = panes.height
        const columns = count > 2 || (count === 2 && w >= h) ? 2 : 1, lines = Math.ceil(Math.max(1, count) / columns)
        const cw = Math.max(0, Math.floor((w - (columns - 1) * gap) / columns)), ch = Math.max(0, Math.floor((h - (lines - 1) * gap) / lines))
        const column = place % columns, line = Math.floor(place / columns)
        return Qt.rect(host.rtl ? w - (column + 1) * cw - column * gap : column * (cw + gap), line * (ch + gap), cw, ch)
    }
    // The longest side of a pane's picture in physical pixels: what its photo is decoded for first.
    function paneEdge(count) {
        const room = slot(0, count)
        return Math.ceil(Math.max(room.width, room.height - captionHeight, 1) * Screen.devicePixelRatio)
    }
    function paneAt(pane) { return repeater.itemAt(pane) }
    function focusPane() { const pane = paneAt(session.activePane); if (pane && pane.visible) pane.forceActiveFocus(Qt.OtherFocusReason) }
    function go(direction) { // round and round
        const at = taken.indexOf(session.activePane)
        if (taken.length < 2 || at < 0) return
        session.activePane = taken[(at + direction + taken.length) % taken.length]
        focusPane()
    }

    // What the viewer says while photos are compared, such as "copied". What it said before isn't about these photos.
    property string heard: ""
    property string said: ""
    Component.onCompleted: heard = viewer.status
    Connections {
        target: viewer
        function onStateChanged() {
            if (viewer.status === view.heard) return
            view.heard = viewer.status
            view.said = viewer.status
            saidTimer.restart()
            if (view.said.length) statusLabel.Accessible.announce(view.said)
        }
    }
    Timer { id: saidTimer; interval: 5000; onTriggered: view.said = "" }
    Connections { // C2A: what a rating key did. CullingBar tells it to a screen reader
        target: view.culling
        function onMarked(text, path, count) { view.said = text; saidTimer.restart() }
    }

    Rectangle {
        id: bar
        objectName: "compareBar"
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: Theme.controlHeight + 2 * Theme.gapXs
        color: Theme.surface
        readonly property bool tight: width < 560 * Theme.textScale // icons instead of words
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true } // nothing reaches the photos below
        RowLayout {
            anchors { fill: parent; leftMargin: Theme.gapMd; rightMargin: Theme.gapMd }
            spacing: Theme.gapXs
            Label {
                id: statusLabel
                textFormat: Text.PlainText
                objectName: "compareStatus"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
                text: view.host.chordPending ? qsTr("%1, …").arg(view.host.chordFirst) : view.said.length ? view.said : view.taken.length === 1 ? qsTr("One photo left") : qsTr("Comparing %Ln photos", "", view.taken.length)
                color: view.said.length ? Theme.text : Theme.muted
                font.pixelSize: Theme.textSmall
                Accessible.role: Accessible.StaticText
            }
            UiButton { objectName: "comparePrevious"; iconName: view.host.rtl ? "chevron-right" : "chevron-left"; iconOnly: true; text: qsTr("Show the previous photo of this folder in the selected place"); tip: view.host.withShortcut(text, "compare-previous-photo"); onClicked: view.host.invoke("compare-previous-photo") }
            UiButton { objectName: "compareNext"; iconName: view.host.rtl ? "chevron-left" : "chevron-right"; iconOnly: true; text: qsTr("Show the next photo of this folder in the selected place"); tip: view.host.withShortcut(text, "compare-next-photo"); onClicked: view.host.invoke("compare-next-photo") }
            UiButton { objectName: "compareFit"; text: qsTr("Fit"); tip: view.host.withShortcut(qsTr("Fit without enlarging"), "fit"); onClicked: view.host.invoke("fit") }
            UiButton { objectName: "compareActual"; text: qsTr("100%"); tip: view.host.withShortcut(qsTr("Actual size: one image pixel per display pixel"), "actual"); Accessible.name: qsTr("Actual size"); onClicked: view.host.invoke("actual") }
            UiButton {
                objectName: "compareLink"
                iconName: "link"
                iconOnly: bar.tight
                text: qsTr("Move together")
                checkable: true
                checked: view.session.linked
                tip: view.host.withShortcut(qsTr("Zoom, move and turn all photos together"), "compare-link")
                Accessible.description: qsTr("Zoom, move and turn all photos together")
                onClicked: { checked = Qt.binding(() => view.session.linked); view.host.invoke("compare-link") }
            }
            UiButton { objectName: "compareClose"; iconName: "close"; iconOnly: bar.tight; text: qsTr("Close"); tip: qsTr("Close the comparison (Esc)"); Accessible.name: qsTr("Close the comparison"); onClicked: view.host.invoke("compare-close") }
        }
        Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: Theme.borderWidth; color: Theme.border }
    }

    Item {
        id: panes
        anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: parent.bottom }
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Photos side by side")
        Repeater {
            id: repeater
            model: view.most
            delegate: Rectangle {
                id: pane
                required property int index
                objectName: "comparePane-" + index
                readonly property var row: view.rows.length > index ? view.rows[index] : ({ state: "empty", name: "", path: "", tier: "", message: "", scaled: false, incomplete: false, opens: true })
                readonly property string condition: row.state
                readonly property int place: view.taken.indexOf(index)
                readonly property bool current: view.session.activePane === index
                readonly property rect at: place < 0 ? Qt.rect(0, 0, 0, 0) : view.slot(place, view.taken.length)
                readonly property var photo: canvasLoader.item
                // C2A. Nothing that can be marked is there without the photo's file.
                readonly property var marks: condition === "empty" || condition === "failed" ? null : (view.culling.revision, view.culling.marksOf(row.path))
                readonly property int stars: marks && marks.rating !== undefined ? marks.rating : 0
                readonly property bool raw: condition === "ready" && row.tier === "preview" // only RAW files have that tier
                readonly property bool incomplete: condition === "ready" && row.incomplete === true
                readonly property string detail: incomplete ? qsTr("Incomplete: part of its picture data is missing") : raw ? qsTr("RAW preview: shows the preview inside the file") : condition === "ready" && row.scaled === true ? qsTr("Scaled: shown with fewer pixels than the photo has") : ""
                readonly property string marksText: [view.flow.grid.starsText(stars), view.flow.grid.markText(marks)].filter(text => text.length > 0).join(", ")
                readonly property string progress: row.fetching === true ? qsTr("Downloading…") : qsTr("Loading…") // CLOUD-FILES
                readonly property string trouble: condition === "ready" ? (photo ? photo.rendererError : "") : condition === "loading" ? "" : row.message || ""
                x: at.x; y: at.y; width: at.width; height: at.height
                visible: place >= 0
                color: Theme.background
                activeFocusOnTab: true
                onActiveFocusChanged: if (activeFocus) view.session.activePane = index
                Accessible.role: Accessible.ListItem // only an item of a list can be "selected" for a screen reader
                Accessible.focusable: true
                Accessible.selectable: true
                Accessible.selected: current
                Accessible.name: view.host.fillText(qsTr("Photo %1 of %2: %3"), [place + 1, view.taken.length, displayNames.of(row.name)]) + (marksText.length ? ", " + marksText : "")
                Accessible.description: trouble.length ? trouble : condition === "loading" ? progress : detail
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) view.flow.enter(index) }
                Keys.onEnterPressed: event => { if (!event.isAutoRepeat) view.flow.enter(index) }
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) { view.host.openCompareMenu(pane, pane.width / 2, pane.height / 2); event.accepted = true }
                }

                Rectangle { // whose photo this is, above it and never over it
                    id: caption
                    anchors { left: parent.left; right: parent.right; top: parent.top }
                    height: Math.min(view.captionHeight, parent.height)
                    color: Theme.surface
                    // The marks show only if they leave the name some room beside the button.
                    readonly property real marksRoom: markRow.implicitWidth + Theme.gapSm
                    readonly property real buttonRoom: view.taken.length > 1 ? Theme.rowHeight - Theme.gapXs + Theme.gapSm : 0
                    readonly property bool marksFit: width - Theme.gapMd - Theme.gapXs - buttonRoom - marksRoom >= 32 * Theme.textScale
                    readonly property real room: (width - (markRow.visible ? marksRoom : 0)) / Theme.textScale // for the name and the two texts
                    Rectangle { anchors.fill: parent; color: pane.current ? Theme.selection : "transparent" }
                    Rectangle { // the selected photo is marked by shape too, not only by colour
                        objectName: "compareMark"
                        visible: pane.current
                        anchors { left: parent.left; leftMargin: Theme.focusWidth; verticalCenter: parent.verticalCenter }
                        width: 3; height: parent.height - 2 * Theme.gapXs - 2 * Theme.focusWidth
                        radius: 1.5
                        color: Theme.primary
                    }
                    RowLayout {
                        anchors { fill: parent; leftMargin: Theme.gapMd; rightMargin: Theme.gapXs }
                        spacing: Theme.gapSm
                        Label {
                            textFormat: Text.PlainText
                            objectName: "compareName"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: displayNames.of(pane.row.name)
                            elide: Text.ElideMiddle
                            verticalAlignment: Text.AlignVCenter
                            color: pane.current ? Theme.text : Theme.muted
                            font.pixelSize: Theme.textSmall
                            Accessible.ignored: true // the pane says it
                        }
                        Row { // as in the grid. Its implicit width doesn't depend on whether it is shown
                            id: markRow
                            objectName: "compareMarks"
                            visible: pane.marksText.length > 0 && caption.marksFit
                            spacing: Theme.gapXxs
                            RatingBadge { objectName: "compareRating"; visible: pane.stars !== 0; rating: pane.stars; description: view.flow.grid.starsText(pane.stars) }
                            MarkChips { marks: pane.marks }
                        }
                        Label {
                            textFormat: Text.PlainText
                            objectName: "compareTier"
                            visible: pane.detail.length > 0 && caption.room >= (pane.incomplete ? 180 : 260)
                            text: pane.incomplete ? qsTr("Incomplete") : pane.raw ? qsTr("RAW preview") : qsTr("Scaled")
                            color: pane.incomplete ? Theme.text : Theme.muted
                            font.pixelSize: Theme.textCaption
                            Accessible.ignored: true
                            HoverHandler { id: tierHover }
                            ToolTip.visible: tierHover.hovered
                            ToolTip.delay: 600
                            ToolTip.text: pane.incomplete ? qsTr("Part of the picture data is missing. Look for another copy of the file.") : pane.raw ? qsTr("Shows the preview inside the file. The RAW data can have more detail.") : qsTr("Shown with fewer pixels than the photo has. Zoom in for more.")
                        }
                        Label {
                            textFormat: Text.PlainText
                            objectName: "compareZoom"
                            visible: pane.condition === "ready" && caption.room >= (pane.incomplete ? 260 : 180)
                            text: qsTr("%1%").arg(Math.round((pane.photo ? pane.photo.zoom : 1) * 100))
                            color: Theme.muted
                            font.pixelSize: Theme.textCaption
                            font.features: { "tnum": 1 }
                            Accessible.ignored: true
                        }
                        UiButton {
                            objectName: "compareRemove"
                            visible: view.taken.length > 1
                            focusPolicy: Qt.NoFocus
                            iconName: "close"
                            iconOnly: true
                            cornerRadius: Theme.radiusSmall
                            Layout.preferredWidth: Theme.rowHeight - Theme.gapXs
                            Layout.preferredHeight: Theme.rowHeight - Theme.gapXs
                            text: view.host.fillText(qsTr("Remove %1 from the comparison"), [displayNames.of(pane.row.name)])
                            tip: qsTr("Remove from the comparison. The file stays. (Del)")
                            onClicked: view.flow.remove(pane.index)
                        }
                    }
                }
                Item {
                    id: stage
                    anchors { left: parent.left; right: parent.right; top: caption.bottom; bottom: parent.bottom }
                    clip: true
                    Loader { // an empty pane has no canvas, so nothing of its photo stays in video memory
                        id: canvasLoader
                        anchors.fill: parent
                        active: pane.place >= 0
                        sourceComponent: ImageCanvas {
                            objectName: "compareCanvas"
                            background: view.flow.photoCanvas.background
                            checkerboard: view.flow.photoCanvas.checkerboard
                            nearest: view.flow.photoCanvas.nearest
                            Accessible.ignored: true
                        }
                        onLoaded: view.session.attach(pane.index, item)
                    }
                    MouseArea {
                        id: pointer
                        objectName: "comparePointer"
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton | Qt.BackButton | Qt.ForwardButton
                        hoverEnabled: true
                        property real lastX: 0
                        property real lastY: 0
                        cursorShape: pressed && !(pressedButtons & Qt.RightButton) ? Qt.ClosedHandCursor : Qt.ArrowCursor
                        onPressed: mouse => {
                            if (mouse.button === Qt.BackButton) { view.host.invoke("navigate-back"); return }
                            if (mouse.button === Qt.ForwardButton) { view.host.invoke("navigate-forward"); return }
                            lastX = mouse.x; lastY = mouse.y
                            view.session.activePane = pane.index
                            pane.forceActiveFocus(Qt.MouseFocusReason)
                        }
                        onPositionChanged: mouse => {
                            if (pressed && pane.photo && !(pressedButtons & Qt.RightButton)) pane.photo.panBy(mouse.x - lastX, mouse.y - lastY)
                            lastX = mouse.x; lastY = mouse.y
                        }
                        onReleased: mouse => { if (mouse.button === Qt.RightButton) view.host.openCompareMenu(stage, mouse.x, mouse.y) }
                        onDoubleClicked: mouse => { if (mouse.button === Qt.LeftButton) view.flow.openAlone(pane.index) }
                        // The wheel zooms here. Where it goes through the folder otherwise, it would throw a photo out of the comparison.
                        onWheel: wheel => {
                            wheel.accepted = true
                            if (!pane.photo) return
                            const action = viewer.wheelModifiers[view.host.wheelModifierName(wheel.modifiers)] || "navigate"
                            const delta = wheel.angleDelta.y || wheel.angleDelta.x, pixel = wheel.pixelDelta.y || wheel.pixelDelta.x
                            if (action === "pan-horizontal" || action === "pan") { const by = view.host.wheelPan(wheel, action === "pan-horizontal"); pane.photo.panBy(by.x, by.y) }
                            else pane.photo.zoomAt(Math.pow(1.0015, pixel !== 0 ? pixel * 3 : delta), wheel.x, wheel.y)
                        }
                    }
                    Rectangle { // only when it takes a moment, so that a quick photo never flashes
                        id: loadingSign
                        objectName: "compareLoading"
                        property bool waited: false
                        anchors.centerIn: parent
                        visible: pane.condition === "loading" && waited
                        width: Math.min(stage.width, loadingRow.implicitWidth + 2 * Theme.gapMd); height: Math.min(stage.height, loadingRow.implicitHeight + 2 * Theme.gapSm)
                        radius: Theme.radiusControl
                        color: Theme.surface
                        border.width: Theme.borderWidth
                        border.color: Theme.border
                        clip: true
                        Timer { interval: 200; running: pane.condition === "loading"; onTriggered: loadingSign.waited = true; onRunningChanged: if (running) loadingSign.waited = false }
                        Row {
                            id: loadingRow
                            anchors.centerIn: parent
                            spacing: Theme.gapSm
                            UiIcon { anchors.verticalCenter: parent.verticalCenter; name: "spinner"; color: Theme.muted }
                            Label { textFormat: Text.PlainText; text: pane.progress; color: Theme.text; font.pixelSize: Theme.textSmall }
                        }
                    }
                    Rectangle { // why there is no photo, and what helps
                        objectName: "compareTrouble"
                        anchors.fill: parent
                        visible: pane.trouble.length > 0
                        color: Theme.background
                        Flickable { // large text in a small pane scrolls
                            id: troubleScroll
                            objectName: "compareTroubleScroll"
                            anchors.fill: parent
                            contentHeight: Math.max(height, troubleColumn.implicitHeight + 2 * Theme.gapSm)
                            interactive: contentHeight > height
                            boundsBehavior: Flickable.StopAtBounds
                            clip: true
                            ScrollBar.vertical: UiScrollBar {}
                            MouseArea { // a click selects the pane here too
                                id: troublePointer
                                width: troubleScroll.width; height: troubleScroll.contentHeight
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                onPressed: { view.session.activePane = pane.index; pane.forceActiveFocus(Qt.MouseFocusReason) }
                                onClicked: mouse => { if (mouse.button === Qt.RightButton) view.host.openCompareMenu(troublePointer, mouse.x, mouse.y) }
                            }
                            Column {
                                id: troubleColumn
                                width: Math.max(0, Math.min(400 * Theme.textScale, troubleScroll.width - 2 * Theme.gapLg))
                                x: (troubleScroll.width - width) / 2
                                y: (troubleScroll.contentHeight - implicitHeight) / 2
                                spacing: Theme.gapSm
                                Label {
                                    textFormat: Text.PlainText
                                    objectName: "compareTroubleText"
                                    width: parent.width
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.Wrap
                                    text: pane.trouble
                                    color: Theme.text
                                    font.pixelSize: Theme.textSmall
                                    lineHeight: 1.3
                                    Accessible.role: Accessible.AlertMessage
                                    Accessible.name: text
                                }
                                UiButton {
                                    objectName: "compareHelp"
                                    readonly property bool alone: pane.condition === "tooLarge"
                                    readonly property bool offered: pane.row.offered === true // CLOUD-FILES: nobody has asked for it yet
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    visible: pane.condition === "failed" || pane.condition === "refused" || (alone && pane.row.opens !== false)
                                    focusPolicy: Qt.NoFocus
                                    variant: "outline"
                                    text: alone ? qsTr("Open on its own") : offered ? qsTr("Download") : qsTr("Try again")
                                    tip: alone ? qsTr("Open this photo on its own (Enter)") : offered ? qsTr("Download this photo (Enter)") : qsTr("Try again (Enter)")
                                    onClicked: view.flow.enter(pane.index)
                                }
                            }
                        }
                    }
                    // D3: a photo at which the graphics card stopped. Over the area of the pointer, so that its button can be pressed.
                    LeftOutPhoto { objectName: "compareLeftOut"; view: pane.photo; place: stage; photoName: pane.row.name; tabStop: false }
                }
                Rectangle { // the selected photo: what every command acts on
                    objectName: "compareRing"
                    anchors.fill: parent
                    visible: pane.current && view.taken.length > 1
                    color: "transparent"
                    border.width: Theme.focusWidth
                    border.color: Theme.primary
                }
            }
        }
    }
    property int followed: 0
    Connections { // the keyboard goes with the selection, as after a removal, unless it is at the buttons above or in the folder tree
        target: view.session
        function onChanged() {
            if (view.session.activePane === view.followed) return
            view.followed = view.session.activePane
            if (!view.host.modalOpen && view.host.focusRegion !== "tree" && !view.host.focusWithin(bar)) Qt.callLater(view.focusPane)
        }
    }
}
