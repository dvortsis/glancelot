# C3 review, part 1, second round (PR 156)

**Verdict: CHANGES REQUIRED.** Two points block. After another program renames several photos in one go, two panes can have the same file name, and Delete or Rename then takes another photo than the one shown. And one new test fails on every run, whatever the app does. The three blocking points of the first round are fixed, apart from these.

- **Reviewer:** a fresh-context Opus subagent that implemented none of this packet and didn't write the first review.
- **Reviewed:** `git diff bd9e802e32fe09088f07ebc1f00863feef53ab9f b91b53a60b207a3a133d9dfd4095071500da90d9` on `claude/c3`: 7 files, +426/-28. What it calls was read too: the watcher, the viewer's decode path, the scheduler, the ledger and the scripted worker.
- **Against:** `docs/verification/C3-REVIEW.md` (on `claude/review-c3`), `docs/contracts/COMPARE-PANES.md` and the handoff on `claude/c3-view`.
- **How:** by reading. Nothing was compiled or run.

Line numbers are those of `b91b53a6`.

## Blocking

### R2-1. After a chain of new names, a pane shows one photo and names another

`src/app/compare_controller.cpp:246-250`, in `folderChanged`:

```cpp
const bool was = before.entries.contains(name), is = after.entries.contains(name);
...
if (is || !was) continue;
if (!moved) moved = fs_watch::renames(before, after);
if (const auto now = moved->value(name); !now.isEmpty()) renamed(path, now); else lose(pane);
```

Whether a photo has a new name is asked only if its old name is gone. In a chain the old name is taken at once by the next photo. Programs that number photos again do exactly this, and the watcher reports it as one change.

| Compared | Another program renames | Result |
|---|---|---|
| panes `b`, `c`; another photo is open | `c` to `d`, then `b` to `c` | The first pane becomes `c`. The second is skipped, because a `c` exists. Both are called `c`, and the second shows the photo that is now `d` |
| panes `b` (open) and `a` | `b` to `c`, then `a` to `b` | `folderChanged` makes the second pane `b`. Then the viewer calls `compare.renamed(b, c)` (`viewer_controller.cpp:1238`), which takes every pane called `b`. Both are called `c`, and the second shows the photo that is now `b` |
| panes `a`, `b`; another photo is open | `a` and `b` change places | Nothing is noticed. Each pane has the other's name |

`activePath` is the file that Delete, Rename, Cut and Export take (`previewItem` in `ui/Main.qml` on `claude/c3-view`). So the person selects the picture they don't want, and another photo goes to the trash. The question names the file, but the name over the pane is the same wrong one.

The viewer has the right rule for its own photo: "A proven original identity wins even when a new object already reused its former pathname" (`viewer_controller.cpp:1196`). The handoff's limit "when another program saves a compared photo, its pane keeps the old picture" doesn't cover this. There the name is right and the contents are newer. Here it is another photo.

Fix:

- For each pane, compare the identity under its name in `before` and in `after`. If it is another one, follow the photo to its new name. If it has none, read the pane again. That also settles a photo that was replaced by another one with the same name.
- Work out all new names first, with the open photo's, and give each one to its own job. Calling `renamed(a, b)` and then `renamed(b, c)` isn't enough: it goes by path and takes both panes to `c`.

Tests to add: a chain of two with another photo open, a chain in which the open photo is the second one, and another photo under the same name. `aPhotoThatAnotherProgramRenamesKeepsItsPane` has a single new name only.

### R2-2. `theRecoveryRecordKnowsNothingOfIt` can't pass

`tests/compare_panes_tests.cpp:1179` and `:1182` require `!stored().contains("compare")`. The stored text has the path of the open photo. It lies in a `QTemporaryDir`, which is named after the program: `compare_panes_tests-XXXXXX`. So "compare" is always in it. Earlier run records show such names, for example `fs_watch_tests-EYriLi`.

Fix: look for `compare2` and `compare4`, or check the keys and values without the paths. The check for `b.jpg` beside it is right.

## Not blocking

