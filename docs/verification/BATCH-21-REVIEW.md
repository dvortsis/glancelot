# Batch 21: review of the join

There is no compile log for this head. Linux built `dbcf6d63`, the commit before the last merge, and that run ended without a test (exit code 93, no test matched). I found no test result for the joined code.

**Verdict: APPROVED, by reading.** Nothing in the code blocks. One thing has to exist before the merge: the handoff of E5-REQ (section 1).

| | |
| --- | --- |
| Head | `432590a82c1d16319b67399460328fa86aa094fe` (`lead/integrate-21`, PR 171) |
| Base | `0cb74c7a43ed138be3e0a9cc39fa5ec76f5d29a5` (batch 20, which has its own review) |
| How | By reading, with scripts that compare diffs. Nothing was built or run for this review. The reviewer wrote none of the packets. |

| PR | Packet | Packet head | Merge | Packet review |
| --- | --- | --- | --- | --- |
| 144 | A7A, hidden files | `559dd11a` | `a1ffd79f` | covers this head |
| 147 | E5-REQ, shortcuts on other keyboards | `7c41b04f` | `bbb7e85f` | covers this head |
| 149 | RAW-DATES | `22fac22f` | `a472e938` | covers this head |
| 153 | E1B, limits for memory and disk | `756a911f` | `fc67b430` | covers this head |
| 155 | FILE-SAFETY-02, first part | `7bf51f3e` | `b1b918a7` | covers this head |
| – | `setAlias()`, the lead's own change | `dbcf6d63` | – | none; reviewed here |
| – | The last commits of batch 20 | `0cb74c7a` | `432590a8` | with batch 20 |

## 1. Before the merge, no change to the code

`docs/handoff/E5-REQ-HANDOFF.md` is on no branch. `E5-REQ-REVIEW.md` says that it has to exist before the merge, with the evidence that the new checks fail without the fix, and the queue row names it too. A commit on `lead/integrate-21` would change the head, which then needs new statuses. So put it into a pull request of its own, or into the batch before its full gate starts.

## 2. The merges

- `git show --remerge-diff` shows edits by hand in two files. Each keeps both sides:
  - `CMakeLists.txt` (`a1ffd79f`, `bbb7e85f`, `a472e938`, `b1b918a7`): the include lines of the tests. All four new ones are there, after those of batches 19 and 20, and none is lost.
  - `src/app/viewer_context.hpp` (`bbb7e85f`): one include and one line each for `canvasBackdrop` and `keyInput`.
- `fc67b430` and `432590a8` had no conflict.
- A script compared, file by file, the lines that each merge adds and removes with those of the packet. They are the same for all five packets and for `432590a8`: nothing was lost and nothing was added.
- `dbcf6d63` renames `Item::rename()` to `setAlias()` in `favorites_model.cpp`, because the check `path_writes` looks for calls of the old name. Both callers are changed, and the behaviour is the same.
- The head merges with `main` (`bc77769a`) and with the last head of batch 20 (`1a5af462`) without a conflict.

## 3. What merges cleanly and could still be wrong

- **Hidden files and limits.** A listing that began before the switch was turned is thrown away, and another one follows. The search for the next folder works on a copy, so turning the switch can at most waste one photo that was read ahead. Settings has one new key, `hiddenItems`; import, reset and the revision of the settings know it, next to `backdrop` from batch 20.
- **Hidden files and links.** In `link_policy.hpp` the two packets add separate functions. Transfers ask `leadsElsewhere()`, and listings ask `isLink()`.
- **Dates of RAW files.** The header gives the date for the order, and the information panel uses the same function. The cache of sort keys is only in memory, so no old entry without a date stays. The check of batch 20 for a file that changes while it is read covers the new formats too.
- **Shortcuts.** A7A adds no command. `kept-files` and `about` have no default shortcut, so none collides. In `image_canvas.cpp`, the background and the release of a held key are in separate functions.
- **Memory.** Only E1B reserves memory in the new code. The service for sidecar files from batch 20 doesn't go through the scheduler, so nothing is counted twice.
- **Closing.** The three thread pools share one second. After that comes batch 20's wait for the last save. Neither waits for the other.
- **Two pools instead of one.** Steps no longer share a thread with the search for the next folder. So a test that holds `hooks.discover` no longer holds up a step. All uses in `tests/` were read: the three tests that relied on it now use `beforeNavigation`, and the others mean the search itself.

