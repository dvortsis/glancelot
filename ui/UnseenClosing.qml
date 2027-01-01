import QtQuick

// D3: closing the window while nothing can be drawn in it. Nobody can see the question of TransferFlow then. So the message of the
// graphics card (src/render/graphics_message.hpp) says what closing would stop, and closing asks nothing more: the files are stopped
// safely and the window closes after that. Closing again warns, and the time after that doesn't wait.
Item {
    id: unseen
    required property var flow   // TransferFlow
    required property var trash  // DeleteFlow
    required property var view   // an ImageCanvas
    required property var window
    property bool stopped: false // the files of this closing
    property bool problem: false // they have stopped, and a list of what went wrong keeps the window open
    readonly property bool inTrash: !(flow.service && flow.service.active)
    readonly property string sentence: {
        if (!flow.working) return problem && (flow.modal || trash.needsAttention)
            ? qsTr("Some files had a problem. The list is here when this window can be shown again. Close again to leave without it.") : ""
        if (flow.closePhase === "stopping") {
            if (!flow.stopIsSlow) return qsTr("Finishing the current step first. Close again to stop waiting.")
            return inTrash ? qsTr("The current step isn't finished. If you close again now, check whether the last item reached the %1.").arg(trash.trashName)
                           : qsTr("The current step isn't finished. Closing again now may leave an unfinished copy in the new folder.")
        }
        if (inTrash) return qsTr("Files are still being moved to the %1. Closing stops that safely.").arg(trash.trashName)
        return flow.resultIsMove ? qsTr("Files are still being moved. Closing stops that safely.") : qsTr("Files are still being copied. Closing stops that safely.")
    }
    onSentenceChanged: view.closingStops(window, sentence, flow.stopIsSlow) // a warning opens the message again
    function ask() { // the window was asked to close, and files are still being moved
        if (flow.closePhase !== "stopping") flow.stopAndClose(); else flow.stopIsSlow = true
        view.closingStops(window, sentence, true)
    }
    function lookBack() { // it would have closed by now
        if (flow.working || !window.visible || !view.windowIsBlind(window)) return
        problem = flow.modal || trash.needsAttention
        if (problem) view.closingStops(window, sentence, true); else window.close()
    }
    Connections {
        target: unseen.flow
        function onClosePhaseChanged() {
            if (unseen.flow.closePhase === "stopping") { unseen.stopped = true; unseen.problem = false; return }
            if (unseen.flow.closePhase === "" && unseen.stopped) { unseen.stopped = false; Qt.callLater(unseen.lookBack) }
        }
    }
}
