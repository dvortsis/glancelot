import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// ASSET-GROUP (F022): what stands behind Paste. CopyMoveService owns the work; this file presents one captured plan, so nothing
// that changes behind the dialog can change what is confirmed. Plain files with nothing to decide run straight through, with no
// dialog, as Paste always has. So do photos of which only .xmp files are companions: these go along (SIDECARS). Anything else (another
// companion, a collision, an exclusion, a check that couldn't finish) waits for Copy or Move to be pressed, and a held key can't press it. This file also remembers what was cut or copied, because the
// service's clipboard list isn't readable from QML. It owns the cut, copy and paste commands (EN-07), so nothing reaches the
// service's pasteTo from the UI without going through this plan.
Item {
    id: flow
    property var host
    property var service
    property var trashFlow // DeleteFlow: closing the window waits for its batch too. It also shows the small notices
    property var renameFlow // RenameFlow: and for a rename or a new folder
    // The pane paste reads its destination from.
    property var treePane
    readonly property bool modal: confirmDialog.visible || resultsDialog.visible || closeDialog.visible
    // "" | "planning" | "confirm"
    property string phase: ""
    property real planId: 0
    property bool replanning: false
    property var summary: null
    property string scope: "sidecars"   // as in DeleteFlow, and so are these two
    property bool onlyRatings: false
    property bool takesRatings: false
    property bool keepBoth: true
    // Two files with the same name would read one .xmp file. Only the person knows whether they are the same photo, so
    // nothing is chosen at first, and the button waits for it.
    property bool shareRatings: false
    property bool answered: false
    readonly property bool mayShare: collisions.some(c => c.sharedWith !== undefined)
    readonly property bool sharing: mayShare && shareRatings
    readonly property bool unanswered: phase === "confirm" && mayShare && !answered
    function answer(both, share) { keepBoth = both; shareRatings = share; answered = true }
    property var clipboardPaths: []
    property var clipboardSeen          // the files that were shown under them when they were cut or copied (SeenFiles)
    property string clipboardFilter: "" // C2B: the filter by marks that showed them, if it was a command for all of those
    property int clipboardVisit: 0      // CLIPBOARD-FIX: during which visit to a folder they were cut
    property int visit: 0
    readonly property string folderShown: viewer.directory
    onFolderShownChanged: ++visit
    property var request: null // {paths, destination, move, seen, filter, old}
    property int settleId: 0            // C2B: the marks of these files are still being saved or read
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
    // The user hasn't closed the list of them yet, and it has more than what Stop left behind. A folder that something else stopped
    // partway says what that was.
    readonly property bool needsAttention: (resultsDialog.visible || resultsWait)
        && results.some(r => !r.error.startsWith("Cancelled") && (!r.incomplete || /^Incomplete: [A-Z]/.test(r.error)))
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
        return targets.filter(t => !listed[t.path] && !t.alongside)
    }
    function along(plan) { return plan ? plan.targets.filter(t => t.alongside).length : 0 } // .xmp files that nobody selected
    readonly property int items: targets.length - along(summary)
    // Of the plan that runs: its rows, which of these have ended (path -> whether it worked), and whether it ran without a question.
    property var batchRows: []
    property var ended: ({})
    property bool noQuestion: false
    // path -> the name it would take under keep-both, shown beside it before anything runs.
    readonly property var renamed: {
        const names = {}
        if (keepBoth && !unanswered) for (const t of targets) {
            const name = sharing ? t.renamedIfShared : t.renamedTo
            if (name) names[t.path] = name
        }
        return names
    }
    readonly property int shownNames: compactHeight ? 3 : 5
    // What can't be recorded in the operation journal. A copy only says so. A move asks first, once per reason and session,
    // because a crash halfway could then not be looked into; Cancel has the focus.
    property string agreedMoveReason: ""
    property string toldCopyReason: "" // the small notice for a copy comes once per reason and session
    property bool held: false           // it was asked for and didn't start, so the notice says that nothing was moved
    property bool confirmWaits: false   // no dialog opens over another one, or over the question about closing
    property bool resultsWait: false
    readonly property bool needsAgreement: isMove && !!summary && summary.unrecorded === true && summary.unrecordedReason !== agreedMoveReason
    readonly property string unrecordedText: phase === "confirm" && targets.length > 0 && !destinationMissing && summary.unrecorded ? summary.unrecordedText : ""
    property real confirmedId: 0     // the plan that is running; the service offers it again when it couldn't be recorded
    property bool cutSpent: false    // that plan used up the cut
    signal flowClosed()
    signal noticeRequested(string text)

    function markCut(paths) { markCutSeen(paths, undefined) }
    function markCopy(paths) { markCopySeen(paths, undefined) }
    // CLIPBOARD-FIX: the system's clipboard gets each list too, and the list counts only for as long as it is there. False: it isn't, and that is said.
    function markCutSeen(paths, seen, filter) { return mark(true, paths, seen, filter) }
    function markCopySeen(paths, seen, filter) { return mark(false, paths, seen, filter) }
    function mark(cut, paths, seen, filter) {
        if (paths.length === 0) return false
        if (!fileClipboard.put(paths, cut)) {
            letGo()
            noticeRequested(cut ? qsTr("Nothing was cut, because another program is using the clipboard. Try again.") : qsTr("Nothing was copied, because another program is using the clipboard. Try again."))
            return false
        }
        remember(cut, paths, seen, filter)
        return true
    }
    function copied(paths, seen) { fileClipboard.adopt(); remember(false, paths, seen, "") } // the viewer has written them already
    function remember(cut, paths, seen, filter) {
        clipboardPaths = paths
        clipboardSeen = seen
        clipboardFilter = filter || ""
        clipboardVisit = visit
        if (cut) service.markCut(paths); else service.markCopy(paths)
    }
    function letGo() { service.clearClipboard(); clipboardPaths = []; clipboardSeen = undefined; clipboardFilter = "" }
    function cutAgain() { // what a paste has used up and didn't move. Whatever was copied meanwhile stays
        if (service.hasClipboardTargets || !fileClipboard.vacant()) return
        if (markCutSeen(request.paths, request.seen, request.filter)) clipboardVisit = request.visit
    }
    Connections { target: fileClipboard; function onLost() { flow.letGo() } }
    function paste(destination) {
        if (!fileClipboard.ours()) {
            letGo()
            if (fileClipboard.otherWindows()) noticeRequested(qsTr("Paste in the window where you cut or copied the files."))
            else if (fileClipboard.othersFiles()) noticeRequested(qsTr("Glancelot can paste only what was cut or copied in Glancelot."))
        }
        if (!service.hasClipboardTargets || clipboardPaths.length === 0) return
        if (service.active) { noticeRequested(qsTr("Wait for the current copy or move to finish.")); return }
        summary = null
        held = false
        confirmWaits = false
        scope = "sidecars" // never remembered: every operation starts with this
        onlyRatings = false
        takesRatings = false
        keepBoth = true
        shareRatings = answered = false
        replanning = false
        request = { paths: clipboardPaths, destination: destination, move: service.clipboardMode === "cut", seen: clipboardSeen, filter: clipboardFilter, visit: clipboardVisit,
                    old: service.clipboardMode === "cut" && clipboardVisit !== visit }
        phase = "planning"
        plan()
        progressDelayTimer.interval = progressDelay
        progressDelayTimer.restart()
    }
    // Nothing to show and nothing to choose. The only companions that this carries along are .xmp files of the files themselves.
    function nothingToDecide(plan) { return plan.collisions.length === 0 && nothingElseToDecide(plan) }
    function nothingElseToDecide(plan) {
        return plan.targets.length > 0 && plan.rejected.length === 0
            && plan.companions.length + (plan.companionsNotListed || 0) === along(plan) && !plan.companionsIncomplete && !plan.error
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
    // C2B: after the marks of these files have been written, or a sidecar that is on its way would stay behind without a word. Photos that
    // a filter showed when they were cut or copied have to match it still.
    function plan() {
        planId = 0
        settleId = viewer.culling.settle(request.paths, request.filter, true)
        if (settleId === 0) planFor(request.paths)
    }
    function planFor(paths) {
        if (request.move) viewer.culling.reserve("transfer", paths)
        planId = service.planTransfer(paths, request.destination, request.move ? 1 : 0, scope, request.seen)
    }
    Connections {
        target: viewer.culling
        function onMarksSettled(id, now) {
            if (id !== flow.settleId) return
            flow.settleId = 0
            const gone = flow.request.paths.length - now.paths.length
            if (gone > 0 && flow.scope === "sidecars")
                flow.noticeRequested(gone === 1 ? qsTr("1 photo was left out, because its marks don't match the filter any more, can't be read or weren't saved.")
                                                : qsTr("%1 photos were left out, because their marks don't match the filter any more, can't be read or weren't saved.").arg(gone.toLocaleString(Qt.locale(), "f", 0)))
            if (now.paths.length > 0) { flow.planFor(now.paths); return }
            progressDelayTimer.stop()
            flow.discardPlan()
            confirmDialog.close()
        }
    }
    function setScope(next) {
        if (phase !== "confirm" || next === scope) return
        scope = next
        replanning = true
        plan()
    }
    function confirmPlan(unasked) { // true when nobody pressed the button: then the notice is still to be shown
        if (!canConfirm || unanswered || summary.id !== planId) return
        const wasMove = isMove
        const pasted = request.paths
        const id = planId
        const reason = summary.unrecorded ? summary.unrecordedReason : ""
        const unseen = reason.length > 0 && unasked === true && (wasMove || reason !== toldCopyReason) ? summary.unrecordedText : ""
        // Collision policies: 0 skip, 2 keep both, 3 keep the names and share the ratings. Overwrite arrives with the operation journal.
        if (!service.confirmTransfer(planId, sharing ? 3 : keepBoth ? 2 : 0)) {
            noticeRequested(service.active ? qsTr("Wait for the current copy or move to finish.") : qsTr("That list is out of date. Paste again."))
            discardPlan() // with no dialog open (a paste that ran straight through), nothing else would let the plan go
            confirmDialog.close()
            return
        }
        planId = 0
        confirmedId = id
        if (wasMove) viewer.culling.reserve("transfer", targets.map(target => target.path)) // C2B: also when it was offered again
        confirmWaits = false
        if (wasMove && reason.length > 0) agreedMoveReason = reason
        else if (reason.length > 0) toldCopyReason = reason
        failures = []
        warnings = []
        // Skip leaves out every item of an asset with a name taken here, and those are the ones the plan numbered.
        const going = {}
        let total = 0
        batchRows = targets.filter(t => keepBoth || !t.renamedTo)
        ended = {}
        noQuestion = unasked === true
        for (const t of batchRows) if (!t.alongside) { going[t.path] = true; ++total }
        batchItems = going
        batchTotal = total
        transferredCount = 0
        someIncomplete = false
        unconfirmed = false
        unconfirmedAfterError = false
        resultIsMove = wasMove
        awaitingBatch = true // the next batch to finish is this one: confirmTransfer refuses while another runs
        // A cut is spent once pasted, but only that cut: a newer Ctrl+X while this plan was checked keeps its own mark.
        cutSpent = wasMove && sameList(clipboardPaths, pasted)
        if (cutSpent) letGo()
        phase = ""
        confirmDialog.close()
        if (unseen.length > 0) trashFlow.showNotice(unseen, "warning")
    }
    // Nothing was copied or moved, because it couldn't be recorded. The same plan is back, and now says so.
    function offerAgain(id, plan) {
        confirmedId = 0
        awaitingBatch = false
        if (cutSpent) cutAgain() // still there to paste
        cutSpent = false
        held = true
        summary = plan
        planId = id
        replanning = false
        phase = "confirm"
        if (!needsAgreement) { confirmPlan(true); return } // it goes on, and so does the question whether to stop
        openConfirm() // first, so that the window doesn't close over it
        workChanged() // takes that question away
    }
    function openConfirm() { confirmWaits = true; showConfirm() }
    function showConfirm() {
        if (!confirmWaits || phase === "" || closeDialog.visible || (host.modalOpen && !confirmDialog.visible)) return
        confirmWaits = false
        confirmDialog.open()
    }
    function openResults() { resultsWait = true; showResults() }
    function showResults() { // not over the question, nor over the results of a deletion
        if (!resultsWait || closeDialog.visible || (trashFlow && trashFlow.resultsOpen)) return
        resultsWait = false
        resultsDialog.open()
    }
    Connections {
        target: flow.trashFlow
        function onFlowClosed() { flow.showResults() }
    }
    function discardPlan() {
        if (planId !== 0) service.planTransfer([], "", 0, "file") // withdraws the plan, and stops its lookups
        planId = 0
        settleId = 0
        phase = ""
        replanning = false
        confirmWaits = false
        if (!awaitingBatch) viewer.culling.reserve("transfer", []) // else it is moving them
    }
    function rejectionText(reason, path, neededBy) {
        if (reason === "needed") return qsTr("It stays, because “%1” may need it.").arg(displayNames.of(neededBy))
        const notShown = reason === "anotherFile" || reason === "anotherFolder" || reason === "changedSinceSeen"
        if (notShown && path && fileGrid.ticksBehind && fileGrid.standsForEarlier(path))
            return qsTr("It was replaced or changed after you selected it. Check it, select it again, then copy or cut it again.")
        return ({ missing: qsTr("It no longer exists."),
                  inaccessible: qsTr("It can't be read."),
                  sameFolder: qsTr("It's already in this folder."),
                  insideItself: qsTr("A folder can't be copied or moved into itself."),
                  unsupportedPath: qsTr("A name in its path or the destination ends in a dot or a space. Rename it with the app or system that made it, then try again."),
                  copyOnly: qsTr("A name in its path ends in a dot or a space, so it can't be moved. Copy it instead."),
                  pathTooLong: qsTr("Its path is too long to move it. Copy it, or shorten the name of a folder above it, then try again."),
                  targetTooLong: qsTr("Its path would be too long there. Shorten its name, or choose a folder with a shorter path, then try again."),
                  anotherFile: qsTr("It's another file by now. Check it, then copy or cut it again."),
                  anotherFolder: qsTr("It's another folder by now. Check it, then copy or cut it again."),
                  changedSinceSeen: qsTr("It changed after you copied or cut it. Check it, then copy or cut it again."),
                  noFreeName: qsTr("No numbered name is free for it here.") })[reason] || qsTr("It can't be moved.")
    }
    function failureText(error, destination) {
        if (error.startsWith("NotRecorded: ")) return error.substring(13) // a whole sentence, translated by the service
        const folder = displayNames.of(folderOf(destination || ""))
        // An unfinished copy has a temporary name, which nobody would look for in the folder.
        const unfinished = error.match(/\.~gl[0-9a-f]{8}\.tmp/)
        const place = unfinished ? folder + (/[\\/]$/.test(folder) ? "" : folder.includes("\\") ? "\\" : "/") + unfinished[0]
            : displayNames.of(Qt.platform.os === "windows" ? (destination || "").replace(/\//g, "\\") : destination || "") // with its name, which can have a number
        if (error.startsWith("SourceUnknown"))
            return qsTr("The original couldn't be checked after copying. The copy is “%1”. Check the original before you delete anything.").arg(place)
        if (error.startsWith("CopyUnconfirmed") && unfinished)
            return qsTr("The original wasn't found or couldn't be checked, and the copy couldn't get its own name. It's “%1”. Rename it to keep it.").arg(place)
        if (error.startsWith("CopyInUse"))
            return qsTr("Another program is using the new copy, so it couldn't be finished. It's “%1”. The original is unchanged. Delete the copy when the other program is done.").arg(place)
        if (error.startsWith("InUse")) return qsTr("Another program was using the new copy, so it was removed. The original is unchanged. Try again.")
        if (error.startsWith("CopyUnconfirmed"))
            return qsTr("The copy “%1” couldn't be confirmed, so nothing was removed. Check it before you delete anything.").arg(place)
        if (error.startsWith("CopyNotChecked"))
            return qsTr("The copy is complete, but Glancelot couldn't check whether it was saved, and couldn't remove it. It's “%1”. The original is unchanged. Check the copy before you delete anything.").arg(place)
        if (error.startsWith("CopyNotSaved"))
            return qsTr("The drive reported an error when the copy was saved, so the copy may be damaged. It couldn't be removed. It's “%1”. The original is still where it was. Keep that one.").arg(place)
        if (error.startsWith("CopyStays"))
            return qsTr("Glancelot stopped before the copy was finished and checked, and couldn't remove it. It's “%1”. The original is still where it was. Keep that one.").arg(place)
        if (error.startsWith("CopyDiffers") || error.startsWith("CopyNotCompared")) {
            const said = [error.startsWith("CopyDiffers") ? qsTr("What's at the original place now isn't what was copied. The copy was left there, because it may be all that is left of the file. It's “%1”.").arg(place)
                                                          : qsTr("The original and its copy couldn't be compared, so the copy was left there. It's “%1”.").arg(place)]
            if (error.includes(": NotSaved")) said.push(qsTr("The drive reported an error when the copy was saved, so the copy may be damaged."))
            if (unfinished) said.push(qsTr("It has a temporary name. Rename it to use it."))
            said.push(qsTr("Check both before you delete anything."))
            return said.join(" ")
        }
        if (error.startsWith("CopyLeft")) return qsTr("It wasn't fully copied, and the unfinished copy couldn't be removed. It's “%1”.").arg(place)
        if (error.startsWith("ChangedCopyLeft"))
            return qsTr("It changed after you confirmed, so it was left in place. An older copy couldn't be removed. Check “%1” for it.").arg(folder)
        if (error.startsWith("PartialLeftSourceGone"))
            return qsTr("It wasn't fully copied, and the original wasn't found. The unfinished copy couldn't be removed. Check “%1” for it.").arg(place)
        if (error.startsWith("PartialLeft"))
            return qsTr("It wasn't fully copied, and the original couldn't be checked. The unfinished copy couldn't be removed. Check “%1” for it.").arg(place)
        if (error.startsWith("InterruptedSourceGone")) return qsTr("It wasn't fully copied, so the unfinished copy was removed. The original wasn't found.")
        if (error.startsWith("Interrupted")) return qsTr("It wasn't fully copied, so the unfinished copy was removed. The original couldn't be checked.")
        if (error.startsWith("Unreadable")) return qsTr("It couldn't be read.")
        if (error.startsWith("Changed: it changed while it was being copied")) return qsTr("It changed while it was being copied, so it wasn't copied. Try again.")
        if (error.startsWith("Changed")) return resultIsMove ? qsTr("It changed after you confirmed, so it was left in place.") : qsTr("It changed after you confirmed, so it wasn't copied.")
        if (error.startsWith("UnsupportedPath")) return rejectionText("unsupportedPath")
        if (error.startsWith("TargetTooLong")) return rejectionText("targetTooLong")
        if (error.startsWith("SidecarKept: "))
            return error.length > 13 ? qsTr("It stays, because “%1” may need it.").arg(displayNames.of(error.substring(13))) : qsTr("It stays, because none of its photos was moved.")
        if (error.startsWith("SidecarCopied: "))
            return error.length > 15 ? qsTr("It was copied and also stays, because “%1” may need it.").arg(displayNames.of(error.substring(15))) : qsTr("It was copied and also stays, because its folder couldn't be read again.")
        if (error.startsWith("TargetInsideTooLong")) return qsTr("The path of something in it would be too long there. Shorten a folder name in it, or choose a folder with a shorter path, then try again.")
        if (error.startsWith("Missing")) return qsTr("It no longer exists.")
        if (error.startsWith("DestinationChanged")) return qsTr("Skipped because the destination changed after you confirmed.")
        if (error.startsWith("DestinationShares: ") && error.toLowerCase().endsWith(".xmp"))
            return (resultIsMove ? qsTr("Skipped, because “%1” came into the folder after you confirmed, and the file would show those ratings. Cut it and paste again to choose.")
                                 : qsTr("Skipped, because “%1” came into the folder after you confirmed, and the file would show those ratings. Paste again to choose.")).arg(displayNames.of(error.substring(19)))
        if (error.startsWith("DestinationShares: "))
            return (resultIsMove ? qsTr("Skipped, because “%1” came into the folder after you confirmed, and the two would share their ratings. Cut it and paste again to choose.")
                                 : qsTr("Skipped, because “%1” came into the folder after you confirmed, and the two would share their ratings. Paste again to choose.")).arg(displayNames.of(error.substring(19)))
        if (error.startsWith("InsideItself")) return qsTr("A folder can't be copied or moved into itself.")
        if (error.startsWith("BrokenLink")) return qsTr("It's a link to something that no longer exists, so it was skipped.")
        if (error.startsWith("LinkKept: a link inside a copied folder")) return qsTr("It's a link to a folder, so it wasn't copied.")
        if (error.startsWith("LinkKept")) return qsTr("It's a link to a folder, so it was left where it was.")
        if (error.startsWith("LinkUnknown")) return qsTr("Glancelot couldn't check whether it's a link to another folder, so it was left where it was. You can copy it instead.")
        if (error.startsWith("Loop")) return qsTr("It leads back to a folder it's in, so it was skipped.")
        if (error.startsWith("TooDeep")) return qsTr("Its folders are nested too deeply.")
        if (error.startsWith("Cancelled")) return qsTr("Stopped before it finished. The original is unchanged.")
        // A folder that was moved in part says what stopped the rest.
        if (error.startsWith("Incomplete: FolderNotSaved")) return qsTr("Not everything in this folder was moved, because the destination folder couldn't be saved to the disk. The rest is still where it was. You can copy the rest there instead. To move it there, free some space if the drive is full, then restart Glancelot.")
        if (error.startsWith("Incomplete: CannotConfirm")) return qsTr("Not everything in this folder was moved, because this drive can't confirm that files are saved. You can copy the rest there instead.")
        if (error.startsWith("Incomplete: FolderNotChecked")) return qsTr("Not everything in this folder was moved, because Glancelot couldn't check whether the destination folder is saved. You can try again, or copy the rest there instead.")
        if (error.startsWith("Incomplete: NotRecorded"))
            return resultIsMove ? qsTr("Not everything in this folder was moved, because Glancelot could no longer record the change.")
                                : qsTr("Not everything in this folder was copied, because Glancelot could no longer record the change.")
        if (stoppedAtFolder(error)) return qsTr("Not everything in this folder was moved, because the folder was replaced or couldn't be checked. Check both folders before you delete anything.")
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
        return displayNames.of(error)
    }
    // Whether a move stopped partway because the folder isn't known to be the same one any more.
    function stoppedAtFolder(error) { return /^Incomplete: (Missing|Unreadable|Changed|LinkKept|LinkUnknown)/.test(error) }
    // Whether a failure says nothing certain about where its original is now.
    function originalUncertain(error) { return stoppedAtFolder(error) || /^(Missing|Unreadable|Interrupted|PartialLeft|CopyUnconfirmed|CopyDiffers|CopyNotCompared)/.test(error) }
    // ---- Closing the window while files are being copied, moved or taken to the Recycle Bin (F-114): it asks first, and stopping
    // happens with the window still there, so nothing freezes and what couldn't be cleaned up can still be shown.
    // A rename or a new folder is one step that can't be stopped. So when nothing else runs, the window closes by itself as soon as
    // that is done, unless it failed.
    // What is still to be read is shown before the window goes, too: "waiting". The second close then goes through.
    property string closePhase: "" // "" | "asking" | "stopping" | "waiting"
    property bool stopIsSlow: false // stopping has taken a while: the drive may not answer, so closing anyway is offered
    property bool closeWhenDone: false  // only a rename or a new folder was running when the question came up
    property bool closeAnyway: false
    readonly property bool stillChecking: closePhase === "asking" && closeWhenDone && phase === "planning" // a paste, so closing waits for that too
    readonly property bool working: (!!service && service.active) || fileOperations.busy || (!!renameFlow && renameFlow.running) || stillChecking
    property int shownAs: Window.Windowed // how the window was shown before it was minimized
    Connections {
        target: flow.host
        function onModalOpenChanged() { if (flow.confirmWaits) Qt.callLater(flow.showConfirm) }
        function onVisibilityChanged() { if (flow.host.visibility !== Window.Minimized && flow.host.visibility !== Window.Hidden) flow.shownAs = flow.host.visibility }
    }
    onWorkingChanged: Qt.callLater(workChanged) // after the batch's own report, which may open a list of what went wrong
    function mayClose() {
        if (closeAnyway || (closePhase === "stopping" && stopIsSlow)) return true
        if (!working) {
            const unread = (resultsWait && needsAttention) || (!!trashFlow && trashFlow.resultsWait && trashFlow.needsAttention)
            if (closePhase === "waiting" || (!unread && waitingText().length === 0)) return true
            if (closePhase === "") ask("waiting")
        } else if (closePhase === "" || closePhase === "waiting") {
            closeWhenDone = !service.active && !fileOperations.busy
            renameFlow.endedBadly = false
            ask("asking")
        }
        return false
    }
    function ask(phase) {
        closePhase = phase
        stopIsSlow = false
        if (host.visibility === Window.Minimized) host.visibility = shownAs // so the question can be seen
        closeDialog.open()
    }
    // What nobody has read yet, because a dialog is open.
    function waitingText() {
        const all = [renameFlow ? renameFlow.waitingText : "", trashFlow ? trashFlow.waitingText : ""]
        if (confirmWaits && phase === "confirm") all.push(isMove ? qsTr("What you pasted last wasn't moved yet.") : qsTr("What you pasted last wasn't copied yet."))
        return all.filter(text => text.length > 0).join("\n")
    }
    function stopAndClose() {
        closePhase = "stopping"
        if (confirmDialog.visible) confirmWaits = false // it stays as it is, in case the window does
        else if (phase !== "") { discardPlan(); renameFlow.tellLater(isMove ? qsTr("What you pasted last wasn't moved.") : qsTr("What you pasted last wasn't copied."), false) } // to read if the window stays, maybe after the results of an earlier one
        slowStop.restart()
        service.cancel()
        trashFlow.stopRunning()
        trashFlow.dropOffer()
        workChanged() // it may have finished just now
    }
    function workChanged() {
        if (working || closePhase === "" || closePhase === "waiting") return
        const leaving = closePhase === "stopping" || closeWhenDone
        // Stop was the answer, so what it left undone needs no word. Anything else that went wrong is shown before the window goes.
        const said = !needsAttention && !trashFlow.needsAttention && !renameFlow.endedBadly && waitingText().length === 0
        closePhase = ""
        closeDialog.close()
        if (leaving && said) host.close()
    }
    function closeNow() {
        closeAnyway = true
        host.close()
        closeAnyway = false
    }
    // What is still renamed or created, or waits for that, by name.
    function stillRunning() {
        const all = []
        if (renameFlow && renameFlow.runningItem.length > 0) all.push(host.fillText(qsTr("“%1” is still being renamed."), [renameFlow.runningItem]))
        if (renameFlow && renameFlow.runningFolder.length > 0) all.push(host.fillText(qsTr("The folder “%1” is still being created."), [renameFlow.runningFolder]))
        if (renameFlow && renameFlow.waitingItem.length > 0) all.push(host.fillText(qsTr("“%1” is waiting to be renamed."), [renameFlow.waitingItem]))
        if (renameFlow && renameFlow.waitingFolder.length > 0) all.push(host.fillText(qsTr("The folder “%1” is waiting to be created."), [renameFlow.waitingFolder]))
        if (stillChecking) all.push(qsTr("The items you pasted are still being checked."))
        return all.join(" ")
    }
    function closeTitle() {
        if (closePhase === "stopping") return qsTr("Stopping…")
        if (closePhase === "waiting") return qsTr("Close Glancelot?")
        if (!closeWhenDone) return qsTr("Stop and close Glancelot?")
        const renames = !!renameFlow && renameFlow.runningItem.length + renameFlow.waitingItem.length > 0
        const folders = !!renameFlow && renameFlow.runningFolder.length + renameFlow.waitingFolder.length > 0
        return renames === folders ? qsTr("Still working") : renames ? qsTr("Still renaming") : qsTr("Still creating a folder")
    }
    // The question, and what waits behind it: "Close anyway" would be the end of that.
    function closeText() {
        const all = closePhase === "waiting" ? [] : [questionText()]
        if (renameFlow) all.push(renameFlow.strandedText)
        all.push(waitingText())
        if (resultsWait) all.push(resultsDialog.title + ".")
        if (trashFlow && trashFlow.resultsWait) all.push(trashFlow.resultsTitle + ".")
        return all.filter(text => text.length > 0).join("\n")
    }
    function questionText() {
        const names = stillRunning()
        const transfers = !!service && service.active
        const onlyNames = names.length > 0 && !transfers && !fileOperations.busy // whatever ran beside them has ended
        if (closeWhenDone && !renameFlow.running) return (names + " " + qsTr("Glancelot closes as soon as this is done.")).trim()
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
                if (id === "copy-selection") flow.markCopySeen(targets, flow.host.actionSeen())
                else if (flow.markCutSeen(targets, flow.host.actionSeen()) && !(flow.host.paneAvailable("grid") && targets.some(path => fileGrid.rowOf(path) >= 0))) // no tile shows it
                    flow.noticeRequested(qsTr("Cut. Open another folder and paste to move it there."))
            } else if (id === "paste") {
                let dest = viewer.directory.length > 0 ? viewer.directory : fileGrid.directory
                const treeFolder = flow.treePane.currentSelectedFolder()
                if (flow.host.focusRegion === "tree" && treeFolder.length > 0) dest = treeFolder
                if (dest.length > 0) flow.paste(dest)
            }
        }
    }

    Connections {
        target: flow.service
        function onClipboardChanged() { if (!flow.service.hasClipboardTargets) fileClipboard.forget() } // the cut is spent: no other program finds it either
        function onActiveChanged() { // a paste that was still being checked has started, so there is something to stop now
            if (!flow.service.active || !(flow.closePhase === "waiting" || (flow.closePhase === "asking" && flow.closeWhenDone))) return
            flow.closeWhenDone = false
            flow.closePhase = "asking"
            closeDialog.noteNewButtons()
        }
        function onTransferPlanReady(id, plan) {
            if (flow.confirmedId !== 0 && plan.replaces === flow.confirmedId) { flow.offerAgain(id, plan); return }
            if (id !== flow.planId) return
            progressDelayTimer.stop()
            const first = flow.phase === "planning"
            flow.summary = plan
            if (plan.scope === "sidecars") { flow.onlyRatings = !plan.otherCompanions; flow.takesRatings = flow.along(plan) > 0 }
            flow.phase = "confirm"
            flow.replanning = false
            if (flow.closePhase === "stopping") return // nothing starts any more
            if (first && flow.alreadyHere(plan)) {
                flow.noticeRequested(plan.rejected.length === 1 ? qsTr("It's already in this folder.") : qsTr("These items are already in this folder."))
                flow.discardPlan() // what was cut stays cut, for pasting somewhere else
                confirmDialog.close()
                return
            }
            if (first && (flow.nothingToDecide(plan) || flow.onlyDuplicatesHere(plan))) {
                flow.keepBoth = true
                if (!flow.needsAgreement && !flow.request.old) { flow.confirmPlan(true); return }
            }
            if (!confirmDialog.visible || closeDialog.visible) { flow.openConfirm(); return }
            // Not destructive, so the action holds the focus once it can act; a scope change leaves focus on the choice.
            if (first && flow.canConfirm && !flow.needsAgreement && !flow.unanswered) confirmAction.forceActiveFocus(Qt.TabFocusReason)
        }
        function onItemFinished(source, destination, success, error) {
            if (!flow.awaitingBatch) return
            // An error of the drive is the reason to give, whether it came before or after a milder one.
            if (/^((SavedUnconfirmed: |Incomplete: )?FolderNotSaved|Could not save the copy|CopyNotSaved|Copy(Differs|NotCompared): NotSaved)/.test(error)) flow.unconfirmedAfterError = true
            if (success && error.startsWith("SavedUnconfirmed")) { // done all the same, and said once
                flow.unconfirmed = true
                error = ""
            }
            const pasted = !!flow.batchItems[source]
            flow.ended[source] = success
            const incomplete = error.startsWith("Incomplete")
            if (pasted) {
                if (success) ++flow.transferredCount
                if (incomplete) flow.someIncomplete = true
            } else if ((incomplete && !flow.originalUncertain(error)) || error.startsWith("SourceKept: the original folder") || error.startsWith("SourceUnknown: the original folder")) return // the pasted folder around it says so
            const row = { name: flow.leaf(source), path: source, destination: destination, error: error, warning: success, incomplete: incomplete }
            if (!success) flow.failures = flow.failures.concat([row])
            else {
                if (error.length > 0) flow.warnings = flow.warnings.concat([row])
            }
        }
        function onBatchFinished(id, succeeded, failed) {
            viewer.culling.reserve("transfer", []) // there is one batch at a time
            if (!flow.awaitingBatch) return
            flow.awaitingBatch = false
            flow.confirmedId = 0
            // Cancelled before it began: what was cut stays cut.
            if (flow.cutSpent && flow.batchTotal > 0 && flow.transferredCount + flow.results.length === 0) flow.cutAgain()
            flow.cutSpent = false
            const rows = flow.batchRows.filter(t => t.alongside)
            flow.batchRows = []
            // Stopped between a photo and its .xmp file: nobody sees that the two are apart, so it is said.
            const apart = rows.filter(t => flow.ended[t.path] === undefined && flow.ended[t.requestedBy])
            flow.failures = flow.failures.concat(apart.map(t => ({ name: t.name, path: t.path, destination: "", error: "Cancelled", warning: false, incomplete: false })))
            // What the question would have said, if there had been one.
            const copied = flow.noQuestion ? rows.filter(t => t.copied && flow.ended[t.path]) : []
            if (flow.results.length > 0 || flow.unconfirmed) flow.warnings = flow.warnings.concat(copied.map(t => ({ name: t.name, path: t.path, destination: "", error: "SidecarCopied: " + t.neededBy, warning: true, incomplete: false })))
            if (flow.results.length > 0) flow.openResults() // a clean batch needs no word beyond the progress it showed
            else if (flow.unconfirmed) flow.noticeRequested(flow.unconfirmedText) // the dialog has a line for it, which stays
            else if (copied.length > 0)
                flow.trashFlow.showNotice(copied.length === 1 ? qsTr("“%1” was copied and also stays, because another file may need it.").arg(displayNames.of(copied[0].name))
                    : qsTr("%1 .xmp files were copied and also stay, because other files may need them.").arg(copied.length.toLocaleString(Qt.locale(), "f", 0)), "warning")
        }
    }

    Timer { // a slow plan: quiet progress, with Cancel, in the dialog that may then have nothing to ask
        id: progressDelayTimer
        onTriggered: if (flow.phase === "planning") flow.openConfirm()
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
        initialFocus: flow.canConfirm && !flow.needsAgreement && !flow.unanswered ? confirmAction : cancelAction
        message: flow.phase === "confirm" ? [transferUnrecorded.said, transferOrigin.text, transferDestination.text, flow.mayShare ? collisionText.text : ""].filter(text => text.length > 0).join(" ") : ""
        title: {
            const n = flow.items || flow.targets.length
            if (flow.phase === "confirm" && (n === 0 || flow.destinationMissing)) return flow.isMove ? qsTr("Nothing can be moved") : qsTr("Nothing can be copied")
            if (flow.isMove) return n === 1 ? qsTr("Move this item here?") : flow.phase === "confirm" ? qsTr("Move %L1 items here?").arg(n) : qsTr("Move these items here?")
            return n === 1 ? qsTr("Copy this item here?") : flow.phase === "confirm" ? qsTr("Copy %L1 items here?").arg(n) : qsTr("Copy these items here?")
        }
        onClosed: { progressDelayTimer.stop(); flow.discardPlan(); if (!resultsDialog.visible) flow.flowClosed() }
        body: transferBody
        contentItem: ColumnLayout {
          spacing: Theme.gapMd
          RenameFlow.NoticeSubject {
            id: transferSubject
            objectName: "transferSubject"
            readonly property var first: flow.namedTargets.length > 0 ? flow.namedTargets[0] : null
            readonly property int others: flow.items - 1
            // Everything there is to say about the item is said here.
            readonly property bool complete: visible && !cut && others === 0 && !!first && !flow.renamed[first.path]
            visible: flow.compactHeight && transferUnrecorded.text.length > 0
            name: first ? first.name : ""
            iconName: first && first.kind === "folder" ? "folder" : "file"
            more: others > 0 ? qsTr("and %L1 more").arg(others) : ""
            place: transferDestination.text
            Layout.fillWidth: true
          }
          UiDialog.Body {
            id: transferBody
            Layout.fillWidth: true
            Layout.fillHeight: true
            RowLayout {
                objectName: "transferPlanning"
                visible: flow.phase === "planning"
                spacing: Theme.gapSm
                UiIcon { name: "spinner"; color: Theme.muted }
                Label { textFormat: Text.PlainText; text: qsTr("Checking the selected items…"); color: Theme.muted; font.pixelSize: Theme.textBody; Layout.fillWidth: true }
            }
            RenameFlow.UnrecordedNotice { // first, so that it's in sight in a short window
                id: transferUnrecorded
                objectName: "transferUnrecorded"
                text: flow.unrecordedText
                held: flow.held ? qsTr("Not moved yet.") : ""
                live: confirmDialog.opened
            }
            Rectangle { // what is named, and where a colliding item would land
                objectName: "transferTargets"
                visible: flow.phase === "confirm" && flow.namedTargets.length > 0 && !transferSubject.complete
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
                                text: displayNames.of(modelData.name)
                                elide: Text.ElideMiddle
                                color: Theme.text
                                font.pixelSize: Theme.textBody
                                Layout.fillWidth: true
                            }
                            Label {
                                textFormat: Text.PlainText
                                objectName: "transferRenamedTo"
                                visible: text.length > 0
                                text: [flow.renamed[modelData.path] ? qsTr("as %1").arg(displayNames.of(flow.renamed[modelData.path])) : "", modelData.copied ? qsTr("a copy, it also stays") : ""].filter(part => part).join(", ")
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
            Caption { // a cut from before this visit: the person may have forgotten where from
                id: transferOrigin
                objectName: "transferOrigin"
                visible: flow.phase === "confirm" && text.length > 0
                text: flow.request && flow.request.old ? qsTr("From %1").arg(displayNames.of(flow.folderOf(flow.request.paths[0]))) : ""
                wrapMode: Text.WrapAnywhere
            }
            Caption {
                id: transferDestination
                objectName: "transferDestination"
                visible: flow.phase === "confirm" && !transferSubject.complete
                text: flow.destinationMissing ? qsTr("This folder no longer exists: %1").arg(displayNames.of(flow.summary.destination))
                                              : qsTr("To %1").arg(flow.summary ? displayNames.of(flow.summary.destination) : "")
                wrapMode: Text.WrapAnywhere
            }
            AssetCompanions {
                id: companions
                summary: flow.summary
                scope: flow.scope
                fileScope: flow.onlyRatings ? "file" : "sidecars"
                assetScope: flow.onlyRatings ? "sidecars" : "asset"
                fileLabel: flow.takesRatings && !flow.onlyRatings ? qsTr("Only the selected files, with their ratings") : qsTr("Only the selected files")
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
                    id: collisionText
                    objectName: "transferCollisionText"
                    textFormat: Text.PlainText
                    readonly property var first: flow.collisions.find(c => c.sharedWith !== undefined) // the one that the answer is about
                    readonly property string other: first ? first.sharedWith[0] || first.ratings : "" // what it would share them with
                    readonly property bool more: flow.collisions.length > 1
                    text: first && first.arriving ? flow.host.fillText(more ? qsTr("Files from different folders have the same name, such as “%1” and “%2”.")
                                                                            : qsTr("“%1” and “%2” are from different folders and have the same name."), [displayNames.of(other), displayNames.of(first.arriving)])
                        : first && more ? qsTr("Files with the same name are already in this folder, such as “%1”.").arg(displayNames.of(other))
                        : first && first.ratings && other !== first.ratings ? flow.host.fillText(qsTr("“%1”, the ratings of “%2”, is already in this folder."), [displayNames.of(first.ratings), displayNames.of(other)])
                        : !more && flow.collisions.length > 0 ? qsTr("“%1” is already in this folder.").arg(displayNames.of(first ? other : flow.collisions[0].name))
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
                    objectName: "transferShare"
                    visible: flow.mayShare
                    text: qsTr("Same photo: share the ratings")
                    ButtonGroup.group: collisionGroup
                    checked: flow.sharing && flow.answered
                    tabStop: checked || flow.unanswered
                    onClicked: flow.answer(true, true)
                    Keys.onReturnPressed: event => event.accepted = true // on some desktops Enter presses a button; this one takes a decision
                    Keys.onEnterPressed: event => event.accepted = true
                }
                UiRadioButton {
                    objectName: "transferKeepBoth"
                    text: flow.mayShare ? qsTr("Different photos: give new names") : flow.scope === "asset" || flow.items < flow.targets.length ? qsTr("Keep both, renaming what's copied so each set stays together") : qsTr("Keep both, renaming what's copied")
                    ButtonGroup.group: collisionGroup
                    checked: flow.keepBoth && !flow.sharing && !flow.unanswered
                    onClicked: flow.answer(true, false)
                }
                UiRadioButton {
                    objectName: "transferSkip"
                    text: flow.mayShare ? qsTr("Skip") : flow.scope === "asset" || flow.items < flow.targets.length ? qsTr("Skip each set with a name already here") : qsTr("Skip these files")
                    ButtonGroup.group: collisionGroup
                    checked: !flow.keepBoth && !flow.unanswered
                    onClicked: flow.answer(false, false)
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
                        Label { textFormat: Text.PlainText; text: displayNames.of(modelData.name); elide: Text.ElideMiddle; color: Theme.text; font.pixelSize: Theme.textBody; Layout.fillWidth: true }
                        Caption { text: flow.rejectionText(modelData.reason, modelData.path, modelData.neededBy) + (modelData.sidecars ? " " + qsTr("Its ratings stay with it: %1.").arg(displayNames.of(modelData.sidecars)) : "") }
                    }
                }
                Caption { visible: flow.rejected.length > flow.shownNames; text: qsTr("and %L1 more").arg(flow.rejected.length - flow.shownNames) }
            }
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
                text: flow.needsAgreement ? qsTr("Move anyway") : flow.isMove ? qsTr("Move here") : qsTr("Copy here")
                enabled: flow.canConfirm && !flow.unanswered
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
        readonly property bool harmless: flow.closePhase === "waiting" || (!stopping && flow.closeWhenDone) // nothing is stopped, and waiting is the better answer
        title: flow.closeTitle()
        closable: !stopping
        closePolicy: stopping ? Popup.NoAutoClose : Popup.CloseOnEscape
        onVisibleChanged: {
            if (flow.trashFlow) flow.trashFlow.questionOpen = visible
            if (flow.renameFlow) flow.renameFlow.questionOpen = visible
        }
        // It is read when it opens. After that, each line that is new is spoken.
        property var heard: []
        onOpened: heard = message.split("\n")
        onMessageChanged: Qt.callLater(sayNew)
        function sayNew() {
            if (!opened) return
            const lines = message.split("\n")
            const added = lines.filter(line => !heard.includes(line))
            heard = lines
            if (added.length > 0) closeLabel.Accessible.announce(added.join(" "))
        }
        onClosed: {
            slowStop.stop()
            flow.closePhase = ""
            // What waited behind this question.
            flow.showResults()
            flow.showConfirm()
            if (!flow.modal) flow.flowClosed()
        }
        message: flow.closeText()
        contentItem: UiDialog.Body {
            Caption {
                id: closeLabel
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
                text: closeDialog.harmless ? qsTr("Keep Glancelot open") : qsTr("Keep running")
                onClicked: closeDialog.close()
            },
            UiButton {
                objectName: "closeStop"
                visible: !closeDialog.stopping || flow.stopIsSlow
                variant: closeDialog.harmless ? "outline" : "primary"
                text: closeDialog.stopping || closeDialog.harmless ? qsTr("Close anyway") : qsTr("Stop and close")
                Layout.maximumWidth: implicitWidth
                onClicked: { if (closeDialog.stopping || closeDialog.harmless) flow.closeNow(); else flow.stopAndClose() }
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
            const all = flow.results.length
            return flow.resultIsMove ? (all === 1 ? qsTr("Moved, with 1 thing to check") : qsTr("Moved, with %L1 things to check").arg(all))
                                     : (all === 1 ? qsTr("Copied, with 1 thing to check") : qsTr("Copied, with %L1 things to check").arg(all))
        }
        onVisibleChanged: if (flow.trashFlow) flow.trashFlow.otherResults = visible
        onClosed: { if (flow.trashFlow) flow.trashFlow.showWaiting(); flow.flowClosed() } // its results may have waited for these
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
            footer: flow.untransferredCount > 0 && !flow.failures.some(f => flow.originalUncertain(f.error) || f.error.startsWith("Incomplete: NotRecorded")) ? stillThere : null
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
                    Label { textFormat: Text.PlainText; text: displayNames.of(modelData.name); elide: Text.ElideMiddle; color: Theme.text; font.pixelSize: Theme.textBody; font.weight: Font.Medium; Layout.fillWidth: true }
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