## 4. Read again with fresh eyes

- **A7A, the photo that stays although it is hidden:** right after opening, stepping away, refreshing and going back. See note 1.
- **E5-REQ, AltGr, the event filter and the recorder:** no finding. What Qt does was checked from memory, not against its source.
- **RAW-DATES, RW2:** each combination of a missing, empty or damaged date gives the sensible one.
- **Code that only Windows compiles** (`copy_move_service.cpp`, `link_policy.hpp`, `resource_limit_probe.cpp`, and the tests of A7A, E5-REQ and FILE-SAFETY-02): no compile error found. The headers it needs are included, and no name collides with a macro of Windows.
- **Translations:** 27 new texts, none unfinished, double or lost.
- **Contracts and decisions:** the new parts of `RESOURCE-LEDGER.md`, `OPERATION-JOURNAL.md` and the decision on hidden files don't contradict each other.
- `pr_guard.py` reports no error for this branch.

## Notes, not blocking

1. `Navigator::takeWith()` (`src/core/navigation.cpp:802`) adds an opened photo to a listing that broke off, but doesn't mark it as the hidden photo that is there only because it was opened. After you step away, it stays in the filmstrip until the next whole listing, which corrects it.
2. `layout_presets_ui_tests.cpp` and `translation_coverage_ui_tests.cpp` build their own context and don't set `keyInput`. Nothing in them records a shortcut, so nothing fails today. A later test there that does would need it.

## Not verified

- Every test of the joined head, on both systems.
- The Windows build. AGENTS.md asks for a targeted one before the full gate, because every packet but RAW-DATES has code that only Windows compiles. Suggested tests:
  - new: `hidden_items_ui`, `input_layout_ui`, `raw_dates`, `file_safety_02`;
  - limits and steps: `resource_ledger`, `io_scheduler`, `cache`, `decode_tier`, `failed_open_ui`, `late_baseline`, `step_without_listing`, `fs_watch`;
  - what the packets share: `favorites`, `path_writes`, `close_clean_slow`, `dialog_frame_ui`, `command_routing`.
- The fuzz run with the new RAW seeds, and copies to FAT and exFAT drives.
- The open fault runs of E1B.
- Real keyboards and input methods, a real container limit, and RAW files from real cameras.

## The fix for note 1, `268c1e422d8d1ddc85ea0cde13ce46080be145c4` (PR 173): right by reading, approval waits for a green Linux run

Reviewed: `git diff 432590a8 268c1e42`, which is five lines in `src/core/navigation.cpp`, one test with two rows, and a note in the handoff of A7A. Nothing blocks. It wasn't built when this was written.

- **The right case only.** `takeWith()` is called only when a listing broke off and the photo isn't in it. The mark is then set only for a hidden photo, in a folder that was listed without hidden items. With the switch on, or for an ordinary photo, nothing changes.
- **It leaves after a step.** `take()` removes the marked photo with the step that leaves it, and corrects the position.
- **It leaves after a change of the order too.** The new listing drops the old mark. If that listing misses the photo, `takeWith()` sets the mark again; if it reaches it, the listing sets it itself.
- **The other users don't change.** An older mark is gone before the new one is set, because `take(order, -1)` clears it, so there is never more than one. `amend()` keeps the mark for the current photo and clears it when that photo is gone. `adopt()` and `openKnown()` work only with whole listings.
- **Both rows can fail.** Without the fix, the photo stays after the step: "opened" gives 2/3 instead of 1/2, and "another order" gives 1/3 instead of 0/2.
- **Linux only.** The test breaks the reading off as `step_without_listing` does, and Windows skips it. The fix itself has no code for one system only.

Not verified: the run at `268c1e42`, and the run without the fix (`guest-off`), in which both rows should fail.

## The handoff of E5-REQ, `4f9b0fdd`

It closes the point of section 1, apart from the results that it marks as pending, as soon as the commit is on `main` or in the batch. It changes only documents. Its change in `docs/runbooks/keyboards.md` also settles R3-N1 of `E5-REQ-REVIEW.md`: the check now gives the plain **1** a command, so it can fail.
