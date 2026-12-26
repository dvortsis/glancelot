# B2-SLIM-B3 (a) review: what an interruption left behind

**Verdict: CHANGES REQUIRED**

| | |
| --- | --- |
| PR, branch | 125, `claude/b2-slim-b3` |
| Reviewed | `git diff 000f8870 0d330702`, and nothing else. PR 106, which this sits on, has its own review (approved at `fc1b3e6f`) |
| Later head | `68bb5ed3` merges PR 106 and changes documents. `restart_report.{hpp,cpp}` and its tests are the same, so the findings hold there. It wasn't built here |
| Platform | Windows, Release, offscreen. Linux by reading only |

The base of this part is sound: one worker, nothing on the calling thread, one action at a time, a newer look wins, Put back never replaces a file. Two findings block, because the number in the confirmation of a permanent deletion can be wrong, and because an open result can disappear from everything the person can see. Findings 3 to 9 are about codes, promises and waiting times that the window will rely on, so they are cheapest to fix now.

Everything below was tried with a probe program on a real journal in a scratch folder, unless it says "by reading".

## Blocking

### 1. Discard removes more copies than the list says, and the important one can be missing from the list

`src/app/restart_report.cpp:141` calls `journal.keptCopies(s.id)` with its default limit of 256 (`include/glancelot/operation_journal.hpp:175`). `copies` is the size of that cut list, and `more` isn't set. `discard` removes every copy of the operation.

Tried: one operation with 300 sidecar writes. The last one was interrupted and its file is gone, so its kept copy is the only one left.

| | Result |
| --- | --- |
| Rows | 256, all for writes that were done |
| Row for the lost file | none |
| `more` | false |
| `copies` | 256 |
| After Discard | all 300 copies removed, the only copy of the lost file included |

The row can't be reached in another way either: Save a copy removes nothing from the list, so no later row moves up. At the 500-row limit `more` is set, but the rows beyond it are just as hard to reach.

No service writes sidecars yet, so nobody can lose a file this way today. The interface and its confirmation are being fixed now, though.

There is a second half to it. Copies of writes that are **done** are listed exactly like the one that matters. With 20 items the list has 20 equal rows, and only the last one is about a lost file.

Needed: the real number for `copies`; `more` when the list is cut; the copies of unclear items first, and the others left out or marked. A test with more than 256 copies.

### 2. An unclear result on a drive that is away is said once, seen or not, and then is in no list

Tried: an interrupted Trash, and an interrupted rename without a held name, on a drive that is away. `announcementShown()` was never called.

| Start | Announced | `kept` | `unclear` |
| --- | --- | --- | --- |
| 1 | yes, `unknown` 1, `unreachable` 1 | 0 | 0 |
| 2 and 3 | no | 0 | 0 |
| Drive is back | yes | 0 | 0 or 1 |

From the second start on, `state` is "ready" and nothing is listed, so the planned command is switched off. No row gives the operation for a Discard. If the drive never comes back, the record stays for good and nobody can find it.

The reason: the engine reports what is out of reach once. `describe` repeats only what is `reconciled` (line 199), and `look` lists as unclear only what is `reconciled` (line 156). An operation that is out of reach isn't.

A held file or a partial copy on such a drive does get an "away" row, but it too is announced only at the first start, although nobody saw it. The lead decision (`docs/decisions/2026-12-21-b2-slim.md`, test 28) is that these stay announced until the list was really open and visible. The contract text in this PR describes the weaker behaviour ("is announced when that changes").

Needed: a row for such an operation, and the announcement repeated until it was shown. `aKeptFileOnADriveThatIsAway` doesn't look at `announced` while the drive is away; it should, over two starts.

## To fix before the window is built

### 3. A kept file disappears from the list while another window looks at it

`restart_report.cpp:144` leaves out every row that answers Busy, as "a window runs it". A running operation has usually been skipped at line 138 already. What arrives here is mostly a held file whose record another window's check has locked, or whose `journal.lock` is taken.

Tried: with the lock of the record held elsewhere, a second window's check gives `state` "ready", nothing kept, `more` false. Pressing Move to Trash meanwhile answers "busy", and the row disappears with the answer. With a drive that hangs in the first window this lasts as long as the hang. The header already has a "busy" state for this.

The same wrong "ready, nothing kept" comes when the journal's folder disappears after it was opened (tried by renaming it).

### 4. `refused: "away"` when the journal's own folder can't be written

`discard` turns every `Unwritable` into "away" (`restart_report.cpp:402`). Tried with a `journal.lock` that can't be opened: the first Discard answers "away" with an empty `found`. The window then asks for the second confirmation, and that gives the same answer again. "away" should need a file in `found`.

### 5. The list isn't always up to date when the answer comes

The header promises it. Tried: `putBack()` and then `refresh()` before the answer. `finished` says "ok" while `kept` still has the file with `canPutBack` true, because `take` drops the look of the action as older. The next look corrects it. After `check()` and `refresh()`, `announced` comes with `kept` 1 while the list is empty and `state` is "unchecked". (b2) plans a `refresh()` when the view opens, which is exactly this order. An older look is still newer than what is shown, so it can be taken as long as no newer one has arrived.

### 6. The codes can't say what went wrong with Save a copy

"conflict" is the answer to a taken name, a name that Windows can't keep apart, a target in the journal's folder, and a kept copy that is gone. Only `detail` tells them apart, and it is for the log and not translated. The person needs a different sentence for each.

