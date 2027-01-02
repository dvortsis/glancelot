import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Glancelot

// B2-SLIM-B: what an interruption left behind, and what can be done about it. Everything comes from src/app/restart_report.hpp, which
// describes the rows; this file only shows them and asks. It lists what is still kept, not what was done, and promises no undo.
//
// It opens when the person asks for it: with the command ("command"), or with "Show" in the notice that says what the start-up check found
// ("interrupted"). That notice stays until it is closed. When nothing is kept or unclear, a short one is enough. The window opens by itself
// only when a change couldn't be recorded because the journal is full ("full", once per session), as soon as nothing else is going on.
//
// One list has everything, files that may be about a loss first. It can have 10,000 rows, so a row has a fixed height, and only the
// current one opens and has buttons. The arrow keys go through the list, Tab goes to the buttons of the current row.
Item {
    id: flow
    property var host
    property string trashName
    readonly property var service: viewer.restartReport
    readonly property bool modal: dialog.visible || confirmDialog.visible || moveAllDialog.visible || saveDialog.visible
    signal notice(string text, string kind, bool keep)
    signal offer(var what)              // a notice that stays, with a button; for DeleteFlow.offerNotice
    signal withdraw(string id)          // and it goes, because the window has it now
    signal flowClosed()

    property var found: null            // the report of the start-up check, while it is shown
    property bool announcing: false     // nobody has seen it yet
    property bool full: false
    property bool fullSaid: false
    property bool stuck: false          // and all that is in it waits for a drive
    property bool waiting: false        // the window is to open as soon as nothing else is going on
    property bool telling: false        // `found` is to be said as soon as somebody can see it
    property bool offered: false        // the notice about it is there
    property real showingRatings: 0     // as `showing`, for the notice about photos without their ratings
    property string ratingsName: ""
    readonly property bool calm: !!host && host.visible && host.visibility !== Window.Minimized && !host.modalOpen && !host.slideshowOn && !host.closingWorkspace
    readonly property bool inMenu: { // a menu has the keyboard while it is open
        for (let at = host ? host.activeFocusItem : null; at; at = at.parent) if (at === flow.Overlay.overlay) return true
        return false
    }
    readonly property bool free: calm && !host.editingText && !inMenu
    readonly property bool inSight: dialog.opened && !!host && host.visible && host.visibility !== Window.Minimized
    onCalmChanged: Qt.callLater(tell)
    onFreeChanged: Qt.callLater(showWaiting) // after the dialog that has just closed has given the focus back
    onInSightChanged: acknowledge()

    property var entries: []            // what the list shows: {kind: "note" | "heading" | "text" | "group" | "row", key, ...}
    property real pending: 0            // the action that hasn't answered yet; 0 for none
    property var pendingRow: null
    property real showing: 0            // the newest request for the file manager, while its answer would be news
    property string showingName: ""
    property string statusText: ""
    property bool statusBad: false
    readonly property bool busy: !!service && service.busy
    property bool slow: false           // it has been busy for a moment
    onBusyChanged: if (!busy) slow = false
    readonly property bool checking: !!service && service.state === "unchecked" && service.busy
    readonly property bool unusable: !!service && service.state === "unavailable"
    property var discarding: null       // {row, unreadable}
    property var saving: null
    property var asking: null           // {folder, marks}: what the question about many files is about
    property var movingAll: null        // the same, while it runs
    property var stays: ({})            // by mark: what the last "Move all" said of a file that it left
    readonly property bool movingShown: movingAll !== null && slow && !!service

    function request(why, report) {
        if (!service) return
        if (report) { found = report; announcing = true; telling = true }
        if (why === "full") {
            if (fullSaid) return
            fullSaid = true
            full = true
        }
        if (dialog.visible) { rebuild(); acknowledge() }
        else if (why === "command") show()
        else if (why === "interrupted") tell()
        else { waiting = true; showWaiting() }
    }
    // Says what the check found, without taking the keyboard.
    function tell() {
        if (!telling || !calm || !service) return
        telling = false
        const keeps = found.kept + found.unclear > 0
        offered = keeps
        const parted = apartRows()
        if (parted.length > 0) { // it stays until it is closed: only this says where the ratings are
            const name = displayNames.of(parted[0].ratings[0]), path = parted[0].path
            offer({ id: "apart", text: keeps ? apartText(found.operations) : settledText() + " " + apartText(found.operations), kind: "warning",
                    button: qsTr("Show"), spokenButton: fill(qsTr("Show “%1” in its folder"), [name]),
                    chosen: () => { ratingsName = name; showingRatings = service.showInFolder(path) },
                    closed: () => { if (offered) return; seen(); if (!dialog.visible) found = null } })
        }
        if (keeps) {
            offer({ id: "interrupted", text: keptText(), kind: "warning", button: qsTr("Show"), spokenButton: qsTr("Show files kept after an interruption"),
                    chosen: () => show(), closed: () => { offered = false; seen(); found = null } })
        } else if (parted.length === 0) {
            const open = found.operations.some(o => o.failed + o.notStarted + o.unknown > 0)
            notice(settledText(), open ? "warning" : "info", false)
            seen()
            found = null
        }
    }
    function keptText() {
        const files = found.kept, changes = found.unclear
        if (changes === 0 && files === 1) return qsTr("An interruption left something that needs a look.")
        if (files === 0) return changes === 1 ? qsTr("An interruption left a change with an unclear result.") : qsTr("An interruption left %1 changes with an unclear result.").arg(number(changes))
        return qsTr("An interruption left %1 things that need a look.").arg(number(files + changes))
    }
    // How much wasn't done isn't known: a folder counts with everything in it, and is done as one item.
    function roughly(o) { return o.withFolders && o.done > 0 && o.notStarted > 0 }
    function settledText() {
        const parts = [], restored = found.restored.length + found.restoredNotListed
        let done = 0, open = 0, unknown = 0
        for (const o of found.operations) { done += o.done; open += o.failed + o.notStarted; unknown += o.unknown }
        if (found.operationsNotListed > 0) parts.push(qsTr("Several changes to your files were cut short."))
        else if (unknown > 0) parts.push(qsTr("A change to your files was cut short."))
        else if (found.operations.length > 0 && found.operations.every(o => o.kind === "rename" && o.apart)) parts.push(qsTr("A change to your files was cut short.")) // the names say it better than numbers
        else if (found.operations.some(roughly)) parts.push(qsTr("A change to your files was cut short. Done: %1. Some of it may not have been done.").arg(number(done)))
        else if (open > 0) parts.push(fill(qsTr("A change to your files was cut short. Done: %1. Not done: %2."), [number(done), number(open)]))
        else if (found.operations.length > 0) parts.push(qsTr("A change to your files was cut short, but everything was done."))
        if (restored === 1 && found.restored.length === 1) parts.push(fill(qsTr("“%1” has its own name again after an interruption."), [displayNames.of(found.restored[0].name)]))
        else if (restored > 0) parts.push(qsTr("Files that have their own names again after an interruption: %1.").arg(number(restored)))
        return parts.join(" ")
    }
    function apartRows() { return found.operations.reduce((all, o) => all.concat(Array.from(o.apart || [])), []) }
    // A photo and its ratings that are no longer together: both names, and where each is.
    function apartText(operations) {
        const texts = []
        let more = 0
        for (const o of operations) for (const row of Array.from(o.apart || [])) {
            if (texts.length > 0) { ++more; continue }
            const ratings = Array.from(row.ratings).map(name => displayNames.of(name)).join("”, “")
            texts.push(o.kind === "rename" ? fill(qsTr("“%1” has its new name, but its ratings are still in “%2”. Both are in %3."), [displayNames.of(row.photo), ratings, displayNames.of(row.folder)])
                                           : fill(qsTr("“%1” was moved to %2, but its ratings are still in “%3”, in %4."), [displayNames.of(row.photo), displayNames.of(row.photoFolder), ratings, displayNames.of(row.folder)]))
        }
        for (const o of operations) more += o.apartNotListed || 0
        if (more > 0) texts.push(more === 1 ? qsTr("The same happened to 1 more photo.") : qsTr("The same happened to %1 more photos.").arg(number(more)))
        return texts.join(" ")
    }
    function showWaiting() { if (waiting && free) show() }
    function show() {
        waiting = false
        if (pending === 0) statusText = ""
        lookAgain()
        rebuild()
        dialog.open()
        if (offered) { offered = false; withdraw("interrupted") } // after the window has the keyboard
    }
    // Without a check yet, as in safe mode, this is the person asking for it.
    function lookAgain() { if (service.state === "ready" || service.state === "partly") service.refresh(); else service.check() }
    // Only what was really in front of somebody counts as said: the open window, or the notice that they closed themselves. A notice that is
    // still there when the app closes comes again at the next start.
    function acknowledge() { if (inSight) seen() }
    function seen() {
        telling = false
        if (!announcing || !service) return
        announcing = false
        service.announcementShown()
    }

    // ---- What the list says ----
    function fill(pattern, values) { return host ? host.fillText(pattern, values) : pattern }
    function number(n) { return Number(n).toLocaleString(Qt.locale(), "f", 0) }
    function nameOf(row) { return row.name.length > 0 ? displayNames.of(row.name) : row.type === "record" || row.type === "unclear" ? qsTr("A change without a file name") : qsTr("A file without a name") }
    function leaf(path) { return host ? host.leafName(path) : path }
    // One line for a closed row, and all of it for the open one.
    function shortText(row) {
        switch (row.type) {
        case "file": return row.folder ? (stays[row.mark] ? qsTr("An earlier version that wasn't moved") : qsTr("An earlier version")) : ({ free: qsTr("Its own name is free"), occupied: qsTr("Another file has its name"), changed: qsTr("It may be another file"),
                               damaged: qsTr("Its record is damaged") })[row.state] || qsTr("Not checked yet")
        case "partial": return qsTr("An unfinished copy")
        case "copy": return row.state === "done" ? qsTr("An earlier version") : qsTr("May be the last copy")
        case "record": return ({ damaged: qsTr("The record is damaged"), away: qsTr("Its place can't be checked right now") })[row.state] || qsTr("In use right now")
        }
        return row.state === "later" ? qsTr("Not checked yet") : qsTr("The result isn't known")
    }
    function longText(row) {
        const hidden = Qt.platform.os !== "windows" && leaf(row.path).startsWith(".") ? " " + qsTr("Its name starts with a dot, so your file manager may hide it.") : ""
        switch (row.type) {
        case "file": return row.folder ? qsTr("This is an earlier version of a file with photo details. The current file is in its place.") + (stays[row.mark] ? " " + stayText(stays[row.mark]) : "")
                          : ({ free: qsTr("It was left under another name. Its own name is free, so it can be put back."),
                               occupied: qsTr("It was left under another name, and another file has its own name now."),
                               changed: qsTr("The file at this place isn't the one that was recorded, or it has been changed since. Look at it first."),
                               damaged: qsTr("It was left under another name. Part of its record can't be read, so Glancelot can't put it back. You can rename it yourself.") })[row.state]
                             || qsTr("It was left under another name. The next check looks at it.")
        case "partial": return qsTr("This copy didn't get its own name. It may be incomplete, and it may be all that is left of the file. Open the folder and look at it first.") + hidden
        case "copy": return row.state === "done" ? qsTr("This is what the file held before a change that went through.")
                                                 : qsTr("This is what the file held before a change with an unclear result. It may be the last copy.")
        case "record": return ({ damaged: qsTr("Part of this record can't be read. It may be about a file that was left under another name."),
                                 away: row.otherDrive ? qsTr("This place can't be checked, because another drive is there now, or the drive has another number since it was connected again. The drive has to be back as it was.")
                                                      : qsTr("This place can't be checked right now, so it isn't known what is there.") })[row.state]
                               || qsTr("Another window is looking at this, or it's in use.")
        }
        return row.state === "later" ? qsTr("It couldn't be checked yet whether this change went through.")
                                     : qsTr("It isn't known whether this change went through, and nothing of it is found now. The file may have moved with its folder.")
    }
    // Why a file wasn't moved with the others. It doesn't name the file, because many can have the same reason.
    function stayText(stay) {
        if (stay.code === "stays") return ({
            driveError: qsTr("The drive reported an error for this folder. Check the drive, then start Glancelot again."),
            noSidecar: qsTr("The current file can't be read in full, so this earlier version may still be needed."),
            otherContent: qsTr("It isn't certain that this is the version that was recorded, so look at it first.") })[stay.reason] || qsTr("That didn't work.")
        switch (stay.code) {
        case "changed": return qsTr("It has changed since it was listed.")
        case "noTrash": return fill(qsTr("The %1 didn't take the first files, so the others weren't tried. The drive may not have one. Try again, or move a file by itself."), [trashName])
        case "notTrashed": return fill(({
            pathTooLong: qsTr("Its path is too long for the %1."),
            link: qsTr("Its folder can't be read, or is reached through a link."),
            unsupportedPath: qsTr("A name in its path ends in a dot or a space."),
            notChecked: qsTr("It couldn't be checked.") })[stay.reason]
            || (stay.noneMoved ? qsTr("The %1 didn't take it. The drive may not have one. Try again, or move it by itself.") : qsTr("The %1 didn't take it. Try again, or move it by itself.")), [trashName])
        }
        return resultText({ name: "", type: "file" }, { ok: false, action: "trashAll", code: stay.code })
    }
    // What the entry above the files of a folder says: the folder, and why some can't go or stayed.
    function groupTitle(group) {
        const name = displayNames.of(leaf(group.folder) || group.folder)
        return group.rows.length === 1 ? fill(qsTr("1 earlier version in “%1”"), [name]) : fill(qsTr("%1 earlier versions in “%2”"), [number(group.rows.length), name])
    }
    function groupText(group) {
        const lines = [displayNames.of(group.folder)], reasons = new Map()
        if (group.blocked) return lines.concat(qsTr("The drive reported an error for this folder, so its files can't be moved together. Check the drive, then start Glancelot again.")).join("\n")
        for (const row of group.rows) if (stays[row.mark]) {
            const text = stayText(stays[row.mark])
            reasons.set(text, (reasons.get(text) || 0) + 1)
        }
        for (const [text, count] of reasons) lines.push(fill(qsTr("Not moved: %1. %2"), [number(count), text]))
        return lines.join("\n")
    }
    function rowSpeech(row) { return [nameOf(row), longText(row), displayNames.of(row.path)].filter(part => part.length > 0).join(". ") }
    function kindText(kind) {
        return ({ trash: qsTr("Moving to the %1").arg(trashName), copy: qsTr("Copying"), move: qsTr("Moving"), rename: qsTr("Renaming"),
                  folder: qsTr("Creating a folder"), sidecar: qsTr("Saving photo details") })[kind] || qsTr("A change to files")
    }
    function operationLines(o) {
        const counts = []
        if (o.done > 0) counts.push(qsTr("%1 done").arg(number(o.done)))
        if (o.failed > 0) counts.push(qsTr("%1 failed").arg(number(o.failed)))
        if (o.notStarted > 0 && !roughly(o)) counts.push(qsTr("%1 not started").arg(number(o.notStarted)))
        if (o.unknown > 0) counts.push(qsTr("%1 unknown").arg(number(o.unknown)))
        const lines = o.folder.length > 0 ? [displayNames.of(o.folder)] : []
        lines.push(o.done > 0 && counts.length === 1 && !roughly(o) ? qsTr("Everything was done. Only the end wasn't recorded.") : qsTr("Interrupted: %1").arg(counts.join(", ")))
        if (roughly(o)) lines.push(qsTr("Some of it may not have been done."))
        if (o.apart) lines.push(apartText([o]))
        if (o.unreachable > 0) lines.push(qsTr("Can't be checked right now: %1").arg(number(o.unreachable)))
        const names = Array.from(o.unknownPaths).slice(0, 5).map(path => displayNames.of(path))
        if (names.length > 0) lines.push(qsTr("Unknown:") + "\n" + names.join("\n"))
        if (o.unknown > names.length && names.length > 0) lines.push(qsTr("and %1 more").arg(number(o.unknown - names.length)))
        return lines.join("\n")
    }
    function introText() {
        if (full && service && service.state === "ready" && service.empty)
            return qsTr("A change couldn't be recorded, because Glancelot's list of interrupted changes was full. There is room again now.")
        if (full) return qsTr("A change couldn't be recorded, because Glancelot's list of interrupted changes is full.") + " "
                         + (stuck ? qsTr("All of these are about places that can't be checked right now. Connecting their drives may make room.") : qsTr("Deal with some of these to make room."))
        if (found) return qsTr("A change to your files was cut short. This is what Glancelot found.") + " "
                          + qsTr("You can open this list again with the command “Show files kept after an interruption”.")
        return ""
    }

    function rebuild() {
        if (!service) return
        // Copies, because a list read from C++ can follow its property, and an action must stay with the row that it was meant for.
        const copied = rows => Array.from(rows, row => Object.assign({}, row))
        const kept = copied(service.kept), unclear = copied(service.unclear), all = []
        // Discard takes a whole record. It isn't offered while the record is the way to a file, or can't be looked at.
        // Nor while it isn't known how many copies would go with it, or while another row of it waits for the next check.
        const needed = ({}), later = ({})
        for (const row of unclear) if (row.state === "later") later[row.operation] = true
        for (const row of kept) if (row.type === "file" || row.type === "partial" || (row.type === "record" && row.state !== "damaged")) needed[row.operation] = true
        const add = row => all.push({ kind: "row", key: [row.operation, row.type, row.index, row.path].join("|"), row: row,
            discard: !needed[row.operation] && !later[row.operation] && row.copies >= 0 && (row.type === "copy" || (row.type === "record" && row.state === "damaged") || row.type === "unclear") })
        const heading = text => all.push({ kind: "heading", key: "h" + text, text: text })
        const note = text => all.push({ kind: "note", key: "n" + text, text: text })

        stuck = kept.length + unclear.length > 0 && kept.every(row => row.type === "record" && row.state === "away") && unclear.every(row => row.state === "later")
        if (introText().length > 0) note(introText())
        if (service.state === "partly") note(qsTr("Something couldn't be read just now, so this list may not have everything. Glancelot looks again by itself."))
        if (unusable) note(qsTr("The list can't be read, because the folder with Glancelot's settings can't be used. Check that its drive is connected and that you may write to it."))
        const files = kept.filter(row => !row.folder && (row.type !== "copy" || row.state !== "done")), groups = new Map()
        for (const row of kept) if (row.folder) {
            if (!groups.has(row.folder)) groups.set(row.folder, [])
            groups.get(row.folder).push(row)
        }
        const versions = kept.filter(row => row.type === "copy" && row.state === "done")
        if (files.length > 0) heading(qsTr("Files to look at"))
        files.forEach(add)
        if (service.filesNotListed > 0) note(qsTr("Not listed here, because there are too many: %1 more. They show up as you deal with these.").arg(number(service.filesNotListed)))
        if (found && found.restored.length > 0) {
            heading(qsTr("These have their own names again"))
            found.restored.forEach((file, i) => all.push({ kind: "text", key: "r" + i, title: displayNames.of(file.name), text: displayNames.of(file.path) }))
            if (found.restoredNotListed > 0) note(qsTr("and %1 more").arg(number(found.restoredNotListed)))
        } else if (found && found.restoredNotListed > 0) note(qsTr("Files that have their own names again after an interruption: %1.").arg(number(found.restoredNotListed)))
        if (found && found.operations.length > 0) {
            heading(qsTr("Interrupted changes"))
            found.operations.forEach((o, i) => all.push({ kind: "text", key: "o" + i, title: kindText(o.kind), text: operationLines(o) }))
            if (found.operationsNotListed > 0) note(qsTr("and %1 more").arg(number(found.operationsNotListed)))
        }
        if (unclear.length > 0) heading(qsTr("Changes with an unclear result"))
        unclear.forEach(add)
        if (groups.size > 0) heading(qsTr("Earlier photo details"))
        for (const [folder, rows] of groups) {
            all.push({ kind: "group", key: "g" + folder, folder: folder, rows: rows, blocked: rows.some(row => row.driveError) })
            rows.forEach(add)
        }
        if (versions.length > 0) heading(qsTr("Earlier versions"))
        versions.forEach(add)
        if (service.versionsNotListed > 0) note(qsTr("Earlier versions that aren't listed here: %1").arg(number(service.versionsNotListed)))
        if (service.state === "ready" && service.empty && !found) note(qsTr("There are no kept files."))
        put(all)
    }
    // Shows the new list at the same place, and from its beginning until the person has moved in it. The focus goes to the row, never to a button of the row that took the place of the last one.
    function put(all) {
        const last = entries[list.currentIndex], at = Math.max(0, list.currentIndex), top = list.contentY - list.originY
        const lost = dialog.opened && !dialog.activeFocus && !confirmDialog.visible && !moveAllDialog.visible && !saveDialog.visible
        // The same list keeps its items, and with them the focus and a press that is on its way.
        if (all.length === entries.length && all.every((entry, i) => same(entry, entries[i]))) {
            if (lost) focusCurrent()
            return
        }
        const focus = list.activeFocus || lost
        if (!last) list.untouched = true
        const atStart = list.untouched && top < 1
        let next = last ? all.findIndex(entry => entry.key === last.key) : -1
        const moved = next < 0
        if (moved) { next = nearest(all, last ? at : 0); dialog.noteNewButtons() }
        entries = all
        list.model = all
        list.forceLayout()
        if (atStart) { // by index: while the first entry isn't in sight, originY is only an estimate
            if (next !== list.currentIndex) dialog.noteNewButtons()
            list.currentIndex = next
            list.toReveal = -1
            list.positionViewAtBeginning()
        } else {
            list.contentY = list.originY + Math.max(0, Math.min(top, list.contentHeight - list.height))
            choose(next, false)
        }
        if (focus) focusCurrent()
    }
    // Whether two entries show the same. The rows of a group are entries of their own, so they aren't compared twice. That a row was seen
    // changes nothing but the actions of a record whose place is away, and it comes with the look after the window has opened.
    function same(a, b) {
        if (a.kind !== b.kind || a.key !== b.key || a.title !== b.title || a.text !== b.text || a.discard !== b.discard || a.blocked !== b.blocked) return false
        if (a.kind !== "row") return true
        const before = a.row, now = b.row, away = now.type === "record" && now.state === "away"
        for (const field in now) if (now[field] !== before[field] && (field !== "seen" || away)) return false
        return true
    }
    function reachable(entry) { return entry !== undefined && entry.kind !== "heading" }
    function nearest(all, at) {
        for (let i = at; i < all.length; ++i) if (reachable(all[i]) && (all[i].kind === "row" || all[i].kind === "group" || at > 0)) return i
        for (let i = Math.min(at, all.length - 1); i >= 0; --i) if (reachable(all[i])) return i
        return all.findIndex(reachable)
    }
    function choose(index, focus) {
        if (index !== list.currentIndex) dialog.noteNewButtons() // the click that chose a row can't also press one of its buttons
        list.currentIndex = index
        if (focus) list.untouched = false
        list.toReveal = index
        list.buttonToReveal = null
        reveal()
        if (focus) focusCurrent()
    }
    // Brings the current row into sight, with the headings above it when there is room. Its height is only final after the layout, so
    // this runs again then, and when the list gets another height, unless the person has scrolled meanwhile. A button that has the focus
    // comes before the beginning of its row.
    function reveal() {
        const index = list.toReveal, button = list.buttonToReveal
        if (index < 0) return
        if (button) {
            if (button.activeFocus) showButton(index, button)
            return
        }
        if (index !== list.currentIndex) return
        list.forceLayout()
        let first = index
        while (first > 0 && !reachable(entries[first - 1])) --first
        if (first === 1) first = 0
        if (first < index) list.positionViewAtIndex(first, ListView.Contain) // by index: after a long jump there is no item for it yet
        list.positionViewAtIndex(index, ListView.Contain)
    }
    function revealButton(index, button) {
        list.untouched = false
        list.toReveal = index
        list.buttonToReveal = button
        reveal()
    }
    function showButton(index, button) {
        list.forceLayout()
        list.positionViewAtIndex(index, ListView.Visible) // by index first: the place of a row far outside of the list is only an estimate
        const top = button.mapToItem(list.contentItem, 0, 0).y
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
        case "show":
            statusText = ""
            showingName = displayNames.of(leaf(row.path))
            showing = service.showInFolder(row.path) // not the viewer's: it says what went wrong behind this window
            break
        case "save":
            saving = row
            saveDialog.selectedFile = service.suggestedCopy(row.original, qsTr("%1 (kept copy)"), qsTr("Kept copy"))
            saveDialog.open()
            break
        case "discard": ask(row, false); break
        }
    }
    // The question keeps the row that it is about, with the numbers that it names.
    function ask(row, unreadable) {
        discarding = { row: row, unreadable: unreadable }
        confirmDialog.open()
    }
    // The question keeps the files that it counts: what comes into the list later isn't moved.
    function askAll(group) {
        if (pending !== 0 || !service) return
        asking = { folder: group.folder, marks: group.rows.map(row => row.mark) }
        moveAllDialog.open()
    }
    function moveAll(asked) {
        begin(null, service.moveAllToTrash(asked.marks))
        if (pending === 0) return
        movingAll = asked
        stays = ({})
        statusCaption.Accessible.announce(fill(qsTr("Moving %1 files to the %2."), [number(asked.marks.length), trashName]))
    }
    function movedText(result) {
        // A file that another window moved meanwhile, or whose drive is away, has no row any more, so the list can't say why it wasn't moved.
        const gone = goneOf(result), listed = result.stayed.length - gone, left = listed + result.notTried
        if (left + gone === 0) return result.moved === 1 ? fill(qsTr("1 earlier version was moved to the %1."), [trashName]) : fill(qsTr("%1 earlier versions were moved to the %2."), [number(result.moved), trashName])
        const text = fill(result.notTried > 0 ? qsTr("Stopped. Moved to the %1: %2. Not moved: %3.") : left > 0 ? qsTr("Moved to the %1: %2. Not moved: %3. The list says why.")
                                                                                                                : qsTr("Moved to the %1: %2."), [trashName, number(result.moved), number(left)])
        return gone > 0 ? text + " " + fill(qsTr("No longer in the list: %1."), [number(gone)]) : text
    }
    function goneOf(result) {
        if (service.state === "partly") return 0 // the list leaves something out just now, and says so
        const listed = new Set(Array.from(service.kept).map(row => row.mark))
        return Array.from(result.stayed).filter(stay => !listed.has(stay.mark)).length
    }
    function stopMoving() { // the button can't be used after that
        focusCurrent()
        service.stopMoving()
        movingBar.Accessible.announce(qsTr("Stopping after this file…")) // the text beside it is ignored now
    }
    function rowNow(row) {
        const now = Array.from(service.kept).concat(Array.from(service.unclear)).find(each => each.operation === row.operation && each.type === row.type && each.index === row.index)
        return now ? Object.assign({}, now) : null
    }
    function begin(row, id) {
        showing = 0 // what comes now is newer
        if (id === 0) { say(qsTr("That can't be done right now."), true); return }
        if (list.activeFocus) focusCurrent() // before the buttons can't be used
        statusText = ""
        pendingRow = row
        pending = id
    }
    // It can come long after: the row may be gone by then, so the sentence names the file.
    function shown(opened) {
        showing = 0
        if (!opened) say(fill(qsTr("“%1” couldn't be shown. It may be gone, or its folder can't be opened."), [showingName]), true)
    }
    function say(text, bad) { statusText = text; statusBad = bad; statusCaption.Accessible.announce(text) }
    function ended(result) {
        const row = pendingRow, all = movingAll
        if (stopButton.activeFocus) focusCurrent() // it goes now
        pending = 0
        pendingRow = null
        movingAll = null
        if (all) {
            const left = ({})
            for (const stay of Array.from(result.stayed || [])) left[stay.mark] = Object.assign({ noneMoved: result.moved === 0 }, stay)
            stays = left
            const text = result.code === "unavailable" ? resultText(null, result) : movedText(result)
            if (dialog.visible) say(text, !result.ok)
            else notice(fill(qsTr("“%1”: %2"), [displayNames.of(leaf(all.folder) || all.folder), text]), result.ok ? "success" : "warning", !result.ok)
            return
        }
        if (result.action === "discard" && result.refused === "unreadable" && dialog.visible) {
            const now = rowNow(row) // the second question names what is true by now
            if (now && now.copies >= 0) ask(now, true)
            else say(fill(qsTr("“%1” has changed since it was listed, so nothing was done. Look at the list again."), [nameOf(row)]), true)
            return
        }
        const doubt = (result.ok && result.verified === false) || result.code === "unconfirmed", bad = !result.ok || doubt
        if (dialog.visible) say(resultText(row, result), bad)
        else notice(laterText(row, result), doubt ? "warning" : bad ? "alert" : "success", bad) // it was closed while this ran
    }
    // Without the window it has to say which file it is about, and what was asked for.
    function laterText(row, result) {
        const name = nameOf(row), text = resultText(row, result)
        if (result.ok) return result.action === "discard" ? fill(qsTr("What was kept of “%1” was discarded."), [name])
                            : result.action === "dontShowAgain" ? fill(qsTr("“%1” won't come up by itself while its place can't be checked."), [name]) : text
        if (result.code === "unconfirmed" || result.code === "notTrashed" || (result.code === "conflict" && result.action === "putBack")) return text // it says both
        if (result.refused) return fill(qsTr("“%1”: %2"), [name, text])
        const asked = ({ putBack: qsTr("“%1” wasn't put back. %2"), trash: qsTr("“%1” wasn't moved to the %3. %2"), saveCopy: qsTr("No copy of “%1” was saved. %2"),
                         discard: qsTr("“%1” wasn't discarded. %2") })[result.action] || qsTr("“%1” is still in the list. %2")
        return fill(asked, [name, text, trashName])
    }
    function resultText(row, result) {
        const name = row ? nameOf(row) : ""
        if (result.ok) {
            switch (result.action) {
            case "putBack": return fill(qsTr("“%1” has its own name again."), [name])
            case "trash": return fill(qsTr("“%1” was moved to the %2."), [name, trashName])
            case "saveCopy": return fill(result.verified ? qsTr("The copy was saved as “%1”.")
                                                         : qsTr("A copy was saved as “%1”, but it couldn't be confirmed that it's complete. Look at it before you discard anything."), [displayNames.of(result.path)])
            case "dontShowAgain": return qsTr("This won't come up by itself while its place can't be checked. It stays in this list.")
            default: return qsTr("It was discarded.")
            }
        }
        if (result.refused === "found") return fill(qsTr("Nothing was discarded, because a file that belongs to this is still there: %1"), [result.found[0]])
        if (result.refused === "away" && result.otherDrive) return fill(qsTr("Nothing was discarded, because another drive is at this place now, or the drive has another number: %1"), [result.found[0]])
        if (result.refused === "away") return fill(qsTr("Nothing was discarded, because this place can't be checked right now: %1"), [result.found[0]])
        if (result.refused === "unreadable") return qsTr("Nothing was discarded, because part of the record can't be read.")
        switch (result.code) {
        case "changed": return fill(qsTr("“%1” has changed since it was listed, so nothing was done. Look at the list again."), [name])
        case "unconfirmed": return fill(qsTr("“%1” has its own name again, but Glancelot couldn't finish this. It stays in the list, and Glancelot looks at it again when it next starts."), [name])
        case "notTrashed": return fill(({
            pathTooLong: qsTr("“%1” stays where it is, because its path is too long for the %2."),
            pathInsideTooLong: qsTr("“%1” stays where it is, because a path in it is too long for the %2. Shorten a folder name in it, then try again."),
            link: qsTr("“%1” stays where it is, because its folder can't be read, or is reached through a link."),
            unsupportedPath: qsTr("“%1” stays where it is, because a name in its path ends in a dot or a space."),
            notChecked: qsTr("“%1” stays where it is, because not all of it could be checked. If it's a folder, make sure you can open every folder in it, then try again.")
        })[result.reason] || qsTr("“%1” couldn't be moved to the %2, so it stays where it is. Its drive may not have one."), [name, trashName])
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
        const row = discarding.row, parts = []
        if (discarding.unreadable) parts.push(qsTr("Part of this record can't be read. It may be all that says where a file was left. If you discard it, Glancelot can't help you find that file any more."))
        if (row.copies === 1) parts.push(fill(qsTr("The kept copy of “%1” is deleted for good. It doesn't go to the %2."), [nameOf(row), trashName]))
        else if (row.copies > 1) parts.push(fill(qsTr("This change has %1 kept copies. All of them are deleted for good. They don't go to the %2."), [number(row.copies), trashName]))
        if (row.openCopies > 0) parts.push(row.copies === 1 ? qsTr("It may be the last one, so save a copy first if you aren't sure.")
                                           : row.openCopies === row.copies ? qsTr("They may be the last ones, so save a copy first if you aren't sure.")
                                                                           : qsTr("Some of them may be the last ones, so save a copy first if you aren't sure."))
        // The row says how many files of the change had a temporary name, and one of the names.
        const name = row.temporaries > 0 ? displayNames.of(leaf(row.temporary)) : ""
        if (row.temporaries === 1) parts.push(fill(qsTr("Glancelot forgets this change. If the file is still somewhere as “%1”, nothing will say any more which file it is, and Glancelot may remove an unfinished copy later."), [name]))
        else if (row.temporaries > 1) parts.push(fill(qsTr("Glancelot forgets this change. If files of this change are still somewhere under temporary names, such as “%1”, nothing will say any more which files they are, and Glancelot may remove unfinished copies later."), [name]))
        else if (row.temporaries < 0 && !discarding.unreadable) parts.push(qsTr("Glancelot forgets this change. If a file was left under another name, nothing will say any more where it is."))
        else if (row.copies === 0 && !discarding.unreadable) parts.push(qsTr("Glancelot forgets this change. Your files stay as they are."))
        return parts.join(" ")
    }

    Connections {
        target: flow.service
        function onKeptChanged() { if (dialog.visible) flow.rebuild() }
        function onFinished(id, result) { if (id === flow.pending) flow.ended(result) }
        function onShown(id, opened) {
            if (id === flow.showing) flow.shown(opened)
            else if (id === flow.showingRatings) {
                flow.showingRatings = 0
                if (!opened) flow.notice(flow.fill(qsTr("“%1” couldn't be shown. It may be gone, or its folder can't be opened."), [flow.ratingsName]), "warning", false)
            }
        }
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
    component PressGuard: MouseArea { // as in the frame's footer: it takes a press that isn't meant for the button; keys don't pass here
        property var frame              // the dialog; an inline component can't see it by its id
        anchors.fill: parent
        z: 1
        onPressed: mouse => mouse.accepted = frame.belongsToClickBefore()
    }

    UiDialog {
        id: dialog
        objectName: "restartReportDialog"
        title: flow.found ? qsTr("Glancelot was interrupted") : qsTr("Files kept after an interruption")
        message: flow.introText()
        preferredWidth: 600
        initialFocus: closeButton // closing changes nothing
        body: list
        onInitialFocusGiven: list.begun = true
        onOpened: flow.acknowledge()
        onClosed: {
            list.begun = false
            flow.showing = 0
            flow.found = null
            flow.telling = false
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
                    property Item buttonToReveal: null // of that entry
                    onHeightChanged: if (activeFocus) Qt.callLater(flow.reveal) // a result below the list takes some of it
                    property bool untouched: true // since the window opened
                    property bool begun: false // the window has given the first focus; what had it while it opened wasn't chosen by anybody
                    onMovementStarted: { toReveal = -1; untouched = false }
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
                        onPressedChanged: if (pressed) list.toReveal = -1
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
                        readonly property bool isGroup: modelData.kind === "group"
                        readonly property bool open: isRow && ListView.isCurrentItem
                        readonly property bool padded: isRow || isGroup || modelData.kind === "text"
                        objectName: "restartEntry"
                        width: ListView.view ? ListView.view.width : 0
                        height: isRow && !open ? list.closedHeight : content.implicitHeight + (padded ? 2 * Theme.gapSm : isHeading ? Theme.gapMd + Theme.gapXs : Theme.gapSm)
                        // Only what is above the entry to be shown, or that entry itself, can move it. The ones below are made anew when the list moves.
                        onHeightChanged: if (index <= list.toReveal && (open || list.activeFocus)) Qt.callLater(flow.reveal)
                        activeFocusOnTab: (ListView.isCurrentItem || activeFocus) && !isHeading // Qt doesn't take it from what has the focus, also not later
                        onActiveFocusChanged: if (activeFocus && list.begun) { list.untouched = false; list.toReveal = index; list.buttonToReveal = null; flow.reveal() }
                        Accessible.role: isHeading ? Accessible.Heading : Accessible.ListItem
                        Accessible.name: isRow ? flow.rowSpeech(modelData.row) : [title, text].filter(part => part.length > 0).join(". ")
                        readonly property string title: isGroup ? flow.groupTitle(modelData) : modelData.title || ""
                        readonly property string text: isGroup ? flow.groupText(modelData) : modelData.text || ""
                        Accessible.focusable: !isHeading
                        Rectangle {
                            anchors.fill: parent
                            visible: entry.open || (entry.isGroup && entry.ListView.isCurrentItem) || entry.activeFocus
                            radius: Theme.radiusControl
                            color: entry.open || entry.isGroup ? Theme.background : "transparent"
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
                                visible: entry.isRow || entry.isGroup
                                // Qt's software renderer draws a shape that lies wholly outside of the list's clip, so an icon that has left the
                                // list isn't drawn. The two pixels are its empty border. By opacity, because the text keeps its place.
                                readonly property real yInList: entry.y + content.y + y - list.contentY
                                opacity: yInList + height > 2 && yInList < list.height - 2 ? 1 : 0
                                name: entry.isGroup ? "folder" : entry.isRow && (entry.modelData.row.type === "record" || entry.modelData.row.type === "unclear") ? "alert" : "file"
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
                                    text: entry.isRow ? flow.nameOf(entry.modelData.row) : entry.isHeading ? entry.text : entry.title
                                    color: Theme.text
                                    font.pixelSize: entry.isHeading ? Theme.textSmall : Theme.textBody
                                    font.weight: entry.isHeading ? Font.DemiBold : Font.Medium
                                    elide: Text.ElideMiddle
                                    maximumLineCount: entry.open || entry.isGroup ? 3 : 1
                                    wrapMode: entry.open || entry.isGroup ? Text.WrapAtWordBoundaryOrAnywhere : Text.NoWrap
                                    Layout.fillWidth: true
                                    Accessible.ignored: true
                                }
                                Caption {
                                    objectName: "restartEntryText"
                                    visible: text.length > 0
                                    text: entry.isRow ? (entry.open ? flow.longText(entry.modelData.row) : flow.shortText(entry.modelData.row)) : entry.isHeading ? "" : entry.text
                                    color: entry.open || entry.modelData.kind === "note" ? Theme.text : Theme.muted
                                    wrapMode: entry.isRow && !entry.open ? Text.NoWrap : Text.Wrap
                                    elide: entry.isRow && !entry.open ? Text.ElideRight : Text.ElideNone
                                    Accessible.ignored: true
                                }
                                Caption {
                                    objectName: "restartEntryPath"
                                    visible: entry.open && entry.modelData.row.path.length > 0
                                    text: visible ? (entry.modelData.row.type === "unclear" ? qsTr("Temporary name: %1") : qsTr("Place: %1")).arg(displayNames.of(entry.modelData.row.path)) : ""
                                    Accessible.ignored: true
                                }
                                Caption {
                                    visible: entry.open && entry.modelData.row.original.length > 0
                                    text: visible ? qsTr("Original: %1").arg(entry.modelData.row.original) : ""
                                }
                                // In sight whatever entry is the current one. Tab gets here from its own entry, as to the buttons of a row.
                                UiButton {
                                    id: allButton
                                    objectName: "restartMoveAll"
                                    visible: entry.isGroup && entry.modelData.rows.length > 1
                                    enabled: flow.pending === 0 && !entry.modelData.blocked
                                    variant: "outline"
                                    iconName: "trash"
                                    text: qsTr("Move all to %1").arg(flow.trashName)
                                    activeFocusOnTab: entry.ListView.isCurrentItem || activeFocus
                                    ignoreKeyRepeat: true
                                    onActiveFocusChanged: if (activeFocus) flow.revealButton(entry.index, allButton)
                                    Accessible.name: flow.fill(qsTr("%1: %2"), [text, entry.title])
                                    Layout.maximumWidth: implicitWidth
                                    Layout.fillWidth: true
                                    Layout.topMargin: Theme.gapXs
                                    onClicked: { flow.choose(entry.index, false); flow.askAll(entry.modelData) }
                                    PressGuard { frame: dialog }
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
                                            onActiveFocusChanged: if (activeFocus) flow.revealButton(entry.index, button)
                                            Accessible.name: flow.fill(qsTr("%1: %2"), [modelData.text, flow.nameOf(entry.modelData.row)])
                                            onClicked: flow.run(modelData.id, entry.modelData.row)
                                            PressGuard { frame: dialog }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            RowLayout { // beside the list, so that it's in sight wherever the list is
                id: statusRow
                objectName: "restartStatus"
                readonly property string busyText: flow.checking ? qsTr("Checking what was kept…")
                    : flow.movingShown ? (flow.service.movingStops ? qsTr("Stopping after this file…") : flow.fill(qsTr("Moving to the %1: %2 of %3"), [flow.trashName, flow.number(flow.service.movingDone), flow.number(flow.movingAll.marks.length)]))
                    : flow.slow ? qsTr("Waiting for an answer. You can close this window at any time.") : ""
                // In a small window with large text there is room for one line above the bar, or else none for the list. The bar's name says it all.
                readonly property bool brief: flow.movingShown && dialog.tight && Theme.textScale > 1
                readonly property string shown: brief ? (flow.service.movingStops ? qsTr("Stopping…") : flow.fill(qsTr("%1 of %2"), [flow.number(flow.service.movingDone), flow.number(movingBar.to)]))
                                                      : busyText.length > 0 ? busyText : flow.statusText
                visible: shown.length > 0
                spacing: Theme.gapSm
                Layout.fillWidth: true
                Layout.fillHeight: false
                UiIcon { name: parent.busyText.length > 0 ? "spinner" : flow.statusBad ? "alert" : "check"; color: Theme.text; Layout.alignment: Qt.AlignTop }
                ColumnLayout {
                    spacing: Theme.gapXs
                    Layout.fillWidth: true
                    Caption {
                        id: statusCaption
                        objectName: "restartStatusText"
                        text: statusRow.shown
                        color: Theme.text
                        font.features: { "tnum": 1 }
                        maximumLineCount: statusRow.brief ? 1 : 4
                        elide: Text.ElideRight
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                        Accessible.ignored: flow.movingShown // the bar says how far it is to whoever asks for it
                    }
                    ProgressBar {
                        id: movingBar
                        objectName: "restartProgress"
                        visible: flow.movingShown
                        from: 0; to: flow.movingAll ? flow.movingAll.marks.length : 1; value: flow.movingShown ? flow.service.movingDone : 0
                        Layout.fillWidth: true
                        Accessible.name: statusRow.busyText
                        background: Rectangle { implicitHeight: 6; radius: 3; color: Theme.hover }
                        contentItem: Item {
                            implicitHeight: 6
                            Rectangle { x: movingBar.mirrored ? parent.width - width : 0; width: movingBar.position * parent.width; height: parent.height; radius: 3; color: Theme.primary }
                        }
                    }
                }
                UiButton {
                    id: stopButton
                    objectName: "restartStop"
                    visible: flow.movingShown
                    enabled: !!flow.service && !flow.service.movingStops
                    variant: "outline"
                    text: qsTr("Cancel")
                    ignoreKeyRepeat: true
                    onVisibleChanged: dialog.noteNewButtons()
                    onClicked: flow.stopMoving()
                    PressGuard { frame: dialog }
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
                    if (asked && flow.service && flow.pending === 0) flow.begin(asked.row, flow.service.discard(asked.row.operation, asked.row.copies, asked.row.openCopies, asked.unreadable))
                }
            }
        ]
    }
    UiDialog {
        id: moveAllDialog
        objectName: "restartMoveAllDialog"
        title: flow.asking ? flow.fill(qsTr("Move %1 earlier versions to the %2?"), [flow.number(flow.asking.marks.length), flow.trashName]) : ""
        message: flow.asking ? flow.fill(qsTr("They are earlier versions of files with photo details, such as ratings, in this folder: %1"), [displayNames.of(flow.asking.folder)]) + "\n"
                               + qsTr("The current files and your photos stay as they are. Each file is checked first, and what isn't certain stays in the list.") : ""
        preferredWidth: 440
        initialFocus: leaveButton
        onClosed: { flow.asking = null; if (dialog.visible) Qt.callLater(flow.focusCurrent); else flow.flowClosed() }
        contentItem: UiDialog.Body {
            Caption { objectName: "restartMoveAllText"; text: moveAllDialog.message; color: Theme.text; font.pixelSize: Theme.textBody }
        }
        actions: [
            UiButton {
                id: leaveButton
                objectName: "restartMoveAllCancel"
                variant: "outline"
                text: qsTr("Cancel")
                onClicked: moveAllDialog.close()
            },
            UiButton {
                objectName: "restartMoveAllConfirm"
                variant: "danger"
                iconName: "trash"
                text: qsTr("Move to %1").arg(flow.trashName)
                Layout.maximumWidth: implicitWidth
                onClicked: {
                    const asked = flow.asking
                    moveAllDialog.close()
                    if (asked && flow.service && flow.pending === 0) flow.moveAll(asked)
                }
            }
        ]
    }
    FileDialog {
        id: saveDialog
        objectName: "restartSaveDialog"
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
