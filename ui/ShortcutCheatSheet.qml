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

    title: "Keyboard Shortcuts"
    implicitWidth: Math.min(parent ? parent.width - 48 : 820, 840)
    implicitHeight: Math.min(parent ? parent.height - 48 : 640, 680)

    property string filterText: searchField.text.trim().toLowerCase()

    readonly property var categories: [
        {
            name: "Navigation",
            icon: "chevron-right",
            items: [
                { id: "next", defaultKeys: "Right" },
                { id: "previous", defaultKeys: "Left" },
                { id: "next-folder", defaultKeys: "PgDown" },
                { id: "previous-folder", defaultKeys: "PgUp" },
                { id: "navigate-back", defaultKeys: "Alt+Left" },
                { id: "navigate-forward", defaultKeys: "Alt+Right" },
                { id: "open", defaultKeys: "Ctrl+O" }
            ]
        },
        {
            name: "Canvas & Viewing",
            icon: "eye",
            items: [
                { id: "fit", defaultKeys: "F" },
                { id: "actual", defaultKeys: "1" },
                { id: "zoom-in", defaultKeys: "+" },
                { id: "zoom-out", defaultKeys: "-" },
                { id: "rotate", defaultKeys: "R" },
                { id: "background", defaultKeys: "B" },
                { id: "fullscreen", defaultKeys: "F11" },
                { id: "frameless", defaultKeys: "Ctrl+F11" }
            ]
        },
        {
            name: "Panes & Workspaces",
            icon: "split",
            items: [
                { id: "grid", defaultKeys: "G" },
                { id: "filmstrip", defaultKeys: "T" },
                { id: "tree", defaultKeys: "Ctrl+B" },
                { id: "view-combined", defaultKeys: "Ctrl+Shift+G" },
                { id: "sort", defaultKeys: "S" },
                { id: "sort-reverse", defaultKeys: "Shift+S" },
                { id: "palette", defaultKeys: "Ctrl+Shift+P" },
                { id: "settings", defaultKeys: "Ctrl+," }
            ]
        },
        {
            name: "Selection & Files",
            icon: "folder",
            items: [
                { id: "filter", defaultKeys: "Ctrl+F" },
                { id: "select-all", defaultKeys: "Ctrl+A" },
                { id: "clear-selection", defaultKeys: "Ctrl+D" },
                { id: "invert-selection", defaultKeys: "Ctrl+I" },
                { id: "grid-zoom-in", defaultKeys: "Ctrl+=" },
                { id: "grid-zoom-out", defaultKeys: "Ctrl+-" },
                { id: "delete-selection", defaultKeys: "Delete" },
                { id: "delete-current-file", defaultKeys: "Ctrl+Delete" },
                { id: "delete-current-folder", defaultKeys: "Ctrl+Shift+Delete" },
                { id: "copy-path", defaultKeys: "Ctrl+C" },
                { id: "copy-file", defaultKeys: "Ctrl+Shift+C" },
                { id: "copy-image", defaultKeys: "Ctrl+Alt+C" },
                { id: "reveal-in-file-manager", defaultKeys: "Ctrl+Alt+R" },
                { id: "open-terminal", defaultKeys: "Ctrl+Alt+T" }
            ]
        }
    ]

    readonly property var registry: {
        const table = ({})
        for (const command of viewer.commands) table[command.id] = command
        return table
    }
    function commandLabel(cmdId) { return registry[cmdId] ? registry[cmdId].label : cmdId }
    // The key presses of a command, one text per press: a chord such as "Ctrl+K, Ctrl+C" has two.
    function keySteps(cmdId, defaultKey) {
        const command = registry[cmdId]
        if (command && command.steps.length > 0) return command.steps
        return defaultKey ? [defaultKey] : []
    }
    // The keys of one press. A "+" separates keys only when a key follows it; at the end it is the plus key itself.
    function keysOf(step) { return step.split(/\+(?!$)/) }
    // Everything drawn for a shortcut, in order: key caps, and the marks between them.
    function keyParts(cmdId, defaultKey) {
        const parts = []
        keySteps(cmdId, defaultKey).forEach((step, press) => {
            if (press > 0) parts.push({ text: ",", cap: false })
            keysOf(step).forEach((key, at) => {
                if (at > 0) parts.push({ text: "+", cap: false })
                parts.push({ text: key, cap: true })
            })
        })
        return parts.length ? parts : [{ text: "unbound", cap: true, unbound: true }]
    }

    function itemMatches(item) {
        if (!dialog.filterText) return true
        const labelMatch = commandLabel(item.id).toLowerCase().indexOf(dialog.filterText) >= 0
        const idMatch = item.id.toLowerCase().indexOf(dialog.filterText) >= 0
        const key = keySteps(item.id, item.defaultKeys).join(", ").toLowerCase()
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

    onOpened: {
        searchField.text = ""
        Qt.callLater(() => searchField.forceActiveFocus())
    }

    contentItem: ColumnLayout {
        spacing: Theme.gapMd

        // Top Search Bar & Subtitle
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gapSm

            UiTextField {
                id: searchField
                searchIcon: true
                placeholderText: "Search shortcuts (e.g. zoom, grid, copy, delete)..."
                Layout.fillWidth: true
                Accessible.name: "Search shortcuts"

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
                    tip: "Clear search"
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
                                text: "No shortcuts match \"" + searchField.text + "\""
                                color: Theme.text
                                font.pixelSize: Theme.textTitle
                                font.weight: Font.DemiBold
                                Layout.alignment: Qt.AlignHCenter
                            }

                            Label {
                                textFormat: Text.PlainText
                                text: "Try searching for an action like 'zoom', 'folder', or a key like 'Ctrl'."
                                color: Theme.muted
                                font.pixelSize: Theme.textBody
                                Layout.alignment: Qt.AlignHCenter
                            }

                            UiButton {
                                text: "Clear filter"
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
                                            text: matches + " match" + (matches === 1 ? "" : "es")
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
                                                    model: dialog.keyParts(shortcutRow.modelData.id, shortcutRow.modelData.defaultKeys)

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
                                                            color: parent.modelData.unbound || !parent.modelData.cap ? Theme.muted : Theme.text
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

        // Footer Row: Hints & Customization Bridge
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.gapXs
            spacing: Theme.gapMd

            UiIcon {
                name: "info"
                size: 14
                color: Theme.muted
            }

            Label {
                textFormat: Text.PlainText
                text: "Press ? or F1 anytime to open • Esc to close"
                color: Theme.muted
                font.pixelSize: Theme.textCaption
                Layout.fillWidth: true
            }

            UiButton {
                text: "Customize shortcuts in Settings…"
                iconName: "keyboard"
                tip: "Open full shortcut customization table in Settings (Ctrl+,)"
                onClicked: {
                    dialog.close()
                    if (host && host.openSettings) {
                        host.openSettings("controls", true)
                    } else if (host && host.handleViewCommand) {
                        host.handleViewCommand("settings")
                    }
                }
            }

            UiButton {
                text: "Done"
                onClicked: dialog.close()
            }
        }
    }
}

