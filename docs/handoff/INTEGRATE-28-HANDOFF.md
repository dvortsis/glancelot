# Batch 28: the join, step 1

Branch `lead/integrate-28`, PR 214 (draft), on `lead/integrate-27` at `64738daf`. Merged in this order, each with `--no-ff`:

| What | Head | Merge | Review |
|---|---|---|---|
| MARKS-PORTIONS (PR 204, C2B) | `7176763f` | `a7d2e758`, no conflict | `MARKS-PORTIONS-REVIEW-R4.md`: approved at this head |
| MARKS-WAITING (PR 206) | `83e16388` | `472def43`, no conflict | `MARKS-WAITING-REVIEW-R2.md`: approved at this head |
| SMALL-JAN2 (PR 205) | `d66bd5b6` | `59e1cc69`, no conflict | `SMALL-JAN2-REVIEW.md`, `-R2.md` and `TESTS-JAN2-REVIEW.md`: approved up to this head |
| D4 (PR 203) | `8cee33cc` | `f9d1578d`, conflict in `tests/render_reuse_tests.cpp` | `D4-REVIEW-R2.md` and `D4-REVIEW-REMOTE.md`: approved up to this head |
| RUNBOOKS (PR 208, F5B and F7) | `08bd1226` | `2768dfff`, conflicts in two runbooks | **None found** |
| MARKS-PORTIONS once more | `ea7c0551` | `f172d5c8`, no conflict | **None found** for `7176763f..ea7c0551`: one change in a test (`623a5916`), and the handoff |
| D4 once more | `e487d677` | `a1628961`, no conflict | **None found** for `8cee33cc..e487d677`. It is point 1 of `D4-REVIEW-REMOTE.md` |

**Not in here yet:** TEXT (PR 193), F3 (PR 24), KEYBOARD-PAN (PR 210), SETTINGS-LIMIT (PR 212), and the fix for the Stop button's test on Windows, which goes to `lead/integrate-27`.

`scripts/ci/packet_commits.py` ends with 1 for every packet, because it compares with `main` and the branches stand on batch 27, which isn't there yet. So `git log 64738daf..<head>` was read for each: only the packet's own commits, and merges of `lead/integrate-27`.

**Nothing was compiled or run when this was written.**

## What was written for the join

The reviewer of the join reads these. The first two change what the app does.

