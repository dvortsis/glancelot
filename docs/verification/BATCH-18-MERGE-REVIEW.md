# Review of the merge in integration batch 18

**Verdict for `2fe28c8e` (PR 139, without C1B): APPROVED.** It is `c2220012`, approved before, with one test fix on top. The first batch, `425e84b8` (PR 138), got CHANGES REQUIRED. That review follows below as history.

## The rebuilt batch, `c2220012`

| | |
| --- | --- |
| Pull request | 139, `lead/integrate-18b`; it replaces 138 |
| Head | `c222001220f13f1d9d6f3918541f325f35a57ce6` |
| Base | `main` at `d3abeefe` |
| Method | Reading only, with the same small scripts as before. Nothing was built or run |

**The blocking finding is closed.** The batch holds PR 118 (`3c8781e9`), PR 137 (`e1f833b0`), two merges and two commits of the lead, and no other commit. No commit of PRs 125, 126, 128, 129 or 131 that isn't on `main` is in it, and nothing in the code names the files of C1B.

| Checked | Result |
| --- | --- |
| Files changed against `main` | 28. All belong to the two packets, except `CMakeLists.txt` and `tests/step_without_listing_tests.cpp`, which are the lead's |
| Packet files against the packet heads | Equal, except `ui/Main.qml`, which `main` had changed too. Against `main` it gains only the `visible` binding of PR 118 |
| Merge `fe370b44` | One conflict, in `src/app/animation_controller.cpp`. The side of PR 118 stays, and the file is equal to the one reviewed in section 1 below |
| Merge `0dfcbdb1` | One conflict, in `docs/WORK-QUEUE.yaml`. The file is equal to `main` |
| The lead's two commits | The two include lines, once each and in the same places, and the same test fix as in section 3 below |
| `translations/glancelot_en_XA.ts` | 906 messages: the 905 of `main` and the one of PR 137. None twice, none missing |
| The rule in `tests/path_writes_tests.cpp` | 132 places in `src` and `app`, all accounted for, and all counts match |
| Test programs | `animation_stream`, `animation_visibility_ui` and `open_in_file_manager_ui` each have a target, a test and their sources once. No include or test name is there twice |

The note about the window for kept files doesn't apply here, because that window isn't in this batch.

**Not verified:** the build and every test, on Linux and on Windows, and a TIFF file with several pages at a very long path.