1. **Panes can wait without an end after the open photo's worker hangs.** In `pump()` (`:306-309`) a pane that gave way sets `m_waiting`. Only a place that is given back ends that, and no timer runs, because `m_roomTimer` belongs to `m_blocked`. If the open photo's worker times out and can't be ended, its place isn't given back. Each later `pump()` returns at `m_waiting`, and the panes say "loading" until some other read ends. It takes a lack of room and a hanging drive at once. Let `viewerChanged` end this wait, or a timer.
2. **A change that the watcher reports while the viewer goes to another photo can be lost.** `reconcileObservation` keeps it back while the navigation is busy, and drops it when the scope has changed (`viewer_controller.cpp:1188-1190`, `:2846`). The watcher already counts it as known. Scenario: the open photo vanishes, and a moment later another compared one does, while the viewer looks for its next photo. That pane stays `ready`. Calling `folderChanged` where the observation arrives, before it can be kept back, solves it. Hearing the same change twice does no harm.
3. **A hanging worker can cost more than its pane.** See question 4.
4. **A photo that the app itself moves can end up as "no longer available".** If the watcher sees the move before `pathsMutated` arrives, which is likely with many files, `lose()` runs first. `renamed()` then corrects only the path, and the message stays until somebody tries again. `renamed` can ask again for a pane that failed this way.
5. **A photo that is back but not yet completely written stays failed.** `folderChanged` reads it again only when the name appears, not when the file changes after that. The check of R2-1 covers this too, if a failed pane is read again when its file's revision changes.
6. **`renames()` runs on the UI thread**, over up to 20,000 files and with a text key for each. It reads nothing from the drive. But `fs_monitor.hpp:232` calls this work for the watcher's thread. Looking up the identities of at most four panes is enough, and fits the fix of R2-1.
7. **Detail from the viewer's own picture gets no timer.** If the ledger refuses it in `takeFromViewer` (`:324`), `laterDetail` sets the pause, and the loop goes on without starting `m_detailTimer`. It should hardly ever happen, because both share the same pixels. Start the timer in `laterDetail`, and no path can miss it.
8. **The time limit in `aWorkerThatHangsCostsOnlyItsPane`** (5 s) also holds for `a.jpg` and `c.jpg`. On a very busy machine they can run into it.

## The six questions

| Question | Result |
|---|---|
| 1. Use after destruction | Solved. `setCandidate` copies the path first, and `theNewPathIsCopiedFirst` fails without that. I followed every reference into jobs, panes and lists past each call that can change them: `give`, `lose`, `swap`, `removed`, `folderChanged`, `decoded`, `revision`, `pump` and `decode`. None is read afterwards. The viewer's `cacheChanged` is queued, so the job in `decoded` stays valid |
| 2. Vanished, renamed, returning | Every pane in the open folder is watched. A single new name, a photo that vanishes and one that returns are right. A burst arrives as one change, from the earliest state on. One return gives one read, so there is no endless reading, and nothing is read on the UI thread. Not right: chains and replaced photos (R2-1), and the narrow gap of point 2. Photos outside the open folder aren't watched, as the handoff says |
| 3. Giving way | The open photo gets its room each time: a pane that starts in between is stopped at the next refusal. Afterwards the pane goes on. I found no circle. Reading ahead stops with each pane's decode and is asked for again when nothing is left, also after `end()`. What can stay waiting is point 1 |
| 4. Workers that can't be ended | The next one starts after 5 s. Their number has no limit: one for each pane by itself, and one more for each time somebody tries again or steps on a dead drive. The viewer's own decodes have no limit either. What they booked stays in the ledger and the scheduler until they end. So one that hangs after its photo was measured can hold up to 240 of the 256 MiB. Then other panes wait 15 s and speak of memory, and the open photo is refused too. Nothing is read ahead while one hangs. The handoff's "blocks at most its own pane" holds only for one that hangs before that, and only this case is tested. One that comes back late does no harm: it is counted once and gives its room back. Closing the app doesn't wait for them |
| 5. Refused detail | After 2 s, doubling to a minute, and from the start again after a success. The timer ends with the session. While memory stays short, the photo is decoded again at most once a minute, like the viewer's own. No lasting refusal, apart from point 7 |
| 6. The new tests | Each can fail for the reason it names, apart from R2-2. No fixed sleeps, and no order that depends on speed, apart from point 8 |

## The first round's points

| Point | Status |
|---|---|
| B1, path read after its owner is gone | fixed and tested |
| B2, photos that vanish | fixed for a photo that is gone; see R2-1 for chains |
| B3, missing tests | added; the one for the recovery record can't pass (R2-2) |
| 1, swap after a new name | fixed and tested |
| 2, detail refused by the ledger | fixed and tested |
| 3, the open photo goes first | fixed and tested |
| 4, container limit | fixed and tested |
| 5, reading ahead | fixed and tested |
| 6, short refusal that lasts | fixed and tested |
| 7, a worker that can't be ended | fixed for one without a booking; see question 4 |
| 8, line of the contract | corrected |

## Compile errors

None found by reading, for MSVC and GCC. Checked against the Qt 6.8.3 headers and the declarations in the tree: `QTimer::singleShot` with a constant lambda, the public signal `QProcess::finished`, the window slot, the ledger's limits, the atomic container limit and the hooks of the scripted worker. The seven files are within the packet's grant.

## Unverified

- Everything that needs a build or a run, on both systems.
- How a drive that really doesn't answer behaves. The test only blocks the signals of a worker.
