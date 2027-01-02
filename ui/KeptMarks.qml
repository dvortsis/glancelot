import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// MARKS-AT-FORCED-EXIT: offers to save the marks that couldn't be written before the app had to close (src/app/kept_marks.hpp). It asks
// with a notice like any other (DeleteFlow.qml), once in each run, which never takes the keyboard by itself. Closing the notice gives
// nothing up. The command "Marks that weren't saved" asks again at any time, and only there they can be discarded.
Item {
    id: flow
    objectName: "keptMarks"
    required property var host
    required property var notices
    readonly property var culling: viewer.culling
    readonly property bool modal: dialog.visible
    property bool asked: false
    property bool damageSaid: false
    signal closed()

    function look() {
        if (!damageSaid && culling.keptDamaged.length > 0) {
            damageSaid = true
            notices.keepWaitingNotice(host.fillText(qsTr("A file with marks that weren't saved is damaged, so Glancelot can't use it. It is still in the settings folder, as “%1”."), [displayNames.of(culling.keptDamaged)]), "warning")
        }
        if (!culling.keptOffered) { notices.withdrawNotice("kept-marks"); dialog.close(); return }
        const offer = { id: "kept-marks", text: culling.keptText, kind: "info", canWait: true, button: culling.keptOne ? qsTr("Save it now") : qsTr("Save them now"),
                        spokenButton: culling.keptOne ? qsTr("Save the mark now") : qsTr("Save the marks now"),
                        chosen: () => { flow.culling.saveKept(); if (!flow.host.modalOpen) Qt.callLater(flow.host.focusContent) },
                        closed: () => flow.notices.showNotice(flow.culling.keptOne ? qsTr("Glancelot keeps this mark and asks again at the next start.") : qsTr("Glancelot keeps these marks and asks again at the next start."), "info") }
        if (asked) { notices.restateOffer(offer); return } // such as after a rename
        asked = true
        notices.offerNotice(offer)
    }
    Component.onCompleted: Qt.callLater(look) // the notices are there by then
    Connections { target: flow.culling; function onKeptChanged() { flow.look() } }
    Connections {
        target: viewer
        function onViewCommand(id) {
            if (id !== "kept-marks" || !flow.culling.keptOffered) return
            flow.notices.withdrawNotice("kept-marks") // the same question
            dialog.open()
        }
    }
    UiDialog {
        id: dialog
        objectName: "keptMarksDialog"
        preferredWidth: 440
        initialFocus: saveNow
        title: qsTr("Marks that weren't saved")
        message: flow.culling.keptText + " " + (flow.culling.keptOne ? qsTr("If you discard it, you can't get it back.") : qsTr("If you discard them, you can't get them back."))
        onClosed: flow.closed()
        contentItem: UiDialog.Body {
            Label {
                objectName: "keptMarksText"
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
                objectName: "keptMarksDiscard"
                variant: "outline"
                text: flow.culling.keptOne ? qsTr("Discard it") : qsTr("Discard them")
                onClicked: { dialog.close(); flow.culling.discardKept() }
            },
            UiButton {
                id: saveNow
                objectName: "keptMarksSave"
                variant: "primary"
                text: flow.culling.keptOne ? qsTr("Save it now") : qsTr("Save them now")
                onClicked: { dialog.close(); flow.culling.saveKept() }
            }
        ]
    }
}
