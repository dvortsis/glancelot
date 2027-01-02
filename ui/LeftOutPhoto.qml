import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// D3: stands where a photo would be that isn't drawn, because the graphics card stopped each time it was. It stays until the user
// tries the photo again or chooses another one. While other photos are tried first, one quiet line says that this one comes back.
Rectangle {
    id: notice
    required property var view // the ImageCanvas; null while there is none
    required property string photoName
    property Item place: view  // a parent or sibling: what the notice stands over
    property bool covered: false // the next photo is being downloaded, and that stands over this one
    property bool tabStop: true // a pane of a comparison has Enter for it instead
    property var leave: forward => false // Tab past the button, or back before it. False: the window's own order goes on
    readonly property bool waiting: !covered && !!view && view.visible && view.photoHeldBack // no command may act on a photo that nobody sees
    readonly property bool leftOut: !!view && view.photoLeftOut
    function focusButton(reason) { if (!button.visible) return false; button.forceActiveFocus(reason); return true }
    objectName: "leftOutPhoto"
    visible: !covered && !!view && view.visible && (view.photoLeftOut || view.photoWaiting)
    anchors.centerIn: place
    // Large text in a small pane: the edges give way first. Only what doesn't fit then, such as a long name, is drawn smaller.
    readonly property bool tight: !!place && (place.width < 300 * Theme.textScale || place.height < 200 * Theme.textScale)
    readonly property int edge: tight ? Theme.gapSm : Theme.gapLg
    width: place ? Math.max(0, Math.min(place.width - 2 * (tight ? Theme.gapSm : Theme.gapMd), content.implicitWidth + 2 * edge)) : 0
    height: content.implicitHeight + 2 * edge
    scale: place ? Math.min(1, Math.max(0.7, (place.height - 2 * Theme.gapXs) / Math.max(1, height))) : 1 // the button stays large enough to hit
    radius: Theme.radiusCard
    color: Theme.surface
    border.width: Theme.borderWidth
    border.color: Theme.border
    ColumnLayout {
        id: content
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: notice.edge }
        spacing: notice.tight ? Theme.gapSm : Theme.gapMd
        Label {
            textFormat: Text.PlainText
            objectName: "leftOutPhotoText"
            text: notice.leftOut ? qsTr("“%1” was left out, because the graphics card stopped each time it was shown.").arg(displayNames.of(notice.photoName))
                : qsTr("The graphics card stopped. The photo comes back in a moment.")
            color: Theme.text
            font.pixelSize: notice.tight ? Theme.textSmall : Theme.textBody
            wrapMode: Text.Wrap
            Layout.fillWidth: true
            Layout.maximumWidth: 400 * Theme.textScale
            Accessible.role: notice.leftOut ? Accessible.AlertMessage : Accessible.StaticText
            Accessible.name: text
        }
        UiButton {
            id: button
            objectName: "leftOutPhotoButton"
            variant: "outline"
            visible: notice.leftOut
            focusPolicy: notice.tabStop ? Qt.StrongFocus : Qt.NoFocus
            // A plain key that a command has must not take the press from the button that has the keys.
            Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter
            Keys.onTabPressed: event => event.accepted = notice.leave(true)
            Keys.onBacktabPressed: event => event.accepted = notice.leave(false)
            onVisibleChanged: if (!visible && activeFocus && notice.view) notice.view.forceActiveFocus()
            text: qsTr("Try again")
            onClicked: notice.view.tryPhotoAgain()
        }
    }
}
