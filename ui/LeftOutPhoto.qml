import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// D3: stands where a photo would be that isn't drawn, because the graphics card stopped each time it was. It stays until the user
// tries the photo again or chooses another one. While other photos are tried first, one quiet line says that this one comes back.
Rectangle {
    id: notice
    required property var view
    required property string photoName
    readonly property bool waiting: view.visible && view.photoHeldBack // no command may act on a photo that nobody sees
    function focusButton(reason) { if (!button.visible) return false; button.forceActiveFocus(reason); return true }
    objectName: "leftOutPhoto"
    visible: view.visible && (view.photoLeftOut || view.photoWaiting)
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
            objectName: "leftOutPhotoText"
            text: notice.view.photoLeftOut ? qsTr("“%1” was left out, because the graphics card stopped each time it was shown.").arg(notice.photoName)
                : qsTr("The graphics card stopped. The photo comes back in a moment.")
            color: Theme.text
            font.pixelSize: Theme.textBody
            wrapMode: Text.Wrap
            Layout.fillWidth: true
            Layout.maximumWidth: 400 * Theme.textScale
            Accessible.role: notice.view.photoLeftOut ? Accessible.AlertMessage : Accessible.StaticText
            Accessible.name: text
        }
        UiButton {
            id: button
            objectName: "leftOutPhotoButton"
            variant: "outline"
            visible: notice.view.photoLeftOut
            onVisibleChanged: if (!visible && activeFocus) notice.view.forceActiveFocus()
            text: qsTr("Try again")
            onClicked: notice.view.tryPhotoAgain()
        }
    }
}
