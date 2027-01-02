# B2-SLIM-B3 (report window), first review

**CHANGES REQUIRED**

| | |
| --- | --- |
| Pull request | 129, branch `claude/b2-slim-b3-report` |
| Reviewed | `git diff 0462700489452164e58216bda9ee9b3e476cce06 e3b17a44de44cfe8fd70ad8d5f6b5da395f78edc`, 20 files |
| Method | Source reading, the author's handoff, the Linux log of this head, and pictures of an earlier head (`211414ac`). Nothing was built or run for this review |
| Test result | Linux, this head: 30 of 30 programs passed. Windows: not run |
| Not in scope | PR 125 (`restart_report` before this diff), PR 126 and PR 128 |

Switching the recording on is done with care, and the window is built well. What blocks is that some of its sentences aren't true. Two findings were sent to the lead and aren't described here. They block too.

Line numbers are those of the reviewed head.

## Blocking

**B1. "This won't come up by itself again" is not so.** `ui/RestartReport.qml:289`. The button is offered only for a place that can't be checked right now. When its drive is back, what is found there is announced again. That is the design (`src/app/restart_report.hpp`, at `dontShowAgain`), and `anOpenResultOnADriveThatIsAway` in `tests/restart_report_tests.cpp` asserts it.
*Fix:* say what it does, for example "This won't come up by itself while its place can't be checked. It stays in this list." Add the sentence to `whatAnActionSays`, which has no row for this action.

## Should be fixed in the same round

**S1. The sentence about the full journal stays after room was made.** `ui/RestartReport.qml:129`; `full` is taken back only when the window closes (`:352`). After a successful Discard the window still says "Glancelot can't record more changes".
*Fix:* say it in the past, which stays true: "A change couldn't be recorded, because …".

**S2. After the window was closed, a failure is said without its file and its action.** `ui/RestartReport.qml:277-279`, `:304`. The notice then reads "That place can't be written to. Check that its drive is connected …" over a photo, with the "info" icon, and goes away after a moment. Nobody can tell what it is about. A picture of the earlier head shows it.
*Fix:* name the file and what was asked for in the notice, and use the "alert" kind for a failure.

**S3. One key press can use up the only announcement.** The window opens by itself right after the first picture, which is when people start to press keys. The focus is on Close (`:347`), and the announcement counts as seen as soon as the window is open (`:349`, `:71-75`). Enter in the grid, Space or Escape, pressed at that moment for something else, closes the window, and no later start says it again. `UiDialog` protects against held keys and double-clicks, not against a new press.
*Fix:* when it opens by itself, put the first focus on the list, where Enter and Space do nothing, or count it as seen only after the person did something in it. Close stays the default either way.

**S4. Nothing tells a person how to find the window again.** After Close, only the command leads back. The window doesn't mention it, and the Help sheet doesn't list it, although "Open diagnostics folder", its nearest relative, is there (`ui/ShortcutCheatSheet.qml:114`).
*Fix:* one line in the window when it opened by itself, for example "You can open this list again with the command “Show files kept after an interruption”.", and an entry in the "Help" group of the sheet (another file, so the lead grants it).

**S5. In a small window the explanation is out of sight from the start.** At 540 x 360, also with 100 % text, the list opens scrolled to the first file, and "A change to your files was cut short. This is what Glancelot found." is above it. With 200 % text the buttons of the row are below the edge as well.
*Fix:* start at the top when the window opens by itself, and scroll to the row when the person moves in the list.

**S6. Evidence that is still missing.** The table of deliberate changes in the handoff has 28 rows and no result ("None yet"). AGENTS.md asks for them before the handoff. The handoff also still says that this head has no result.

## Question for the lead

**Q1. Should the window open when there is nothing to decide?** An operation that was only not recorded to its end ("Everything was done. Only the end wasn't recorded."), or a file that is back under its own name, opens the modal window too. The B2-slim decision asks for one modal report; the build decisions of December 25 say that it opens "when there is something to decide". The report has `kept` for telling the two apart, and `ui/RestartReport.qml` doesn't use it. Recommended: a lasting notice when nothing is kept or unclear, the window otherwise.

## Notes, not blocking

- **N1.** `free` (`ui/RestartReport.qml:29`) doesn't know about an open menu. The window can open over a context menu that was just opened.
- **N2.** "The folder couldn't be opened." (`:248`) is also what is said when the file is gone or its name is one that Windows can't tell from another.
- **N3.** "Show in folder" asks the disk on the UI thread (`src/app/platform_integration.cpp:18`). The call isn't new, but the drives in this list are the ones that were in trouble, so it can hold up the window here.
- **N4.** On Linux "Show in folder" opens the folder only, and most file managers hide a name that starts with a dot. The place in the row helps; the sentence for an unfinished copy ("Open the folder and look at it first") doesn't say it.
- **N5.** With a full journal in which every entry is on a drive that is away, no row can make room, but the window says "Deal with some of these to make room". That case was moved to 1.1; the sentence could be more careful.
- **N6.** `app/main.cpp` looks again after the three services of today. When the service for ratings (PR 131) lands beside this, it needs the same line.
- **N7.** Whether the result of an action is spoken depends on the role `AlertMessage` alone (`:526`). `ui/RenameFlow.qml` also calls `Accessible.announce`. Do the same, or check it with a screen reader.
- **N8.** `itFitsASmallWindowWithLargeText` doesn't cover large targets or the long texts of en_XA.
- **N9.** `savingACopy` calls `saveTo` itself. That the button opens the file dialog with the right name isn't tested.

