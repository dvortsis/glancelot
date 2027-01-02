import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// RENAME-01 (F018): Native modal dialogs for in-browser file/folder renaming and new folder creation.
// Enforces source safety (SYS-06): explicit target snapshot, instant inline validation, case-only rename
// handling, collision prevention, and atomic reconciliation across viewer, tree, and models.
Item {
    id: root
    property var host
    // The pane the new-folder command reads its target from.
    property var treePane
    property var mutationService

    readonly property bool modal: renameDialog.visible || newFolderDialog.visible

    // State for Rename Dialog
    property string renameTargetPath: ""
    property string renameParentDir: ""
    property string renameInitialName: ""
    property bool renameIsFolder: false
    property var renameValidation: ({ valid: false, error: "" })
    property string renameFailure: ""   // why the last attempt failed; the same name can be tried again
    property bool renameStranded: false // it failed halfway: the message says where the item is, so it stays until the dialog closes
    // A rename runs on a worker, and goes on when the dialog closes. So what runs is kept apart from what the dialog shows.
    property bool renameWaiting: false       // Rename was pressed, and the plan for this name isn't there yet
    property real renameRunning: 0           // the plan that is being carried out
    property string renameRunningPath: ""
    property bool renameRunningIsFolder: false
    property bool renameRunningShown: false  // by the dialog that is open
    readonly property bool renameBusy: renameWaiting || renameRunningShown
    property bool renameSlow: false          // for long enough to say so
    property string renameReasonSeen: ""     // of the notice that was on screen when "Rename anyway" was pressed
    property bool renameHeld: false          // a press has brought up the notice, or didn't count because of it: nothing was renamed
    readonly property string renameNotice: renamePlan && renamePlan.unrecorded ? renamePlan.unrecordedText : ""
    property var strandedReports: []         // [{path, folder, text}]: renames that stopped halfway after their dialog had closed
    // ASSET-GROUP: what the rename leaves behind, from a worker, and the choice. It starts the same every time, as a delete, a copy and a
    // move do: the file with its own .xmp files, which the grid doesn't show. Never remembered.
    property string renameScope: "sidecars"
    property bool onlyRatings: false         // nothing but these .xmp files belongs to it. As the last plan of that scope said
    property bool takesRatings: false
    property var renamePlan: null
    property var renameSeen
    property real renamePlanId: 0
    readonly property var renamePreviews: {
        const names = {}
        if (renameScope !== "file" && renamePlan) for (const row of renamePlan.renames) names[row.from] = row.to.split("/").pop()
        return names
    }
    readonly property bool renameRefused: renameScope === "asset" && !!renamePlan && renamePlan.refused
    readonly property bool renamePlanCurrent: !!renamePlan && renamePlan.id === renamePlanId
    // The name for an .xmp file is taken or too long. Said before the rename, as it is for the file's own name.
    readonly property string renameBlocked: renamePlanCurrent && !previewDelay.running && renamePlan.sidecarProblem ? renamePlan.sidecarProblem : ""
    // Whose ratings are shared under the new name. Nothing is asked: it may be what the person wants.
    readonly property string renameSharing: renamePlanCurrent && !renameStranded && renameValidation.valid && renamePlan.newName === renameField.text && renamePlan.sharing ? renamePlan.sharing : ""
    onRenameSharingChanged: if (renameSharing.length > 0 && !renameWaiting) renameSharingLabel.Accessible.announce(renameSharing)
    onRenameBlockedChanged: if (renameBlocked.length > 0 && !renameWaiting) renameErrorLabel.Accessible.announce(renameBlocked)
    readonly property bool renameAllowed: renameValidation.valid && renameField.text !== renameInitialName && !(renameScope === "asset") && !renameStranded
                                          && renameBlocked.length === 0

    // State for New Folder Dialog
    property string newFolderParentDir: ""
    property var newFolderValidation: ({ valid: false, error: "" })
    property string newFolderFailure: ""     // why the last attempt failed; the same name can be tried again
    property bool folderWaiting: false       // for an earlier folder, whose dialog has closed
    property real folderRunning: 0
    property string folderRunningParent: ""
    property string folderRunningName: ""
    property bool folderRunningShown: false
    readonly property bool folderBusy: folderWaiting || folderRunningShown
    property bool folderSlow: false
    // {reason, text}: the folder in the dialog couldn't be recorded. It goes with the dialog, so what is on screen is what the
    // journal said at the last press. As for a move, the person agrees once per reason and session; after that a small notice is enough.
    property var folderNotice: null
    property string agreedFolderReason: ""
    property string folderUnsaid: ""         // for that small notice, once the folder is there

    // For the question before the window closes: what is running or waits for its turn, by name, and whether something since then
    // didn't end well.
    readonly property bool running: renameRunning !== 0 || folderRunning !== 0 || renameWaiting || folderWaiting
    readonly property string runningItem: renameRunning !== 0 ? displayNames.of(leaf(renameRunningPath)) : ""
    readonly property string runningFolder: folderRunning !== 0 ? displayNames.of(folderRunningName) : ""
    readonly property string waitingItem: renameWaiting ? displayNames.of(leaf(renameTargetPath)) : ""
    readonly property string waitingFolder: folderWaiting ? displayNames.of(newFolderField.text) : ""
    property bool endedBadly: false
    // What still has to be read, and waits for the open dialog to close.
    readonly property string waitingText: strandedReports.map(r => r.text).concat(laterNotices.filter(n => n.keep).map(n => n.text)).join("\n")
    // What only the open dialog says: where the item is.
    readonly property string strandedText: renameDialog.visible && renameStranded ? renameFailure : ""
    property bool questionOpen: false        // the question about closing the window, which keeps the focus
    property var focusLater: null            // { dialog, item }: what gets it after that
    onQuestionOpenChanged: if (!questionOpen) Qt.callLater(giveFocusNow)
    property var laterNotices: []            // texts for when no dialog is open: { text, keep, group }

    signal flowClosed()
    // About something whose dialog has closed. `keep`: it asks for something, so it stays until it is closed. `group`: undefined, or as in
    // DeleteFlow.joinNotice()
    signal noticeRequested(string text, bool keep, var group)
    onRenameBusyChanged: if (!renameBusy) renameSlow = false
    onFolderBusyChanged: if (!folderBusy) folderSlow = false

    Connections {
        target: viewer
        function onViewCommand(id) {
            if (id === "rename") {
                const target = root.host.actionTarget().current
                if (target.length > 0) root.openRenameSeen(target, root.host.actionSeen())
                else root.host.nothingToTake()
            }
            else if (id === "new-folder") {
                let folder = ""
                const treeFolder = root.treePane.currentSelectedFolder()
                if (root.host.focusRegion === "tree" && treeFolder.length > 0) {
                    folder = treeFolder
                } else {
                    folder = viewer.directory.length > 0 ? viewer.directory : fileGrid.directory
                }
                if (folder.length > 0) {
                    root.openNewFolder(folder)
                }
            }
        }
    }

    function openRename(targetPath) { openRenameSeen(targetPath, undefined) }
    // `seen`: the file that was shown under this path (SeenFiles), which every preview of this dialog is compared with.
    function openRenameSeen(targetPath, seen) {
        if (!targetPath || targetPath.length === 0) return
        if (!mutationService) return

        renameSeen = seen
        renameTargetPath = targetPath.replace(/\\/g, "/")
        // Extract parent directory and name
        const cleanPath = renameTargetPath.replace(/\/+$/, "")
        const lastSlash = cleanPath.lastIndexOf("/")
        if (lastSlash < 0) return

        renameParentDir = cleanPath.substring(0, lastSlash)
        if (renameParentDir.length === 2 && renameParentDir.charAt(1) === ':') {
            renameParentDir += "/"
        }
        const fileName = cleanPath.substring(lastSlash + 1)
        renameInitialName = fileName

        renameScope = "sidecars"
        onlyRatings = takesRatings = false
        renamePlan = null
        renameStranded = false
        renameHeld = false
        renameWaiting = false
        renameRunningShown = false
        renameField.text = fileName
        renameFailure = ""
        renameValidation = mutationService.validateTargetName(renameParentDir, fileName, renameTargetPath)
        renameIsFolder = renameValidation.isFolder === true // a dot says nothing: folders have them, and files may not
        planPreview()
        renameDialog.open()
    }
    // The name of a file without its extension is what a rename changes.
    function selectBaseName() {
        const dot = renameIsFolder ? -1 : renameField.text.lastIndexOf(".")
        if (dot > 0) renameField.select(0, dot)
        else renameField.selectAll()
    }
    // What the service says about the name, and one mistake it can't know: a photo whose name was deleted up to the extension
    // would become a hidden file without a type. A file that had no name before its dot (".gitignore") may get another such name.
    function validateRename(name) {
        const result = mutationService.validateTargetName(renameParentDir, name, renameTargetPath)
        if (result.valid && !renameIsFolder && renameInitialName.lastIndexOf(".") > 0 && /^\s*\.[^.]*$/.test(name))
            return { valid: false, error: qsTr("Enter a name in front of the extension.") }
        return result
    }

    function openNewFolder(parentDirectory) {
        if (!parentDirectory || parentDirectory.length === 0) return
        if (!mutationService) return

        newFolderParentDir = parentDirectory.replace(/\\/g, "/")
        const suggested = mutationService.suggestNewFolderName(newFolderParentDir)
        folderWaiting = false
        folderRunningShown = false
        newFolderFailure = ""
        folderNotice = null
        newFolderField.text = suggested
        newFolderValidation = mutationService.validateTargetName(newFolderParentDir, suggested)
        newFolderDialog.open()
    }

    property int renameMarks: 0
    Connections {
        target: viewer.culling
        function onMarksSettled(id, now) {
            if (id !== root.renameMarks) return
            root.renameMarks = 0
            if (renameDialog.visible) root.planPreview()
        }
    }
    function planPreview() {
        previewDelay.stop()
        // C2B: after the marks of this item have been written. Else they would end up beside the old name.
        renamePlanId = 0
        renameMarks = viewer.culling.settle([renameTargetPath], "", false)
        if (renameMarks !== 0) return
        renamePlanId = mutationService.planRename(renameTargetPath, renameField.text, renameScope, renameSeen)
    }
    function setRenameScope(next) {
        if (next === renameScope || renameBusy) return
        renameScope = next
        if (!renameStranded) renameFailure = "" // it was about the other choice
        planPreview()
    }

    // `agreed`: by the button that says "Rename anyway". Enter in the name never agrees to the notice.
    function executeRename(agreed) {
        if (renameScope === "asset") return // refused, with the reason on screen, until the operation journal lands
        if (!renameValidation.valid || renameField.text === renameInitialName) {
            renameDialog.close()
            return
        }
        if (renameBusy || renameStranded) return // a second Enter
        if (renameNotice.length > 0 && agreed !== true) { holdRename(renamePlan); return }
        renameFailure = ""
        renameReasonSeen = renameNotice.length > 0 ? renamePlan.unrecordedReason : ""
        renameWaiting = true
        if (previewDelay.running || renamePlanId === 0) planPreview() // the plan is for an older name, or was used up
        carryOnRename()
    }
    // Starts what Rename was pressed for, once its plan is there and an earlier rename has ended.
    function carryOnRename() {
        if (!renameWaiting || !renamePlanCurrent || renameRunning !== 0) return
        if (renameNotice.length > 0 && renamePlan.unrecordedReason !== renameReasonSeen) { // to be read first
            renameWaiting = false
            holdRename(renamePlan)
            return
        }
        const id = renamePlanId
        renamePlanId = 0 // a plan runs once; the next attempt gets its own
        viewer.culling.reserve("rename", [renameTargetPath]) // C2B: until it has its new name
        if (!mutationService.confirmRename(id)) {
            viewer.culling.reserve("rename", [])
            renameWaiting = false
            endedBadly = true
            renameFailure = renamePlan.notShown && fileGrid.ticksBehind && fileGrid.standsForEarlier(renameTargetPath)
                ? qsTr("It was replaced or changed after you selected it, so it wasn't renamed. Cancel, check it, select it again, then try again.")
                : renameErrorText(renamePlan.error)
            sayRenameFailure()
            return
        }
        renameRunning = id
        renameRunningPath = renameTargetPath
        renameRunningIsFolder = renameIsFolder
        renameRunningShown = true
        renameWaiting = false // last, so that the dialog is busy without a gap
        if (renameSlow) sayRename()
    }
    // Nothing was renamed: the notice of this plan is to be read first. It is spoken, and the rest of a double press answers nothing.
    function holdRename(plan) {
        endedBadly = true
        renameHeld = true
        renamePlan = plan
        renameUnrecorded.saySoon()
        renameDialog.noteNewButtons()
        focusIn(renameDialog, renameCancel)
    }
    function focusIn(dialog, item) {
        if (questionOpen) focusLater = { dialog: dialog, item: item }
        else dialog.focusWithRing(item)
    }
    function giveFocusNow() {
        if (questionOpen || !focusLater) return
        const at = focusLater
        focusLater = null
        if (at.dialog.visible) at.dialog.focusWithRing(at.item)
    }
    function sayRename() { renameProgress.say() }
    function sayRenameFailure() { renameErrorLabel.Accessible.announce(renameFailure) }
    function renameEnded(result) {
        const here = renameRunningShown
        const path = renameRunningPath
        viewer.culling.reserve("rename", [])
        renameRunning = 0
        renameRunningShown = false
        if (!result.success) endedBadly = true
        if (result.success) {
            if (here) renameDialog.close()
        } else if (here) {
            renameStranded = result.stranded === true
            renameFailure = renameErrorText(result.error)
            if (!renameField.activeFocus) focusIn(renameDialog, renameField)
            sayRenameFailure()
        } else if (result.stranded) { // only this text says where the item is, so it stays until the user closes it
            strandedReports = strandedReports.concat([{ path: path, folder: renameRunningIsFolder, text: renameErrorText(result.error) }])
            showStranded()
        } else tellLater(host.fillText(qsTr("“%1” wasn't renamed. %2"), [brief(leaf(path)), renameErrorText(result.error)]), true)
        carryOnRename()
    }
    // Nothing was renamed, because it couldn't be recorded. The service offers the same rename again, for a user who has read that.
    function renameOffered(id, plan) {
        const here = renameRunningShown
        const path = renameRunningPath
        viewer.culling.reserve("rename", [])
        renameRunning = 0
        renameRunningShown = false
        if (!here) {
            endedBadly = true
            mutationService.planRename("", "", "file")
            tellLater(host.fillText(qsTr("“%1” wasn't renamed. %2"), [brief(leaf(path)), plan.unrecordedText]), true)
            return
        }
        renamePlanId = id
        holdRename(plan)
    }
    function showStranded() {
        if (strandedReports.length === 0 || host.modalOpen) return
        const report = strandedReports[0]
        strandedReports = strandedReports.slice(1)
        openRename(report.path)
        mutationService.planRename("", "", "file") // there is nothing to rename
        renamePlanId = 0
        renameMarks = 0
        renameIsFolder = report.folder // the old name is gone, so nobody can look
        renameStranded = true
        renameFailure = report.text
    }
    // About something whose dialog has closed. It waits while a dialog is open, which would cover it. Only what may be missed goes by itself.
    function tellLater(text, keep, group) { laterNotices = laterNotices.concat([{ text: text, keep: keep, group: group }]); showLater() }
    // For a notice, where whole long names would push its button out of a small window.
    function brief(name) {
        const shown = displayNames.of(name), letters = Array.from(shown) // not UTF-16 units, which would cut some letters in two
        return letters.length <= 40 ? shown : letters.slice(0, 20).join("") + "…" + letters.slice(-19).join("")
    }
    // `whole`: as a screen reader says it, with the whole names.
    function foldersUnconfirmed(names, whole) {
        const said = whole ? names.map(name => displayNames.of(name)) : names.map(brief)
        if (names.length === 1)
            return host.fillText(qsTr("The folder “%1” was created, but Glancelot couldn't confirm that it is saved, because the drive reported an error earlier. Free some space if the drive is full, then restart Glancelot."), said)
        const more = names.length - 3
        const list = said.slice(0, 3).concat(more > 0 ? [qsTr("and %L1 more").arg(more)] : []).join(", ")
        return host.fillText(qsTr("%1 new folders may not be saved yet: %2. The drive reported an error earlier. Free some space if the drive is full, then restart Glancelot."), [names.length, list])
    }
    function showLater() {
        if (laterNotices.length === 0 || strandedReports.length > 0 || host.modalOpen) return
        const waiting = laterNotices
        laterNotices = []
        for (const notice of waiting.filter(n => n.keep)) noticeRequested(notice.text, true, notice.group)
        const others = waiting.filter(n => !n.keep).map(n => n.text).join("\n")
        if (others.length > 0) noticeRequested(others, false, undefined)
    }
    Connections {
        target: root.host
        function onModalOpenChanged() {
            if (root.strandedReports.length > 0) Qt.callLater(root.showStranded) // it opens a dialog, so the notices come after it
            else if (root.laterNotices.length > 0) Qt.callLater(root.showLater)
        }
    }
    function leaf(path) { return path.replace(/\/+$/, "").split("/").pop() }
    function renameErrorText(error) {
        if (!error) return qsTr("Failed to rename item.")
        if (error.startsWith("Missing:")) return qsTr("It no longer exists.")
        if (error.startsWith("Unreadable:")) return qsTr("It couldn't be checked, so it wasn't renamed.")
        if (error.startsWith("Changed:")) return qsTr("It changed in the meantime, so it wasn't renamed. Check it, then try again.")
        return error
    }

    // `agreed`: by the button that says "Create anyway", as for a rename.
    function executeCreateFolder(agreed) {
        if (!newFolderValidation.valid || folderBusy) return
        if (folderNotice && agreed !== true) { holdFolder(folderNotice); return }
        newFolderFailure = ""
        if (folderNotice) agreedFolderReason = folderNotice.reason
        startFolder()
    }
    function holdFolder(notice) { // as holdRename
        folderNotice = notice
        newFolderUnrecorded.saySoon()
        newFolderDialog.noteNewButtons()
        focusIn(newFolderDialog, newFolderCancel)
    }
    function runFolder(parent, name) {
        const id = mutationService.startCreateFolder(parent, name)
        if (id === 0) return false
        folderRunning = id
        folderRunningParent = parent
        folderRunningName = name
        return true
    }
    function startFolder() {
        if (!runFolder(newFolderParentDir, newFolderField.text)) { folderWaiting = true; return } // one whose dialog has closed is still being created
        folderRunningShown = true
        folderWaiting = false // last, so that the dialog is busy without a gap
        if (folderSlow) sayProgress()
    }
    function sayProgress() { newFolderProgress.say() }
    function folderFailure(name, result, here) {
        if (result.left) return host.fillText(qsTr("The drive reported an error, and the new folder “%1” couldn't be removed again. It may not be saved."), [brief(name)])
        if (result.unrecorded) return host.fillText(qsTr("The folder “%1” wasn't created. %2"), [brief(name), result.unrecordedText])
        return (here ? qsTr("The folder wasn't created. %1").arg(result.error) : host.fillText(qsTr("The folder “%1” wasn't created. %2"), [brief(name), result.error])).trim()
    }
    function folderEnded(result) {
        const here = folderRunningShown
        const name = folderRunningName
        folderRunning = 0
        if (result.unrecorded && agreedFolderReason.length > 0 && result.unrecordedReason === agreedFolderReason) { // agreed to before
            if (!(here && folderNotice)) folderUnsaid = result.unrecordedText
            runFolder(folderRunningParent, name)
            return
        }
        folderRunningShown = false
        if (!result.success) endedBadly = true
        if (here) {
            if (result.success) newFolderDialog.close()
            else if (result.unrecorded) holdFolder({ reason: result.unrecordedReason, text: result.unrecordedText })
            else {
                newFolderFailure = folderFailure(name, result, true)
                if (!newFolderField.activeFocus) focusIn(newFolderDialog, newFolderField)
                newFolderErrorLabel.Accessible.announce(newFolderFailure)
            }
        } else if (!result.success) {
            if (result.unrecorded) mutationService.startCreateFolder("", "") // nobody agrees to that offer any more
            tellLater(folderFailure(name, result, false), true)
        }
        if (result.success && folderUnsaid.length > 0) tellLater(folderUnsaid, false)
        folderUnsaid = ""
        if (result.success && result.unconfirmed) tellLater(foldersUnconfirmed([name], true), true, { id: "folders unconfirmed", name: name, say: root.foldersUnconfirmed })
        if (folderWaiting) startFolder()
    }

    Connections {
        target: root.mutationService
        function onRenamePlanReady(id, plan) {
            if (root.renameRunning !== 0 && plan.replaces === root.renameRunning) { root.renameOffered(id, plan); return }
            if (id !== root.renamePlanId) return
            if (plan.scope === "sidecars") {
                root.takesRatings = plan.companions.some(row => row.role === "sidecar" && row.included)
                root.onlyRatings = !plan.otherCompanions
            }
            root.renamePlan = plan
            root.carryOnRename()
        }
        function onRenameFinished(id, results) { if (id === root.renameRunning) root.renameEnded(results[0]) }
        function onFolderFinished(id, result) { if (id === root.folderRunning) root.folderEnded(result) }
    }
    Timer { // the usual rename shows nothing at all
        interval: 400
        running: root.renameBusy
        onTriggered: {
            if (renameConfirm.activeFocus) renameDialog.focusWithRing(renameCancel) // a button loses the focus when it's disabled
            root.renameSlow = true
            root.sayRename()
        }
    }
    Timer {
        interval: 400
        running: root.folderBusy
        onTriggered: {
            if (newFolderConfirm.activeFocus) newFolderDialog.focusWithRing(newFolderCancel)
            root.folderSlow = true
            root.sayProgress()
        }
    }
    Timer { // the worker's preview follows typing without a directory read per key press
        id: previewDelay
        interval: 150
        onTriggered: if (root.renameTargetPath.length > 0) root.planPreview()
    }

    // Why this can't be recorded, and what helps. The one notice of the four dialogs that ask about it (DeleteFlow and TransferFlow too).
    component UnrecordedNotice: RowLayout {
        id: unrecorded
        property string text
        property string held        // "Not renamed yet.", once a press has brought the notice up
        property bool live: false  // its dialog is open. When that opens, a screen reader reads this with its description
        readonly property string said: text.length > 0 && held.length > 0 ? held + " " + text : text
        function say() { if (said.length > 0) noticeLabel.Accessible.announce(said) }
        function saySoon() { Qt.callLater(say) } // once, however many things change it now
        onSaidChanged: if (live) saySoon()
        visible: text.length > 0
        spacing: Theme.gapSm
        Layout.fillWidth: true
        UiIcon { name: "alert"; size: Math.round(Theme.iconSize * Theme.textScale); color: Theme.text; Layout.alignment: Qt.AlignTop }
        Label {
            id: noticeLabel
            textFormat: Text.PlainText
            text: unrecorded.said
            color: Theme.text
            font.pixelSize: Theme.textSmall
            font.family: Theme.fontFamily
            wrapMode: Text.Wrap
            Layout.fillWidth: true
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }
    // What the question is about, for a short window: it stays in sight while the notice below it scrolls.
    component NoticeSubject: ColumnLayout {
        id: subject
        property string name
        property string iconName: "file"
        property string more
        property string place
        readonly property bool cut: subjectName.truncated || subjectPlace.truncated // then the whole of it is in the part that scrolls
        spacing: 0
        RowLayout {
            spacing: Theme.gapSm
            Layout.fillWidth: true
            UiIcon { name: subject.iconName; color: Theme.muted }
            Label {
                id: subjectName
                textFormat: Text.PlainText
                text: displayNames.of(subject.name)
                elide: Text.ElideMiddle
                color: Theme.text
                font.pixelSize: Theme.textBody
                Layout.fillWidth: true
            }
            Label { textFormat: Text.PlainText; visible: text.length > 0; text: subject.more; color: Theme.muted; font.pixelSize: Theme.textSmall }
        }
        Label {
            id: subjectPlace
            textFormat: Text.PlainText
            visible: text.length > 0
            text: displayNames.of(subject.place)
            elide: Text.ElideMiddle
            color: Theme.muted
            font.pixelSize: Theme.textSmall
            Layout.fillWidth: true
        }
    }
    component BusyRow: RowLayout {
        property alias text: busyLabel.text
        function say() { busyLabel.Accessible.announce(busyLabel.text) }
        spacing: Theme.gapSm
        Layout.fillWidth: true
        UiIcon { name: "spinner"; color: Theme.muted; Layout.alignment: Qt.AlignTop }
        Label {
            id: busyLabel
            textFormat: Text.PlainText
            color: Theme.muted
            font.pixelSize: Theme.textSmall
            font.family: Theme.fontFamily
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }

    // 1. Rename Dialog
    UiDialog {
        id: renameDialog
        objectName: "renameDialog"
        title: root.renameIsFolder ? qsTr("Rename Folder") : qsTr("Rename File")
        readonly property string prompt: root.renameStranded ? "" : root.renameIsFolder ? qsTr("Enter a new name for this folder:") : qsTr("Enter a new name for this file:")
        message: root.renameStranded ? root.renameFailure : (prompt + " " + renameUnrecorded.said).trim()
        initialFocus: renameField
        onInitialFocusGiven: root.selectBaseName()

        onClosed: {
            previewDelay.stop()
            root.renameWaiting = false
            root.renameRunningShown = false // what runs goes on, and says so if it fails
            root.mutationService.planRename("", "", "file") // withdraws the preview, and stops its lookups
            root.renamePlanId = 0
            root.renamePlan = null
            root.renameTargetPath = ""
            root.flowClosed()
        }

        contentItem: UiDialog.Body {
            Label {
                textFormat: Text.PlainText
                visible: text.length > 0
                text: renameDialog.prompt
                color: Theme.muted
                font.pixelSize: Theme.textSmall
                font.family: Theme.fontFamily
                Layout.fillWidth: true
            }

            UiTextField {
                id: renameField
                objectName: "renameField"
                Layout.fillWidth: true
                Accessible.name: root.renameIsFolder ? qsTr("New folder name") : qsTr("New file name")
                readOnly: root.renameStranded || root.renameBusy
                onTextChanged: {
                    root.renameFailure = ""
                    if (root.mutationService && root.renameParentDir.length > 0) {
                        root.renameValidation = root.validateRename(text)
                        previewDelay.restart()
                    }
                }
                Keys.onReturnPressed: event => {
                    if (root.renameAllowed && !event.isAutoRepeat) {
                        root.executeRename()
                        event.accepted = true
                    }
                }
                Keys.onEnterPressed: event => {
                    if (root.renameAllowed && !event.isAutoRepeat) {
                        root.executeRename()
                        event.accepted = true
                    }
                }
            }

            Label {
                textFormat: Text.PlainText
                id: renameErrorLabel
                objectName: "renameError"
                visible: text.length > 0
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
                text: root.renameFailure.length > 0 ? root.renameFailure : root.renameValidation.valid ? root.renameBlocked : root.renameValidation.error
                color: Theme.danger
                font.pixelSize: Theme.textCaption
                font.family: Theme.fontFamily
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            Label {
                id: renameSharingLabel
                textFormat: Text.PlainText
                objectName: "renameSharing"
                visible: text.length > 0
                text: root.renameSharing
                color: Theme.text
                font.pixelSize: Theme.textSmall
                font.family: Theme.fontFamily
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            UnrecordedNotice {
                id: renameUnrecorded
                objectName: "renameUnrecorded"
                text: root.renameStranded ? "" : root.renameNotice
                held: root.renameHeld ? qsTr("Not renamed yet.") : ""
                live: renameDialog.opened
            }
            BusyRow {
                id: renameProgress
                objectName: "renameProgress"
                visible: root.renameSlow
                text: root.renameRunningShown ? qsTr("Still renaming. If you close this, it goes on.") : qsTr("Waiting to rename…")
            }

            AssetCompanions {
                enabled: !root.renameBusy
                summary: root.renamePlan
                scope: root.renameScope
                fileScope: root.onlyRatings ? "file" : "sidecars"
                assetScope: root.onlyRatings ? "sidecars" : "asset"
                replanning: root.renamePlanId !== 0 && !root.renamePlanCurrent // after a failure no new list is on its way
                fileLabel: root.takesRatings && !root.onlyRatings ? qsTr("Rename only this file, with its ratings") : qsTr("Rename only this file")
                assetLabel: root.onlyRatings ? qsTr("Rename this file, with its ratings") : qsTr("Rename every file in the set")
                excludedLabel: qsTr("Keeps its name")
                previews: root.renamePreviews
                visibleRows: root.host && root.host.height < 480 ? 2 : 4
                Layout.fillWidth: true
                onScopeRequested: next => root.setRenameScope(next)
            }

            RowLayout { // asset scope previews every member and is refused, with the reason, until the operation journal lands
                objectName: "renameRefusal"
                visible: root.renameRefused
                spacing: Theme.gapSm
                Layout.fillWidth: true
                UiIcon { name: "alert"; color: Theme.muted; Layout.alignment: Qt.AlignTop }
                Label {
                    textFormat: Text.PlainText
                    text: root.renamePlan && root.renamePlan.refusal ? root.renamePlan.refusal : ""
                    color: Theme.text
                    font.pixelSize: Theme.textSmall
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }
        actions: [
            UiButton {
                id: renameCancel
                objectName: "renameCancel"
                text: root.renameStranded || (root.renameSlow && root.renameRunningShown) ? qsTr("Close") : qsTr("Cancel") // it can't be taken back now
                variant: "outline"
                onClicked: renameDialog.close()
            },
            UiButton {
                id: renameConfirm
                objectName: "renameConfirm"
                text: renameUnrecorded.text.length > 0 ? qsTr("Rename anyway") : qsTr("Rename")
                variant: "primary"
                enabled: root.renameAllowed && !root.renameSlow
                onClicked: root.executeRename(true)
            }
        ]
    }

    // 2. New Folder Dialog
    UiDialog {
        id: newFolderDialog
        objectName: "newFolderDialog"
        title: qsTr("Create New Folder")
        readonly property string prompt: qsTr("Enter a name for the new folder:")
        message: (prompt + " " + newFolderUnrecorded.said).trim()
        initialFocus: newFolderField
        onInitialFocusGiven: newFolderField.selectAll()

        onClosed: {
            root.folderWaiting = false
            root.folderRunningShown = false
            root.folderNotice = null
            root.mutationService.startCreateFolder("", "") // the next one asks the journal again
            root.newFolderParentDir = ""
            root.flowClosed()
        }

        contentItem: UiDialog.Body {
            Label {
                textFormat: Text.PlainText
                text: newFolderDialog.prompt
                color: Theme.muted
                font.pixelSize: Theme.textSmall
                font.family: Theme.fontFamily
                Layout.fillWidth: true
            }

            UiTextField {
                id: newFolderField
                objectName: "newFolderField"
                Layout.fillWidth: true
                Accessible.name: qsTr("Name for the new folder")
                readOnly: root.folderBusy
                onTextChanged: {
                    root.newFolderFailure = ""
                    if (root.mutationService && root.newFolderParentDir.length > 0) {
                        root.newFolderValidation = root.mutationService.validateTargetName(root.newFolderParentDir, text)
                    }
                }
                Keys.onReturnPressed: event => {
                    if (root.newFolderValidation.valid && !event.isAutoRepeat) {
                        root.executeCreateFolder()
                        event.accepted = true
                    }
                }
                Keys.onEnterPressed: event => {
                    if (root.newFolderValidation.valid && !event.isAutoRepeat) {
                        root.executeCreateFolder()
                        event.accepted = true
                    }
                }
            }

            Label {
                textFormat: Text.PlainText
                id: newFolderErrorLabel
                objectName: "newFolderError"
                visible: text.length > 0
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
                text: root.newFolderFailure.length > 0 ? root.newFolderFailure : root.newFolderValidation.valid ? "" : root.newFolderValidation.error
                color: Theme.danger
                font.pixelSize: Theme.textCaption
                font.family: Theme.fontFamily
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            UnrecordedNotice {
                id: newFolderUnrecorded
                objectName: "newFolderUnrecorded"
                text: root.folderNotice ? root.folderNotice.text : ""
                held: qsTr("Not created yet.") // only a press brings it up
                live: newFolderDialog.opened
            }
            BusyRow {
                id: newFolderProgress
                objectName: "newFolderProgress"
                visible: root.folderSlow
                text: root.folderRunningShown ? qsTr("Still creating the folder. If you close this, it goes on.") : qsTr("Waiting to create the folder…")
            }
        }
        actions: [
            UiButton {
                id: newFolderCancel
                objectName: "newFolderCancel"
                text: root.folderSlow && root.folderRunningShown ? qsTr("Close") : qsTr("Cancel")
                variant: "outline"
                onClicked: newFolderDialog.close()
            },
            UiButton {
                id: newFolderConfirm
                objectName: "newFolderConfirm"
                text: root.folderNotice ? qsTr("Create anyway") : qsTr("Create")
                variant: "primary"
                enabled: root.newFolderValidation.valid && !root.folderSlow
                onClicked: root.executeCreateFolder(true)
            }
        ]
    }
}

