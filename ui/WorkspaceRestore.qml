import QtQuick

// B9 (F057): asks whether the tabs that a crash left open should come back, when the start opened something else instead
// (src/app/restore_offer.hpp). It asks with a notice like any other (DeleteFlow.qml), which stays until it is answered and never takes
// the keyboard by itself. Closing the notice gives nothing up: the command "Restore tabs after an interruption" does the same for as long
// as the window is open. Safe mode and --reset-settings start without those tabs, so a notice says where they are. Another one says where
// saved layout presets are that couldn't be read.
Item {
    id: flow
    objectName: "workspaceRestore"
    required property var host
    required property var notices
    readonly property var offer: viewer.workspaceRestore()
    visible: false

    function text() {
        if (offer.count > 1) return (offer.noRoom ? qsTr("There is no room for %1 more tabs. Close some tabs, then restore them.") : qsTr("Glancelot closed unexpectedly while %1 tabs were open.")).arg(offer.count)
        return host.fillText(offer.noRoom ? qsTr("There is no room for the tab “%1”. Close another tab, then restore it.") : qsTr("Glancelot closed unexpectedly while “%1” was open."), [offer.name])
    }
    function ask() {
        if (!offer.available) { notices.withdrawNotice("restore"); return }
        notices.offerNotice({ id: "restore", text: text(), kind: "info", canWait: true, button: qsTr("Restore"),
                              spokenButton: offer.count > 1 ? qsTr("Restore %1 tabs").arg(offer.count) : host.fillText(qsTr("Restore “%1”"), [offer.name]),
                              chosen: () => { flow.offer.restore(); if (!flow.host.modalOpen) Qt.callLater(flow.host.focusContent) }, closed: () => {} })
    }
    function begin() {
        if (offer.safeMode) notices.keepWaitingNotice(qsTr("Safe mode starts without your folders, tabs and settings. They are kept, and come back when you start Glancelot as usual."), "info")
        else if (offer.resetFile.length > 0) notices.keepWaitingNotice(host.fillText(qsTr("Glancelot has started with its default settings, and without your folders and tabs. The settings from before are kept in “%1”."), [displayNames.of(offer.resetFile)]), "info")
        tellPresets()
        if (offer.available) ask()
    }
    function tellPresets() {
        const text = offer.takePresetsText()
        if (text.length > 0) notices.keepWaitingNotice(text, "info")
    }
    Component.onCompleted: Qt.callLater(begin) // the notices are there by then
    Connections { target: flow.offer; function onChanged() { flow.ask(); flow.tellPresets() } }
    Connections { target: viewer; function onViewCommand(id) { if (id === "workspace-restore") flow.offer.restore() } }
}
