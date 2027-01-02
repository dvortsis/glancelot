# MARKS-AT-FORCED-EXIT handoff: marks that couldn't be saved are offered at the next start

- **Branch:** `claude/marks-exit`, PR [#192](https://github.com/dvortsis/glancelot/pull/192), a draft. The tip is the head of the PR.
- **Base:** `2bdb234c704e4905715cd68b8cc782abfac5a185`, a commit of `lead/integrate-25`. Round 1 began at `c94445fc`.
- **Second round.** The review (`docs/verification/MARKS-AT-FORCED-EXIT-REVIEW.md` on `claude/review-marks-exit`) saw `bf86f28c`. The fixes are the commits from `bb59f480` on; `git diff 90e1208a..HEAD` shows only them. Before them, `lead/integrate-25` was merged twice, at `070c72c8` and at `2bdb234c`. **Neither merge had a conflict.** Git joined changes of both sides in `src/app/culling_controller.cpp`, `cmake/CullingTests.cmake` and `translations/glancelot_en_XA.ts` by itself.
- **Runs:** nothing of this packet had been compiled when this was written. The runs of round 1 were taken out of the line before they started. A plain run and one with faults are queued on the Linux machine for the head of the PR, and the plan for Windows is in the line for that machine. Which rows must be green and red is below.
- **Two parts.** (a) `fde72eb8`, `fix(culling)`: the whole wait is used. (b) the commits after it: the marks are kept and offered. (a) works without (b).

## What a person sees

| When | What happens |
| --- | --- |
| Glancelot closes while marks are still to be written | All of them are written in the order in which they were given, for as long as there is time. A photo that was marked several times is written once, with the last marks. |
| The next start, if some couldn't be written | One notice: "The marks for 12 photos in “Trip” weren't saved when Glancelot closed." with the button "Save them now". It never takes the keyboard, and waits behind the other notices that stay. |
| The person marks such a photo again before they answer | The kept mark ends, for stars, flag or label, whichever they gave. If nothing is left, the offer goes. |
| "Save them now" | After half a second "Checking the photos…". Then the marks go the way of every other mark. A photo whose sidecar was changed since keeps what it has now, and a notice says so. |
| Glancelot can't tell whether something newer is there | Nothing is written. "Glancelot can't tell whether p01.jpg has been marked again since. Mark the photo again to decide." The mark stays kept. |
| It is a single mark | It has its own words: "Save it now", "Discard it". |
| The photo or its folder was renamed in Glancelot | The kept mark goes along. |
| The notice is closed | They are kept, and the notice says that the next start asks again. |
| The command "Marks that weren't saved" | A window with "Save them now" and "Discard them". Escape keeps them. This is the only place where they can be discarded. |
| A photo isn't there, is another one now, or can't be read | It is named, and its marks are kept for the next start. |
| The window waits for marks at closing | It says "If you close it now, it offers to save them at the next start." once they are really on the disk; until then the old text stays. |

## How it works

- `SidecarService::finishing()` comes once at the end, while `write()` still takes something. The controller then hands over everything that it holds.
- `src/app/kept_marks.*` has the file, `marks-to-save-<n>.json` in the settings folder, and the question what may still be written. The file has a version and a checksum. Each window holds a lock beside its own file, which the system frees when the window ends in whatever way. The next start takes over the files of windows that are gone and makes one of them.
- At closing, the file is written first and forced to the disk, then the marks are written, then the file is brought up to date or removed. If the app is ended in between, the file has more than it needs, and the next start recognises what is saved.
- Each mark is a line of its own: which file the person saw (the identity that file commands use), what was asked for, when, and what its sidecars said then, as far as that was certain. At "Save them now" all of it is compared on a worker thread.

## The rule, case by case

The last mark that a person gave a photo wins, wherever it came from. In doubt nothing is written, and the mark stays kept. Stars, flag and label are judged each for itself. Two things belong together: a rejection hides the stars, and stars end a rejection.

"Kept" is the mark from run 1. "Since then" is before the person answers the offer in run 2. Every row has a test in `kept_marks`, except where it says otherwise.

| | Kept | Since then | Result | Test |
| --- | --- | --- | --- | --- |
| 1 | any mark | nothing | written | `theNextStartSavesThem`, `whatMayStillBeWritten` |
| 2 | 4 stars | the app had saved them, and only the file wasn't up to date | nothing to do, "saved already" | `theFileComesBeforeTheWrites` |
| 3 | rejection | the person gives 4 stars, saved | 4 stars. The kept mark ended at the key | `theLastMarkWins` |
| 4 | 5 stars, 3 before | the person gives 3 again, saved | 3 stars, although the sidecar says what it said before | same |
| 5 | 5 stars | the person rejects it, saved | rejected, no stars | same |
| 6 | 5 stars | a red label, saved | both | same |
| 7 | as 3 to 6 | and another start before the answer | the same | same, "another start" |
| 8 | as 3 to 6 | the key came before the file was read | the same | same, "at once" |
| 9 | 5 stars | 2 stars, which fail too | only the 2 are kept, and written at the next start | same, "fails" |
| 10 | pick | a label that fails too | both are kept and written | same |
| 11 | rejection, or 5 stars | another program writes other stars | theirs stay, and the notice says so | `anotherProgramCountsToo` |
| 12 | 5 stars, failed in run 1 | still in run 1: a rejection, saved | rejected. Nothing is kept | `whatComesAfterAFailedMark` |
| 13 | 5 stars, failed in run 1 | still in run 1: another program writes 2, and the grid reads it | 2 stars | same |
| 14 | 4 stars, given while this app was writing 3 | the 3 is saved, the 4 fails | 4 stars. The 3 is no change by somebody else | `whatThisRunWroteIsNoStranger` |
| 15 | as 14, with a label, and two sidecars that disagree about the label | the same | 4 stars. Only the label is in doubt and stays kept | same |
| 16 | pick for the JPEG | the RAW file beside it is rejected, not saved yet | doubt, nothing written. Once it is saved, the pick ends | `theOtherHalfWasMarkedAgain` |
| 17 | any mark | the photo is marked during the check | the answer isn't used; the check starts again without that mark | `aMarkDuringTheCheckCounts` |
| 18 | 5 stars for one photo, 2 for another that got its name | nothing | the 5 stay kept ("may be another photo"), the 2 are written | `aNameIsNoPhoto` |
| 19 | two windows marked the same photo | nothing | mark by mark in the order of the time, over both files | `windowsAreJoinedMarkByMark` |
| 20 | any mark | the sidecar is gone, or is older than the mark and still says something else | doubt | `whatMayStillBeWritten` |
| 21 | a mark for a photo whose sidecars hadn't been read | a sidecar is there that is newer than the mark | doubt | same |
| 22 | the same | no sidecar, or one that is older | written | same |
| 23 | any mark | unreadable sidecar, missing photo, missing folder | not written, stays kept, named | same |
| 24 | any mark | renamed in Glancelot, or its folder | follows | `aRenamedPhotoKeepsItsMark` |

Known gaps of the rule:

- If another program, or another window, sets exactly the value that the photo had before the kept mark, no trace of it is there, and the kept mark is written (row 4, but from outside).
- A pick was kept, the photo is rejected, and then it gets stars, which end the rejection. The kept pick doesn't come back; the notice says that the sidecar was changed since.
- A kept mark that ended at a key leaves the file when the saving ends, or when the app closes. If the app is killed in between, the next start still offers it. Mostly the sidecar shows that it is older; in row 4 it doesn't.
- A move to another drive makes a new file, so the kept mark stays as "may be another photo". For 1.1.

## Limits

- 100,000 marks. The newest stay, and the offer says how many had no room.
- The file holds paths. It isn't part of an export of the settings or of a report, because neither reads other files of the folder.
- A damaged file is renamed to `marks-to-save-<n>-damaged-<k>` and named in a notice. Nothing in it is used. Paths get the checks of journal records. A file of a later version is left alone.
- The file is for closing, log-off and shutdown. While the app runs as usual, it isn't written.

## Decisions taken

| Decision | Instead of | Why |
| --- | --- | --- |
| A file for each window, with a lock | One for each window slot | There is no slot with `--no-resume` and in safe mode, and the lock also covers a crash |
| The file before the last writes, and again after them | Only after them | Nobody knows how long the system waits |
| Closing the notice keeps the marks | Discarding them | Only a clear answer may lose work |
| Marks older than seven days are offered with their date | Dropping them | The date lets the person decide |
| A sidecar that was changed since wins, for stars with rejection, flag and label each on its own | The whole sidecar at once | A label from another program doesn't cost the stars |
| If it isn't known what the sidecar said before, one that is older than the mark counts as unchanged, and a newer one is doubt | Dropping the mark | Nobody can tell, and a kept mark can still be decided later |
| A photo that can't be proven to be the same isn't written, and its mark stays | Trusting the name | Camera names repeat |
| Marks that failed earlier are kept too, unless their notice was closed | Only those that waited | The person hasn't seen them as settled |
| A mark ends the older kept one at the key, without asking the drive | When it is saved | It counts also when it fails. Where only the drive could tell whether it is the same photo, it ends it |
| A kept mark of one half of a RAW and JPEG pair is in doubt while the other half has an unsaved mark | Ending it at the key | Whether both have one sidecar is known once it is written |
| If the kept marks change during the check, its answer isn't used | Sorting out which part is still true | The second look costs little, and nobody hears "saved already" too early |
| A time in the future isn't damage | Setting the file aside | The clock can have been wrong. Such a time is no proof that a sidecar is older |
| What the file says before a mark is now an object with names | The list of four | Single parts can be unknown. No version with the old form was released |
| The wait at closing is shared: what the file with the marks takes comes off the wait for the writes, and a drive that didn't answer isn't asked twice | A wait for each | Two drives that hang take no longer than one, at most 11 s by adding up the limits |

## Files

`git diff --name-only 2bdb234c..HEAD`: `CMakeLists.txt` (one line, granted), `app/main.cpp` (one line), `cmake/CullingTests.cmake` (the two new sources), `cmake/KeptMarksTests.cmake`, `src/app/kept_marks.*`, `src/app/culling_controller.*`, `src/app/sidecar_service.*` (the signal, and the shared wait), `src/app/file_grid_wiring.hpp` (which files the person sees), `src/app/command_registry.cpp` (own block), `ui/KeptMarks.qml`, `ui/SavingMarks.qml` (two sentences), `ui/Main.qml` (three lines), `ui/CompareFlow.qml` (one word), `tests/kept_marks_tests.cpp`, `tests/kept_marks_ui_tests.cpp`, `tests/culling_controller_tests.cpp` (one test), `tests/path_writes_tests.cpp` (two lines), `translations/glancelot_en_XA.ts` (40 messages, added by a script because `lupdate` isn't here), `docs/SUPPORTED-CAPABILITIES.md` (one row), `docs/RELEASING.md` (the list of files that later versions read).

`ui/Main.qml`, `app/main.cpp` and `docs/RELEASING.md` weren't named in the brief. The notice, the window and the settings folder can't be reached without the first two. The third has the rule for such files.

## Tests and fail-before

One patch has all faults. Each `km_fault_<n>` runs one test with one fault, and `kept_marks_ui` runs with four.

| Run | Fault | Must be red |
| --- | --- | --- |
| `km_fault_01`, `_13` | nothing is handed over at the end; marks of one photo aren't joined | `culling_controller` `whatWaitsIsWrittenWhenTheAppCloses` |
| `_02`, `_14` | the file isn't written before the writes; or not brought up to date after them | `theFileComesBeforeTheWrites` |
| `_03` | failed marks aren't kept | `theNextStartSavesThem` |
| `_04` | an open offer is forgotten | `anOpenOfferIsKept` |
| `_05` | what can't be saved isn't kept | `whatCantBeSavedStaysKept` |
| `_06`, `_07` | changes of the sidecar, or another photo, don't count | `whatMayStillBeWritten` |
| `_08`, `_09` | no checksum; no check of paths | `whatIsDamagedIsNotUsed` |
| `_10` | a damaged file stays where it is | `aDamagedFileIsSetAside` |
| `_11` | another window's lock doesn't count | `windowsDontShareAFile` |
| `_12` | no bound | `theNewestHaveRoom` |
| `_15` | the other half of a RAW and JPEG pair counts as a stranger | `theOtherHalfIsNoStranger` |
| `_16` | what the sidecar said isn't kept | `whatIsKeptComesBack`, `theFormatStays` |
| `_17` | a new mark doesn't end a kept one | `theLastMarkWins`, `theOtherHalfWasMarkedAgain` |
| `_18` | stars don't overrule a rejection | `anotherProgramCountsToo` |
| `_19` | what the photo said is taken at closing; `_27`: a later rejection leaves failed stars | `whatComesAfterAFailedMark` |
| `_20` | this app's own write counts as a stranger's | `whatThisRunWroteIsNoStranger` |
| `_23`, `_31` | one doubtful part makes all three unknown, when the mark is given; or when it is judged | the same |
| `_21` | only the last mark's photo is compared | `aNameIsNoPhoto` |
| `_22` | files are joined whole | `windowsAreJoinedMarkByMark` |
| `_24` | the other half's unsaved mark doesn't count | `theOtherHalfWasMarkedAgain` |
| `_25`, `_29` | the answer of a check that is out of date is used; nothing says that the check runs | `aMarkDuringTheCheckCounts` |
| `_26` | a kept mark doesn't follow a new name | `aRenamedPhotoKeepsItsMark` |
| `_28` | an unclear answer isn't told apart from a newer mark | `whatMayStillBeWritten` |
| `_30` | no limits for the time and the count | `whatIsDamagedIsNotUsed` |
| `kept_marks_ui` | the button saves nothing; closing discards; the damaged file isn't named; one mark has no words of its own; `unsavedKept` is always true | all five tests |

In the run with faults, every `km_fault_<n>` from 01 to 31 and `kept_marks_ui` must be red, and `kept_marks`, which has no fault then, green. In the plain run everything must be green.

One assertion of round 1 changed on purpose: in `theFileComesBeforeTheWrites` the key for p01 now ends its kept mark, so the notice is "These marks are saved already." and no longer names p01.

`theNextStartSavesThem` keeps its wait of one second, with `// sleep-ok`: a drive that is slower than the wait is what the test is about. On a slow machine fewer photos are saved, and the test asks only that each is saved or kept.

Covered: a drive that is slow at the end, one that refuses every write, an end between the file and the writes, two windows, a damaged file, a photo that was replaced, removed or never seen, a folder that is away, a sidecar that was changed or can't be read.

## Unverified

- Compiling, and every test, until the two runs are read. Windows entirely.
- The shared wait at closing with two drives that hang. It follows from the limits in the code, and no test measures it.
- The time that 100,000 kept marks take on the GUI thread, at a key and at the offer (N-9 of the review).
- A real log-off and shutdown, on both systems. The user can do that from a RUNBOOK packet.
- The look of the notice and the window at 200 % text. They use the notice and the dialog frame that all others use.

## For later

- "Checking the photos…" shows once, for the time of a short notice. On a drive that takes much longer, it is gone before the answer comes.
- If some of several kept marks end at a key while the offer shows, the number in the offer stays as it was. The window of the command has the new one.
- N-10 of the review (context for the name of the command) isn't done.

## Open questions for the lead

1. The command "Marks that weren't saved" is new to the person. Without it, a closed notice couldn't be reopened and nothing could be discarded. Is that right for 1.0?

`ui-design-skills`: application-interface-design was read for the notice.
