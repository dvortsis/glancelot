# MARKS-AT-FORCED-EXIT review: PR 192

**Verdict: CHANGES REQUIRED.** The design is right, and the file, the lock and the order of writing at the end hold. In three places the new code can write an old mark over a newer one or onto another photo, in a fourth it drops a mark that it should keep, one test will be red, and one wait in a test breaks the rule about sleeps. Each fix is small.

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff c94445fc 9f7bff32c90a21d1955bdc8e0f85cc1dbd76e219` on `claude/marks-exit`, 23 files. The later commits change only the handoff.
- **Method:** reading only. Nothing was compiled or run for this review, and no run of this code had ended when it was written. The scenarios below are traced in the source, not reproduced.

## Blocking

### B-1. `path_writes` will be red

`src/app/culling_controller.cpp:1248` has `store->save(before.get(), now)`. The pattern `(\.|->)save\(` of `tests/path_writes_tests.cpp` takes it for a write by path. That file never asks `name_guard` and has no entry in `kReasoned`, so `everyPlaceAsksOrHasAReason` fails. I ran the pattern over the changed sources: this line is the only one without an entry, and the count of 5 for `kept_marks.cpp` is right.

**Fix:** an entry with its reason, or another name for the method.

### B-2. An older kept mark is written over a newer one

`decide()` (`src/app/kept_marks.cpp:242`) only compares values: if the sidecar says what it said before, nothing newer is there. `checked()` adds the marks of this run, but only those that are still waiting (`pendingEdit()`, `culling_controller.cpp`). Once such a mark is written, it no longer counts. So "What was marked in this run wins over a kept mark" in the handoff isn't true.

| | Before | Kept | Since then, and saved | "Save them now" gives |
| --- | --- | --- | --- | --- |
| a | no mark | Reject | the person gives 4 stars, here or in another program | **rejected.** The flag was "none" before and is "none" now, and nobody looks at the stars |
| b | 3 stars | 5 stars | the person decides on 3 again | 5 stars |
| c | no mark | 5 stars, which failed | in the same run the person rejects the photo, with the notice about the stars still open | 5 stars, and the rejection is gone, because stars end one (`sidecar::preview`) |
| d | no mark | 5 stars, which failed | in the same run another program writes 2 stars, and the grid reads them | 5 stars |

Rows c and d come from `unsavedMarks()` (`culling_controller.cpp:1218`). `before` is what the photo shows when the app closes, and not what it had when the mark was given or failed, as `kept_marks.hpp:31` says. Row a is the worst one: a photo that was just rated is rejected, and rejected photos get deleted.

**Fix:**
- A mark that is saved takes the same fields out of the kept marks of that photo and of its other half, also in the file, so that it still counts at the next start. Stars, pick and rejection belong together there, as they do for the waiting marks in `checked()`.
- A kept rejection is overruled when the stars have changed since.
- For a mark that failed, keep what the sidecar said then. Only this app's own later writes may move that on.

### B-3. A mark can land on another photo

`check()` looks at the photo once for each name, with what the person saw at the **last** mark (`kept_marks.cpp:280`), and that verdict counts for all marks of the name (`:303` to `:318`).

1. `IMG_0001.jpg` gets 5 stars, which are kept. Nobody answers the offer.
2. Another photo takes the name, as with the next card. It gets a red label, which is kept too. The file now has both marks, each with its own photo.
3. "Save them now": the label's photo is the one that is there, so the 5 stars are written to it as well.

With the first mark alone it works: that one is refused as `Another`.

**Fix:** compare each mark's own `seen` with the file. What belongs to another photo gets `Another`, and it is neither a step nor the source of `before` in `decide()`.

### B-4. Files of several windows are joined in the wrong order

`Store::load()` sorts the files by their first mark and then puts one behind the other (`kept_marks.cpp:170`). Two windows on one folder, closed together at a sign-out:

- window 1: photo Z at 10:00, photo X with 5 stars at 10:10
- window 2: photo X with 3 stars at 10:05

The result is Z, X 5, X 3, so the older 3 stars win. `windowsDontShareAFile` has one mark in each file and can't see it. The same happens with one old file that couldn't be removed after the files were joined.

**Fix:** join the marks by their own time and keep the order inside each file.

### B-5. A fixed wait in a test

`tests/kept_marks_tests.cpp:315` waits with `gate.tryAcquire(1, 1000)` on a semaphore that nobody releases, so it is a sleep of one second. It has to lie between the 300 ms of `closeMs` and the two seconds after that. Let the hook wait for something that it can see, or end the line with `// sleep-ok: <reason>` if the time itself is the point, and say why a slow machine doesn't matter.

### B-6. One doubtful field drops all three marks for good

If a photo's sidecars disagree about one field, `decide()` treats stars, pick and label all as unknown (`kept_marks.cpp:243` to `:248`). If a sidecar is then newer than the mark, all of them become `Overruled`, and the kept mark is deleted.

1. Two other programs left two sidecars with different labels for one photo.
2. The person presses 3, and its write is slow. Then they press 4, which waits.
3. The 3 is written after the 4 was pressed, and the app has to close. The 4 is kept, without a `before`, because of the label.
4. "Save them now": the label is in doubt and the sidecar is newer than the 4. The 4 is dropped, and the person reads that the sidecar "has been changed since", although it was this app.

Ending the app between the two sidecars of one photo leads to the same.

**Fix:** let the doubt about one field count for that field only, in `decide()` and where `before` is filled in, and recognise what this app wrote itself.

## Tests that the fixes need

None of the 16 faults touches B-2, B-3, B-4 or B-6. Each needs a test and a fault that turns it red:

| Test | Fault |
| --- | --- |
| B-2, each row of the table, with the newer mark **written** before the answer. Rows a and b also with a further start in between | saved marks don't count; stars don't overrule a rejection; `before` is taken at closing |
| B-3: two marks of one name with two different photos | only the last mark's photo is compared |
| B-4: two files whose times overlap, with the same photo in both | files are joined whole |
| B-6: two sidecars that disagree about the label, and an earlier mark of this app that is written after the kept one was given | one doubtful field makes all three unknown |
| The closing window when the file **can't** be written, such as a settings folder that is a file: "they may be lost" stays | `unsavedKept()` is always true. Today no test would notice |

The 16 faults that are there aim at the right lines, and by reading each turns its test red. `km_fault_02` takes up to about a minute and a half, within its limit. Also without a test: a mark given while the kept ones are being checked, and `overtaken`.

## Not blocking

- **N-1. Renamed photos.** A kept mark doesn't follow a photo that Glancelot renames or moves before the answer, and a failed one doesn't follow into another folder (`culling_controller.cpp:1217` takes the old path). The mark then stays as "isn't in its folder any more" at every start.
- **N-2. One mark.** The sentence says "The mark for X wasn't saved", and the buttons and the rest say "Save them now", "Discard them", "If you discard them". "There was no room for 1 older marks." is wrong too. Give one mark its own words.
- **N-3. A wrong sentence.** If a mark is written while the kept ones are being checked, they are checked again, and meanwhile a notice says "These marks are saved already." Say nothing until the second answer.
- **N-4. Nothing shows during the check.** After "Save them now" the notice goes, and on a slow drive nothing appears until every photo has been looked at. A short "Checking the photos…" is enough.
- **N-5. The text in the window collapses.** `saveKept()` empties `keptText` while the window is still fading out, so its first sentence disappears. Keep the text until it is closed.
- **N-6. Closing with two drives that hang.** The file gets 3 seconds before the last writes and 3 after them, so the worst case grows from about 11 to about 18 seconds. Don't wait a second time if the first wait ran out. An ordinary close takes no longer. At a log-off the file comes first, so the 5 seconds of Windows are enough for it unless the settings drive itself is slow.
- **N-7. "Really on the disk".** `Store::save()` ignores the answer of `saveNamesIn()` and leaves out paths that it doesn't accept, and still says yes. Say no in the first case at least.
- **N-8. Values from the file.** `at` and the sum of `left` have no limits, and a large number overflows (`kept_marks.cpp:114`, `:172`). A time in the future also makes every sidecar count as older. Refuse both.
- **N-9. The largest case.** With 100,000 marks, putting them together, sorting them and counting the folders runs on the interface thread, once at the start and several times after an answer. I expect up to about a second; measure it once.
- **N-10.** The command's name isn't in the catalog's `Commands` context, where the command list looks for it. Other recent commands have the same gap.

## What holds

| Question | By reading |
| --- | --- |
| Order at the end | All of the queue is handed over in the order of the keys. `fold()` joins marks of one photo only if no photo that can share its sidecar was marked in between |
| A crash at each step | Before the file: outside this packet. After it: the file has too much, and what is saved is recognised, except for B-6. While joining files: duplicates, harmless once B-4 is fixed |
| Two starts at once | One takes the lock, and the other leaves the file alone. The system frees the lock after a crash |
| The right photo, for a single mark | Number and creation time where they last, else size and time. Another drive under the same letter, a new file under the old name and an unknown photo are refused, and the mark stays. A hard link to the same file is the same photo |
| A missing folder | The marks stay |
| A full or read-only settings drive | `save()` says no, the old file stays, and the window keeps the old text |
| The promise in the window | It waits for the file, and a newer mark takes it back |
| The file | At most 100,000 marks and 256 MB, 999 files, a checksum, journal checks for paths; a damaged file is set aside and named; one of a later version is left alone; no export takes it along: the settings backup names its own files (`settings_recovery.cpp:177`), and the diagnostics command only opens its own folder |
| The notice | It never takes the keyboard, waits behind what matters more, is announced, and closing it keeps the marks |
| "Discard them" | Only in the window that the command opens. The focus is on "Save them now", Escape keeps them, the text says that it is final, and the frame ignores the rest of a double-click |

UI: application-interface-design and design-review were used, as a review of the source. Text at 200 %, right to left and a screen reader are **unverified**; notice and window use the shared parts.

## Files

Only what the handoff lists. `ui/Main.qml`, `app/main.cpp` and `docs/RELEASING.md` weren't in the grant. The reasons given are good; the lead decides.

Other open pull requests change the same files. This doesn't affect the verdict, but the order of landing matters:

- **PR 186:** `culling_controller.*` and its tests, `sidecar_service.*`, `file_grid_wiring.hpp`, `command_registry.cpp`, `Main.qml`, `CompareFlow.qml`, `CullingTests.cmake`, root `CMakeLists.txt`, the catalog. The largest overlap; a conflict in the controller needs a reviewer.
- **PR 191:** `command_registry.cpp`, `Main.qml`, `CompareFlow.qml`, `SUPPORTED-CAPABILITIES.md`, root `CMakeLists.txt`, the catalog.
- **PR 193:** `Main.qml`, root `CMakeLists.txt`, the catalog.

## What a new verdict needs

This code is not compiled yet. I found no compile error by reading, on either system. A verdict on the fix counts only with these runs at the fixed commit:

1. **Linux, all green:** `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `kept_marks`, `kept_marks_ui`, `path_writes`, `sidecar_write`, `restore_ui`, `translation_coverage_ui`, `command_list_ui`, `command_routing`. At `9f7bff32` I expect `path_writes` to be red and the others green.
2. **Linux with faults:** `km_fault_01` to `km_fault_16`, the new faults, and all four tests of `kept_marks_ui` red; `kept_marks` green.
3. **Windows, the same two lists.** The lock, the renaming and the identity of a file differ there.

**Unverified:** every run, Windows, and a real sign-out or shutdown.
