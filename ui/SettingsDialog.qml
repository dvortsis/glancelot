import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Glancelot

// Settings, appearance and the command list in one place. Wide dialogs use a section sidebar; narrow ones
// switch to a scrollable section strip above the content. "Controls" is also the command palette:
// search, run and remap every command from the keyboard.
UiDialog {
    id: dialog
    objectName: "settingsDialog"
    required property var host     // the application window: invoke(), routeAllows(), fuzzyMatch(), frameless
    required property var photoCanvas
    property string section: "appearance"
    property string bindingMessage: ""
    property bool bindingFailed: false
    property string bindingAt: "" // the command whose row shows the message; "" puts it above the list
    function tellBinding(id, message, failed) {
        bindingAt = id; bindingMessage = message; bindingFailed = failed
        const row = commandMatches.findIndex(command => command.id === id)
        if (message.length && row >= 0) Qt.callLater(() => {
            commandRows.forceLayout()
            const item = commandRepeater.itemAt(row)
            if (item) item.revealNews()
        })
    }
    function saveBinding(id, label, sequence) {
        const ok = viewer.setBinding(id, sequence)
        tellBinding(id, ok ? (sequence.length ? qsTr("Shortcut for “%1” is now %2.").arg(label).arg(sequence) : qsTr("Shortcut for “%1” cleared.").arg(label)) : viewer.status, !ok)
    }
    // IN-06: the other commands lose the shortcut first, because two can't have it. If a step fails, they get it back.
    function takeBinding(id, label, sequence, owners) {
        const cleared = []
        let ok = true
        for (const owner of owners) {
            ok = viewer.setBinding(owner.id, "")
            if (!ok) break
            cleared.push(owner)
        }
        ok = ok && viewer.setBinding(id, sequence)
        const failure = ok ? "" : viewer.status
        if (!ok) for (const owner of cleared) viewer.setBinding(owner.id, owner.binding)
        tellBinding(id, ok ? qsTr("Shortcut for “%1” is now %2. Without a shortcut now: %3.").arg(label).arg(sequence).arg(owners.map(owner => owner.label).join(", ")) : failure, !ok)
    }
    property string settingsFeedback: ""
    // The question before a reset. The command "Reset workspace layout" asks it too, without the settings behind it.
    readonly property bool asking: resetConfirm.visible
    function askReset(what) { resetConfirm.ask(what) }
    readonly property bool wide: availableWidth >= Math.max(600, 400 * Theme.textScale) // large text needs the sidebar's room for the settings
    readonly property bool cramped: !wide && tight && parent.height < 480 && Theme.textScale > 1.25 // smaller gaps, so that the page shows a whole row
    readonly property var sections: [
        { id: "appearance", label: qsTr("Appearance"), icon: "appearance" },
        { id: "viewing", label: qsTr("Viewing"), icon: "eye" },
        { id: "browsing", label: qsTr("Browsing"), icon: "folder" },
        { id: "controls", label: qsTr("Controls"), icon: "keyboard" },
        { id: "capabilities", label: qsTr("Capabilities"), icon: "computer" }, // D2
        { id: "about", label: qsTr("About"), icon: "info" }
    ]
    readonly property int sectionIndex: Math.max(0, sections.findIndex(item => item.id === section))
    // STACK-F049: pane layout presets obey the one canonical lock/freeze state (paneLayout, shared with the monitor
    // coordinator) and wait while a display transaction is saving it.
    readonly property var monitor: typeof monitorCustomization !== "undefined" ? monitorCustomization : null
    readonly property bool layoutSaving: monitor !== null && monitor.saving
    readonly property var paneNames: ({ tree: qsTr("Folder tree"), preview: qsTr("Image preview"), grid: qsTr("File grid"),
                                         filmstrip: qsTr("Filmstrip"), topbar: qsTr("Top toolbar"), statusbar: qsTr("Status toolbar") })
    readonly property var frozenPanes: {
        const panes = paneLayout.panes, names = []
        for (const id in panes) if (panes[id].frozen) names.push(paneNames[id] || id)
        return names
    }
    // About 70 characters of small text: a readable line length for descriptions and the controls stacked under them.
    readonly property FontMetrics noteMetrics: FontMetrics { font.pixelSize: Theme.textSmall }
    readonly property real measure: Math.round(noteMetrics.averageCharacterWidth * 70)
    readonly property string savingReason: qsTr("Unavailable while display preferences are saving.")
    readonly property string presetBlockedReason: paneLayout.locked ? qsTr("Unlock the workspace layout to apply a pane layout preset.")
        : frozenPanes.length ? qsTr("Frozen: %1. Unfreeze to apply a pane layout preset.").arg(frozenPanes.join(", "))
        : layoutSaving ? qsTr("Display preferences are saving. Apply the preset when they finish.") : ""
    // F049 follow-up R2: why the last Save or Apply was refused, shown right under the control that was used.
    property string presetSaveRefusal: ""
    property string presetApplyRefusal: ""
    // The layout feedback last shown inline as a refusal: the general layout note never repeats it, even after the
    // inline note was cleared by editing (the layout keeps that feedback until its next change).
    property string presetRefusalShown: ""
    // True while this dialog's own Save or Apply runs: the layout's change signal it causes is the refusal itself.
    property bool presetRequestRunning: false
    title: qsTr("Settings")

    // Any other change of the layout is a new message (even one with the same text as the refusal), so the general note
    // may show it again.
    Connections {
        target: paneLayout
        function onChanged() { if (!dialog.presetRequestRunning) dialog.presetRefusalShown = "" }
    }
    function savePanePreset() {
        presetRequestRunning = true
        const saved = paneLayout.savePreset(presetName.text.trim())
        presetRequestRunning = false
        if (saved) { presetName.text = ""; presetSaveRefusal = ""; return }
        presetSaveRefusal = presetRefusalShown = paneLayout.feedback
        Qt.callLater(revealItem, saveRefusalNote)
    }
    function applyPanePreset() {
        presetRequestRunning = true
        const applied = paneLayout.applyPreset(presetChoice.currentText)
        presetRequestRunning = false
        if (applied) { presetApplyRefusal = ""; return }
        presetApplyRefusal = presetRefusalShown = paneLayout.feedback
        Qt.callLater(revealItem, applyRefusalNote)
    }
    function scrollerOf(item) {
        let flick = item.parent
        while (flick && !(typeof flick.contentY === "number" && flick.contentItem)) flick = flick.parent
        return flick
    }
    // Scrolls the page just enough to show item (a note that appeared under the control in use). One that is higher than the page
    // shows its beginning.
    function revealItem(item) {
        const flick = scrollerOf(item)
        if (!flick || !item.visible) return
        const top = item.mapToItem(flick.contentItem, 0, 0).y, bottom = top + item.height + Theme.gapSm
        if (bottom > flick.contentY + flick.height) flick.contentY = Math.min(top, bottom - flick.height, Math.max(0, flick.contentHeight - flick.height))
        else if (top < flick.contentY) flick.contentY = Math.max(0, top - Theme.gapSm)
    }
    // For the arrow keys on an item that is higher than the page (large text in a small window): scrolls on in it, up (-1) or down (1).
    // False when there is nothing more of it that way. When the page was scrolled away from it, as the wheel does, and the arrows at the
    // end of a list, one key brings its nearest part back.
    function scrollThrough(item, step) {
        const flick = scrollerOf(item)
        if (!flick || item.height <= flick.height) return false
        const top = item.mapToItem(flick.contentItem, 0, 0).y, bottom = top + item.height
        if (step < 0 && bottom <= flick.contentY) { flick.contentY = bottom - flick.height; return true }
        if (step > 0 && top >= flick.contentY + flick.height) { flick.contentY = top; return true }
        const hidden = step > 0 ? bottom - flick.contentY - flick.height : flick.contentY - top
        if (hidden < 1) return false
        flick.contentY += step * Math.min(hidden, 0.7 * flick.height)
        return true
    }

    function cleanPath(url) {
        let path = url.toString()
        if (path.startsWith("file:///")) {
            path = path.slice(7)
            if (Qt.platform.os === "windows" && path.length > 2 && path.charAt(0) === '/' && path.charAt(2) === ':') {
                path = path.slice(1)
            }
        }
        return path
    }

    function rowMatches(label, desc) {
        if (!settingsSearch.text.trim()) return true
        const q = settingsSearch.text.trim().toLowerCase()
        if (label && label.toLowerCase().indexOf(q) >= 0) return true
        if (desc && desc.toLowerCase().indexOf(q) >= 0) return true
        return host.fuzzyMatch(label || "", q) || (desc ? host.fuzzyMatch(desc, q) : false)
    }

    function sectionMatches(secId) {
        if (!settingsSearch.text.trim()) return true
        const q = settingsSearch.text.trim().toLowerCase()
        const sec = sections.find(s => s.id === secId)
        if (sec && (sec.label.toLowerCase().indexOf(q) >= 0 || host.fuzzyMatch(sec.label, q))) return true
        if (secId === "appearance") {
            return rowMatches("Mode", "Follow system matches the light or dark setting of your desktop")
                || rowMatches("Palette", "Palettes colour the interface")
                || rowMatches("High contrast", "Follow system Always on desktop")
                || rowMatches("Text size", "Scale interface text and controls")
                || rowMatches("Reduced motion", "Disables non-essential animations")
        }
        if (secId === "viewing") {
            return rowMatches("Fit current photo", "Each newly opened photo starts at Shrink only")
                || rowMatches("Mouse wheel", "Ctrl + wheel always zooms at the pointer")
                || rowMatches("Canvas backdrop", "Steps through the backdrop colours")
                || rowMatches("Exact pixels when enlarged", "Nearest-neighbour sampling shows each pixel as a sharp square smooth")
                || rowMatches("Frameless window", "Hides the system title bar")
        }
        if (secId === "browsing") {
            return rowMatches("Workspace layout", "Arrange panes lock")
                || rowMatches("Pane layout presets", "Review Browse Default saved pane layouts")
                || rowMatches("File order", "Order of photos inside a folder")
                || rowMatches("Reverse file order", "")
                || rowMatches("At the end of a folder", "What Next and Previous do")
                || rowMatches("Next photo after a mark", "Stars pick reject label rating")
                || rowMatches("Show filmstrip", "Thumbnails of the current folder")
                || rowMatches("Pin folder tree open", "Keeps the folder panel visible")
                || rowMatches("Show hidden files and folders", "Includes items whose name begins with a dot marked as hidden .xmp files with ratings and edits")
                || fileOpeningRows.anyMatch
        }
        if (secId === "controls") {
            for (const c of viewer.commands) {
                if (host.fuzzyMatch(c.label, q) || c.label.toLowerCase().indexOf(q) >= 0 || c.id.toLowerCase().indexOf(q) >= 0) return true
            }
            return false
        }
        if (secId === "capabilities") return capabilityPage.anyMatch(q)
        if (secId === "about") {
            return aboutPage.anyMatch()
                || rowMatches("Settings management", "Export import backup reset")
                || rowMatches("Type", "Geist fonts")
        }
        return true
    }

    function openSection(id, focusSearch) {
        if (sections.findIndex(item => item.id === id) >= 0) section = id
        if (!opened) open()
        if (focusSearch) { resetCommandList(); Qt.callLater(() => commandSearch.forceActiveFocus(Qt.ShortcutFocusReason)) }
        else Qt.callLater(focusSection)
    }
    function focusSection() {
        nav.forceLayout() // just opened for the first time, the list may have no buttons yet
        const button = nav.itemAtIndex(sectionIndex)
        if (button) button.forceActiveFocus(Qt.TabFocusReason)
    }
    // Settings is already open, so its own row is listed for remapping but is not runnable.
    // INPUT-02: the window's scope data (routeAllows) replaced its grid allow-list; behaviour in the grid view is unchanged.
    function commandRunnable(id) { return id !== "settings" && host.routeAllows(id) }
    // Why a command cannot run right now, shown in visible text on its row (empty when it can run).
    function unavailableReason(id) { return id === "settings" ? qsTr("Open now") : (commandRunnable(id) ? "" : host.routeBlockedReason(id)) }
    function run(id) {
        if (!commandRunnable(id)) return
        if (id === "palette") { openSection("controls", true); return }
        if (id === "about") { openSection("about", false); return }
        close()
        host.invoke(id)
    }
    // ---- The command list. One command is highlighted, and it is the one Enter runs. Everything is computed from the
    // current text at once, so Enter right after a quick query never runs a match of the older text.
    readonly property var commandMatches: rankedCommands(commandSearch.text)
    property int commandHighlight: 0
    readonly property var highlightedCommand: commandMatches[commandHighlight] || null
    // Whether a word of the text begins with the part: the character before it is no letter (letters have two cases) or digit.
    function startsWord(text, part) {
        for (let at = text.indexOf(part); at >= 0; at = text.indexOf(part, at + 1)) {
            const before = text.charAt(at - 1)
            if (before.toLowerCase() === before.toUpperCase() && !(before >= "0" && before <= "9")) return true
        }
        return false
    }
    // How well a label answers a query; smaller is better, -1 is no match.
    function matchTier(label, query) {
        if (!query.length) return 0
        const text = label.toLowerCase()
        if (text === query) return 0
        if (text.startsWith(query)) return 1
        if (startsWord(text, query)) return 2
        if (text.indexOf(query) >= 0) return 3
        if (query.split(" ").every(word => startsWord(text, word))) return 4 // the words in another order
        return host.fuzzyMatch(label, query) ? 5 : -1
    }
    // The commands that match, best first; equal matches keep the registry's order. Availability does not change the
    // order: a better match that cannot run now still shows its reason instead of giving way to another command.
    function rankedCommands(text) {
        const query = text.trim().replace(/\s+/g, " ").toLowerCase(), tiers = [[], [], [], [], [], []]
        for (const command of viewer.commands) {
            const tier = matchTier(command.label, query)
            if (tier >= 0) tiers[tier].push(command)
        }
        return [].concat(...tiers)
    }
    function resetCommandList() {
        commandSearch.text = ""
        commandHighlight = 0
        commandPage.contentItem.contentY = 0
        Qt.callLater(revealHighlight)
    }
    function revealHighlight() {
        commandRows.forceLayout() // the rows a new query shows or hides take their places before the scroll is worked out
        const row = commandRepeater.itemAt(commandHighlight)
        if (row) revealItem(row)
    }
    // Focus stays in the field, so a screen reader is told which row is highlighted and how many there are.
    function moveHighlight(step) {
        const next = Math.max(0, Math.min(commandMatches.length - 1, commandHighlight + step))
        if (next !== commandHighlight) { commandHighlight = next; announceTimer.restart() }
        revealHighlight()
    }
    function focusHighlighted() {
        const row = highlightedCommand ? commandRepeater.itemAt(commandHighlight) : null
        if (row) row.runButton.forceActiveFocus(Qt.TabFocusReason)
        return row !== null
    }
    function highlightAnnouncement() {
        if (!highlightedCommand) return qsTr("No command matches “%1”.").arg(commandSearch.text)
        const reason = unavailableReason(highlightedCommand.id)
        const place = qsTr("%1 of %2").arg(commandHighlight + 1).arg(commandMatches.length)
        return [highlightedCommand.label, reason, place].filter(part => part.length).join(", ")
    }
    function runHighlighted() {
        if (!highlightedCommand) return
        if (commandRunnable(highlightedCommand.id)) { run(highlightedCommand.id); return }
        revealHighlight() // the row says why it cannot run
        announceTimer.restart()
    }
    Timer { // one announcement when typing or a held arrow key pauses, not one per step
        id: announceTimer
        interval: 250
        onTriggered: if (commandSearch.activeFocus) commandSearch.Accessible.announce(dialog.highlightAnnouncement())
    }
    onClosed: { settingsSearch.text = ""; resetCommandList(); tellBinding("", "", false); settingsFeedback = ""; presetSaveRefusal = ""; presetApplyRefusal = "" }

    component SectionLabel: Label {
        textFormat: Text.PlainText
        color: Theme.muted
        font.pixelSize: Theme.textSmall
        font.weight: Font.DemiBold
        Layout.topMargin: Theme.gapSm
        Layout.fillWidth: true
        Accessible.role: Accessible.Heading
    }
    component Note: Label {
        textFormat: Text.PlainText
        color: Theme.muted
        font.pixelSize: Theme.textSmall
        wrapMode: Text.Wrap
        lineHeight: 1.4
        Layout.fillWidth: true
    }
    component PageHeading: Label {
        textFormat: Text.PlainText
        visible: dialog.wide && text.length > 0 // the narrow section strip already names the page
        color: Theme.text
        font.pixelSize: Theme.textHeading
        font.weight: Font.DemiBold
        font.letterSpacing: -0.2
        Layout.bottomMargin: Theme.gapXs
        Accessible.role: Accessible.Heading
    }
    component Page: ScrollView {
        id: page
        property string heading
        default property alias body: column.data
        clip: true
        contentWidth: availableWidth
        ScrollBar.vertical: UiScrollBar { parent: page; x: page.width - width; height: page.availableHeight }
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: column
            width: page.availableWidth - Theme.gapMd // keeps rows clear of the scroll bar
            spacing: Theme.gapSm
            PageHeading { text: page.heading }
        }
    }

    GridLayout {
        anchors.fill: parent
        columns: dialog.wide ? 2 : 1
        rowSpacing: dialog.cramped ? Theme.gapXs : Theme.gapMd
        columnSpacing: Theme.gapXl

        ColumnLayout {
            id: sidebarCol
            Layout.preferredWidth: dialog.wide ? 200 : -1
            Layout.fillWidth: !dialog.wide
            Layout.fillHeight: dialog.wide
            spacing: dialog.cramped ? Theme.gapXs : Theme.gapSm

            UiTextField {
                id: settingsSearch
                objectName: "settingsSearch"
                Layout.fillWidth: true
                searchIcon: true
                placeholderText: qsTr("Search settings...")
                Accessible.name: qsTr("Search settings")
                Accessible.description: qsTr("Filters visible settings across all sections.")
                onTextChanged: {
                    if (text.trim().length > 0 && !dialog.sectionMatches(dialog.section)) {
                        for (const sec of dialog.sections) {
                            if (dialog.sectionMatches(sec.id)) {
                                dialog.section = sec.id
                                break
                            }
                        }
                    }
                }
            }

            ListView {
                id: nav
                objectName: "settingsNav"
                orientation: dialog.wide ? ListView.Vertical : ListView.Horizontal
                Layout.fillWidth: true
                Layout.fillHeight: dialog.wide
                Layout.preferredHeight: dialog.wide ? -1 : Theme.controlHeight
                spacing: Theme.gapXxs
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: dialog.sections
                currentIndex: dialog.sectionIndex
                Accessible.role: Accessible.PageTabList
                Accessible.name: qsTr("Settings sections")
                delegate: UiButton {
                    required property var modelData
                    required property int index
                    visible: dialog.sectionMatches(modelData.id)
                    width: dialog.wide ? ListView.view.width : implicitWidth
                    text: modelData.label
                    iconName: dialog.wide ? modelData.icon : "" // the narrow strip keeps every section label visible
                    alignment: dialog.wide ? Qt.AlignLeft : Qt.AlignHCenter // leading bar in the sidebar, underline in the strip
                    selected: dialog.section === modelData.id // not checkable: clicking the current section must not clear it
                    Accessible.role: Accessible.PageTab
                    Accessible.selected: selected
                    onClicked: dialog.section = modelData.id
                    // Up/Down (sidebar) or Left/Right (strip) move between sections, like a tab list.
                    Keys.onUpPressed: if (dialog.wide && index > 0) { dialog.section = dialog.sections[index - 1].id; dialog.focusSection() }
                    Keys.onDownPressed: if (dialog.wide && index < dialog.sections.length - 1) { dialog.section = dialog.sections[index + 1].id; dialog.focusSection() }
                    Keys.onLeftPressed: if (!dialog.wide && index > 0) { dialog.section = dialog.sections[index - 1].id; dialog.focusSection() }
                    Keys.onRightPressed: if (!dialog.wide && index < dialog.sections.length - 1) { dialog.section = dialog.sections[index + 1].id; dialog.focusSection() }
                }
                onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: dialog.sectionIndex

            Page {
                heading: qsTr("Appearance")
                SettingRow {
                    label: qsTr("Mode")
                    description: qsTr("Follow system matches the light or dark setting of your desktop.")
                    visible: dialog.rowMatches(label, description)
                    modified: theme.mode !== "system"
                    UiComboBox {
                        model: [qsTr("Follow system"), qsTr("Dark"), qsTr("Light")]
                        currentIndex: ["system", "dark", "light"].indexOf(theme.mode)
                        onActivated: theme.mode = ["system", "dark", "light"][currentIndex]
                        Accessible.name: qsTr("Mode")
                    }
                }
                SettingRow {
                    label: qsTr("Text size")
                    description: qsTr("Scale interface text and controls proportionally.")
                    visible: dialog.rowMatches(label, description)
                    modified: Math.abs(viewer.textScale - 1.0) > 0.01
                    Row {
                        id: textSizes
                        objectName: "textSizeChoice"
                        readonly property var sizes: [1, 1.25, 1.5, 2]
                        // A size between two of them, from a settings file, counts as the nearer one.
                        readonly property real chosen: sizes.reduce((best, size) => Math.abs(size - viewer.textScale) < Math.abs(best - viewer.textScale) ? size : best)
                        spacing: Theme.gapXs
                        Accessible.role: Accessible.Grouping
                        Accessible.name: qsTr("Text size")
                        Repeater {
                            model: textSizes.sizes
                            delegate: ChoiceButton {
                                required property real modelData
                                objectName: "textSize-" + Math.round(modelData * 100)
                                text: qsTr("%1%").arg(Math.round(modelData * 100))
                                selected: textSizes.chosen === modelData
                                onClicked: viewer.textScale = modelData
                                Accessible.name: qsTr("%1% text scale").arg(Math.round(modelData * 100))
                            }
                        }
                    }
                }
                UiSwitch {
                    Layout.fillWidth: true
                    text: qsTr("Reduced motion")
                    description: qsTr("Disables non-essential animations across the interface.")
                    visible: dialog.rowMatches(text, description)
                    checked: viewer.reducedMotion
                    onToggled: viewer.reducedMotion = checked
                }
                SectionLabel { text: qsTr("Palette"); visible: dialog.rowMatches("Palette", "Themes and color palettes") || dialog.rowMatches("High contrast", "Follow system Always on desktop") }
                ThemePicker { Layout.fillWidth: true; visible: dialog.rowMatches("Palette", "Themes and color palettes") || dialog.rowMatches("High contrast", "Follow system Always on desktop") }
                Note {
                    text: theme.error || qsTr("Changes apply immediately and are saved. Palettes colour the interface only; photo pixels and the canvas backdrop are unchanged.")
                    color: theme.error ? Theme.danger : Theme.muted
                    visible: dialog.rowMatches("Palette", text)
                }
                UiButton {
                    objectName: "reset-appearance"
                    Layout.maximumWidth: parent.width
                    text: qsTr("Reset appearance to defaults…")
                    variant: "outline"
                    Layout.topMargin: Theme.gapSm
                    visible: dialog.rowMatches(text, "Reset appearance settings to default values")
                    onClicked: resetConfirm.ask("appearance")
                }
            }

            Page {
                heading: qsTr("Viewing")
                SettingRow {
                    label: qsTr("Fit current photo")
                    description: viewer.imageWidth > 0 ? qsTr("Each newly opened photo starts at Shrink only.") : qsTr("Open a photo to change how it fits.")
                    visible: dialog.rowMatches(label, description)
                    UiComboBox {
                        readonly property var modes: ["shrink", "fit", "fill", "width", "height", "actual"]
                        model: [qsTr("Shrink only"), qsTr("Fit"), qsTr("Fill"), qsTr("Fit width"), qsTr("Fit height"), qsTr("Actual size")]
                        currentIndex: modes.indexOf(dialog.photoCanvas.fitMode)
                        displayText: currentIndex < 0 ? qsTr("Custom zoom") : currentText
                        enabled: viewer.imageWidth > 0
                        onActivated: { if (modes[currentIndex] === "actual") dialog.photoCanvas.actualSize(); else dialog.photoCanvas.fit(modes[currentIndex]) }
                        Accessible.name: qsTr("Fit current photo")
                    }
                }
                SettingRow {
                    label: qsTr("Mouse wheel")
                    description: qsTr("Ctrl + wheel always zooms at the pointer; Shift + wheel pans sideways.")
                    visible: dialog.rowMatches(label, description)
                    modified: viewer.wheelMode !== "navigate"
                    UiComboBox {
                        model: [qsTr("Next / previous photo"), qsTr("Zoom"), qsTr("Pan")]
                        currentIndex: ["navigate", "zoom", "pan"].indexOf(viewer.wheelMode)
                        onActivated: viewer.wheelMode = ["navigate", "zoom", "pan"][currentIndex]
                        Accessible.name: qsTr("Mouse wheel")
                    }
                }
                SettingRow {
                    label: qsTr("Canvas backdrop")
                    modified: dialog.photoCanvas.backdrop !== "#191919"
                    description: dialog.host.gridMode ? qsTr("Switch to photo view to change the canvas backdrop.")
                        : viewer.bindingFor("background").length ? qsTr("Steps through the backdrop colours behind the photo (%1).").arg(viewer.bindingFor("background"))
                        : qsTr("Steps through the backdrop colours behind the photo.")
                    visible: dialog.rowMatches(label, description)
                    UiButton { text: qsTr("Next backdrop"); variant: "outline"; enabled: !dialog.host.gridMode; onClicked: dialog.host.invoke("background") }
                }
                UiSwitch {
                    Layout.fillWidth: true
                    objectName: "exactPixels"
                    text: qsTr("Exact pixels when enlarged")
                    description: qsTr("Shows each pixel as a sharp square. Otherwise enlarged photos are smooth.")
                    visible: dialog.rowMatches(text, description) || dialog.rowMatches("Nearest-neighbour sampling", "")
                    modified: viewer.exactPixels
                    checked: viewer.exactPixels
                    onToggled: viewer.exactPixels = checked
                }
                UiSwitch {
                    Layout.fillWidth: true
                    text: qsTr("Frameless window")
                    description: qsTr("Hides the system title bar. Drag the top bar to move the window.")
                    visible: dialog.rowMatches(text, description)
                    checked: dialog.host.frameless
                    onToggled: dialog.host.frameless = checked
                }
                Note {
                    text: qsTr("Drag to pan. Hold the right mouse button for a 100% loupe. Double-click toggles full screen.")
                    visible: dialog.rowMatches("Viewing controls", text)
                }
                UiButton {
                    objectName: "reset-viewing"
                    Layout.maximumWidth: parent.width
                    text: qsTr("Reset viewing to defaults…")
                    variant: "outline"
                    Layout.topMargin: Theme.gapSm
                    visible: dialog.rowMatches(text, "Reset viewing settings to default values")
                    onClicked: resetConfirm.ask("viewing")
                }
            }

            Page {
                heading: qsTr("Browsing")
                SectionLabel { text: qsTr("Workspace layout") }
                UiButton {
                    objectName: "openMonitorSettings"
                    text: qsTr("Displays and workspaces…")
                    Layout.fillWidth: true
                    onClicked: { dialog.close(); host.invoke("monitor-settings") }
                }
                UiButton {
                    text: qsTr("Arrange panes")
                    onClicked: { dialog.close(); dialog.host.invoke("arrange-panes") }
                }
                UiSwitch {
                    objectName: "layoutLock"
                    Layout.fillWidth: true
                    text: qsTr("Lock workspace layout")
                    description: dialog.layoutSaving ? dialog.savingReason : qsTr("Keep pane positions and sizes fixed while using their contents.")
                    checked: paneLayout.locked
                    enabled: !dialog.layoutSaving
                    onToggled: paneLayout.locked = checked
                }
                // Reset also clears the lock and every freeze, so it sits with the lock rather than with one pane's placement.
                UiButton {
                    objectName: "layoutReset"
                    text: qsTr("Reset workspace layout…")
                    variant: "outline"
                    enabled: !dialog.layoutSaving
                    Accessible.description: resetNote.text
                    onClicked: resetConfirm.ask("layout")
                }
                Note {
                    id: resetNote
                    Layout.maximumWidth: dialog.measure
                    text: dialog.layoutSaving ? dialog.savingReason : qsTr("Restores the default pane placement, sizes and view, and turns off the lock and every freeze.")
                }
                // F049 presets: apply a saved arrangement in one step; save the current one under a name. Named and scoped
                // apart from the per-window display workspace presets behind "Displays and workspaces…". The controls stack
                // under the text so the description keeps a readable line length at every width.
                SectionLabel { objectName: "layoutPresetHeading"; text: qsTr("Pane layout presets") }
                Note {
                    objectName: "layoutPresetScope"
                    Layout.maximumWidth: dialog.measure
                    text: qsTr("Saved for every window; applies to this window's docked panes. Never changes lock, freeze or displays.")
                }
                // Control rows fill the column so they end at the same right edge as the switches and pane controls above
                // and below; only the prose is held to the measure.
                RowLayout {
                    spacing: Theme.gapSm
                    Layout.fillWidth: true
                    UiComboBox {
                        id: presetChoice
                        objectName: "layoutPresetChoice"
                        Layout.fillWidth: true
                        model: paneLayout.presetNames
                        Accessible.name: qsTr("Pane layout preset")
                        onActivated: dialog.presetApplyRefusal = ""
                    }
                    UiButton {
                        objectName: "layoutPresetApply"
                        text: qsTr("Apply")
                        enabled: dialog.presetBlockedReason.length === 0 && presetChoice.currentIndex >= 0
                        Accessible.description: dialog.presetBlockedReason || dialog.presetApplyRefusal
                        onClicked: dialog.applyPanePreset()
                    }
                    UiButton {
                        objectName: "layoutPresetDelete"
                        text: qsTr("Delete")
                        variant: "outline"
                        enabled: presetChoice.currentIndex >= 0 && !paneLayout.isBuiltInPreset(presetChoice.currentText)
                        onClicked: { dialog.presetApplyRefusal = ""; paneLayout.deletePreset(presetChoice.currentText) }
                    }
                }
                // Why Apply is unavailable (muted), or why the last Apply was refused (danger), right under the row.
                Note {
                    objectName: "layoutPresetBlocked"
                    Layout.maximumWidth: dialog.measure
                    visible: dialog.presetBlockedReason.length > 0
                    text: dialog.presetBlockedReason
                }
                Note {
                    id: applyRefusalNote
                    objectName: "layoutPresetApplyRefusal"
                    Layout.maximumWidth: dialog.measure
                    visible: dialog.presetBlockedReason.length === 0 && dialog.presetApplyRefusal.length > 0
                    text: dialog.presetApplyRefusal
                    color: Theme.danger
                    // The layout sizes the note after it appears; reveal it again once its height is known.
                    onHeightChanged: if (visible && height > 0) Qt.callLater(dialog.revealItem, applyRefusalNote)
                }
                // Stacked like the preset row: the name field shares the preset choice's left edge and Save ends with Delete.
                Label {
                    textFormat: Text.PlainText
                    objectName: "layoutPresetSaveLabel"
                    text: qsTr("Save pane layout as")
                    color: Theme.text
                    font.pixelSize: Theme.textBody
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.gapSm
                }
                RowLayout {
                    spacing: Theme.gapSm
                    Layout.fillWidth: true
                    UiTextField {
                        id: presetName
                        objectName: "layoutPresetName"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Pane layout name")
                        maximumLength: 40
                        Accessible.name: qsTr("Name for the new pane layout preset")
                        Accessible.description: dialog.presetSaveRefusal
                        onTextEdited: dialog.presetSaveRefusal = ""
                        onAccepted: dialog.savePanePreset()
                    }
                    UiButton {
                        objectName: "layoutPresetSave"
                        text: qsTr("Save")
                        enabled: presetName.text.trim().length > 0
                        onClicked: dialog.savePanePreset()
                    }
                }
                Note {
                    id: saveRefusalNote
                    objectName: "layoutPresetSaveRefusal"
                    Layout.maximumWidth: dialog.measure
                    visible: dialog.presetSaveRefusal.length > 0
                    text: dialog.presetSaveRefusal
                    color: Theme.danger
                    onHeightChanged: if (visible && height > 0) Qt.callLater(dialog.revealItem, saveRefusalNote)
                }
                SectionLabel { text: qsTr("Pane placement") }
                SettingRow {
                    label: qsTr("Pane")
                    UiComboBox {
                        id: paneChoice
                        objectName: "layoutPaneChoice"
                        property var ids: ["tree","preview","grid","filmstrip","topbar","statusbar"]
                        model: [qsTr("Folder tree"),qsTr("Image preview"),qsTr("File grid"),qsTr("Filmstrip"),qsTr("Top toolbar"),qsTr("Status toolbar")]
                        Accessible.name: qsTr("Pane to customize")
                    }
                }
                SettingRow {
                    label: qsTr("Position")
                    UiComboBox {
                        objectName: "layoutPosition"
                        property string paneId: paneChoice.ids[paneChoice.currentIndex]
                        property var state: paneLayout.panes[paneId]
                        property var regions: ["left","right","top","bottom","center"]
                        model: [qsTr("Left"),qsTr("Right"),qsTr("Top"),qsTr("Bottom"),qsTr("Center")]
                        currentIndex: regions.indexOf(state.region)
                        enabled: !paneLayout.locked && !state.frozen
                        onActivated: paneLayout.move(paneId,regions[currentIndex],state.order)
                        Accessible.name: qsTr("Pane position")
                    }
                }
                SettingRow {
                    label: qsTr("Preferred size")
                    description: qsTr("Logical pixels; smaller windows constrain the displayed size.")
                    UiTextField {
                        objectName: "layoutExtent"
                        property string paneId: paneChoice.ids[paneChoice.currentIndex]
                        property var state: paneLayout.panes[paneId]
                        implicitWidth: 100
                        text: Math.round(state.extent)
                        enabled: !paneLayout.locked && !state.frozen
                        validator: IntValidator { bottom: 32; top: 4096 }
                        onAccepted: paneLayout.resize(paneId,Number(text))
                        Accessible.name: qsTr("Preferred pane size in logical pixels")
                    }
                }
                UiSwitch {
                    objectName: "layoutFreeze"
                    property string paneId: paneChoice.ids[paneChoice.currentIndex]
                    Layout.fillWidth: true
                    text: qsTr("Freeze this pane")
                    description: dialog.layoutSaving ? dialog.savingReason
                        : paneLayout.locked ? qsTr("Unlock the workspace layout to freeze or unfreeze a pane.")
                        : qsTr("Lock its placement and size and keep it visible.")
                    checked: paneLayout.panes[paneId].frozen
                    enabled: !paneLayout.locked && !dialog.layoutSaving
                    onToggled: paneLayout.freeze(paneId,checked)
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: Theme.gapXs
                    UiButton {
                        text: qsTr("Move earlier")
                        enabled: !paneLayout.locked && !paneLayout.panes[paneChoice.ids[paneChoice.currentIndex]].frozen
                        onClicked: {
                            const id=paneChoice.ids[paneChoice.currentIndex], state=paneLayout.panes[id]
                            paneLayout.move(id,state.region,Math.max(0,state.order-1))
                        }
                    }
                    UiButton {
                        text: qsTr("Move later")
                        enabled: !paneLayout.locked && !paneLayout.panes[paneChoice.ids[paneChoice.currentIndex]].frozen
                        onClicked: {
                            const id=paneChoice.ids[paneChoice.currentIndex], state=paneLayout.panes[id]
                            paneLayout.move(id,state.region,Math.min(99,state.order+1))
                        }
                    }
                }
                Note {
                    objectName: "layoutFeedback"
                    // A preset refusal already shows beside the control that caused it.
                    visible: paneLayout.feedback.length > 0 && paneLayout.feedback !== dialog.presetRefusalShown
                    text: paneLayout.feedback
                }

                SettingRow {
                    label: qsTr("File order")
                    description: qsTr("Order of photos inside a folder. Folders always keep natural name order.")
                    visible: dialog.rowMatches(label, description)
                    modified: viewer.sortKey !== "name"
                    UiComboBox {
                        objectName: "fileOrder"
                        readonly property var keys: ["name", "captured", "modified", "size", "dimensions", "shuffle"]
                        model: [qsTr("Name"), qsTr("Date taken"), qsTr("Date modified"), qsTr("Size"), qsTr("Dimensions"), qsTr("Shuffle")]
                        currentIndex: keys.indexOf(viewer.sortKey)
                        onActivated: viewer.sortKey = keys[currentIndex]
                        Accessible.name: qsTr("File order")
                    }
                }
                UiSwitch {
                    Layout.fillWidth: true
                    text: qsTr("Reverse file order")
                    visible: dialog.rowMatches(text, "")
                    modified: viewer.sortDescending
                    checked: viewer.sortDescending
                    onToggled: viewer.sortDescending = checked
                }
                SettingRow {
                    label: qsTr("At the end of a folder")
                    description: qsTr("What Next and Previous do after the last or first photo.")
                    visible: dialog.rowMatches(label, description)
                    modified: viewer.boundaryMode !== "continue"
                    UiComboBox {
                        model: [qsTr("Stop"), qsTr("Loop this folder"), qsTr("Continue through tree")]
                        currentIndex: ["stop", "loop", "continue"].indexOf(viewer.boundaryMode)
                        onActivated: viewer.boundaryMode = ["stop", "loop", "continue"][currentIndex]
                        Accessible.name: qsTr("At the end of a folder")
                    }
                }
                UiSwitch { // C2A
                    objectName: "cullingAdvance"
                    Layout.fillWidth: true
                    text: qsTr("Next photo after a mark")
                    description: qsTr("Goes on by itself after stars, a pick, a rejection or a label. Leave it off to give one photo several marks.")
                    visible: dialog.rowMatches(text, description)
                    modified: viewer.culling.advance
                    checked: viewer.culling.advance
                    onToggled: viewer.culling.advance = checked
                }
                UiSwitch {
                    Layout.fillWidth: true
                    text: qsTr("Show filmstrip")
                    description: qsTr("Thumbnails of the current folder under the top bar.")
                    visible: dialog.rowMatches(text, description)
                    modified: !viewer.filmstripVisible
                    checked: viewer.filmstripVisible
                    onToggled: viewer.filmstripVisible = checked
                }
                UiSwitch {
                    Layout.fillWidth: true
                    text: qsTr("Pin folder tree open")
                    description: qsTr("Keeps the folder panel visible and makes room for the photo in wider windows.")
                    visible: dialog.rowMatches(text, description)
                    modified: viewer.treePinned
                    checked: viewer.treePinned
                    onToggled: viewer.treePinned = checked
                }
                UiSwitch {
                    objectName: "hiddenItems"
                    Layout.fillWidth: true
                    text: qsTr("Show hidden files and folders")
                    description: qsTr("Includes items whose name begins with a dot, the .xmp files with ratings and edits and, on Windows, items marked as hidden.")
                    visible: dialog.rowMatches(text, description)
                    modified: viewer.hiddenItemsShown
                    checked: viewer.hiddenItemsShown
                    onToggled: viewer.hiddenItemsShown = checked
                }
                SectionLabel { text: qsTr("Opening photos"); visible: fileOpeningRows.anyMatch }
                FileOpeningSettings { id: fileOpeningRows; objectName: "fileOpeningSettings"; settings: dialog; opening: typeof fileOpening !== "undefined" ? fileOpening : null; associations: typeof fileAssociations !== "undefined" ? fileAssociations : null } // B8A
                SectionLabel { text: qsTr("This window"); visible: dialog.rowMatches("This window", "Window position memory") }
                Note {
                    text: viewer.windowSlot > 0 ? qsTr("Window %1 remembers its own last folder and photo, and reopens them the next time you start Glancelot without choosing a file.").arg(viewer.windowSlot)
                                                : qsTr("Position memory is off for this window: the settings folder is busy or unavailable, or it was turned off at launch.")
                    visible: dialog.rowMatches("This window", text)
                }
                UiButton {
                    objectName: "reset-browsing"
                    Layout.maximumWidth: parent.width
                    text: qsTr("Reset browsing to defaults…")
                    variant: "outline"
                    Layout.topMargin: Theme.gapSm
                    visible: dialog.rowMatches(text, "Reset browsing settings to default values")
                    onClicked: resetConfirm.ask("browsing")
                }
            }

            // The heading and the search field stay above the scrolling part, so the field that has the focus never scrolls
            // out of sight while the highlight moves down a long list.
            ColumnLayout {
                spacing: dialog.cramped ? Theme.gapXs : Theme.gapSm
                PageHeading { text: qsTr("Controls") }
                UiTextField {
                    id: commandSearch
                    objectName: "commandSearch"
                    Layout.fillWidth: true
                    Layout.rightMargin: Theme.gapMd // lines up with the rows
                    searchIcon: true
                    placeholderText: qsTr("Find a command")
                    Accessible.name: qsTr("Find a command")
                    Accessible.description: qsTr("Up and Down choose a command. Enter runs it. Tab moves to it.")
                    onTextChanged: { dialog.commandHighlight = 0; Qt.callLater(dialog.revealHighlight); if (activeFocus) announceTimer.restart() } // later: the rows follow the text first
                    onAccepted: dialog.runHighlighted()
                    // A held Enter runs one command, not the first row of the list that "Find a command" reopens.
                    Keys.onReturnPressed: event => { event.accepted = event.isAutoRepeat }
                    Keys.onEnterPressed: event => { event.accepted = event.isAutoRepeat }
                    Keys.onUpPressed: dialog.moveHighlight(-1)
                    Keys.onDownPressed: dialog.moveHighlight(1)
                    Keys.onTabPressed: event => { event.accepted = dialog.focusHighlighted() }
                }
                Page {
                    id: commandPage
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    onAvailableHeightChanged: if (commandSearch.activeFocus) dialog.revealHighlight()
                    Note { text: qsTr("Select a command to run it. To change a shortcut, activate its box and press the new keys (two presses make a chord such as Ctrl+K, Ctrl+C). Escape cancels; Backspace clears it.") }
                    Note {
                        visible: dialog.host.gridMode
                        text: qsTr("Commands that act on the open photo are dimmed while the grid view is showing. Their shortcuts can still be changed.")
                    }
                    Note {
                        visible: dialog.bindingMessage.length > 0 && dialog.bindingAt === ""
                        text: dialog.bindingMessage
                        color: dialog.bindingFailed ? Theme.danger : Theme.text
                    }
                    Column {
                        id: commandRows
                        Layout.fillWidth: true
                        spacing: Theme.gapXxs
                        Accessible.role: Accessible.List
                        Accessible.name: qsTr("Commands")
                        // One row per place in the list, not per command: a new query changes what the rows show and creates
                        // nothing, and the Tab order is the order on screen.
                        Repeater {
                            id: commandRepeater
                            model: viewer.commands.length
                            delegate: GridLayout { // the command and its shortcut, and under both what there is to say about the shortcut
                                id: commandRow
                                required property int index
                                readonly property var command: dialog.commandMatches[index] || null
                                readonly property string commandId: command ? command.id : ""
                                readonly property string label: command ? command.label : ""
                                readonly property string reason: command ? dialog.unavailableReason(command.id) : ""
                                readonly property bool highlighted: command !== null && dialog.commandHighlight === index
                                readonly property var settings: dialog // for handlers of nested components, which cannot see this id
                                property alias runButton: runButton
                                function follow() { if (command) dialog.commandHighlight = index } // the marked row is the one the keyboard is on
                                // Up and Down go on working after Tab; Up from the first row returns to the field.
                                function step(by) {
                                    if (by < 0 && index === 0) { commandSearch.forceActiveFocus(Qt.BacktabFocusReason); return }
                                    dialog.moveHighlight(by)
                                    dialog.focusHighlighted()
                                }
                                // What there is to say stands at the end of the row, and with large text in a low window the row is higher than
                                // the page. So the message itself comes into sight, or the question and then the answer that has the focus.
                                function revealNews() {
                                    settings.revealItem(choice.item ? choice : message)
                                    if (choice.item && choice.item.focusedAnswer) settings.revealItem(choice.item.focusedAnswer)
                                }
                                // The message takes its place a moment later than it is told. Only for the row that the keyboard is on, so that
                                // a page which the person has moved on stays there.
                                onHeightChanged: if (shortcut.activeFocus || (choice.item && choice.item.focusedAnswer)) Qt.callLater(revealNews)
                                readonly property real boxWidth: Math.round(168 * (1 + Math.max(0, Theme.textScale - 1) / 2))
                                // Large text in a narrow window: the shortcut goes under the name, or the name would be a column of single words.
                                readonly property bool stacked: width > 0 && width - boxWidth - columnSpacing < 150 * Theme.textScale
                                width: commandRows.width
                                columns: stacked ? 1 : 2
                                columnSpacing: Theme.gapSm
                                rowSpacing: Theme.gapXs
                                visible: command !== null
                                // Unavailable rows stay focusable so keyboard and screen-reader users reach the reason;
                                // run() refuses them.
                                UiButton {
                                    id: runButton
                                    Layout.fillWidth: true
                                    alignment: Qt.AlignLeft
                                    leftPadding: commandRow.stacked ? Theme.gapSm : Theme.gapMd
                                    rightPadding: leftPadding
                                    text: commandRow.label
                                    selected: commandRow.highlighted
                                    foreground: commandRow.reason.length ? Theme.muted : Theme.text // muted, not opacity: keeps 4.5:1
                                    Accessible.role: Accessible.ListItem // a button has no selected state for a screen reader
                                    Accessible.name: commandRow.reason.length ? commandRow.label : qsTr("Run %1").arg(commandRow.label)
                                    Accessible.description: commandRow.reason
                                    Accessible.selectable: true
                                    Accessible.selected: selected
                                    Accessible.onPressAction: clicked()
                                    onActiveFocusChanged: if (activeFocus) commandRow.follow()
                                    onVisualFocusChanged: if (visualFocus && commandRow.stacked) Qt.callLater(commandRow.settings.revealItem, runButton) // back from the shortcut
                                    onClicked: dialog.run(commandRow.commandId)
                                    Keys.onUpPressed: commandRow.step(-1)
                                    Keys.onDownPressed: commandRow.step(1)
                                    // The name wraps, and the reason goes under it where both do not fit side by side: a
                                    // narrow window or large text must not hide which command is marked.
                                    implicitHeight: Math.max(Theme.controlHeight, implicitContentHeight + 2 * Theme.gapXs)
                                    contentItem: GridLayout {
                                        columns: nameLabel.implicitWidth + reasonLabel.implicitWidth + columnSpacing <= runButton.availableWidth ? 2 : 1
                                        columnSpacing: Theme.gapSm
                                        rowSpacing: 0
                                        Label {
                                            id: nameLabel
                                            textFormat: Text.PlainText
                                            text: runButton.text
                                            font: runButton.font
                                            color: runButton.foreground
                                            wrapMode: Text.Wrap
                                            Layout.fillWidth: true
                                            Accessible.ignored: true // the row's own name
                                        }
                                        Label {
                                            id: reasonLabel
                                            textFormat: Text.PlainText
                                            visible: text.length > 0
                                            text: commandRow.reason
                                            color: Theme.muted
                                            font.pixelSize: Theme.textSmall
                                            wrapMode: Text.Wrap
                                            Layout.fillWidth: parent.columns === 1
                                            Accessible.ignored: true // already the row's description
                                        }
                                    }
                                }
                                // F051: press the keys to record; a refused shortcut explains why and nothing is saved.
                                ShortcutRecorder {
                                    id: shortcut
                                    objectName: "shortcutRecorder-" + commandRow.commandId
                                    Layout.preferredWidth: commandRow.boxWidth
                                    commandId: commandRow.commandId
                                    commandLabel: commandRow.label
                                    binding: commandRow.command ? commandRow.command.binding : ""
                                    onActiveFocusChanged: if (activeFocus) commandRow.follow()
                                    onVisualFocusChanged: if (visualFocus && commandRow.stacked) Qt.callLater(commandRow.settings.revealItem, shortcut) // not for a press: it would miss its release
                                    onRecordingChanged: if (recording) commandRow.settings.tellBinding(commandRow.commandId, "", false)
                                    // Saved after these handlers return, because saving changes the command list this row reads.
                                    onCommitted: sequence => Qt.callLater(commandRow.settings.saveBinding, commandRow.commandId, commandRow.label, sequence)
                                    onTakenOver: (sequence, owners) => Qt.callLater(commandRow.settings.takeBinding, commandRow.commandId, commandRow.label, sequence, owners)
                                    onRefused: reason => commandRow.settings.tellBinding(commandRow.commandId, reason, true)
                                    onAsked: question => commandRow.settings.tellBinding(commandRow.commandId, question, false) // shown by the choice below
                                    onWantedChanged: if (wanted === "" && !recording) commandRow.settings.tellBinding(commandRow.commandId, "", false)
                                }
                                Loader { // one row in many asks, and seldom
                                    id: choice
                                    active: shortcut.wanted !== ""
                                    visible: active
                                    sourceComponent: ShortcutRecorder.Choice {
                                        recorder: shortcut
                                        onFocusedAnswerChanged: if (focusedAnswer) commandRow.settings.revealItem(focusedAnswer)
                                    }
                                    Layout.columnSpan: commandRow.columns
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 0 // its text must not widen the columns
                                    Layout.leftMargin: Theme.gapMd // under the name of the command
                                }
                                Note {
                                    id: message
                                    objectName: "shortcutMessage"
                                    visible: commandRow.commandId !== "" && commandRow.settings.bindingAt === commandRow.commandId && text.length > 0 && shortcut.wanted === ""
                                    text: commandRow.settings.bindingMessage
                                    color: commandRow.settings.bindingFailed ? Theme.danger : Theme.text
                                    Layout.columnSpan: commandRow.columns
                                    Layout.preferredWidth: 0
                                    Layout.leftMargin: Theme.gapMd
                                }
                            }
                        }
                    }
                    Note {
                        visible: dialog.commandMatches.length === 0
                        text: qsTr("No command matches “%1”.").arg(commandSearch.text)
                    }
                    UiButton {
                        objectName: "reset-shortcuts"
                        Layout.maximumWidth: parent.width
                        text: qsTr("Restore default shortcuts…")
                        variant: "outline"
                        Layout.topMargin: Theme.gapSm
                        onClicked: resetConfirm.ask("shortcuts")
                    }
                }
            }

            Page {
                heading: qsTr("Capabilities")
                CapabilityPage { id: capabilityPage; settings: dialog; capabilities: dialog.host.capabilityModel; query: settingsSearch.text } // D2
            }

            Page {
                AboutPage { id: aboutPage; settings: dialog } // its name and version are the heading
                SectionLabel {
                    text: qsTr("Settings management")
                    visible: dialog.rowMatches("Settings management", "Export import backup restore reset")
                }
                Note {
                    text: qsTr("Export settings to a portable JSON file for backup or transfer between computers, or import settings to restore them.")
                    visible: dialog.rowMatches("Settings management", text)
                }
                Flow { // under each other where both don't fit
                    Layout.fillWidth: true
                    spacing: Theme.gapSm
                    visible: dialog.rowMatches("Settings management", "Export import backup reset")
                    UiButton {
                        text: qsTr("Export settings...")
                        variant: "outline"
                        onClicked: exportDialog.open()
                    }
                    UiButton {
                        text: qsTr("Import settings...")
                        variant: "outline"
                        onClicked: importDialog.open()
                    }
                }
                UiButton {
                    objectName: "reset-all"
                    Layout.maximumWidth: parent.width
                    text: qsTr("Reset all settings to defaults…")
                    variant: "danger-quiet"
                    Layout.topMargin: Theme.gapXs
                    visible: dialog.rowMatches("Reset all settings to defaults", "Restore default settings")
                    onClicked: resetConfirm.ask("all")
                }
                Note {
                    visible: dialog.settingsFeedback.length > 0
                    text: dialog.settingsFeedback
                    color: Theme.text
                }
                SectionLabel {
                    text: qsTr("Type")
                    visible: dialog.rowMatches("Type", "Geist fonts")
                }
                Note {
                    text: qsTr("Interface set in Geist and Geist Mono, under the SIL Open Font License 1.1.")
                    visible: dialog.rowMatches("Type", text)
                }
            }
        }
    }

    FileDialog {
        id: exportDialog
        title: qsTr("Export Settings")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("JSON settings files (*.json)"), qsTr("All files (*)")]
        defaultSuffix: "json"
        onAccepted: {
            const path = dialog.cleanPath(selectedFile)
            if (viewer.exportSettings(path)) {
                dialog.settingsFeedback = qsTr("Settings exported successfully to %1").arg(displayNames.of(path))
            } else {
                dialog.settingsFeedback = viewer.status || qsTr("Could not export settings.")
            }
        }
    }

    FileDialog {
        id: importDialog
        objectName: "importSettings"
        title: qsTr("Import Settings")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("JSON settings files (*.json)"), qsTr("All files (*)")]
        onAccepted: {
            const path = dialog.cleanPath(selectedFile)
            if (viewer.importSettings(path)) {
                dialog.settingsFeedback = viewer.status // also says what was left out
            } else {
                dialog.settingsFeedback = viewer.status || qsTr("Could not import settings.")
            }
        }
    }

    UiDialog { // every reset asks here first
        id: resetConfirm
        objectName: "resetConfirmation"
        parent: dialog.Overlay.overlay // the command asks before Settings was ever open, and until then what is inside it has no window
        property string what: ""
        readonly property var question: ({
            appearance: { title: qsTr("Reset appearance?"), message: qsTr("Mode, palette, contrast, text size, target size and motion go back to their defaults."), action: qsTr("Reset appearance") },
            viewing: { title: qsTr("Reset viewing?"), message: qsTr("The mouse wheel, the canvas backdrop, pixel sampling and what happens at the end of a folder go back to their defaults."), action: qsTr("Reset viewing") },
            browsing: { title: qsTr("Reset browsing?"), message: qsTr("File order, the filmstrip, the folder tree, hidden items, what happens after a mark and whether photos open in a new window go back to their defaults."), action: qsTr("Reset browsing") },
            layout: { title: qsTr("Reset the workspace layout?"), message: qsTr("The panes go back to their default places, sizes and view. The lock and every freeze are turned off."), action: qsTr("Reset layout") },
            shortcuts: { title: qsTr("Restore the default shortcuts?"), message: qsTr("Shortcuts that you changed or added are replaced by the defaults."), action: qsTr("Restore defaults") },
            all: { title: qsTr("Reset all settings?"), message: qsTr("Your theme, keyboard shortcuts, workspace layout and preferences go back to their defaults."), action: qsTr("Reset everything") }
        })[what] || ({ title: "", message: "", action: "" })
        function ask(id) { what = id; open() }
        function run() {
            close()
            if (what === "layout") paneLayout.reset()
            else if (what === "shortcuts") { viewer.resetBindings(); dialog.tellBinding("", qsTr("Default shortcuts restored."), false) }
            else if (what === "all") dialog.settingsFeedback = viewer.resetAllSettings() ? qsTr("All settings have been reset to defaults.") : viewer.status || qsTr("Could not reset settings.")
            else if (viewer.resetSection(what)) dialog.settingsFeedback = ({ appearance: qsTr("Appearance reset to defaults."), viewing: qsTr("Viewing settings reset to defaults."), browsing: qsTr("Browsing settings reset to defaults.") })[what]
            else dialog.settingsFeedback = viewer.status || qsTr("Could not reset settings.")
        }
        title: question.title
        message: question.message
        initialFocus: resetCancel
        contentItem: UiDialog.Body {
            Label {
                textFormat: Text.PlainText
                text: resetConfirm.message
                color: Theme.text
                font.pixelSize: Theme.textBody
                wrapMode: Text.Wrap
                lineHeight: 1.4
                Layout.fillWidth: true
            }
        }
        actions: [
            UiButton {
                id: resetCancel
                objectName: "resetCancel"
                text: qsTr("Cancel")
                variant: "outline"
                onClicked: resetConfirm.close()
            },
            UiButton {
                objectName: "resetConfirm"
                text: resetConfirm.question.action
                variant: "danger"
                onClicked: resetConfirm.run()
            }
        ]
    }
}
