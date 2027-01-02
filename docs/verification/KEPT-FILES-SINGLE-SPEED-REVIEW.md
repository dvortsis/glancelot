# KEPT-FILES-SINGLE-SPEED: review of the faster cleanup of single changes

**Verdict at `62202049`: APPROVED**, by reading, see "Confirmation of the fix" at the end. What follows is the review of `dfa625b4`.

**Verdict at `dfa625b4`: CHANGES REQUIRED**, for one line in `ui/RestartReport.qml`. The journal part, which is the reason for the packet, is approved by reading.

| | |
| --- | --- |
| Pull request | 172, `claude/kept-files-single-speed` |
| Scope | `git diff 0cb74c7a dfa625b4` |
| Method | Reading only, with the public source of Qt 6.8.3 (`qquickitemview.cpp`, `qquicklistview.cpp`) for the list. The reviewer built and ran nothing |
| Evidence there is | Windows at `c86abb3d`: built with MSVC, `kept_files_clear` green (62 passed), fault K39 red as it must be. No log yet from Linux, and none for the two test commits after it |

## Blocking

1. **With the focus on a row, the list can keep building the same entry for ever** (`ui/RestartReport.qml:659`). Read from Qt's source, not seen.
   - **How:**
     - `reveal()` first brings the heading above the row into sight and then the row. If the two together are higher than the list, the list moves up and down again each time.
     - Qt keeps entries up to 320 pixels below the list. When the list moves up, it throws away an entry that is now beyond that. When it moves down again, it makes the entry anew a moment later.
     - A new entry gets its height, and with the focus in the list that now calls `reveal()` again.
   - **When:** a small window or large text, a long list, and the focus on a row or a folder right below a heading, or on one of the first two entries that can be reached. An entry also has to begin in the strip that is as high as the move, which is likely with low rows.
   - **For the person:** nothing moves on the screen and no file is at risk. The program works without a pause for as long as the window is open and the focus stays there, which costs battery. Large text is exactly where it happens.
   - Before this change only the open row and a folder's button did this, and neither is built anew here.
   - **Smallest fix:** only an entry above the one to be shown, or that entry itself, can move it: `onHeightChanged: if (index <= list.toReveal && (open || list.activeFocus)) Qt.callLater(flow.reveal)`. That keeps what the line is for.

## Not blocking

1. **The new line can hide fault U25** (`tests/restart_report_ui_tests.cpp`, `aButtonComesIntoSightWithTheFocus`).
   - U25 takes away the step to the row by index. After a far jump the new entries get their heights, and line 659 then measures the button again. So the test can stay green with U25, as it did before.
   - No fault takes back line 659 itself, and the handoff says that this line has no test that fails without it.
   - Worth running: U25 alone, line 659 as before alone, and both together. If U25 alone stays green, the step is a precaution, and the handoff should say so.
   - The test itself is sound. It checks that the list really doesn't have the row before Shift+Tab, it has no fixed waits, and the last check fails if the row isn't shown.
2. **The contract's new sentence stands in the wrong place** (`docs/contracts/OPERATION-JOURNAL.md:83`). It is true, but "The same goes for the listing of the kept copies" now follows it and seems to refer to it. Put it after the sentence about the listing. It could also say that a look in between reads the entry too, and keeps nothing.
3. **`theWorkGrowsWithTheFiles` has little room in one row.** On Windows, "the trash refuses all but one" read 2.057 times as much for twice the files, and the limit is 2.1. With 500 and 1,000 files it was 2.043. The old code would show about four times, so a limit of 2.5 finds the same fault and can't fail by chance.
4. **The handoff is behind:** "Not compiled and not run yet", "Test output: None yet" and "Not run yet" for the faults are no longer true, "Code and tests" ends at `c86abb3d`, and the grant check doesn't name `tests/restart_report_ui_tests.cpp`. The pull request's text has the same gap.

## The questions

