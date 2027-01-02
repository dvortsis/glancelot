import QtQuick

// What turns a spinner. UiIcon makes one for an icon that is to turn, and no other icon has the two animations.
// It turns on the render thread, so it is smooth while the app is busy. D3: once the graphics card was lost it turns on the
// GUI thread, because the render thread would go on drawing in a window that is stopped.
// An icon that stops turning stands upright again: a check mark often takes the spinner's place.
QtObject {
    id: turning
    required property var icon
    readonly property RotationAnimator smooth: RotationAnimator { target: turning.icon; running: turning.icon.motion === "smooth"; from: 0; to: 360; duration: 900; loops: Animation.Infinite; onRunningChanged: if (!running) turning.icon.rotation = 0 }
    readonly property RotationAnimation careful: RotationAnimation { target: turning.icon; property: "rotation"; running: turning.icon.motion === "careful"; from: 0; to: 360; duration: 900; loops: Animation.Infinite; onRunningChanged: if (!running) turning.icon.rotation = 0 }
}
