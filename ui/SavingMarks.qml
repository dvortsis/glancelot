import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// C2A: closing the window while marks are still being written. Usually they are done before anyone notices, so the window waits a
// moment without a word. Only on a slow drive does it say what it waits for, and for how many photos. It closes by itself; a mark that
// couldn't be saved keeps it open, so that the notice can be read. When the drive doesn't answer, closing once more is enough. It is the
// same after the system asked to end the session.
Item {
    id: flow
    required property var host
    property int shownAs: Window.Windowed // how the window was shown before it was minimized
    property bool waiting: false
    property bool closeAnyway: false
    property bool wentWrong: false
    property int lostId: 0 // the first notice about lost marks while it waits
    readonly property bool modal: dialog.visible
    readonly property string message: dialog.message
    property real askedUnseen: 0 // D3: when it was first said in the message of the graphics card
    signal closed()
    signal leftToRead() // the marks are done, and a notice keeps the window open

    // D3: the warning can't have been read yet. This stays true for a second only, so that closing again also works once the card is back.
    function saidJustNow() { return askedUnseen > 0 && Math.abs(Date.now() - askedUnseen) < 1000 }
    function mayClose() {
        if (!viewer.culling.saving) return true
        if (dialog.visible && (closeAnyway || (viewer.culling.stalled && !saidJustNow()))) { stopWaiting(); dialog.close(); return true }
        if (!waiting) { wentWrong = false; lostId = 0; waiting = true; patience.restart() }
        return false
    }
    // D3: nothing can be drawn in the window, so UnseenClosing.qml says the question elsewhere, at once. Closing again is the answer,
    // but not by a key that is held or pressed twice.
    function mayCloseUnseen() {
        if (askedUnseen > 0 && !saidJustNow()) { stopWaiting(); dialog.close(); return true }
        if (askedUnseen === 0) askedUnseen = Date.now()
        if (!dialog.visible) { patience.stop(); patience.triggered() }
        return false
    }
    function stopWaiting() { waiting = false; askedUnseen = 0; patience.stop() }
    Connections {
        target: viewer.culling
        function onNotice(text, alert) { if (alert) flow.wentWrong = true }
        function onTold(id, text, about) {
            if (about !== "lost") flow.wentWrong = true
            else if (flow.lostId === 0) flow.lostId = id
        }
        function onSavingChanged() {
            if (viewer.culling.saving || !flow.waiting) return
            flow.stopWaiting()
            dialog.close()
            // A notice has to be read first. One about marks that were saved after all has gone by now.
            if (!flow.wentWrong && !(flow.lostId > 0 && viewer.culling.stillLost(flow.lostId))) flow.host.close(); else flow.leftToRead()
        }
        function onStalledChanged() { if (dialog.opened && viewer.culling.stalled) body.Accessible.announce(dialog.message) }
    }
    Timer {
        id: patience
        objectName: "savingMarksPatience"
        interval: 1000
        onTriggered: {
            if (flow.host.visibility === Window.Minimized) flow.host.visibility = flow.shownAs // so that it can be seen
            viewer.culling.keepUnsaved()
            dialog.open()
        }
    }
    UiDialog {
        id: dialog
        objectName: "savingMarks"
        preferredWidth: 440
        initialFocus: keepOpen
        title: qsTr("Saving your marks…")
        readonly property bool kept: viewer.culling.unsavedKept // MARKS-AT-FORCED-EXIT
        readonly property int photos: visible ? Math.max(1, viewer.culling.unsaved) : 1
        message: (photos === 1 ? qsTr("The marks of 1 photo aren't saved yet.") : qsTr("The marks of %1 photos aren't saved yet.").arg(photos.toLocaleString(Qt.locale(), "f", 0)))
                 + " " + (viewer.culling.stalled ? (kept ? qsTr("The drive is very slow or isn't answering. If you close Glancelot now, it offers to save them at the next start.")
                                                         : qsTr("The drive is very slow or isn't answering. If you close Glancelot now, they may be lost."))
                                                 : kept ? qsTr("Glancelot closes by itself as soon as they are. If you close it now, it offers to save them at the next start.")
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
