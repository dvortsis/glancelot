import QtQuick
import Glancelot

// KEYBOARD-PAN: the commands that move a zoomed photo by a tenth of the view: the one in the photo view or beside the grid, or the selected
// one of a comparison, where linked photos follow as they do for the mouse. An edge of the photo stops at the edge of the view.
// A held key goes on evenly for as long as the keyboard repeats it. Each repeat sets what is still to go to one step and never adds one,
// so there is no queue: letting go stops at once, and a release that never comes stops as well. With reduced motion every step is a jump,
// and a held key jumps no more often than it would go a step otherwise.
Item {
    id: pan
    required property var host
    required property var photoCanvas // the open photo's
    required property var comparison  // CompareFlow
    readonly property var ways: ({ "pan-left": Qt.point(1, 0), "pan-right": Qt.point(-1, 0), "pan-up": Qt.point(0, 1), "pan-down": Qt.point(0, -1) }) // the photo's
    property string command: ""      // the one whose key is down
    property bool repeating: false
    property var photo: null         // the canvas that moves, and how
    property point way
    property real rest: 0            // what is still to go, in steps: 1 at most
    property bool own: false         // the view changes because of this

    function target() { return host.comparing ? comparison.shownCanvas() : viewer.imageWidth > 0 ? photoCanvas : null }
    // Why the command can't do anything now; empty if it can, and at the edge of a zoomed photo. A photo that fits can still be brought back.
    function reason(id) {
        const to = ways[id]
        if (!to) return ""
        const photo = target()
        if (!photo) return qsTr("No photo is shown")
        const back = photo.panWithin(to.x, to.y)
        if (larger(photo, to) || back.x !== 0 || back.y !== 0) return ""
        if (host.comparing && comparison.session.linked && comparison.shownCanvases().some(other => larger(other, to)))
            return qsTr("This photo can't move that way. Select a larger one to move them all.")
        if (!larger(photo, Qt.point(to.y, to.x))) return qsTr("Zoom in to move the photo")
        return to.x !== 0 ? qsTr("The photo fits from side to side. Zoom in to move it left or right.")
                          : qsTr("The photo fits from top to bottom. Zoom in to move it up or down.")
    }
    function larger(photo, to) { return (to.x !== 0 ? photo.panLimit.x : photo.panLimit.y) > 0 } // than the view, that way
    function explain(id) { const text = reason(id); if (text.length) comparison.say(text) }
    // The key press that is being handled runs this command.
    function begin(id) {
        command = ways[id] ? id : ""
        repeating = false
        if (command.length) keyInput.hold()
    }
    function move(id) {
        if (rest > 0) pay(rest) // the press before this one counts in full
        photo = target()
        if (!photo) return
        way = ways[id]
        rest = 1
        if (Theme.durationFast <= 0) { pay(1); jumped.restart() }
    }
    function pay(part) {
        if (!photo) { rest = 0; return } // its pane is gone
        if (part <= 0) return
        const by = photo.panWithin(way.x * part * photo.width / 10, way.y * part * photo.height / 10)
        rest -= part
        if (by.x === 0 && by.y === 0) { rest = 0; return } // panBy() would end "fit" even so
        own = true
        photo.panBy(by.x, by.y)
        own = false
    }
    Timer { id: jumped; interval: 75 } // with reduced motion; a held key goes a step in this time otherwise
    FrameAnimation {
        running: pan.rest > 0
        onTriggered: pan.pay(Math.min(pan.rest, frameTime * 1000 / Math.max(1, pan.repeating ? Theme.durationFast / 2 : Theme.durationFast)))
    }
    Connections { // somebody else has changed the view, or there is another photo: the rest of the step isn't wanted there
        target: pan.photo
        enabled: pan.rest > 0
        function onViewChanged() { if (!pan.own && !pan.photo.resizing()) pan.rest = 0 } // a view of another size still shows the same place
    }
    Connections {
        target: keyInput
        enabled: pan.command.length > 0
        function onRepeated() {
            if (!pan.host.keysLive || !pan.host.scopeAllows(pan.command)) { keyInput.release(); return }
            pan.repeating = true
            if (jumped.running) return
            if (pan.rest > 0) pan.rest = 1; else pan.move(pan.command)
        }
        function onReleased() {
            if (pan.repeating) pan.rest = 0 // a single press still goes its step
            pan.command = ""
            pan.repeating = false
        }
    }
    Connections {
        target: viewer
        function onViewCommand(id) { if (pan.ways[id]) pan.move(id) }
    }
}
