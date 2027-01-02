import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// F3 (F072): shows the position of the open photo on a map, or copies it (src/app/map_link.hpp). Nothing leaves the computer without a
// press. Before the first time a dialog says which website gets the position. The commands and the information panel both come here.
Item {
    id: flow
    objectName: "mapFlow"
    required property var host
    required property var notices
    readonly property var links: typeof MapLink !== "undefined" ? MapLink : null // null in a program without it
    readonly property var details: viewer.metadataModel
    readonly property bool modal: question.visible
    signal closed()

    // Empty if the open photo has a position. The details can still be those of the photo before it, or be missing: a photo that is only
    // online is not downloaded for them.
    readonly property string problem: {
        if (!links || viewer.filePath.length === 0) return "closed"
        const same = host.pathKey(details.filePath) === host.pathKey(viewer.filePath)
        if (details.loading || (!same && viewer.loading)) return "reading"
        return same ? links.problem(details) : "unread"
    }
    readonly property string coordinates: problem === "" && details.filePath.length > 0 ? links.coordinates(details) : ""
    readonly property string shownCoordinates: isolated(coordinates)
    readonly property string reason: problem === "" ? ""
        : problem === "closed" ? qsTr("Open a photo first.")
        : problem === "reading" ? qsTr("The location of this photo is still being read.")
        : problem === "unread" ? qsTr("The location isn't known, because this photo hasn't been read.")
        : problem === "partial" ? qsTr("The location in this photo is incomplete.")
        : problem === "zero" ? qsTr("The location in this photo is 0, 0. Cameras write that when they don't know where they are.")
        : qsTr("No location was found in this photo.")

    property string asked: ""     // what the question is about; it closes when the photo changes
    property string askedName: ""
    property Item origin: null    // the button that gets the keys back
    property string opened: ""    // the second press of a double-click doesn't open the same place once more
    property int doubleClickTime: Application.styleHints.mouseDoubleClickInterval
    readonly property bool justOpened: doubleClick.running
    Timer { id: doubleClick; interval: flow.doubleClickTime }

    // In a right-to-left sentence the two numbers would change places. Only for what is shown, never for what is copied.
    function isolated(text) { return text.length ? "\u2066" + text + "\u2069" : "" }

    // Where the person is: a pane with a window of its own shows such a text itself.
    function say(text, kind) { if (host.detachedHosts[host.keysHost]) host.showSplitMessage(text); else notices.showNotice(text, kind || "info") }
    function show(from) {
        if (reason.length) { say(reason); return }
        links.refresh()
        if (!links.asks) { openMap(); return }
        asked = coordinates
        askedName = host.shownName(viewer.filePath)
        origin = from || null
        host.requestActivate() // the panel can be in a window of its own
        question.open()
    }
    function openMap() {
        if (justOpened && opened === coordinates) return
        opened = coordinates
        doubleClick.restart()
        if (links.open(details)) say(qsTr("The map opens in your browser."))
        else say(qsTr("Your browser couldn't be opened. You can copy the coordinates instead."), "warning")
    }
    function copy() {
        if (reason.length) { say(reason); return false }
        return links.copy(details)
    }
    onCoordinatesChanged: if (question.visible && coordinates !== asked) { question.close(); say(qsTr("The photo has changed, so no map was opened.")) }

    Connections {
        target: viewer
        function onViewCommand(id) {
            if (id === "show-on-map") flow.show(null)
            else if (id === "copy-coordinates" && flow.copy()) flow.say(qsTr("Coordinates copied: %1").arg(flow.shownCoordinates))
        }
        function onConfigurationReloaded() { if (flow.links) flow.links.reload() }
    }
    UiDialog {
        id: question
        objectName: "mapQuestion"
        preferredWidth: 440
        initialFocus: cancel
        title: qsTr("Show this location on a map?")
        message: flow.host.fillText(qsTr("Your browser opens %1, and that website gets the location of “%2”: %3. Nothing else about the photo is sent."),
                                    [flow.links ? flow.links.host : "", flow.askedName, flow.isolated(flow.asked)])
        onClosed: {
            const back = flow.origin
            flow.origin = null
            if (!back || !back.visible || !back.enabled) { flow.closed(); return }
            if (back.Window.window !== flow.host) back.Window.window.requestActivate()
            back.forceActiveFocus(Qt.PopupFocusReason)
        }
        contentItem: UiDialog.Body {
            Label {
                objectName: "mapQuestionText"
                textFormat: Text.PlainText
                text: question.message
                color: Theme.text
                font.pixelSize: Theme.textSmall
                wrapMode: Text.Wrap
                lineHeight: 1.4
                Layout.fillWidth: true
            }
            Label {
                objectName: "mapQuestionOnce"
                textFormat: Text.PlainText
                text: qsTr("Glancelot asks this only once. You can turn the question on again in the settings, under Viewing.")
                color: Theme.muted
                font.pixelSize: Theme.textSmall
                wrapMode: Text.Wrap
                lineHeight: 1.4
                Layout.fillWidth: true
            }
        }
        actions: [
            UiButton {
                id: cancel
                objectName: "mapQuestionCancel"
                variant: "outline"
                text: qsTr("Cancel")
                onClicked: question.close()
            },
            UiButton {
                objectName: "mapQuestionOpen"
                variant: "primary"
                text: qsTr("Open in browser")
                onClicked: { question.close(); flow.links.asks = false; flow.openMap() }
            }
        ]
    }
}
