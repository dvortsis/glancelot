import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// DELETE-01: the confirmation, batch progress, success notice and failure results for moving items to the
// Trash/Recycle Bin. FileOperationService owns the work; this file presents one captured plan summary, so a selection
// or navigation change behind the dialog can never change what is confirmed. Cancel holds the initial focus and the
// destructive button ignores auto-repeated keys, so a held Enter or Delete cannot confirm.
Item {
    id: flow
    property var host
    readonly property string trashName: Qt.platform.os === "windows" ? qsTr("Recycle Bin") : qsTr("Trash")
    readonly property bool modal: confirmDialog.visible || resultsDialog.visible
    // The last batch left something other than what Stop left behind, and the user hasn't closed the list of it yet.
    readonly property bool needsAttention: (resultsDialog.visible || resultsWait) && failures.some(f => f.outcome !== "cancelled" || !!f.message)
    // "" | "planning" | "confirm" | "executing"
    property string phase: ""
    property real planId: 0
    property real executionId: 0
    property int requestedCount: 0
    property string requestFolder: ""
    property var summary: null
    // ASSET-GROUP: the same every time, with an explicit choice per operation that is never remembered. "sidecars": the selected files with
    // their own .xmp files, which the grid doesn't show, so that no ratings are left behind out of sight (SIDECARS). "file": without them.
    // "asset": with everything that belongs to them.
    property string scope: "sidecars"
    // As the first plan has it: whether nothing but .xmp files belongs to the selected ones, and whether any of these goes.
    property bool onlyRatings: false
    property bool takesRatings: false
    property bool replanning: false
    property var requestPaths: []
    property string requestOrigin: ""
    property var requestSeenFiles
    // C2B: the photos that a filter by marks showed. They are read again for each plan and once more when it is confirmed, so that a photo
    // whose mark has changed stays. `plannedPaths`: what the plan on screen was made for. `leftOut`: how many stay, as marksSettled() says.
    property string markFilter: ""
    property bool withStars: false
    property var plannedPaths: []
    property var leftOut: ({})
    property var starsLeft: ({}) // the last such answer without the photos that have stars: what the switch would add
    property int unclear: 0              // that no filter shows
    property int halves: 0               // that stay because of the other file of their pair
    property int settleId: 0
    property bool confirming: false
    property bool slowAgain: false       // and the last reading takes a moment, so the dialog says what it does
    onConfirmingChanged: if (!confirming) slowAgain = false
    Timer { interval: 400; running: flow.confirming; onTriggered: flow.slowAgain = true }
    property string changedText: ""
    readonly property string leftOutText: {
        const some = (n, one, many) => n === 0 || n === undefined ? [] : [n === 1 ? one : many.arg(Number(n).toLocaleString(Qt.locale(), "f", 0))]
        return some((leftOut.conflicting || 0) + (leftOut.unread || 0) + unclear, qsTr("1 photo stays, because its marks can't be read or contradict each other."),
                    qsTr("%1 photos stay, because their marks can't be read or contradict each other."))
            .concat(some(leftOut.unsaved, qsTr("1 photo stays, because its last mark wasn't saved."), qsTr("%1 photos stay, because their last marks weren't saved.")))
            .concat(some(leftOut.starsUnread, qsTr("1 photo stays, because Glancelot can't read whether it has stars."), qsTr("%1 photos stay, because Glancelot can't read whether they have stars.")))
            .concat(some(halves, qsTr("1 photo stays, because the other file of its pair doesn't match the filter."), qsTr("%1 photos stay, because the other files of their pairs don't match the filter.")))
            .concat(some(leftOut.others, qsTr("1 photo stays, because it doesn't match the filter any more."), qsTr("%1 photos stay, because they don't match the filter any more.")))
            .join(" ")
    }
    // The rejected photos: their .xmp files go with them, each only after its photo went.
    readonly property bool rejects: markFilter === "rejected"
    function isPhoto(name) { return !/\.(xmp|mov|mp4)$/i.test(name) } // of what goes: only photos are asked for there, and the rest belongs to them
    readonly property int photosGoing: going.photos
    readonly property int sidecarsGoing: going.sidecars
    readonly property string folderName: {
        const name = host && requestFolder.length > 0 ? displayNames.of(host.leafName(requestFolder) || requestFolder) : ""
        return name.length > 40 ? name.slice(0, 20) + "…" + name.slice(-19) : name
    }
    // And of those that go: photos of a format in which Glancelot doesn't look for the stars given in the camera.
    readonly property string notSearchedText: {
        const names = {}
        for (const path of leftOut.notSearched || []) names[path] = true
        const n = plannedPaths.filter(path => names[path]).length
        return n === 0 ? "" : n === 1 ? qsTr("For 1 photo, Glancelot doesn't know about stars given in the camera.")
            : qsTr("For %1 photos, Glancelot doesn't know about stars given in the camera.").arg(n.toLocaleString(Qt.locale(), "f", 0))
    }
    property int done: 0
    property int total: 0
    property bool stopping: false
    property bool held: false           // it was asked for and didn't start, so the notice says that nothing was moved
    property bool questionOpen: false   // the question about closing the window (TransferFlow), which no dialog covers
    property bool offerWaits: false     // for that question, or for another dialog
    property bool focusWaits: false     // for that question or those results: the open dialog gets the focus after them
    property bool resultsWait: false
    property bool otherResults: false   // the results of a paste are open (TransferFlow): one list after the other
    readonly property bool resultsOpen: resultsDialog.visible
    readonly property string resultsTitle: resultsDialog.title
    // What nobody has read yet, for that question.
    readonly property string waitingText: offerWaits ? qsTr("The last move to the %1 hasn't started yet.").arg(trashName) + " " + unrecordedText : ""
    onQuestionOpenChanged: if (!questionOpen) Qt.callLater(showWaiting)
    property int movedCount: 0
    property var failures: []
    property string noticeText: ""
    property real noticeBottom: Infinity // C2A: the top of what else is at the bottom of the photo
    property real noticeTop: 0 // B9: where what the panes say and the header of the grid end. Only a notice that can wait makes room for them
    // "info" (nothing happened, and why), "alert" (something went wrong), "warning" (it was done, with a word about it) or "success"
    property string noticeKind: "info"
    // A text that asks for something stays until it is closed. It gives way to a short one, and is there again afterwards.
    // Several wait for their turn, the oldest first, so that none goes unread.
    // [{text, kind}], and {spoken, group, names} for one that others of its kind join, or {offer} for one with a button of its own.
    // {canWait} is for one that is only good to know (B9): every other one goes before it, and it never covers what helps without a photo.
    property var keptNotices: []
    readonly property string keptNotice: keptNotices.length > 0 ? keptNotices[0].text : ""
    readonly property string keptKind: keptNotices.length > 0 ? keptNotices[0].kind : "info"
    readonly property var keptOffer: keptNotices.length > 0 && keptNotices[0].offer || null
    readonly property string shownNotice: noticeText.length > 0 ? noticeText : keptNotice
    readonly property string spokenNotice: noticeText.length > 0 || keptNotices.length === 0 ? noticeText : keptNotices[0].spoken || keptNotice
    readonly property string shownKind: noticeText.length > 0 ? noticeKind : keptKind
    property Item noticeFloor: null // while this is on screen, the notice is above it
    property var noticeClear: null // a place in the window, or null: where the notice would be in it, it is above it
    property bool ownTabOrder: false // the Both view has its own Tab order; elsewhere Tab and Shift+Tab follow the window's
    signal noticeLeft(bool forward) // the keyboard leaves the close button there
    // Folders where every requested item was on a read-only volume; the grid disables its action there.
    property var readOnlyFolders: ({})
    readonly property bool compactHeight: host ? host.height < 480 : false
    signal flowClosed()

    function folderKey(path) {
        let key = path.replace(/\\/g, "/").replace(/\/+$/, "")
        return Qt.platform.os === "windows" ? key.toLowerCase() : key
    }
    function isReadOnly(folder) { return folder.length > 0 && readOnlyFolders[folderKey(folder)] === true }
    function number(n) { return Number(n).toLocaleString(Qt.locale(), "f", 0) }
    function count(n, one, many) { return n === 1 ? one : many.arg(number(n)) }
    function countOfFiles(n) { return count(n, qsTr("1 file"), qsTr("%1 files")) }
    function countOfFolders(n) { return count(n, qsTr("1 folder"), qsTr("%1 folders")) }
    function both(parts) { return parts.length === 2 ? qsTr("%1 and %2").arg(parts[0]).arg(parts[1]) : parts.join("") }
    function scopeText(s) {
        if (!s) return ""
        const parts = []
        if (s.fileCount > 0) parts.push(countOfFiles(s.fileCount))
        if (s.folderCount > 0) parts.push(countOfFolders(s.folderCount))
        const text = both(parts)
        if (!(s.folderCount > 0)) return text
        const inner = []
        if (s.contentFiles > 0) inner.push(countOfFiles(s.contentFiles))
        if (s.contentFolders > 0) inner.push(countOfFolders(s.contentFolders))
        if (inner.length) return (s.contentCountComplete ? qsTr("%1 (containing %2)") : qsTr("%1 (containing at least %2)")).arg(text).arg(both(inner))
        return !s.contentCountComplete ? text : (s.folderCount === 1 ? qsTr("%1 (empty)") : qsTr("%1 (all empty)")).arg(text)
    }
    function rejectionText(reason, message, path) {
        const notShown = reason === "anotherFile" || reason === "anotherFolder" || reason === "changedSinceSeen"
        if (notShown && fileGrid.ticksBehind && fileGrid.standsForEarlier(path))
            return qsTr("It was replaced or changed after you selected it, so it stays in place. Check it, select it again, then try again.")
        const inside = message && message.length > 90 ? message.slice(0, 40) + "…" + message.slice(-49) : message
        return ({ missing: qsTr("It no longer exists."),
                  root: qsTr("Drives and other top-level locations can't be moved to the %1.").arg(trashName),
                  duplicate: qsTr("It's inside another item that's already included."),
                  listedTwice: qsTr("It's already in this list."),
                  anotherName: qsTr("It's another name of a file in this list, so it stays in place."),
                  inaccessible: qsTr("It can't be read, or it's reached through a link."),
                  readOnlyVolume: qsTr("It's on a read-only drive."),
                  unsupportedPath: qsTr("A name in its path ends in a dot or a space. Rename it with the app or system that made it, then try again."),
                  pathTooLong: qsTr("Its path is too long for the %1. Shorten the name of a folder above it, then try again.").arg(trashName),
                  pathInsideTooLong: host.fillText(qsTr("The path of “%1” in it is too long for the %2. Shorten a folder name in that path, then try again."), [displayNames.of(inside), trashName]),
                  notChecked: qsTr("Not everything in it could be checked, so it can't be moved. Make sure you can open every folder in it, then try again."),
                  anotherFile: qsTr("It's another file by now, so it stays in place. Check it, then try again."),
                  anotherFolder: qsTr("It's another folder by now, so it stays in place. Check it, then try again."),
                  changedSinceSeen: qsTr("It changed after it was shown here, so it stays in place. Check it, then try again."),
                  needed: qsTr("It stays in place, because “%1” may need it.").replace("%1", () => displayNames.of(message)),
                  folderUnread: qsTr("It stays in place, because its folder couldn't be read."),
                  special: qsTr("It's a device or system file.") })[reason] || qsTr("It can't be moved.")
    }
    function outcomeText(outcome, message) {
        if (outcome === "cancelled" && message) return message // it couldn't be recorded; Stop leaves no message
        return ({ missing: qsTr("It was already moved or deleted."),
                  changed: qsTr("It changed after you confirmed, so it was left in place."),
                  denied: qsTr("You don't have permission to move it."),
                  inUse: qsTr("It's open in another app. Close it and try again."),
                  trashUnavailable: qsTr("This drive has no %1 that can take it, so it was left in place. Nothing was deleted.").arg(trashName),
                  cancelled: qsTr("Not moved, because you stopped the operation.") })[outcome]
               || (message && message.length ? host.fillText(qsTr("It couldn't be moved: %1."), [message]) : qsTr("It couldn't be moved."))
    }
    readonly property var targets: summary ? summary.targets : []
    readonly property var rejected: summary ? summary.rejected : []
    // CLOUD-FILES: Windows gets a folder only after a look at everything in it, which takes a while in a large one.
    readonly property bool looksInside: Qt.platform.os === "windows" && targets.some(t => t.kind === "folder")
    // What goes, in one pass, because it can be 100,000 photos with their sidecars. `names` are the first ones to name, `named` is how
    // many there are. Companions are named in their own list below, each with its state, so they aren't named twice.
    readonly property var going: {
        const listed = {}, found = { photos: 0, sidecars: 0, alongside: 0, named: 0, names: [] }
        for (const row of (summary && summary.companions ? summary.companions : [])) if (row.included) listed[row.path] = true
        for (const target of targets) {
            if (target.alongside && !rejects) { ++found.alongside; continue } // nobody selected it, so it isn't an item of its own
            const photo = rejects && isPhoto(target.name)
            if (photo) ++found.photos
            else if (rejects && /\.xmp$/i.test(target.name)) ++found.sidecars
            if (listed[target.path] || (rejects && !photo)) continue
            if (++found.named <= 5) found.names.push(target)
        }
        return found
    }
    readonly property int items: targets.length - going.alongside
    readonly property string movedText: { // what goes, in numbers
        if (going.alongside > 0) return both([scopeText(Object.assign({}, summary, { fileCount: summary.fileCount - going.alongside })),
                                              count(going.alongside, qsTr("1 .xmp file"), qsTr("%1 .xmp files"))])
        if (!rejects || photosGoing + sidecarsGoing !== targets.length) return scopeText(summary)
        const photos = count(photosGoing, qsTr("1 photo"), qsTr("%1 photos"))
        return sidecarsGoing === 0 ? photos : both([photos, count(sidecarsGoing, qsTr("1 .xmp file"), qsTr("%1 .xmp files"))])
    }
    readonly property int shownNames: compactHeight ? 3 : 5
    // The lists below name each of them, but with many photos they are out of sight there.
    readonly property string stayingText: {
        const staying = phase === "confirm" && summary && summary.sidecarsStaying ? summary.sidecarsStaying : 0
        if (staying === 0 || ((summary.companions || []).length <= shownNames && rejected.length <= shownNames)) return ""
        return staying === 1 ? qsTr("1 .xmp file stays, because another file may need it.") : qsTr("%1 .xmp files stay, because other files may need them.").arg(staying.toLocaleString(Qt.locale(), "f", 0))
    }
    // Why the operation journal can't record this move, and what helps.
    readonly property string unrecordedText: phase === "confirm" && targets.length > 0 && summary.unrecorded ? summary.unrecordedText : ""
    readonly property string title: {
        if (phase === "executing") return qsTr("Moving to the %1…").arg(trashName)
        if (rejects && phase === "planning") return host.fillText(qsTr("Move the rejected photos in “%1” to the %2?"), [folderName, trashName])
        if (rejects && targets.length > 0)
            return host.fillText(photosGoing === 1 ? qsTr("Move %1 rejected photo in “%2” to the %3?") : qsTr("Move %1 rejected photos in “%2” to the %3?"),
                                 [photosGoing.toLocaleString(Qt.locale(), "f", 0), folderName, trashName])
        if (phase === "planning") return requestedCount === 1 ? qsTr("Move this item to the %1?").arg(trashName) : qsTr("Move %1 items to the %2?").arg(number(requestedCount)).arg(trashName)
        if (targets.length === 0) return qsTr("Nothing can be moved")
        if (items === 1) return (targets[0].kind === "folder" ? qsTr("Move this folder to the %1?") : qsTr("Move this file to the %1?")).arg(trashName)
        return qsTr("Move %1 items to the %2?").arg(number(items)).arg(trashName)
    }

    // Entry point for every origin (grid header, tree row menu, command). Nothing is touched until confirm.
    function request(paths, origin, folder) { requestSeen(paths, origin, folder, undefined) }
    // `seen`: the files that were shown under these paths (SeenFiles), from the pane the command came from. Every plan of this request
    // is compared with it, also a later one for another scope.
    function requestSeen(paths, origin, folder, seen) { begin(paths, origin, folder, seen, "") }
    function requestShown(paths, folder, seen, filter) { begin(paths, "grid", folder, seen, filter) }
    function begin(paths, origin, folder, seen, filter) {
        if (!paths || paths.length === 0) return
        if (fileOperations.busy) { showNotice(qsTr("Wait for the current move to the %1 to finish.").arg(trashName)); return }
        summary = null; stopping = false; held = false; offerWaits = false; done = 0; total = 0
        scope = "sidecars"; onlyRatings = false; takesRatings = false; replanning = false
        requestPaths = paths; requestOrigin = origin; requestSeenFiles = seen
        requestedCount = paths.length
        requestFolder = folder || ""
        phase = "planning"
        markFilter = filter; withStars = false; confirming = false; changedText = ""
        leftOut = ({}); starsLeft = ({}); halves = 0
        plan()
        confirmDialog.open()
    }
    // C2B: after the marks of these files have been written, or the plan would miss a sidecar that is on its way.
    function plan() {
        if (planId !== 0) fileOperations.cancel(planId)
        planId = 0
        unclear = markFilter.length ? viewer.culling.unclear : 0
        settleId = viewer.culling.settle(requestPaths, markFilter, withStars)
        if (settleId === 0) planFor(requestPaths)
    }
    function planFor(paths) {
        plannedPaths = paths
        if (paths.length > 0) { planId = fileOperations.planScoped(paths, requestOrigin, scope, requestSeenFiles); return }
        summary = { id: 0, targets: [], rejected: [], fileCount: 0, folderCount: 0, // the dialog says why
                    companions: halves > 0 && summary ? summary.companions : [] } // and offers the other choice still
        phase = "confirm"
        replanning = false
    }
    function setWithStars(on) {
        if (phase !== "confirm" || replanning || on === withStars) return
        withStars = on
        changedText = ""
        replanning = true
        plan()
    }
    Connections {
        target: viewer.culling
        function onMarksSettled(id, now) {
            if (id !== flow.settleId) return
            flow.settleId = 0
            if (flow.confirming) {
                flow.confirming = false
                // In asset scope some of the photos may have been taken out after that, so nothing more may go than was planned.
                const still = {}
                for (const path of now.paths) still[path] = true
                if (flow.plannedPaths.every(path => still[path])) { flow.replanning = false; flow.startPlan(); return }
                flow.changedText = qsTr("Some marks have changed meanwhile, so this is a new list.")
                confirmDialog.focusWithRing(secondary)
                flow.plan() // replanning stays on until it is there
                return
            }
            // What the last list said stood until now, and its switch kept the keyboard. It goes only when there is nothing to switch.
            const switching = deleteWithStars.activeFocus
            flow.halves = 0
            if (flow.markFilter.length) flow.leftOut = now
            if (flow.markFilter.length && !flow.withStars) flow.starsLeft = now
            if (switching && !deleteWithStars.visible) confirmDialog.focusWithRing(secondary)
            flow.planFor(now.paths)
        }
    }
    // A new immutable plan, which supersedes the one on screen. Move to the Trash waits for it, so what's confirmed is what's shown.
    function setScope(next) {
        if (phase !== "confirm" || next === scope) return
        scope = next
        changedText = ""
        replanning = true
        plan()
    }
    function confirmPlan() {
        if (phase !== "confirm" || replanning || targets.length === 0 || summary.id !== planId) return
        if (markFilter.length) {
            confirming = replanning = true
            settleId = viewer.culling.settle(requestPaths, markFilter, withStars)
            return
        }
        startPlan()
    }
    function startPlan() {
        const id = planId
        viewer.culling.reserve("delete", targets.map(target => target.path)) // no mark for what is on its way out
        if (!fileOperations.confirm(id)) { viewer.culling.reserve("delete", []); closeConfirm(); showNotice(qsTr("That list is out of date. Select the items again."), "alert"); return }
        executionId = id; planId = 0
        total = targets.length; done = 0
        if (items > 1 || looksInside) { phase = "executing"; confirmDialog.focusWithRing(secondary) } // Stop takes focus
        else { phase = ""; confirmDialog.close() }
    }
    function cancelOrStop() {
        if (phase === "executing") { stopRunning(); return }
        closeConfirm()
    }
    function stopRunning() { if (executionId !== 0) { stopping = true; fileOperations.cancel(executionId) } }
    function closeConfirm() { if (confirmDialog.visible) confirmDialog.close(); else discardPlan() }
    function discardPlan() {
        if (planId !== 0) fileOperations.cancel(planId)
        planId = 0
        settleId = 0
        confirming = false
        offerWaits = false
        if (phase !== "executing") phase = ""
    }
    // Nothing was moved, because it couldn't be recorded. The same plan is back, and now says so.
    function offerAgain(id, plan) {
        const stopped = stopping
        viewer.culling.reserve("delete", [])
        executionId = 0
        stopping = false
        replanning = false
        done = 0
        held = true
        summary = plan
        planId = id
        phase = stopped ? "" : "confirm"
        if (stopped) { discardPlan(); confirmDialog.close() }
        else if (confirmDialog.visible) { if (questionOpen || otherResults) focusWaits = true; else confirmDialog.focusWithRing(secondary) }
        else { offerWaits = true; Qt.callLater(showWaiting) } // after the question whether to stop has gone
    }
    function dropOffer() { if (offerWaits) discardPlan() } // the window closes, and nothing was agreed to
    function showWaiting() {
        if (questionOpen || otherResults) return
        if (focusWaits) { focusWaits = false; if (confirmDialog.visible) confirmDialog.focusWithRing(secondary) }
        if (resultsWait) { resultsWait = false; resultsDialog.open() }
        else if (offerWaits && !host.modalOpen) { offerWaits = false; confirmDialog.open() }
    }
    Connections {
        target: flow.host
        function onModalOpenChanged() { if (flow.offerWaits) Qt.callLater(flow.showWaiting) }
    }
    function showNotice(text, kind) {
        noticeKind = kind || "info"
        noticeText = text
        noticeTimer.restart()
        if (noticeKind === "alert" || noticeKind === "warning") noticeLabel.Accessible.announce(text)
    }
    // The ones that can wait go last, but never away from under the keyboard.
    function queued(list) {
        const first = noticeOffer.activeFocus || noticeClose.activeFocus ? 1 : 0
        const rest = list.slice(first)
        return list.slice(0, first).concat(rest.filter(n => !n.canWait), rest.filter(n => n.canWait))
    }
    // A second one doesn't take the place of the first, which nobody may have read. It is spoken now, and shown when that is closed.
    function keepNotice(text, kind) { keep(text, kind, false) }
    function keepWaitingNotice(text, kind) { keep(text, kind, true) } // its own name: C++ calls keepNotice with exactly two arguments
    function keep(text, kind, canWait) {
        if (!keptNotices.some(n => n.text === text)) keptNotices = queued(keptNotices.concat([{ text: text, kind: kind || "info", canWait: canWait }]))
        noticeLabel.Accessible.announce(text)
    }
    // One of several that differ only in a name, such as ten new folders. The next one joins the first, so that nobody closes ten of them.
    // `group`: { id, name, say(names, whole) }, where say() puts all of them into one text, for the screen or, with the whole names, for a
    // screen reader. `text` is about the new one only, and is what is spoken now. closed(names), if there is one, is for the person's closing.
    function joinNotice(text, kind, group) {
        const at = keptNotices.findIndex(n => n.group === group.id)
        const names = (at < 0 ? [] : keptNotices[at].names).concat([group.name])
        const one = { text: group.say(names, false), spoken: group.say(names, true), kind: kind, group: group.id, names: names, closed: group.closed }
        keptNotices = at < 0 ? queued(keptNotices.concat([one])) : keptNotices.map((n, i) => i === at ? one : n)
        noticeLabel.Accessible.announce(text)
    }
    // What a joined one says has changed without a new one. With nothing left to say, it goes.
    function restateNotice(group, say) {
        keptNotices = keptNotices.map(n => n.group === group ? Object.assign({}, n, { text: say(n.names, false), spoken: say(n.names, true) }) : n).filter(n => n.text.length > 0)
    }
    // One that leads somewhere. `offer`: { id, text, kind, button, spokenButton, chosen(), closed() }. closed() is only for the person's own
    // closing. There is one of each id. And `canWait`, see keptNotices.
    function offerNotice(offer) {
        withdrawNotice(offer.id)
        keptNotices = queued(keptNotices.concat([{ text: offer.text, kind: offer.kind, offer: offer, canWait: offer.canWait === true }]))
        noticeLabel.Accessible.announce(offer.text)
    }
    function withdrawNotice(id) { keptNotices = keptNotices.filter(n => !n.offer || n.offer.id !== id) }
    function closeNotice() { // the one on screen
        if (noticeText.length > 0) { noticeText = ""; noticeTimer.stop(); return }
        const offer = keptOffer, one = keptNotices[0]
        if (noticeOffer.activeFocus && keptNotices.length > 1) noticeClose.forceActiveFocus(Qt.TabFocusReason) // the next one may have no such button
        keptNotices = keptNotices.slice(1)
        if (keptNotice.length > 0) noticeLabel.Accessible.announce(spokenNotice)
        if (offer) offer.closed(); else if (one && one.closed) one.closed(one.names)
    }
    // The keys that press its buttons or close it do nothing else then, also where one is a shortcut, as Space is at a photo.
    function pressesNotice(event) {
        const keys = [Qt.Key_Escape, Qt.Key_Space, Qt.Key_Return, Qt.Key_Enter].concat(notice.overflows ? [Qt.Key_Up, Qt.Key_Down] : [])
        return keys.includes(event.key) && !(event.modifiers & ~Qt.KeypadModifier)
    }
    function scrollNotice(event, way) { event.accepted = notice.overflows; if (event.accepted) noticeScroller.scrollBy(way * 2 * Theme.textSmall) }
    function focusNotice(reason) {
        if (!notice.visible || !noticeClose.visible) return false
        const first = reason === Qt.BacktabFocusReason || !noticeOffer.visible ? noticeClose : noticeOffer
        first.forceActiveFocus(reason)
        return true
    }
    Connections {
        target: viewer
        function onViewCommand(id) {
            // qsTranslate: these notices stay in the catalog's Main context, where they are already translated.
            if (id === "delete-selection") {
                const blocked = flow.host.commandBlockedReason(id)
                if (blocked.length) { flow.showNotice(blocked); return }
                const target = flow.host.actionTarget()
                if (target.paths.length > 0) flow.requestSeen(target.paths, target.origin, target.folder, flow.host.actionSeen())
                else flow.showNotice(qsTranslate("Main", "Select items in the grid to move them to the %1.").arg(flow.trashName))
            }
            else if (id === "delete-current-file") {
                const item = flow.host.previewItem // what the preview shows, whichever pane has the keys
                if (item.length > 0) {
                    flow.requestSeen([item], "command", viewer.directory, flow.host.previewSeen())
                } else {
                    flow.showNotice(qsTranslate("Main", "No photo is currently open to move to the %1.").arg(flow.trashName))
                }
            }
            else if (id === "delete-current-folder") {
                const folder = viewer.directory.length > 0 ? viewer.directory : fileGrid.directory
                if (folder.length > 0) {
                    flow.request([folder], "command", "")
                } else {
                    flow.showNotice(qsTranslate("Main", "No folder is currently open to move to the %1.").arg(flow.trashName))
                }
            }
        }
    }

    Connections {
        target: fileOperations
        function onPlanReady(id, plan) {
            if (flow.executionId !== 0 && plan.replaces === flow.executionId) { flow.offerAgain(id, plan); return }
            if (id !== flow.planId) return
            if (flow.markFilter.length && flow.scope === "asset") { // C2B: a RAW file whose JPEG alone is rejected isn't taken with it
                const left = viewer.culling.withoutOtherHalves(flow.plannedPaths, plan.targets.map(target => target.path))
                if (left.length < flow.plannedPaths.length) {
                    flow.halves += flow.plannedPaths.length - left.length
                    fileOperations.cancel(id)
                    flow.planId = 0
                    flow.planFor(left)
                    return
                }
            }
            flow.summary = plan
            if (plan.scope === "sidecars" && !flow.rejects) {
                flow.onlyRatings = !plan.otherCompanions
                flow.takesRatings = flow.going.alongside > 0
            }
            flow.phase = "confirm"
            flow.replanning = false
            const rejected = plan.rejected
            if (plan.targets.length === 0 && rejected.length > 0 && rejected.every(r => r.reason === "readOnlyVolume") && flow.requestFolder.length) {
                const next = Object.assign({}, flow.readOnlyFolders); next[flow.folderKey(flow.requestFolder)] = true; flow.readOnlyFolders = next
            }
        }
        function onPlanFailed(id, message) {
            if (id !== flow.planId) return
            flow.planId = 0; flow.phase = ""
            confirmDialog.close()
            flow.showNotice(message, "alert")
        }
        function onProgress(id, done, total) { if (id === flow.executionId) { flow.done = done; flow.total = total } }
        function onFinished(id, results) {
            viewer.culling.reserve("delete", []) // there is one batch at a time
            if (id !== flow.executionId) return
            flow.executionId = 0
            const unread = flow.resultsWait || resultsDialog.visible // a list that nobody has closed yet: this one joins it
            let moved = unread ? flow.movedCount : 0
            const failed = unread ? flow.failures.slice() : []
            for (const r of results) { if (r.outcome !== "trashed") failed.push(r); else if (!r.alongside || flow.rejects) ++moved }
            flow.movedCount = moved
            flow.failures = failed
            flow.phase = ""
            if (confirmDialog.visible) confirmDialog.close()
            // A sidecar that stays because a file needs it is no failure. If there is nothing else to say, the notice says it.
            const kept = failed.filter(r => r.kept === "needed").length
            if (moved > 0 && kept > 0 && kept === failed.length && !unread)
                flow.showNotice((moved === 1 ? qsTr("Moved 1 item to the %1. You can restore it from there.").arg(flow.trashName) : qsTr("Moved %1 items to the %2. You can restore them from there.").arg(flow.number(moved)).arg(flow.trashName))
                                + " " + (kept === 1 ? qsTr("“%1” stays, because another file may need it.").arg(displayNames.of(failed[0].name)) : qsTr("%1 .xmp files stay, because other files may need them.").arg(kept.toLocaleString(Qt.locale(), "f", 0))), "warning") // a screen reader says it too
            else if (failed.length === 0)
                flow.showNotice(moved === 1 ? qsTr("Moved 1 item to the %1. You can restore it from there.").arg(flow.trashName) : qsTr("Moved %1 items to the %2. You can restore them from there.").arg(flow.number(moved)).arg(flow.trashName), "success")
            else if (flow.questionOpen || flow.otherResults) flow.resultsWait = true
            else {
                if (resultsDialog.visible) failureList.Accessible.announce(resultsDialog.title + ". " + resultsDialog.message) // the title alone can be the same as before
                resultsDialog.open()
            }
        }
    }

    component Caption: Label {
        textFormat: Text.PlainText
        color: Theme.muted
        font.pixelSize: Theme.textSmall
        wrapMode: Text.Wrap
        lineHeight: 1.4
        Layout.fillWidth: true
    }

    UiDialog {
        id: confirmDialog
        objectName: "deleteConfirmation"
        title: flow.title
        message: flow.phase !== "confirm" ? "" : [flow.changedText].concat(flow.targets.length > 0 ? [deleteUnrecorded.said, flow.movedText + ".", flow.stayingText, flow.notSearchedText, flow.leftOutText, deleteNote.text] : [flow.stayingText, flow.leftOutText]).filter(text => text.length > 0).join(" ")
        initialFocus: secondary
        closePolicy: flow.phase === "executing" ? Popup.NoAutoClose : Popup.CloseOnEscape
        closable: flow.phase !== "executing" // a running batch is stopped with Stop, never dismissed
        onClosed: { if (flow.phase !== "executing") flow.discardPlan(); if (!resultsDialog.visible) flow.flowClosed() }
        body: deleteBody
        contentItem: ColumnLayout {
          spacing: Theme.gapMd
          RenameFlow.NoticeSubject {
            id: deleteSubject
            objectName: "deleteSubject"
            readonly property var first: flow.going.named > 0 ? flow.going.names[0] : null
            readonly property int others: (flow.rejects ? flow.photosGoing : flow.items) - 1
            visible: flow.compactHeight && deleteUnrecorded.text.length > 0
            name: first ? first.name : ""
            iconName: first && first.kind === "folder" ? "folder" : "file"
            more: others > 0 ? qsTr("and %L1 more").arg(others) : ""
            Layout.fillWidth: true
          }
          UiDialog.Body {
            id: deleteBody
            Layout.fillWidth: true
            Layout.fillHeight: true
            RowLayout { // planning: immediate feedback while the worker reads the items
                objectName: "deletePlanning"
                visible: flow.phase === "planning" || flow.slowAgain
                spacing: Theme.gapSm
                UiIcon { name: "spinner"; color: Theme.muted }
                Label { textFormat: Text.PlainText; text: flow.markFilter.length ? qsTr("Reading the marks again…") : flow.settleId !== 0 ? qsTr("Waiting until your marks are saved…") : qsTr("Checking the selected items…"); color: Theme.muted; font.pixelSize: Theme.textBody; Layout.fillWidth: true }
            }
            RenameFlow.UnrecordedNotice { // first, so that it's in sight in a short window
                id: deleteUnrecorded
                objectName: "deleteUnrecorded"
                text: flow.unrecordedText
                held: flow.held ? qsTr("Not moved yet.") : ""
                live: confirmDialog.opened
            }
            Rectangle { // the named items: up to five (three in short windows), then "and N more"
                objectName: "deleteTargets"
                visible: flow.phase === "confirm" && flow.going.named > 0 && !(deleteSubject.visible && !deleteSubject.cut && deleteSubject.others === 0)
                Layout.fillWidth: true
                implicitHeight: names.implicitHeight + 2 * Theme.gapXs
                radius: Theme.radiusControl
                color: Theme.background
                border.width: Theme.borderWidth
                border.color: Theme.border
                Column {
                    id: names
                    x: Theme.gapMd; y: Theme.gapXs
                    width: parent.width - 2 * Theme.gapMd
                    Repeater {
                        model: flow.going.names.slice(0, flow.shownNames)
                        delegate: RowLayout {
                            required property var modelData
                            width: names.width
                            height: Theme.rowHeight
                            spacing: Theme.gapSm
                            UiIcon { name: modelData.link ? "link" : (modelData.kind === "folder" ? "folder" : "file"); color: Theme.muted }
                            Label {
                                textFormat: Text.PlainText
                                text: displayNames.of(modelData.name)
                                elide: Text.ElideMiddle
                                color: Theme.text
                                font.pixelSize: Theme.textBody
                                Layout.fillWidth: true
                                Accessible.name: [text, modelData.kind === "folder" ? qsTr("folder") : qsTr("file")].concat(modelData.link ? qsTr("link") : []).join(", ")
                            }
                            Label { textFormat: Text.PlainText; visible: modelData.link; text: qsTr("link only"); color: Theme.muted; font.pixelSize: Theme.textCaption }
                        }
                    }
                    Label {
                        textFormat: Text.PlainText
                        objectName: "deleteMore"
                        visible: flow.going.named > flow.shownNames
                        height: Theme.rowHeight
                        verticalAlignment: Text.AlignVCenter
                        leftPadding: Theme.iconSize + Theme.gapSm
                        text: qsTr("and %1 more").arg(flow.number(flow.going.named - flow.shownNames))
                        color: Theme.muted
                        font.pixelSize: Theme.textBody
                    }
                }
            }
            Label {
                textFormat: Text.PlainText
                objectName: "deleteScope"
                visible: flow.phase === "confirm" && flow.targets.length > 0
                text: flow.movedText
                color: Theme.text
                font.pixelSize: Theme.textBody
                font.features: { "tnum": 1 }
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Caption { objectName: "deleteStaying"; visible: text.length > 0; text: flow.stayingText }
            ColumnLayout { // C2B: what of the filtered photos stays, and why
                objectName: "deleteMarks"
                visible: flow.phase === "confirm" && flow.markFilter.length > 0
                spacing: Theme.gapXs
                Layout.fillWidth: true
                Caption { objectName: "deleteMarksChanged"; visible: text.length > 0; text: flow.changedText; color: Theme.text }
                UiSwitch {
                    id: deleteWithStars
                    objectName: "deleteWithStars"
                    readonly property int unread: flow.starsLeft.starsUnread || 0
                    readonly property int photos: (flow.starsLeft.stars || 0) + unread
                    visible: photos > 0 || flow.withStars
                    checked: flow.withStars
                    opacity: flow.replanning ? Theme.disabledOpacity : 1 // not disabled: that would take the keyboard away from it
                    text: flow.withStars ? qsTr("Rejected photos that have or may have stars are included")
                        : unread > 0 ? (photos === 1 ? qsTr("Include 1 rejected photo that may have stars") : qsTr("Include %1 rejected photos that have or may have stars").arg(photos.toLocaleString(Qt.locale(), "f", 0)))
                        : photos === 1 ? qsTr("Include 1 rejected photo that has stars") : qsTr("Include %1 rejected photos that have stars").arg(photos.toLocaleString(Qt.locale(), "f", 0))
                    onToggled: { flow.setWithStars(checked); checked = Qt.binding(() => flow.withStars) }
                    Layout.fillWidth: true
                }
                Caption { objectName: "deleteNotSearched"; visible: text.length > 0; text: flow.notSearchedText; color: Theme.text }
                Caption { objectName: "deleteLeftOut"; visible: text.length > 0; text: flow.leftOutText }
            }
            AssetCompanions {
                id: assetCompanions
                summary: flow.summary
                scope: flow.scope
                fileScope: flow.onlyRatings ? "file" : "sidecars"
                assetScope: flow.onlyRatings ? "sidecars" : "asset"
                replanning: flow.replanning
                visibleRows: flow.compactHeight ? 3 : 5
                fileLabel: flow.rejects ? qsTr("The photos, with their ratings")
                         : flow.takesRatings && !flow.onlyRatings ? qsTr("Only the selected files, with their ratings") : qsTr("Only the selected files")
                assetLabel: flow.rejects ? qsTr("The photos and all files that belong with them") : qsTr("The selected files and the files that belong with them")
                offersScope: !flow.rejects || flow.scope === "asset" || notListed > 0 || companions.some(row => row.role !== "sidecar")
                // Hidden during a batch: the list is about what the choice would do, and that has been decided.
                visible: flow.phase === "confirm" && (hasCompanions || incomplete)
                Layout.fillWidth: true
                onScopeRequested: next => flow.setScope(next)
            }
            ColumnLayout { // items that will not be moved, each with its reason
                objectName: "deleteRejected"
                visible: flow.phase === "confirm" && flow.rejected.length > 0
                spacing: Theme.gapXs
                Layout.fillWidth: true
                Label {
                    textFormat: Text.PlainText
                    text: flow.targets.length === 0 ? (flow.rejected.length === 1 ? qsTr("This item can't be moved:") : qsTr("These items can't be moved:"))
                                                    : qsTr("Not included (%1):").arg(flow.number(flow.rejected.length))
                    color: Theme.text
                    font.pixelSize: Theme.textSmall
                    font.weight: Font.DemiBold
                }
                Repeater {
                    model: flow.rejected.slice(0, flow.shownNames)
                    delegate: ColumnLayout {
                        required property var modelData
                        spacing: 0
                        Layout.fillWidth: true
                        Label { textFormat: Text.PlainText; text: displayNames.of(modelData.name); elide: Text.ElideMiddle; color: Theme.text; font.pixelSize: Theme.textBody; Layout.fillWidth: true }
                        Caption { text: flow.rejectionText(modelData.reason, modelData.message, modelData.path) + (!modelData.sidecars ? "" : " " + (modelData.reason === "missing" ? qsTr("Its ratings stay in the folder: %1.") : qsTr("Its ratings stay with it: %1.")).arg(displayNames.of(modelData.sidecars))) }
                    }
                }
                Caption { visible: flow.rejected.length > flow.shownNames; text: qsTr("and %1 more").arg(flow.number(flow.rejected.length - flow.shownNames)) }
            }
            Caption {
                id: deleteNote
                objectName: "deleteNote"
                visible: flow.phase === "confirm" && flow.targets.length > 0
                // Short windows keep the essentials so the note never ends under the fold.
                text: flow.rejects ? (assetCompanions.incomplete ? qsTr("Some .xmp files may stay, because not everything could be checked.")
                                      : flow.sidecarsGoing > 0 ? qsTr("Each .xmp file goes with its photo, unless another file needs it too.") : qsTr("Only these photos are moved."))
                                     + " " + qsTr("You can restore moved items from the %1.").arg(flow.trashName)
                      : assetCompanions.hasCompanions
                      ? (flow.scope === "asset" || flow.going.alongside > 0 ? qsTr("You can restore moved items from the %1.").arg(flow.trashName)
                                                : qsTr("Only the selected items are moved. You can restore them from the %1.").arg(flow.trashName))
                      : flow.compactHeight ? qsTr("Only these items are moved; other files with the same names stay. You can restore them from the %1.").arg(flow.trashName)
                      : qsTr("Only these items are moved. Other files that share their names stay where they are. You can restore moved items from the %1.").arg(flow.trashName)
            }
            ColumnLayout { // batch progress
                objectName: "deleteProgress"
                visible: flow.phase === "executing"
                spacing: Theme.gapSm
                Layout.fillWidth: true
                ProgressBar {
                    id: bar
                    visible: flow.total > 1
                    Layout.fillWidth: true
                    from: 0; to: Math.max(1, flow.total); value: flow.done
                    Accessible.name: qsTr("Processed %1 of %2").arg(flow.number(flow.done)).arg(flow.number(flow.total))
                    background: Rectangle { implicitHeight: 6; radius: 3; color: Theme.hover }
                    contentItem: Item {
                        implicitHeight: 6
                        Rectangle { width: bar.visualPosition * parent.width; height: parent.height; radius: 3; color: Theme.primary }
                    }
                }
                Label {
                    visible: flow.total > 1
                    textFormat: Text.PlainText
                    text: flow.stopping ? qsTr("Stopping after the current item…") : qsTr("Processed %1 of %2").arg(flow.number(flow.done)).arg(flow.number(flow.total))
                    color: Theme.text
                    font.pixelSize: Theme.textBody
                    font.features: { "tnum": 1 }
                }
                Caption {
                    objectName: "deleteChecking"
                    visible: flow.looksInside
                    text: qsTr("Glancelot first checks that everything in a folder is on this computer. This can take a while for a large folder.")
                }
                Caption { visible: flow.total > 1; text: qsTr("Items already moved stay in the %1.").arg(flow.trashName) }
            }
          }
        }
        actions: [
            UiButton {
                id: secondary
                objectName: "deleteCancel"
                variant: "outline"
                text: flow.phase === "executing" ? (flow.stopping ? qsTr("Stopping…") : qsTr("Stop")) : (flow.phase === "confirm" && flow.targets.length === 0 ? qsTr("Close") : qsTr("Cancel"))
                enabled: !flow.stopping
                onClicked: flow.cancelOrStop()
            },
            UiButton {
                id: destructive
                objectName: "deleteConfirm"
                visible: flow.phase !== "executing" && !(flow.phase === "confirm" && flow.targets.length === 0)
                variant: "danger"
                iconName: "trash"
                text: flow.unrecordedText.length > 0 ? qsTr("Move anyway") : qsTr("Move to %1").arg(flow.trashName) // the title says where to
                enabled: flow.phase === "confirm" && !flow.replanning && flow.targets.length > 0
                Layout.maximumWidth: implicitWidth
                onClicked: flow.confirmPlan()
            }
        ]
    }

    UiDialog {
        id: resultsDialog
        objectName: "deleteResults"
        preferredWidth: 520
        initialFocus: closeResults
        message: flow.failures.length === 1 ? qsTr("This item was left in place:") : qsTr("These %1 items were left in place:").arg(flow.number(flow.failures.length))
        title: flow.movedCount > 0 ? qsTr("Moved %1 of %2 items to the %3").arg(flow.number(flow.movedCount)).arg(flow.number(flow.movedCount + flow.failures.length)).arg(flow.trashName)
                                   : qsTr("Nothing was moved to the %1").arg(flow.trashName)
        onClosed: flow.flowClosed()
        contentItem: ListView { // the sentences around the list scroll with it, so the names keep the space in a short window
            id: failureList
            objectName: "deleteFailures"
            implicitHeight: contentHeight
            clip: true
            spacing: Theme.gapSm
            boundsBehavior: Flickable.StopAtBounds
            model: flow.failures
            ScrollBar.vertical: UiScrollBar {
                parent: failureList.parent
                x: closeResults.mirrored ? failureList.x - width - Theme.gapXs : failureList.x + failureList.width + Theme.gapXs
                y: failureList.y
                height: failureList.height
                policy: failureList.contentHeight > failureList.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded // there is more to read
            }
            header: Caption {
                onHeightChanged: failureList.positionViewAtBeginning() // it wraps after the list has placed itself
                width: failureList.width
                bottomPadding: Theme.gapMd
                text: resultsDialog.message
                color: Theme.text
                font.pixelSize: Theme.textBody
            }
            footer: Caption { // recovery is honest: there is no in-app undo, the system trash restores
                width: failureList.width
                topPadding: Theme.gapMd
                text: flow.movedCount > 0 ? qsTr("Moved items can be restored from the %1.").arg(flow.trashName) : qsTr("Nothing was deleted.")
            }
            delegate: ColumnLayout {
                required property var modelData
                width: failureList.width
                spacing: Theme.gapXxs
                RowLayout {
                    spacing: Theme.gapSm
                    Layout.fillWidth: true
                    UiIcon { name: modelData.kept ? "info" : "alert"; color: modelData.kept ? Theme.muted : Theme.danger }
                    Label { textFormat: Text.PlainText; text: displayNames.of(modelData.name); elide: Text.ElideMiddle; color: Theme.text; font.pixelSize: Theme.textBody; font.weight: Font.Medium; Layout.fillWidth: true }
                }
                Caption {
                    objectName: "deleteFailureReason"
                    text: flow.outcomeText(modelData.outcome, modelData.message)
                    color: Theme.text
                    Layout.leftMargin: Theme.iconSize + Theme.gapSm
                }
                Label {
                    textFormat: Text.PlainText
                    text: displayNames.of(modelData.path)
                    elide: Text.ElideMiddle
                    color: Theme.muted
                    font.family: Theme.monoFamily
                    font.pixelSize: Theme.textCaption
                    Layout.fillWidth: true
                    Layout.leftMargin: Theme.iconSize + Theme.gapSm
                }
            }
        }
        actions: [
            UiButton { id: closeResults; objectName: "deleteResultsClose"; variant: "primary"; text: qsTr("Close"); onClicked: resultsDialog.close() }
        ]
    }

    Rectangle { // notice on the unobstructed part of the window; it never takes focus by itself
        id: notice
        objectName: "deleteNotice"
        readonly property string text: flow.shownNotice
        // Between open panels there can be less room than a word needs. Then it lies over them, as wide as the window lets it.
        readonly property var area: !flow.host ? ({ x: 0, y: 0, width: flow.width, height: flow.height })
            : flow.host.workspace._clear.width >= 8 * Theme.textSmall ? flow.host.workspace._clear
            : ({ x: 0, y: flow.host.workspace._clear.y, width: flow.width, height: flow.host.workspace._clear.height })
        readonly property bool raised: flow.noticeFloor !== null && flow.noticeFloor.visible
        readonly property real lowest: Math.min(area.y + area.height - Theme.gapXxl, flow.noticeBottom - Theme.gapSm)
        readonly property real floorY: (raised ? Math.min(lowest, flow.noticeFloor.y - Theme.gapSm) : lowest) - height
        readonly property bool inTheWay: flow.noticeClear !== null && x < flow.noticeClear.x + flow.noticeClear.width && x + width > flow.noticeClear.x
            && floorY < flow.noticeClear.y + flow.noticeClear.height + Theme.gapSm && floorY + height > flow.noticeClear.y - Theme.gapSm
        readonly property real wantedY: inTheWay ? flow.noticeClear.y - Theme.gapSm - height : floorY
        readonly property bool hasOffer: flow.keptOffer !== null && (flow.noticeText.length === 0 || noticeOffer.activeFocus)
        readonly property bool waits: flow.noticeText.length === 0 && flow.keptNotices.length > 0 && flow.keptNotices[0].canWait === true
        readonly property bool hasClose: flow.keptNotice.length > 0 // also under a short text, so that it doesn't go while it has the keyboard
        readonly property real buttonsWidth: (hasOffer ? noticeOffer.implicitWidth + Theme.gapSm : 0) + (hasClose ? noticeClose.implicitWidth : 0)
        readonly property real wantedWidth: Math.min(520, Math.ceil(noticeLabel.implicitWidth))
        readonly property real besideIcon: Math.max(0, area.width - 2 * Theme.gapMd - 2 * Theme.gapLg - noticeIcon.size - Theme.gapSm - (hasClose ? buttonsWidth + Theme.gapSm : 0))
        // Beside an open panel the buttons would leave the text only a few letters. Then they go below it.
        readonly property bool stacked: hasClose && besideIcon < Math.min(wantedWidth, 14 * Theme.textSmall)
        readonly property real margin: stacked ? Theme.gapMd : Theme.gapLg
        readonly property real room: Math.max(0, area.width - 2 * (stacked ? Theme.gapSm : Theme.gapMd) - 2 * margin)
        readonly property real textWidth: Math.min(wantedWidth, stacked ? room : besideIcon)
        readonly property bool twoLines: stacked && hasOffer && buttonsWidth > room // with a long name on the button and large text
        readonly property bool iconFits: !stacked || noticeIcon.size + Theme.gapSm + (twoLines ? noticeClose.implicitWidth : buttonsWidth) <= room // the text says it as well
        // A text that is taller than the window can be scrolled, and the buttons stay in sight.
        readonly property real tallest: Math.max(2 * Theme.textSmall, lowest - area.y - 2 * Theme.gapSm - Theme.gapXxs - (stacked ? (twoLines ? 2 : 1) * (noticeRow.line + Theme.gapSm) : 0))
        readonly property bool overflows: noticeLabel.implicitHeight > tallest
        readonly property bool mirrored: noticeClose.mirrored
        // One that stays never covers what is above or below it during a transfer or a download. Where they don't all fit, it waits.
        visible: text.length > 0 && !((raised || inTheWay) && wantedY < area.y && flow.noticeText.length === 0) && !(waits && flow.noticeTop > 0 && wantedY < flow.noticeTop)
        onVisibleChanged: if (!visible && (noticeClose.activeFocus || noticeOffer.activeFocus)) flow.flowClosed() // the keyboard goes back to the photos
        x: area.x + (area.width - width) / 2
        y: Math.max(area.y, wantedY)
        width: noticeRow.width + 2 * margin
        height: noticeRow.height + 2 * Theme.gapSm + Theme.gapXxs
        radius: Theme.radiusCard
        color: Theme.surface
        border.width: Theme.borderWidth
        border.color: Theme.border
        Item { // placed by hand, because the buttons change their row
            id: noticeRow
            readonly property real line: Math.max(noticeIcon.size, notice.hasClose ? noticeClose.implicitHeight : 0)
            readonly property real offerY: notice.stacked ? noticeScroller.height + Theme.gapSm : 0
            readonly property real lineY: offerY + (notice.twoLines ? line + Theme.gapSm : 0)
            readonly property real lineHeight: notice.stacked ? line : height
            function place(x, wide) { return notice.mirrored ? width - x - wide : x } // from the side where the text begins
            anchors.centerIn: parent
            width: notice.stacked ? Math.max(notice.textWidth, Math.min(notice.room, notice.buttonsWidth + (notice.iconFits ? noticeIcon.size + Theme.gapSm : 0)))
                                  : noticeIcon.size + Theme.gapSm + notice.textWidth + (notice.hasClose ? Theme.gapSm + notice.buttonsWidth : 0)
            height: notice.stacked ? lineY + line : Math.max(line, noticeScroller.height)
            UiIcon {
                id: noticeIcon
                objectName: "deleteNoticeIcon"
                visible: notice.iconFits
                x: noticeRow.place(0, width)
                y: Math.round(noticeRow.lineY + (noticeRow.lineHeight - height) / 2)
                name: flow.shownKind === "success" ? "check" : flow.shownKind === "warning" ? "alert" : flow.shownKind
                size: Math.round(Theme.iconSize * Theme.textScale)
                color: flow.shownKind === "alert" ? Theme.danger : flow.shownKind === "success" ? Theme.primary : Theme.text
            }
            Flickable {
                id: noticeScroller
                objectName: "deleteNoticeScroller"
                function scrollBy(step) { contentY = Math.max(0, Math.min(contentHeight - height, contentY + step)) }
                x: noticeRow.place(notice.stacked ? 0 : noticeIcon.size + Theme.gapSm, width)
                y: notice.stacked ? 0 : Math.round((noticeRow.height - height) / 2)
                width: notice.textWidth
                height: Math.min(noticeLabel.implicitHeight, notice.tallest)
                contentWidth: width
                contentHeight: noticeLabel.implicitHeight
                clip: true
                interactive: notice.overflows
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: UiScrollBar { // in the margin
                    parent: noticeRow
                    x: notice.mirrored ? noticeScroller.x - width : noticeScroller.x + noticeScroller.width
                    y: noticeScroller.y
                    height: noticeScroller.height
                    policy: notice.overflows ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                }
                Label {
                    id: noticeLabel
                    width: noticeScroller.width
                    textFormat: Text.PlainText
                    text: flow.shownNotice
                    color: Theme.text
                    font.pixelSize: Theme.textSmall
                    wrapMode: Text.Wrap
                    onTextChanged: noticeScroller.contentY = 0
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: flow.spokenNotice
                }
            }
            UiButton {
                id: noticeOffer
                objectName: "deleteNoticeOffer"
                visible: notice.hasOffer
                x: noticeRow.place(noticeRow.width - (notice.twoLines ? width : notice.buttonsWidth), width)
                y: Math.round(noticeRow.offerY + (noticeRow.lineHeight - height) / 2)
                width: notice.twoLines ? Math.min(implicitWidth, notice.room) : implicitWidth
                variant: "outline"
                text: flow.keptOffer ? flow.keptOffer.button : ""
                Accessible.name: flow.keptOffer ? flow.keptOffer.spokenButton : ""
                ignoreKeyRepeat: true
                onClicked: if (flow.keptOffer) flow.keptOffer.chosen()
                Keys.onShortcutOverride: event => event.accepted = flow.pressesNotice(event)
                Keys.onEscapePressed: event => { if (!event.isAutoRepeat) flow.closeNotice() }
                Keys.onUpPressed: event => flow.scrollNotice(event, -1)
                Keys.onDownPressed: event => flow.scrollNotice(event, 1)
                Keys.onTabPressed: event => { event.accepted = flow.ownTabOrder; if (event.accepted) noticeClose.forceActiveFocus(Qt.TabFocusReason) }
                Keys.onBacktabPressed: event => { event.accepted = flow.ownTabOrder; if (event.accepted) flow.noticeLeft(false) }
            }
            UiButton {
                id: noticeClose
                objectName: "deleteNoticeClose"
                visible: notice.hasClose
                x: noticeRow.place(noticeRow.width - width, width)
                y: Math.round(noticeRow.lineY + (noticeRow.lineHeight - height) / 2)
                text: qsTr("Close this message")
                iconName: "close"
                iconOnly: true
                ignoreKeyRepeat: true // a held key closes one, not all of them
                onClicked: flow.closeNotice()
                Keys.onShortcutOverride: event => event.accepted = flow.pressesNotice(event) // and nothing else
                Keys.onEscapePressed: event => { if (!event.isAutoRepeat) flow.closeNotice() }
                Keys.onUpPressed: event => flow.scrollNotice(event, -1)
                Keys.onDownPressed: event => flow.scrollNotice(event, 1)
                Keys.onSpacePressed: event => event.accepted = event.isAutoRepeat // a held Space may come as many presses and releases
                Keys.onReleased: event => event.accepted = event.key === Qt.Key_Space && event.isAutoRepeat
                Keys.onTabPressed: event => { event.accepted = flow.ownTabOrder; if (event.accepted) flow.noticeLeft(true) }
                Keys.onBacktabPressed: event => {
                    event.accepted = flow.ownTabOrder
                    if (event.accepted && noticeOffer.visible) noticeOffer.forceActiveFocus(Qt.BacktabFocusReason)
                    else if (event.accepted) flow.noticeLeft(false)
                }
            }
        }
    }
    // A long text needs more time: about 60 ms a letter.
    Timer { id: noticeTimer; objectName: "deleteNoticeTimer"; interval: Math.max(6000, 60 * flow.noticeText.length); onTriggered: flow.noticeText = "" }
}
