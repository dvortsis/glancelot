import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// REL-01: this build's provenance on the About page, under the name and the version: the BuildInfo singleton
// (src/app/build_info.*) holds the values `glancelot --version` prints. Values are selectable for bug reports. The short
// commit and the day of the build are shown; the full SHA and the exact time are in tooltips and accessible descriptions.
// An executable that does not link build_info has no BuildInfo, and the rows stay hidden. Qt and the system come from
// AboutLinks (src/app/about_links.*), if it is linked.
GridLayout {
    id: about
    objectName: "aboutBuildInfo"
    readonly property var info: typeof BuildInfo !== "undefined" ? BuildInfo : null
    readonly property var links: typeof AboutLinks !== "undefined" ? AboutLinks : null
    readonly property bool shaKnown: info !== null && info.sha !== "unknown"
    readonly property string kindLabel: {
        switch (info ? info.kind : "") {
        case "release": return qsTr("Release")
        case "rc": return qsTr("Release candidate")
        case "dev": return qsTr("Development build")
        case "local": return qsTr("Local build")
        default: return ""
        }
    }
    // The day in the user's own time and format, with a short month and no weekday; Qt has no such format of its own.
    function day(isoTime) {
        const locale = Qt.locale(), time = new Date(isoTime)
        if (isNaN(time)) return isoTime
        return time.toLocaleDateString(locale, locale.dateFormat(Locale.LongFormat).replace(/^d{3,4}[,.]?\s*|[,\s]*d{3,4}$/g, "").replace("MMMM", "MMM"))
    }
    visible: info !== null
    columns: 2
    columnSpacing: Theme.gapXl
    rowSpacing: Theme.gapXs
    Layout.fillWidth: true

    component Key: Label {
        textFormat: Text.PlainText
        color: Theme.muted
        font.pixelSize: Theme.textSmall
        Layout.alignment: Qt.AlignLeft | Qt.AlignBaseline
    }
    // Read-only and selectable, so a user can copy a value into a bug report.
    component Value: TextEdit {
        textFormat: TextEdit.PlainText
        readOnly: true
        selectByMouse: true
        color: Theme.text
        selectionColor: Theme.primary
        selectedTextColor: Theme.textOnPrimary // as UiTextField
        font.family: Theme.monoFamily
        font.pixelSize: Theme.textSmall
        font.features: { "tnum": 1 }
        Layout.alignment: Qt.AlignLeft | Qt.AlignBaseline
        Accessible.role: Accessible.StaticText
    }

    Key { text: qsTr("Commit") }
    Value {
        id: commitValue
        objectName: "aboutCommit"
        text: about.shaKnown ? about.info.shortSha : qsTr("Unknown")
        font.family: about.shaKnown ? Theme.monoFamily : Theme.fontFamily
        Accessible.name: qsTr("Commit %1").arg(text)
        Accessible.description: about.shaKnown ? about.info.sha : qsTr("This build does not record its commit.")
        HoverHandler { id: commitHover; enabled: about.shaKnown }
        ToolTip.visible: commitHover.hovered
        ToolTip.text: about.shaKnown ? about.info.sha : ""
        ToolTip.delay: 500
    }
    Key { text: qsTr("Built") }
    Value {
        objectName: "aboutBuilt"
        text: about.info ? about.day(about.info.builtAt) : ""
        font.family: Theme.fontFamily
        Accessible.name: qsTr("Built %1").arg(text)
        Accessible.description: about.info ? about.info.builtAt : ""
        HoverHandler { id: builtHover }
        ToolTip.visible: builtHover.hovered
        ToolTip.text: about.info ? about.info.builtAt : ""
        ToolTip.delay: 500
    }
    Key { text: qsTr("Build") }
    Label {
        objectName: "aboutKind"
        text: about.kindLabel
        textFormat: Text.PlainText
        color: Theme.text
        font.pixelSize: Theme.textSmall
        Layout.alignment: Qt.AlignLeft | Qt.AlignBaseline
    }
    Key { text: qsTr("Qt version"); visible: about.links !== null }
    Value {
        objectName: "aboutQt"
        visible: about.links !== null
        text: about.links ? about.links.qtVersion : ""
        Accessible.name: qsTr("Qt version %1").arg(text)
    }
    Key { text: qsTr("System"); visible: about.links !== null }
    Value {
        objectName: "aboutSystem"
        visible: about.links !== null
        text: about.links ? about.links.system : ""
        wrapMode: TextEdit.Wrap
        Layout.fillWidth: true
        Accessible.name: qsTr("System %1").arg(text)
    }
}
