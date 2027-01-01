import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// D3: stands where a photo would be that isn't drawn, because the graphics card stopped each time it was. It stays until the user
// tries the photo again or chooses another one.
Rectangle {
    id: notice
    required property var view
    function focusButton(reason) { if (!visible) return false; button.forceActiveFocus(reason); return true }
    objectName: "leftOutPhoto"
    visible: view.visible && view.photoLeftOut
    onVisibleChanged: if (!visible && button.activeFocus) view.forceActiveFocus()
    anchors.centerIn: view
    width: Math.max(0, Math.min(view.width - 2 * Theme.gapMd, content.implicitWidth + 2 * Theme.gapLg))
    height: content.implicitHeight + 2 * Theme.gapLg
    radius: Theme.radiusCard
    color: Theme.surface
    border.width: Theme.borderWidth
    border.color: Theme.border
    ColumnLayout {
        id: content
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: Theme.gapLg }
        spacing: Theme.gapMd
        Label {
            textFormat: Text.PlainText
            text: qsTr("This photo was left out, because the graphics card stopped each time it was shown.")
            color: Theme.text
            font.pixelSize: Theme.textBody
            wrapMode: Text.Wrap
            Layout.fillWidth: true
            Layout.maximumWidth: 400 * Theme.textScale
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        UiButton {
            id: button
            objectName: "leftOutPhotoButton"
            variant: "outline"
            text: qsTr("Try again")
            onClicked: notice.view.tryPhotoAgain()
        }
    }
}
