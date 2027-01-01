# KEPT-FILES-CLEAR: review of the fixes after the first run

**Verdict at `301be072`: APPROVED.** For the fixes after it, at `852ebbf8`, see "Confirmation of the fixes" at the end: one test had to change, and it is right at `888d20a7`. At `301be072` nothing blocks. Points 1 and 2 have small fixes that are worth making before the merge. This is a verdict by reading: there was no compile log and no test output for the reviewed commit, so the run has to be green first.

| | |
| --- | --- |
| Pull request | 154, `claude/kept-files-clear` |
| Reviewed head | `301be072292e309747e413b3a96cb7607dd61bf2` (code `cab06cd4`) |
| Scope | `git diff 0fe98563 301be072`: `ui/RestartReport.qml`, `tests/kept_files_clear_ui_tests.cpp`, `translations/glancelot_en_XA.ts`, the handoff |
| Base | `0fe98563d0edaf96ef84be3815f7e30f1ccff0dc` (`lead/integrate-20`) |
| Method | Reading only, by a new reviewer. Nothing was built, run or measured |

## Blocking

None.

## Not blocking

1. **The first time the window opens, the list is still built again, and a press can still be lost** (`ui/RestartReport.qml:316`, `same`).
   - `same` compares whole rows, and a row has the field `seen`. When the window opens with something that was not announced before, `acknowledge()` calls `announcementShown()`. The look after it sends the same rows with `seen: true`. So the list counts as changed.
   - Every opening through the notice's "Show" goes this way, and so does the first opening with the command while the notice is unanswered. The person presses "Move all" just then, nothing happens, and the focus is on the row. On a slow drive this can come seconds after the opening. Nothing wrong is moved.
   - It also applies to `filesAreMovedThroughTheWindow`. There the service announces its four files, so two looks follow the opening: one with the same rows, one with `seen` changed. The second can have swallowed the press as well as the first. The test now waits for both, so it can't show this.
   - Fix: `seen` only matters for a record whose place is away (`actionsOf`, line 373). Leave it out of the comparison for all other rows, and add a case to `aPressOutlivesTheSameList` in which only `seen` changes.
2. **"The drive may not have one." also stands where the drive clearly has one** (`ui/RestartReport.qml:184`).
   - `notTrashed` without a reason is also the answer for one file that another program has open. With 207 files moved and one locked, the window says "Moved to the Recycle Bin: 207. Not moved: 1." and, at the same folder, "The Recycle Bin didn't take it. The drive may not have one." The two contradict each other, and the real cause isn't named. `whatStayedSaysWhy` expects this combination (two moved, one `notTrashed`).
   - Where nothing of the folder was moved, the sentence is right and useful. In the `noTrash` text (line 179) it is always right, because that code only comes when nothing was moved.
   - Fix: say it for `notTrashed` only if `result.moved` is 0. `stayText` doesn't see that number, so `ended` has to keep it with `stays`.
3. **An older test no longer checks what it says** (`tests/restart_report_ui_tests.cpp:1066`, `itFitsASmallWindowWithLargeText`).
   - It sends `keptChanged()` with the same rows to show that the list stays at its beginning "also after the list was read again". `put` now returns early there, so the code that puts a rebuilt list at its beginning isn't reached at that place.
   - In the app that path is still used, by the change of `seen` in point 1 among others. Change one field of a row before the signal.
4. **The comparison costs time with very long lists** (`same`). Two `JSON.stringify` for each of up to 10,000 rows run on the interface's thread, and all of them exactly when nothing has changed, so right after each opening. It wasn't measured, and no test sees it: the stand-in's `refresh()` does nothing in `everyRowOfALongListIsInReach`. Comparing the fields directly and stopping at the first difference would avoid building the texts.
5. **The short line has no test for its limits.** It is used only below 480 points of height or 640 of width (`dialog.tight`). Just above that, with text at 200 % and longer texts, the long line can take up to four lines. By calculation the list still has more than one row there.

## The questions

- **What counts as the same list.** The same number of entries in the same order, and for each the same kind, key, title, text, "can be discarded" and "drive error"; for a file also every field of its row.
  - State, path, mark, drive error, number of copies and the numbers in the notes are all in there. A file that came back, went or changed its state changes a row or the number of entries.
  - A folder's entry isn't compared by its files. That is safe, because its files follow it as entries of their own.
  - The reasons why files stayed (`stays`), the name of the trash, the status line, the title and the texts of the rows are bindings. They follow without a new list, also when the language changes. Headings and notes carry their text in the key, so the next look replaces them.
  - The same result twice is said twice, because `say` doesn't depend on the list.
