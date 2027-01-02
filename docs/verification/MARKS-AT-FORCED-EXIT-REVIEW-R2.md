# MARKS-AT-FORCED-EXIT review, round 2: PR 192

**Verdict: CHANGES REQUIRED.** The new rule is a good one, and all six blocking points of round 1 are closed as they were described. Two ways are left in which a kept mark is written over a newer one. The patch with the faults doesn't compile, so the run with faults proves nothing until that is fixed.

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this packet and didn't review round 1.
- **Reviewed:** `git diff 90e1208a 826fb457268453e2783af982a6f52b46e5829250` on `claude/marks-exit`, and what it relies on.
- **Method:** reading only. Nothing was compiled or run for this review, and both test logs were still empty. The scenarios are traced in the source, not reproduced.

## Blocking

### R2-1. A newer rating inside the photo isn't seen

`Judge` (`src/app/kept_marks.cpp:273`) compares a kept mark only with the sidecars. Some programs write the rating into a JPEG or DNG file itself. Glancelot shows that rating when no sidecar has one (`savedMarks()`, `culling_controller.cpp:572`).

1. A JPEG without a sidecar gets 5 stars, which are kept.
2. The person gives it 2 stars in a program that changes the photo in place. `matchSeen()` rightly says that it is the same photo. The grid shows 2 stars. (A program that replaces the file gives it a new number. Then the kept mark is refused, and all is well.)
3. "Save them now": there is still no sidecar, which is what the mark saw when it was given. So 5 is written to a sidecar, and a sidecar counts more than what is inside. The photo now shows 5 stars.

The notice says only "The mark for … is being saved." Row 11 of the handoff's table ("another program writes other stars: theirs stay") isn't true here, and the known gaps don't name it. A kept rejection goes the same way, over stars that were given later.

**Fix:** `Mark::seen` already has the photo's size and time. If they differ from the file's now, something inside may be newer. Either compare the rating inside, or treat the mark as doubt, so that nothing is written and it stays kept.

**Test:** keep 5 stars, change the photo in place, answer the offer: no sidecar appears, and the mark is still kept. **Fault:** the changed size and time don't count.

### R2-2. A key doesn't end the kept mark if only the listing knows the photo

`endOlder()` (`kept_marks.cpp:96`) ends a kept mark only if `matchSeen()` says `Same`. For a row whose picture hasn't been read, the grid knows only size and time, no file number (`RowFacts::find()`, `directory_scan.hpp:122`). That is so for a folder that has just opened, and for rows off screen in a large selection. If the photo was changed in place since the mark was kept, the answer is then `Changed`, and the kept mark stays. `check()` reads the file number from the drive, finds the same photo, and may write it. The comment in `kept_marks.hpp:53` promises that the key ends the mark here.

In both scenarios 5 stars were kept with the file number, another program then changed the photo in place, and at the next start the person marks the photo in such a row:

- **The new mark isn't saved yet, or has failed.** The person gives 2 stars and then chooses "Save them now". The sidecar still says what it said before, so `check()` answers `Write`. `checked()` doesn't notice the waiting 2 either: `isOpen` leaves out marks of the same photo, because their key should have ended the kept one. The 5 is queued behind the 2 and is written over it, whatever the values are.
- **The new mark is saved, and is what the photo had before.** It had 3, 5 was kept, and the person gives 3 again. The sidecar says 3, as it did when the 5 was given, and the 5 is written over it (row 4 of the table). With another value, the sidecar shows the newer mark, and the kept one is dropped, as it should be.

**Fix:** `endOlder()` also ends the mark where one of the two sides has no file number and only the contents differ. That is needed whatever is done about R2-1: with doubt alone, the notice says "Mark the photo again to decide", and the key in such a row would decide nothing.

**Test:** the controller with a `SeenFile` that has only size and time, for a photo that was changed in place, with the newer mark still waiting and with it saved. **Fault:** `Changed` doesn't end the mark.

### R2-3. The patch with the faults doesn't compile

Fault 19 puts `photos.contains(…)` and `photos.value(…)` into the lambda `add` in `unsavedMarks()`. That lambda captures only `all` (`culling_controller.cpp:1281`), and `photos` is a member, so the compiler needs `this`. The copy for the Windows plan is the same file.

If a program isn't built, `ctest` counts its tests as failed. All 31 faults would then look red without having run. `kept_marks` would be red as well, and that is the sign to look for.

**Fix:** `[&all, this]` in the patch, then a new run. The code of the packet itself isn't affected.

## The six points of round 1

