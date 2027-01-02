# MARKS-AT-FORCED-EXIT review, round 3: PR 192

**Nothing has been compiled at this head: both logs were still empty.**

**Verdict: APPROVED, on condition that the runs at the end are as listed.** By reading, nothing blocks: I found no way that isn't listed in the handoff in which a kept mark is written over a newer one, and none in which a mark is lost without a word. The limit of 11 seconds for closing isn't reached. That is a note, but the handoff has to say so (R3-1).

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this packet and reviewed neither earlier round.
- **Reviewed:** `git diff d76b614c 6082f2e65aff8999ce1808c313068bb34b03fc32` on `claude/marks-exit`, and what it touches or relies on.
- **Method:** reading only. Each of the 48 faults was read in its place, and the patch applies to this head.

## The points of round 2

| Point | State | By reading |
| --- | --- | --- |
| R2-1 rating inside the photo | closed | If size, modified time or change time differ from what was seen, `check()` has the rating read again from the drive, past the app's memory, on a worker. Another rating is doubt. An unknown one is doubt if size or modified time differ; if only the change time does, the mark is written, and the handoff lists that gap |
| R2-2 a key in a row from the listing | closed | `endOlder()` also ends the mark where one side has no file number and only the contents differ. `isOpen` counts waiting and failed marks of the same photo |
| R2-3 fault 19 | closed | The lambda captures `this`, and both sides of the `?:` are a `Before` |
| R2-4 an old mark looks new to another window | closed | Failed marks are in the window's file when the saving ends. `check()` reads the sidecars first, then the note about late marks, and then the other windows' files are read. The moment between a sidecar and its note is listed |
| R2-6 the limit for closing | **not closed** | See R3-1 |

I also looked at files that a sync program marks as links. There the comparison at a key could still miss the same photo. It can't happen at this head: the listing shows such a file as a file and not as a photo, so it can't be marked. In CLOUD-FILES they aren't links any more.

## Not blocking

- **R3-1. Closing can still take about 14 seconds.** The time of the first save, `s`, comes off the wait for the writes, and both saves share 3 seconds. What is left adds up to `s` + 2 (reads) + (5 − `s`) + 2 (writes) + (3 − `s`) (second save) + 2 (the two pools of the controller) = 14 − `s`. That is 11 only if the first save takes all of its 3 seconds. In the case of R2-6, where the settings drive answers at once and then hangs while the photos' drive hangs too, it is about 14. `twoSlowSavesShareOneLimit` measures only the two saves. It takes two drives that hang, and nothing is lost: the file is complete after the first save. **For this PR:** the handoff says 14 instead of 11 (the last row of "Decisions taken", and "Unverified"). For 1.1: take the second save's share off the wait for the writes.
- **R3-2. After a real forced close, "keep theirs" becomes "can't tell".** A mark that is saved more than 5 s after its key sets `marks-saved-late` to now. At closing that is later than every mark that stays kept. If another program then gives such a photo other stars, they stay, as they should, but the notice says that Glancelot can't tell (row 11 of the table says otherwise). The photo is offered again at each start until the person marks it or discards the mark. Its test passes because nothing was saved late there.
- **R3-3. A file of another window that can never be read** (its rights, for example) puts every kept mark in doubt, for as long as it is there. The notice then asks to mark the photos again and doesn't name the file. A damaged file whose window has closed is set aside at the next start, so that case ends by itself.
- **R3-4. `noteLate()` overwrites.** If two windows save late marks at the same moment, the earlier time can stay. That matters only for a mark given between the two.
- **R3-5. Large numbers.** `checked()` makes a key for every mark in the other windows' files on the interface thread. That is no disk work, but with 100,000 marks it can be felt. It belongs to N-9.

## The questions for this round

### The new file, and reading other windows' files

