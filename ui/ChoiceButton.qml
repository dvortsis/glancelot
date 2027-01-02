import QtQuick
import QtQuick.Controls
import Glancelot

// E6: one of a few buttons beside each other, of which one is the current choice (`selected`). Together they are one Tab stop, on the
// current one. Left and Right move between them and choose nothing yet, because a choice here changes the whole window: Space or Enter
// chooses. Put them next to each other in one Row or RowLayout that has the group's name.
UiButton {
    id: control
    focusPolicy: selected || activeFocus ? Qt.StrongFocus : Qt.ClickFocus
    Accessible.role: Accessible.RadioButton
    Accessible.checkable: true
    Accessible.checked: selected
    function takes(event) { return (event.key === Qt.Key_Left || event.key === Qt.Key_Right) && !(event.modifiers & ~Qt.KeypadModifier) }
    function step(by) {
        const all = parent.children.filter(item => item.takes !== undefined && item.step !== undefined && item.visible && item.enabled)
        const next = all[all.indexOf(control) + by]
        if (next) next.forceActiveFocus(Qt.TabFocusReason)
    }
    Keys.onShortcutOverride: event => event.accepted = takes(event) // the window's Left and Right go to another photo
    Keys.onLeftPressed: event => { event.accepted = takes(event); if (event.accepted) step(mirrored ? 1 : -1) }
    Keys.onRightPressed: event => { event.accepted = takes(event); if (event.accepted) step(mirrored ? -1 : 1) }
}
