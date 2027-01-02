# The offer to restore the tabs of before a crash (B9, PR 27), review

| What | Verdict | Reviewed |
| --- | --- | --- |
| The packet, `claude/b9-restore-ui` | **APPROVED**, on condition of the runs below | `git diff caf9d0af efc2ddea` (code tip `03f682e0`) |
| The two commits of the join, on `lead/integrate-25` | **CHANGES REQUIRED**: one test, B1. Their product code has no finding | `c87f6635`, `09424bdf` |

**Method:** source reading only. **There is no compile log of the packet's own tip**, and none of its tests has run anywhere. The joined head `09424bdf` was built on Linux. By the extract of that log and the lead's word, only `grid_header_ui_tests` failed to link, which belongs to another packet and is fixed in `118d903d`. Nothing ran on Windows. Line numbers of the join are those of `118d903d`.

## Blocking

**B1. `itStaysOffTheHeaderAndTheFilter` can't pass when the whole program runs** (`tests/restore_ui_tests.cpp:191` and `:193`, from `c87f6635`). Both lines wait until the grid of the folder `here` has exactly 3 rows. All tests of the class share that folder. `aMarkThatWaitsIsStillSaved`, which runs earlier, rates its first photo and waits until the rating is in the file, so `p1.xmp` lies there from then on. The grid lists every regular file, a sidecar too, when it lists the folder anew (`docs/handoff/C2A-HANDOFF.md`, "A new `.xmp` file appears as a row of its own in the grid only at the next refresh"), and it does so each time it is opened. The name contains the "p" of the filter as well. So the count is 4 both times, and both rows end in a timeout although the program is right. In the run with faults they would be red for this reason too, which would prove nothing about the fault.

- *Fix:* let `aMarkThatWaitsIsStillSaved` rate a photo in a folder of its own, or give the new test its own folder. Not only another number: the count would then depend on the order of the tests.
- *How to check this finding:* both rows, "there is room" and "there is none", are red in the run of all tests on `118d903d`, at the first wait. If they are green there, the finding is wrong and falls away.
- The fix is mechanical. This reviewer, or the lead by reading the diff, can confirm it.

## The questions of the brief

| Question | Answer, by reading |
| --- | --- |
| Restore | Adds to what is open and never replaces it. Places that are open already aren't added again. At most eight; the rest stays on offer, and the active one is the last to stay out. The new set is saved within about 500 ms |
| Close the notice | Nothing is given up while the window is open. The command still restores |
| Ignore it and close the window | The old tabs are gone. Decided and accepted for 1.0 |
| Close at once, before the first place is saved | The record is untouched, and the tabs come back at the next plain start |
| A second crash | After Restore and the next save, everything is there. Before Restore: see N1 |
| Two windows, two running copies | Each has its own slot, claim and record, and neither writes into the other's |
| A photo from Explorer | It opens first. The offer comes when the photo and the folder's list are at rest, and never takes the keyboard. Where it lies: see N2 |
| A photo handed over by a second start | It opens, because the notice isn't modal. If it arrives while the restored tab is still opening, it takes that tab's place, as any opening does (N5) |
| Folders that are gone, slow or on a missing drive | The offer and the restore ask no drive. The tab comes, and E4's message offers Retry |
| A damaged record, one of a newer version, a very large one | No offer. The engine limits tabs, path length and file size before this code sees them |
| Private information | Nothing new is stored. The notice shows the name of a folder, never its path |
| The setting that turns it off | **There is none** (N3) |
| The fixture `tests/fixtures/persisted/1.0/settings.json` | Needs no change, since no key and no field is new |
| Words, keyboard, screen reader | Clear and short. Tab reaches the notice, Return restores, and the focus goes to the photo. The spoken name contains the visible one. The notice is announced |
| 200 % text, 540x360, right to left, contrast, motion | Each is a row of `itLiesOverNothing`; no new motion. Nothing was seen rendered |
| Cost at the start of the app | **Not measured.** By reading, one early return for each change of state when there is nothing to offer, and no access to a file |
| Tests that can't fail | None found. Each has a fault aimed at the line that it is about, the two of the join too. No fixed sleep, and no deadline under 10 s |