| | Commit | Place | What both sides wanted | Now |
|---|---|---|---|---|
| a | `133cb3c6`, `15b1abe1` | `culling_controller.cpp`, `lookAtWaiting()` | MARKS-PORTIONS made the check of kept marks list the folder itself. MARKS-WAITING brought a second such check, at the start of the app, written before that. **Git joins them without a conflict**, and the second one went by an earlier listing | `service.reader({}, true)`, as in `checkKept()`. By this answer a mark leaves the file for good. With an earlier listing, one could go as "saved" although a second RAW file has come since and nobody can tell whose sidecar it is |
| b | `d63b12fb` | `sidecar_service.cpp`, `SidecarService::reader()` | Up to 16 photos that seem to have no sidecar were answered without a listing, also for a strict reader. Only `.xmp` and `.XMP` are looked for there, so where capital letters count an `IMG.Xmp` was missed | A strict reader always asks for a listing. Only the two checks of kept marks are strict readers, so the grid isn't slower. If the folder can't be listed, the marks are kept for later |
| c | `e19bc42a` | `tests/canvas_stage.hpp`, `tests/render_reuse_tests.cpp` | D4 moved the parts of `render_reuse_tests.cpp` into `canvas_stage.hpp`, with its own `hasDesktop()`. Batch 27 moved that function into `desktop_session.hpp` | `render_reuse_tests.cpp` has neither (D4's side, in the merge). `canvas_stage.hpp` includes `desktop_session.hpp`, last because it brings `windows.h`, and keeps `NEED_A_DESKTOP` |
| d | `a5ffed09` | `cloud_files_tests.cpp`, two places | Where the test's own sync program couldn't make the folder "Album" or free a file, the test was skipped | `QVERIFY2` with the same text. Where there is no desktop, `NEED_SYNC_ROOT` still skips earlier |
| e | `47ded311`, and the merge `2768dfff` | `docs/runbooks/README.md`, `second-monitor.md`, `monitor-colours.md` | PR 208 sorted all checks into three lists; D4 had added its runbook to the old table | PR 208's text. All seven checks of the monitor colours are in list A, the user's. Check 7, a real remote desktop session, needs a monitor with a profile, a second PC and a sign-in, which an agent hasn't. So A7 takes 20 minutes instead of 15, and the list 178 instead of 173. "Draft for packet F5B" and "must contain D4" are gone |
| f | | `instance_router_line.cpp` | | Left alone. PR 193 corrects `make()` there |
| g | `51944f81` | `fs_revision.hpp`, comment on `End` | `MARKS-PORTIONS-REVIEW-R4.md`, point 2 | A folder that goes away after its last name was read is `Whole`, not `Broken`. Only the comment |

Two sentences of `MARKS-PORTIONS-HANDOFF.md` are out of date through b: in the table "What decides about files", "Without one when it asks for 16 photos or fewer and none of them has a sidecar at that moment", and decision 6, "The check of kept marks doesn't".

## Places where two packets meet without a conflict

Files that two packets change, each read as it is now:

| File | Packets | Result |
|---|---|---|
| `culling_controller.cpp`, `.hpp` | 204, 206 | Point a. Otherwise they work on different things: 204 on the pass over a folder and on `settle()`, 206 on the file of kept marks |
| `CMakeLists.txt` | 204, 206, 203 | One include line each |
| `docs/SUPPORTED-CAPABILITIES.md` | 206, 203 | Different rows |
| `translations/glancelot_en_XA.ts` | 205, 203 | Compared with all five branches: no entry double, none lost, 1934 in all. `pseudolocalize.py` changes nothing. The join adds no text. `lupdate` wasn't run, because nothing of Qt is run on the PC |

Places that meet in meaning only:

- **The offer's text (205, 206).** 206 offers all marks after five seconds if the drive still sleeps, and puts the offer right later. 205 lets the notice on the screen follow when the offer's text changes. Together the person sees the right number without doing anything. Each half has its own test, both together have none.
- **`tests/path_writes_tests.cpp` (batch 27, 206).** The number of places in `kept_marks.cpp` that write is the one of 206, and it fits the file.
- **The state "remote session" of 203** is also in the list of capabilities, which has the sentence "The system doesn't tell Glancelot this monitor's colour profile, so photos are shown in sRGB."

## New tests

| Test | Shows | Red when |
|---|---|---|
| `marks_waiting`, `theLookListsTheFolderItself` | A mark isn't taken for saved by an earlier listing | a is taken back |
| `marks_waiting`, `theLookKnowsEverySpelling` | A mark that is in `IMG.Xmp` isn't offered | a or b is taken back, on Linux. On Windows it is green either way, because there `IMG.Xmp` is `IMG.xmp` |
| `marks_portions`, `aStrictReaderKnowsEverySpelling`: no sidecar, `IMG.Xmp`, `IMG.jpg.Xmp` | The marks are found, with one listing | b is taken back: all three rows on Linux, the row "none" on Windows |

c, e and g change nothing that runs. d turns a skip into a failure and runs only on Windows, on the desktop; it has no fault of its own.

## Runs

None has ended. To be read by the lead:

| Run | Has to show |
|---|---|
| `b28`, `all`, Linux: the whole suite | All green. `sidecar_write`, `kept_marks`, `marks_waiting`, `marks_portions`, `output_colour`, `render_reuse` and `cloud_files` say most about the join |
| `b28`, `faults`, Linux | Red: `join_fault_a`, `join_fault_a_spelling`, `join_fault_b`, `join_fault_b_waiting`. Green: `marks_waiting`, `marks_portions`, `join_control_waiting`, `join_control_portions` |
| `b28`, Windows: all targets, the packets' programs, then the faults | Green, apart from the Stop button's test in `cloud_files_ui`, whose fix comes with step 2. With the faults red only `join_fault_a` and `join_fault_b`. `join_fault_a_spelling` and `join_fault_b_waiting` are green there. Started over SSH, programs that need a desktop skip; those belong to the full gate |

## Decisions taken

- **Check 7 of the monitor colours is the user's**, and not "good to have": `D4-REVIEW-REMOTE.md` calls it the only proof for the way back from a remote session. Who has no second PC writes that down and is done.
- **The exception of b went for every strict reader**, not only for systems where capital letters count. Otherwise Linux and Windows would take different ways. Decision 6 of MARKS-PORTIONS left the exception because the check "runs at the start and mostly finds nothing". It costs one listing for each folder with kept marks, on a thread of its own, and only when the file says that marks were waiting, or when the person has them saved. The offer waits five seconds for it at most.
- **The ui-design-skills weren't read for the join.** It adds no control, no layout and no text on the screen.

## Where step 2 will meet this

From trial merges of each branch with this one, none of them kept:

| Packet, head | Conflicts | Also read there |
|---|---|---|
| TEXT, `7d39c98d` | `ui/Filmstrip.qml` (205: a click takes the open photo as the grid does; TEXT: one Tab stop, names for translation) | `ui/Main.qml`, `CullingBar.qml`, `DeleteFlow.qml`, `DetachedPaneHost.qml`, `PhotoGrid.qml`, `cloud_files_ui_tests.cpp`, `mark_filter_ui_tests.cpp`, translations. Point f. New texts of 203 and 205 at 200 % and with the system's formats |
| F3, `06e73b9b` | `translations/glancelot_en_XA.ts` | `ui/Main.qml`, `SUPPORTED-CAPABILITIES.md`; check 11 of `windows-integration.md` is about its map |
| KEYBOARD-PAN, `ac7b1249` | `CMakeLists.txt`, translations, `ui/Main.qml` (205 changed `holdsBack()` next to its new checks) | `src/render/image_canvas.cpp` and `.hpp` with 203, which git joins by itself; task I3 of `F7-UX-RETEST.md` and `keyboards.md` |
| SETTINGS-LIMIT, `8e4b97b1` | `CMakeLists.txt`, one include line | `RELEASING.md` with 206. It changes the settings file and not `kept_marks.cpp` |

## Unverified

Everything that needs a compiler. On real hardware: the monitor colours and a remote desktop session (list A of the runbooks).
