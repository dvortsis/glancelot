import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// FAILED-OPEN-CLEAR: over a picture whose file changed on disk into something that can't be read. The picture stays usable
// below, so this takes no pointer input and no focus, and it stays until the photo can be read again or another one opens.
Rectangle {
    id: notice
    objectName: "changedPhotoNotice"
    property string text: ""
    property real availableWidth: 0
    width: Math.max(0, Math.min(availableWidth, row.implicitWidth + 2 * Theme.gapLg))
    height: row.implicitHeight + 2 * Theme.gapSm + Theme.gapXxs
    radius: Theme.radiusCard
    color: Theme.surface
    border.width: Theme.borderWidth
    border.color: Theme.border
    RowLayout {
        id: row
        anchors.centerIn: parent
        width: Math.min(implicitWidth, notice.width - 2 * Theme.gapLg)
        spacing: Theme.gapSm
        UiIcon { name: "alert"; color: Theme.danger }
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
