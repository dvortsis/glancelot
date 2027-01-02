# MARKS-AT-FORCED-EXIT handoff: marks that couldn't be saved are offered at the next start

- **Branch:** `claude/marks-exit`, PR [#192](https://github.com/dvortsis/glancelot/pull/192), a draft. The tip is the head of the PR.
- **Base:** `0c2497aa70814c3b3dc5e2c19168516408ef0f40`, the tip of `lead/integrate-25` when it was merged. Round 1 began at `c94445fc`.
- **Third round.** The second review (`docs/verification/MARKS-AT-FORCED-EXIT-REVIEW-R2.md` on `claude/review-marks-exit-r2`) saw `826fb457`. Then `lead/integrate-25` was merged at `d76b614c`, and the fixes follow it: `git diff d76b614c..HEAD` shows only them. The merge had one conflict, two new lines at the same place of a list in `tests/path_writes_tests.cpp`. Both stay.
- **Runs:** nothing of this packet had been compiled when this was written. The runs of rounds 1 and 2 were taken out of the line before they started. A plain run and one with faults are queued on the Linux machine for the head of the PR. What must be green and red is below.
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
| 11 | rejection, or 5 stars | another program writes other stars | theirs stay, and the notice says so; after a late save at closing it says "can't tell" instead (R3-2, for 1.1) | `anotherProgramCountsToo` |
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
| 25 | 5 stars, or a rejection. The photo has no sidecar | another program changes the rating inside the photo | doubt. Also where nobody knows the rating from before or from now and the photo's size or time is another one | `whatIsInsideThePhotoCounts`, `anotherProgramRatesInsideThePhoto` |
| 26 | the same | the photo was changed, and the rating inside is the same | written | same |
| 27 | a pick, "no flag" or a label | the size or time of the photo is another one | doubt, because nobody reads these inside a photo | `whatIsInsideThePhotoCounts` |
| 28 | 5 stars | the photo was changed, and the person gives 2 in a row that is known only from the listing; they are saved, or fail too | the 5 end at the key | `aKeyCountsForAChangedRow` |
| 29 | 5 stars | the person gives 2, and the grid takes the photo for another file at that moment | doubt while the 2 aren't saved | `anOpenMarkOfTheSamePhotoCounts` |
| 30 | 5 stars | the person gives 2 in another window, which can't save them | doubt, also if the file of that window can't be read. When both have closed, the next start writes the 2 | `anotherWindowHasANewerMark` |
| 31 | 2 stars, in a window that couldn't save them | another window saves an older kept mark, so the sidecar looks newer | doubt | `whatMayStillBeWritten`, `aLateMarkIsNoted` |
| 32 | any mark | the sidecar was changed within 5 s after it | doubt, because that can have been an older mark of another window | `whatMayStillBeWritten` |
| 33 | two windows marked the same photo, and the clock was set back or forward between the two marks | nothing | doubt, unless more time than that lies between them. A restart of the computer looks the same: two such marks are also in doubt if the later one came sooner after its start than the earlier one did after the start before | `aClockThatWasSetBackIsADoubt` |

Known gaps of the rule:

- If another program, or another window, sets exactly the value that the photo had before the kept mark, no trace of it is there, and the kept mark is written (row 4, but from outside).
- Two marks of one photo were kept, 3 and then 4 stars. If another program gives it 3 later, that looks like the first of the two, and 4 is written (R2-5).
- A pick was kept, the photo is rejected, and then it gets stars, which end the rejection. The kept pick doesn't come back; the notice says that the sidecar was changed since. The same goes for a pick on a photo that was rejected (R2-8).
- A kept mark that ended at a key leaves the file when the saving ends, or when the app closes. If the app is killed in between, the next start still offers it. Mostly the sidecar shows that it is older; in row 4 it doesn't.
- A mark was given while the clock was ahead, and nobody had read the photo's sidecar yet. Then the clock is set right, and another program writes the sidecar. That looks older than the mark, so the kept mark is written over it (R2-7). It takes all three.
- A move to another drive makes a new file, so the kept mark stays as "may be another photo". For 1.1.

### From the other side: who writes a kept mark, and what it can't see

Only `checked()` in `src/app/culling_controller.cpp` sends kept marks on. They then go the way of every other mark: `holdTogether()`, `handOver()`, `SidecarService`. The file with kept marks is written by `Store::save()` alone, which joins and never drops a newer mark.

| Newer mark | Seen by | Not seen |
| --- | --- | --- |
| in a sidecar | `check()`, by value, time and the note about late marks | the value from before, set again; the value of a kept mark that isn't the last one (R2-5) |
| inside the photo | `check()`, by the rating and by size and time | a pick or a label, if the program leaves size and time as they were. A rating in the same case, if nobody knew the rating from before, or it can't be read now. Any rating, if the program leaves size and time as they were and the drive, or the listing that the mark was given in, has no change time: then nothing says that the photo was changed. A rating inside the other half of a RAW and JPEG pair |
| a key in this window, saved | it ends the kept mark at once (`endOlder()`) | nothing known |
| a key in this window, waiting or failed | the same, and `isOpen` in `checked()` | nothing known |
| a key during the check | the answer isn't used | nothing known |
| a key after the check, while the kept mark is on its way | the order of the line: the later key is written later | nothing known |
| a failed mark in another window | its file, which `checked()` has read last | one that fails after that reading, whose file couldn't be written, or whose file is from a later version of Glancelot |
| a mark in another window that is still waiting | not seen, unless that window is closing | **Yes.** It is written soon, and then mostly after the kept one. If it fails, its file has it, and the next start is in doubt (row 31) |
| another window or program writes the photo's sidecar between the check and the write of the kept mark | the service sees a change only during its own write | **Yes**, for the time that the kept marks wait in the line. Many photos on a slow drive make it longer. Open question 2 |
| a late mark of another window, just saved | the note, which is written right after the sidecar and read after all sidecars | the moment between the two |
| a mark on another computer, for a photo on a share | its sidecar | a mark that isn't saved there. Each computer has its own settings folder |

## Limits

- 100,000 marks. The newest stay, and the offer says how many had no room.
- The file holds paths. It isn't part of an export of the settings or of a report, because neither reads other files of the folder.
- A damaged file is renamed to `marks-to-save-<n>-damaged-<k>` and named in a notice. Nothing in it is used. Paths get the checks of journal records. A file of a later version is left alone.
- While every mark is saved, the file isn't written. Marks that failed are in it as soon as the saving ends, so that other windows see them. So they also outlive a crash.
- `marks-saved-late` beside it has one time: when a mark was last saved more than 5 s after its key. An empty or damaged one counts as "just now", which means doubt.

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
| A photo that was changed since is doubt, unless the rating inside is known from before and the same now. For a pick or a label it is always doubt | Always doubt; or the rating alone | Programs that write a caption or turn the photo don't cost the stars, and nobody here can read a pick or a label inside |
| If only the change time of the file differs, the rating inside is compared where it is known, and else the mark is written | Doubt | A backup, a new name or an attribute moves that time too, and then every kept mark would be in doubt |
| The rating from before is taken at the key, and only if it is known then | Reading it later | Later, it could be the newer one |
| Another window's failed marks are found in its file, which is written at once | A connection between the windows | The files and their locks are there already |
| Each mark has the distance between the clock and the time since the start of the system | The clock alone | That shows a clock that was set, without asking anybody |
| Marks are in doubt if the sidecar was written within 5 s after them, or a late mark was saved since | Taking every newer sidecar for a newer mark | It can be an older mark that took its time (R2-4) |
| The wait at closing is shared: what the file with the marks takes comes off the wait for the writes, both times that it is written share 3 s, and a drive that didn't answer isn't asked twice | A wait for each | At most 14 s by adding up the limits: 11 s when the settings drive hangs from the first save on, up to 3 s more when it answers that one and hangs after it. The test measures the two saves only |

## Files

`git diff --name-only 0c2497aa..HEAD`: `CMakeLists.txt` (one line, granted), `app/main.cpp` (one line), `cmake/CullingTests.cmake` (the two new sources), `cmake/KeptMarksTests.cmake`, `src/app/kept_marks.*`, `src/app/culling_controller.*`, `src/app/sidecar_service.*` (the signal, and the shared wait), `src/app/file_grid_wiring.hpp` (which files the person sees), `src/app/command_registry.cpp` (own block), `ui/KeptMarks.qml`, `ui/SavingMarks.qml` (two sentences), `ui/Main.qml` (three lines), `ui/CompareFlow.qml` (one word), `tests/kept_marks_tests.cpp`, `tests/kept_marks_ui_tests.cpp`, `tests/culling_controller_tests.cpp` (one test), `tests/path_writes_tests.cpp` (two lines), `translations/glancelot_en_XA.ts` (40 messages, added by a script because `lupdate` isn't here), `docs/SUPPORTED-CAPABILITIES.md` (one row), `docs/RELEASING.md` (the list of files that later versions read).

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
| `_32`, `_33`, `_34` | another rating inside doesn't count; an unknown one counts as the same; a pick or a label doesn't mind a changed photo | `whatIsInsideThePhotoCounts` (`_32` also `anotherProgramRatesInsideThePhoto`) |
| `_35` | a row from the listing doesn't end the mark of a changed photo | `aKeyCountsForAChangedRow` |
| `_36` | an unsaved mark of the same photo doesn't count | `anOpenMarkOfTheSamePhotoCounts` |
| `_37`, `_38`, `_47` | other windows' files aren't read; failed marks go to the file only at closing; a file that can't be read counts as empty | `anotherWindowHasANewerMark` |
| `_39` | a late mark isn't noted | `aLateMarkIsNoted` |
| `_40`, `_48`, `_41` | the note doesn't count; it is read before the sidecars; a sidecar that was written right after the mark counts as newer | `whatMayStillBeWritten` |
| `_42` | a clock that was set doesn't count | `aClockThatWasSetBackIsADoubt` |
| `_43` | each wait for the file has 3 s of its own | `twoSlowSavesShareOneLimit` |
| `_44` | the rating inside comes from the app's memory, not from the drive | `anotherProgramRatesInsideThePhoto` |
| `_45`, `_46` | the clock, or the rating inside, isn't kept | `whatIsKeptComesBack`, `theFormatStays` |
| `kept_marks_ui` | the button saves nothing; closing discards; the damaged file isn't named; one mark has no words of its own; `unsavedKept` is always true | all five tests |

In the run with faults, every `km_fault_<n>` from 01 to 48 and `kept_marks_ui` must be red, each by a failed comparison and not by its time limit. `kept_marks`, which has no fault then, and the three `km_control_…` must be green. The controls only list the tests of the three programs, so they are red if a program wasn't built or doesn't start. In the plain run everything must be green.

**A build error isn't a red test.** The log then has `ninja: build stopped` and `TT EXIT 95`, and no line `Test #`. A program that is missing shows as "Not Run", and its control is red. In both cases the run says nothing about the faults. Fault 19 didn't compile in round 2; it does by reading now, and each of the 48 was read as code in its place.

One assertion of round 1 changed on purpose: in `theFileComesBeforeTheWrites` the key for p01 now ends its kept mark, so the notice is "These marks are saved already." and no longer names p01.

`theNextStartSavesThem` keeps its wait of one second, with `// sleep-ok`: a drive that is slower than the wait is what the test is about. On a slow machine fewer photos are saved, and the test asks only that each is saved or kept.

Covered: a drive that is slow at the end, one that refuses every write, an end between the file and the writes, two windows, a damaged file, a photo that was replaced, removed or never seen, a folder that is away, a sidecar that was changed or can't be read.

## Unverified

- Compiling, and every test, until the two runs are read. Windows entirely.
- The shared wait at closing with two drives that hang. A test measures the two saves of the file. That it comes off the wait for the writes follows from the limits in the code.
- The time that 100,000 kept marks take on the GUI thread, at a key and at the offer, and now also each time the saving ends with failed marks (N-9 of the review).
- A real log-off and shutdown, on both systems. The user can do that from a RUNBOOK packet.
- The look of the notice and the window at 200 % text. They use the notice and the dialog frame that all others use.

## For later

- "Checking the photos…" shows once, for the time of a short notice. On a drive that takes much longer, it is gone before the answer comes.
- If some of several kept marks end at a key while the offer shows, the number in the offer stays as it was. The window of the command has the new one.
- N-10 of the review (context for the name of the command) isn't done.

## Open questions for the lead

1. The command "Marks that weren't saved" is new to the person. Without it, a closed notice couldn't be reopened and nothing could be discarded. Is that right for 1.0?
2. Between the check and the write of a kept mark, another program can change the sidecar, and the kept mark is then written over it. The service would have to take the state that the check has seen along as a condition. That changes `SidecarService` for all marks, so it isn't in this packet. Is the gap acceptable for 1.0?

`ui-design-skills`: application-interface-design was read for the notice.
