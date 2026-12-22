import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// One context-menu row for a registered command (INPUT-02, F055): its label, its live binding and its enablement come
// from the same host predicate the shortcut uses, so a menu and the keyboard can never disagree. Rows a menu does not
// apply to (`available: false`) take no space.
MenuItem {
    id: item
    required property string commandId
    property var host: null            // the window: scopeAllows(), keyHint(), commandLabel() and invoke()
    property string label: ""          // replaces the registered label
    // A destructive row names its target: `pattern` holds %1 for `targetName` and %2 for `destination`, for example
    // "Move “%1” to the %2". Only the name is shortened to fit, in its middle, so what happens and where it goes always show.
    // `text` keeps the whole name for assistive technology. Put a CommandMenuItem.Rule before such a row.
    property string pattern: ""
    property string targetName: ""
    property string destination: ""
    function filled(name) { return pattern.replace(/%([12])/g, (marker, n) => n === "1" ? name : destination) } // one pass: a name may hold a marker
    property string iconName: ""
    property bool danger: false
    property bool available: true
    readonly property string keys: host ? host.keyHint(commandId) : ""
    readonly property bool allowed: host ? host.scopeAllows(commandId) : true
    objectName: "menuItem-" + commandId
    text: label.length ? label : pattern.length ? filled(targetName) : (host ? host.commandLabel(commandId) : commandId)
    visible: available
    enabled: allowed
    height: available ? implicitHeight : 0
    implicitHeight: available ? Theme.controlHeight : 0
    leftPadding: Theme.gapSm; rightPadding: Theme.gapSm
    indicator: null
    Accessible.name: text + (keys.length ? ", " + keys : "")
    onTriggered: if (host) host.invoke(commandId)
    component Rule: MenuSeparator { // the line between groups of rows
        padding: 0; topPadding: Theme.gapXxs; bottomPadding: Theme.gapXxs
        contentItem: Rectangle { implicitWidth: 120; implicitHeight: Theme.borderWidth; color: Theme.border }
    }
    TextMetrics { id: around; font: rowLabel.font; text: item.filled("") }
    TextMetrics {
        id: shownName
        font: rowLabel.font
        text: item.targetName
        elide: Text.ElideMiddle
        elideWidth: Math.max(0, rowLabel.width - Math.ceil(around.advanceWidth) - 1)
    }
    contentItem: RowLayout {
        spacing: Theme.gapSm
        opacity: item.enabled ? 1 : Theme.disabledOpacity
        UiIcon { visible: item.iconName.length > 0; name: item.iconName; color: item.danger ? Theme.danger : Theme.text }
        Label {
            id: rowLabel
            objectName: "menuRowLabel"
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: item.pattern.length && !item.label.length ? item.filled(shownName.elidedText || "…") : item.text
            color: item.danger ? Theme.danger : Theme.text
            font.pixelSize: Theme.textBody
            elide: Text.ElideRight
        }
        Label {
            textFormat: Text.PlainText
            visible: item.keys.length > 0
            text: item.keys
            color: Theme.muted
            font.family: Theme.monoFamily
            font.pixelSize: Theme.textSmall
        }
    }
    background: Rectangle { radius: Theme.radiusSmall; color: item.highlighted || item.hovered ? Theme.hover : "transparent" }
}
