import QtQuick

// D3: closing the window while nothing can be drawn in it. Nobody can see a question there (TransferFlow, SavingMarks). So the message
// of the graphics card (src/render/graphics_message.hpp) says what closing would stop, or what it waits for, and closing asks nothing
// more: files are stopped safely, a rename or a mark is waited for, and the window closes after that. Closing again warns, and the
// time after that doesn't wait. What is waited for, or still to be read, can be read for a second first: a key that is held or pressed
// twice closes nothing. No step here needs a Timer, which can stand still while nothing is drawn.
Item {
    id: unseen
    required property var flow   // TransferFlow
    required property var trash  // DeleteFlow
    required property var marks  // SavingMarks
    required property var view   // an ImageCanvas
    required property var window
    property bool stopped: false // the files of this closing
    property bool asked: false   // it was said that closing waits for a rename, a new folder or a paste that is being checked
    property string toRead: ""   // what was said about something that is still to be read, which keeps the window open
    property bool marksProblem: false // the same for marks that couldn't be saved
    property real saidAt: 0      // when one of these three was first said
    onAskedChanged: if (asked) saidAt = Date.now()
    onToReadChanged: if (toRead.length > 0) saidAt = Date.now()
    onMarksProblemChanged: if (marksProblem) saidAt = Date.now()
    readonly property bool inTrash: !(flow.service && flow.service.active)
    readonly property bool onlyNames: inTrash && !fileOperations.busy // nothing that can be stopped
    readonly property bool listWaits: flow.needsAttention || trash.needsAttention
    readonly property string textWaits: flow.waitingText().split("\n").join(" ") // the message reads its last line to a screen reader
    readonly property bool unread: listWaits || textWaits.length > 0
    readonly property string filesSentence: {
        if (!flow.working) return toRead
        const names = flow.stillRunning(), beside = names.length > 0 ? " " + names : ""
        if (flow.closePhase === "stopping") {
            if (!flow.stopIsSlow) return qsTr("Finishing the current step first. Close again to stop waiting.") + beside
            if (onlyNames) return flow.questionText()
            return (inTrash ? qsTr("The current step isn't finished. If you close again now, check whether the last item reached the %1.").arg(trash.trashName)
                            : qsTr("The current step isn't finished. Closing again now may leave an unfinished copy in the new folder.")) + beside
        }
        if (onlyNames) return flow.closePhase === "asking" && flow.closeWhenDone ? flow.questionText() : (names + " " + qsTr("Closing waits for that.")).trim()
        if (inTrash) return qsTr("Files are still being moved to the %1. Closing stops that safely.").arg(trash.trashName)
        return flow.resultIsMove ? qsTr("Files are still being moved. Closing stops that safely.") : qsTr("Files are still being copied. Closing stops that safely.")
    }
    readonly property string marksSentence: marks.waiting && marks.modal ? marks.message
        : marksProblem ? qsTr("Some marks couldn't be saved. The message is here when this window can be shown again. Close again to leave without it.") : ""
    readonly property string sentence: filesSentence.length > 0 ? filesSentence : marksSentence
    onSentenceChanged: view.closingStops(window, sentence, flow.stopIsSlow || (marks.waiting && viewer.culling.stalled)) // a warning opens the message again
    onUnreadChanged: Qt.callLater(wasRead) // a list that opens now counts as neither waiting nor open for a moment
    function wasRead() { if (!unread) toRead = "" }
    function whatWaits() {
        return listWaits ? qsTr("Some files had a problem. The list is here when this window can be shown again. Close again to leave without it.")
            : textWaits.length > 0 ? textWaits + " " + qsTr("Close again to leave without it.")
            : qsTr("Something didn't work. What happened is here when this window can be shown again. Close again to leave without it.")
    }
    // Asked before TransferFlow, which lets the second press through by itself when its question is open or nothing runs any more.
    function tooSoon() {
        if (!(asked || toRead.length > 0 || marksProblem) || Math.abs(Date.now() - saidAt) >= 1000) return false
        say()
        return true
    }
    // The window was asked to close, and TransferFlow has a question that nobody can see. True: it was answered by closing again.
    function mayClose() {
        if (!flow.working) { // only something to read keeps it open
            if (toRead.length > 0) return true
            toRead = whatWaits()
        } else if (flow.closePhase === "stopping") flow.stopIsSlow = true
        else if (!flow.closeWhenDone) flow.stopAndClose()
        else if (asked) return true
        else asked = true // it closes by itself as soon as that is done
        say()
        return false
    }
    function mayCloseMarks() { // the same for the marks
        if (marks.mayCloseUnseen()) return true
        marksProblem = false
        say()
        return false
    }
    function say() { view.closingStops(window, sentence, true) }
    function lookBack() { // it would have closed by now
        if (flow.working || !window.visible || !view.windowIsBlind(window)) return
        toRead = unread || (!!flow.renameFlow && flow.renameFlow.endedBadly) ? whatWaits() : ""
        if (toRead.length > 0) say(); else if (!marks.waiting) window.close() // closing once more would be the answer to the question about the marks
    }
    Connections {
        target: unseen.flow
        function onClosePhaseChanged() {
            if (unseen.flow.closePhase === "stopping") { unseen.stopped = true; unseen.toRead = ""; return }
            if (unseen.flow.closePhase !== "" || !(unseen.stopped || unseen.asked)) return
            unseen.stopped = false
            unseen.asked = false
            Qt.callLater(unseen.lookBack)
        }
    }
    Connections {
        target: unseen.marks
        function onLeftToRead() { if (unseen.view.windowIsBlind(unseen.window)) { unseen.marksProblem = true; unseen.say() } }
    }
    Connections { // it can be read now
        target: unseen.window
        function onActiveChanged() { if (unseen.window.active && !unseen.view.windowIsBlind(unseen.window)) { unseen.toRead = ""; unseen.marksProblem = false } }
    }
}
