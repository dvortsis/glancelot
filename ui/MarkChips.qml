import QtQuick
import Glancelot

// C2A: the pick and the colour label of a photo in the grid, and C2B's tag, drawn like its other badges. Stars and rejections are RatingBadge's.
Row {
    id: chips
    objectName: "gridMarks"
    required property var marks // CullingController::marksOf()
    property bool drawn: true   // false: outside the view, for the renderer that doesn't clip a Shape there
    readonly property bool picked: !!marks && marks.picked
    readonly property bool tagged: !!marks && marks.tagged
    readonly property string labelId: marks ? marks.labelId : ""
    readonly property int chipHeight: Math.max(Theme.iconSize, Math.round(Theme.textCaption * 1.35)) + Theme.gapXs
    spacing: Theme.gapXxs
    Accessible.ignored: true // the tile's own name says it
    component Chip: Rectangle {
        height: chips.chipHeight
        radius: Theme.radiusSmall
        color: Theme.surface
        border.width: Theme.borderWidth
        border.color: Theme.border
    }
    Chip { // the saved marks contradict each other
        objectName: "gridConflict"
        visible: !!chips.marks && chips.marks.conflicting
        width: height
        UiIcon { anchors.centerIn: parent; name: "alert"; size: Math.round(Theme.textCaption * 0.65) + 9; visible: chips.drawn }
    }
    Chip {
        objectName: "gridTag"
        visible: chips.tagged
        width: height
        MarkGlyph { anchors.centerIn: parent; name: "tag"; size: Math.round(Theme.textCaption * 0.65) + 7; visible: chips.drawn }
    }
    Chip {
        objectName: "gridPick"
        visible: chips.picked
        width: height
        MarkGlyph { anchors.centerIn: parent; name: "pick"; size: Math.round(Theme.textCaption * 0.65) + 7; visible: chips.drawn }
    }
    Chip {
        objectName: "gridLabel"
        visible: chips.labelId.length > 0
        width: label.implicitWidth + 2 * Theme.gapXs
        LabelMark { id: label; anchors.centerIn: parent; labelId: chips.labelId; initial: chips.marks ? chips.marks.labelInitial : "" }
    }
}
