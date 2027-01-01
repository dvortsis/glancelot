import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// C2A: closing the window while marks are still being written. Usually they are done before anyone notices, so the window waits a
// moment without a word. Only on a slow drive does it say what it waits for, and for how many photos. It closes by itself; a mark that
// couldn't be saved keeps it open, so that the notice can be read. When the drive doesn't answer, closing once more is enough. While the
// system ends the session, nothing is asked, because the controller holds that up itself. Only when the drive doesn't answer does the
// window ask then too: the person may have told the system to stay, and wants to close only this app.
Item {
    id: flow
    required property var host
    property int shownAs: Window.Windowed // how the window was shown before it was minimized
    property bool waiting: false
    property bool closeAnyway: false
    property bool wentWrong: false
    readonly property bool modal: dialog.visible
    signal closed()

    function mayClose() {
        if (closeAnyway || !viewer.culling.saving) return true
        if (dialog.visible && viewer.culling.stalled) { stopWaiting(); dialog.close(); return true }
        if (!waiting) { wentWrong = false; waiting = true; patience.restart() }
        return false
    }
    function stopWaiting() { waiting = false; patience.stop() }
    Connections {
        target: viewer.culling
        function onNotice(text, alert) { if (alert) flow.wentWrong = true }
        function onTold() { flow.wentWrong = true }
        function onSavingChanged() {
            if (viewer.culling.saving || !flow.waiting) return
            flow.stopWaiting()
            dialog.close()
            if (!flow.wentWrong) flow.host.close()
        }
        function onStalledChanged() {
            if (!viewer.culling.stalled) return
            if (dialog.opened) body.Accessible.announce(dialog.message); else if (flow.waiting && !patience.running) flow.ask()
        }
    }
    function ask() {
        if (viewer.culling.sessionEnding && !viewer.culling.stalled) return
        if (host.visibility === Window.Minimized) host.visibility = shownAs // so that it can be seen
        dialog.open()
    }
    Timer {
        id: patience
        objectName: "savingMarksPatience"
        interval: 1000
        onTriggered: flow.ask()
    }
    UiDialog {
        id: dialog
        objectName: "savingMarks"
        preferredWidth: 440
        initialFocus: keepOpen
        title: qsTr("Saving your marks…")
        readonly property int photos: visible ? Math.max(1, viewer.culling.unsaved) : 1
        message: (photos === 1 ? qsTr("The marks of 1 photo aren't saved yet.") : qsTr("The marks of %1 photos aren't saved yet.").arg(photos.toLocaleString(Qt.locale(), "f", 0)))
                 + " " + (viewer.culling.stalled ? qsTr("The drive is very slow or isn't answering. If you close Glancelot now, they may be lost.")
                                                 : qsTr("Glancelot closes by itself as soon as they are. If you close it now, they may be lost."))
        onClosed: { flow.stopWaiting(); flow.closed() }
        contentItem: UiDialog.Body {
            Label {
                id: body
                objectName: "savingMarksText"
                textFormat: Text.PlainText
                text: dialog.message
                color: Theme.text
                font.pixelSize: Theme.textSmall
                wrapMode: Text.Wrap
                lineHeight: 1.4
                Layout.fillWidth: true
            }
        }
        actions: [
            UiButton {
                id: keepOpen
                objectName: "savingMarksKeepOpen"
                variant: "outline"
                text: qsTr("Keep Glancelot open")
                onClicked: dialog.close()
            },
            UiButton {
                objectName: "savingMarksCloseAnyway"
                variant: viewer.culling.stalled ? "primary" : "outline" // until then, waiting is the better answer
                text: qsTr("Close anyway")
                Layout.maximumWidth: implicitWidth
                onClicked: { flow.stopWaiting(); flow.closeAnyway = true; flow.host.close(); flow.closeAnyway = false }
            }
        ]
    }
}
