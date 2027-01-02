# Three small follow-ups of January 2, 2027, confirmed

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this, and I didn't write the earlier reviews (`FILMSTRIP-MARKS-REVIEW.md`, `LINUX-OPENED-PROGRAMS-REVIEW.md`, `QML-GC-CRASH-REVIEW.md` on `claude/review-small-jan2`).
- **By reading only.** None of the runs named here had any output when I wrote this. Nothing blocks in any of the three.

## a. Folders compared by key (C3, PR 189): APPROVED

`git diff 96f96d4f e8fba10f`

- **Is the function there?** Yes. `Filmstrip.qml` has its own simple `pathKey` until `Main.qml` sets the real one. In `Main.qml` it is a function of the window itself.
- **Is it slower?** Not so that anybody notices. Each `stateChanged` now converts two short texts, and no file is touched.
- **Is it right?** `markedIn` and `slideshowDirectory` keep the older form of the same folder, and nothing but these comparisons reads them. Another folder still clears the marks and ends the slideshow.
- **Rows:** `compare_panes_ui` and `command_routing` green on Linux and Windows, at a commit that contains `e8fba10f`, such as `852fa66b`. The `window-start` runs don't contain it. No test reaches these two lines with two forms of one folder, so green shows only that nothing else broke.

## b. What the Linux package says about the changed files (F6, PR 200): APPROVED

`git diff 108c6239 cd3ac9e5`

- Both sentences of B1 are there: who changed the files and when, and which list has which checksums. They fit `stage_linux.py`, which writes `provenance.json` after the change. So B1 is settled.
- **Rows:** only a document changed, so the rows in `LINUX-OPENED-PROGRAMS-REVIEW.md` stay as they are, for the runs of `108c6239`. If `linux_package_why` shows that Qt's files needn't be changed, these sentences go again.

## c. The report reads the variables after the engine is made (QML-GC-CRASH, PR 190): APPROVED

`git diff 88c0bd8d 852fa66b`, without what comes from `lead/integrate-25`

- The value is read after `QQmlApplicationEngine engine` and before `qmlSettings.reset()`. A reset that comes before the engine now shows as `- -`, and the rows of `qml_memory_start` turn red. That was note 1. The handoff's base and first step are right now too.
- The patches of both fault runs still fit `852fa66b`, and the same rows turn red as before.
- **Rows:** those in `QML-GC-CRASH-REVIEW.md`, in the logs of `852fa66b`: `choice` all green; `choice-fault2` all four rows of `qml_memory_start` red; `choice-fault3` the first three red and `everyTestProgramGetsIt` green. On Windows, the same four rows and the budget tests green.