## Design

Seen: the dark theme only, at 1280 x 800 and at 540 x 360 with 100 % and 200 % text, and the question before Discard. The pictures are of `211414ac`, before the change to the icons and to the words for a single copy.

- **What the eye meets first** is the title, then the open row with its actions, then Close. That is the right order at 1280 x 800. In the small window the explanation is missing (S5).
- **Good:** one filled button; the actions of a row are quieter than Close; files that may be lost come first; the question before Discard starts on Cancel; there is no blame and no promise of undo.
- **Words:** short and plain, and like those of the other dialogs. Exceptions are B1, S1 and S2.
- **Calm:** most people never see it. No window, no folder and no notice appear without an interruption. Q1 and S3 are what is left.
- **Text at 200 %:** the lines of a sentence stand further apart than the title above them. It is the line height of the other dialogs, so it is polish for all of them.
- **Icons:** `UiIcon` uses the geometry renderer, not the curve renderer, so the known fault of Qt 6.8.3 doesn't apply. In the older pictures icons are drawn above and below the list; the fix and its test (`nothingIsDrawnOutsideOfTheList`) are in this head and passed on Linux.
- **Motion:** only the turning icon while it waits, as everywhere in the app.

Pictures still needed, of the head that lands: light and dark; high contrast; 540 x 360 with 200 % text and large targets; en_XA; checking; nothing kept; the folder can't be used; a full journal; a damaged record; the list with the lines for what isn't listed; the question before Discard with one copy, and the second question.

## What was checked and is sound

- **Start-up:** `install()` reads and writes nothing. The check runs on a worker after the first picture, or once it is clear that there is none. Safe mode checks only when asked.
- **No folder without a reason:** `neverUsed()` answers before the journal is opened, for the check and for every look. `scripts/verify-recovery.py` compares the whole settings folder before and after the app ran, in safe mode and without it.
- **Folder missing, read-only or away:** the state is "unavailable", the command stays on, and the window offers "Check again".
- **Two windows:** an operation that another window runs isn't touched, and a list that is out of date answers with "changed" instead of acting.
- **Other programs:** only `app/main.cpp` calls `install()`, after the maintenance modes have returned. The decoder is a program of its own.
- **Closing:** the service outlives every file service. A check that hangs costs at most one second, and the full-journal signal can't reach a service that is gone.
- **Late answers:** an older look never replaces a newer one, and an answer counts only for the action that waits for it.
- **An action stays with its row:** rows are copies, Put back and Move to Trash send the path and the state that were shown, and both are checked again before anything happens. Put back never replaces a file. The question before Discard keeps the row that it was asked for.
- **Keys:** Home, End, Page Up and Page Down pass over headings, and after an action the focus is on a row, not on a button.
- **Command:** registered without a shortcut, handled on the `Loader` as AGENTS.md asks for a window that loads late, and off with its reason when nothing is kept. Settings lists it with all other commands.
- **Catalog:** all 107 texts of the window are in `translations/glancelot_en_XA.ts` with their markers, and none is left over.
- **Tests:** one window for all cases, no fixed sleeps, deadlines of 10 s or more, and only folders that the tests made. The settings folder is a temporary one, so the journal of a real profile is out of reach.
- **`operation_journal_reconcile.cpp`:** what is found finished counts only when the drive reports no error for its name. Six rows test it.

## Grants

The queue row names `ui/RestartReport.qml`, `src/app/restart_report.*`, `ui/Main.qml` (one Loader), `src/app/viewer_controller.{cpp,hpp}` and two of the test files. The handoff names every other file of the diff and says that the lead granted it or that it belongs to the packet. The lead confirms these, above all `app/main.cpp`, root `CMakeLists.txt`, the two extra lines in `ui/Main.qml`, `src/app/command_registry.cpp`, `src/app/mutation_journal.hpp` and `src/app/operation_journal_reconcile.cpp`.

## Unverified

- Everything on Windows: the build with MSVC, all programs, and the first start of the app with recording on.
- The runs with deliberate changes, so that each new assertion can fail is judged from reading only.
- Most lines in `app/main.cpp`. `recovery_process` starts the app and shows that viewing makes no folder; that the app records a change, and that the list follows it, is tested only with the parts.
- Speech of a real screen reader, contrast in the light theme, and scrolling 10,000 rows on a screen.
- The time of the first check with a large journal on a normal PC.

The skills application-interface-design and design-review were available and used.
