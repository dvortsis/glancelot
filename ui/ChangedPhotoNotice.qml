import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// FAILED-OPEN-CLEAR: over a picture whose file changed on disk into something that can't be read. The picture stays usable
// below, so this takes no pointer input and no focus, and it stays until the photo can be read again or another one opens.
// With large text in a small window it grows to the room there is; only then does the rest scroll, by wheel, drag or keys.
Rectangle {
    id: notice
    objectName: "changedPhotoNotice"
    property string text: ""
    property real availableWidth: 0
    property real availableHeight: 0
    readonly property bool overflows: row.implicitHeight > scroller.height + 0.5
    readonly property real verticalPadding: Theme.gapSm + Theme.gapXxs / 2
    width: Math.max(0, Math.min(availableWidth, row.implicitWidth + 2 * Theme.gapLg))
    height: Math.max(0, Math.min(availableHeight, row.implicitHeight + 2 * verticalPadding))
    radius: Theme.radiusCard
    color: Theme.surface
    border.width: scroller.activeFocus ? 2 * Theme.borderWidth : Theme.borderWidth
    border.color: scroller.activeFocus ? Theme.primary : Theme.border
    Flickable {
        id: scroller
        objectName: "changedPhotoScroller"
        anchors { fill: parent; leftMargin: Theme.gapLg; rightMargin: Theme.gapLg; topMargin: notice.verticalPadding; bottomMargin: notice.verticalPadding }
        contentWidth: width
        contentHeight: row.implicitHeight
        clip: true
        interactive: notice.overflows
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: notice.overflows
        ScrollBar.vertical: UiScrollBar { parent: notice; anchors { top: scroller.top; bottom: scroller.bottom; right: notice.right }
                                          policy: notice.overflows ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
        function scrollBy(step) { contentY = Math.max(0, Math.min(contentHeight - height, contentY + step)) }
        Keys.onShortcutOverride: event => event.accepted = notice.overflows && (event.key === Qt.Key_Up || event.key === Qt.Key_Down)
        Keys.onUpPressed: scrollBy(-Theme.textSmall * 2)
        Keys.onDownPressed: scrollBy(Theme.textSmall * 2)
        RowLayout {
            id: row
            width: scroller.width
            spacing: Theme.gapSm
            UiIcon { name: "alert"; color: Theme.danger; Layout.alignment: notice.overflows ? Qt.AlignTop : Qt.AlignVCenter }
            Label {
                textFormat: Text.PlainText
                objectName: "changedPhotoText"
                text: notice.text
                color: Theme.text
                font.pixelSize: Theme.textSmall
                wrapMode: Text.Wrap
                Layout.fillWidth: true
                Layout.maximumWidth: 520 * Theme.textScale
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }
}
