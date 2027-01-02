import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// The canonical button. Variants: "quiet" (toolbar and list actions, the default), "primary" (one per decision
// area), "outline" (secondary actions in content) and "danger" (a quiet action that fills with the danger role while
// hovered or pressed for "danger-quiet" (caption close), or always for "danger" (confirmation); its glyph uses the background role). The "on" state (checked toggles, or `selected` for an item that
// marks the current choice without toggling) shows a selection fill plus a primary marker bar, so it never relies on
// a faint fill alone: a leading bar on left-aligned items, an underline on centred ones.
// The focus ring is the button's own border, so it needs no room around the button. On a primary or danger fill it couldn't be
// seen in many palettes: there the fill becomes smaller while the button has the focus, and leaves a gap to the ring.
// An icon-only button keeps `text` as its accessible name and tooltip.
Button {
    id: control
    property string variant: "quiet"
    property string iconName: ""
    property bool iconOnly: false
    property string tip: iconOnly ? text : ""
    property int alignment: Qt.AlignHCenter
    property bool selected: false
    property int cornerRadius: Theme.radiusControl // nested buttons (segments inside an outline) pass a concentric radius
    readonly property bool isOn: checked || selected
    readonly property bool dangerFilled: variant === "danger" || (variant === "danger-quiet" && (hovered || down))
    readonly property bool filled: variant === "primary" || variant === "danger"
    readonly property bool fillApart: visualFocus && (filled || dangerFilled)
    readonly property int fillInset: fillApart ? Theme.focusWidth + Theme.gapXxs : 0
    // In a dialog's footer (UiDialog sets it) a key answers only by a press of its own: not by the repeats of a held key, nor by
    // letting go of one that was pressed elsewhere.
    property bool ignoreKeyRepeat: false
    // While the button takes every key as input (ShortcutRecorder), Enter goes on to Keys.onPressed like the others.
    property bool takesEveryKey: false
    property color foreground: variant === "primary" ? Theme.textOnPrimary : (dangerFilled ? Theme.background : Theme.text)

    implicitHeight: Theme.controlHeight
    implicitWidth: iconOnly ? Theme.buttonWidth : Math.max(Theme.buttonWidth, implicitContentWidth + leftPadding + rightPadding)
    leftPadding: iconOnly ? 0 : (iconName.length ? Theme.gapSm + Theme.gapXxs : Theme.gapMd)
    rightPadding: iconOnly ? 0 : Theme.gapMd
    topPadding: 0
    bottomPadding: 0
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    opacity: enabled ? 1 : Theme.disabledOpacity
    font.pixelSize: Theme.textBody
    font.weight: filled ? Font.Medium : Font.Normal // constant weight: toggling never shifts the layout
    Accessible.name: text
    Accessible.checked: checked
    // Return/Enter behave like Space: checkable buttons toggle (and emit toggled) before clicked.
    function activate() { if (checkable) { toggle(); toggled() } clicked() }
    Keys.onReturnPressed: event => { if (takesEveryKey) event.accepted = false; else if (!(ignoreKeyRepeat && event.isAutoRepeat)) activate() }
    Keys.onEnterPressed: event => { if (takesEveryKey) event.accepted = false; else if (!(ignoreKeyRepeat && event.isAutoRepeat)) activate() }
    Keys.onPressed: event => { if (ignoreKeyRepeat && event.isAutoRepeat && event.key === Qt.Key_Space) event.accepted = true }
    Keys.onReleased: event => { if (ignoreKeyRepeat && event.key === Qt.Key_Space && (event.isAutoRepeat || !down)) event.accepted = true }
    ToolTip.visible: hovered && tip.length > 0
    ToolTip.delay: 600
    ToolTip.text: tip

    contentItem: RowLayout {
        spacing: Theme.gapSm - Theme.gapXxs
        Item { Layout.fillWidth: control.alignment === Qt.AlignHCenter; visible: Layout.fillWidth }
        UiIcon {
            visible: control.iconName.length > 0
            name: control.iconName
            size: Theme.glyphSize
            color: control.foreground
            Layout.alignment: Qt.AlignVCenter
        }
        Label {
            textFormat: Text.PlainText
            visible: !control.iconOnly && control.text.length > 0
            text: control.text
            font: control.font
            color: control.foreground
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            Layout.fillWidth: control.alignment !== Qt.AlignHCenter
            Layout.alignment: Qt.AlignVCenter
        }
        Item { Layout.fillWidth: true; visible: control.alignment === Qt.AlignHCenter }
    }
    background: Rectangle {
        radius: control.cornerRadius
        color: control.filled || control.fillApart ? "transparent" // the fill is an item of its own
               : control.dangerFilled ? Theme.danger
               : (control.down ? Theme.pressed : (control.isOn ? Theme.selection : (control.hovered ? Theme.hover : "transparent")))
        border.width: control.visualFocus ? Theme.focusWidth : (control.variant === "outline" ? Theme.borderWidth : 0)
        border.color: control.visualFocus ? Theme.focusRing : Theme.controlBorder
        // The danger fill switches together with its glyph (background role), as a native caption button does;
        // fading it in would leave the glyph nearly invisible on a transparent fill for the transition.
        Behavior on color { enabled: control.variant !== "danger" && control.variant !== "danger-quiet"; ColorAnimation { duration: Theme.durationFast } }
        Rectangle {
            id: solid
            visible: control.filled || control.fillApart
            anchors { fill: parent; margins: control.fillInset }
            radius: Math.max(0, control.cornerRadius - control.fillInset)
            color: control.variant === "primary" ? Theme.primary : Theme.danger
            Behavior on color { enabled: control.variant === "primary"; ColorAnimation { duration: Theme.durationFast } }
        }
        Rectangle { // primary hover/press feedback, drawn in the button's own foreground so it works in every family
            anchors.fill: solid
            radius: solid.radius
            visible: control.variant === "primary" || control.dangerFilled
            color: control.variant === "primary" ? Qt.alpha(Theme.textOnPrimary, control.down ? 0.16 : (control.hovered ? 0.08 : 0))
                                                 : Qt.alpha(Theme.background, control.down ? 0.16 : 0)
        }
        Rectangle { // Keep the selected marker legible when the pressed fill replaces the selection fill.
            objectName: "selectionMarker"
            visible: control.isOn && control.variant !== "primary"
            color: control.down ? Theme.text : Theme.primary
            radius: 1.5
            readonly property bool leading: control.alignment === Qt.AlignLeft
            width: leading ? 3 : Math.min(parent.width - 2 * Theme.gapSm, 2 * Theme.iconSize)
            height: leading ? parent.height - 2 * Theme.gapSm : 2
            x: leading ? 0 : (parent.width - width) / 2
            y: leading ? Theme.gapSm : parent.height - height - Theme.gapXxs
        }
    }
}
