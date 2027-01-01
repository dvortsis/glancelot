import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// C2B: which photos of the folder show, by their marks. One choice at a time, so its name says exactly what is in view. The header of the
// grid and the command filter-marks open it; the filter itself is CullingController's, for the grid and for next and previous alike.
Menu {
    id: menu
    objectName: "markFilterMenu"
    required property var host
    readonly property var culling: viewer.culling
    readonly property string trashName: Qt.platform.os === "windows" ? "Recycle Bin" : "Trash"
    readonly property int photos: culling.filter.length ? fileGrid.count : 0 // with such a filter, all rows are photos
    readonly property string photosText: photos.toLocaleString(Qt.locale(), "f", 0)
    onClosed: Qt.callLater(() => { if (menu.host && !menu.host.modalOpen) menu.host.focusContent() })
    onAboutToShow: currentIndex = -1
    margins: Theme.gapSm // stays inside a narrow window
    padding: Theme.gapXs
    height: Math.min(implicitHeight, host ? host.height - 2 * Theme.gapSm : implicitHeight)
    contentItem: ListView {
        implicitHeight: contentHeight
        model: menu.contentModel
        currentIndex: menu.currentIndex
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: UiScrollBar {}
    }
    background: CommandMenuItem.Backdrop { menu: menu }

    component Choice: MenuItem {
        id: choice
        required property string filter
        property string glyph: ""
        readonly property bool current: menu.culling.filter === filter
        readonly property bool available: true                                   // both for the Backdrop
        readonly property real fullWidth: leftPadding + rightPadding + row.implicitWidth
        objectName: "markFilter-" + (filter.length ? filter : "all")
        text: filter.length ? menu.culling.filterName(filter) : qsTr("All photos and files")
        implicitHeight: Math.max(Theme.controlHeight, Math.ceil(choiceLabel.implicitHeight) + 2 * Theme.gapXs)
        leftPadding: Theme.gapSm; rightPadding: Theme.gapSm
        indicator: null
        Accessible.role: Accessible.RadioButton
        Accessible.name: text
        Accessible.checkable: true
        Accessible.checked: current
        onTriggered: menu.culling.filter = filter
        contentItem: RowLayout {
            id: row
            spacing: Theme.gapSm
            UiIcon { name: "check"; opacity: choice.current ? 1 : 0 } // its place stays, so that the names stand in line
            Item {
                implicitWidth: Theme.iconSize; implicitHeight: Theme.iconSize
                MarkGlyph { anchors.centerIn: parent; visible: choice.glyph.length > 0; name: choice.glyph; color: choice.glyph === "reject" ? Theme.danger : Theme.text }
            }
            Label {
                id: choiceLabel
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: choice.text
                color: Theme.text
                font.pixelSize: Theme.textBody
                font.weight: choice.current ? Font.Medium : Font.Normal
                wrapMode: Text.Wrap
            }
        }
        background: Rectangle { radius: Theme.radiusSmall; color: choice.highlighted || choice.hovered ? Theme.hover : "transparent" }
    }
    Choice { filter: "" }
    CommandMenuItem.Rule {}
    Choice { filter: "picked"; glyph: "pick" }
    Choice { filter: "rejected"; glyph: "reject" }
    Choice { filter: "unmarked" }
    Choice { filter: "tagged"; glyph: "tag" }
    CommandMenuItem.Rule {}
    Choice { filter: "stars-5"; glyph: "star" }
    Choice { filter: "stars-4"; glyph: "star" }
    Choice { filter: "stars-3"; glyph: "star" }
    Choice { filter: "stars-2"; glyph: "star" }
    Choice { filter: "stars-1"; glyph: "star" }
    CommandMenuItem.Rule { visible: clearTags.available }
    CommandMenuItem { id: clearTags; host: menu.host; commandId: "clear-tags"; available: menu.culling.tagged > 0 }
    // ShownPhotos has these. They name what they take, and how many.
    CommandMenuItem.Rule {}
    CommandMenuItem { host: menu.host; commandId: "copy-shown"; available: menu.photos > 0; label: qsTr("Copy all shown photos (%1)").arg(menu.photosText) }
    CommandMenuItem { host: menu.host; commandId: "cut-shown"; available: menu.photos > 0; label: qsTr("Cut all shown photos (%1)").arg(menu.photosText) }
    CommandMenuItem { host: menu.host; commandId: "copy-shown-paths"; available: menu.photos > 0; label: qsTr("Copy the paths of all shown photos (%1)").arg(menu.photosText) }
    CommandMenuItem {
        host: menu.host; commandId: "delete-shown"; iconName: "trash"; danger: true
        available: menu.photos > 0 && menu.culling.filter !== "rejected" // the next row is the same there
        label: qsTr("Move all shown photos (%1) to the %2…").arg(menu.photosText).arg(menu.trashName)
    }
    CommandMenuItem {
        host: menu.host; commandId: "delete-rejected"; iconName: "trash"; danger: true
        label: qsTr("Move the rejected photos to the %1…").arg(menu.trashName)
    }
}
