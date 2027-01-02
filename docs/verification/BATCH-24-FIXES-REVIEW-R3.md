# Batch 24: review of the last fixes, third round

| Part | Commits | Verdict |
| --- | --- | --- |
| A, when a copy is removed | `fac7d69d`, `f2f70db8` | **CHANGES REQUIRED**, one point |
| B, many starts make one window | `8e50a2ef` | **APPROVED** |
| C, warnings of the main thread | the commits of `claude/marks-heap` | **APPROVED by reading**, if the runs below are as they should be |
| D, the other test fixes | `8fc2c23e`, `1c41d6d8`, `a6591c70`, `aead3179`, `d0958709`, `142a7aeb` | **APPROVED by reading**, if the runs below are as they should be |

- Range: `72cc7ef7..17c3f1d3b8a62e2d3f929b27787175e25b322fb0` on `lead/integrate-24` (PR 182). `859cc662` and its revert `dda99a3d` cancel out.
- Also read: `41504d5ee8bc1507925566c451b720ee9c62b307`, one commit later, because the range needs it (part D).
- Reviewer: fresh, wrote none of it. Method: reading, and the logs that existed. Nothing was built or run for this review.
- **No log shows yet that this head compiles.** The Linux runs of `f2f70db8`, `8fc2c23e` and of the joined head were still waiting. Reading found no compile error.

## Part A: when a copy is removed

### Blocking

**A1.** Private finding, `src/app/copy_move_service.cpp`. The details went to the lead. The fix is small and needs new test rows. A review of that diff is enough afterwards.

### What is right

- **The look and the removal are about the same files.** The original is looked at again right before each try to remove a whole copy, also between the tries while another program has the copy open. The source is known by its path and its identity, the copy by its open handle, its temporary name or its identity.
- **Every way to stop, while the app runs.** After an error, a cancel, a full or vanished drive, or a copy that is in use, either the original was seen in its place or the whole copy stays. With Overwrite the old file isn't touched before the new one is checked, and a copy that is kept gets a numbered name. With Skip it stays when the original isn't there.
- **Drives.** Without lasting file numbers (FAT, exFAT, many network shares), a source that was edited counts as another file, so the copy stays. The contract says so. Without a creation time the same holds. A link whose target changed, or that leads nowhere, keeps the copy. Hard links, and a source whose name only changed its case, count as the same file.
- **The text names the right file:** the numbered name when it got one, otherwise the temporary one. All new codes are known to `ui/TransferFlow.qml`, and the generated translation is in step.
- **Nothing piles up.** At most one file stays for each item that stopped, under an ordinary name. Only one that could get no name keeps its temporary one. It is read-only then, and the message names it.
- **Cost.** One more look at the source for each file, beside several that exist. Everything else runs only when an item stops.

### Not blocking

- **A2.** Private finding, `src/app/copy_move_service.cpp`. The details went to the lead.
- **A3.** `keepCopy`, when the copy was closed by a try to remove it and was never saved because of a cancel: the contents aren't flushed, and the message doesn't say so. The Overwrite path opens the file again and flushes it.
- **A4.** A whole copy that is longer or shorter than planned, whose source was edited, and that can't be removed, is called "an unfinished copy". The source is there, so it does no harm.
- **A5.** On drives that change their file numbers by themselves, a cancel after the last byte can keep the copy and say that the original isn't what was copied. It asks to check both, so it does no harm.
- **A6.** In the message of the Overwrite path, `notCompared ? notComparable` can't be reached any more.

## Part B: many starts make one window

`make()` creates the folder level by level and looks again after a refusal, so a process that loses the race still finds the folder. The recursion ends at the root. The Windows log of `bb14b649` proves both directions: with the fix, 100 files opened at once make one window; with only the tests, `startedAtOnceMakeOneWindow`, `everyoneHasTheFolderWhenManyMakeIt` and both rows of `aHundredFilesAtOnce` are red. On Linux these tests can't fail through this fault, since the folder is made in another way there.

## Part C: warnings of the main thread

- **The cause is proven.** In the Windows log of `e0d0359f`, all four probes with `QTest::failOnWarning` and a second thread that warns end with a damaged heap, and all four with the new call pass.
- **Real warnings are still caught.** Those of QML always come from the main thread. The programs that look for a process that was destroyed too early use the decoder and the thumbnails, whose processes belong to the main thread. Fatal messages, and those before the app exists, are passed on as well. No use of the old call is left.
- **The narrowing is as small as it can be:** only the thread decides, and what other threads say still goes to the log.
- **C1, not blocking.** The comment says that the processes for pictures warn from the main thread. Those for animations and sidecars belong to a worker thread, so a warning of theirs isn't caught. No test that looks for it uses them today. Say so in the comment.
- **C2, not blocking.** No test shows that a warning of the main thread still makes a test fail. One control with a warning on purpose would.

## Part D: the other test fixes

All still test what they were for, and can fail.

- `8fc2c23e`, `142a7aeb`: wait for two frames without movement before a click, with a deadline.
- `1c41d6d8`: compares folders and ignores only the kind of separator.
- `a6591c70`: the line is higher than the page on purpose.
- `aead3179`: a folder at the longest path is made and recorded; a longer one is refused with the text and without a record.
- `d0958709`: on Windows the file is held open, so that it really can't be read.
- **`41504d5e` is needed.** At `17c3f1d3`, `twentyQuickKeys(each when its photo shows)` is red in most Windows runs, because the test asked only the service while the controller still held a mark back. The fix waits for both. It doesn't hide a lost mark, since the files are compared afterwards.

## Runs that the verdict needs

To be checked on `lead/integrate-24` with the fix of A1, or on a head that holds it:

1. **Linux, all tests** (`build-once`, a head with `41504d5e`; `46c2ccc3` has it, `75ede9d0` doesn't): it compiles, and everything is green. By name: `operation_journal_service`, `file_safety_02`, `asset_group`, `asset_group_ui`, `single_instance`, `culling_ui`, `compare_panes_ui`, and the programs with the new header (`acceptance`, `folder_tree`, `grid_ui`, `thumbnail`, `window_slot`, `metadata_inspector_ui`, `rating_badge_ui`, `recovery_ux`, `capability_ui`).
2. **Faults of part A**, Linux and Windows (`original`, `second`, `mismatch`, `faults`): red exactly where their plan says so. They have to run again with the fix of A1.
3. **Faults of part D** (`b24-8fc2c23e-fault-a`, `-fault-b`): red in the rows that `BATCH-22-24-FIXES-REVIEW.md` names.
4. **Windows:** `culling_ui` green with `41504d5e`; the other programs with the new header compile and are green. So far only `culling_ui` was built with it there.

## Unverified

Real FAT, exFAT and network drives, a drive that is pulled out, and a power cut were judged by reading only.
