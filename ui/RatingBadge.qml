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
            ShapePath {
                strokeWidth: 1.2
                strokeColor: badge.rejected ? Theme.danger : Theme.text
                fillColor: strokeColor
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg {
                    path: badge.rejected ? "M3 14.5 V1.5 H14.5 V10.5 H3"
                                         : "M8 1.5 L9.9 5.8 L14.5 6.3 L11.1 9.4 L12 14 L8 11.7 L4 14 L4.9 9.4 L1.5 6.3 L6.1 5.8 Z"
                }
            }
            ShapePath { // the cross, cut out of the flag
                strokeWidth: badge.rejected ? 2.2 : -1
                strokeColor: Theme.surface
                fillColor: "transparent"
                PathSvg { path: badge.rejected ? "M6.3 3.5 L11.3 8.5 M11.3 3.5 L6.3 8.5" : "" }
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
