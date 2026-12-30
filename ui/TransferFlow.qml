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
    function confirmPlan() {
        if (!canConfirm || summary.id !== planId) return
        const wasMove = isMove
        const pasted = request.paths
        // Collision policies: 0 skip, 2 keep both. Overwrite arrives with the operation journal.
        if (!service.confirmTransfer(planId, keepBoth ? 2 : 0)) {
            noticeRequested(service.active ? qsTr("Wait for the current copy or move to finish.") : qsTr("That list is out of date. Paste again."))
            discardPlan() // with no dialog open (a paste that ran straight through), nothing else would let the plan go
            confirmDialog.close()
            return
        }
        planId = 0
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
        if (wasMove && sameList(clipboardPaths, pasted)) { service.clearClipboard(); clipboardPaths = [] }
        phase = ""
        confirmDialog.close()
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
    property string closePhase: "" // "" | "asking" | "stopping"
    property bool stopIsSlow: false // stopping has taken a while: the drive may not answer, so closing anyway is offered
    readonly property bool working: (!!service && service.active) || fileOperations.busy
    property int shownAs: Window.Windowed // how the window was shown before it was minimized
    Connections {
        target: flow.host
        function onVisibilityChanged() { if (flow.host.visibility !== Window.Minimized && flow.host.visibility !== Window.Hidden) flow.shownAs = flow.host.visibility }
    }
    onWorkingChanged: Qt.callLater(workChanged) // after the batch's own report, which may open a list of what went wrong
    function mayClose() {
        if (!working || (closePhase === "stopping" && stopIsSlow)) return true
        if (closePhase === "") {
            closePhase = "asking"
            stopIsSlow = false
            if (host.visibility === Window.Minimized) host.visibility = shownAs // so the question can be seen
            closeDialog.open()
        }
        return false
    }
    function stopAndClose() {
        closePhase = "stopping"
        slowStop.restart()
        service.cancel()
        trashFlow.stopRunning()
        workChanged() // it may have finished just now
    }
    function workChanged() {
        if (working || closePhase === "") return
        const stopping = closePhase === "stopping"
        closePhase = ""
        closeDialog.close()
        // Stop was the answer, so what it left undone needs no word. Anything else that went wrong is shown before the window goes.
        const mine = resultsDialog.visible && results.some(r => !r.error.startsWith("Cancelled") && !r.incomplete)
        if (stopping && !mine && !trashFlow.needsAttention) host.close()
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
                flow.confirmPlan()
                return
            }
            if (!confirmDialog.visible) { confirmDialog.open(); return }
            // Not destructive, so the action holds the focus once it can act; a scope change leaves focus on the choice.
            if (first && flow.canConfirm) confirmAction.forceActiveFocus(Qt.TabFocusReason)
        }
        function onItemFinished(source, destination, success, error) {
            if (!flow.awaitingBatch) return
            // An error of the drive is the reason to give, whether it came before or after a milder one.
            if (/^((SavedUnconfirmed: |Incomplete: )?FolderNotSaved|Could not save the copy)/.test(error)) flow.unconfirmedAfterError = true
            if (success && error.startsWith("SavedUnconfirmed")) { // done all the same, and said once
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
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(480, (parent ? parent.width : 480) - 2 * Theme.gapLg)
        readonly property real maximumBody: (parent ? parent.height : 600) - 2 * Theme.gapLg - topPadding - bottomPadding - implicitHeaderHeight - Theme.controlHeight - Theme.gapLg - 8
        title: {
            const n = flow.targets.length
            if (flow.phase === "confirm" && (n === 0 || flow.destinationMissing)) return flow.isMove ? qsTr("Nothing can be moved") : qsTr("Nothing can be copied")
            if (flow.isMove) return n === 1 ? qsTr("Move this item here?") : flow.phase === "confirm" ? qsTr("Move %L1 items here?").arg(n) : qsTr("Move these items here?")
            return n === 1 ? qsTr("Copy this item here?") : flow.phase === "confirm" ? qsTr("Copy %L1 items here?").arg(n) : qsTr("Copy these items here?")
        }
        closePolicy: Popup.CloseOnEscape
        onOpened: (flow.canConfirm ? confirmAction : cancelAction).forceActiveFocus(Qt.TabFocusReason)
        onClosed: { progressDelayTimer.stop(); flow.discardPlan(); if (!resultsDialog.visible) flow.flowClosed() }
        ColumnLayout {
            anchors.fill: parent
            spacing: Theme.gapLg
            ScrollView {
                id: details
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(body.implicitHeight, Math.max(Theme.rowHeight * 2, confirmDialog.maximumBody))
                contentWidth: availableWidth
                clip: true
                ScrollBar.vertical: UiScrollBar {}
                ColumnLayout {
                    id: body
                    width: details.availableWidth
                    spacing: Theme.gapMd
                    RowLayout {
                        objectName: "transferPlanning"
                        visible: flow.phase === "planning"
                        spacing: Theme.gapSm
                        UiIcon { name: "spinner"; color: Theme.muted }
                        Label { textFormat: Text.PlainText; text: qsTr("Checking the selected items…"); color: Theme.muted; font.pixelSize: Theme.textBody; Layout.fillWidth: true }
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
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.gapSm
                Item { Layout.fillWidth: true }
                UiButton {
                    id: cancelAction
                    objectName: "transferCancel"
                    variant: "outline"
                    text: flow.phase === "confirm" && !flow.canConfirm && !flow.replanning ? qsTr("Close") : qsTr("Cancel")
                    onClicked: confirmDialog.close()
                }
                UiButton {
                    id: confirmAction
                    objectName: "transferConfirm"
                    visible: !(flow.phase === "confirm" && !flow.canConfirm && !flow.replanning)
                    variant: "primary"
                    ignoreKeyRepeat: true
                    text: flow.isMove ? qsTr("Move here") : qsTr("Copy here")
                    enabled: flow.canConfirm
                    Layout.maximumWidth: implicitWidth
                    onClicked: flow.confirmPlan()
                }
            }
        }
    }

    UiDialog {
        id: closeDialog
        objectName: "closeWhileWorking"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(440, (parent ? parent.width : 440) - 2 * Theme.gapLg)
        readonly property bool stopping: flow.closePhase === "stopping"
        title: stopping ? qsTr("Stopping…") : qsTr("Stop and close Glancelot?")
        closable: !stopping
        closePolicy: stopping ? Popup.NoAutoClose : Popup.CloseOnEscape
        onOpened: keepRunning.forceActiveFocus(Qt.TabFocusReason) // a held key keeps the work going
        onClosed: { slowStop.stop(); flow.closePhase = ""; if (!flow.modal) flow.flowClosed() }
        ColumnLayout {
            anchors.fill: parent
            spacing: Theme.gapLg
            Caption {
                objectName: "closeWhileWorkingText"
                color: Theme.text
                text: closeDialog.stopping
                    ? (!flow.stopIsSlow ? qsTr("Finishing the current step first.")
                       : flow.service && flow.service.active ? qsTr("The drive isn't answering. If you close now, an unfinished copy may be left in the new folder. Check it before you delete anything.")
                                                             : qsTr("The drive isn't answering. If you close now, check whether the last item reached the %1.").arg(flow.trashFlow.trashName))
                    : flow.service && flow.service.active
                    ? (flow.resultIsMove ? qsTr("Files are still being moved. If you stop, the ones already moved stay in the new folder, and the rest stay where they are.")
                                         : qsTr("Files are still being copied. If you stop, the copies already finished stay, and the unfinished one is removed."))
                    : qsTr("Items are still being moved to the %1. If you stop, the ones already there stay there, and the rest stay where they are.").arg(flow.trashFlow ? flow.trashFlow.trashName : "")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.gapSm
                Item { Layout.fillWidth: true }
                UiButton {
                    id: keepRunning
                    objectName: "closeKeepRunning"
                    visible: !closeDialog.stopping
                    variant: "outline"
                    text: qsTr("Keep running")
                    onClicked: closeDialog.close()
                }
                UiButton {
                    objectName: "closeStop"
                    visible: !closeDialog.stopping || flow.stopIsSlow
                    variant: "primary"
                    ignoreKeyRepeat: true
                    text: closeDialog.stopping ? qsTr("Close anyway") : qsTr("Stop and close")
                    Layout.maximumWidth: implicitWidth
                    onClicked: { if (closeDialog.stopping) flow.host.close(); else flow.stopAndClose() }
                }
            }
        }
    }

    UiDialog {
        id: resultsDialog
        objectName: "transferResults"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(520, (parent ? parent.width : 520) - 2 * Theme.gapLg)
        readonly property real maximumList: (parent ? parent.height : 600) - 2 * Theme.gapLg - topPadding - bottomPadding - implicitHeaderHeight - Theme.controlHeight - 120
        title: {
            const n = flow.untransferredCount
            if (n > 0 && flow.someIncomplete)
                return flow.resultIsMove ? (n === 1 ? qsTr("1 item wasn't fully moved") : qsTr("%L1 items weren't fully moved").arg(n))
                                         : (n === 1 ? qsTr("1 item wasn't fully copied") : qsTr("%L1 items weren't fully copied").arg(n))
            if (n > 0) return flow.resultIsMove ? (n === 1 ? qsTr("1 item wasn't moved") : qsTr("%L1 items weren't moved").arg(n))
                                                : (n === 1 ? qsTr("1 item wasn't copied") : qsTr("%L1 items weren't copied").arg(n))
            return flow.results.length === 1 ? qsTr("Moved, with 1 thing to check") : qsTr("Moved, with %L1 things to check").arg(flow.results.length)
        }
        onOpened: {
            closeResults.forceActiveFocus(Qt.TabFocusReason)
            if (flow.unconfirmed) closeResults.Accessible.announce(flow.unconfirmedText)
        }
        onClosed: flow.flowClosed()
        ColumnLayout {
            anchors.fill: parent
            spacing: Theme.gapMd
            Caption { // the whole outcome first, so a partial success reads as one
                objectName: "transferOutcome"
                text: flow.resultIsMove ? qsTr("%L1 of %L2 items were moved.").arg(flow.transferredCount).arg(flow.batchTotal)
                                        : qsTr("%L1 of %L2 items were copied.").arg(flow.transferredCount).arg(flow.batchTotal)
                color: Theme.text
            }
            ListView {
                id: failureList
                objectName: "transferFailures"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, Math.max(96, resultsDialog.maximumList))
                clip: true
                spacing: Theme.gapSm
                boundsBehavior: Flickable.StopAtBounds
                model: flow.results
                ScrollBar.vertical: UiScrollBar {}
                header: flow.unconfirmed ? unconfirmedLine : null // scrolls with the names, so Close stays in a small window
                Component {
                    id: unconfirmedLine
                    RowLayout {
                        objectName: "transferUnconfirmed"
                        width: failureList.width - Theme.gapSm
                        spacing: Theme.gapSm
                        onHeightChanged: failureList.positionViewAtBeginning() // it wraps after the list has placed itself
                        UiIcon { name: "alert"; color: Theme.text; Layout.alignment: Qt.AlignTop }
                        Caption { text: flow.unconfirmedText; color: Theme.text; bottomPadding: Theme.gapMd }
                    }
                }
                delegate: ColumnLayout {
                    required property var modelData
                    width: failureList.width - Theme.gapSm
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
            RowLayout {
                Layout.fillWidth: true
                Caption {
                    text: flow.untransferredCount > 0 && !flow.failures.some(f => flow.originalUncertain(f.error)) ? qsTr("Files that weren't transferred are still where they were.") : ""
                    Layout.alignment: Qt.AlignVCenter
                }
                UiButton { id: closeResults; objectName: "transferResultsClose"; variant: "primary"; text: qsTr("Close"); onClicked: resultsDialog.close() }
            }
        }
    }
}
