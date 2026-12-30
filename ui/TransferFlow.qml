import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// ASSET-GROUP (F022): what stands behind Paste. CopyMoveService owns the work; this file presents one captured plan, so nothing
// that changes behind the dialog can change what is confirmed. Plain files with nothing to decide run straight through, with no
// dialog, as Paste always has. Anything else (a companion, a collision, an exclusion, a check that couldn't finish) waits for
// Copy or Move to be pressed, and a held key can't press it. This file also remembers what was cut or copied, because the
// service's clipboard list isn't readable from QML. It owns the cut, copy and paste commands (EN-07), so nothing reaches the
// service's pasteTo from the UI without going through this plan.
Item {
    id: flow
    property var host
    property var service
    property var trashFlow // DeleteFlow: closing the window waits for its batch too
    property var renameFlow // RenameFlow: and for a rename or a new folder
    // The pane paste reads its destination from.
    property var treePane
    readonly property bool modal: confirmDialog.visible || resultsDialog.visible || closeDialog.visible
    // "" | "planning" | "confirm"
    property string phase: ""
    property real planId: 0
    property bool replanning: false
    property var summary: null
    property string scope: "file"
    property bool keepBoth: true
    property var clipboardPaths: []
    property var request: null // {paths, destination, move}
    // The outcome of the batch this flow started, kept until the user closes its summary (F-008).
    property var failures: []          // [{name, path, destination, error}]: not copied or moved
    property var warnings: []          // [{name, path, destination, error}]: done, but not cleanly (a move that kept its source)
    // What was pasted, by path. Files inside a folder report too, but the counts are of these (N-4).
    property var batchItems: ({})
    property int batchTotal: 0
    property int transferredCount: 0
    // Items Cancel left unstarted report nothing, so this comes from the total, not from what reported.
    readonly property int untransferredCount: batchTotal - transferredCount
    property bool someIncomplete: false // a folder of which only part was copied or moved
    property bool awaitingBatch: false
    property bool unconfirmed: false    // copied, but nobody could confirm that it is saved
    property bool resultIsMove: false
    property bool unconfirmedAfterError: false // because the drive reported an error for that folder
    readonly property string unconfirmedText: unconfirmedAfterError
        ? qsTr("Copied, but Glancelot couldn't confirm that every file is saved, because the drive reported an error. Check the copies before you delete the originals. Free some space if the drive is full, then restart Glancelot.")
        : qsTr("Copied, but Glancelot couldn't confirm that every file is saved. Check the copies before you delete the originals.")
    readonly property var results: failures.concat(warnings)
    // How long a plan may take before anything appears, so the usual paste shows nothing at all. Only a slow share gets this far.
    property int progressDelay: 400
    readonly property bool isMove: request ? request.move : false
    readonly property bool compactHeight: host ? host.height < 480 : false
    readonly property var targets: summary ? summary.targets : []
    readonly property var rejected: summary ? summary.rejected : []
    readonly property var collisions: summary ? summary.collisions : []
    readonly property bool destinationMissing: !!(summary && summary.error)
    readonly property bool canConfirm: phase === "confirm" && !replanning && targets.length > 0 && !destinationMissing
    // The set shown above the choice: companions listed below it are named there, each with its state.
    readonly property var namedTargets: {
        const listed = {}
        for (const row of (summary && summary.companions ? summary.companions : [])) if (row.included) listed[row.path] = true
        return targets.filter(t => !listed[t.path])
    }
    // path -> the name it would take under keep-both, shown beside it before anything runs.
    readonly property var renamed: {
        const names = {}
        if (keepBoth) for (const t of targets) if (t.renamedTo && t.renamedTo.length) names[t.path] = t.renamedTo
        return names
    }
    readonly property int shownNames: compactHeight ? 3 : 5
    // What can't be recorded in the operation journal. A copy only says so. A move asks first, once per reason and session,
    // because a crash halfway could then not be looked into; Cancel has the focus.
    property string agreedMoveReason: ""
    readonly property bool needsAgreement: isMove && !!summary && summary.unrecorded === true && summary.unrecordedReason !== agreedMoveReason
    readonly property string unrecordedText: phase === "confirm" && targets.length > 0 && !destinationMissing && summary.unrecorded ? summary.unrecordedText : ""
    property real confirmedId: 0     // the plan that is running; the service offers it again when it couldn't be recorded
    property bool cutSpent: false    // that plan used up the cut
    signal flowClosed()
    signal noticeRequested(string text)

    function markCut(paths) { clipboardPaths = paths; service.markCut(paths) }
    function markCopy(paths) { clipboardPaths = paths; service.markCopy(paths) }
    function paste(destination) {
        if (!service.hasClipboardTargets || clipboardPaths.length === 0) return
        if (service.active) { noticeRequested(qsTr("Wait for the current copy or move to finish.")); return }
        summary = null
        scope = "file" // never remembered: every operation starts file-only
        keepBoth = true
        replanning = false
        request = { paths: clipboardPaths, destination: destination, move: service.clipboardMode === "cut" }
        phase = "planning"
        plan()
        progressDelayTimer.interval = progressDelay
        progressDelayTimer.restart()
    }
    // Nothing to show and nothing to choose. File-only is the default, so no companion can be carried along by this.
    function nothingToDecide(plan) { return plan.collisions.length === 0 && nothingElseToDecide(plan) }
    function nothingElseToDecide(plan) {
        return plan.targets.length > 0 && plan.rejected.length === 0
            && plan.companions.length === 0 && !plan.companionsNotListed && !plan.companionsIncomplete && !plan.error
    }
    // A copy pasted into its own folder collides only with itself, so keep both is the only useful answer: it duplicates with
    // no dialog, as a file manager's duplicate does, and files of one group share one (n). Any other collision, a companion,
    // an exclusion or a check that couldn't finish still asks (contract, November 12).
    function onlyDuplicatesHere(plan) {
        return plan.mode === "copy" && plan.collisions.length > 0 && plan.collisions.every(c => c.self) && nothingElseToDecide(plan)
    }
    // A cut pasted where it already is: nothing would change, so it isn't a failure and doesn't need a dialog.
    function alreadyHere(plan) {
        return plan.targets.length === 0 && plan.rejected.length > 0 && !plan.error && plan.rejected.every(r => r.reason === "sameFolder")
    }
    function plan() { planId = service.planTransfer(request.paths, request.destination, request.move ? 1 : 0, scope) }
    function setScope(next) {
        if (phase !== "confirm" || next === scope) return
        scope = next
        replanning = true
        plan()
    }
    function confirmPlan(unasked) { // true when nobody pressed the button: then the notice is still to be shown
        if (!canConfirm || summary.id !== planId) return
        const wasMove = isMove
        const pasted = request.paths
        const id = planId
        const reason = summary.unrecorded ? summary.unrecordedReason : ""
        const unseen = reason.length > 0 && unasked === true ? summary.unrecordedText : ""
        // Collision policies: 0 skip, 2 keep both. Overwrite arrives with the operation journal.
        if (!service.confirmTransfer(planId, keepBoth ? 2 : 0)) {
            noticeRequested(service.active ? qsTr("Wait for the current copy or move to finish.") : qsTr("That list is out of date. Paste again."))
            discardPlan() // with no dialog open (a paste that ran straight through), nothing else would let the plan go
            confirmDialog.close()
            return
        }
        planId = 0
        confirmedId = id
        if (wasMove && reason.length > 0) agreedMoveReason = reason
        failures = []
        warnings = []
        // Skip leaves out every item of an asset with a name taken here, and those are the ones the plan numbered.
        const running = {}
        let total = 0
        for (const t of targets) if (keepBoth || !t.renamedTo) { running[t.path] = true; ++total }
        batchItems = running
        batchTotal = total
        transferredCount = 0
        someIncomplete = false
        unconfirmed = false
        unconfirmedAfterError = false
        resultIsMove = wasMove
        awaitingBatch = true // the next batch to finish is this one: confirmTransfer refuses while another runs
        // A cut is spent once pasted, but only that cut: a newer Ctrl+X while this plan was checked keeps its own mark.
        cutSpent = wasMove && sameList(clipboardPaths, pasted)
        if (cutSpent) { service.clearClipboard(); clipboardPaths = [] }
        phase = ""
        confirmDialog.close()
        if (unseen.length > 0) noticeRequested(unseen)
    }
    // Nothing was copied or moved, because it couldn't be recorded. The same plan is back, and now says so.
    function offerAgain(id, plan) {
        confirmedId = 0
        awaitingBatch = false
        if (cutSpent && !service.hasClipboardTargets) markCut(request.paths) // still there to paste
        cutSpent = false
        summary = plan
        planId = id
        replanning = false
        phase = "confirm"
        if (closePhase === "stopping") { discardPlan(); return } // the window closes next
        workChanged() // takes away the question whether to stop, if it was on screen
        if (!needsAgreement) confirmPlan(true)
        else if (!closeDialog.visible) confirmDialog.open()
    }
    function discardPlan() {
        if (planId !== 0) service.planTransfer([], "", 0, "file") // withdraws the plan, and stops its lookups
        planId = 0
        phase = ""
        replanning = false
    }
    function rejectionText(reason) {
        return ({ missing: qsTr("It no longer exists."),
                  inaccessible: qsTr("It can't be read."),
                  sameFolder: qsTr("It's already in this folder."),
                  insideItself: qsTr("A folder can't be copied or moved into itself."),
                  unsupportedPath: qsTr("A name in its path or the destination ends in a dot or a space. Rename it with the app or system that made it, then try again."),
                  noFreeName: qsTr("No numbered name is free for it here.") })[reason] || qsTr("It can't be moved.")
    }
    function failureText(error, destination) {
        if (error.startsWith("NotRecorded: ")) return error.substring(13) // a whole sentence, translated by the service
        const folder = folderOf(destination || "")
        // An unfinished copy has a temporary name, which nobody would look for in the folder.
        const unfinished = error.match(/\.~gl[0-9a-f]{8}\.tmp/)
        const place = unfinished ? folder + (/[\\/]$/.test(folder) ? "" : folder.includes("\\") ? "\\" : "/") + unfinished[0] : folder
        if (error.startsWith("SourceUnknown"))
            return qsTr("The original couldn't be checked after copying. The copy is in “%1”. Check the original before you delete anything.").arg(folder)
        if (error.startsWith("CopyUnconfirmed") && unfinished)
            return qsTr("The original wasn't found or couldn't be checked, and the copy couldn't get its own name. It's “%1”. Rename it to keep it.").arg(place)
        if (error.startsWith("CopyInUse"))
            return qsTr("Another program is using the new copy, so it couldn't be finished. It's “%1”. The original is unchanged. Delete the copy when the other program is done.").arg(place)
        if (error.startsWith("InUse")) return qsTr("Another program was using the new copy, so it was removed. The original is unchanged. Try again.")
        if (error.startsWith("CopyUnconfirmed"))
            return qsTr("The copy in “%1” couldn't be confirmed, so nothing was removed. Check it before you delete anything.").arg(folder)
        if (error.startsWith("CopyNotChecked"))
            return qsTr("The copy is complete, but Glancelot couldn't check whether it was saved, and couldn't remove it. It's in “%1”. The original is unchanged. Check the copy before you delete anything.").arg(folder)
        if (error.startsWith("CopyLeft")) return qsTr("It wasn't fully copied, and the unfinished copy couldn't be removed. Check “%1” for it.").arg(place)
        if (error.startsWith("ChangedCopyLeft"))
            return qsTr("It changed after you confirmed, so it was left in place. An older copy couldn't be removed. Check “%1” for it.").arg(place)
        if (error.startsWith("PartialLeftSourceGone"))
            return qsTr("It wasn't fully copied, and the original wasn't found. The unfinished copy couldn't be removed. Check “%1” for it.").arg(place)
        if (error.startsWith("PartialLeft"))
            return qsTr("It wasn't fully copied, and the original couldn't be checked. The unfinished copy couldn't be removed. Check “%1” for it.").arg(place)
        if (error.startsWith("InterruptedSourceGone")) return qsTr("It wasn't fully copied, so the unfinished copy was removed. The original wasn't found.")
        if (error.startsWith("Interrupted")) return qsTr("It wasn't fully copied, so the unfinished copy was removed. The original couldn't be checked.")
        if (error.startsWith("Unreadable")) return qsTr("It couldn't be read.")
        if (error.startsWith("Changed")) return qsTr("It changed after you confirmed, so it was left in place.")
        if (error.startsWith("UnsupportedPath")) return rejectionText("unsupportedPath")
        if (error.startsWith("Missing")) return qsTr("It no longer exists.")
        if (error.startsWith("DestinationChanged")) return qsTr("Skipped because the destination changed after you confirmed.")
        if (error.startsWith("InsideItself")) return qsTr("A folder can't be copied or moved into itself.")
        if (error.startsWith("BrokenLink")) return qsTr("It's a link to something that no longer exists, so it was skipped.")
        if (error.startsWith("LinkKept")) return qsTr("It's a link to a folder, so it was left where it was.")
        if (error.startsWith("Loop")) return qsTr("It leads back to a folder it's in, so it was skipped.")
        if (error.startsWith("TooDeep")) return qsTr("Its folders are nested too deeply.")
        if (error.startsWith("Cancelled")) return qsTr("Stopped before it finished. The original is unchanged.")
        // A folder that was moved in part says what stopped the rest.
        if (error.startsWith("Incomplete: FolderNotSaved")) return qsTr("Not everything in this folder was moved, because the destination folder couldn't be saved to the disk. The rest is still where it was. You can copy the rest there instead. To move it there, free some space if the drive is full, then restart Glancelot.")
        if (error.startsWith("Incomplete: CannotConfirm")) return qsTr("Not everything in this folder was moved, because this drive can't confirm that files are saved. You can copy the rest there instead.")
        if (error.startsWith("Incomplete: FolderNotChecked")) return qsTr("Not everything in this folder was moved, because Glancelot couldn't check whether the destination folder is saved. You can try again, or copy the rest there instead.")
        if (error.startsWith("Incomplete")) return resultIsMove ? qsTr("Not everything in this folder was moved.") : qsTr("Not everything in this folder was copied.")
        if (error.startsWith("SourceKept: the original folder"))
            return qsTr("The original folder couldn't be removed. Check it for anything left behind.")
        if (error.startsWith("SourceKept: copied successfully, but could not delete"))
            return qsTr("It was copied, but the original couldn't be removed, so it's now in both folders.")
        if (error.startsWith("SourceKept")) return qsTr("It was copied, but the original was kept because it couldn't be confirmed as a separate file.")
        if (error.startsWith("No numbered name")) return qsTr("No numbered name is free for it here.")
        if (error.startsWith("Cannot open source")) return qsTr("It couldn't be read.")
        if (error.startsWith("Cannot open destination") || error.startsWith("Could not create destination"))
            return qsTr("It couldn't be written to this folder.")
        if (error.startsWith("Could not save the copy")) return qsTr("The copy couldn't be saved to the disk, so it was removed. The original is unchanged.")
        if (error.startsWith("FolderNotSaved")) return qsTr("It wasn't moved, because the destination folder couldn't be saved to the disk. The original is unchanged. You can copy it there instead. To move it there, free some space if the drive is full, then restart Glancelot.")
        if (error.startsWith("FolderNotChecked")) return qsTr("It wasn't moved, because Glancelot couldn't check whether the destination folder is saved. You can try again, or copy it there instead.")
        if (error.startsWith("CannotConfirm")) return qsTr("It wasn't moved, because this drive can't confirm that files are saved. You can copy it there instead.")
        if (error.startsWith("NotConfirmed")) return qsTr("It wasn't moved, because Glancelot couldn't check whether the copy was saved. You can try again, or copy it there instead.")
        if (error.startsWith("Copy verification failed")) return qsTr("The copy didn't match the original, so it was removed. The original is unchanged.")
        return error
    }
    // Whether a failure says nothing certain about where its original is now.
    function originalUncertain(error) { return ["Missing", "Unreadable", "Interrupted", "PartialLeft", "CopyUnconfirmed"].some(code => error.startsWith(code)) }
    // ---- Closing the window while files are being copied, moved or taken to the Recycle Bin (F-114): it asks first, and stopping
    // happens with the window still there, so nothing freezes and what couldn't be cleaned up can still be shown.
    // A rename or a new folder is one step that can't be stopped. So when nothing else runs, the window closes by itself as soon as
    // that is done, unless it failed.
    property string closePhase: "" // "" | "asking" | "stopping"
    property bool stopIsSlow: false // stopping has taken a while: the drive may not answer, so closing anyway is offered
    property bool closeWhenDone: false  // only a rename or a new folder was running when the question came up
    property bool closeAnyway: false
    readonly property bool working: (!!service && service.active) || fileOperations.busy || (!!renameFlow && renameFlow.running)
    property int shownAs: Window.Windowed // how the window was shown before it was minimized
    Connections {
        target: flow.host
        function onVisibilityChanged() { if (flow.host.visibility !== Window.Minimized && flow.host.visibility !== Window.Hidden) flow.shownAs = flow.host.visibility }
    }
    onWorkingChanged: Qt.callLater(workChanged) // after the batch's own report, which may open a list of what went wrong
    function mayClose() {
        if (!working || closeAnyway || (closePhase === "stopping" && stopIsSlow)) return true
        if (closePhase === "") {
            closeWhenDone = !service.active && !fileOperations.busy
            renameFlow.endedBadly = false
            closePhase = "asking"
            stopIsSlow = false
            if (host.visibility === Window.Minimized) host.visibility = shownAs // so the question can be seen
            closeDialog.open()
        }
        return false
    }
    function stopAndClose() {
        closePhase = "stopping"
        if (phase === "confirm") discardPlan() // offered again behind the question, and not agreed to
        slowStop.restart()
        service.cancel()
        trashFlow.stopRunning()
        workChanged() // it may have finished just now
    }
    function workChanged() {
        if (working || closePhase === "") return
        const leaving = closePhase === "stopping" || closeWhenDone
        closePhase = ""
        closeDialog.close()
        // Stop was the answer, so what it left undone needs no word. Anything else that went wrong is shown before the window goes.
        const mine = resultsDialog.visible && results.some(r => !r.error.startsWith("Cancelled") && !r.incomplete)
        const said = !renameFlow.endedBadly && renameFlow.laterNotices.length === 0 // or a failure from before the question still waits for the dialogs
        if (leaving && !mine && !trashFlow.needsAttention && said) host.close()
    }
    function closeNow() {
        closeAnyway = true
        host.close()
        closeAnyway = false
    }
    // What is still renamed or created, by name.
    function stillRunning() {
        const all = []
        if (renameFlow && renameFlow.runningItem.length > 0) all.push(host.fillText(qsTr("“%1” is still being renamed."), [renameFlow.runningItem]))
        if (renameFlow && renameFlow.runningFolder.length > 0) all.push(host.fillText(qsTr("The folder “%1” is still being created."), [renameFlow.runningFolder]))
        return all.join(" ")
    }
    function closeText() {
        const names = stillRunning()
        const transfers = !!service && service.active
        const onlyNames = names.length > 0 && !transfers && !fileOperations.busy // whatever ran beside them has ended
        if (closeWhenDone) return (names + " " + qsTr("Glancelot closes as soon as this is done. If you close it now, check the name afterwards.")).trim()
        let text = ""
        if (closePhase === "stopping" && !stopIsSlow) text = qsTr("Finishing the current step first.")
        else if (closePhase === "stopping")
            text = onlyNames ? qsTr("The drive isn't answering. If you close now, check the name afterwards.")
                 : transfers ? qsTr("The drive isn't answering. If you close now, an unfinished copy may be left in the new folder. Check it before you delete anything.")
                             : qsTr("The drive isn't answering. If you close now, check whether the last item reached the %1.").arg(trashFlow.trashName)
        else if (transfers)
            text = resultIsMove ? qsTr("Files are still being moved. If you stop, the ones already moved stay in the new folder, and the rest stay where they are.")
                                : qsTr("Files are still being copied. If you stop, the copies already finished stay, and the unfinished one is removed.")
        else if (!onlyNames)
            text = qsTr("Items are still being moved to the %1. If you stop, the ones already there stay there, and the rest stay where they are.").arg(trashFlow ? trashFlow.trashName : "")
        return (text + " " + names).trim()
    }
    Timer { id: slowStop; interval: 5000; onTriggered: flow.stopIsSlow = true }

    function folderOf(path) { // the folder a copy is in, as this system writes it
        const folder = path.replace(/[\\/][^\\/]*$/, "")
        const shown = folder.endsWith(":") || folder.length === 0 ? folder + "/" : folder
        return Qt.platform.os === "windows" ? shown.replace(/\//g, "\\") : shown
    }
    function leaf(path) { return path.split(/[\\/]/).pop() }
    function sameList(a, b) { return a.length === b.length && a.every((item, i) => item === b[i]) }

    Connections { // EN-07: the clipboard commands, each handled here and nowhere else
        target: viewer
        function onViewCommand(id) {
            if (id === "cut-selection" || id === "copy-selection") {
                const targets = flow.host.actionTarget().paths
                if (targets.length === 0) { flow.host.nothingToTake(); return }
                if (id === "cut-selection") flow.markCut(targets)
                else flow.markCopy(targets)
            } else if (id === "paste") {
                let dest = viewer.directory.length > 0 ? viewer.directory : fileGrid.directory
                const treeFolder = flow.treePane.currentSelectedFolder()
                if (flow.host.focusWithin(flow.treePane) && treeFolder.length > 0) dest = treeFolder
                if (dest.length > 0) flow.paste(dest)
            }
        }
    }

    Connections {
        target: flow.service
        function onTransferPlanReady(id, plan) {
            if (flow.confirmedId !== 0 && plan.replaces === flow.confirmedId) { flow.offerAgain(id, plan); return }
            if (id !== flow.planId) return
            progressDelayTimer.stop()
            const first = flow.phase === "planning"
            flow.summary = plan
            flow.phase = "confirm"
            flow.replanning = false
            if (first && flow.alreadyHere(plan)) {
                flow.noticeRequested(plan.rejected.length === 1 ? qsTr("It's already in this folder.") : qsTr("These items are already in this folder."))
                flow.discardPlan() // what was cut stays cut, for pasting somewhere else
                confirmDialog.close()
                return
            }
            if (first && (flow.nothingToDecide(plan) || flow.onlyDuplicatesHere(plan))) {
                flow.keepBoth = true
                if (!flow.needsAgreement) { flow.confirmPlan(true); return }
            }
            if (!confirmDialog.visible) { confirmDialog.open(); return }
            // Not destructive, so the action holds the focus once it can act; a scope change leaves focus on the choice.
            if (first && flow.canConfirm && !flow.needsAgreement) confirmAction.forceActiveFocus(Qt.TabFocusReason)
        }
        function onItemFinished(source, destination, success, error) {
            if (!flow.awaitingBatch) return
            if (success && error.startsWith("SavedUnconfirmed")) { // done all the same, and said once
                flow.unconfirmedAfterError = error.startsWith("SavedUnconfirmed: FolderNotSaved")
                flow.unconfirmed = true
                error = ""
            }
            const pasted = !!flow.batchItems[source]
            const incomplete = error.startsWith("Incomplete")
            if (pasted) {
                if (success) ++flow.transferredCount
                if (incomplete) flow.someIncomplete = true
            } else if (incomplete || error.startsWith("SourceKept: the original folder") || error.startsWith("SourceUnknown: the original folder")) return // the pasted folder around it says so
            const row = { name: flow.leaf(source), path: source, destination: destination, error: error, warning: success, incomplete: incomplete }
            if (!success) flow.failures = flow.failures.concat([row])
            else {
                if (error.length > 0) flow.warnings = flow.warnings.concat([row])
            }
        }
        function onBatchFinished(id, succeeded, failed) {
            if (!flow.awaitingBatch) return
            flow.awaitingBatch = false
            flow.confirmedId = 0
            flow.cutSpent = false
            if (flow.results.length > 0) resultsDialog.open() // a clean batch needs no word beyond the progress it showed
            else if (flow.unconfirmed) flow.noticeRequested(flow.unconfirmedText) // the dialog has a line for it, which stays
        }
    }

    Timer { // a slow plan: quiet progress, with Cancel, in the dialog that may then have nothing to ask
        id: progressDelayTimer
        onTriggered: if (flow.phase === "planning") confirmDialog.open()
    }

    component Caption: Label {
        textFormat: Text.PlainText
        color: Theme.muted
        font.pixelSize: Theme.textSmall
        wrapMode: Text.Wrap
        lineHeight: 1.4
        Layout.fillWidth: true
    }

    UiDialog {
        id: confirmDialog
        objectName: "transferConfirmation"
        // Copying and moving replace nothing, so the button that the user came for is first when it can be pressed.
        initialFocus: flow.canConfirm && !flow.needsAgreement ? confirmAction : cancelAction
        message: flow.phase === "confirm" ? (flow.unrecordedText + " " + transferDestination.text).trim() : ""
        title: {
            const n = flow.targets.length
            if (flow.phase === "confirm" && (n === 0 || flow.destinationMissing)) return flow.isMove ? qsTr("Nothing can be moved") : qsTr("Nothing can be copied")
            if (flow.isMove) return n === 1 ? qsTr("Move this item here?") : flow.phase === "confirm" ? qsTr("Move %L1 items here?").arg(n) : qsTr("Move these items here?")
            return n === 1 ? qsTr("Copy this item here?") : flow.phase === "confirm" ? qsTr("Copy %L1 items here?").arg(n) : qsTr("Copy these items here?")
        }
        onClosed: { progressDelayTimer.stop(); flow.discardPlan(); if (!resultsDialog.visible) flow.flowClosed() }
        contentItem: UiDialog.Body {
            RowLayout {
                objectName: "transferPlanning"
                visible: flow.phase === "planning"
                spacing: Theme.gapSm
                UiIcon { name: "spinner"; color: Theme.muted }
                Label { textFormat: Text.PlainText; text: qsTr("Checking the selected items…"); color: Theme.muted; font.pixelSize: Theme.textBody; Layout.fillWidth: true }
            }
            RowLayout { // first, so that it's in sight in a short window
                objectName: "transferUnrecorded"
                visible: flow.unrecordedText.length > 0
                spacing: Theme.gapSm
                Layout.fillWidth: true
                UiIcon { name: "alert"; color: Theme.text; Layout.alignment: Qt.AlignTop }
                Caption { text: flow.unrecordedText; color: Theme.text; Accessible.role: Accessible.AlertMessage; Accessible.name: text }
            }
            Rectangle { // what is named, and where a colliding item would land
                objectName: "transferTargets"
                visible: flow.phase === "confirm" && flow.namedTargets.length > 0
                Layout.fillWidth: true
                implicitHeight: names.implicitHeight + 2 * Theme.gapXs
                radius: Theme.radiusControl
                color: Theme.background
                border.width: Theme.borderWidth
                border.color: Theme.border
                Column {
                    id: names
                    x: Theme.gapMd
                    y: Theme.gapXs
                    width: parent.width - 2 * Theme.gapMd
                    Repeater {
                        model: flow.namedTargets.slice(0, flow.shownNames)
                        delegate: RowLayout {
                            required property var modelData
                            width: names.width
                            height: Theme.rowHeight
                            spacing: Theme.gapSm
                            UiIcon { name: modelData.link ? "link" : (modelData.kind === "folder" ? "folder" : "file"); color: Theme.muted }
                            Label {
                                textFormat: Text.PlainText
                                text: modelData.name
                                elide: Text.ElideMiddle
                                color: Theme.text
                                font.pixelSize: Theme.textBody
                                Layout.fillWidth: true
                            }
                            Label {
                                textFormat: Text.PlainText
                                objectName: "transferRenamedTo"
                                visible: text.length > 0
                                text: flow.renamed[modelData.path] ? qsTr("as %1").arg(flow.renamed[modelData.path]) : ""
                                elide: Text.ElideMiddle
                                color: Theme.muted
                                font.pixelSize: Theme.textCaption
                                Layout.maximumWidth: names.width / 2
                            }
                        }
                    }
                    Label {
                        textFormat: Text.PlainText
                        visible: flow.namedTargets.length > flow.shownNames
                        height: Theme.rowHeight
                        verticalAlignment: Text.AlignVCenter
                        leftPadding: Theme.iconSize + Theme.gapSm
                        text: qsTr("and %L1 more").arg(flow.namedTargets.length - flow.shownNames)
                        color: Theme.muted
                        font.pixelSize: Theme.textBody
                    }
                }
            }
            Caption {
                id: transferDestination
                objectName: "transferDestination"
                visible: flow.phase === "confirm"
                text: flow.destinationMissing ? qsTr("This folder no longer exists: %1").arg(flow.summary.destination)
                                              : qsTr("To %1").arg(flow.summary ? flow.summary.destination : "")
                wrapMode: Text.WrapAnywhere
            }
            AssetCompanions {
                id: companions
                summary: flow.summary
                scope: flow.scope
                replanning: flow.replanning
                previews: flow.renamed
                visibleRows: flow.compactHeight ? 3 : 5
                enabled: flow.phase === "confirm"
                Layout.fillWidth: true
                onScopeRequested: next => flow.setScope(next)
            }
            ColumnLayout { // one decision per plan, never per member
                objectName: "transferCollisions"
                visible: flow.phase === "confirm" && flow.collisions.length > 0
                spacing: 0
                Layout.fillWidth: true
                Label {
                    textFormat: Text.PlainText
                    text: flow.collisions.length === 1 ? qsTr("“%1” is already in this folder.").arg(flow.collisions[0].name)
                                                       : qsTr("%L1 of these names are already in this folder.").arg(flow.collisions.length)
                    color: Theme.text
                    font.pixelSize: Theme.textSmall
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    Layout.bottomMargin: Theme.gapXs
                }
                ButtonGroup { id: collisionGroup }
                UiRadioButton {
                    objectName: "transferKeepBoth"
                    text: flow.scope === "asset" ? qsTr("Keep both, renaming what's copied so each set stays together") : qsTr("Keep both, renaming what's copied")
                    ButtonGroup.group: collisionGroup
                    checked: flow.keepBoth
                    onClicked: flow.keepBoth = true
                }
                UiRadioButton {
                    objectName: "transferSkip"
                    text: flow.scope === "asset" ? qsTr("Skip each set with a name already here") : qsTr("Skip these files")
                    ButtonGroup.group: collisionGroup
                    checked: !flow.keepBoth
                    onClicked: flow.keepBoth = false
                }
            }
            ColumnLayout { // items that will not run, each with its reason
                objectName: "transferRejected"
                visible: flow.phase === "confirm" && flow.rejected.length > 0
                spacing: Theme.gapXs
                Layout.fillWidth: true
                Label {
                    textFormat: Text.PlainText
                    text: qsTr("Not included (%L1):").arg(flow.rejected.length)
                    color: Theme.text
                    font.pixelSize: Theme.textSmall
                    font.weight: Font.DemiBold
                }
                Repeater {
                    model: flow.rejected.slice(0, flow.shownNames)
                    delegate: ColumnLayout {
                        required property var modelData
                        spacing: 0
                        Layout.fillWidth: true
                        Label { textFormat: Text.PlainText; text: modelData.name; elide: Text.ElideMiddle; color: Theme.text; font.pixelSize: Theme.textBody; Layout.fillWidth: true }
                        Caption { text: flow.rejectionText(modelData.reason) }
                    }
                }
                Caption { visible: flow.rejected.length > flow.shownNames; text: qsTr("and %L1 more").arg(flow.rejected.length - flow.shownNames) }
            }
        }
        actions: [
            UiButton {
                id: cancelAction
                objectName: "transferCancel"
                variant: "outline"
                text: flow.phase === "confirm" && !flow.canConfirm && !flow.replanning ? qsTr("Close") : qsTr("Cancel")
                onClicked: confirmDialog.close()
            },
            UiButton {
                id: confirmAction
                objectName: "transferConfirm"
                visible: !(flow.phase === "confirm" && !flow.canConfirm && !flow.replanning)
                variant: "primary"
                text: flow.isMove ? qsTr("Move here") : qsTr("Copy here")
                enabled: flow.canConfirm
                Layout.maximumWidth: implicitWidth
                onClicked: flow.confirmPlan()
            }
        ]
    }

    UiDialog {
        id: closeDialog
        objectName: "closeWhileWorking"
        preferredWidth: 440
        initialFocus: keepRunning // Enter and Escape keep the work going
        readonly property bool stopping: flow.closePhase === "stopping"
        title: stopping ? qsTr("Stopping…") : flow.closeWhenDone ? qsTr("Still working") : qsTr("Stop and close Glancelot?")
        closable: !stopping
        closePolicy: stopping ? Popup.NoAutoClose : Popup.CloseOnEscape
        onClosed: {
            slowStop.stop()
            flow.closePhase = ""
            if (flow.phase === "confirm" && flow.needsAgreement && !confirmDialog.visible) confirmDialog.open() // it waited behind this question
            if (!flow.modal) flow.flowClosed()
        }
        message: flow.closeText()
        contentItem: UiDialog.Body {
            Caption {
                objectName: "closeWhileWorkingText"
                color: Theme.text
                text: closeDialog.message
            }
        }
        actions: [
            UiButton {
                id: keepRunning
                objectName: "closeKeepRunning"
                visible: !closeDialog.stopping
                variant: "outline"
                text: flow.closeWhenDone ? qsTr("Keep Glancelot open") : qsTr("Keep running")
                onClicked: closeDialog.close()
            },
            UiButton {
                objectName: "closeStop"
                visible: !closeDialog.stopping || flow.stopIsSlow
                variant: "primary"
                text: closeDialog.stopping || flow.closeWhenDone ? qsTr("Close anyway") : qsTr("Stop and close")
                Layout.maximumWidth: implicitWidth
                onClicked: { if (closeDialog.stopping || flow.closeWhenDone) flow.closeNow(); else flow.stopAndClose() }
            }
        ]
    }

    UiDialog {
        id: resultsDialog
        objectName: "transferResults"
        preferredWidth: 520
        initialFocus: closeResults
        message: flow.unconfirmed ? outcome + " " + flow.unconfirmedText : outcome
        readonly property string outcome: flow.resultIsMove ? qsTr("%L1 of %L2 items were moved.").arg(flow.transferredCount).arg(flow.batchTotal)
                                   : qsTr("%L1 of %L2 items were copied.").arg(flow.transferredCount).arg(flow.batchTotal)
        title: {
            const n = flow.untransferredCount
            if (n > 0 && flow.someIncomplete)
                return flow.resultIsMove ? (n === 1 ? qsTr("1 item wasn't fully moved") : qsTr("%L1 items weren't fully moved").arg(n))
                                         : (n === 1 ? qsTr("1 item wasn't fully copied") : qsTr("%L1 items weren't fully copied").arg(n))
            if (n > 0) return flow.resultIsMove ? (n === 1 ? qsTr("1 item wasn't moved") : qsTr("%L1 items weren't moved").arg(n))
                                                : (n === 1 ? qsTr("1 item wasn't copied") : qsTr("%L1 items weren't copied").arg(n))
            return flow.results.length === 1 ? qsTr("Moved, with 1 thing to check") : qsTr("Moved, with %L1 things to check").arg(flow.results.length)
        }
        onClosed: flow.flowClosed()
        contentItem: ListView { // the sentences around the list scroll with it, so the names keep the space in a short window
            id: failureList
            objectName: "transferFailures"
            implicitHeight: contentHeight
            clip: true
            spacing: Theme.gapSm
            boundsBehavior: Flickable.StopAtBounds
            model: flow.results
            ScrollBar.vertical: UiScrollBar {
                parent: failureList.parent
                x: closeResults.mirrored ? failureList.x - width - Theme.gapXs : failureList.x + failureList.width + Theme.gapXs
                y: failureList.y
                height: failureList.height
                policy: failureList.contentHeight > failureList.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded // there is more to read
            }
            header: ColumnLayout { // the whole outcome first, so a partial success reads as one
                onHeightChanged: failureList.positionViewAtBeginning() // it wraps after the list has placed itself
                width: failureList.width
                spacing: 0
                Caption {
                    objectName: "transferOutcome"
                    bottomPadding: Theme.gapMd
                    text: resultsDialog.outcome
                    color: Theme.text
                }
                RowLayout {
                    objectName: "transferUnconfirmed"
                    visible: flow.unconfirmed
                    spacing: Theme.gapSm
                    Layout.fillWidth: true
                    UiIcon { name: "alert"; color: Theme.text; Layout.alignment: Qt.AlignTop }
                    Caption { text: flow.unconfirmedText; color: Theme.text; bottomPadding: Theme.gapMd }
                }
            }
            footer: flow.untransferredCount > 0 && !flow.failures.some(f => flow.originalUncertain(f.error)) ? stillThere : null
            Component {
                id: stillThere
                Caption {
                    width: failureList.width
                    topPadding: Theme.gapMd
                    text: qsTr("Files that weren't transferred are still where they were.")
                }
            }
            delegate: ColumnLayout {
                required property var modelData
                width: failureList.width
                spacing: Theme.gapXxs
                RowLayout {
                    spacing: Theme.gapSm
                    Layout.fillWidth: true
                    UiIcon { name: modelData.warning ? "info" : "alert"; color: modelData.warning ? Theme.text : Theme.danger }
                    Label { textFormat: Text.PlainText; text: modelData.name; elide: Text.ElideMiddle; color: Theme.text; font.pixelSize: Theme.textBody; font.weight: Font.Medium; Layout.fillWidth: true }
                    Label { // the state as a word, not only an icon colour
                        textFormat: Text.PlainText
                        objectName: "transferResultState"
                        text: modelData.warning ? qsTr("Done, check it") : modelData.incomplete ? qsTr("Incomplete") : flow.resultIsMove ? qsTr("Not moved") : qsTr("Not copied")
                        color: Theme.muted
                        font.pixelSize: Theme.textCaption
                    }
                }
                Caption { text: flow.failureText(modelData.error, modelData.destination); color: Theme.text; Layout.leftMargin: Theme.iconSize + Theme.gapSm }
            }
        }
        actions: [
            UiButton { id: closeResults; objectName: "transferResultsClose"; variant: "primary"; text: qsTr("Close"); onClicked: resultsDialog.close() }
        ]
    }
}
