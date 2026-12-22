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
    // The panes the rename and new-folder commands read their targets from.
    property var gridPane
    property var treePane
    property var mutationService

    readonly property bool modal: renameDialog.visible || newFolderDialog.visible

    // State for Rename Dialog
    property string renameTargetPath: ""
    property string renameParentDir: ""
    property string renameInitialName: ""
    property bool renameIsFolder: false
    property var renameValidation: ({ valid: false, error: "" })

    // State for New Folder Dialog
    property string newFolderParentDir: ""
    property var newFolderValidation: ({ valid: false, error: "" })

    signal flowClosed()

    Connections {
        target: viewer
        function onViewCommand(id) {
            if (id === "rename") {
                let target = ""
                const treeFolder = root.treePane.currentSelectedFolder()
                if (root.host.focusWithin(root.treePane) && treeFolder.length > 0) {
                    target = treeFolder
                } else if (root.host.focusWithin(root.gridPane) || root.host.gridScope || (root.host.paneAvailable("grid") && fileGrid.count > 0)) {
                    if (root.gridPane.selectedPath && root.gridPane.selectedPath.length > 0) {
                        target = root.gridPane.selectedPath
                    } else {
                        const targets = root.gridPane.deletionTargets()
                        if (targets.length > 0) target = targets[0]
                        else if (root.host.workspace._previewShown && viewer.filePath.length > 0) target = viewer.filePath
                    }
                } else if (viewer.filePath.length > 0) {
                    target = viewer.filePath
                } else if (treeFolder.length > 0) {
                    target = treeFolder
                }
                if (target.length > 0) {
                    root.openRename(target)
                }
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

        // Detect if folder by checking extension or target
        const dot = fileName.lastIndexOf(".")
        renameIsFolder = (dot <= 0)

        renameField.text = fileName
        renameValidation = mutationService.validateTargetName(renameParentDir, fileName, renameTargetPath)
        renameDialog.open()

        // Focus and select base name without extension for easy editing
        Qt.callLater(() => {
            renameField.forceActiveFocus()
            if (dot > 0) {
                renameField.select(0, dot)
            } else {
                renameField.selectAll()
            }
        })
    }

    function openNewFolder(parentDirectory) {
        if (!parentDirectory || parentDirectory.length === 0) return
        if (!mutationService) return

        newFolderParentDir = parentDirectory.replace(/\\/g, "/")
        const suggested = mutationService.suggestNewFolderName(newFolderParentDir)
        newFolderField.text = suggested
        newFolderValidation = mutationService.validateTargetName(newFolderParentDir, suggested)
        newFolderDialog.open()

        Qt.callLater(() => {
            newFolderField.forceActiveFocus()
            newFolderField.selectAll()
        })
    }

    function executeRename() {
        if (!renameValidation.valid || renameField.text === renameInitialName) {
            renameDialog.close()
            return
        }
        const res = mutationService.renamePath(renameTargetPath, renameField.text)
        if (res && res.success) {
            renameDialog.close()
        } else {
            renameValidation = { valid: false, error: res && res.error ? res.error : qsTr("Failed to rename item.") }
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

    // 1. Rename Dialog
    UiDialog {
        id: renameDialog
        title: root.renameIsFolder ? qsTr("Rename Folder") : qsTr("Rename File")
        width: Math.min(480, host ? host.width - Theme.gapXl * 2 : 480)
        anchors.centerIn: parent

        onClosed: {
            root.renameTargetPath = ""
            root.flowClosed()
        }

        ColumnLayout {
            spacing: Theme.gapMd
            width: parent.width

            Label {
                textFormat: Text.PlainText
                text: root.renameIsFolder ? qsTr("Enter a new name for this folder:") : qsTr("Enter a new name for this file:")
                color: Theme.muted
                font.pixelSize: Theme.textSmall
                font.family: Theme.fontFamily
                Layout.fillWidth: true
            }

            UiTextField {
                id: renameField
                Layout.fillWidth: true
                Accessible.name: root.renameIsFolder ? qsTr("New folder name") : qsTr("New file name")
                onTextChanged: {
                    if (root.mutationService && root.renameParentDir.length > 0) {
                        root.renameValidation = root.mutationService.validateTargetName(root.renameParentDir, text, root.renameTargetPath)
                    }
                }
                Keys.onReturnPressed: event => {
                    if (root.renameValidation.valid && text !== root.renameInitialName) {
                        root.executeRename()
                        event.accepted = true
                    }
                }
                Keys.onEnterPressed: event => {
                    if (root.renameValidation.valid && text !== root.renameInitialName) {
                        root.executeRename()
                        event.accepted = true
                    }
                }
            }

            Label {
                textFormat: Text.PlainText
                id: renameErrorLabel
                visible: !root.renameValidation.valid && root.renameValidation.error.length > 0
                text: root.renameValidation.error
                color: Theme.danger
                font.pixelSize: Theme.textCaption
                font.family: Theme.fontFamily
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            RowLayout {
                spacing: Theme.gapSm
                Layout.alignment: Qt.AlignRight
                Layout.topMargin: Theme.gapSm

                UiButton {
                    text: qsTr("Cancel")
                    variant: "quiet"
                    onClicked: renameDialog.close()
                }

                UiButton {
                    text: qsTr("Rename")
                    variant: "primary"
                    enabled: root.renameValidation.valid && renameField.text !== root.renameInitialName
                    onClicked: root.executeRename()
                }
            }
        }
    }

    // 2. New Folder Dialog
    UiDialog {
        id: newFolderDialog
        title: qsTr("Create New Folder")
        width: Math.min(480, host ? host.width - Theme.gapXl * 2 : 480)
        anchors.centerIn: parent

        onClosed: {
            root.newFolderParentDir = ""
            root.flowClosed()
        }

        ColumnLayout {
            spacing: Theme.gapMd
            width: parent.width

            Label {
                textFormat: Text.PlainText
                text: qsTr("Enter a name for the new folder:")
                color: Theme.muted
                font.pixelSize: Theme.textSmall
                font.family: Theme.fontFamily
                Layout.fillWidth: true
            }

            UiTextField {
                id: newFolderField
                Layout.fillWidth: true
                Accessible.name: qsTr("Name for the new folder")
                onTextChanged: {
                    if (root.mutationService && root.newFolderParentDir.length > 0) {
                        root.newFolderValidation = root.mutationService.validateTargetName(root.newFolderParentDir, text)
                    }
                }
                Keys.onReturnPressed: event => {
                    if (root.newFolderValidation.valid) {
                        root.executeCreateFolder()
                        event.accepted = true
                    }
                }
                Keys.onEnterPressed: event => {
                    if (root.newFolderValidation.valid) {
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

            RowLayout {
                spacing: Theme.gapSm
                Layout.alignment: Qt.AlignRight
                Layout.topMargin: Theme.gapSm

                UiButton {
                    text: qsTr("Cancel")
                    variant: "quiet"
                    onClicked: newFolderDialog.close()
                }

                UiButton {
                    text: qsTr("Create")
                    variant: "primary"
                    enabled: root.newFolderValidation.valid
                    onClicked: root.executeCreateFolder()
                }
            }
        }
    }
}

