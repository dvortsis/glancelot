import QtQuick

// KEY-REPEAT-PAN: Next and Previous go on for as long as their key stays down, one photo after the other, as fast as each can be shown.
// The keyboard's repeats only say that the next photo is wanted. One wish is kept, never a queue, so letting go stops at once. What is
// seen on the way may be just the preview, and the last photo then gets its full picture as after any step. A photo that is only online is
// passed without a download: only the one where the person stops is downloaded, after a short rest (CLOUD-FILES).
Item {
    id: held
    required property var host
    readonly property var steps: ["next", "previous", "compare-next-photo", "compare-previous-photo"] // no other command repeats
    property string command: "" // the one whose key is down
    property string from: ""    // what was shown before the last step
    property bool wanted: false

    function pane() { return viewer.compare.candidates[viewer.compare.activePane] }
    function place() { const row = host.comparing ? pane() : null; return host.comparing ? (row ? row.path : "") : viewer.filePath }
    function arrived() { const row = host.comparing ? pane() : null; return host.comparing ? !row || row.state !== "loading" || row.fetching === true : !viewer.navigating && (!viewer.loading || viewer.recovery.downloads) }
    // The key press that is being handled runs this command.
    function begin(id) {
        end()
        if (steps.indexOf(id) < 0) return
        from = place()
        command = id
        keyInput.hold()
    }
    function end() { command = ""; wanted = false }
    function goOn() {
        if (!wanted || !command.length || !arrived()) return
        // A step that led nowhere was the last one, and it has said so: the end of the folder, or nothing to step from.
        if (!host.keysLive || !host.scopeAllows(command) || place() === from) { keyInput.release(); return }
        wanted = false
        from = place()
        host.invoke(command)
    }
    Connections {
        target: keyInput
        enabled: held.command.length > 0 // another key may be followed by KeyboardPan
        function onRepeated() { held.wanted = true; Qt.callLater(held.goOn) }
        function onReleased() { held.end() }
    }
    Connections { target: viewer; enabled: held.wanted; function onStateChanged() { Qt.callLater(held.goOn) } }
    Connections { target: viewer.recovery; enabled: held.wanted; function onChanged() { Qt.callLater(held.goOn) } }
    Connections { target: viewer.compare; enabled: held.wanted; function onChanged() { Qt.callLater(held.goOn) } }
}
