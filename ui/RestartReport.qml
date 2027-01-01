import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Glancelot

// B2-SLIM-B: what an interruption left behind, and what can be done about it. Everything comes from src/app/restart_report.hpp, which
// describes the rows; this file only shows them and asks. It lists what is still kept, not what was done, and promises no undo.
//
// It opens for three reasons: the start-up check found something ("interrupted"), the command asked ("command"), or a change couldn't be
// recorded because the journal is full ("full", once per session). The first and the last wait until nothing else is going on.
//
// One list has everything, files that may be about a loss first. It can have 10,000 rows, so a row has a fixed height, and only the
// current one opens and has buttons. The arrow keys go through the list, Tab goes to the buttons of the current row.
Item {
    id: flow
    property var host
    property string trashName
    readonly property var service: viewer.restartReport
    readonly property bool modal: dialog.visible || confirmDialog.visible || saveDialog.visible
    signal notice(string text)
    signal flowClosed()

    property var found: null            // the report of the start-up check, while it is shown
    property bool announcing: false     // nobody has seen it yet
    property bool full: false
    property bool fullSaid: false
    property bool waiting: false        // something is to be shown as soon as nothing else is going on
    readonly property bool free: !!host && host.visible && host.visibility !== Window.Minimized && !host.modalOpen && !host.slideshowOn && !host.editingText
                                 && !host.closingWorkspace
    readonly property bool inSight: dialog.opened && !!host && host.visible && host.visibility !== Window.Minimized
    onFreeChanged: Qt.callLater(showWaiting) // after the dialog that has just closed has given the focus back
    onInSightChanged: acknowledge()

    property var entries: []            // what the list shows: {kind: "note" | "heading" | "text" | "row", key, ...}
    property real pending: 0            // the action that hasn't answered yet; 0 for none
    property var pendingRow: null
    property string statusText: ""
    property bool statusBad: false
    readonly property bool busy: !!service && service.busy
    property bool slow: false           // it has been busy for a moment
    onBusyChanged: if (!busy) slow = false
    readonly property bool checking: !!service && service.state === "unchecked" && service.busy
    readonly property bool unusable: !!service && service.state === "unavailable"
    property var discarding: null       // {row, unreadable}
    property var saving: null

    function request(why, report) {
        if (!service) return
        if (report) { found = report; announcing = true }
        if (why === "full") {
            if (fullSaid) return
            fullSaid = true
            full = true
        }
        if (dialog.visible) { rebuild(); acknowledge() }
        else if (why === "command") show()
        else { waiting = true; showWaiting() }
    }
    function showWaiting() { if (waiting && free) show() }
    function show() {
        waiting = false
        if (pending === 0) statusText = ""
        lookAgain()
        rebuild()
        dialog.open()
    }
    // Without a check yet, as in safe mode, this is the person asking for it.
    function lookAgain() { if (service.state === "ready") service.refresh(); else service.check() }
    // Only what was really in front of somebody counts as said.
    function acknowledge() {
        if (!announcing || !inSight || !service) return
        announcing = false
        service.announcementShown()
    }

    // ---- What the list says ----
    function fill(pattern, values) { return host ? host.fillText(pattern, values) : pattern }
    function number(n) { return Number(n).toLocaleString(Qt.locale(), "f", 0) }
    function nameOf(row) { return row.name.length > 0 ? row.name : row.type === "record" || row.type === "unclear" ? qsTr("A change without a file name") : qsTr("A file without a name") }
    // One line for a closed row, and all of it for the open one.
    function shortText(row) {
        switch (row.type) {
        case "file": return ({ free: qsTr("Its own name is free"), occupied: qsTr("Another file has its name"), changed: qsTr("It may be another file"),
                               damaged: qsTr("Its record is damaged") })[row.state] || qsTr("Not checked yet")
        case "partial": return qsTr("An unfinished copy")
        case "copy": return row.state === "done" ? qsTr("An earlier version") : qsTr("May be the last copy")
        case "record": return ({ damaged: qsTr("The record is damaged"), away: qsTr("Its place can't be checked right now") })[row.state] || qsTr("In use right now")
        }
        return row.state === "later" ? qsTr("Not checked yet") : qsTr("The result isn't known")
    }
    function longText(row) {
        switch (row.type) {
        case "file": return ({ free: qsTr("It was left under another name. Its own name is free, so it can be put back."),
                               occupied: qsTr("It was left under another name, and another file has its own name now."),
                               changed: qsTr("The file at this place isn't the one that was recorded, or it has been changed since. Look at it first."),
                               damaged: qsTr("It was left under another name. Part of its record can't be read, so Glancelot can't put it back. You can rename it yourself.") })[row.state]
                             || qsTr("It was left under another name. The next check looks at it.")
        case "partial": return qsTr("This copy didn't get its own name. It may be incomplete, and it may be all that is left of the file. Open the folder and look at it first.")
        case "copy": return row.state === "done" ? qsTr("This is what the file held before a change that went through.")
                                                 : qsTr("This is what the file held before a change with an unclear result. It may be the last copy.")
        case "record": return ({ damaged: qsTr("Part of this record can't be read. It may be about a file that was left under another name."),
                                 away: qsTr("This place can't be checked right now, so it isn't known what is there.") })[row.state]
                               || qsTr("Another window is looking at this, or it's in use.")
        }
        return row.state === "later" ? qsTr("It couldn't be checked yet whether this change went through.")
                                     : qsTr("It isn't known whether this change went through, and nothing of it is found now. The file may have moved with its folder.")
    }
    function rowSpeech(row) { return [nameOf(row), longText(row), row.path].filter(part => part.length > 0).join(". ") }
    function kindText(kind) {
        return ({ trash: qsTr("Moving to the %1").arg(trashName), copy: qsTr("Copying"), move: qsTr("Moving"), rename: qsTr("Renaming"),
                  folder: qsTr("Creating a folder"), sidecar: qsTr("Saving photo details") })[kind] || qsTr("A change to files")
    }
    function operationLines(o) {
        const counts = []
        if (o.done > 0) counts.push(qsTr("%1 done").arg(number(o.done)))
        if (o.failed > 0) counts.push(qsTr("%1 failed").arg(number(o.failed)))
        if (o.notStarted > 0) counts.push(qsTr("%1 not started").arg(number(o.notStarted)))
        if (o.unknown > 0) counts.push(qsTr("%1 unknown").arg(number(o.unknown)))
        const lines = o.folder.length > 0 ? [o.folder] : []
        lines.push(o.done > 0 && counts.length === 1 ? qsTr("Everything was done. Only the end wasn't recorded.") : qsTr("Interrupted: %1").arg(counts.join(", ")))
        if (o.unreachable > 0) lines.push(qsTr("Can't be checked right now: %1").arg(number(o.unreachable)))
        const names = Array.from(o.unknownPaths).slice(0, 5)
        if (names.length > 0) lines.push(qsTr("Unknown:") + "\n" + names.join("\n"))
        if (o.unknown > names.length && names.length > 0) lines.push(qsTr("and %1 more").arg(number(o.unknown - names.length)))
        return lines.join("\n")
    }
    function introText() {
        if (full) return qsTr("Glancelot can't record more changes, because its list of interrupted changes is full. Deal with some of these to make room.")
        if (found) return qsTr("A change to your files was cut short. This is what Glancelot found.")
        return ""
    }

    function rebuild() {
        if (!service) return
        // Copies, because a list read from C++ can follow its property, and an action must stay with the row that it was meant for.
        const copied = rows => Array.from(rows, row => Object.assign({}, row))
        const kept = copied(service.kept), unclear = copied(service.unclear), all = []
        // Discard takes a whole record. It isn't offered while the record is the way to a file, or can't be looked at.
        const needed = ({})
        for (const row of kept) if (row.type === "file" || row.type === "partial" || (row.type === "record" && row.state !== "damaged")) needed[row.operation] = true
        const add = row => all.push({ kind: "row", key: [row.operation, row.type, row.index, row.path].join("|"), row: row,
            discard: !needed[row.operation] && (row.type === "copy" || (row.type === "record" && row.state === "damaged") || (row.type === "unclear" && row.state !== "later")) })
        const heading = text => all.push({ kind: "heading", key: "h" + text, text: text })
        const note = text => all.push({ kind: "note", key: "n" + text, text: text })

        if (introText().length > 0) note(introText())
        if (unusable) note(qsTr("The list can't be read, because the folder with Glancelot's settings can't be used. Check that its drive is connected and that you may write to it."))
        const files = kept.filter(row => row.type !== "copy" || row.state !== "done")
        const versions = kept.filter(row => row.type === "copy" && row.state === "done")
        if (files.length > 0) heading(qsTr("Files to look at"))
        files.forEach(add)
        if (service.filesNotListed > 0) note(qsTr("Not listed here, because there are too many: %1 more. They show up as you deal with these.").arg(number(service.filesNotListed)))
        if (found && found.restored.length > 0) {
            heading(qsTr("These have their own names again"))
            found.restored.forEach((file, i) => all.push({ kind: "text", key: "r" + i, title: file.name, text: file.path }))
        }
        if (found && found.operations.length > 0) {
            heading(qsTr("Interrupted changes"))
            found.operations.forEach((o, i) => all.push({ kind: "text", key: "o" + i, title: kindText(o.kind), text: operationLines(o) }))
            if (found.operationsNotListed > 0) note(qsTr("and %1 more").arg(number(found.operationsNotListed)))
        }
        if (unclear.length > 0) heading(qsTr("Changes with an unclear result"))
        unclear.forEach(add)
        if (versions.length > 0) heading(qsTr("Earlier versions"))
        versions.forEach(add)
        if (service.versionsNotListed > 0) note(qsTr("Earlier versions that aren't listed here: %1").arg(number(service.versionsNotListed)))
        if (service.state === "ready" && service.empty && !found) note(qsTr("There are no kept files."))
        put(all)
    }
    // Shows the new list at the same place. The focus goes to the row, never to a button of the row that took the place of the last one.
    function put(all) {
        const last = entries[list.currentIndex], at = Math.max(0, list.currentIndex), top = list.contentY - list.originY
        const focus = list.activeFocus || (dialog.opened && !dialog.activeFocus && !confirmDialog.visible && !saveDialog.visible)
        let next = last ? all.findIndex(entry => entry.key === last.key) : -1
        const moved = next < 0
        if (moved) { next = nearest(all, last ? at : 0); dialog.noteNewButtons() }
        entries = all
        list.model = all
        list.forceLayout()
        list.contentY = list.originY + Math.max(0, Math.min(top, list.contentHeight - list.height))
        choose(next, false)
        if (focus) focusCurrent()
    }
    function reachable(entry) { return entry !== undefined && entry.kind !== "heading" }
    function nearest(all, at) {
        for (let i = at; i < all.length; ++i) if (reachable(all[i]) && (all[i].kind === "row" || at > 0)) return i
        for (let i = Math.min(at, all.length - 1); i >= 0; --i) if (reachable(all[i])) return i
        return all.findIndex(reachable)
    }
    function choose(index, focus) {
        if (index !== list.currentIndex) dialog.noteNewButtons() // the click that chose a row can't also press one of its buttons
        list.currentIndex = index
        list.toReveal = index
        reveal()
        if (focus) focusCurrent()
    }
    // Brings the current row into sight, with the headings above it when there is room. Its height is only final after the layout, so
    // this runs again then, unless the person has scrolled meanwhile.
    function reveal() {
        const index = list.toReveal
        if (index < 0 || index !== list.currentIndex) return
        list.forceLayout()
        let first = index
        while (first > 0 && !reachable(entries[first - 1])) --first
        if (first === 1) first = 0
        if (first < index) list.positionViewAtIndex(first, ListView.Contain) // by index: after a long jump there is no item for it yet
        list.positionViewAtIndex(index, ListView.Contain)
    }
    function revealButton(button) {
        const top = button.mapToItem(list.contentItem, 0, 0).y
        list.toReveal = -1
        if (top < list.contentY) list.contentY = top
        else if (top + button.height > list.contentY + list.height) list.contentY = top + button.height - list.height
    }
    function focusCurrent() { dialog.focusWithRing(list.currentItem || closeButton) }
    function move(step) {
        // First through a row that is taller than the list.
        const row = list.currentItem
        if (row && Math.abs(step) === 1) {
            const rest = step > 0 ? row.y + row.height - list.contentY - list.height : list.contentY - row.y
            if (rest > 1) { list.toReveal = -1; list.contentY += step * Math.min(rest, list.closedHeight); return }
        }
        const way = step < 0 ? -1 : 1, to = Math.max(0, Math.min(entries.length - 1, list.currentIndex + step))
        let at = to
        while (at >= 0 && at < entries.length && !reachable(entries[at])) at += way
        if (!reachable(entries[at])) for (at = to; at >= 0 && at < entries.length && !reachable(entries[at]);) at -= way // a heading is at the very top
        if (reachable(entries[at])) choose(at, true)
    }

    // ---- What can be done ----
    function actionsOf(entry) {
        const row = entry.row, all = []
        if (row.canPutBack) all.push({ id: "putBack", text: qsTr("Put back") })
        if (row.type !== "copy" && row.type !== "record" && row.type !== "unclear") all.push({ id: "show", text: qsTr("Show in folder") })
        if (row.canTrash) all.push({ id: "trash", text: qsTr("Move to %1").arg(trashName) })
        if (row.canSaveCopy) all.push({ id: "save", text: qsTr("Save a copy…") })
        if (row.type === "record" && row.state === "away" && !row.seen) all.push({ id: "hide", text: qsTr("Don't show again") })
        if (entry.discard) all.push({ id: "discard", text: qsTr("Discard…") })
        return all
    }
    function run(id, row) {
        if (pending !== 0 || !service) return
        switch (id) {
        case "putBack": begin(row, service.putBack(row.operation, row.index, row.path, row.state)); break
        case "trash": begin(row, service.moveToTrash(row.operation, row.index, row.path, row.state)); break
        case "hide": begin(row, service.dontShowAgain(row.mark)); break
        case "show": if (!viewer.revealInFileManager(row.path)) say(qsTr("The folder couldn't be opened."), true); break
        case "save":
            saving = row
            saveDialog.selectedFile = service.suggestedCopy(row.original, qsTr("%1 (kept copy)"), qsTr("Kept copy"))
            saveDialog.open()
            break
        case "discard":
            discarding = { row: row, unreadable: false }
            confirmDialog.open()
            break
        }
    }
    function begin(row, id) {
        if (id === 0) { say(qsTr("That can't be done right now."), true); return }
        if (list.activeFocus) focusCurrent() // before the buttons can't be used
        statusText = ""
        pendingRow = row
        pending = id
    }
    function say(text, bad) { statusText = text; statusBad = bad }
    function ended(result) {
        const row = pendingRow
        pending = 0
        pendingRow = null
        if (result.action === "discard" && result.refused === "unreadable" && dialog.visible) {
            discarding = { row: row, unreadable: true }
            confirmDialog.open()
            return
        }
        const text = resultText(row, result)
        if (dialog.visible) say(text, !result.ok || result.verified === false)
        else notice(text) // it was closed while this ran
    }
    function resultText(row, result) {
        const name = nameOf(row)
        if (result.ok) {
            switch (result.action) {
            case "putBack": return fill(qsTr("“%1” has its own name again."), [name])
            case "trash": return fill(qsTr("“%1” was moved to the %2."), [name, trashName])
            case "saveCopy": return fill(result.verified ? qsTr("The copy was saved as “%1”.")
                                                         : qsTr("A copy was saved as “%1”, but it couldn't be confirmed that it's complete. Look at it before you discard anything."), [result.path])
            case "dontShowAgain": return qsTr("This won't come up by itself again. It stays in this list.")
            default: return qsTr("It was discarded.")
            }
        }
        if (result.refused === "found") return fill(qsTr("Nothing was discarded, because a file that belongs to this is still there: %1"), [result.found[0]])
        if (result.refused === "away") return fill(qsTr("Nothing was discarded, because this place can't be checked right now: %1"), [result.found[0]])
        if (result.refused === "unreadable") return qsTr("Nothing was discarded, because part of the record can't be read.")
        switch (result.code) {
        case "changed": return fill(qsTr("“%1” has changed since it was listed, so nothing was done. Look at the list again."), [name])
        case "notTrashed": return fill(qsTr("“%1” couldn't be moved to the %2, so it stays where it is. Its drive may not have one."), [name, trashName])
        case "taken": return qsTr("A file already has that name. Choose another one.")
        case "name": return qsTr("Windows can't tell that name from another one. Choose another name.")
        case "folder": return qsTr("Glancelot keeps its own records in that folder. Choose another one.")
        case "gone": return qsTr("The kept copy is no longer there.")
        case "busy": return qsTr("Another window is looking at this, or it's in use. Try again in a moment.")
        case "unwritable": return qsTr("That place can't be written to. Check that its drive is connected and that you may write to it.")
        case "conflict": return result.action === "putBack" ? fill(qsTr("“%1” couldn't be put back, because another file has its name or it has changed."), [name])
                                                            : qsTr("That didn't work, because something has changed. Look at the list again.")
        case "damaged": return qsTr("That didn't work, because part of the record can't be read.")
        case "unavailable": return qsTr("The folder with Glancelot's settings can't be used. Check that its drive is connected and that you may write to it.")
        }
        return qsTr("That didn't work.")
    }
    function discardText() {
        if (!discarding) return ""
        const row = discarding.row
        if (discarding.unreadable) return qsTr("Part of this record can't be read. It may be all that says where a file was left. If you discard it, Glancelot can't help you find that file any more.")
        const parts = []
        if (row.copies === 0) parts.push(qsTr("Glancelot forgets this change. Your files stay as they are."))
        else if (row.copies === 1) parts.push(fill(qsTr("The kept copy of “%1” is deleted for good. It doesn't go to the %2."), [nameOf(row), trashName]))
        else parts.push(fill(qsTr("This change has %1 kept copies. All of them are deleted for good. They don't go to the %2."), [number(row.copies), trashName]))
        if (row.copies > 0 && row.state !== "done") parts.push(row.copies === 1 ? qsTr("It may be the last one, so save a copy first if you aren't sure.")
                                                                               : qsTr("They may be the last ones, so save a copy first if you aren't sure."))
        return parts.join(" ")
    }

    Connections {
        target: flow.service
        function onKeptChanged() { if (dialog.visible) flow.rebuild() }
        function onFinished(id, result) { if (id === flow.pending) flow.ended(result) }
    }
    Timer { interval: 400; running: dialog.visible && flow.busy && !flow.slow; onTriggered: flow.slow = true } // most answers come sooner

    component Caption: Label {
        textFormat: Text.PlainText
        color: Theme.muted
        font.pixelSize: Theme.textSmall
        wrapMode: Text.Wrap
        lineHeight: 1.4
        Layout.fillWidth: true
    }

    UiDialog {
        id: dialog
        objectName: "restartReportDialog"
        title: flow.found ? qsTr("Glancelot was interrupted") : qsTr("Files kept after an interruption")
        message: flow.introText()
        preferredWidth: 600
        initialFocus: closeButton // closing changes nothing
        body: list
        onOpened: flow.acknowledge()
        onClosed: {
            flow.found = null
            flow.full = false
            flow.statusText = ""
            list.currentIndex = -1
            flow.entries = []
            list.model = []
            if (!flow.modal) flow.flowClosed()
        }
        contentItem: ColumnLayout {
            spacing: Theme.gapMd
            Item {
                id: listArea
                implicitHeight: list.contentHeight
                visible: flow.entries.length > 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                ListView {
                    id: list
                    objectName: "restartList"
                    anchors.fill: parent
                    clip: true
                    focus: true
                    currentIndex: -1
                    property int toReveal: -1
                    onMovementStarted: toReveal = -1
                    keyNavigationEnabled: false // headings are passed over
                    highlightFollowsCurrentItem: false
                    boundsBehavior: Flickable.StopAtBounds
                    Accessible.role: Accessible.List
                    Accessible.name: dialog.title
                    readonly property real closedHeight: Math.max(Theme.rowHeight, Math.ceil(1.4 * (Theme.textBody + Theme.textSmall)) + Theme.gapXxs + 2 * Theme.gapSm)
                    ScrollBar.vertical: UiScrollBar {
                        parent: listArea
                        x: closeButton.mirrored ? -width - Theme.gapXs : listArea.width + Theme.gapXs
                        height: listArea.height
                        policy: list.contentHeight > list.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded // there is more to read
                    }
                    Keys.onPressed: event => {
                        const page = Math.max(1, Math.floor(list.height / list.closedHeight) - 1)
                        const step = ({ [Qt.Key_Up]: -1, [Qt.Key_Down]: 1, [Qt.Key_PageUp]: -page, [Qt.Key_PageDown]: page,
                                        [Qt.Key_Home]: -flow.entries.length, [Qt.Key_End]: flow.entries.length })[event.key]
                        event.accepted = step !== undefined
                        if (event.accepted) flow.move(step)
                    }
                    delegate: Item {
                        id: entry
                        required property var modelData
                        required property int index
                        readonly property bool isRow: modelData.kind === "row"
                        readonly property bool isHeading: modelData.kind === "heading"
                        readonly property bool open: isRow && ListView.isCurrentItem
                        readonly property bool padded: isRow || modelData.kind === "text"
                        objectName: "restartEntry"
                        width: ListView.view ? ListView.view.width : 0
                        height: isRow && !open ? list.closedHeight : content.implicitHeight + (padded ? 2 * Theme.gapSm : isHeading ? Theme.gapMd + Theme.gapXs : Theme.gapSm)
                        onHeightChanged: if (open) Qt.callLater(flow.reveal)
                        activeFocusOnTab: ListView.isCurrentItem && !isHeading
                        Accessible.role: isHeading ? Accessible.Heading : Accessible.ListItem
                        Accessible.name: isRow ? flow.rowSpeech(modelData.row) : [modelData.title || "", modelData.text].filter(part => part.length > 0).join(". ")
                        Accessible.focusable: !isHeading
                        Rectangle {
                            anchors.fill: parent
                            visible: entry.open || entry.activeFocus
                            radius: Theme.radiusControl
                            color: entry.open ? Theme.background : "transparent"
                            border.width: entry.activeFocus ? Theme.focusWidth : Theme.borderWidth
                            border.color: entry.activeFocus ? Theme.focusRing : Theme.border
                        }
                        MouseArea { // on the release, so that the press belongs to the time before the row opened
                            anchors.fill: parent
                            enabled: !entry.isHeading
                            onClicked: flow.choose(entry.index, true)
                        }
                        RowLayout {
                            id: content
                            x: entry.padded ? Theme.gapMd : 0
                            y: entry.padded ? Theme.gapSm : entry.isHeading ? Theme.gapMd : 0
                            width: parent.width - 2 * x
                            spacing: Theme.gapSm
                            UiIcon {
                                objectName: "restartEntryIcon"
                                visible: entry.isRow
                                // Qt's software renderer draws a shape that lies wholly outside of the list's clip, so an icon that has left the
                                // list isn't drawn. The two pixels are its empty border. By opacity, because the text keeps its place.
                                readonly property real yInList: entry.y + content.y + y - list.contentY
                                opacity: yInList + height > 2 && yInList < list.height - 2 ? 1 : 0
                                name: entry.isRow && (entry.modelData.row.type === "record" || entry.modelData.row.type === "unclear") ? "alert" : "file"
                                color: Theme.muted
                                Layout.alignment: Qt.AlignTop
                                Layout.topMargin: Theme.gapXxs
                            }
                            ColumnLayout {
                                spacing: Theme.gapXxs
                                Layout.fillWidth: true
                                Label {
                                    textFormat: Text.PlainText
                                    objectName: "restartEntryName"
                                    visible: text.length > 0
                                    text: entry.isRow ? flow.nameOf(entry.modelData.row) : entry.isHeading ? entry.modelData.text : entry.modelData.title || ""
                                    color: Theme.text
                                    font.pixelSize: entry.isHeading ? Theme.textSmall : Theme.textBody
                                    font.weight: entry.isHeading ? Font.DemiBold : Font.Medium
                                    elide: Text.ElideMiddle
                                    maximumLineCount: entry.open ? 3 : 1
                                    wrapMode: entry.open ? Text.WrapAtWordBoundaryOrAnywhere : Text.NoWrap
                                    Layout.fillWidth: true
                                    Accessible.ignored: true
                                }
                                Caption {
                                    objectName: "restartEntryText"
                                    visible: text.length > 0
                                    text: entry.isRow ? (entry.open ? flow.longText(entry.modelData.row) : flow.shortText(entry.modelData.row)) : entry.isHeading ? "" : entry.modelData.text
                                    color: entry.open || entry.modelData.kind === "note" ? Theme.text : Theme.muted
                                    wrapMode: entry.isRow && !entry.open ? Text.NoWrap : Text.Wrap
                                    elide: entry.isRow && !entry.open ? Text.ElideRight : Text.ElideNone
                                    Accessible.ignored: true
                                }
                                Caption {
                                    objectName: "restartEntryPath"
                                    visible: entry.open && entry.modelData.row.path.length > 0
                                    text: visible ? (entry.modelData.row.type === "unclear" ? qsTr("Temporary name: %1") : qsTr("Place: %1")).arg(entry.modelData.row.path) : ""
                                    Accessible.ignored: true
                                }
                                Caption {
                                    visible: entry.open && entry.modelData.row.original.length > 0
                                    text: visible ? qsTr("Original: %1").arg(entry.modelData.row.original) : ""
                                }
                                Flow {
                                    visible: entry.open && actions.count > 0
                                    spacing: Theme.gapSm
                                    Layout.fillWidth: true
                                    Layout.topMargin: Theme.gapXs
                                    Repeater {
                                        id: actions
                                        model: entry.open ? flow.actionsOf(entry.modelData) : []
                                        delegate: UiButton {
                                            id: button
                                            required property var modelData
                                            objectName: "restart-" + modelData.id
                                            variant: "outline"
                                            text: modelData.text
                                            width: Math.min(implicitWidth, parent ? parent.width : implicitWidth)
                                            ignoreKeyRepeat: true
                                            enabled: flow.pending === 0
                                            onActiveFocusChanged: if (activeFocus) flow.revealButton(button)
                                            Accessible.name: flow.fill(qsTr("%1: %2"), [modelData.text, flow.nameOf(entry.modelData.row)])
                                            onClicked: flow.run(modelData.id, entry.modelData.row)
                                            MouseArea { // as in the frame's footer: it takes a press that isn't meant for the button; keys don't pass here
                                                anchors.fill: parent
                                                z: 1
                                                onPressed: mouse => mouse.accepted = dialog.belongsToClickBefore()
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            RowLayout { // beside the list, so that it's in sight wherever the list is
                objectName: "restartStatus"
                readonly property string busyText: flow.checking ? qsTr("Checking what was kept…") : flow.slow ? qsTr("Waiting for an answer. You can close this window at any time.") : ""
                readonly property string shown: busyText.length > 0 ? busyText : flow.statusText
                visible: shown.length > 0
                spacing: Theme.gapSm
                Layout.fillWidth: true
                Layout.fillHeight: false
                UiIcon { name: parent.busyText.length > 0 ? "spinner" : flow.statusBad ? "alert" : "check"; color: Theme.text; Layout.alignment: Qt.AlignTop }
                Caption {
                    objectName: "restartStatusText"
                    text: parent.shown
                    color: Theme.text
                    maximumLineCount: 4
                    elide: Text.ElideRight
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
            }
        }
        actions: [
            UiButton {
                objectName: "restartCheckAgain"
                visible: flow.unusable
                enabled: !!flow.service && !flow.service.busy
                variant: "outline"
                text: qsTr("Check again")
                onClicked: flow.service.check()
            },
            UiButton {
                id: closeButton
                objectName: "restartClose"
                variant: "primary"
                text: qsTr("Close")
                onClicked: dialog.close()
            }
        ]
    }

    UiDialog {
        id: confirmDialog
        objectName: "restartDiscardDialog"
        title: flow.discarding && flow.discarding.unreadable ? qsTr("Discard it although it can't be read?") : qsTr("Discard this for good?")
        message: flow.discardText()
        preferredWidth: 440
        initialFocus: keepButton
        onClosed: { flow.discarding = null; if (dialog.visible) Qt.callLater(flow.focusCurrent); else flow.flowClosed() }
        contentItem: UiDialog.Body {
            Caption { objectName: "restartDiscardText"; text: confirmDialog.message; color: Theme.text; font.pixelSize: Theme.textBody }
        }
        actions: [
            UiButton {
                id: keepButton
                objectName: "restartDiscardCancel"
                variant: "outline"
                text: qsTr("Cancel")
                onClicked: confirmDialog.close()
            },
            UiButton {
                objectName: "restartDiscardConfirm"
                variant: "danger"
                text: qsTr("Discard")
                Layout.maximumWidth: implicitWidth
                onClicked: {
                    const asked = flow.discarding
                    confirmDialog.close()
                    if (asked && flow.service && flow.pending === 0) flow.begin(asked.row, flow.service.discard(asked.row.operation, asked.unreadable))
                }
            }
        ]
    }
    FileDialog {
        id: saveDialog
        title: qsTr("Save a copy")
        fileMode: FileDialog.SaveFile
        options: FileDialog.DontConfirmOverwrite // an existing file is never replaced, so there is nothing to confirm
        onAccepted: flow.saveTo(selectedFile)
        onRejected: { flow.saving = null; Qt.callLater(flow.focusCurrent) }
    }
    function saveTo(url) {
        const row = saving
        saving = null
        Qt.callLater(focusCurrent)
        if (row && service && pending === 0) begin(row, service.saveCopy(row.operation, row.index, url))
    }
}
