# B1-REVIEW-R5: round 5 of PR 16

**Verdict now: APPROVED** at `d9a904d9cf2bb69a4fd0ce4349bb6e5bc646666b`; see "Fix confirmed" at the end. What follows is the review of `c7be950`.

**Verdict at `c7be950`: CHANGES REQUIRED.** Two blocking findings. Both are small, and neither is in the code that deletes files.

- **B-1:** the merged head fails `literal_text_ui`. `main` now requires every text element to show text literally, and B1's new dialogs don't.
- **B-2:** the results dialog can say that a file is "still where it was" when the file is gone.

Both findings of round 4 are fixed. I found no way to lose a photo with the two choices the app offers.

- **Reviewer:** a fresh-context local Opus subagent on the lead's Windows PC. I implemented none of B1.
- **Reviewed:** `git diff 48c66fa 7d7da88`, the merge `c07aa5b`, and `c7be950`, at `c7be9502422662629117a5e81bad54e698293cf3`.
- **Environment:** detached worktree at that head, Windows 11, MSVC 2022, Qt 6.8.3, Release, offscreen, in a build slot.

## Blocking

### B-1. The merged head fails `literal_text_ui`

- *What:* `c434979` brought `tests/literal_text_ui_tests.cpp`. It reads every file in `ui/` and wants `textFormat: Text.PlainText` on every label. B1's labels don't have it, so Qt decides for each text whether it is markup. File names appear in many of them, so a name with tags in it can be shown formatted instead of as it is.
- *Where:* 17 labels: `ui/AssetCompanions.qml:95,115,123,131,150`, `ui/RenameFlow.qml:264`, `ui/TransferFlow.qml:259,302,326,333,344,378,409,421,500,501`, `ui/UiRadioButton.qml:73`.
- *Result here:*

```text
FAIL!  : LiteralTextUiTests::everyTextElementIsLiteral() 'problems.isEmpty()' returned FALSE.
FAIL!  : LiteralTextUiTests::everyLiveLabelIsLiteral() 'problems.isEmpty()' returned FALSE.
Totals: 77 passed, 2 failed, 0 skipped, 0 blacklisted, 9600ms
```

- *Why it blocks:* the suite is part of the gate and of `ci-ok`, so this head can't pass, and it undoes for these dialogs what SAFETY-02 made a rule. The handoff's list of tests on the merged tree leaves this suite out.
- *Fix:* add the line the test asks for to each of the 17. Then run `literal_text_ui`, `asset_group_ui` and `translation_coverage_ui`.

### B-2. "Still where they were" about a file that is gone

- *Where:* `src/app/copy_move_service.cpp:1715`. `takeBack` knows whether the original is there, but its `CopyLeft` result doesn't say. `originalUncertain` in `ui/TransferFlow.qml:182` doesn't list `CopyLeft`, so the line below the list (`:514`) appears.
- *Failure:* a copy stops partway, its original can't be found, and the unfinished copy can't be removed. My probe, with the read failing after the first 64 KiB:

```text
source unreadable | source exists true  | copy bytes 65536 | a.jpg: CopyLeft: an unfinished copy could not be removed. Source not removed.
source gone       | source exists false | copy bytes 65536 | a.jpg: CopyLeft: an unfinished copy could not be removed. Source not removed.
```

For that result the dialog adds "Files that weren't transferred are still where they were." The packet's own test expects the line (`tests/asset_group_ui_tests.cpp:552`, last value `true`, and it passes). I joined the two halves; I didn't run them as one test.
- *Why it blocks:* it is untrue in the second case and unproven in the first. This round's rule is that unknown is never treated as an answer. The state table has no row for the two unknowns together. It is rare, and no file is lost by it.
- *Fix:* when `there` is false, report a result of its own that also says the original couldn't be checked, and list it in `originalUncertain`. Add the two rows above as a test.

## The two states without a test

Neither blocks.

- **Numbered names in an unreadable folder.** The number is only a proposal. The file or folder is then created new or not at all (`NewOnly`, `CreateDirectoryW`, `mkdir`), so nothing can be replaced. In a probe the plan couldn't list the target, which held `a.jpg` and `a (2).jpg`: the copy became `a (3).jpg` and both others were untouched. A folder where even a single name can't be checked was read, not run.
- **The new rename sentence.** I ran it: "Unreadable: it couldn't be checked, so it wasn't renamed." It is true, and the file stays. The app doesn't show it yet: `RenameFlow.qml` calls `renamePath`, not `confirmRename`. Before B2 uses that call, the sentence needs a translation and must lose the code word in front.

## The state table against the code

I read every row, on both platforms. All rows match the code except these:

| Row | Difference |
| --- | --- |
| Failed or cancelled copy, partial, original unknown or gone | B-2, when the partial copy also stays |
| Overwrite, the replace fails, original unknown | N-1 |
| Failed copy, partial, original proven gone | The dialog says "The original couldn't be checked", though it was checked and is gone. Harmless |

What I ran beyond the packet's tests, on Windows:

| Probe | Result |
| --- | --- |
| The destination drive disappears at five points (before opening, during the copy, sync, folder sync, right before the delete), for a file and a folder, with and without Cancel: 20 runs | The original was whole every time, and no run counted as a success |
| Cancel at each of the first 45 fault points, with and without losing sight of the original, under keep both, Skip and Overwrite: 270 runs | A whole copy of the photo was always somewhere, and nothing ended as a clean success while the original was still there. Under keep both, the file that had the name was untouched |
| 40 originals last opened 30 days ago, on a PC that records access times | All moved cleanly: reading a file doesn't count as an edit, although the change time is now compared |