| Question | By reading |
| --- | --- |
| Damaged or foreign content | `marks-saved-late`: at most 32 bytes are read, and anything but a number counts as "just now", so doubt. Other windows' files get the same checks as at the start; a damaged one is doubt for all |
| Size and growth | The note is one number that is written over. A kept file has at most 100,000 marks and isn't read above 256 MB. Files don't pile up: each start joins those of closed windows |
| Who removes them | Nobody removes the note. An old one does nothing, because only a note that is later than the mark counts. Kept files go when nothing is left in them |
| Two windows at once | Each writes only its own file, as a whole. A file that is just being replaced is tried five times. A note that is half written is doubt |
| The interface thread | No disk work. `save()`, `others()` and `noteLate()` run on the one thread for the file, `check()` and `lastLate()` on the one for photos. The window waits only when the app closes. Each time the saving ends with failed marks, the list is made in memory, and the file is written on its thread |

### What a person sees after an ordinary forced close with ten waiting marks

"The marks for 10 photos in “Trip” weren't saved when Glancelot closed.", then "Save them now", then "The marks for 10 photos are being saved." Nothing else has to be done.

The doubt isn't too frequent. These alone cause none: a late note, a restart, a backup that moves only the change time, or a sync program that does the same. These do:

- a sidecar that says something else about the same part now (R3-2)
- a photo whose size or modified time is another one: for a pick or a label always, for stars only if the rating inside differs or isn't known
- an unsaved mark of the same photo in another window

Only the photos concerned are named, and the others are saved.

### Is anything more than the job needs?

The note, the 5 seconds and the verdict "overruled" belong together. If a sidecar that says something else were always doubt, all three could go, with the file, its line in `docs/RELEASING.md` and faults 39, 40, 41 and 48. The rule would still hold: nothing is written, it is said, and the mark stays. The price is that such photos are offered until the person decides, which is mostly so already (R3-2). Worth doing in 1.1, not now. The rest is needed for a case in the table.

### The faults

All 48 and the three controls read as valid C++, and each is aimed at the line that its test is about. By reading, each turns its test red. The new ones:

| Faults | Red at |
| --- | --- |
| 32, 33, 34 | the verdict in `whatIsInsideThePhotoCounts`; 32 also at the notice in `anotherProgramRatesInsideThePhoto` |
| 35, 36 | the offer is still there after the key; the notice says "is being saved" |
| 37, 47 | the notice in `anotherWindowHasANewerMark`, for 47 only in the row "its file can't be read" |
| 38, 39 | a wait of 30 s for the second file, or for the note |
| 40, 41, 48 | the rows "a late mark was saved since", "right after the mark", and again "a late mark was saved since" |
| 42, 43 | the verdict; the time, with 5 s instead of 3 |
| 44 | the notice in the row "another rating" |
| 45, 46 | the clock, or the rating inside, in both tests of the format |

Faults 25, 26, 29, 38 and 39 are red only after a wait of 30 s, and fault 2 after about a minute. All are within the limit of 300 s.

### Compile errors

None found in the code, the tests and the Windows lines. The counts in `path_writes` are right: six in `kept_marks.cpp`, one in `culling_controller.cpp`.

## What the lead has to check

The verdict counts only with these at `6082f2e6`, or at a head that only merges reviewed work:

1. **Linux, plain.** The build ends without an error, and all green: `culling_controller`, `culling_ui`, `culling_large_ui`, `culling_pairs_ui`, `culling_question_ui`, `kept_marks`, `kept_marks_ui`, `path_writes`, `sidecar_write`, `mark_filter`, `mark_filter_ui`, `restore_ui`, `translation_coverage_ui`, `command_list_ui`, `command_routing`.
2. **Linux, with faults.** No `ninja: build stopped`, no `TT EXIT 95` and no "Not Run". Green: `kept_marks` and the three `km_control_…`. Red: `km_fault_01` to `km_fault_48` and all five tests of `kept_marks_ui`, each by a failed check in its own test and not by its time limit.
3. **Windows.** The same two lists. The lock, the file numbers, replacing a file that another window reads, and the change time differ there.

If one of these is red in a plain run, look here first:

- `whatIsInsideThePhotoCounts` at the line with `matchSeen`: the temporary folder's drive gives no creation time.
- `twoSlowSavesShareOneLimit` at `ms < 4500`: about 3 s are expected, so a very slow machine could reach it.

**Unverified:** every run, Windows, a real sign-out or shutdown, drives that hang, the time for 100,000 marks, and the look at 200 % text.
