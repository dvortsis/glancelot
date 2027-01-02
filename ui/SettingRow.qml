import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// A labelled settings row: label and optional description lead, the control trails. Give the control the
// same Accessible.name as the visible label. E6: where the control leaves the words too little room, it goes under them.
GridLayout {
    id: row
    property string label
    property string description: ""
    property bool modified: false
    default property alias control: slot.data
    readonly property bool stacked: width > 0 && width - slot.implicitWidth - columnSpacing < 140 * Theme.textScale
    columns: stacked ? 1 : 2
    columnSpacing: Theme.gapLg
    rowSpacing: Theme.gapXs
    Layout.fillWidth: true
    Layout.minimumHeight: Theme.controlHeight + Theme.gapSm

    ColumnLayout {
        spacing: Theme.gapXxs
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignVCenter
        RowLayout {
            spacing: Theme.gapSm
            Label {
                textFormat: Text.PlainText
                text: row.label
                color: Theme.text
                font.pixelSize: Theme.textBody
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Rectangle {
                width: 6
                height: 6
                radius: 3
                color: Theme.primary // the accent is below 3:1 on every light surface
                visible: row.modified
                Layout.alignment: Qt.AlignVCenter
                Accessible.role: Accessible.Indicator
                Accessible.name: qsTr("Modified from default")
            }
        }
        Label {
            textFormat: Text.PlainText
            visible: row.description.length > 0
            text: row.description
            color: Theme.muted
            font.pixelSize: Theme.textSmall
            wrapMode: Text.Wrap
            lineHeight: 1.3
            Layout.fillWidth: true
        }
    }
    Row {
        id: slot
        spacing: Theme.gapSm
        Layout.alignment: Qt.AlignVCenter | (row.stacked ? Qt.AlignLeft : Qt.AlignRight)
        Layout.bottomMargin: row.stacked ? Theme.gapSm : 0
    }
}
