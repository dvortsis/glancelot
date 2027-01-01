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

    signal flowClosed()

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
        if (!newFolderValidation.valid) return
        const res = mutationService.createFolder(newFolderParentDir, newFolderField.text)
        if (res && res.success) {
            newFolderDialog.close()
        } else {
            newFolderValidation = { valid: false, error: res && res.error ? res.error : qsTr("Failed to create folder.") }
        }
    }

    Connections {
        target: root.mutationService
        function onRenamePlanReady(id, plan) { if (id === root.renamePlanId) root.renamePlan = plan }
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
                onTextChanged: {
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
                visible: !root.newFolderValidation.valid && root.newFolderValidation.error.length > 0
                text: root.newFolderValidation.error
                color: Theme.danger
                font.pixelSize: Theme.textCaption
                font.family: Theme.fontFamily
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
        }
        actions: [
            UiButton {
                objectName: "newFolderCancel"
                text: qsTr("Cancel")
                variant: "outline"
                onClicked: newFolderDialog.close()
            },
            UiButton {
                objectName: "newFolderConfirm"
                text: qsTr("Create")
                variant: "primary"
                enabled: root.newFolderValidation.valid
                onClicked: root.executeCreateFolder()
            }
        ]
    }
}

