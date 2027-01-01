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
    // ASSET-GROUP: what the rename leaves behind, from a worker, and the choice. File-only every time, never remembered.
    property string renameScope: "file"
    property var renamePlan: null
    property real renamePlanId: 0
    readonly property var renamePreviews: {
        const names = {}
        if (renameScope === "asset" && renamePlan) for (const row of renamePlan.renames) names[row.from] = row.to.split("/").pop()
        return names
    }
    readonly property bool renameRefused: renameScope === "asset" && !!renamePlan && renamePlan.refused
    readonly property bool renamePlanCurrent: !!renamePlan && renamePlan.id === renamePlanId
    readonly property bool renameAllowed: renameValidation.valid && renameField.text !== renameInitialName && !(renameScope === "asset") && !renameStranded

    // State for New Folder Dialog
    property string newFolderParentDir: ""
    property var newFolderValidation: ({ valid: false, error: "" })
    property string newFolderFailure: ""     // why the last attempt failed; the same name can be tried again
    property bool folderWaiting: false       // for an earlier folder, whose dialog has closed
    property real folderRunning: 0
    property string folderRunningName: ""
    property bool folderRunningShown: false
    readonly property bool folderBusy: folderWaiting || folderRunningShown
    property bool folderSlow: false
    property var laterNotices: []            // texts for when no dialog is open: { text, keep, group }
    onFolderBusyChanged: if (!folderBusy) folderSlow = false

    signal flowClosed()
    // `keep`: it asks for something, so it stays until it is closed. `group`: undefined, or as in DeleteFlow.joinNotice()
    signal noticeRequested(string text, bool keep, var group)

    Connections {
        target: viewer
        function onViewCommand(id) {
            if (id === "rename") {
                const target = root.host.actionTarget().current
                if (target.length > 0) root.openRename(target)
                else root.host.nothingToTake()
            }
            else if (id === "new-folder") {
                let folder = ""
                const treeFolder = root.treePane.currentSelectedFolder()
                if (root.host.focusWithin(root.treePane) && treeFolder.length > 0) {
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

    function openRename(targetPath) {
        if (!targetPath || targetPath.length === 0) return
        if (!mutationService) return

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

        renameScope = "file"
        renamePlan = null
        renameStranded = false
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
        newFolderField.text = suggested
        newFolderValidation = mutationService.validateTargetName(newFolderParentDir, suggested)
        newFolderDialog.open()
    }

    function planPreview() { renamePlanId = mutationService.planRename(renameTargetPath, renameField.text, renameScope) }
    function setRenameScope(next) {
        if (next === renameScope) return
        renameScope = next
        planPreview()
    }

    function executeRename() {
        if (renameScope === "asset") return // refused, with the reason on screen, until the operation journal lands
        if (!renameValidation.valid || renameField.text === renameInitialName) {
            renameDialog.close()
            return
        }
        const res = mutationService.renamePath(renameTargetPath, renameField.text)
        if (res && res.success) {
            renameDialog.close()
        } else {
            renameStranded = !!res && res.stranded === true
            renameFailure = res && res.error ? res.error : qsTr("Failed to rename item.")
        }
    }

    function executeCreateFolder() {
        if (!newFolderValidation.valid || folderBusy) return
        newFolderFailure = ""
        startFolder()
    }
    // On a worker, because it waits for the drive. It goes on when the dialog closes, and then a failure is shown as a notice.
    function startFolder() {
        const id = mutationService.startCreateFolder(newFolderParentDir, newFolderField.text)
        if (id === 0) { folderWaiting = true; return } // one whose dialog has closed is still being created
        folderRunning = id
        folderRunningName = newFolderField.text
        folderRunningShown = true
        folderWaiting = false // last, so that the dialog is busy without a gap
        if (folderSlow) sayProgress()
    }
    function sayProgress() { newFolderProgressLabel.Accessible.announce(newFolderProgressLabel.text) }
    function folderFailure(name, result, here) {
        if (result.left) return host.fillText(qsTr("The drive reported an error, and the new folder “%1” couldn't be removed again. It may not be saved."), [name])
        return (here ? qsTr("The folder wasn't created. %1").arg(result.error) : host.fillText(qsTr("The folder “%1” wasn't created. %2"), [name, result.error])).trim()
    }
    // About something whose dialog has closed. It waits while a dialog is open, which would cover it.
    function tellLater(text, keep, group) { laterNotices = laterNotices.concat([{ text: text, keep: keep, group: group }]); showLater() }
    function foldersUnconfirmed(names) {
        const more = names.length - 3
        const list = names.slice(0, 3).concat(more > 0 ? [qsTr("and %L1 more").arg(more)] : []).join(", ")
        return host.fillText(qsTr("%1 new folders may not be saved yet: %2. The drive reported an error earlier. Free some space if the drive is full, then restart Glancelot."), [names.length, list])
    }
    function showLater() {
        if (laterNotices.length === 0 || host.modalOpen) return
        const waiting = laterNotices
        laterNotices = []
        for (const notice of waiting.filter(n => n.keep)) noticeRequested(notice.text, true, notice.group)
        const others = waiting.filter(n => !n.keep).map(n => n.text).join("\n")
        if (others.length > 0) noticeRequested(others, false, undefined)
    }
    Connections {
        target: root.host
        function onModalOpenChanged() { if (root.laterNotices.length > 0) Qt.callLater(root.showLater) }
    }
    function folderEnded(result) {
        const here = folderRunningShown
        const name = folderRunningName
        folderRunning = 0
        folderRunningShown = false
        if (here && result.success) newFolderDialog.close()
        else if (here) {
            newFolderFailure = folderFailure(name, result, true)
            newFolderField.forceActiveFocus(Qt.TabFocusReason)
            newFolderErrorLabel.Accessible.announce(newFolderFailure)
        } else if (!result.success) tellLater(folderFailure(name, result, false), result.left === true)
        if (result.success && result.unconfirmed) tellLater(host.fillText(qsTr("The folder “%1” was created, but Glancelot couldn't confirm that it is saved, because the drive reported an error earlier. Free some space if the drive is full, then restart Glancelot."), [name]), true,
                                                            { id: "folders unconfirmed", name: name, say: root.foldersUnconfirmed })
        if (folderWaiting) startFolder()
    }

    Connections {
        target: root.mutationService
        function onRenamePlanReady(id, plan) { if (id === root.renamePlanId) root.renamePlan = plan }
        function onFolderFinished(id, result) { if (id === root.folderRunning) root.folderEnded(result) }
    }
    Timer {
        interval: 400
        running: root.folderBusy
        onTriggered: {
            if (newFolderConfirm.activeFocus) newFolderCancel.forceActiveFocus(Qt.TabFocusReason) // a button loses the focus when it's disabled
            root.folderSlow = true
            root.sayProgress()
        }
    }
    Timer { // the worker's preview follows typing without a directory read per key press
        id: previewDelay
        interval: 150
        onTriggered: if (root.renameTargetPath.length > 0) root.planPreview()
    }

    // 1. Rename Dialog
    UiDialog {
        id: renameDialog
        objectName: "renameDialog"
        title: root.renameIsFolder ? qsTr("Rename Folder") : qsTr("Rename File")
        message: root.renameIsFolder ? qsTr("Enter a new name for this folder:") : qsTr("Enter a new name for this file:")
        initialFocus: renameField
        onInitialFocusGiven: root.selectBaseName()

        onClosed: {
            previewDelay.stop()
            root.mutationService.planRename("", "", "file") // withdraws the preview, and stops its lookups
            root.renamePlanId = 0
            root.renamePlan = null
            root.renameTargetPath = ""
            root.flowClosed()
        }

        contentItem: UiDialog.Body {
            Label {
                textFormat: Text.PlainText
                text: renameDialog.message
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
                readOnly: root.renameStranded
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
                text: root.renameFailure.length > 0 ? root.renameFailure : root.renameValidation.valid ? "" : root.renameValidation.error
                color: Theme.danger
                font.pixelSize: Theme.textCaption
                font.family: Theme.fontFamily
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            AssetCompanions {
                summary: root.renamePlan
                scope: root.renameScope
                replanning: !root.renamePlanCurrent
                fileLabel: qsTr("Rename only this file")
                assetLabel: qsTr("Rename every file in the set")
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
                objectName: "renameCancel"
                text: qsTr("Cancel")
                variant: "outline"
                onClicked: renameDialog.close()
            },
            UiButton {
                objectName: "renameConfirm"
                text: qsTr("Rename")
                variant: "primary"
                enabled: root.renameAllowed
                onClicked: root.executeRename()
            }
        ]
    }

    // 2. New Folder Dialog
    UiDialog {
        id: newFolderDialog
        objectName: "newFolderDialog"
        title: qsTr("Create New Folder")
        message: qsTr("Enter a name for the new folder:")
        initialFocus: newFolderField
        onInitialFocusGiven: newFolderField.selectAll()

        onClosed: {
            root.folderWaiting = false
            root.folderRunningShown = false
            root.newFolderParentDir = ""
            root.flowClosed()
        }

        contentItem: UiDialog.Body {
            Label {
                textFormat: Text.PlainText
                text: newFolderDialog.message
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

            RowLayout {
                objectName: "newFolderProgress"
                visible: root.folderSlow
                spacing: Theme.gapSm
                Layout.fillWidth: true
                UiIcon { name: "spinner"; color: Theme.muted; Layout.alignment: Qt.AlignTop }
                Label {
                    id: newFolderProgressLabel
                    textFormat: Text.PlainText
                    text: root.folderRunningShown ? qsTr("Still creating the folder. If you close this, it goes on.") : qsTr("Waiting to create the folder…")
                    color: Theme.muted
                    font.pixelSize: Theme.textSmall
                    font.family: Theme.fontFamily
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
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
                text: qsTr("Create")
                variant: "primary"
                enabled: root.newFolderValidation.valid && !root.folderSlow
                onClicked: root.executeCreateFolder()
            }
        ]
    }
}

