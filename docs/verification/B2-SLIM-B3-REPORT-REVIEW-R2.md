# B2-SLIM-B3 (report window), second review

**CHANGES REQUIRED**

| | |
| --- | --- |
| Pull request | 129, branch `claude/b2-slim-b3-report` |
| Reviewed | `git diff e3b17a44de44cfe8fd70ad8d5f6b5da395f78edc 5b3a688b48a11a47769c42442421e5b36f16ffad`, the packet's own part (`git diff 2dd9fa52171fae5b84ebe518ae7023af11a64ccd 5b3a688b48a11a47769c42442421e5b36f16ffad`, 8 files), with the merges `2dd9fa52` and `682d52c9` |
| Head | `26d865312781130342e9b5413e83d96f30352007` |
| Method | Source reading, the handoff, and a comparison of the window's texts with the catalog. Nothing was built or run for this review |
| Test result | None for this round, on any system |
| Not in scope | PR 125, PR 126 and PR 128 |

The round does what the lead decided on December 30, and the notice is the right form. One new test can't pass, the notice has no room in a narrow window, and one of its numbers can be wrong. The two points that the first review sent to the lead were checked again. One finding was sent to the lead.

Line numbers are those of the head.

## Blocking

**B1. `discardWaitsWithTheRestOfItsChange` fails on correct code.** `tests/restart_report_ui_tests.cpp:603-608`. The test reads the buttons of the current row and expects those of `a.xmp`. The window opens on its first row, and unclear results are listed before earlier versions (`ui/RestartReport.qml:221-224`, `:237`, `:247-251`), so the current row is `b.jpg`, which has no buttons. The test waits ten seconds for `save` and fails. The deliberate change Z34 can't be shown with it either, because the result is the same with and without that change.
*Fix:* go to the row first, as `discardPromisesNothingAboutAFileItForgets` does (`:774-778`): focus the list, press End, and wait until the current name is `a.xmp`.

## Should be fixed in the same round

**S1. With a panel open in a small window, the notice has no room for its text.** `ui/DeleteFlow.qml:586`, `:592-649`. The icon, the text, "Show" and the close button share one row, and only the text gives way. The notice uses what is left beside the panels (`workspace._clear`). At 540 x 360 that is 220 pixels with the photo information open, and 260 with the folder tree. Calculated from the sizes in `ui/Theme.qml`, the text then gets:

| Text size | Information open | Folder tree open |
| --- | --- | --- |
| 100 % | about 35 pixels | about 75 pixels |
| 200 % | nothing | about 25 pixels |

At 100 % beside the information, that is a column of a few letters, about as tall as the free area. At 200 % the notice is far taller than the window. Both buttons are centred in its height, so they are below the edge. Before this round the text had about 100 pixels in the first case, so the second button causes it. `itFitsASmallWindowWithLargeText` has no panel open.
*Fix:* put the buttons below the text when the row gets narrow, as the footer of `UiDialog` does, and add the open panels to the test.

**S2. Escape on "Show" can leave the keyboard on a button that isn't there.** `ui/DeleteFlow.qml:219-225`, `:618`, `:583`. When another lasting notice waits behind this one, Escape closes the first, and "Show" disappears while it has the focus. The notice itself stays visible, so `onVisibleChanged` doesn't give the focus back. No ring is in sight, and Enter and Space do nothing until the next Tab or Escape. For the close button, `escapeClosesTheNoticeOnly` in `tests/lasting_notice_ui_tests.cpp` asks for the opposite: "the keyboard is at the next one".
*Fix:* in `closeNotice()`, give the focus to the close button when "Show" had it and another notice follows. No test has this notice together with another lasting one, in either order; add one.

**S3. "Not done" can be far too high after a folder was moved.** `ui/RestartReport.qml:96-98`, and `:169` in the window. The number of items that is recorded at the start counts a folder and everything in it (`src/app/copy_move_service.cpp:1503-1518`, `:2031`). On the same drive the folder is then moved in one step, which is recorded as one item (`:2301-2313`), and all others count as not started (`src/app/operation_journal.cpp:165`). If the app ends right after a folder with 1,000 photos was moved, the notice says "Done: 1. Not done: 1,000." although everything is in its new place. The number isn't new, but the notice now makes it the whole message, and it is said only once.
*Fix:* for a move or a copy, leave out "Not done" and say "Some of it may not be done." with the place, or have the record say how many items a folder stood for. The second is in PR 125 and 128, so the lead decides where.

## The first review, point by point

