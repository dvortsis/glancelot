import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// F051 shortcut recorder: press the keys instead of typing their names. Activate (click, Enter or Space) to record; the next
// key press, or a two-step chord such as "Ctrl+K, Ctrl+C", becomes the shortcut. Escape cancels, Backspace or Delete clears,
// and a shortcut that cannot work says why before anything is saved. While recording, no window shortcut can fire.
// IN-01: keyInput names the key on any keyboard layout. A combination that the system keeps is refused at once, and recording goes on.
// IN-06: a shortcut that another command has is a question, which ShortcutRecorder.Choice asks beside the recorder.
UiButton {
    id: recorder
    required property string commandId
    required property string binding
    property string commandLabel: commandId
    readonly property bool recordingShortcut: recording // Main.qml keeps window shortcuts quiet while this is true
    property bool recording: false
    property var presses: []               // what keyInput.press() said, one per step
    readonly property var steps: presses.map(press => press.step)
    property string explanation: ""        // why the last attempt was refused (also shown by the host)
    property string wanted: ""             // the shortcut that waits for an answer ("" when there is no question)
    property var owners: []                // the commands that have it now, as rows of viewer.commands
    property bool systemKeyDown: false     // Alt or the Windows key: the system may act on the next key instead of us
    readonly property string question: wanted.length ? qsTr("Already used by %1. Use %2 for “%3” instead?")
        .arg(owners.map(owner => owner.binding === wanted ? qsTr("“%1”").arg(owner.label) : qsTr("“%1” (%2)").arg(owner.label).arg(owner.binding)).join(", "))
        .arg(wanted).arg(commandLabel) : ""
    signal committed(string sequence)      // "" clears
    signal takenOver(string sequence, var owners)
    signal refused(string reason)
    signal asked(string question)

    font.family: Theme.monoFamily
    alignment: Qt.AlignLeft
    implicitWidth: 168
    selected: recording
    takesEveryKey: recording
    ignoreKeyRepeat: true // the key that answered the question may still be down when the focus comes back
    text: recording ? (steps.length ? qsTr("%1, …").arg(steps.join(", ")) : qsTr("Press a shortcut…")) : (binding.length ? binding : qsTr("Unassigned"))
    foreground: recording || binding.length ? Theme.text : Theme.muted
    Accessible.role: Accessible.Button
    Accessible.name: binding.length ? qsTr("Shortcut for %1: %2").arg(commandLabel).arg(binding) : qsTr("Shortcut for %1: unassigned").arg(commandLabel)
    Accessible.description: recording ? qsTr("Press the new shortcut. Escape cancels, Backspace clears, Enter accepts.")
                                      : qsTr("Activate to record a new shortcut.")

    function begin() { dismiss(); presses = []; explanation = ""; systemKeyDown = false; recording = true; chordTimer.stop() }
    function cancel() { recording = false; presses = []; chordTimer.stop() }
    function dismiss() { wanted = ""; owners = [] } // the question goes away and nothing changes
    function refuse(reason) { explanation = reason; refused(reason); recorder.Accessible.announce(reason) }
    function finish() {
        chordTimer.stop()
        const pressed = presses, sequence = steps.join(", ")
        recording = false; presses = []
        if (sequence.length === 0) return
        const others = keyInput.owners(commandId, pressed)
        if (others.length > 0) { owners = others; wanted = sequence; asked(question); return }
        const problem = viewer.bindingProblem(commandId, sequence)
        if (problem.length > 0) { refuse(problem); return }
        committed(sequence)
    }
    // The answer to the question. The keyboard goes back to where it was.
    function answer(takeOver) {
        const sequence = wanted, from = owners
        forceActiveFocus(Qt.TabFocusReason)
        dismiss()
        if (takeOver && sequence.length) takenOver(sequence, from)
    }
    onCommandIdChanged: { cancel(); dismiss() } // a new search gives this row another command
    onVisibleChanged: if (!visible) dismiss()
    onClicked: if (recording) cancel(); else begin()
    onActiveFocusChanged: {
        if (activeFocus || !recording) return
        const system = systemKeyDown
        cancel()
        if (system) refuse(qsTr("The system used that combination itself. Press another one."))
    }
    // Recording owns every key, including ones a window shortcut would take.
    Keys.onShortcutOverride: event => { if (recording) event.accepted = true }
    Keys.onReleased: event => { if (event.key === Qt.Key_Alt || event.key === Qt.Key_Meta) systemKeyDown = false }
    Keys.onPressed: event => {
        if (!recording && event.isAutoRepeat) return
        if (!recording) {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) { begin(); event.accepted = true }
            return
        }
        event.accepted = true
        systemKeyDown = event.key === Qt.Key_Alt || event.key === Qt.Key_Meta
        if (event.isAutoRepeat) return // a key that is held is one press
        const plain = (event.modifiers & ~Qt.KeypadModifier) === Qt.NoModifier
        if (event.key === Qt.Key_Escape && plain) { cancel(); return }
        if (plain && steps.length === 0 && (event.key === Qt.Key_Backspace || event.key === Qt.Key_Delete)) {
            recording = false; committed(""); return
        }
        if (plain && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) { finish(); return } // with no key yet nothing changes
        const press = keyInput.press(event.key, event.modifiers)
        if (press.reason.length > 0) { chordTimer.stop(); presses = []; refuse(press.reason); return } // still recording: press another
        if (press.step.length === 0) return // Shift, Ctrl and the like
        explanation = ""
        presses = presses.concat([press])
        if (presses.length >= 2) finish(); else chordTimer.restart() // a second key makes a chord; a pause accepts one key
    }
    Timer { id: chordTimer; interval: 1500; onTriggered: recorder.finish() }

    // The question of a shortcut that is taken, for the host to load under the row while `wanted` isn't empty. The safe answer has the focus,
    // and Escape gives it.
    component Choice: ColumnLayout {
        id: choice
        required property Item recorder // a ShortcutRecorder
        readonly property Item focusedAnswer: keep.activeFocus ? keep : take.activeFocus ? take : null // the host keeps it in sight
        objectName: "shortcutChoice"
        spacing: Theme.gapXs
        Component.onCompleted: Qt.callLater(() => { if (choice.recorder.wanted.length > 0) keep.forceActiveFocus(Qt.TabFocusReason) })
        // A shortcut that changed elsewhere could make the question name the wrong command, so it ends.
        Connections {
            target: viewer
            function onBindingsChanged() { if (keep.activeFocus || take.activeFocus) choice.recorder.answer(false); else choice.recorder.dismiss() }
        }
        Label {
            objectName: "shortcutQuestion"
            textFormat: Text.PlainText
            text: choice.recorder.question
            color: Theme.text
            font.pixelSize: Theme.textSmall
            wrapMode: Text.Wrap
            lineHeight: 1.4
            Layout.fillWidth: true
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        Flow { // large text in a narrow window puts one button under the other
            spacing: Theme.gapSm
            Layout.fillWidth: true
            Answer { id: keep; objectName: "shortcutKeep"; recorder: choice.recorder; text: qsTr("Keep it as it is"); onClicked: choice.recorder.answer(false) }
            Answer { id: take; objectName: "shortcutTake"; recorder: choice.recorder; text: qsTr("Take it over"); onClicked: choice.recorder.answer(true) }
        }
    }
    component Answer: UiButton {
        id: button
        required property Item recorder
        variant: "outline"
        ignoreKeyRepeat: true // the key that was recorded may still be down
        Accessible.description: button.recorder.question
        Keys.onShortcutOverride: event => { if (event.key === Qt.Key_Escape) event.accepted = true }
        Keys.onEscapePressed: button.recorder.answer(false) // and not the dialog's
    }
}