Files outside the packet's own are named and explained in the handoff. The skills `application-interface-design` and `design-review` were read for this. Their check of a rendered window is open.

## Not blocking

- **N1. A second crash before Restore loses the old tabs.** The place of the opened photo replaces the record about half a second after it has settled, and from then on the old tabs are only in memory. So are those that had no room. The handoff's limits name only the person who ignores the offer and closes the window. Not worse than today, where such a start never offers them. Add it to the limits, and to the decision if it is meant to cover this.
- **N2. Over a photo the notice covers its lower edge until it is closed,** as every notice that stays does. `noticeTop` is 0 there, and `itLiesOverNothing` demands that it shows, also at 540x360 with 200 % text, where a long folder name may take about half the height (an estimate). If "doesn't cover the photo" is meant strictly, this is a product decision for the lead.
- **N3. No setting turns the offer off,** and the handoff doesn't say so. Somebody who never wants it closes the notice after each crash. Say it under "Decisions taken".
- **N4. In the view with grid and photo, the offer can come and go** in a small window, as the message of the photo's pane appears and disappears. If the notice had the keyboard, the focus goes back to the content each time. Rare, and nothing is lost.
- **N5. A photo that is opened while the restored tab is on its way takes that tab's place,** so this one old tab is gone. `aPhotoThatIsOpenedMeanwhileWins` expects it. One line in the limits would do.
- **N6. `noticeTop` leaves out the message about a changed photo** at the top of the picture. In a small window with large text the offer could reach it. The list in the test's `problem()` leaves it out too.
- **N7. Restore without room** sends the keyboard back to the photo and offers the notice anew, so somebody without a mouse goes there again with Tab. It is announced.
- **N8. The handoff** still says that the code hasn't been compiled and that `noticeTop` covers only the grid's message. Bring it up to date with the runs and the two commits of the join.

## What has to be green, and red

On the head that is merged, after the fix of B1:

- `restore_offer`, all: `theTabsComeBesideWhatWasOpened`, `thereIsNothingToOffer` (5 rows), `aDamagedRecordIsNotOffered`, `halfARecordOffersOnePlace`, `aFolderThatIsGoneKeepsItsTab`, `whatHasNoRoomIsKept`, `anEmptyWindowTakesTheTabs`, `aPhotoThatIsOpenedMeanwhileWins`, `aResetNamesTheFile`.
- `restore_ui`, all: `itAsksAndTheKeyboardAnswers`, `afterClosingTheCommandStillRestores`, `itSaysWhatHasNoRoom`, `itEndsAComparisonAsAnyTabDoes`, `whatMattersMoreGoesFirst`, `aMarkThatWaitsIsStillSaved`, `itLiesOverNothing` (16 rows), `itStaysOffTheHeaderAndTheFilter` (2 rows), `itStaysOffWhatThePreviewSaysOfTheFilter`, `itWaitsUntilThereIsRoom`, `aStartWithoutTheSettingsSaysSo`.
- The neighbours: `recovery_controller`, `recovery_startup`, `recovery_ux`, `tabs_recovery`, `lasting_notice_ui`, `restart_report_ui`, `operation_journal_ui`, `persisted_format`, `single_instance`, `file_opening_ui`, `command_routing`, `command_handlers_ui`, `command_list_ui`, `shortcuts_help`, `compare_panes_ui`, `culling_ui`, `mark_filter_ui`, `grid_header_ui`, `grid_keeps_list_ui`, `translation_coverage_ui`.

With the faults:

- `b9-03f682e0-faults`: every row that the handoff's table names is red, and the row "the first start" of `thereIsNothingToOffer` is green.
- The faults of the join, on a head with B1 fixed: `itStaysOffTheHeaderAndTheFilter` "there is none" is red because the notice lies over the header or the filter, not because of the count, and `itStaysOffWhatThePreviewSaysOfTheFilter` is red because it lies over `previewStateDetail`. "there is room" may stay green. The run on `09424bdf` can't show the first one.

## Unverified

Everything that needs a run: the tests, the faults, the time at the start. Windows, which the full gate covers. A real screen reader, a real crash, a real slow or missing drive, and the look of the notice in a rendered window.