| Point | State | Where |
| --- | --- | --- |
| B1. "This won't come up by itself again" | Closed | `ui/RestartReport.qml:356`, `:371` |
| Two findings that aren't described | Checked. The lead has the result | |
| S1. The full journal | Closed. See N1 | `:180-181` |
| S2. A failure after the window was closed | Closed. See N2 | `:350-362`, `ui/Main.qml:2608` |
| S3 and Q1. The window that opens by itself | Closed: a notice instead, with one button. It takes neither the focus nor a key. It counts as seen only when the window was in sight or the person closed it | `ui/RestartReport.qml:41-44`, `:59-86`, `:117-123` |
| S4. How to find the window again | Closed. See N3 | `:183`, `ui/ShortcutCheatSheet.qml:114` |
| S5. The explanation in a small window | Closed by reading | `ui/RestartReport.qml:231-243` |
| S6. Missing evidence | Open. The changes on purpose haven't run, and the handoff says so | |
| N1. An open menu | Closed in the main window. A menu in a detached pane's window isn't noticed | `:36-40` |
| N2, N4, N5, N7, N8 | Closed | `:311`, `:142`, `:181`, `:337`, test `:885-889` |
| N3. "Show in folder" asks the disk on the UI thread | A packet of its own | |
| N6. The service for ratings | Whoever lands second | |
| N9. The file dialog | Closed. See N4 | test `:717-734` |

## Notes, not blocking

- **N1.** With a full journal, "Deal with some of these to make room" stays when the last row is gone, above "There are no kept files."
- **N2.** A copy that couldn't be saved gets the "warning" sign after the window was closed, not "alert": the service sends `verified: false` with every failure (`src/app/restart_report.cpp:618`), and `doubt` (`ui/RestartReport.qml:348`) reads only that. Add `result.ok &&`, and a row for it in `whatIsSaidAfterTheWindowClosed`.
- **N3.** The handoff names `shortcuts_help` as the test of the new line in the Help sheet. No test there looks for `kept-files`, so taking the line out fails nothing.
- **N4.** `savingACopy` sets the option `0x10` and says that it asks for Qt's own dialog. In Qt 6.8.3 that value is `ReadOnly`; `DontUseNativeDialog` is `0x8`. It does no harm in the off-screen runs, which have no native dialog.
- **N5.** "An interruption left a file that needs a look" is also said when the one thing is a damaged record or a drive that is away. "Something that needs a look" fits all of them.
- **N6.** A double-click on the close button of another notice can also close this one behind it, and then it counts as seen. The list still has everything.
- **N7.** When none of the files that were put back could be listed, the window doesn't give their number (`:211-215`). The short notice does.
- **N8.** With several windows open, each shows the notice, and closing it in one leaves it in the others.
- **N9.** `settledText()` (`:93-103`) doesn't read `unknown`. Normally such a change is counted in `kept` or `unclear`, and the lasting notice comes instead. If the check couldn't finish a record and another window takes it in the same moment, both are 0, and the notice could say "everything was done". Don't say it when `unknown` is above 0.

## Design

- **The notice is calm and clear.** One sentence, one action, and nothing over the first photo. The short form for "nothing left" goes by itself.
- **Order:** the message, then "Show", then close. Tab follows the same order in both directions, and "Show" is spoken with its full meaning.
- **Together with others:** the notices wait for their turn, the oldest first, and each is spoken when it comes. A short text covers this one for a moment, without its button. S2 is the gap.
- **Small windows:** S1. The row is laid out for a wide window only.
- **Words:** plain, and the same in the row, the answer and the notice. "Another drive", "unconfirmed" and "partly" each have words of their own, and none promises what a later check will find. N1, N5 and the number in S3 are the exceptions.
- **The question before Discard** starts on Cancel, and the numbers in it are the ones that are sent.

Nothing of this round has been seen. Pictures needed, of the head that lands: the notice at 1280 x 800, and at 540 x 360 with 100 % and 200 % text, each alone, with the information open and with the folder tree open; the notice above a running transfer; the notice in the Both view; and those that the first review lists.

## What was checked and is sound

- **Seen or not:** a notice that waits, a minimized window, and closing the app don't count. A report that arrives while the window is open is shown there. Opening the window takes the notice away and counts once.
- **Waiting:** another dialog, a slideshow and a minimized window hold the notice back, and it comes when they end.
- **Late answers:** an answer counts only for the action that waits for it, also after the window was closed or the service was replaced.
- **Looking again:** with "ready" and "partly" the window only looks. It starts a check when none has ended or the folder can't be used.
- **"Nothing left":** the short notice comes only when nothing is kept or unclear, and only once. Its numbers are S3 and N9.
- **Calls between QML and C++:** the names and the number of arguments fit, also in the stand-in of the tests and in the three new handlers in `ui/Main.qml`.
- **Start-up:** `app/main.cpp` and the service's code are as they were in the first review, apart from what came with PR 125.
- **The merges:** in the contract both sides are kept. `682d52c9` has no conflict.
- **Catalog:** all 138 texts of the window are in `translations/glancelot_en_XA.ts` with their markers, and none is left over.
- **Tests:** one window for all cases, no fixed sleeps, deadlines of 10 s or more, and only folders that the tests made. The settings folder is a temporary one.

## Grants

The handoff asks the lead to confirm the three lines in `ui/Main.qml` and the second button in `ui/DeleteFlow.qml`. Both are needed for the lead's decision, and small.

## Unverified

- The build and every test of this round, on Linux and on Windows. That each new assertion can fail is judged from reading.
- The widths in S1, which are calculated. A picture settles them.
- Whether Qt's own file dialog keeps the name that `savingACopy` compares after it opened.
- Speech of a real screen reader, contrast in the light theme and in high contrast.

The skills application-interface-design and design-review were available and used.
