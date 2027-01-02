# Review: the join of batch 28, step 1

**Verdict: APPROVED, provided that the head is compiled on both systems and the rows under "Runs" come out as listed.** Nothing blocking. By reading only: when this was written, no run of this head had ended and nothing of the app had been compiled from it. Hosted `core` is green on both systems, but that doesn't build the app.

| | |
|---|---|
| Pull request | 214, `lead/integrate-28` at `670cbc7372f420a572ea82ee74d11e51016eaeee` |
| Base | `lead/integrate-27` at `64738daf` |
| Looked at | The seven merges (`git show --remerge-diff`), the commits `133cb3c6`, `15b1abe1`, `d63b12fb`, `e19bc42a`, `a5ffed09`, `47ded311`, `51944f81`, and the places where two packets meet |
| Not looked at | The packets themselves. PR 204, 206, 205 and 203 have their own reviews; `JAN2-LATE-REVIEW.md` covers the two later heads `ea7c0551` and `e487d677`. I found no review of the runbooks (PR 208, `08bd1226`). That doesn't block the join, but PR 208 needs its one review round before `fresh-review` can name the reviews of this batch |

## The resolutions

| | Right? | Why |
|---|---|---|
| Merges | Yes | Only `render_reuse_tests.cpp`, `README.md` and `second-monitor.md` had conflicts, and nothing else was changed inside a merge |
| a, `lookAtWaiting()` | Yes | Both checks of kept marks now list the folder themselves. A listing that fails, a closing service and a full line all end as "later", so the mark stays in the file |
| b, every strict reader lists | Yes | An `IMG.Xmp` is found through the listing, by the stem. The two checks of kept marks are the only strict readers; the question before "Delete rejected photos" goes through `read()` and listed already. The grid's reader is unchanged |
| c, `canvas_stage.hpp` | Yes | One `hasDesktop()`, the same text. `windows.h` comes at the same place as in D4, so the headers after it meet the same macros as before. No program has two definitions |
| d, two skips are failures now | Yes | The sync program says "freed" or the reason before its "done", and the test waits for "done". So neither check can be early. Without a desktop, `NEED_SYNC_ROOT` skips before. See point 2 |
| e, runbooks | Yes | List A adds up to 178 minutes, and to 123 without the optional hardware. All seven checks of the monitor colours say "List A" |
| g, comment on `End` | Yes | Says what round 4 of MARKS-PORTIONS asked for |

## Where packets meet without a conflict

- **Marks that wait (206) and marks read in portions (204).** The look at the start takes nothing into the grid, so it needs no generation of the pass. It compares the kept marks with those it was asked about, and a mark that was given meanwhile starts it anew or ends it. A strict listing that comes between two portions doesn't make the pass miss anything: its time and the count of this app's writes decide, as for any listing. It does cost something, see point 1.
- **The offer (206) and its text on the screen (205).** After five seconds all marks are offered. When the look ends, the text and the button follow in place, and if nothing is left the notice goes and the dialog closes. An offer that the person has closed stays closed. "Save them now" during the look is safe: the check looks at all of them again, and the look's answer is dropped.
- **The held-back photo (205) and the offer (206).** The offer acts on the files that it names and never on the shown photo, so it is rightly not held back.
- **The monitor's colours (203) and the counts of pictures (27).** A canvas is drawn again only when its table changes. Without a profile the table stays empty, so the counts stay as they were. Since the version of batch 27 that D4 was tested with, batch 27 has changed no file under `src`.
- **Two listeners.** The display manager and the capability page both hear of a new colour answer. The page is then worked out twice, with the same result.
- **Limits.** The five seconds of the offer and the 30 seconds of a listing don't add up: the offer doesn't wait for the listing.
- **Translations.** 1,934 entries, none twice. Each entry that a packet added is there, and each that it removed is gone.

## What b costs

Acceptable, also for a large folder and a slow share.

- It is one listing for each folder that has kept marks, at the start only if marks were on their way, and otherwise when the person saves them.
- Each write of a mark lists the folder as well, with the same limit of 30 s. So a folder that can't be listed in time couldn't be written before either. Nothing that worked stops working.
- For a drive that is away, the photo itself is looked at first, so no listing is asked for.
- The handoff says that this happens "on a thread of its own". That isn't quite so. The look takes one of the two threads for single photos, and the listing runs on the one thread that also reads the marks for the grid. On a slow share the grid's marks can come later by the time of that listing. Before b that was so for photos with a sidecar, or for more than 16.

## Not blocking

1. **A strict listing in the middle of a pass makes the rest of the pass slower** (`src/worker/sidecar_server.hpp`, `resolveAll()`; `src/app/sidecar_service.cpp`, `Session::resolve()`).
   - A listing for a pass notes which names are ordinary files, so that no photo has to be looked at by itself. A strict listing doesn't note it, but the next portions go by it all the same. Then every remaining photo is looked at once.
   - With this join it can happen at a start: marks were on their way in the folder that opens again, and the look at them comes while its marks are read. In a large folder on a slow share that is one question to the drive for each remaining photo. The marks are right, and it is no worse than on `main`.
   - Simple remedy: note it in each listing that isn't for a write (`!halves` instead of `pass` in the call of `list()`). It comes with the name on nearly every drive, and only a pass uses it. That changes the decoder, so `diagnostics` belongs to the run.
