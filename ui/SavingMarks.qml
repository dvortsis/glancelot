import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// C2A: closing the window while marks are still being written. Usually they are done before anyone notices, so the window waits a
// moment without a word. Only on a slow drive does it say what it waits for. It closes by itself; a mark that couldn't be saved keeps
// it open, so that the notice can be read.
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
        if (!waiting) { wentWrong = false; waiting = true; patience.restart() }
        return false
    }
    function stopWaiting() { waiting = false; patience.stop() }
    Connections {
        target: viewer.culling
        function onNotice(text, alert) { if (alert) flow.wentWrong = true }
        function onSavingChanged() {
            if (viewer.culling.saving || !flow.waiting) return
            flow.stopWaiting()
            dialog.close()
            if (!flow.wentWrong) flow.host.close()
        }
    }
    Timer {
        id: patience
        objectName: "savingMarksPatience"
        interval: 500
        onTriggered: {
            if (flow.host.visibility === Window.Minimized) flow.host.visibility = flow.shownAs // so that it can be seen
            dialog.open()
        }
    }
    UiDialog {
        id: dialog
        objectName: "savingMarks"
        preferredWidth: 440
        initialFocus: keepOpen
        title: qsTr("Saving your marks…")
        message: qsTr("Glancelot closes by itself as soon as they are saved. If you close it now, the last ones may be missing.")
        onClosed: { flow.stopWaiting(); flow.closed() }
        contentItem: UiDialog.Body {
            Label {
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
                variant: "primary"
                text: qsTr("Close anyway")
                Layout.maximumWidth: implicitWidth
                onClicked: { flow.closeAnyway = true; flow.host.close(); flow.closeAnyway = false }
            }
        ]
    }
}
