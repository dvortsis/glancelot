import QtQuick
import QtQuick.Controls
import Glancelot

// C2A: a colour label as a swatch and the colour's initial, so that it is never told by its colour alone. These hues are what the
// labels are called, in every theme, so they are no theme tokens. The outline keeps them apart from any background.
Row {
    id: mark
    required property string labelId // "red" and so on, or "custom" for another program's own word, which has no colour
    required property string initial
    readonly property var hues: ({ red: "#d6453d", orange: "#e07f24", yellow: "#e8bf1f", green: "#3f9c52", blue: "#3d78d6", pink: "#dc6aa3", purple: "#8b5fcf" })
    readonly property int swatch: Math.round(Theme.textCaption * 0.9)
    spacing: Math.round((Theme.gapXxs + Theme.borderWidth) * Theme.textScale)
    Accessible.ignored: true // the control or the tile that shows it says the name
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: mark.swatch; height: width
        radius: Theme.gapXxs
        color: mark.hues[mark.labelId] || "transparent"
        border.width: Theme.borderWidth
        border.color: Theme.text
    }
    Label {
        objectName: "labelInitial"
        anchors.verticalCenter: parent.verticalCenter
        textFormat: Text.PlainText
        text: mark.initial
        color: Theme.text
        font.pixelSize: Theme.textCaption
        font.weight: Font.DemiBold
        Accessible.ignored: true
    }
}
