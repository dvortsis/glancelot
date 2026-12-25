import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// The canonical modal surface, and the one place for the rule that every dialog follows (DIALOG-FRAME):
// - it sits in the centre of its window and never grows past it;
// - `initialFocus`, the safe action or the first field, gets the focus and its ring every time the dialog opens;
// - `actions` are the buttons, in the order Cancel, then the action. They are the frame's own footer, so whatever the text
//   size, a long text scrolls (`Body`) and the buttons stay in the window;
// - Escape closes it from any control. A state in which Escape means something else sets `escapeAction`;
// - a screen reader hears the title, and `message` if the dialog has one.
// Content without buttons goes in the default slot or in `contentItem`.
Dialog {
    id: dialog
    // Short windows get tighter margins so the content, not the frame, keeps the space.
    readonly property bool tight: parent && (parent.height < 480 || parent.width < 640)
    // False hides the title-row close button while the dialog must not be dismissed (e.g. a running operation).
    property bool closable: true
    property Item initialFocus: null
    property alias actions: actionRow.data
    readonly property bool hasActions: actionRow.children.length > 0
    // What the dialog says, for a screen reader; the dialog shows it itself.
    property string message: ""
    property var escapeAction: null
    // Large text gets a wider dialog, so that a line keeps its length in words.
    property real preferredWidth: 480
    readonly property real maximumHeight: (parent ? parent.height : 600) - 2 * Theme.gapLg

    // Focuses an item with its ring, also when it already has the focus from an earlier time.
    function focusWithRing(item) {
        if (!item) return
        item.forceActiveFocus(Qt.TabFocusReason)
        if (item.focusReason !== undefined) item.focusReason = Qt.TabFocusReason
    }

    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(preferredWidth * Theme.textScale, (parent ? parent.width : 540) - 2 * Theme.gapLg)
    height: Math.min(Math.ceil(implicitHeight), maximumHeight)
    padding: tight ? Theme.gapLg : Theme.gapXl
    topPadding: tight ? Theme.gapSm : Theme.gapLg
    bottomPadding: hasActions ? (tight ? Theme.gapMd : Theme.gapLg) : padding
    // A press outside doesn't answer a question, and doesn't throw away what was typed.
    closePolicy: escapeAction ? Popup.NoAutoClose : hasActions ? Popup.CloseOnEscape : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Rectangle { color: Theme.scrim }
    onOpened: { giveFocus(); Qt.callLater(keepFocus) }
    signal initialFocusGiven() // the place to select the text of a field
    function giveFocus() { focusWithRing(initialFocus); initialFocusGiven() }
    // The window behind may still have a focus change of its own to do, such as the one after another dialog closed.
    function keepFocus() { if (opened && !activeFocus) giveFocus() }

    readonly property Shortcut escapeShortcut: Shortcut {
        sequence: "Escape"
        enabled: dialog.visible && dialog.escapeAction !== null
        onActivated: dialog.escapeAction()
    }
    // The dialog itself is no Item, so its name goes on the item that it draws.
    readonly property Item frame: header ? header.parent : null
    readonly property list<Binding> spoken: [
        Binding { target: dialog.frame ? dialog.frame.Accessible : null; property: "name"; value: dialog.title },
        Binding { target: dialog.frame ? dialog.frame.Accessible : null; property: "description"; value: dialog.message }
    ]

    // The part above the buttons. It takes the height that is left and scrolls: with the wheel, with the arrow and page keys
    // while a button has the focus, and to whatever control gets the focus.
    component Body: ScrollView {
        id: view
        default property alias contents: column.data
        readonly property Flickable flick: contentItem
        function scrollBy(step) { flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY + step)) }
        readonly property Item focused: Window.activeFocusItem
        readonly property real focusTop: { // where the focused control is in the content, or -1; it follows every move of the layout
            let top = 0
            for (let at = focused; at !== column; at = at.parent) { if (!at) return -1; top += at.y }
            return top
        }
        function revealFocus() {
            if (!focused || focusTop < 0) return
            const bottom = focusTop + Math.min(focused.height, flick.height) // of a taller one, its beginning
            if (focusTop < flick.contentY) scrollBy(focusTop - flick.contentY)
            else if (bottom > flick.contentY + flick.height) scrollBy(bottom - flick.contentY - flick.height)
        }
        onFocusedChanged: revealFocus()
        onFocusTopChanged: revealFocus()
        onHeightChanged: revealFocus()
        spacing: Theme.gapMd
        contentWidth: availableWidth
        Component.onCompleted: contentItem.clip = true // not the view itself: the bar stands beside the content, in the dialog's padding
        ScrollBar.vertical: UiScrollBar {
            parent: view
            x: view.width + Theme.gapXs
            height: view.height
            policy: view.contentHeight > view.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded // shows that there is more to read
        }
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: column
            width: view.availableWidth
            spacing: view.spacing
        }
    }
    // The Body, or the list, that the keys scroll while a button has the focus.
    property Item body: contentItem
    function scrollWithKey(event) {
        const flick = body instanceof Flickable ? body : body && body.flick || null
        const page = flick ? flick.height - Theme.rowHeight : 0
        const step = ({ [Qt.Key_Up]: -Theme.rowHeight, [Qt.Key_Down]: Theme.rowHeight, [Qt.Key_PageUp]: -page, [Qt.Key_PageDown]: page })[event.key]
        event.accepted = flick !== null && step !== undefined
        if (event.accepted) flick.contentY = flick.originY + Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - flick.originY + step))
    }

    header: RowLayout {
        spacing: Theme.gapSm
        Label {
            textFormat: Text.PlainText
            text: dialog.title
            color: Theme.text
            font.pixelSize: Theme.textTitle
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap // the title is often the question itself
            maximumLineCount: 2
            elide: Text.ElideRight
            Layout.fillWidth: true
            Layout.leftMargin: dialog.leftPadding
            Layout.topMargin: dialog.tight ? Theme.gapSm : Theme.gapLg
            Accessible.role: Accessible.Heading
        }
        UiButton {
            objectName: "dialogClose"
            text: qsTr("Close")
            iconName: "close"
            iconOnly: true
            tip: qsTr("Close (Esc)")
            focusPolicy: Qt.TabFocus
            enabled: dialog.closable
            opacity: dialog.closable ? 1 : 0 // keeps the title row height stable
            onClicked: dialog.close()
            Layout.alignment: Qt.AlignTop
            Layout.rightMargin: dialog.tight ? Theme.gapSm : Theme.gapMd
            Layout.topMargin: dialog.tight ? Theme.gapXs : Theme.gapMd
        }
    }
    footer: Item {
        visible: dialog.hasActions
        implicitHeight: actionRow.implicitHeight + dialog.padding
        Keys.onPressed: event => dialog.scrollWithKey(event)
        RowLayout {
            id: actionRow
            objectName: "dialogActions"
            anchors { right: parent.right; rightMargin: dialog.rightPadding; top: parent.top }
            width: Math.min(implicitWidth, parent.width - dialog.leftPadding - dialog.rightPadding)
            spacing: Theme.gapSm
        }
    }
    background: Rectangle {
        radius: Theme.radiusLarge
        color: Theme.surface
        border.width: Theme.borderWidth
        border.color: Theme.controlBorder
    }
}
