# KEPT-FILES-CLEAR: review

**Verdict: CHANGES REQUIRED.** One blocking finding, in existing tests. The feature itself has none.

| | |
| --- | --- |
| Pull request | 154, `claude/kept-files-clear` |
| Reviewed head | `a7f279a56a13ebd6da0c14c7d0ace2cdacd16b75` (code `1f6a04d45c02ed2b7ee6e4bfb43a2608466932fc`) |
| Base | `a975192021264ee4a99c8c4a6308ca20db447ac2` (`claude/c1b`, PR 131) |
| Read together with | `82f95f95c4566f3dd5595560f44f335159088ce7` (`claude/journal-speed`, PR 148) |
| Method | Reading only. The reviewer built, ran and measured nothing |

Scope: the service (`restart_report`), the journal and trash code that it calls, the window (`RestartReport.qml`), the tests, the CMake files, the translations and the handoff.

## Blocking

### B1. Three existing tests no longer pass

In `tests/operation_journal_service_tests.cpp`, three tests wait for the cleanup after a transfer, but they don't install a journal. On this head they need one (`src/app/mutation_journal.hpp`, 96-101).

| Test | Line | What fails |
| --- | --- | --- |
| `aTransferDoesNotWaitForTheSweep` | 1552 | `QVERIFY(sweep.reached())` at 1563, after 20 s |
| `aLeftoverIsLookedAtAgainBeforeItGoes`, all five rows | 1629 | `QVERIFY(sweep.reached())`, after 20 s in each row |
| `aRunningCopyOfAnotherWindowIsNoLeftover` | 1666 | The last `QCOMPARE(partials(), 0)`. The check before it, that one is left, can't fail any more |

The six waits alone take 120 s of the program's 180 s limit, so the run may also end as a timeout.

Fix: install a journal in these tests, as `closingInTheMiddleOfASweep` does with `rig.install()`, and keep their expectations. The handoff names only the two tests of `copy_move_tests` as changed for this reason; add these three. In the third, show that the check of the running copy can fail again.

## Not blocking

1. **The error of the drive is known to one process only** (`copy_safety::isInUnsavedFolder`). A second window, or the next start, doesn't know of an error that the first one got, and offers the button. The other checks still apply and the files go to the trash, so nothing is lost for good. Name it under "Limits" in the handoff.
2. **"The list says why" isn't always true** (`RestartReport.qml`, `movedText`). A file that is gone by then, for example because another window moved it, counts as not moved, but is no longer in the list. With two windows that can be most of them. Count these apart, or leave the sentence out when no such file is listed.
3. **One busy moment stops a whole change** (`restart_report.cpp`, `moveAllToTrash`). If another window holds the lock of a change at the one look at its record, all its files are left as busy, with no second try. Trying again is safe and easy for the person.
4. **The time still grows with the square of the files in one change.** The new code reads the record once, but the journal reads it again for each file that it moves (`claim`, called by `trashBackup`). `manyOfThem` prints the time for 500 files; the window lists up to 10,000. Look at the printed time in the first run.
5. **"Can be read" is a weak check** (`isWhole`). It misses a sidecar that was cut right after a `>`, or damaged without zero bytes. The question promises only that each file is checked, and the trash keeps the earlier version. Comparing with the recorded checksum of the result first would be stronger.
6. **In the trash the files have technical names**, such as `.~gb0123abcd.tmp`, so a person can't tell which photo one belongs to. The button for a single file has the same limit.
7. **After a power cut a moved file can be back in its folder while the journal says that it went.** That leaves one copy too many, never one too few. The button for a single file has the same limit.
8. **Small points in the window.** On a drive without a trash every file is tried, though all fail for the same reason. "Stopping after this file…" isn't announced to a screen reader.

## What was checked

- **Losing the only good version.** The sidecar is looked at, and the earlier version is compared byte for byte with the journal's copy, right before each move. A sidecar that is gone, cut off, empty, a folder or a link keeps its earlier version in place. The journal and the trash code check the file's identity again. What changes after that ends in the trash, not deleted.
- **No trash, or a full one.** Nothing on this path deletes for good: Windows refuses an item that would be, and Linux only renames.
- **The record read once for all files.** It decides only which files are candidates. The record's item, both contents and the folder are looked at again for each file.
- **Two windows, or a rating at the same moment.** Both use the lock of the change; the later one gets "busy" or "changed". C1B's service notices an earlier version that is gone and keeps the new one.
- **A crash between two files, or between a move and its result.** The next check finds the file gone and settles the record.
- **Cancel and closing.** Cancel is looked at before each file. Closing waits about one second and then leaves the work behind.
- **With PR 148.** `git merge-tree` joins both without a conflict. A change that still has held files isn't pruned, so "Move all" can't lose its record in the middle.
- **The window.** The question opens with the focus on Cancel. The order of Tab, the focus after Cancel and at the end, the reason beside the disabled button, the singular forms, the notice after closing and wrapping in a narrow window read correctly. All 40 strings in the changed lines are in the translation file. Read for it: application-interface-design, design-review, layout-spacing, responsive-layout, motion-ui and typography-ui.
- **Tests.** No fixed sleep and no explicit deadline under 10 s was found in the new tests. No compile error was found, including in the code for Windows only.
- **Grant.** The 14 changed files match the list in the handoff.

## Unverified

- Everything that needs a build: compiling, all tests, the 33 planned faults and the times of `manyOfThem`.
- The real Recycle Bin and the real trash, a drive that reports errors, and a real screen reader.
- How the window looks. The layout was judged from the source.
