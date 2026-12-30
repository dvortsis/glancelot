# C1B review, round 2: the fixes for ratings in sidecars

**Verdict: CHANGES REQUIRED** (December 30, 2026)

| | |
| --- | --- |
| Pull request | 131, branch `claude/c1b` |
| Reviewed | `git diff 9c1f896e9fd89b95e15bda7f93a6bf813fa239c2 ffef717015c54888050484daaeadc51d95d311ac`: 3 commits, 9 files |
| First review | `C1B-REVIEW.md` |
| How | By reading, by a fresh reviewer. Nothing was built or run for this round. The Linux run at `ffef7170` is the author's |

Some findings went to the lead and aren't described here. One of them blocks. The line numbers below are those of `ffef7170`.

## The findings of the first review

| # | Finding | Verdict |
| --- | --- | --- |
| 1 | A read that overlaps a write can bring the old marks back | **Partly closed.** `marksRead()`: closed. The grid's cache: a small gap is left, see A |
| 2 | The marks in a result can come from the wrong sidecar | Closed. Each photo keeps its own order of sidecars, and a result is put together by the same function as a read |
| 3 | A result doesn't say which marks the sidecar has | Closed. The worker reads the new content once more, so a result says what a read after it says |
| 4 | A held file that is only busy is reported as another program's edit | Closed for that report, and for a sidecar that another program has open. Windows hasn't run. The waiting has gaps, see C |
| 5 | Tests | Closed on Linux: requests are counted instead of process starts, the prepared change in `stillTrue()` can be reached now, and the missing cases have tests. One of the new tests should fail on Windows, see B |
| 6 | Handoff | **Open.** It isn't in the diff, see E |

Why `marksRead()` is closed: every replace is counted before its write is delivered. A read notes the count before it looks, and delivers under the same lock only when none of its photos had a sidecar replaced since. Otherwise it reads those again, and after five rounds it says "unknown". A replace that is counted late only costs one more read.

## Blocking

### A. The grid's cache can still store an old rating (what is left of finding 1)

`src/app/metadata_keys.cpp:756-783`. While a pass waits for its turn, another pass can store the same photo with the sidecar's rating. The second `find()` returns that entry, and its `overlay` is already the current generation. Only the first `find()` ends there. After the second one the entry goes into the new loop as `inside`. The loop takes a new stamp, doesn't ask the overlay because the generation fits, and stores the entry.

Failure: pass 1 stores 3 stars. Pass 2 finds that entry. The user presses 5, the write lands, and `invalidate()` removes the entry. Pass 2 takes its stamp after that, so `store()` accepts the 3. The photo's size and time don't change with a rating, so the 3 stays, as in the first review. The time for it is short, and it needs the overlay that C2 installs.

Fix: after the second `find()`, an entry of the current generation ends the photo, as after the first: `done(file.key); continue;`. It also saves a store that changes nothing. A test needs a hook between the second `find()` and the stamp.

### B. The row "a long path" of `namesOfAllKinds` should fail on Windows

`tests/sidecar_write_tests.cpp:1108`. The folder alone has more than 400 characters.

- The worker lists it with `fs::directory_iterator(systemPath(path))` (`src/worker/sidecar_server.hpp:41`).
- `systemPath()` gives very long paths back unchanged, on purpose (`src/core/system_path.hpp`, and "part 2" in the long-paths handoff).
- No program here has a `longPathAware` manifest.

So Windows doesn't find the folder, the worker answers "folder", every photo gets `Unreadable`, and `written` is 0 where the test expects 1. `snapshotTarget()`, which the service needs next, has the same limit. Linux can't show this.

For the user it means that ratings can't be saved at such paths on Windows. The refusal is honest, and nothing is written.

Fix, one of two: keep the row for Linux, and on Windows assert the refusal until part 2 of the long paths; or use the long form in the worker and in the snapshot. The handoff should name the limit either way. This is from reading; a Windows run decides.

## Not blocking

### C. Waiting for a file in use (low, Windows)

`src/app/mutation_journal.cpp:95-134`.

- **The new copy isn't waited for.** `ReplaceFileW` also fails while another program has the replacement open, and a virus scanner looks at a file that was just written. `heldOpen()` asks only about the target, so the write fails at once. A new sidecar does wait in that case.
- **The question comes too late.** If the other program closes the file between the failed replace and `heldOpen()`, the answer is "not in use", and it isn't tried again, although the next attempt would work. The error code of the replace would tell.
- **The comment promises more than the code does.** "Together the items of a record wait five times patienceMs" isn't true for new sidecars: `placeNewFile()` waits up to `patienceMs` for each, and doesn't see `stop`.

In all three cases nothing is lost, and the result is a failure or a delay.

### D. Tests and texts (low)

- `translations/glancelot_en_XA.ts` lacks the two new texts of the service. AGENTS.md asks for them before pushing. No test notices.
- `tests/sidecar_write_tests.cpp:284`: the child polls for a file without an end. If the test program is killed, the child stays on the machine for good. Give it a limit.
- Giving up after five rounds, in `readAndAnswer()` and in `loadMetaKeys()`, has no test.

### E. Handoff (must be done before the merge)

- It still says "not ready for review", and that the newer commits were never compiled.
- It names `aHangingWorkerIsNotAskedForEveryPhoto`, which has another name now, and none of the new tests or what must make them fail.
- It doesn't name the red run at `e6115160`, a link error that `ffef7170` fixes, with its cause and lesson.

## What else was looked at and holds

- **The photo is never written.** The diff adds no path to one. The stars inside it are read through the shared open.
- **Trying the replace again** happens only while the sidecar is still the file that was sealed, by kind, identity, size and time. A replace that left the original under its recorded name isn't repeated.
- **No success without a save.** A photo whose sidecars were found starts as Unchanged, but every sidecar gets a result on every path: one that was not reached is Cancelled or Unrecorded. One failed sidecar makes the photo a failure without marks.
- **Cancellation:** the waits end with the stop request, and what was replaced by then is recorded and reported.
- **Bounds:** the names of replaced sidecars are kept only while a read runs. The cache remembers 4,096 invalidations, and then treats every older read as out of date.
- **Locks:** the lock of the counter is taken before the lane's, never the other way round.
- **Names:** sidecars are compared without regard to case. In a folder that distinguishes it, that costs a second look and no wrong answer.
- **MSVC:** apart from B, nothing found by reading that shouldn't compile or work.

## Runs

- Linux, `ffef7170`: 10 of 10 programs passed (`sidecar_write`, `xmp_engine`, `operation_journal`, `operation_journal_service`, `operation_journal_ui`, `restart_report`, `restart_report_ui`, `meta_roles`, `meta_roles_ui`, `fs_watch`).
- The runs that must fail hadn't finished when this was written. By reading the prepared patches, each new test has a change that should break it, except the row "other scripts". Two of the patches change code that only Windows runs, so they need a Windows run.

## Unverified

- Everything on Windows, and that every new test really fails with its change.
- As in the first review: real sidecars from other programs, network drives, full disks, and the time for one key press.
