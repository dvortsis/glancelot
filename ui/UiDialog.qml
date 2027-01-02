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
// - a button answers only to a press of its own: not to the rest of a double-click or double tap that opened the dialog or
//   brought the button up, and not to a held key;
// - a dialog that works sets `working` meanwhile. When the work ends, for a result, an error or a question, the buttons take no
//   press in the first moment, because that press was meant for what stood there before. Nor does Escape close the dialog then,
//   unless `escapeAction` says what it does. A field that gets the focus then forwards its keys to `firstMomentKeys`;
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
    property alias firstMomentKeys: firstMomentKeys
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

    // The time stamp of the last press in the window, whatever took it (a menu, a row, a button), and of the last one before the
    // buttons changed: when the dialog opened, or when others appeared in their place. The stamps are those of the events, so a
    // slow computer changes nothing, and no timer runs.
    property real lastPressAt: -Infinity
    property real buttonsAfter: -Infinity
    readonly property Item pressWatch: Item { // in front of the window's content and its popups, and takes nothing from them
        parent: dialog.hasActions && dialog.parent ? dialog.parent.parent : null
        anchors.fill: parent
        z: 2000000 // the overlay with the popups has 1000001
        PointHandler { // it only looks on; a TapHandler here would keep the release from the button below
            acceptedButtons: Qt.AllButtons
            onGrabChanged: (transition, point) => { if (transition === PointerDevice.GrabPassive) dialog.lastPressAt = point.timestamp }
        }
    }
    function noteNewButtons() { buttonsAfter = lastPressAt }
    // True for a press that belongs to the click before the buttons changed. The time counts from that one press, and an ignored
    // press doesn't start it again, so steady clicking gets through.
    function belongsToClickBefore() {
        const since = lastPressAt - buttonsAfter
        return since > 0 && since < Application.styleHints.mouseDoubleClickInterval
    }

    // The press before the end of the work says nothing about a single press that was on its way then, so this moment counts from
    // the end itself. It is over before what came up is read, and an ignored press doesn't start it again. `escapeAction` ends it.
    property bool working: false
    readonly property bool justEnded: firstMoment.running
    readonly property Timer firstMoment: Timer { interval: Math.max(500, Application.styleHints.mouseDoubleClickInterval) }
    onWorkingChanged: {
        firstMomentKeys.stale = !working && visible
        if (firstMomentKeys.stale) firstMoment.restart(); else firstMoment.stop()
    }
    onClosed: { firstMoment.stop(); firstMomentKeys.stale = false }
    // Whether a press on the buttons is for what stood there before. The rest of a double-click that began in the first moment is too.
    function isForWhatWasThere() {
        if (justEnded) noteNewButtons()
        return justEnded || belongsToClickBefore()
    }

    readonly property Shortcut escapeShortcut: Shortcut {
        sequence: "Escape"
        enabled: dialog.visible && dialog.escapeAction !== null
        onActivated: { firstMoment.stop(); firstMomentKeys.stale = true; dialog.escapeAction() }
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
        // The control that has the focus and its place in the content; no item if it isn't in here. It follows every move of the layout.
        readonly property var focused: {
            const item = Window.activeFocusItem
            let top = 0
            for (let at = item; at !== column; at = at.parent) { if (!at) return { item: null }; top += at.y }
            return { item: item, top: top, height: item.height }
        }
        property Item revealed: null
        function revealFocus() {
            if (!focused.item) return
            const bottom = focused.top + Math.min(focused.height, flick.height) // of a taller one, its beginning
            if (focused.top < flick.contentY) scrollBy(focused.top - flick.contentY)
            else if (bottom > flick.contentY + flick.height) scrollBy(bottom - flick.contentY - flick.height)
        }
        // While the layout settles it may scroll further than needed, so a control that is in sight from the top shows from there.
        // Not when the focus moves: a click gives it with the press, and a control that then moved away would miss the release.
        function revealAgain() { if (focused.item && focused.top + focused.height <= flick.height) flick.contentY = 0; revealFocus() }
        onFocusedChanged: { if (focused.item === revealed) revealAgain(); else { revealed = focused.item; revealFocus() } }
        onHeightChanged: revealAgain()
        Connections { target: view.flick; function onContentHeightChanged() { view.revealFocus() } } // there was no room to scroll before
        spacing: Theme.gapMd
        contentWidth: availableWidth
        Component.onCompleted: contentItem.clip = true // not the view itself: the bar stands beside the content, in the dialog's padding
        ScrollBar.vertical: UiScrollBar {
            parent: view
            x: view.mirrored ? -width - Theme.gapXs : view.width + Theme.gapXs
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
        Component.onCompleted: {
            dialog.frame.Keys.forwardTo = [firstMomentKeys] // Escape, from whatever has the focus, before the dialog closes at it
            for (const button of actionRow.buttons) {
                button.ignoreKeyRepeat = true
                button.Keys.forwardTo = [firstMomentKeys]
                button.Layout.alignment = Qt.AlignRight | Qt.AlignVCenter
                button.visibleChanged.connect(dialog.noteNewButtons)
            }
        }
        Item { // gets the keys of the buttons before they do. It takes the press, so the button goes down for none, and lets go of none
            id: firstMomentKeys
            // Whether the key that is down was pressed before the work ended or in the first moment. Its repeats mean nothing later
            // either, and the first one may come only after the moment.
            property bool stale: false
            Keys.onPressed: event => {
                const guarded = [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space].includes(event.key) || (event.key === Qt.Key_Escape && !dialog.escapeAction)
                if (!event.isAutoRepeat) stale = guarded && dialog.justEnded
                event.accepted = guarded && stale
            }
        }
        GridLayout { // one row, or one button below the other where the row doesn't fit
            id: actionRow
            objectName: "dialogActions"
            readonly property var buttons: Array.from(children).filter(child => child.ignoreKeyRepeat !== undefined)
            readonly property real available: parent.width - dialog.leftPadding - dialog.rightPadding
            readonly property bool fits: buttons.reduce((sum, button) => sum + (button.visible ? button.implicitWidth + columnSpacing : 0), -columnSpacing) <= available
            anchors { right: parent.right; rightMargin: dialog.rightPadding; top: parent.top }
            width: Math.min(implicitWidth, available)
            columns: fits ? Math.max(1, children.length) : 1
            columnSpacing: Theme.gapSm
            rowSpacing: Theme.gapSm
        }
        MouseArea { // in front of the buttons: it takes a press that isn't meant for them, and lets every other one through
            anchors.fill: actionRow
            onPressed: mouse => mouse.accepted = dialog.isForWhatWasThere()
        }
    }
    background: Rectangle {
        radius: Theme.radiusLarge
        color: Theme.surface
        border.width: Theme.borderWidth
        border.color: Theme.controlBorder
    }
}
