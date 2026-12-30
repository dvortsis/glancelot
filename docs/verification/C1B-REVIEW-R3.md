# C1B review, round 3: the second fixes for ratings in sidecars

**Verdict: CHANGES REQUIRED** (December 30, 2026)

| | |
| --- | --- |
| Pull request | 131, branch `claude/c1b` |
| Reviewed | `git diff ffef717015c54888050484daaeadc51d95d311ac aea7322fef9bd9100fa9d449b087e55b631d3cb1`: 2 commits, 9 files |
| Earlier reviews | `C1B-REVIEW.md`, `C1B-REVIEW-R2.md` |
| How | By reading, by a fresh reviewer. Nothing was built or run for this round. The Linux run at `aea7322f` is the author's |

One finding blocks, A below. The fix is small. Smaller points went to the lead and aren't described here. The line numbers are those of `aea7322f`.

## The findings of round 2

| # | Finding | Verdict |
| --- | --- | --- |
| A | The grid's cache can still store an old rating | Closed. After the second `find()`, an entry of the current generation ends the photo (`src/app/metadata_keys.cpp:758`). `whatAnotherPassHasReadIsNotStoredAgain` counts the stores, so it fails without the line |
| B | The row "a long path" on Windows | Known and left out here: it waits for the long paths |
| C | Waiting for a file in use | Closed. The new copy is waited for too, and a replace that failed on a file that is free by now is tried once more (`src/app/mutation_journal.cpp:123-137`). The comment about new files is right now (`src/app/mutation_journal.hpp:33`) |
| D | Tests and texts | Closed. Both texts are in the test catalog, word for word. The child waits four minutes at most (`tests/sidecar_write_tests.cpp:280`). Giving up after five rounds has a test for each of the two loops (lines 1694 and 1824) |
| E | Handoff | Not looked at: it isn't updated for this round yet |

## Blocking

### A. A write that waits can report old marks after a newer write

`src/app/sidecar_service.cpp:534-542`, new in this diff.

A write with an empty sidecar now writes its other sidecars at once and waits up to two seconds for the empty one. Meanwhile, later writes go on. `concerns()` decides which of them have to wait, and it only looks at the sidecars that are still to be written (`unfinished_` and `dependent_`), not at those that this write has already replaced.

How it happens:

1. Photos a and b are marked with 3 stars in one go. The sidecar of b is empty.
2. The sidecar of a gets its 3 stars. The write waits for b.
3. Within two seconds, a alone gets 5 stars. That write doesn't wait. The sidecar of a says 5, and `finished()` reports 5.
4. Only the older edit is pending now, so `pendingEdit(a)` gives 3 again, and the view goes back to 3.
5. The older write ends. Its result still has the marks from step 2 (lines 556-569), so `finished()` reports 3 stars for a, as written.

The file is right, with 5 stars, but the app shows 3. The culling controller of C2A takes the marks of each result as they come (`finished()` in `src/app/culling_controller.cpp`) and doesn't read a photo again that was written, so the 3 stays until something else makes it read that sidecar again. The same happens with a rejection that was taken back.

A program that saves at that moment is rare. A sidecar that stays empty, as a crash or a full disk leaves it, isn't: then every mark of a selection with that photo waits the whole two seconds.

It also contradicts two promises in `src/app/sidecar_service.hpp`: that a result says the same as a read after it (line 48), and that a later write for the same sidecar waits (lines 101-102).

**Fix:** let `concerns()` compare with all `targets_` of the write that waits, not only with those two lists. A photo that isn't part of that write still doesn't wait, which is what the change was for.

**Test:** none covers a write that is partly done. Mark a and b, with the sidecar of b empty; mark a third photo and wait for its result, which shows that the first write has looked; then mark a again. Until the sidecar of b has content, `pendingEdit(a)` must give the newer value. After it, the result of the older write must come before the newer one, and the last marks reported for a must be those in the file.

## Not blocking

- `src/app/mutation_journal.cpp:127`: when Windows leaves a copy of the original beside it, the second attempt fails because that name is taken, and its text replaces the reason of the first. It only shows in logs.

## What else was looked at and holds

- **The photo is never written.** The diff adds no path to one.
- **The order on the disk is right, also in finding A.** Two writes to one sidecar land in the order of the keys: the older one ends first when its sidecar is still to be written, and otherwise it has written it already.
- **No success without a save.** Every sidecar gets a result on every path, also after a stop, a refusal of the journal and a worker that dies between the two parts of a write.
- **Two records at once.** A write that waits can have its record open while a later one begins and ends. The journal allows this, never removes a running record, and keeps the earlier content of each write.
- **Another program's edit.** The replace is repeated only while the sidecar is the one that was sealed. A replaced file that is still there is compared by content, else by size, and has a result of its own when neither tells.
- **The queue.** Every write and read that was taken is counted down once, before its result goes out. A write that joins needs no room. A single request is always taken when nothing else waits.
- **Closing.** A write that waits ends within its two seconds or with the stop request, and the thread ends only when nothing waits any more.
- **The UI thread** takes no lock that is held during file work.
- **Protocol:** the version was raised with the changed messages. The extra work for a sidecar that contradicts itself is two edits in memory, within the limits of the engine.
- **C2A:** apart from finding A, the interface fits. Its text for a full queue exists.
- **Tests:** by reading, each new test can fail. No fixed sleeps: the one short wait asserts that nothing happens, and is marked. All other waits have 60 seconds. All files are in folders that the test made.
- **MSVC:** nothing found by reading that shouldn't compile.

## Runs

- Linux, `aea7322f`: 10 of 10 programs passed (`sidecar_write`, `xmp_engine`, `operation_journal`, `operation_journal_service`, `operation_journal_ui`, `restart_report`, `restart_report_ui`, `meta_roles`, `meta_roles_ui`, `fs_watch`).
- The runs with deliberate faults hadn't produced anything when this was written.

## Unverified

- Finding A comes from reading. The test above decides.
- Everything on Windows, and that each new test really fails without its fix.
- On Linux, the tests that need an unreadable file skip themselves for an administrator. The log doesn't show whether they ran.
- As before: real sidecars from other programs, network drives, full disks, and the time for one key press.