**Undo:** the transfer has none, so there is no path to check.

## The merge

- The only hand-made change is the source list in `CMakeLists.txt`. `git show --remerge-diff c07aa5b` shows both sides' files kept.
- The other five files changed on both sides were merged by git, with nothing edited afterwards. `ui/PhotoGrid.qml`, `tests/input_ui_tests.cpp` and the metadata parser are identical to `main`'s.
- So no line was lost, but the two sides don't fit together: B-1.
- `c7be950` changes only the handoff.

## Notes

- **N-1. Overwrite can lose the kept copy later.** `copy_move_service.cpp:1741`. If the replace fails, the original can't be found **and** the copy can't be renamed to a free name, the copy keeps its temporary name. The report names it as kept, but the next Overwrite into that folder sweeps temporaries. In my probe the second transfer removed it. Nothing in the app sends Overwrite today: `TransferFlow.qml:110` passes only keep both and Skip, and paste uses keep both. **Settle it before B2 offers Overwrite.** A name that the sweep doesn't match would do.
- **N-2. Files that are online only.** Reading such a file downloads it, which may change its change time. If so, the first move of it to another drive would be refused as "it changed", and the original would stay. Not tested; nothing would be lost. Worth one try with a real sync folder.
- **N-3. Three places give the same sentence, "It couldn't be read"**, for a missing folder, a removed drive and denied access. True in each case, and enough for now.

The other new sentences are plain and match what happened wherever I could trace them.

## Fail-before

I read the record of 49 mutations and did not rerun it. The two that put round 4's findings back ("any unreadable source counts as gone" and "counts as changed") fail in `aSourceThatCannotBeCheckedIsKept`, whose rows include the removed drive and the pending delete from round 4.

## Test output

Windows, at `c7be950`:

```text
asset_group_tests       225 passed, 2 skipped (and 60 of my probe rows)
copy_move_tests         Totals: 27 passed, 0 failed, 1 skipped, 0 blacklisted, 1110ms
copy_safety_tests       Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 580ms
asset_group_ui_tests    Totals: 66 passed, 0 failed, 0 skipped, 0 blacklisted, 78088ms
literal_text_ui_tests   Totals: 77 passed, 2 failed, 0 skipped, 0 blacklisted, 9600ms
```

`glancelot.exe` builds. Hosted checks when I wrote this: `guard` and `core` on both systems passed; `viewer`, `linux-viewer` and `fuzz-smoke` were still running. I expect the first two to fail on B-1.

## Unverified

- Linux: read only. I ran nothing there.
- FAT, exFAT, a real memory card and a network share. If their times or file numbers are not steady, a move would refuse or warn, not delete.
- `translation_coverage_ui`, `input_ui`, the full suite and the gate.

## Fix confirmed

**APPROVED** at `d9a904d9cf2bb69a4fd0ce4349bb6e5bc646666b`. I reviewed only `git diff c7be950 d9a904d`: `2f3da62` is the fix, and `d9a904d` changes the handoff and the evidence.

**May the same reviewer confirm it?** I think so. B-1 is one line on each label. B-2 is the change this review asked for, and the two added cases use the same check. The fix changes only which sentence is chosen: what is removed, and under which conditions, is the same as before.

| Question | Answer |
| --- | --- |
| B-1, every label | Fixed. `literal_text_ui` passes, and it reads every file in `ui/`. A new test puts tags in names in both dialogs |
| B-2, a partial copy that stays | Fixed. Original gone: "the original wasn't found". Original unreadable: "couldn't be checked". Neither adds "still where they were". A test goes from the service to the dialog |
| A partial copy that was removed | Now also tells "wasn't found" from "couldn't be checked". That was a harmless difference in my table |
| A file that can't be opened, a folder that can't be listed | The original is looked at again. Only one that is there keeps the old result, and with it the line "still where they were". Otherwise it is "It couldn't be read", without the line. All true |
| `CopyLeft` has a new meaning: the original was read and is there | Only `ui/TransferFlow.qml` reads it. `PartialLeft` and `Interrupted` are tested after their longer forms, so no code is taken for another |
| The 3 new strings | All in the catalog, each with its `%1` where it has one |

**The two cases without a test don't matter here:**

- *A single file that can't be opened.* One line, with the same check and the same two results as the folder, which has a test. It only chooses a sentence.
- *An original that changed and then disappeared.* `takeBack` is called with "it changed" only after a complete copy was verified. For a complete copy whose original isn't there, it returns "the copy couldn't be confirmed" one line earlier and removes nothing. So the new condition for this case can't be reached. It does no harm, and the result was already right.

N-1 (Overwrite) and N-2 (online-only files) stay open, as the handoff says. N-1 has to be settled before B2 offers Overwrite.

Windows, at `d9a904d`, in a build slot:

```text
literal_text_ui_tests   Totals: 79 passed, 0 failed, 0 skipped, 0 blacklisted, 14796ms
asset_group_ui_tests    Totals: 70 passed, 0 failed, 0 skipped, 0 blacklisted, 117718ms
copy_move_tests         Totals: 27 passed, 0 failed, 1 skipped, 0 blacklisted, 1926ms
asset_group_tests       Totals: 228 passed, 0 failed, 2 skipped, 0 blacklisted, 18400ms
```

I read the record of the 7 new mutations and didn't rerun it.

**Not verified:** Linux, the hosted `viewer`, `linux-viewer` and `core` jobs on this head, which hadn't finished, and the full gate.