2. **`aFreedFileIsAnotherVersion` can now be red for a reason outside the app.** The sync program opens the file for itself alone to free it. If a virus scanner or the indexer has it open just then, Windows refuses. That was a skip before. It is right that it is seen now, and the message has the error code. If it is ever red with a sharing error, let the sync program try again until a deadline, and don't bring the skip back.
3. **No test has 205 and 206 together,** as the handoff says: the text on the screen that follows the look. Each half has its own. A row in `kept_marks_ui` with two waiting marks, one of them saved, and a held read would do.
4. Documents: `INTEGRATE-28-HANDOFF.md` still says "None found" for the two ranges that `JAN2-LATE-REVIEW.md` covers; `F5B-HANDOFF.md` has the old total of 173 minutes; `kept_marks_tests.cpp`, `aMarkDuringTheCheckCounts`, says "else nothing has to be read", which b has ended.

## The tests

- `theLookListsTheFolderItself` is red without a: the earlier listing still says 4 stars, which the test checks first, and the mark would go from the file. If a machine takes more than five seconds for the look, the offer comes first and the fault could pass. So a green `join_fault_a` means a slow run and no proof.
- `theLookKnowsEverySpelling` and `aStrictReaderKnowsEverySpelling` are red without b on Linux. On Windows only the row "none" of the second one is, by the number of listings. The handoff says so.
- No earlier check has lost its meaning. The two programs for marks start the helper process a little more often; their other waits and counts don't depend on the exception.
- `path_writes`: 7 places in `kept_marks.cpp`, which is 206's number. The join adds no place that writes.
- `window_start_ui`: about 28,000 objects after 205, of 30,000. D4 takes one label away.
- No fixed sleep, and no deadline under 10 s.

## Lines that only Windows compiles

No error found by reading. The join itself adds only the include in `canvas_stage.hpp` and the two `QVERIFY2` in `cloud_files_tests.cpp`. No name in the headers that follow `windows.h` is one of its macros.

## Runs

The verdict needs these, of `670cbc73` or a later head with the same code. They come on top of the rows that the packets' own reviews still leave open, and don't replace them.

**Green on both systems**

- Everything compiles, all targets.
- `marks_waiting`, `marks_portions`, `kept_marks`, `kept_marks_ui`, `sidecar_write`, `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `mark_filter`, `mark_filter_ui`, `batch26_join`, `batch27_join`.
- `culling_question_ui`, whole. It was red by its time limit on PR 206 alone and needs PR 204, which is here.
- `fs_watch`, `path_writes`, `diagnostics`, `window_start_ui`, `capability`, `capability_ui`, `monitor_output`, `monitor_customization_ui`, `translation_coverage_ui`, `command_routing`.
- `output_colour`, `output_colour_app`, `output_colour_displays`, `render_reuse`, `render_reuse_app`, `view_quality_ui`, `compare_panes_ui`. On Windows on the desktop, and not skipped.
- `cloud_files_ui`, apart from the Stop button's test on Windows until its fix is here.
- `join_control_waiting`, `join_control_portions`.

`marks_waiting` took 138 s on Linux before the join, and its limit is 300 s. Look at its time on Windows.

**Green on Windows, on the desktop:** `cloud_files`, with `aSyncedPhotoIsNotDeletedOutright` and `aFreedFileIsAnotherVersion` as `PASS`, not skipped.

**Red**

| Fault | Linux | Windows |
|---|---|---|
| `join_fault_a` | At the comparison of the marks that are kept | The same |
| `join_fault_a_spelling`, `join_fault_b_waiting` | At the last wait | Green |
| `join_fault_b` | All three rows | Only the row "none", at the number of listings |

## What to watch for in step 2

From trial merges with this head, none kept.

| Packet, head | Conflict | Also read |
|---|---|---|
| TEXT, PR 193, `7d39c98d` | `ui/Filmstrip.qml`: keep `strip.openPicked(path)` of 205 in `onClicked`, and TEXT's Tab stop, steps and names | **`path_writes` turns red without a conflict.** TEXT takes folder making out of `instance_router_line.cpp` (two places), `window_slot.cpp` (two), `settings_file.cpp` and `settings_recovery.cpp` (one each), and its branch doesn't change the numbers in the test. `DeleteFlow.qml`: `restateOffer()` with TEXT's notices |
| SMALL-JAN4, PR 213, `8de822ff` | `tests/path_writes_tests.cpp`: 7 places here, 5 there, so **6** for `kept_marks.cpp` | `make_folder.hpp` is also in TEXT, with the same text; keep one row for it. `focusBack()` sets `focusRegion`, and 205 decides by that what is held back |
| KEYBOARD-PAN, PR 210, `1c8c561e` (newer than the handoff's) | `CMakeLists.txt`, translations, `ui/Main.qml`: `invoke()` needs `sayHeldBack()` of 205 and `keyboardPan.explain(id)` of 210 | `image_canvas.cpp`: pictures of an animation now carry their photo's identity. Run `render_reuse`, `output_colour` and `batch26_join` for the photo that is left out |
| F3, PR 24, `06e73b9b` | Translations | `MapFlow.qml` has its own way to say where the person is; the held-back photo should be told through `sayHeldBack()`. Its settings key with the nesting limit of 212 |
| SETTINGS-LIMIT, PR 212, `8e4b97b1` | `CMakeLists.txt`, one line | `settings_file.cpp` with TEXT's `makeFolder()` |

For all of them: the limit of 30,000 objects has room for about 2,000, and TEXT, F3 and KEYBOARD-PAN all add some. If point 1 is done, do it in step 2, with `diagnostics` and `marks_portions`. Packets that are in by then need their own programs run again on the joined head.

## Unverified

Compiling the app on either system, and every run above. A start with waiting marks on a real slow share. The monitor colours on real hardware.
