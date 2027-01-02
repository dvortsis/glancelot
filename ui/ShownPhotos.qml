import QtQuick
import Glancelot

// C2B: file commands for all photos that the filter shows, for whoever has selected none. Each says so in its name, so that Delete never
// means more than it did. They need the grid, so that the person sees which photos are meant, and a folder whose marks are all read. The
// marks are read from the files again before anything happens, and DeleteFlow and TransferFlow ask as they always do.
QtObject {
    id: shown
    required property var host
    required property var grid          // PhotoGrid
    required property var deleteFlow
    required property var transferFlow
    readonly property var culling: viewer.culling
    readonly property var commands: ["delete-rejected", "delete-shown", "copy-shown", "cut-shown", "copy-shown-paths"]
    property int settleId: 0
    property string then: ""
    property var seen
    function say(text) { deleteFlow.showNotice(text) }
    function number(n) { return n.toLocaleString(Qt.locale(), "f", 0) }

    function run(id) {
        const gridShows = host.paneAvailable("grid")
        if (gridShows && fileGrid.selectedCount > 0 && !grid.onlyCursorSelected()) {
            say(qsTr("Some photos are selected, and this command is for all that the filter shows. Clear the selection first."))
            return
        }
        if (id === "delete-rejected") {
            culling.filter = "rejected"
            if (!gridShows) {
                viewer.trigger("view-grid")
                say(qsTr("These are the rejected photos of this folder. Use the command again to move them to the %1.").arg(deleteFlow.trashName))
                return
            }
        }
        if (!gridShows) { say(qsTr("Open the grid first, so that you see which photos are meant.")); return }
        if (!fileGrid.hasFilter) { say(qsTr("No filter is on. Filter the photos first, or select the ones you want.")); return }
        // A refresh keeps the rows, and there is one after every mark that is saved.
        if (culling.filling || fileGrid.arriving || (fileGrid.loading && fileGrid.count === 0)) { say(qsTr("The marks of this folder are still being read. Try again in a moment.")); return }
        const photos = fileGrid.photoPaths(), filter = culling.filter
        if (photos.length === 0) {
            say(culling.unclear > 0 ? qsTr("No photo matches the filter for certain. The marks of %1 can't be read or contradict each other.").arg(number(culling.unclear))
                                    : qsTr("No photo matches the filter."))
            return
        }
        if (id === "delete-rejected" || id === "delete-shown") { deleteFlow.requestShown(photos, fileGrid.directory, host.gridSeen(), filter); return }
        then = id
        seen = host.gridSeen()
        settleId = filter.length ? culling.settle(photos, filter, true) : 0
        if (settleId === 0) finish(photos)
    }
    function finish(photos) {
        if (photos.length === 0) { say(qsTr("No photo matches the filter any more.")); return }
        const filter = culling.filter
        if (then === "copy-shown-paths") viewer.copyFilePath(photos)
        else if (!(then === "cut-shown" ? transferFlow.markCutSeen(photos, seen, filter) : transferFlow.markCopySeen(photos, seen, filter))) return // it says why
        const one = photos.length === 1
        say((then === "copy-shown-paths" ? (one ? qsTr("Copied the path of 1 photo.") : qsTr("Copied the paths of %1 photos."))
             : then === "cut-shown" ? (one ? qsTr("Cut 1 photo. Paste it into another folder.") : qsTr("Cut %1 photos. Paste them into another folder."))
             : (one ? qsTr("Copied 1 photo. Paste it into a folder.") : qsTr("Copied %1 photos. Paste them into a folder."))).arg(number(photos.length)))
    }
    readonly property Connections commandsHere: Connections {
        target: viewer
        function onViewCommand(id) { if (shown.commands.indexOf(id) >= 0) shown.run(id) }
    }
    readonly property Connections answers: Connections {
        target: shown.culling
        function onMarksSettled(id, now) {
            if (id !== shown.settleId) return
            shown.settleId = 0
            shown.finish(now.paths)
        }
        function onFilterChanged() { shown.settleId = 0 } // another filter, or another folder: nothing happens behind the person's back
    }
}
