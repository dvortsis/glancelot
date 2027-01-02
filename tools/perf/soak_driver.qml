// F4: what tools/perf/soak.py has the app do, round after round. Every round is the same and ends at the same photo, so that the memory
// at the end of each can be compared. It runs inside the app, beside ui/Main.qml, and uses only what that uses too.
import QtQuick

Timer {
    id: driver
    property var counts: ({ rounds: 0, rests: 0, steps: 0, scrolls: 0, compares: 0, compareSteps: 0, animationFrames: 0, frameSteps: 0,
                            failed: 0, recovered: 0, lost: 0, timeouts: 0, phase: "start", late: [], errors: [], done: false })
    property var todo: []
    property var current: null
    property real since: 0
    property real leakedAt: 0
    property string before: ""
    readonly property real began: Date.now()
    property Connections frames: Connections {
        target: viewer.animationController
        function onCurrentFrameChanged() { driver.counts.animationFrames++ }
    }
    interval: 50
    repeat: true
    running: true

    function settled() { return !viewer.loading && !viewer.navigating && !viewer.directoryPending && (!viewer.imageReady || viewer.imageFinal) }
    function paneStates() { return viewer.compare.candidates.map(one => one.state) }
    function compared() { return viewer.compare.open && paneStates().indexOf("loading") < 0 }
    // `hold`: the least time in ms before `done` is asked.
    function add(name, hold, go, done, after) { todo.push({ name: name, hold: hold, go: go, done: done || (() => true), after: after || (() => {}) }) }
    // A photo whose decoder was ended is opened once more, as a person would. Then it must come.
    function photoArrived() {
        if (viewer.imageReady) return
        const path = viewer.filePath
        counts.failed++
        todo.unshift({ name: "open again", hold: 150, go: () => viewer.open(path), done: settled,
                       after: () => { if (viewer.imageReady) counts.recovered++; else counts.lost++ } })
    }
    function addOpen(path, name) { add(name || "open", 300, () => viewer.open(path), settled, photoArrived) }
    function addStep(forward) {
        add("step", 150, () => { before = viewer.filePath; if (forward) viewer.next(); else viewer.previous() }, settled,
            () => { if (viewer.filePath !== before) counts.steps++; photoArrived() })
    }
    function addCompare(count) {
        add("choose photos", 300, () => {
            fileGrid.photoPaths().slice(0, count).forEach((path, at) => fileGrid.select(fileGrid.rowOf(path), at === 0 ? 0 : 1)) // Replace, Toggle
            viewer.trigger("compare")
        }, compared, () => { counts.compares++; countLostPanes() })
        for (let i = 0; i < 3; ++i)
            add("compare the next photo", 300, () => { if (viewer.compare.step(1)) counts.compareSteps++ }, compared, countLostPanes)
        add("end comparing", 300, () => viewer.trigger("compare-close"), () => !viewer.compare.open && win.gridMode) // back where it began
    }
    function countLostPanes() { if (paneStates().indexOf("failed") >= 0) counts.failed++, counts.recovered++ } // the next step reads another photo
    function addRest() {
        addOpen(soak.plan.photos)
        add("rest", 2000, () => { counts.rests++ }) // the script takes a sample now
    }
    function addRound() {
        addOpen(soak.plan.photos)
        for (let i = 1; i < soak.plan.photoCount; ++i) addStep(true)
        for (let i = 1; i < soak.plan.photoCount; ++i) addStep(false)
        add("grid of the photos", 500, () => viewer.trigger("view-grid"), () => win.gridMode && !fileGrid.loading && fileGrid.count >= soak.plan.photoCount)
        addCompare(2)
        addCompare(4)
        add("single photo", 300, () => viewer.trigger("view-preview"), () => !win.gridMode)
        for (const folder of soak.plan.folders) {
            addOpen(folder.photo)
            add("grid", 500, () => viewer.trigger("view-grid"), () => win.gridMode && !fileGrid.loading && fileGrid.count >= folder.count)
            for (let page = 0; page <= 8; ++page)
                add("scroll", 300, () => {
                    const view = soak.find("photoGridView")
                    if (!view || view.contentHeight <= view.height) return
                    view.contentY = view.originY + (view.contentHeight - view.height) * (page % 8) / 7 // and back to the top
                    counts.scrolls++
                })
            add("single photo", 300, () => viewer.trigger("view-preview"), () => !win.gridMode)
        }
        addOpen(soak.plan.animation, "open the animation")
        add("play", 3000, () => {}, () => viewer.animationController.isAnimated)
        add("pause", 200, () => viewer.trigger("animation-toggle-play-pause"), () => !viewer.animationController.playing)
        for (let i = 0; i < 5; ++i) {
            let frame = -1
            add("frame step", 100, () => { frame = viewer.animationController.currentFrame; viewer.trigger("animation-next-frame") },
                () => viewer.animationController.currentFrame !== frame, () => counts.frameSteps++)
        }
        addRest()
        add("round", 0, () => { counts.rounds++ })
    }
    function work(now) {
        if (current) {
            if (now - since < current.hold) return
            if (!current.done()) {
                if (now - since < 30000) return
                counts.timeouts++
                counts.late.push(current.name)
            } else current.after()
            current = null
        }
        if (now - began > soak.plan.seconds * 1000) { finish(); return }
        if (!todo.length) addRound()
        current = todo.shift()
        since = now
        counts.phase = current.name
        current.go()
        soak.save(counts)
    }
    // Ends what is open and stays at the first photo until the app closes by itself (--quit-after).
    function finish() {
        if (viewer.compare.open) viewer.trigger("compare-close")
        if (win.gridMode) viewer.trigger("view-preview")
        viewer.open(soak.plan.photos)
        counts.phase = "end"
        counts.done = true
    }
    Component.onCompleted: { leakedAt = began; add("start", 4000, () => {}) } // the memory of the window without a photo
    onTriggered: {
        const now = Date.now()
        if (soak.plan.leakPerMinute > 0) soak.leak(soak.plan.leakPerMinute * 1048576 * (now - leakedAt) / 60000)
        leakedAt = now
        if (counts.done) { if (soak.save(counts)) driver.stop(); return }
        try { work(now) } catch (error) {
            if (counts.errors.length < 20) counts.errors.push((current ? current.name : "") + ": " + error)
            current = null
        }
    }
}
