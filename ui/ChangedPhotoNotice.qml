import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// FAILED-OPEN-CLEAR: over a picture whose file changed on disk into something that can't be read. The picture stays usable
// below, so this takes no pointer input and no focus, and it stays until the photo can be read again or another one opens.
// The same place says that a photo is incomplete, as calmly as that is meant.
// With large text in a small window it grows to the room there is; only then does the rest scroll, by wheel, drag or keys.
// Tab reaches it only then, and Tab or Escape leaves it.
Rectangle {
    id: notice
    objectName: "changedPhotoNotice"
    property string text: ""
    property bool calm: false // INCOMPLETE-PHOTO: something to know about the photo, and not a failure
    property real availableWidth: 0
    property real availableHeight: 0
    readonly property bool overflows: row.implicitHeight > scroller.height + 0.5
    property bool ownTabOrder: false // the Both view has its own Tab order; elsewhere Tab and Shift+Tab follow the window's
    signal keyboardLeft(bool forward) // the keyboard leaves the text: on to the next stop, or back to the photo
    function focusText(reason) { if (!visible || !overflows) return false; scroller.forceActiveFocus(reason); return true }
    onVisibleChanged: if (!visible) { scroller.contentY = 0; if (scroller.activeFocus) keyboardLeft(false) }
    onOverflowsChanged: if (!overflows) scroller.contentY = 0
    onTextChanged: scroller.contentY = 0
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
        anchors { fill: parent; leftMargin: Theme.gapLg; rightMargin: Theme.gapXxs; topMargin: notice.verticalPadding; bottomMargin: notice.verticalPadding }
        contentWidth: width
        contentHeight: row.implicitHeight
        clip: true
        interactive: notice.overflows
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: notice.overflows
        ScrollBar.vertical: UiScrollBar { objectName: "changedPhotoScrollBar"; policy: notice.overflows ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff } // in the text's right margin
        function scrollBy(step) { contentY = Math.max(0, Math.min(contentHeight - height, contentY + step)) }
        Keys.onShortcutOverride: event => event.accepted = notice.overflows && (event.key === Qt.Key_Up || event.key === Qt.Key_Down) || event.key === Qt.Key_Escape
        Keys.onEscapePressed: notice.keyboardLeft(false)
        Keys.onTabPressed: event => { event.accepted = notice.ownTabOrder; if (event.accepted) notice.keyboardLeft(true) }
        Keys.onBacktabPressed: event => { event.accepted = notice.ownTabOrder; if (event.accepted) notice.keyboardLeft(false) }
        Accessible.role: Accessible.StaticText
        Accessible.name: notice.text
        Accessible.focusable: notice.overflows
        Keys.onUpPressed: scrollBy(-Theme.textSmall * 2)
        Keys.onDownPressed: scrollBy(Theme.textSmall * 2)
        RowLayout {
            id: row
            width: scroller.width - (Theme.gapLg - Theme.gapXxs)
            spacing: Theme.gapSm
            UiIcon { name: notice.calm ? "info" : "alert"; color: notice.calm ? Theme.muted : Theme.danger; Layout.alignment: notice.overflows ? Qt.AlignTop : Qt.AlignVCenter }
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