**Test fix on top, `2fe28c8e300c278b0e54671a04854d1332ef841f`: APPROVED.** One commit, which changes only `aVeryLongPath` in `tests/platform_integration_tests.cpp`. The row now asks whether the shell got the same file, not the same spelling. It can still fail: another item, such as a neighbour or the folder above, is another file; an empty answer becomes a bare `\\?\`, which can't be opened; and on an error `equivalent` returns `false`. The checks of the number of calls are unchanged. As before, the row also passes when the answer is no, without a comparison. Checked by reading; the lead reports it red at `c2220012` and green at this head on the Windows gate machine.

---

# History: the first batch, `425e84b8`

**Verdict: CHANGES REQUIRED.** The merges themselves are right. But the batch also brings earlier states of four other open pull requests, and those aren't approved as a whole.

| | |
| --- | --- |
| Pull request | 138, `lead/integrate-18` |
| Head | `425e84b8bfa4b022213a965b721d0b5b2da487cd` |
| Base | `main` at `5bcb9bdf`, later `d3abeefe` (documents only) |
| Method | Reading only, with small scripts for the catalog and for the list of places that write by path. Nothing was built or run |
| Reviewer | Fresh context, implemented nothing here |

## The packets and their reviews

| Packet | Head in the batch | Reviews |
| --- | --- | --- |
| PR 118, ANIMATION-STREAM | `3c8781e9` | `ANIMATION-STREAM-REVIEW-R4.md`: approved up to `5e833b94`. Only the handoff changed after it |
| PR 131, C1B | `fb6ebf7e` | `C1B-REVIEW-R4.md` (up to `d4bb6c58`) and `C1B-MERGE-REVIEW.md` (up to `fb6ebf7e`): approved, **without the base it is stacked on** |
| PR 137, OPEN-IN-FILE-MANAGER | `e1f833b0` | `OPEN-IN-FILE-MANAGER-REVIEW-R2.md`, section "e1f833b0": approved |

## Blocking: the base of C1B comes along

C1B is stacked on PR 129, which is stacked on PRs 128, 125 and 126. None of the four is on `main`. The reviews of C1B start at `4ff9bfca` and leave out what is below it. So the batch also merges these states:

| Pull request | State in the batch | Last approved state (`B2-SLIM-B3-LAST-FIXES-REVIEW.md`), not in the batch |
| --- | --- | --- |
| 126, COPY-DURABLE | `846db7cb`, approved in round 3. Later rounds found blocking faults | `65bf2ecf` |
| 125, B2-SLIM-B3 | `34854b09`. The next review, of `bd204de1`, asked for changes | `266a9711` |
| 128, B2-SLIM-B3 file dialogs | `40cf0514`. The first review, of `04627004`, asked for changes | `1019b2bb` |
| 129, B2-SLIM-B3 report window | `4ff9bfca`. The first review, of `e3b17a44`, asked for changes | `03fc03ad` |

That is about 2,400 added lines in `src`, `app`, `include` and `ui`. `app/main.cpp:230` also switches the operation journal on, which the queue and PR 129 allow only after PR 126. The description of PR 138 names none of this.

Three published blocking findings are still open at this head:

| Place | Finding |
| --- | --- |
| `ui/RenameFlow.qml:65` | `B2-SLIM-B3-FLOWS-REVIEW.md`, 1: a rename that waits for an earlier one doesn't count as running, so closing the window can drop it without a word |
| `ui/RestartReport.qml:289` | `B2-SLIM-B3-REPORT-REVIEW.md`, B1: "This won't come up by itself again" isn't true |
| `src/app/restart_report.cpp:231` | `B2-SLIM-B3-REVIEW-R2.md`, A: an unclear result has no row if its operation has copies of finished writes. It needs sidecar writes, which nothing in the app starts yet |

One finding was sent to the lead.

**Fix:** take C1B out and build the batch again from PRs 118 and 137. C1B follows when PRs 126, 125, 128 and 129 have landed, or together with them. Merging the present tips of the four isn't enough by itself: the stack has changed since these approvals. `main` was merged into it, in part by hand (`2d4a7cd5`, `eefc4897`, `2ccf639a`), and there are new code commits, such as `6fffddc6` and `5ed1f7e2`. I found no review of these.

**What carries over to a batch without C1B:** questions 1, 3 and 4 below, as far as they concern PRs 118 and 137. Only the new merges then need a look.

## 1. The conflict in `src/app/animation_controller.cpp`: right

- **The check that was dropped** (`fileStamp()` in `load()`) asked the drive on the UI thread. A file that is missing now ends in the worker: the stream says "still", and the controller clears itself and sends `loaded`, as before but a moment later.
- **Long paths and odd names:** `AnimationFile::openFile()` (`src/app/animation_stream.hpp:119`) is the only place that opens the photo, also when it opens it again. It uses `openSharedRead()`, which takes the long form, allows deletion, and refuses a name that Windows would mix up. Size and time are read from the open file, not by its path. GIF, WebP and TIFF all go through it.
- **The one other open,** in `memoryLimitIn()`, reads the system's own memory limit on Linux, not a photo.
- **Nothing else is lost.** Since the merge base, `main` changed only this check and one include in the file. `pictureCount`, `withPlainClearPixels`, `readFirstPicture` and `readPage` are used in the stream (lines 586 and 636 to 648).
- **Tests:** `long_paths` plays a GIF of two pictures at 300 and 1,000 characters and in folders with a dot or a space at the end. By reading, it passes. No test opens a TIFF file with several pages at such a path.

## 2. What merged without a conflict

| Place | Result |
| --- | --- |
| `viewer_controller.*`, `command_registry.cpp`, `ui/Main.qml` | Every addition of each side is there once. They don't depend on each other |
| `platform_integration.*` | Changed by PR 137 only. Nothing uses the old form or the removed `explorerProgram()`. One caller has another meaning now: see the note |
| `translations/glancelot_en_XA.ts` | 1,039 messages, none twice. None of `main`, C1B or PR 137 is missing, and there is none that no side has |
| `tests/path_writes_tests.cpp` | Its rule, applied by a script: 141 places in `src` and `app`, all accounted for, and all counts match |
| `docs/WORK-QUEUE.yaml` | Equal to `main` |
| Conflicts inside the packet branches | `994deab6` is covered by `C1B-MERGE-REVIEW.md`. `58291af0` and `e4b2304c` (`ui/TransferFlow.qml`) keep both sides, but belong to the base of C1B. `06ed5716` left merge marks in a contract, which `be5bd3bc` removed |

**Note, not blocking: "Show in folder" in the window for kept files.** `ui/RestartReport.qml:248` takes `false` from `revealInFileManager()` as "couldn't be opened". Since PR 137, `true` only means that the request was taken. If the file is gone or its drive is away, the window says nothing, and the message appears in the status behind it. PR 129 has the same at its present tip, so it is best fixed there.

## 3. The lead's commits: right

- **The two include lines** stand where the handoffs ask for them, and once each.
- **The test fix** (`tests/step_without_listing_tests.cpp:182`), for 60 photos:

| Start | Direction | Places |
| --- | --- | --- |
| 1, 2 | forward | 1 to 3, 2 to 4 |
| 58 | forward | 58 to 60 |
| 59, 60 | back | 59 to 57, 60 to 58 |

- **With the filter,** the number and the count are those of the whole folder, so the line says nothing about how many photos match. The one filtered row is sorted by name and starts at `p0032`, with `p0042` and `p0052` after it, so it holds. It wouldn't hold for a filtered row that starts at one of the last two matches, for example in a shuffled order.
- **It can still fail:** a step that goes nowhere breaks `there[0] != there[1]`, a wrong way back breaks `there == back`, and a listing breaks the count.

## 4. Test programs: built and registered

`animation_stream`, `animation_visibility_ui`, `sidecar_write` and `open_in_file_manager_ui` each have a target, a test and their sources once. The same goes for `restart_report`, `restart_report_ui` and `operation_journal_ui`, which come with the base of C1B. No include, test name or source is there twice, and no file in `cmake/` is left out.

## Not verified

- The build and every test, on Linux and on Windows.
- A TIFF file with several pages at a very long path.
- The contents of PRs 125, 126, 128 and 129 beyond the findings named above.
