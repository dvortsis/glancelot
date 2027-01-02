import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// D2: Settings > Capabilities. What this program, this computer and the open photo support, with "Unknown" where nothing has found it
// out. The page only shows what the capability model holds (docs/contracts/CAPABILITY.md).
ColumnLayout {
    id: page
    objectName: "capabilityPage"
    required property var settings  // the Settings dialog: revealItem(), the search text
    property var capabilities: null // null in a program without the model
    property string query: ""       // the settings search
    // Narrow for the text size: a row's answer goes under its name.
    readonly property bool narrow: width < 420 * Theme.textScale
    readonly property string sectionLabel: ((settings.sections || []).find(section => section.id === "capabilities") || { label: "" }).label
    readonly property bool whole: settings.rowMatches(sectionLabel, "") || query.trim().length === 0 // the search names the page itself, by the same rule as the list of sections
    readonly property var groups: [photos, colours, displays, folder]

    // Plain text only. The settings search also accepts letters in order, which would find something in these sentences for any word.
    function contains(text, words) { return text.toLowerCase().indexOf(words.trim().toLowerCase()) >= 0 }
    function anyMatch(words) { return groups.some(group => group.finds(words)) }

    function stateText(row) {
        if (row.support === "supported") return row.value.length && row.detail.length ? row.detail : qsTr("Yes")
        return row.support === "partial" ? qsTr("Partly") : row.support === "unsupported" ? qsTr("No") : qsTr("Unknown")
    }
    // The sentence under a row. An answer that is a fact itself, such as "60 Hz", has it in its place already.
    function detailText(row) { return row.support === "supported" && row.value.length ? "" : row.detail }

    spacing: Theme.gapXl
    Layout.fillWidth: true

    component Group: ColumnLayout {
        id: group
        required property string section
        required property string title
        required property string summary
        // As text, so that the rows change only when a fact does. section() is a function, so reading a property of the model is what
        // makes this look again after each change.
        readonly property string facts: page.capabilities && page.capabilities.sourceReadOnly.length ? JSON.stringify(page.capabilities.section(section)) : "[]"
        readonly property var rows: JSON.parse(facts)
        readonly property bool named: page.whole || page.contains(title, page.query)
        property int current: 0 // the row that Tab reaches; Up and Down go through the others
        function matches(row, words) { return page.contains(row.label, words) || page.contains(row.detail, words) }
        function finds(words) { return page.contains(title, words) || rows.some(row => matches(row, words)) }
        function shown(index) { return index >= 0 && index < rows.length && (named || matches(rows[index], page.query)) }
        function nextShown(from, step) {
            let at = from + step
            while (at >= 0 && at < rows.length && !shown(at)) at += step
            return shown(at) ? at : -1
        }
        readonly property int reached: shown(current) ? current : nextShown(-1, 1)
        function move(from, step) {
            const at = nextShown(from, step)
            if (at < 0) return false
            list.itemAt(at).forceActiveFocus(Qt.TabFocusReason) // that makes it current; a row can't stop being a tab stop while it has the focus
            return true
        }
        visible: named || finds(page.query)
        objectName: "capabilityGroup-" + section
        spacing: Theme.gapXs
        Layout.fillWidth: true

        Label {
            id: heading
            objectName: "capabilityHeading-" + group.section
            textFormat: Text.PlainText
            text: group.title
            color: Theme.text
            font.pixelSize: Theme.textTitle
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            Layout.fillWidth: true
            Accessible.role: Accessible.Heading
        }
        Label {
            objectName: "capabilitySummary-" + group.section
            textFormat: Text.PlainText
            text: group.summary
            color: Theme.muted
            font.pixelSize: Theme.textSmall
            wrapMode: Text.Wrap
            lineHeight: 1.4
            Layout.fillWidth: true
            Layout.maximumWidth: page.settings.measure
            Layout.bottomMargin: Theme.gapXs
        }
        Repeater {
            id: list
            model: group.rows.length // not the rows: a changed fact must not take the focus away
            delegate: Item {
                id: entry
                required property int index
                readonly property var row: group.rows[index] || ({ id: "", label: "", detail: "", value: "", support: "unknown" })
                readonly property string answer: page.stateText(row)
                readonly property string detail: page.detailText(row)
                readonly property bool isFact: row.support === "supported" && answer === row.detail
                objectName: "capabilityRow-" + row.id
                visible: group.shown(index)
                implicitHeight: cells.implicitHeight + 2 * Theme.gapSm
                Layout.fillWidth: true
                activeFocusOnTab: index === group.reached
                onActiveFocusChanged: {
                    if (!activeFocus) return
                    if (index === group.nextShown(-1, 1)) page.settings.revealItem(heading) // the keyboard doesn't stop on it, so it comes along with the first line
                    group.current = index; page.settings.revealItem(entry)
                }
                Keys.onUpPressed: event => event.accepted = page.settings.scrollThrough(entry, -1) || group.move(index, -1)
                Keys.onDownPressed: event => event.accepted = page.settings.scrollThrough(entry, 1) || group.move(index, 1)
                Accessible.role: Accessible.StaticText
                Accessible.name: detail.length ? qsTr("%1: %2. %3").arg(row.label).arg(answer).arg(detail) : qsTr("%1: %2").arg(row.label).arg(answer)
                Accessible.focusable: true

                Rectangle {
                    anchors { fill: parent; leftMargin: -Theme.gapXs; rightMargin: -Theme.gapXs }
                    visible: entry.activeFocus
                    color: "transparent"
                    radius: Theme.radiusControl
                    border.width: Theme.focusWidth
                    border.color: Theme.focusRing
                }
                GridLayout {
                    id: cells
                    anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; leftMargin: Theme.gapXs; rightMargin: Theme.gapXs }
                    columns: page.narrow ? 1 : 2
                    columnSpacing: Theme.gapLg
                    rowSpacing: Theme.gapXxs
                    Label {
                        textFormat: Text.PlainText
                        text: entry.row.label
                        color: Theme.text
                        font.pixelSize: Theme.textBody
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                        Accessible.ignored: true // the row says it all at once
                    }
                    Label {
                        objectName: "capabilityAnswer"
                        textFormat: Text.PlainText
                        text: entry.answer
                        color: entry.row.support === "unknown" ? Theme.muted : Theme.text
                        font.pixelSize: Theme.textSmall
                        font.weight: entry.isFact ? Font.Normal : Font.Medium
                        wrapMode: Text.Wrap
                        horizontalAlignment: page.narrow ? Text.AlignLeft : Text.AlignRight
                        leftPadding: entry.isFact ? 0 : Theme.gapSm
                        rightPadding: leftPadding
                        topPadding: entry.isFact ? 0 : Theme.gapXxs
                        bottomPadding: topPadding
                        Layout.maximumWidth: page.narrow ? cells.width : Math.round(cells.width / 2)
                        Layout.alignment: (page.narrow ? Qt.AlignLeft : Qt.AlignRight) | Qt.AlignVCenter
                        background: Rectangle {
                            visible: !entry.isFact
                            color: "transparent"
                            radius: Theme.radiusSmall
                            border.width: Theme.borderWidth
                            border.color: entry.row.support === "unknown" ? Theme.border : Theme.controlBorder
                        }
                        Accessible.ignored: true
                    }
                    Label {
                        visible: text.length > 0
                        textFormat: Text.PlainText
                        text: entry.detail
                        color: Theme.muted
                        font.pixelSize: Theme.textSmall
                        wrapMode: Text.Wrap
                        lineHeight: 1.3
                        Layout.columnSpan: cells.columns
                        Layout.fillWidth: true
                        Layout.maximumWidth: page.settings.measure
                        Accessible.ignored: true
                    }
                }
            }
        }
    }

    Group {
        id: photos
        section: "decoder"
        title: qsTr("Photo formats")
        summary: page.capabilities ? page.capabilities.decoderSummary : qsTr("Not checked yet.")
    }
    Group {
        id: colours
        section: "colour"
        title: qsTr("Colours")
        summary: page.capabilities ? page.capabilities.colourSummary : qsTr("Not checked yet.")
    }
    Group {
        id: displays
        section: "display"
        title: qsTr("Display")
        summary: page.capabilities ? page.capabilities.displaySummary : qsTr("Not checked yet.")
    }
    Group {
        id: folder
        section: "source"
        title: qsTr("Open folder")
        summary: page.capabilities ? page.capabilities.sourceSummary : qsTr("Not checked yet.")
    }
}
