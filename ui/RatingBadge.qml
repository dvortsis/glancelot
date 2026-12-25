import QtQuick
import QtQuick.Controls
import Glancelot

// F014, rating part: the photo's stars as one star and the number, or a cross for a rejected photo. Told apart by shape and
// text, never by colour alone. The fill is opaque and outlined, so any photo can lie behind it. It grows with the text size.
Rectangle {
    id: badge
    objectName: "gridRatingBadge"
    required property int rating // 1 to 5, or -1 for a rejected photo
    required property string description
    readonly property bool rejected: rating < 0
    readonly property int glyph: Theme.textCaption + 1
    height: Math.max(Theme.iconSize, marks.implicitHeight) + Theme.gapXs
    width: Math.max(height, marks.implicitWidth + 2 * Theme.gapXs)
    radius: Theme.radiusSmall
    color: rejected ? Theme.danger : Theme.surface
    border.width: Theme.borderWidth
    border.color: rejected ? Theme.surface : Theme.border
    Accessible.role: Accessible.StaticText
    Accessible.name: description
    Accessible.ignored: true // the tile's own name says it
    Row {
        id: marks
        anchors.centerIn: parent
        spacing: Theme.gapXxs
        UiIcon {
            anchors.verticalCenter: parent.verticalCenter
            name: badge.rejected ? "close" : "star"
            size: badge.glyph
            lineWidth: 2
            color: badge.rejected ? Theme.surface : Theme.text
        }
        Label {
            objectName: "gridRatingNumber"
            anchors.verticalCenter: parent.verticalCenter
            visible: !badge.rejected
            textFormat: Text.PlainText
            text: badge.rating
            color: Theme.text
            font.pixelSize: Theme.textCaption
            font.weight: Font.DemiBold
            Accessible.ignored: true
        }
    }
}