Move to Trash has the same gap: every failure is "unwritable", also on a drive that has no trash (by reading). There the person needs to hear that the file stays where it is and why.

The announcement also has no number of failed items. Of four renames, two done and two failed, it says `done` 2 and 0 for the rest. An operation whose items were all done and that only missed its last line is announced too, as `done` 4 and nothing else. The window can recognise that, but the header should say so.

### 7. An action takes only the operation and the index, not what the person saw

- **The situation changed.** The row said "occupied": another file has the name, so the held one is an extra. Then that other file went away. Move to Trash still moves the held file, which is the last copy by now. A different file under the held name goes to the trash as well. Both can be recovered from there.
- **Two rows with one key.** An item with both a held and a replaced file gives two rows with the same operation and index. Trash on the second row moved the first file. No service writes such an item today, but Overwrite will, and then the interface would have to change.

Passing the `path` and `state` of the row, and answering "conflict" when they no longer fit, settles both.

### 8. An old operation that is settled late loses its kind and folder

`describe` looks operations up in `journal.list()`, which cuts finished ones at 200. Tried with one interrupted operation behind 205 newer finished ones: `kind` and `folder` are empty, although the record has them.

### 9. After a large interrupted operation every action takes many seconds

The times are measured; the cause is by reading, so profile before choosing a fix. `unclearRow` (from line 109) reads every item of the record until it finds an open one with a hidden name. A plain move or rename may have none, so it reads all of them. This happens at every look, and so after every action. `describe` does the same at the check.

Measured on this PC, Release, with other work running, so take the size and not the digits:

| Journal | First check | `refresh()` | One action |
| --- | --- | --- | --- |
| Empty | 14 ms | 16 ms | 15 ms |
| 200 finished operations of 50 items | 89 ms | 46 ms | 30 ms |
| 100 unclear operations | 1.3 s | 0.6 s | 0.4 s |
| 500 unclear operations | 10 s | 3.9 s | 3.6 s |
| 1000 unclear operations | 29 s | 15 s | 14 s |
| **One move of 20,000 files, the last one unclear** | **54 s** | **16 s** | **18 s** |

The last row is an ordinary case: a large move and a power cut. A record can have 100,000 items. Unclear results go only one by one, so the person waits that long each time. With many operations the time grows faster than their number: 1000 take four times as long as 500.

Both loops also run on after a stop request. Closing during a look at the large operation took the full second, and the worker ended only after 8.4 s.

`install()` took less than 1 ms and `check()` returned in less than 1 ms in every case, so the first picture isn't held up on the calling thread. An empty or ordinary journal costs nothing worth mentioning.

Needed: go from the scan straight to the open items, and look at the stop token in both loops. After an action, looking again at that one operation would be enough.

### 10. Tests that can't fail

One change at a time in `restart_report.cpp`, then all of `restart_report_tests`. The control (a look counts as the check) failed three tests. These seven passed all 29:

| Change | Why it matters |
| --- | --- |
| N1: no limit of 500 rows | The handoff names this one |
| N2: no limit of 50 operations | `operationsNotListed` is never checked either |
| N3: closing waits 10 s instead of 1 s | The test allows 20 s, the contract says one second at most |
| N5: `copies` is always 1 | It is the number in a confirmation, see finding 1 |
| N7: a busy row is listed | See finding 3 |
| N10: `unreachable` is always 0 | The window needs it to say that a drive is away |
| N12: four workers instead of one | "One after the other" is a promise of the header |

## Notes, not blocking

- **What was seen can be announced again.** Held file seen, drive away, then something else is announced and shown: the file for what was announced is rewritten without the held file. When the drive is back, it is announced as new. The contract says that it isn't.
- **`refresh()` has no limit.** 1000 calls while a drive hangs make 1000 waiting jobs. One waiting look is enough.
- **A drive that hangs blocks every action,** also for files on other drives, and `busy` stays on. Nothing but closing ends it. The window needs a sentence for that.
- **`kept` in the announcement** is the number of listed rows, so it stops at the limit and doesn't say so.

## What I ran

`restart_report_tests` on `0d330702`, twice:

```
Totals: 29 passed, 0 failed, 0 skipped, 0 blacklisted, 8164ms
Totals: 29 passed, 0 failed, 0 skipped, 0 blacklisted, 6293ms
```

Closing while the check hangs on a drive took 1013 ms, with 1002 jobs waiting; all of them ended after the drive answered.

## Checked, without a finding

- `install()` writes and reads nothing. `check()` returns at once.
- Put back onto a new file with the same name: refused, both files unchanged.
- Discard refuses while a file that the record names is still there, with either consent.
- The platform trash refuses an item that Windows would delete instead of recycle, and sets up COM itself on the worker (by reading).
- The sweep of old temporary copies asks the journal from a worker, so its first use doesn't open the journal on the GUI thread (by reading).

## Unverified

- Linux: nothing was compiled or run.
- A real drive that is unplugged or hangs: simulated with the test hook.
- The real Recycle Bin.
- Records made up by somebody else: only damaged ones were tried, not ones with valid checksums.
- Several windows: tried with the lock of a record and with `journal.lock` held elsewhere. Not tried: two windows that write `announced.txt` at the same time, by reading the last one wins.
- Safe mode: only that `refresh()` without a check changes nothing, through the packet's own tests.
- Timings on a quiet machine, and on a slow disk.
