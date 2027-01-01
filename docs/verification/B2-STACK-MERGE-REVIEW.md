# Review: the merge of main into the file-safety stack

**CHANGES REQUIRED, for PR 129 only.** The other three are approved at the heads below.

| PR | Branch | Head | Approved before at | Verdict |
| --- | --- | --- | --- | --- |
| 126 | `claude/copy-durable` | `a7c0a1b1` | `65bf2ecf` | APPROVED |
| 125 | `claude/b2-slim-b3` | `ca88e5e6` | `266a9711` | APPROVED |
| 128 | `claude/b2-slim-b3-flows` | `ac400e00` | `1019b2bb` | APPROVED |
| 129 | `claude/b2-slim-b3-report` | `d33ca668` | `03fc03ad` | CHANGES REQUIRED |

No branch moved during the review. `main` was `d3abeefe`; since the merged `5bcb9bdf` it has gained only documents. This review read the merges and the later commits, not the approved code again. It is by reading only: nothing was built or run, and the Linux run of `d33ca668` was still waiting.

## What has to change before PR 129 is merged

1. **`restart_report_ui`, `theNoticeFitsBesideAPanel`, the three folder-tree rows.** They failed in the joint run at `03fc03ad`, and nothing since then fixes them. `5ed1f7e2` only makes the last check say where the keyboard focus is (`tests/restart_report_ui_tests.cpp`, `keys()`). The cause is not known. It may be in the product: with the folder tree open, the window that "Show" opens may not get the keyboard. The message from the waiting run should tell. To clear this: that message, then a fix in the product, or the proof that the test is wrong.
   - A lead, not proven: `onInputFocusItemChanged` in `ui/Main.qml` doesn't count the notice as a region, so `focusRegion` stays "tree" while the notice has the keyboard. The rows with the information panel, which pass, differ in this.
2. **One finding was sent to the lead.**

## 1. The places resolved by hand

| Merge | Result |
| --- | --- |
| `2d4a7cd5` (126) | Right. `processItem` keeps main's proof of the source first, then the stack's refusal for a folder with an earlier drive error. The second, equal name check is gone, and main's remains. The New folder dialog has its progress line in the frame's `Body` and its buttons in `actions`. The results dialog says its outcome and the unconfirmed line through the frame's `message`, in place of its own focus and announcement code. `CMakeLists.txt` has the includes of both sides. |
| `eefc4897` (128) | Right. The call with the consent argument and the condition of the footer are both kept. |
| `2ccf639a` (129) | Right. `RatingBadge.qml` and `RestartReport.qml` are both in the module, `kept-files` and `about` both in the registry. |
| `1acc0b6b`, `55f9ffe9`, `b91f385f`, `1af3aacb`, `d33ca668` | No resolution by hand: `git show --remerge-diff` is empty. |

For PR 126 and PR 129, each file outside `docs/` was also compared line by line: what changed between the approved commit and the head is what main changed, plus the places above and the commits of section 3.

## 2. What merged without a conflict

- **Paths given to Windows.** Every call of the stack uses a form that finds very long paths and keeps names with a dot or a space at the end apart. Not all of them go through `detail::systemPath` literally: the copy service uses `winPath()` and the journal's recovery `nativePath()`, both on main already and accepted there by the review of LONG-PATHS-2. The journal's listing of its own folder now uses `systemPath()`; its header comes through `name_guard.hpp`.
- **The order of saving holds on every route:** the file is flushed, gets its name, its folder is flushed, and only then is the copy reported. Overwrite, the copy from a folder whose name ends in a dot or a space, failures and cancellation were followed one by one.
- **No original goes early.** A move removes the original only after the copy has its name, its content and both flushes are confirmed, the two are proven to be different files, and the original is unchanged.
- **RenameFlow and TransferFlow** follow the shared frame: the field or Close gets the focus, Cancel comes before the action, Escape closes, and Enter never agrees to go on without a record. When buttons change their place, `noteNewButtons` is called.
- **Translations:** at all four heads no message is there twice, none is unfinished, and none that the sources use is missing. One message of main is gone, "Failed to create folder.", and nothing uses it any more.
- **Commands:** each is listed once. The three delete commands stand twice in the source, for Windows and for other systems, as on main. The shortcut sheet has 40 rows with `kept-files`, as its test expects.

## 3. The commits after the approvals

`a7c0a1b1`, `549298a5`, `ca88e5e6`, `806deec7`, `f6b0d579`, `b075318a` and `35578322` change documents only. `6fffddc6` replaces the journal's own long-path function by main's. `e30d9f4f`, `be759bd6` and `ac400e00` change tests only. None of them makes a check weaker.

| Failure at `03fc03ad` | Fixed? | Where | Can the test still fail? |
| --- | --- | --- | --- |
| `operation_journal_ui`, `whatStoppedByItselfIsShownBeforeTheWindowGoes(no longer recorded)` | Yes | Only in the test, which is right: the window stays, so the results dialog opens as well, and the notice waits until both are closed | Yes: on the text of the notice, on a dialog that doesn't open, and on a notice that comes too early |
| `restart_report_ui`, `itFitsASmallWindowWithLargeText` (two rows) | Yes, by reading | In the product: `ui/RestartReport.qml` goes to the beginning of the list with `positionViewAtBeginning()`. Before, it used `originY`, which is only an estimate while the first row is out of sight | Yes. Its check is unchanged |
| `restart_report_ui`, `theNoticeFitsBesideAPanel` (three folder-tree rows) | **No** | Only the message of the test is new | Yes |

## 4. Together with C1B

C1B (`claude/c1b` at `fb6ebf7e`) is in `lead/integrate-18`, but not in the newer `lead/integrate-18b` (`c2220012`). Against `lead/integrate-18b` the stack conflicts only in `docs/WORK-QUEUE.yaml`. With C1B:

- **Conflicts:** `docs/WORK-QUEUE.yaml`, and `replaceInPlace` in `src/app/mutation_journal.hpp` and `.cpp`. Keep C1B's signature and its waiting, with the stack's description of what "true with a text" means.
- **A change of meaning without a conflict.** With a name for the old file, the stack's `replaceFileAtomically` also gives a text when nobody could ask the drive, or when the drive reported an error for that folder earlier. C1B takes every text as `Unconfirmed`, records the item as failed and leaves the old sidecar set aside (`src/app/sidecar_service.cpp:833`). So after one drive error, each later rating of a photo with a sidecar in that folder, or below it, would be reported as unconfirmed and leave one more kept file until the program is started again. Records with kept files are never pruned. This needs a decision and a test when the two are joined. The comment of `Unconfirmed` in `sidecar_service.hpp` is then too narrow as well.
- **Nothing else needs a line.** Everything else merges by itself: the journal's own limit for sidecar writes, `app/main.cpp`, which refreshes the list of kept files after a rating, the rows of `path_writes_tests`, `CMakeLists.txt`, and the translations, without a doubled message. C1B was built on an older state of the stack, and the merged files have the stack's newer one; no use of the old `nextFlushBytes` is left.

## Not verified

- Nothing was compiled. The lines for Windows only (the flushes, `long_paths_ui` with its changed call, the Recycle Bin) are not compiled by the Linux run either. The joined head needs a targeted Windows build with `long_paths_ui`, `long_paths_journal`, `operation_journal`, `operation_journal_service`, `restart_report`, `restart_report_ui` and `operation_journal_ui` before the full gate.
- The two fixes of section 3 have not been seen to pass.
- How long `long_paths_journal` takes with the added flushes, against its limit of 300 seconds.
- The real Recycle Bin and a drive that reports errors.
