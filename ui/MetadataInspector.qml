import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// META-01-FULL: all details of the photo by category, with the tags of each block folded at the end. One stop for the Tab key: the arrows
// go from line to line, Enter or Space opens a block or copies a value, Ctrl+C copies the value or, from a heading, its whole section.
// Every text from the file is plain text that the model has cut and cleaned (src/app/display_text.hpp).
FocusScope {
    id: root
    required property var details // the MetadataInspectorModel
    property bool loading: false
    property bool slow: false     // a short wait says nothing
    signal copied()
    readonly property bool narrow: width < 260 * Theme.textScale // a value goes under its name

    // The line that was last chosen and the one at the top, to find them again in the next photo.
    property string rowKey: ""
    property string topKey: ""
    property real topOffset: 0
    property bool topMissing: false // this photo doesn't have that line, so the list stands at its beginning until it is back

    onLoadingChanged: if (!loading) slow = false
    Timer { interval: 400; running: root.loading; onTriggered: root.slow = true }

    Connections {
        target: root.details
        function onAboutToRefill() {
            if (list.count === 0) return
            if (root.topMissing && list.contentY <= list.originY + 1) return // nobody moved it
            const top = list.contentY > list.originY + 1 ? list.indexAt(1, list.contentY + 1) : -1, line = list.itemAtIndex(top)
            root.topKey = line ? root.details.key(top) : ""
            root.topOffset = line ? list.contentY - line.y : 0
        }
        function onRefilled() {
            if (list.count === 0) return
            list.currentIndex = Math.max(0, root.details.rowOf(root.rowKey))
            const top = root.topKey.length > 0 ? root.details.rowOf(root.topKey) : -1
            root.topMissing = top < 0 && root.topKey.length > 0
            if (top < 0) {
                list.positionViewAtBeginning()
            } else {
                list.positionViewAtIndex(top, ListView.Beginning)
                list.contentY = Math.max(list.originY, Math.min(list.contentY + root.topOffset, list.originY + list.contentHeight - list.height))
            }
            if (root.activeFocus && list.currentItem && list.currentItem.height <= list.height) list.positionViewAtIndex(list.currentIndex, ListView.Contain)
        }
    }

    function within(top, height) { return top - list.contentY + height > 2 && top - list.contentY < list.height - 2 }
    function copy(row) {
        if (!details.copy(row)) return
        copied()
        list.Accessible.announce(qsTr("Copied!"))
    }
    function activate(row) {
        if (details.toggle(row)) { list.returnToBounds(); list.positionViewAtIndex(row, ListView.Contain) } else copy(row)
    }

    ListView {
        id: list
        objectName: "metadataDetails"
        anchors.fill: parent
        focus: true
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: false // go() decides what comes into view
        model: root.details
        ScrollBar.vertical: UiScrollBar {}
        Accessible.role: Accessible.List
        Accessible.name: qsTr("All details")

        function go(to) {
            to = Math.max(0, Math.min(count - 1, to))
            if (count === 0 || to === currentIndex) return
            const down = to > currentIndex
            root.topMissing = false
            currentIndex = to
            root.rowKey = root.details.key(to)
            positionViewAtIndex(to, currentItem && currentItem.height > height ? (down ? ListView.Beginning : ListView.End) : ListView.Contain)
        }
        function step(by) { // a line that is higher than the view is read to its end first
            const line = currentItem
            if (line && line.height > height) {
                const to = Math.max(line.y, Math.min(line.y + line.height - height, contentY + by * height * 0.8))
                if (by * (to - contentY) > 1) { contentY = to; return }
            }
            go(currentIndex + by)
        }
        readonly property int page: Math.max(1, Math.floor(height / Math.max(1, contentHeight / Math.max(1, count))) - 1)
        readonly property var ownKeys: [Qt.Key_Up, Qt.Key_Down, Qt.Key_Home, Qt.Key_End, Qt.Key_PageUp, Qt.Key_PageDown, Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space]
        // Before the window's shortcuts. Left and Right stay with them, so that the same line can be read from photo to photo.
        function takes(event) {
            return event.matches(StandardKey.Copy) || (!(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier | Qt.ShiftModifier)) && ownKeys.indexOf(event.key) >= 0)
        }
        Keys.onShortcutOverride: event => event.accepted = takes(event)
        Keys.onPressed: event => {
            if (!takes(event)) return
            event.accepted = true
            if (event.matches(StandardKey.Copy)) { if (!event.isAutoRepeat) root.copy(currentIndex); return }
            switch (event.key) {
            case Qt.Key_Up: step(-1); break
            case Qt.Key_Down: step(1); break
            case Qt.Key_Home: go(0); break
            case Qt.Key_End: go(count - 1); break
            case Qt.Key_PageUp: go(currentIndex - page); break
            case Qt.Key_PageDown: go(currentIndex + page); break
            default: if (!event.isAutoRepeat) root.activate(currentIndex)
            }
        }

        delegate: Item {
            id: row
            required property int index
            required property string kind
            required property string label
            required property string tagId
            required property string value
            required property bool open
            readonly property bool heading: kind === "section" || kind === "block"
            readonly property bool stacked: kind === "tag" || root.narrow
            readonly property bool chosen: ListView.isCurrentItem && activeFocus

            objectName: "metadataRow"
            width: ListView.view.width
            height: Math.max(Theme.rowHeight, content.implicitHeight + 2 * Theme.gapXs) + content.above
            // Qt doesn't take the stop from the line that has the keyboard, so it is taken once the keyboard has moved on. Otherwise every
            // line that was passed stays a stop.
            activeFocusOnTab: ListView.isCurrentItem || activeFocus
            onActiveFocusChanged: if (activeFocus && height <= list.height) list.positionViewAtIndex(index, ListView.Contain)
            Keys.onShortcutOverride: event => event.accepted = list.takes(event) // comes to the line alone, not to the list

            Accessible.role: kind === "section" ? Accessible.Heading : kind === "block" ? Accessible.Button : Accessible.StaticText
            Accessible.name: kind === "block" ? (open ? qsTr("%1, tags: %2, open") : qsTr("%1, tags: %2, closed")).arg(label).arg(value)
                : kind === "tag" ? label + (tagId.length ? ", " + tagId : "") + ": " + value : kind === "value" ? label + ": " + value : label
            Accessible.focusable: true
            Accessible.onPressAction: root.activate(index)

            Rectangle {
                anchors { fill: parent; topMargin: content.above }
                radius: Theme.radiusSmall
                color: hover.hovered && row.kind !== "note" ? Theme.hover : "transparent"
                border.width: row.chosen ? Theme.focusWidth : 0
                border.color: Theme.focusRing
            }
            HoverHandler { id: hover }
            MouseArea { // below the copy button, which takes its own presses
                anchors.fill: parent
                onClicked: {
                    list.currentIndex = row.index
                    root.rowKey = root.details.key(row.index)
                    row.forceActiveFocus(Qt.MouseFocusReason)
                    if (row.kind === "block") root.activate(row.index)
                }
            }
            Loader {
                id: content
                readonly property real above: row.heading && row.index > 0 ? Theme.gapMd : 0 // sets a section apart
                anchors {
                    left: parent.left; right: parent.right; leftMargin: Theme.gapSm; rightMargin: Theme.gapSm
                    verticalCenter: parent.verticalCenter; verticalCenterOffset: above / 2
                }
                sourceComponent: row.heading ? headingLine : row.kind === "note" ? noteLine : valueLine
            }
            Component {
                id: headingLine
                RowLayout {
                    spacing: Theme.gapXs
                    UiIcon {
                        visible: row.kind === "block"
                        // Qt's software renderer draws a shape that lies wholly outside of the list's clip, so an icon that has left the
                        // list isn't drawn (as in RestartReport.qml).
                        opacity: root.within(row.y + content.y + y, height) ? 1 : 0
                        name: row.open ? "chevron-down" : Qt.application.layoutDirection === Qt.RightToLeft ? "chevron-left" : "chevron-right"
                        color: Theme.muted
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: row.label
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textBody
                        font.weight: Font.DemiBold
                        color: Theme.text
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                        Accessible.ignored: true // the line says it all at once
                    }
                    Text {
                        visible: text.length > 0
                        textFormat: Text.PlainText
                        text: row.value
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textSmall
                        color: Theme.muted
                        Accessible.ignored: true
                    }
                }
            }
            Component {
                id: noteLine
                RowLayout {
                    spacing: Theme.gapSm
                    UiIcon { name: "info"; color: Theme.muted; opacity: root.within(row.y + content.y + y, height) ? 1 : 0; Layout.alignment: Qt.AlignTop }
                    Text {
                        objectName: "metadataNote"
                        textFormat: Text.PlainText
                        text: row.label
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textSmall
                        color: Theme.text
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                        Accessible.ignored: true
                    }
                }
            }
            Component {
                id: valueLine
                GridLayout {
                    id: cells
                    columns: row.stacked ? 1 : 2
                    columnSpacing: Theme.gapMd
                    rowSpacing: Theme.gapXxs
                    Text {
                        textFormat: Text.PlainText
                        text: row.kind === "tag" && row.tagId.length > 0 ? row.label + "  " + row.tagId : row.label
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textSmall
                        color: Theme.muted
                        wrapMode: Text.Wrap
                        Layout.fillWidth: row.stacked
                        Layout.preferredWidth: row.stacked ? -1 : Math.round((cells.width - Theme.gapMd) * 0.4)
                        Layout.alignment: Qt.AlignTop
                        Accessible.ignored: true
                    }
                    Text {
                        objectName: "metadataValue"
                        textFormat: Text.PlainText
                        text: row.value
                        font.family: row.kind === "tag" ? Theme.monoFamily : Theme.fontFamily
                        font.pixelSize: Theme.textSmall
                        color: Theme.text
                        wrapMode: Text.Wrap // at spaces; a single long word still breaks
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        Layout.alignment: Qt.AlignTop
                        Accessible.ignored: true
                    }
                }
            }
            // Over the end of the line, so that nothing moves under the pointer. Only for the pointer: a line that was chosen by key can be
            // read to its end, and Enter and Ctrl+C copy it.
            Loader {
                active: row.kind !== "note" && hover.hovered
                anchors { right: parent.right; top: parent.top; topMargin: content.above + Math.max(0, (Theme.rowHeight - height) / 2); rightMargin: Theme.gapXxs }
                sourceComponent: Rectangle {
                    implicitWidth: button.implicitWidth
                    implicitHeight: button.implicitHeight
                    radius: Theme.radiusSmall
                    color: Theme.surface
                    UiButton {
                        id: button
                        objectName: "metadataCopy"
                        text: qsTr("Copy")
                        tip: row.heading ? qsTr("Copy this section (Ctrl+C)") : qsTr("Copy this value (Ctrl+C)")
                        variant: "outline"
                        cornerRadius: Theme.radiusSmall
                        font.pixelSize: Theme.textSmall
                        implicitHeight: Math.max(Theme.rowHeight - Theme.gapXs, Math.round(Theme.textSmall * 1.6))
                        leftPadding: Theme.gapSm
                        rightPadding: Theme.gapSm
                        focusPolicy: Qt.NoFocus // the line itself copies by key
                        Accessible.ignored: true
                        onClicked: root.copy(row.index)
                    }
                }
            }
        }
    }

    Text {
        objectName: "metadataDetailsState"
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.gapLg }
        visible: list.count === 0 && (!root.loading || root.slow)
        textFormat: Text.PlainText
        text: root.loading ? qsTr("Reading metadata...") : qsTr("No metadata available")
        font.family: Theme.fontFamily
        font.pixelSize: Theme.textSmall
        color: Theme.muted
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }
}