| Point | State | By reading |
| --- | --- | --- |
| B-1 `path_writes` | closed | One entry with its reason, and by a search one match in that file. `kept_marks.cpp` still has its five |
| B-2 older over newer | closed for its four rows | A key ends the kept mark, also in the file. Stars that changed overrule a rejection. `before` is taken at the key, and only this app's own later writes move it on. What is left are R2-1 and R2-2 |
| B-3 another photo | closed | Each mark is compared with the photo that it was given to, and one for another photo has no weight |
| B-4 several windows | closed | Joined by the time of each mark; inside one run the time never goes back |
| B-5 fixed wait | closed | `// sleep-ok` with a good reason; the test holds on a slow machine too |
| B-6 one doubtful field | closed | Each part stands for itself, when the mark is given and when it is judged |

The notes N-1, N-2, N-3, N-4, N-5, N-6 and N-8 are done. Of N-7, the first half is done. N-9 and N-10 are open, and the handoff says so.

## Not blocking

- **R2-4. An old mark that is saved looks new to other windows.** Here the older mark wins, which breaks the rule. Window 1 offers a kept 5. In window 2 the same photo gets 2 stars, and the drive refuses them. Then window 1 saves the 5. For the kept 2, the sidecar is now newer and different, so the next start drops the 2, and the 5 stays. The notice names the photo but calls the sidecar "changed since". I don't block on it, because it takes two windows and a mark that failed, and the person is told. The lead decides: a fix, or a known gap in the handoff.
- **R2-5. Two kept marks for one photo.** With 3 and then 4 kept, a later 3 from another program counts as the app's own first step, and 4 is written. The known gap names only the value from before; add this one.
- **R2-6. The limit of 11 seconds** holds if the drive with the settings hangs from the start: 3 for the file, 2 for reading, 4 for the writes, 2 at the end. If it answers the first time and hangs after that, the second wait adds 3, so the limit is 14. Say 14, or let both waits share the 3 seconds.
- **R2-7. A clock that was set back.** Inside one window the order holds. Two windows on both sides of the change are joined in the wrong order, and a mark whose sidecars had never been read can be taken for the newer one. I don't see a cheap repair; list it.
- **R2-8. A pick on a photo that was rejected** fails or is kept, and then stars are given, which end the rejection. The pick is dropped with the notice, although nobody took it back. It is a sibling of the second known gap.

## What holds

| Question | By reading |
| --- | --- |
| A mark during the check | The kept marks are then others than those that were asked about, so the answer isn't used and the check starts again |
| The app ends in the middle of saving | The file has the marks before the first write. A value that one of the kept marks asks for is no stranger's, and the later ones are written after it |
| A photo that is replaced, moved, renamed or missing | Another photo is refused, and the mark stays. After a rename in Glancelot, also of a folder, the mark follows, and the file number still has to fit |
| A RAW and JPEG pair | A mark of the other half that isn't saved is doubt. Once it is saved, it ends the kept one if they share the sidecar |
| A damaged or foreign file | Size, checksum, version, numbers, paths and labels are checked before anything is used. Nothing is written for a photo that the mark doesn't fit |
| A mark that fails again when the kept ones are saved | It is kept with the time at which it was first given |
| Who is told | Overruled, doubtful, missing, replaced and unreadable photos are named. Without a word a mark ends only when the person marks the photo again |
| The interface thread | It waits for a drive only when the app closes, and each of those waits has a limit. The comparison at a key asks no drive |
| Compile errors | None found in the packet's own code, tests and Windows lines |

## The new faults

| Fault | Aimed at the right line |
| --- | --- |
| 17, 18, 20 to 31 | yes, and by reading each turns its test red |
| 19 | the right line, but it doesn't compile (R2-3) |
| `unsavedKept` is always true, in `kept_marks_ui` | yes: the row "the file can't be written" turns red |

Faults 26 and 29 are red only after their wait of 30 seconds, within the limit.

## What a new verdict needs

A fresh look at the fix diff, and these runs at the fixed commit. This head can be used to find compile errors early.

1. **Linux, plain, all green:** `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `culling_question_ui`, `kept_marks`, `kept_marks_ui`, `path_writes`, `sidecar_write`, `mark_filter`, `mark_filter_ui`, `restore_ui`, `translation_coverage_ui`, `command_list_ui`, `command_routing`.
2. **Linux, with faults:** the build ends without an error, and no test is "Not Run". `km_fault_01` to `km_fault_31` and the new faults are red, each with a failed comparison in its own test and not by a time limit. All five tests of `kept_marks_ui` are red. `kept_marks` is green.
3. **Windows:** the same two lists. The lock, the file numbers and the renaming of a folder differ there.

**Unverified:** every run, Windows, a real sign-out or shutdown, closing with drives that hang, the time for 100,000 marks, and the look at 200 % text.
