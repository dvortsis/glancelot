import QtQuick
import QtQuick.Controls
import QtQuick.Shapes
import Glancelot

// F014, rating part: the photo's stars as one star and the number, or a crossed flag for a rejected photo. Told apart by shape
// and text, never by colour alone. The fill is opaque and outlined, so any photo can lie behind it. It grows with the text size.
// It has its own Shape because UiIcon draws outlines, and solid marks read better at this size.
Rectangle {
    id: badge
    objectName: "gridRatingBadge"
    required property int rating // 1 to 5, or -1 for a rejected photo
    required property string description
    property bool drawn: true // false: outside the view, for the renderer that doesn't clip a Shape there
    readonly property bool rejected: rating < 0
    readonly property int glyph: Math.round(Theme.textCaption * 0.65) + (rejected ? 7 : 6) // 13 and 14 px at normal text size
    height: Math.max(Theme.iconSize, rejected ? glyph : number.implicitHeight) + Theme.gapXs
    width: rejected ? height : glyph + Theme.gapXxs + number.implicitWidth + 2 * Theme.gapXs
    radius: Theme.radiusSmall
    color: Theme.surface
    border.width: Theme.borderWidth
    border.color: Theme.border
    Accessible.role: Accessible.StaticText
    Accessible.name: description
    Accessible.ignored: true // the tile's own name says it
    Item {
        objectName: "gridRatingMark"
        id: mark
        anchors { left: parent.left; leftMargin: badge.rejected ? (badge.width - width) / 2 : Theme.gapXs; verticalCenter: parent.verticalCenter }
        width: badge.glyph; height: badge.glyph
        visible: badge.drawn
        Shape { // on UiIcon's 16-unit grid
            width: 16; height: 16
            anchors.centerIn: parent
            scale: badge.glyph / 16
            preferredRendererType: Shape.GeometryRenderer // the curve renderer ignores the view's clip (Qt 6.8.3)
            ShapePath { // filled without a stroke, which would be more to make for each tile
                strokeWidth: -1
                fillColor: badge.rejected ? Theme.danger : Theme.text
                fillRule: ShapePath.OddEvenFill // the cross is a hole in the flag
                PathSvg {
                    path: badge.rejected ? "M2.4 0.9 H15.1 V11.1 H4 V15.1 H2.4 Z M5.5 3.9 L7.2 2.2 L9.3 4.3 L11.4 2.2 L13.1 3.9 L11 6 L13.1 8.1 L11.4 9.8 L9.3 7.7 L7.2 9.8 L5.5 8.1 L7.6 6 Z"
                                         : "M8 0.7 L10.1 5.5 L15.3 6.1 L11.5 9.5 L12.5 14.7 L8 12.1 L3.5 14.7 L4.5 9.5 L0.7 6.1 L5.9 5.5 Z"
                }
            }
        }
    }
    Label {
        objectName: "gridRatingNumber"
        id: number
        anchors { left: mark.right; leftMargin: Theme.gapXxs; verticalCenter: parent.verticalCenter }
        visible: !badge.rejected
        textFormat: Text.PlainText
        text: badge.rating
        color: Theme.text
        font.pixelSize: Theme.textCaption
        font.weight: Font.DemiBold
        Accessible.ignored: true
    }
}
