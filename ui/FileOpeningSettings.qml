import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// B8A: what happens with photos that are opened outside the app.
ColumnLayout {
    id: page
    required property var settings // the settings dialog: rowMatches()
    required property var opening  // FileOpening; null where nothing can be opened from outside
    readonly property bool anyMatch: opening !== null && newWindow.matches
    spacing: Theme.gapSm
    visible: anyMatch
    Layout.fillWidth: true
    // Another window may have changed it since.
    Connections {
        target: page.settings
        function onAboutToShow() { if (page.opening) page.opening.refresh() }
    }
    UiSwitch {
        id: newWindow
        objectName: "openInNewWindow"
        readonly property bool matches: page.settings.rowMatches(text, description)
        Layout.fillWidth: true
        text: qsTr("Open photos in a new window")
        description: qsTr("When this is off, a photo that you open in your file manager appears in the Glancelot window that you used last.")
        visible: matches
        modified: checked
        checked: page.opening !== null && page.opening.newWindow
        onToggled: {
            page.opening.newWindow = checked
            checked = Qt.binding(() => page.opening !== null && page.opening.newWindow) // a click ends the binding, and a change that can't be saved goes back
        }
    }
    Label {
        objectName: "openInNewWindowNotSaved"
        textFormat: Text.PlainText
        visible: newWindow.visible && page.opening !== null && page.opening.notSaved
        text: qsTr("This couldn't be saved, so nothing has changed. Check that the settings folder can be written to, then try again.")
        color: Theme.danger
        font.pixelSize: Theme.textSmall
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Accessible.role: Accessible.AlertMessage
    }
}
