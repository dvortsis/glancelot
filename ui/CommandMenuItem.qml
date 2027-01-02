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
    // The menu's width comes from CommandMenuItem.Backdrop, which grows with the text up to the window. After that the row wraps.
    // `text` keeps the whole name for assistive technology. Put a CommandMenuItem.Rule before such a row.
    property string pattern: ""
    property string targetName: ""
    readonly property string shownTarget: displayNames.of(targetName)
    property string destination: ""
    function filled(name) { return pattern.replace(/%([12])/g, (marker, n) => n === "1" ? name : destination) } // one pass: a name may hold a marker
    property string iconName: ""
    property bool danger: false
    property bool available: true
    readonly property string keys: host ? host.keyHint(commandId) : ""
    readonly property bool allowed: host ? host.scopeAllows(commandId) : true
    objectName: "menuItem-" + commandId
    text: label.length ? label : pattern.length ? filled(shownTarget) : (host ? host.commandLabel(commandId) : commandId)
    visible: available
    enabled: allowed
    height: available ? implicitHeight : 0
    implicitHeight: available ? Math.max(Theme.controlHeight, Math.ceil(rowLabel.implicitHeight) + 2 * Theme.gapXs) : 0
    leftPadding: Theme.gapSm; rightPadding: Theme.gapSm
    indicator: null
    Accessible.name: text + (keys.length ? ", " + keys : "")
    onTriggered: if (host) host.invoke(commandId)
    component Rule: MenuSeparator { // the line between groups of rows
        padding: 0; topPadding: Theme.gapXxs; bottomPadding: Theme.gapXxs
        contentItem: Rectangle { implicitWidth: 120; implicitHeight: Theme.borderWidth; color: Theme.border }
    }
    component Back: Rectangle { // behind a menu's row. The fill is faint in every palette, so the row that the keys have chosen gets the focus ring too.
        required property var row
        property bool chosen: row.visualFocus
        objectName: "menuRowBack"
        radius: Theme.radiusSmall
        color: row.highlighted || row.hovered ? Theme.hover : "transparent"
        border.width: chosen ? Theme.focusWidth : 0
        border.color: Theme.focusRing
    }
    component Backdrop: Rectangle { // a command menu's background, which sets the menu's width: its widest row. The menu's margins keep it in the window.
        property Menu menu
        property int least: 368
        implicitWidth: {
            let widest = least
            for (let i = 0; menu && i < menu.count; ++i) { const row = menu.itemAt(i); if (row && row.available) widest = Math.max(widest, row.fullWidth + 2 * Theme.gapXs) }
            return widest
        }
        radius: Theme.radiusControl
        color: Theme.surface
        border.width: Theme.borderWidth
        border.color: Theme.border
    }
    readonly property bool shortensName: pattern.length > 0 && label.length === 0
    // The least of a name that still says which file it is: about four characters at each end.
    readonly property real leastName: Math.min(Math.ceil(wholeName.advanceWidth) + 2, 80 * Theme.textScale)
    readonly property real leastLabel: Math.ceil(around.advanceWidth) + leastName + 2
    // The width at which the row takes one line. A sentence, such as why the row is disabled, may take more.
    readonly property real fullWidth: leftPadding + rightPadding + (shortensName ? leastLabel : label.length ? Math.min(rowLabel.implicitWidth, 280 * Theme.textScale) : rowLabel.implicitWidth)
        + (rowIcon.visible ? rowIcon.implicitWidth + Theme.gapSm : 0) + (rowKeys.visible ? rowKeys.implicitWidth + Theme.gapSm : 0)
    TextMetrics { id: around; font: rowLabel.font; text: item.filled("") }
    TextMetrics { id: wholeName; font: rowLabel.font; text: item.shownTarget }
    TextMetrics {
        id: shownName
        font: rowLabel.font
        text: item.shownTarget
        elide: Text.ElideMiddle
        elideWidth: Math.max(item.leastName, rowLabel.width - Math.ceil(around.advanceWidth) - 2) // at its least, the row wraps
    }
    contentItem: RowLayout {
        spacing: Theme.gapSm
        opacity: item.enabled ? 1 : Theme.disabledOpacity
        UiIcon { id: rowIcon; visible: item.iconName.length > 0; name: item.iconName; color: item.danger ? Theme.danger : Theme.text }
        Label {
            id: rowLabel
            objectName: "menuRowLabel"
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: item.shortensName ? item.filled(shownName.elidedText || "…") : item.text
            color: item.danger ? Theme.danger : Theme.text
            font.pixelSize: Theme.textBody
            wrapMode: Text.Wrap
        }
        Label {
            id: rowKeys
            textFormat: Text.PlainText
            visible: item.keys.length > 0
            text: item.keys
            color: Theme.muted
            font.family: Theme.monoFamily
            font.pixelSize: Theme.textSmall
        }
    }
    background: Back { row: item }
}
