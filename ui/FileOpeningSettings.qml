import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// B8A: what happens with photos that are opened outside the app.
ColumnLayout {
    id: page
    required property var settings // the settings dialog: rowMatches()
    required property var opening  // FileOpening; null where nothing can be opened from outside
    required property var associations // FileAssociations; null where there is no file manager
    readonly property bool anyMatch: (opening !== null && newWindow.matches) || offered.matches
    readonly property string entry: associations !== null ? associations.state : ""
    spacing: Theme.gapSm
    visible: anyMatch
    Layout.fillWidth: true
    // Another window may have changed it since.
    Connections {
        target: page.settings
        function onAboutToShow() {
            if (page.opening) page.opening.refresh()
            if (page.associations) page.associations.refresh()
        }
    }
    component Problem: Label {
        textFormat: Text.PlainText
        color: Theme.danger
        font.pixelSize: Theme.textSmall
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Accessible.role: Accessible.AlertMessage
    }
    UiSwitch {
        id: offered
        objectName: "offerInFileManager"
        Layout.fillWidth: true
        readonly property bool windows: Qt.platform.os === "windows"
        text: windows ? qsTr("Offer Glancelot in Explorer") : qsTr("Offer Glancelot in the file manager")
        description: windows ? qsTr("Adds Glancelot to “Open with” for photos and to the menu of folders. Your default apps stay as they are.")
                             : qsTr("Adds Glancelot to the apps that your file manager offers for photos. For a type without a default app, your system may then open photos with Glancelot.")
        readonly property bool matches: page.associations !== null && page.settings.rowMatches(text, description)
        visible: matches
        enabled: page.entry !== "" && page.entry !== "foreign" && !page.associations.busy
        modified: checked
        checked: page.associations !== null && page.associations.on
        onToggled: {
            page.associations.setOn(checked)
            checked = Qt.binding(() => page.associations !== null && page.associations.on)
        }
    }
    Label {
        objectName: "fileManagerEntryNote"
        textFormat: Text.PlainText
        visible: offered.matches && (page.entry === "outdated" || page.entry === "other" || page.entry === "foreign")
        text: page.entry === "foreign" ? qsTr("There is already an entry of this name that Glancelot didn't make, so it stays as it is.")
            : page.entry === "other" ? qsTr("The entry belongs to another copy of Glancelot now.") : qsTr("The entry is out of date, because Glancelot has moved or changed.")
        color: Theme.text
        font.pixelSize: Theme.textSmall
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    UiButton {
        objectName: "updateFileManagerEntry"
        visible: offered.matches && (page.entry === "outdated" || page.entry === "other")
        enabled: offered.enabled
        text: page.entry === "other" ? qsTr("Use this copy") : qsTr("Update entry")
        variant: "outline"
        onClicked: page.associations.setOn(true)
    }
    Problem {
        objectName: "fileManagerEntryFailed"
        visible: offered.matches && page.associations !== null && page.associations.failed
        text: qsTr("The entry couldn't be changed completely. Try again.")
    }
    UiButton {
        objectName: "chooseDefaultApps"
        visible: offered.matches && offered.windows && page.entry === "on"
        text: qsTr("Choose default apps in Windows…")
        variant: "outline"
        onClicked: page.associations.openDefaultApps()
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
    Problem {
        objectName: "openInNewWindowNotSaved"
        visible: newWindow.visible && page.opening !== null && page.opening.notSaved
        text: qsTr("This couldn't be saved, so nothing has changed. Check that the settings folder can be written to, then try again.")
    }
}