- **A press on an entry that has changed.** Not possible. If anything in the list differs, all entries are built again and a press on an old one ends with it. If nothing differs, the old entry has the same marks as the new one. The window shows what the last look found. Right before each move the service reads the record again and checks path and state, and for "Move all" also the file's content, so a file that has changed since stays.
- **Tab stops.** One entry, the current one, and its button. What has the focus stays a stop until it loses it. As far as the reviewer knows Qt, it moves its active item first and tells the items after that, so the change to false is taken then. Its source wasn't at hand; the test checks it. When the focused row goes, the list differs, and the focus goes to the row that follows, as before. With the same list nothing is destroyed, and a focus that was lost is still fetched back. Cancel gives the focus away before it is switched off or hidden.
- **The short line.** "120 of 300" stands with the bar and Cancel, right after the person said yes, so it can be understood. The bar's accessible name has the full sentence, the short text is hidden from screen readers at that time, and "Stopping after this file…" is still announced in full. It is one translatable text with two places, so another order of the words works, and it ends in "…" if it is too long. The bar and the row are mirrored right to left.
- **Tests.**
  - `aPressOutlivesTheSameList` fails if the list is built again: the button is gone or has lost the focus. Key and mouse are both real presses with the signal in between.
  - The count of Tab stops fails with the old binding, and so does the check of the first folder's button.
  - The test of the small window reaches the line that failed, now also after Cancel, and names the heights.
  - `filesAreMovedThroughTheWindow` still proves the move with the real service.
  - A change in one field of a list with the same length is covered by `aFolderWithAnErrorOfItsDriveIsOff`.
  - There are no fixed waits and no deadlines under 10 s. Faults U19 to U21 are aimed at the right lines.
- **Compile errors.** None found for GCC or MSVC.
  - The run at `0fe98563` already built and ran this test program with GCC. The reviewed change has no C++ outside the test. There, the conversions of the `QPointer`, the two types of the conditional in `QCOMPARE`, the calls with `{}` and the loop over `{false, true}` are right.
  - Every place that builds `Again` was looked at too: the three calls of `lookNow` with braces, the one in `dontShowAgain`, and the default. All pass a set.
- **Translations.** All texts of the file are in the catalog, and none is left over.

## Unverified

- Compiling, all tests, the faults and the pictures at this commit. `restart_report_ui` has to be in the run too, because both test programs use the changed `put`.
- Whether the list keeps its room at 200 % with long texts in the smallest window: only the run can show the heights.
- A real screen reader, the real Recycle Bin and the real trash, Windows.

## Confirmation of the fixes

**Verdict: CHANGES REQUIRED**, for `852ebbf8ffc6afa8c09b4a80de4925bf04944a67` (last code commit `88e64c47`). One new test can't pass. The program itself is right, and points 1 to 4 are dealt with in it. Scope: `git diff 301be072 852ebbf8`, 5 files. Read by the same reviewer; there was still no output of a run.

**Blocking**

1. **`aSeenRecordChangesItsActions` looks for the button in a way that never finds it** (`tests/kept_files_clear_ui_tests.cpp:316` and `:319`).
   - `shown("restart-hide")` uses `item()`, which is `findChild`. The buttons of a row are made by a `Repeater` inside a list entry, and such items are children in the scene, not `QObject` children of the window. `tests/high_contrast_ui_tests.cpp:331` says so too, and for the same button `restart_report_ui_tests.cpp` uses `button()`, which goes through `namedAll`.
   - So the first wait ends red after 10 seconds. The second check, that the button is gone, would pass whatever the window shows, and fault U24 would be red for the wrong reason.
   - Users notice nothing, but the run and the gate fail. Fix: look for a visible one in `namedAll(h->window, "restart-hide")`, in both places.

**Confirmed**

- **`same`.** It stops at the first field that differs, and the list stops at the first entry that differs. No field that a row shows is missed: it goes through all fields of the new row, and two rows with the same key have the same type and so the same fields. `seen` is passed over except for a record whose place is away, the only place that uses it. If a place goes away or comes back, the state differs first, so an old `seen` is never used.
- **The hint.** `ended` keeps `noneMoved` with each reason. It stands for `notTrashed` only if nothing was moved, and for `noTrash` always, which comes only then. Both texts are in the catalog. `whatStayedSaysWhy` checks both cases.
- **The older test.** The second row has another state now, so the list is built again at that place. Its expectations are the same.
- **`aPressOutlivesTheSameList`.** The two new rows change only `seen`, and would fail if it counted. The first two now send the field with the same value, so they still show the same list.
- **`aVeryLongListIsReadAgain`.** It shows that the button outlives the same list with 10,000 rows and logs both times. Its limit of 10 s is only a stop, as it says.
- No compile error found in the new lines, and no fixed waits.

**Verdict at `888d20a70c5ef9ca460581fd8eaac3995c959a86`: APPROVED.** By reading `git diff 852ebbf8 888d20a7` (one test file): both lookups go through `namedAll` and ask for a visible button, and the test also checks that the row is still there and open, so it can pass now and U24 fails it for the right reason. There was still no output of a run.
