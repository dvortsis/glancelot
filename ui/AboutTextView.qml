import QtQuick
import QtQuick.Controls
import Glancelot

// ABOUT-PAGE: a license text from inside the program, over the settings. It is plain text, also where it looks like markup, and
// can be selected. AboutLinks reads it on another thread; it is dropped again when the view closes.
UiDialog {
    id: view
    objectName: "aboutTextView"
    property var links: null
    property string textId: ""
    property bool failed: false
    anchors.centerIn: parent
    width: Math.min(680 * Theme.textScale, (parent ? parent.width : 540) - 2 * Theme.gapLg)
    height: Math.min(640, (parent ? parent.height : 360) - 2 * Theme.gapLg)

    function show(id, heading) {
        textId = id
        title = heading
        failed = false
        open()
        if (links) links.loadText(id)
    }
    // The GPL is set for a typewriter, with centered lines. A text whose lines don't all fit in that font gets the usual one:
    // the GPL in a small window, and the notices, which have whole paragraphs on one line.
    property int longestLine: 0
    readonly property TextMetrics typewriter: TextMetrics { font.family: Theme.monoFamily; font.pixelSize: Theme.textSmall; text: "0".repeat(view.longestLine) }
    readonly property bool monospaced: typewriter.advanceWidth <= content.width
    onOpened: content.forceActiveFocus(Qt.TabFocusReason)
    onClosed: content.text = ""

    Connections {
        target: view.links
        function onTextLoaded(id, text) {
            if (!view.visible || id !== view.textId) return // closed, or another text was asked for since
            view.failed = text.length === 0
            view.longestLine = text.split("\n").reduce((longest, line) => Math.max(longest, line.length), 0)
            content.text = text
            content.cursorPosition = 0
            flick.contentY = 0
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusControl
        color: Theme.background
        border.width: content.activeFocus ? Theme.focusWidth : Theme.borderWidth
        border.color: content.activeFocus ? Theme.focusRing : Theme.controlBorder
        Flickable {
            id: flick
            objectName: "aboutTextFlick"
            anchors { fill: parent; margins: Theme.gapXs; leftMargin: Theme.gapMd }
            contentWidth: width
            contentHeight: content.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: UiScrollBar { policy: flick.contentHeight > flick.height ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded }
            function scrollTo(y) { contentY = Math.max(0, Math.min(contentHeight - height, y)) }
            TextEdit {
                id: content
                objectName: "aboutText"
                width: flick.width - Theme.gapLg // clear of the scroll bar
                topPadding: Theme.gapSm
                bottomPadding: Theme.gapSm
                textFormat: TextEdit.PlainText
                readOnly: true
                selectByMouse: true
                activeFocusOnTab: true
                color: Theme.text
                selectionColor: Theme.primary
                selectedTextColor: Theme.textOnPrimary
                font.family: view.monospaced ? Theme.monoFamily : Theme.fontFamily
                font.pixelSize: Theme.textSmall
                wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
                Accessible.name: view.title
                // There is no cursor to move, so the keys scroll. With Shift they select, as usual.
                Keys.onPressed: event => {
                    if (event.modifiers & Qt.ShiftModifier) return
                    const line = 3 * font.pixelSize, sheet = flick.height - line
                    const target = ({
                        [Qt.Key_Up]: flick.contentY - line, [Qt.Key_Down]: flick.contentY + line,
                        [Qt.Key_PageUp]: flick.contentY - sheet, [Qt.Key_PageDown]: flick.contentY + sheet,
                        [Qt.Key_Home]: 0, [Qt.Key_End]: flick.contentHeight
                    })[event.key]
                    if (target === undefined) return
                    flick.scrollTo(target)
                    event.accepted = true
                }
                onCursorRectangleChanged: { // the selection goes on past the edge
                    if (selectionStart === selectionEnd) return
                    if (cursorRectangle.y < flick.contentY) flick.scrollTo(cursorRectangle.y)
                    else if (cursorRectangle.y + cursorRectangle.height > flick.contentY + flick.height) flick.scrollTo(cursorRectangle.y + cursorRectangle.height - flick.height)
                }
            }
        }
        Label {
            objectName: "aboutTextFailure"
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.gapLg }
            visible: view.failed
            textFormat: Text.PlainText
            text: qsTr("This text could not be read. It is also in the source code of Glancelot.")
            color: Theme.text
            font.pixelSize: Theme.textBody
            wrapMode: Text.Wrap
        }
    }
}
