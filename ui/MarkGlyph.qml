import QtQuick
import QtQuick.Shapes
import Glancelot

// C2A: the solid marks of a photo: a star, a flag for a pick, a flag with a cross for a rejection, and C2B's tag. `solid: false` draws the outline
// of the same shape, for a mark that isn't set. RatingBadge has the same star and crossed flag.
Item {
    id: glyph
    property string name: "star" // "star", "pick", "reject" or "tag"
    property bool solid: true
    property color color: Theme.text
    property int size: Theme.iconSize
    readonly property string cross: solid ? " M5.5 3.9 L7.2 2.2 L9.3 4.3 L11.4 2.2 L13.1 3.9 L11 6 L13.1 8.1 L11.4 9.8 L9.3 7.7 L7.2 9.8 L5.5 8.1 L7.6 6 Z"
                                          : " M7.4 3.9 L11.6 8.1 M11.6 3.9 L7.4 8.1" // an outlined cross would be a blot at this size
    readonly property string flag: "M2.4 0.9 H15.1 V11.1 H4 V15.1 H2.4 Z"
    implicitWidth: size
    implicitHeight: size
    Accessible.ignored: true // the control or the tile that shows it says what it means
    Shape { // on UiIcon's 16-unit grid
        width: 16; height: 16
        anchors.centerIn: parent
        scale: glyph.size / 16
        preferredRendererType: Shape.GeometryRenderer // the curve renderer ignores the view's clip (Qt 6.8.3)
        ShapePath {
            strokeWidth: glyph.solid ? -1 : 1.25
            strokeColor: glyph.color
            joinStyle: ShapePath.RoundJoin
            fillColor: glyph.solid ? glyph.color : "transparent"
            fillRule: ShapePath.OddEvenFill // the cross is a hole in the flag
            PathSvg {
                path: glyph.name === "star" ? "M8 0.7 L10.1 5.5 L15.3 6.1 L11.5 9.5 L12.5 14.7 L8 12.1 L3.5 14.7 L4.5 9.5 L0.7 6.1 L5.9 5.5 Z"
                    : glyph.name === "pick" ? glyph.flag
                    : glyph.name === "tag" ? "M1.6 1.6 H8.2 L14.6 8 L8 14.6 L1.6 8.2 Z M4.9 3.6 A1.3 1.3 0 1 0 4.9 6.2 A1.3 1.3 0 1 0 4.9 3.6 Z" // the eye is a hole
                    : glyph.flag + glyph.cross
            }
        }
    }
}
