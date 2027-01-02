import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// The canonical choice list. Shares field geometry with UiTextField; the popup uses menu geometry.
ComboBox {
    id: control
    implicitHeight: Theme.controlHeight
    // As wide as its longest choice, so the width stays the same whatever is chosen and the list, which has a check in front, cuts none.
    // Measured here: with a label for its text, ComboBox.WidestText left the box at its least width (Qt 6.8.3).
    readonly property real widestChoice: {
        void [choiceMetrics.font, model] // measured again when one of them changes
        let widest = choiceMetrics.advanceWidth(displayText)
        for (let i = 0; i < count; ++i) widest = Math.max(widest, choiceMetrics.advanceWidth(textAt(i)))
        return Math.ceil(widest)
    }
    FontMetrics { id: choiceMetrics; font: control.font }
    implicitWidth: Math.min(440, Math.max(176, widestChoice + leftPadding + rightPadding + Theme.gapSm))
    leftPadding: Theme.gapMd
    rightPadding: Theme.gapSm + Theme.iconSize + Theme.gapSm
    font.pixelSize: Theme.textBody
    opacity: enabled ? 1 : Theme.disabledOpacity
    hoverEnabled: true

    contentItem: Label {
        textFormat: Text.PlainText
        text: control.displayText
        font: control.font
        color: Theme.text
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    indicator: UiIcon {
        name: "chevron-down"
        color: Theme.muted
        x: control.width - width - Theme.gapSm - Theme.gapXxs
        y: (control.height - height) / 2
    }
    background: Rectangle {
        radius: Theme.radiusControl
        color: control.down ? Theme.pressed : (control.hovered ? Theme.hover : Theme.background)
        border.width: control.visualFocus ? Theme.focusWidth : Theme.borderWidth
        border.color: control.visualFocus ? Theme.focusRing : Theme.controlBorder
    }
    delegate: ItemDelegate {
        id: option
        required property int index
        required property var modelData
        width: ListView.view ? ListView.view.width : implicitWidth
        implicitHeight: Theme.controlHeight
        leftPadding: Theme.gapSm
        rightPadding: Theme.gapSm
        highlighted: control.highlightedIndex === index
        readonly property string optionText: control.textAt(index)
        Accessible.name: optionText
        contentItem: RowLayout {
            spacing: Theme.gapSm
            UiIcon {
                name: "check"
                color: Theme.primary
                opacity: control.currentIndex === option.index ? 1 : 0
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: option.optionText
                elide: Text.ElideRight
                font.pixelSize: Theme.textBody
                color: Theme.text
            }
        }
        background: CommandMenuItem.Back { row: option; chosen: option.highlighted }
    }
    popup: Popup {
        y: control.height + Theme.gapXs
        width: control.width
        padding: Theme.gapXs
        implicitHeight: Math.min(contentItem.implicitHeight + 2 * padding, 320)
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: UiScrollBar {}
        }
        background: Rectangle {
            radius: Theme.radiusControl
            color: Theme.surface
            border.width: Theme.borderWidth
            border.color: Theme.controlBorder
        }
    }
}