1. **`scan()`, `read()`, `wasAdded()` and the later read in `claim()`.** Right. The comparisons with the lock held are at least as strict as before.
   - An entry of another window can't be taken for our own. The file has to be the same one, with the time from right after our entry, exactly as long as before plus this entry, and it has to end with exactly these bytes. So what was added since the older scan is our entry and nothing else.
   - The time may be taken before the content is compared, because the lock is held until after that look. If Windows or a network drive changes the time later, everything is read again.
   - `read()` then reads on from the older scan and accepts only one good record up to the expected end. If that fails, nothing is known any more, and `claim()` reads the whole record and lists the copies again.
   - A record whose torn last line was cut off never gets this far, because it has changed by then.
2. **`Core::scanned()` without the lock.** Right. If the record grows between the comparison and the read, the lengths differ and the normal way follows. What was read isn't kept, so nothing that was read without the lock is used for a move. `trashBackup` decides again with the lock held.
3. **`scanFile()` from an older scan.** Right.
   - Each added line is checked with its checksum and the same rules as in a full read. A torn or damaged line leads to a full read, and that decides.
   - A line that closes or finishes the record, or any other line of somebody else, makes it longer. Then the comparison fails before this read.
   - The older scan is always a good one that reached the end of the file.
4. **`RestartReport.qml` and the two test commits:** see "Blocking" and point 1 under "Not blocking". The line doesn't work against a person who scrolls: the wheel, the scroll bar and the arrow keys inside a high row all clear what is to be shown.
5. **The rest.**
   - The contract's sentence is true, see point 2 under "Not blocking".
   - `ReadPart` has no effect in the program: its answer is never used, it is the last value of the list, and without a test the call only finds that no hook is set.
   - `aChangeOfOneFileIsNotReadAgain` can fail for its reason, and K39 shows it: 99 records were read again, and reading took 24.2 ms for each file instead of 3.5.
   - The three new rows of `aRecordThatIsAnotherIsReadAgain` each change one point. "Its last line another one" now carries the comparison of the last line.
   - Compile errors: none found for GCC or MSVC, in the engine, the test programs and the QML.

## Unverified

- Everything on Linux, also compiling with GCC.
- `restart_report_ui` at `dfa625b4`, with and without U25, on both systems.
- `operation_journal`, `operation_journal_service` and `restart_report` with the changed engine.
- The blocking point, which was read and not seen.

## Confirmation of the fix

**`62202049`: APPROVED**, by reading. Reviewed: `git diff dfa625b4 62202049`. Nothing of it has been compiled or run yet, so the runs have to be green first.

- **The blocking point is settled.** In `ui/RestartReport.qml`, only the entry to be shown, or one above it, calls `reveal()` now. What Qt builds anew below the list doesn't any more, so the circle is broken.
- **The new test sees the fault, also when nothing moves on the screen.** In `aListComesToRestWithTheFocusOnARow`:
  - Each turn of the circle moves the list up and down again before the next picture is drawn. Qt reports both moves at once with `contentYChanged`, and the test counts these reports, not what is drawn.
  - The circle can't go on without such moves, because Qt only throws an entry away when the list moves.
  - By calculation the six heights are enough to have an entry begin in the strip that matters. Only U31 can show it.
- **Two things would make the test firmer. Neither blocks.**
  - It ends with the first quiet round. If Qt took longer than one round to build an entry, the fault could slip through. Three quiet rounds in a row would rule that out.
  - If U31 stays green, count the built entries instead: `childrenChanged` of the list's `contentItem`, or whether `itemAtIndex` gives another item for the last entry that Qt keeps below the list.
- **The limit of 2.5** is right. 2.057 was measured, and the old code comes to about four by estimate.
- **The contract** is true and in the right order now. It also says that a look in between keeps nothing.
- **The handoffs** are up to date. They say openly that U25 passed before, and U25 to U31 are planned to tell which part keeps the button in sight.
- **Compile errors:** none found by eye.
