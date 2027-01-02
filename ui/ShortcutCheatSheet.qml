import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// In-app keyboard shortcut cheat sheet and discovery modal (SHORTCUTS-HELP-01 / F056).
// Displays categorized cards of core viewer workflows. The names and the current keys come from the command registry
// (viewer.commands), so the sheet, the menus and Settings call a command by one name. Includes instant live search and a
// one-click bridge to the Settings dialog shortcuts remapper.
UiDialog {
    id: dialog
    objectName: "shortcutCheatSheet"
    required property var host

    // DIAG-OPEN-FOLDER: with a message, the sheet shows only that. It is this dialog and not one of its own, so that the
    // window's modal state (keys, slideshow, focus afterwards) covers it.
    readonly property var folderService: typeof DiagnosticsFolder !== "undefined" ? DiagnosticsFolder : null
    property string folderMessage: ""
    property string folderPath: ""
    readonly property bool showsMessage: folderMessage.length > 0
    function showFolderMessage(message, path) {
        folderMessage = message
        folderPath = path
        if (opened) focusWithRing(doneButton) // Help was open: its search field is hidden now
        else open()
    }
    Connections {
        target: viewer
        function onViewCommand(id) { if (id === "open-diagnostics-folder" && dialog.folderService) dialog.folderService.open() }
    }
    Connections {
        target: dialog.folderService
        function onNothingRecorded() { dialog.showFolderMessage(qsTr("Nothing has been recorded. Glancelot writes a log only after a warning or a crash."), "") }
        function onOpenFailed(path) { dialog.showFolderMessage(qsTr("Glancelot couldn't open the folder with the log and crash files. You can open it yourself:"), path) }
    }

    title: showsMessage ? qsTr("Diagnostics folder") : qsTr("Keyboard Shortcuts")
    message: showsMessage ? (folderMessage + " " + folderPath).trim() : ""
    initialFocus: showsMessage ? doneButton : searchField
    preferredWidth: showsMessage ? 480 : 840
    height: Math.min(showsMessage ? Math.ceil(implicitHeight) : 680, maximumHeight)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside // nothing to answer here
    body: messageBody

    property string filterText: searchField.text.trim().toLowerCase()

    readonly property var categories: [
        {
            name: qsTr("Navigation"),
            icon: "chevron-right",
            items: [
                { id: "next" },
                { id: "previous" },
                { id: "next-folder" },
                { id: "previous-folder" },
                { id: "navigate-back" },
                { id: "navigate-forward" },
                { id: "open" }
            ]
        },
        {
            name: qsTr("Canvas & Viewing"),
            icon: "eye",
            items: [
                { id: "fit" },
                { id: "actual" },
                { id: "zoom-in" },
                { id: "zoom-out" },
                { id: "rotate" },
                { id: "background" },
                { id: "fullscreen" },
                { id: "frameless" }
            ]
        },
        {
            name: qsTr("Rating & Sorting"), // C2A
            takesCharacters: true,
            icon: "star",
            items: [
                { id: "rate-1" },
                { id: "rate-2" },
                { id: "rate-3" },
                { id: "rate-4" },
                { id: "rate-5" },
                { id: "rate-0" },
                { id: "flag-pick" },
                { id: "flag-reject" },
                { id: "flag-none" },
                { id: "label-red" },
                { id: "label-yellow" },
                { id: "label-green" },
                { id: "label-blue" },
                { id: "next-unreviewed" },
                { id: "toggle-tag" },
                { id: "filter-marks" },
                { id: "clear-tags" },
                { id: "delete-rejected" }
            ]
        },
        {
            name: qsTr("Panes & Workspaces"),
            icon: "split",
            items: [
                { id: "grid" },
                { id: "filmstrip" },
                { id: "tree" },
                { id: "view-combined" },
                { id: "sort" },
                { id: "sort-reverse" },
                { id: "palette" },
                { id: "settings" }
            ]
        },
        {
            name: qsTr("Selection & Files"),
            icon: "folder",
            items: [
                { id: "filter" },
                { id: "select-all", nativeKeys: "Ctrl+A" },
                { id: "clear-selection" },
                { id: "invert-selection" },
                { id: "grid-zoom-in" },
                { id: "grid-zoom-out" },
                { id: "delete-selection" },
                { id: "delete-current-file" },
                { id: "delete-current-folder" },
                { id: "copy-path" },
                { id: "copy-file" },
                { id: "copy-image" },
                { id: "reveal-in-file-manager" },
                { id: "open-terminal" }
            ]
        },
        {
            name: qsTr("Compare photos"), // C3
            icon: "split",
            items: [
                { id: "compare" },
                { id: "compare-with-current" },
                { id: "compare-pane-right" },
                { id: "compare-pane-left" },
                { id: "compare-next-photo" },
                { id: "compare-previous-photo" },
                { id: "compare-swap" },
                { id: "compare-link" },
                { id: "compare-open", nativeKeys: "Enter" },
                { id: "compare-remove-pane", nativeKeys: "Delete" },
                { id: "compare-close", nativeKeys: "Esc" }
            ]
        },
        {
            name: qsTr("Help"),
            icon: "info",
            items: [
                { id: "shortcuts-help" },
                { id: "kept-files" },
                { id: "open-diagnostics-folder" }
            ]
        }
    ]

    // C2A: in the grid, typing finds a name, and these keys are taken.
    readonly property string findNameNote: qsTr("In the grid, any other character starts a search by name. For a name that begins with one of these keys, use %1 first.")
                                               .arg(bindingOf({ id: "filter" }) || commandLabel("filter"))
    readonly property var registry: {
        const table = ({})
        for (const command of viewer.commands) table[command.id] = command
        return table
    }
    function commandLabel(cmdId) { return registry[cmdId] ? registry[cmdId].label : cmdId }
    // The keys of a command as the rest of the app writes them; empty when it has none. `nativeKeys` is a key the grid
    // handles itself, for a command that has no shortcut of its own.
    function bindingOf(item) { return registry[item.id] && registry[item.id].binding || item.nativeKeys || "" }
    // The keys of one press. A "+" separates keys only when a key follows it; at the end it is the plus key itself.
    function keysOf(step) { return step.split(/\+(?!$)/) }
    // Everything drawn for a shortcut, in order: key caps, and the marks between them. A chord such as "Ctrl+K, Ctrl+C" is
    // two presses.
    function keyParts(item) {
        const binding = bindingOf(item), parts = []
        if (!binding.length) return [{ text: qsTr("Unassigned"), cap: false }] // the word Settings uses
        binding.split(", ").forEach((step, press) => {
            if (press > 0) parts.push({ text: ",", cap: false })
            keysOf(step).forEach((key, at) => {
                if (at > 0) parts.push({ text: "+", cap: false })
                parts.push({ text: key, cap: true })
            })
        })
        return parts
    }

    function itemMatches(item) {
        if (!dialog.filterText) return true
        const labelMatch = commandLabel(item.id).toLowerCase().indexOf(dialog.filterText) >= 0
        const idMatch = item.id.toLowerCase().indexOf(dialog.filterText) >= 0
        const key = bindingOf(item).toLowerCase()
        const keyMatch = key.indexOf(dialog.filterText) >= 0
        return labelMatch || idMatch || keyMatch
    }

    function categoryMatchCount(cat) {
        let count = 0
        for (let i = 0; i < cat.items.length; ++i) {
            if (itemMatches(cat.items[i])) count++
        }
        return count
    }

    function totalMatchCount() {
        let total = 0
        for (let i = 0; i < categories.length; ++i) {
            total += categoryMatchCount(categories[i])
        }
        return total
    }

    onOpened: searchField.text = ""
    onClosed: { folderMessage = ""; folderPath = "" }

    contentItem: ColumnLayout {
        spacing: Theme.gapMd

        UiDialog.Body {
            id: messageBody
            visible: dialog.showsMessage
            Layout.fillWidth: true
            Layout.fillHeight: true
            Label {
                objectName: "diagnosticsFolderMessage"
                textFormat: Text.PlainText
                text: dialog.folderMessage
                color: Theme.text
                font.pixelSize: Theme.textBody
                wrapMode: Text.Wrap
                Layout.fillWidth: true
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            // Selectable, to copy into a file manager.
            TextEdit {
                objectName: "diagnosticsFolderPath"
                visible: dialog.folderPath.length > 0
                textFormat: TextEdit.PlainText
                text: dialog.folderPath
                readOnly: true
                selectByMouse: true
                activeFocusOnTab: true
                color: Theme.text
                selectionColor: Theme.primary
                selectedTextColor: Theme.textOnPrimary
                font.family: Theme.monoFamily
                font.pixelSize: Theme.textSmall
                wrapMode: TextEdit.WrapAnywhere
                onActiveFocusChanged: if (activeFocus) selectAll()
                Layout.fillWidth: true
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
        }

        // Top Search Bar & Subtitle
        RowLayout {
            visible: !dialog.showsMessage
            Layout.fillWidth: true
            spacing: Theme.gapSm

            UiTextField {
                id: searchField
                searchIcon: true
                placeholderText: qsTr("Search shortcuts (e.g. zoom, grid, copy, delete)...")
                Layout.fillWidth: true
                Accessible.name: qsTr("Search shortcuts")

                Keys.onEscapePressed: {
                    if (text.length > 0) {
                        text = ""
                    } else {
                        dialog.close()
                    }
                }

                UiButton {
                    visible: searchField.text.length > 0
                    iconName: "close"
                    iconOnly: true
                    tip: qsTr("Clear search")
                    anchors {
                        right: parent.right
                        rightMargin: Theme.gapXs
                        verticalCenter: parent.verticalCenter
                    }
                    implicitWidth: 24
                    implicitHeight: 24
                    onClicked: {
                        searchField.text = ""
                        searchField.forceActiveFocus()
                    }
                }
            }
        }

        // Main Scrollable Area with Cards
        ScrollView {
            id: scrollView
            visible: !dialog.showsMessage
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            ScrollBar.vertical: UiScrollBar {}
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            Flickable {
                contentWidth: width
                contentHeight: cardLayout.implicitHeight

                ColumnLayout {
                    id: cardLayout
                    width: parent.width
                    spacing: Theme.gapLg

                    // Empty state when filter matches nothing
                    Item {
                        Layout.fillWidth: true
                        implicitHeight: 180
                        visible: dialog.totalMatchCount() === 0

                        ColumnLayout {
                            anchors.centerIn: parent
                            spacing: Theme.gapSm

                            UiIcon {
                                name: "search"
                                size: 32
                                color: Theme.muted
                                Layout.alignment: Qt.AlignHCenter
                            }

                            Label {
                                textFormat: Text.PlainText
                                text: qsTr("No shortcuts match “%1”").replace("%1", () => searchField.text)
                                color: Theme.text
                                font.pixelSize: Theme.textTitle
                                font.weight: Font.DemiBold
                                Layout.alignment: Qt.AlignHCenter
                            }

                            Label {
                                textFormat: Text.PlainText
                                text: qsTr("Try searching for an action like 'zoom', 'folder', or a key like 'Ctrl'.")
                                color: Theme.muted
                                font.pixelSize: Theme.textBody
                                Layout.alignment: Qt.AlignHCenter
                            }

                            UiButton {
                                text: qsTr("Clear filter")
                                Layout.alignment: Qt.AlignHCenter
                                Layout.topMargin: Theme.gapSm
                                onClicked: {
                                    searchField.text = ""
                                    searchField.forceActiveFocus()
                                }
                            }
                        }
                    }

                    // 2-Column Responsive Grid of Category Cards
                    GridLayout {
                        id: catGrid
                        visible: dialog.totalMatchCount() > 0
                        Layout.fillWidth: true
                        columns: dialog.width >= 620 * Theme.textScale ? 2 : 1 // large text needs the full width
                        columnSpacing: Theme.gapMd
                        rowSpacing: Theme.gapMd

                        Repeater {
                            model: dialog.categories

                            delegate: Rectangle {
                                required property var modelData
                                readonly property int matches: dialog.categoryMatchCount(modelData)
                                visible: matches > 0
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignTop
                                implicitHeight: cardCol.implicitHeight + Theme.gapLg * 2
                                radius: Theme.radiusCard
                                color: Theme.background
                                border.width: Theme.borderWidth
                                border.color: Theme.border

                                ColumnLayout {
                                    id: cardCol
                                    anchors {
                                        top: parent.top
                                        left: parent.left
                                        right: parent.right
                                        margins: Theme.gapLg
                                    }
                                    spacing: Theme.gapSm

                                    // Category Header
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: Theme.gapSm

                                        UiIcon {
                                            name: modelData.icon
                                            size: 16
                                            color: Theme.primary
                                        }

                                        Label {
                                            textFormat: Text.PlainText
                                            text: modelData.name
                                            color: Theme.text
                                            font.pixelSize: Theme.textTitle
                                            font.weight: Font.DemiBold
                                            Layout.fillWidth: true
                                        }

                                        Label {
                                            textFormat: Text.PlainText
                                            visible: dialog.filterText.length > 0
                                            text: matches === 1 ? qsTr("1 match") : qsTr("%1 matches").arg(matches)
                                            color: Theme.muted
                                            font.pixelSize: Theme.textCaption
                                        }
                                    }

                                    // Category Divider
                                    Rectangle {
                                        Layout.fillWidth: true
                                        implicitHeight: 1
                                        color: Theme.border
                                        Layout.topMargin: 2
                                        Layout.bottomMargin: 4
                                    }

                                    Label {
                                        objectName: "shortcutFindNameNote"
                                        visible: modelData.takesCharacters === true && !dialog.filterText.length
                                        textFormat: Text.PlainText
                                        text: dialog.findNameNote
                                        color: Theme.muted
                                        font.pixelSize: Theme.textSmall
                                        wrapMode: Text.Wrap
                                        Layout.fillWidth: true
                                    }

                                    // Item List
                                    Repeater {
                                        model: modelData.items

                                        delegate: RowLayout {
                                            id: shortcutRow
                                            required property var modelData
                                            objectName: "shortcutRow-" + modelData.id
                                            visible: dialog.itemMatches(modelData)
                                            Layout.fillWidth: true
                                            Layout.minimumHeight: Theme.rowHeight
                                            spacing: Theme.gapSm

                                            Label { // wraps: the end of a name can be what matters, as in "to the Recycle Bin"
                                                objectName: "shortcutLabel"
                                                textFormat: Text.PlainText
                                                text: dialog.commandLabel(shortcutRow.modelData.id)
                                                color: Theme.text
                                                font.pixelSize: Theme.textBody
                                                wrapMode: Text.Wrap
                                                Layout.fillWidth: true
                                                Layout.alignment: Qt.AlignVCenter
                                            }

                                            // Key caps
                                            RowLayout {
                                                spacing: Theme.gapXs
                                                Layout.alignment: Qt.AlignVCenter

                                                Repeater {
                                                    model: dialog.keyParts(shortcutRow.modelData)

                                                    delegate: Rectangle {
                                                        required property var modelData
                                                        objectName: modelData.cap ? "keyCap" : "keySeparator"
                                                        implicitHeight: Math.max(22, keyLabel.implicitHeight + Theme.gapXs)
                                                        implicitWidth: modelData.cap ? Math.max(implicitHeight, keyLabel.implicitWidth + Theme.gapMd) : keyLabel.implicitWidth
                                                        radius: Theme.radiusSmall
                                                        color: !modelData.cap ? "transparent" : Theme.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.05)
                                                        border.width: modelData.cap ? Theme.borderWidth : 0
                                                        border.color: Theme.border

                                                        Label {
                                                            id: keyLabel
                                                            objectName: "keyText"
                                                            textFormat: Text.PlainText
                                                            anchors.centerIn: parent
                                                            text: parent.modelData.text
                                                            color: parent.modelData.cap ? Theme.text : Theme.muted
                                                            font.family: parent.modelData.cap ? Theme.monoFamily : Theme.fontFamily
                                                            font.pixelSize: Theme.textCaption
                                                            font.weight: parent.modelData.cap ? Font.Medium : Font.Normal
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Hints and the way to change a shortcut. Buttons wider than the dialog would leave it, so the hint goes first and then the
    // button's text gets shorter.
    readonly property bool showsHint: availableWidth >= 600 * Theme.textScale
    readonly property bool showsLongText: availableWidth >= 340 * Theme.textScale
    actions: [
        UiIcon {
            visible: !dialog.showsMessage && dialog.showsHint
            name: "info"
            size: 14
            color: Theme.muted
        },
        Label {
            visible: !dialog.showsMessage
            textFormat: Text.PlainText
            text: dialog.showsHint ? qsTr("Press ? or F1 anytime to open • Esc to close") : ""
            color: Theme.muted
            font.pixelSize: Theme.textCaption
            Layout.preferredWidth: dialog.availableWidth // pushes the buttons to the end
            Layout.fillWidth: true
        },
        UiButton {
            objectName: "customizeShortcuts"
            visible: !dialog.showsMessage
            text: dialog.showsLongText ? qsTr("Customize shortcuts in Settings…") : qsTr("Customize…")
            Accessible.name: qsTr("Customize shortcuts in Settings…")
            iconName: "keyboard"
            tip: qsTr("Open full shortcut customization table in Settings (Ctrl+,)")
            onClicked: {
                dialog.close()
                if (host && host.openSettings) {
                    host.openSettings("controls", true)
                } else if (host && host.handleViewCommand) {
                    host.handleViewCommand("settings")
                }
            }
        },
        UiButton {
            id: doneButton
            objectName: "doneButton"
            text: dialog.showsMessage ? qsTr("Done") : qsTr("Done")
            onClicked: dialog.close()
        }
    ]
}
