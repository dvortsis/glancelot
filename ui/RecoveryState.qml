import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// E4 (F061): what helps when the photo can't be shown. Two things lie over the photo pane: the buttons under the message of a failed
// open, and a message over a photo whose folder can't be reached any more. Main.qml says which one is due, and where.
// The photo keeps the keys. Tab reaches the buttons, and a button that goes away gives them back.
Item {
    id: recovery
    objectName: "recoveryState"
    property bool failed: false        // under the message that a photo can't be opened
    property bool lost: false          // over a photo that is still shown
    property bool folderLost: false    // the folder of the failed photo
    property bool busy: false          // the photo is being opened again
    property bool retryHelps: false
    property string skip: ""           // "next", "previous" or ""
    property bool canOpenFolder: false
    property var room: Qt.rect(0, 0, 0, 0) // the part of the pane that no bar covers
    property real messageEnd: 0               // where the message ends
    property var tipFor: (text, id) => text
    signal wanted(string command)
    signal keysLost()
    property var leave: forward => false // Tab past the last button, or back before the first. False: the window's own order goes on

    readonly property real gap: Theme.gapMd
    readonly property real actionsHeight: failed ? actions.implicitHeight * actions.scale + gap + Theme.gapXs : 0 // to keep free below the message
    readonly property var shownButtons: [retry, skipButton, folderButton, openButton, lostRetry].filter(button => button.wanted)
    function focusFirst(reason) { if (!shownButtons.length) return false; shownButtons[0].forceActiveFocus(reason); return true }
    function focusLast(reason) { if (!shownButtons.length) return false; shownButtons[shownButtons.length - 1].forceActiveFocus(reason); return true }
    // Where the lowest of it ends. What lies there has to go: what helps comes before the marks, whose keys go on.
    readonly property real end: failed ? actions.y + actions.implicitHeight * actions.scale : lost ? notice.y + notice.height * notice.scale : 0
    visible: failed || lost

    component Choice: UiButton {
        id: self
        property var host // an inline component doesn't see the ids of the file
        property real least: 0
        property bool wanted: false
        property bool hadKeys: false
        visible: wanted
        ignoreKeyRepeat: true // a held key doesn't press it
        Layout.fillWidth: true
        Layout.minimumWidth: least
        // A plain key that a command has must not take the press from the button that has the keys.
        Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter
        Keys.onTabPressed: event => event.accepted = host.shownButtons[host.shownButtons.length - 1] === self && host.leave(true)
        Keys.onBacktabPressed: event => event.accepted = host.shownButtons[0] === self && host.leave(false)
        onActiveFocusChanged: if (activeFocus) hadKeys = true; else if (visible) hadKeys = false
        onVisibleChanged: if (!visible && hadKeys) { hadKeys = false; Qt.callLater(host.keysLost) }
    }

    GridLayout {
        id: actions
        objectName: "recoveryActions"
        readonly property real beside: [retry, skipButton, folderButton, openButton].filter(button => button.wanted).reduce((sum, button) => sum + Math.max(button.implicitWidth, button.least) + columnSpacing, -columnSpacing)
        readonly property real most: Math.max(0, recovery.room.width - 2 * Theme.gapMd)
        visible: recovery.failed
        // Large text in a small window: at most half of the room, drawn smaller.
        transformOrigin: Item.Top
        scale: Math.min(1, Math.max(0.6, recovery.room.height / 2 / Math.max(1, implicitHeight)))
        columns: beside <= most ? 4 : 1
        columnSpacing: Theme.gapSm
        rowSpacing: Theme.gapSm
        width: Math.min(most, columns > 1 ? beside : Math.max(retry.implicitWidth, skipButton.implicitWidth, folderButton.implicitWidth, openButton.implicitWidth, retry.least))
        x: recovery.room.x + (recovery.room.width - width) / 2
        y: recovery.messageEnd + recovery.gap
        Choice {
            id: retry
            host: recovery
            objectName: "recoveryRetry"
            wanted: recovery.failed
            variant: recovery.retryHelps || !(skipButton.wanted || openButton.wanted) ? "primary" : "outline"
            text: recovery.busy ? qsTr("Trying again…") : qsTr("Try again")
            tip: recovery.tipFor(qsTr("Open this photo again"), "refresh")
            least: Math.min(actions.most, Math.ceil(trying.advanceWidth) + leftPadding + rightPadding + Theme.gapXs) // the others stay where they are
            TextMetrics { id: trying; font: retry.font; text: qsTr("Trying again…") }
            onClicked: if (!recovery.busy) recovery.wanted("refresh")
        }
        Choice {
            id: skipButton
            host: recovery
            objectName: "recoverySkip"
            wanted: recovery.failed && !recovery.folderLost && recovery.skip.length > 0
            variant: retry.variant === "primary" ? "outline" : "primary"
            text: recovery.skip === "previous" ? qsTr("Previous photo") : qsTr("Skip")
            tip: recovery.skip === "previous" ? recovery.tipFor(qsTr("Go to the previous photo"), "previous") : recovery.tipFor(qsTr("Go to the next photo"), "next")
            onClicked: recovery.wanted(recovery.skip)
        }
        Choice {
            id: folderButton
            host: recovery
            objectName: "recoveryFolder"
            wanted: recovery.failed && !recovery.folderLost && recovery.canOpenFolder
            variant: "outline"
            text: qsTr("Open folder")
            tip: recovery.tipFor(qsTr("Show this folder in the grid"), "view-grid")
            onClicked: recovery.wanted("view-grid")
        }
        Choice { // nothing in a folder that can't be reached helps
            id: openButton
            host: recovery
            objectName: "recoveryOpen"
            wanted: recovery.failed && recovery.folderLost
            variant: "outline"
            text: qsTr("Open a photo")
            tip: recovery.tipFor(qsTr("Open a photo"), "open")
            onClicked: recovery.wanted("open")
        }
    }

    Rectangle {
        id: notice
        objectName: "lostFolderNotice"
        readonly property real most: Math.max(0, recovery.room.width - 2 * Theme.gapMd)
        readonly property real inset: recovery.room.height < 200 * Theme.textScale ? Theme.gapXs : Theme.gapLg
        readonly property bool stacked: row.beside > most - 2 * Theme.gapLg
        visible: recovery.lost
        width: Math.min(most, row.beside + 2 * Theme.gapLg)
        height: row.implicitHeight + 2 * Theme.gapSm
        x: recovery.room.x + (recovery.room.width - width) / 2
        y: recovery.room.y + inset
        // Large text in a small window: the whole message, drawn smaller.
        transformOrigin: Item.Top
        scale: Math.min(1, Math.max(0.5, (recovery.room.height - 2 * inset) / Math.max(1, height)))
        radius: Theme.radiusCard
        color: Theme.surface
        border.width: Theme.borderWidth
        border.color: Theme.border
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons } // a press beside the button doesn't drag the photo
        GridLayout {
            id: row
            readonly property real textWidth: Math.min(lostText.implicitWidth, 420 * Theme.textScale)
            readonly property real beside: lostIcon.implicitWidth + textWidth + Math.max(lostRetry.implicitWidth, lostRetry.least) + 2 * columnSpacing
            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; leftMargin: Theme.gapLg; rightMargin: notice.stacked ? Theme.gapLg : Theme.gapSm }
            columns: notice.stacked ? 2 : 3
            columnSpacing: Theme.gapSm
            rowSpacing: Theme.gapSm
            UiIcon { id: lostIcon; name: "alert"; color: Theme.danger; Layout.alignment: Qt.AlignVCenter }
            Label {
                id: lostText
                objectName: "lostFolderText"
                textFormat: Text.PlainText
                text: qsTr("This folder can't be reached. Check that its drive or network share is connected.")
                color: Theme.text
                font.pixelSize: Theme.textSmall
                wrapMode: Text.Wrap
                Layout.fillWidth: true
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            Choice {
                id: lostRetry
                host: recovery
                objectName: "lostFolderRetry"
                wanted: recovery.lost
                variant: "outline"
                text: asked.running ? qsTr("Trying again…") : qsTr("Try again")
                tip: recovery.tipFor(qsTr("Look for the folder again"), "refresh")
                Layout.columnSpan: notice.stacked ? 2 : 1
                Layout.fillWidth: false
                Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                least: Math.min(notice.most - 2 * Theme.gapLg, retry.least)
                onClicked: if (!asked.running) { asked.restart(); recovery.wanted("refresh") }
                Timer { id: asked; interval: 1500 } // the message goes as soon as the folder answers
            }
        }
    }
}
