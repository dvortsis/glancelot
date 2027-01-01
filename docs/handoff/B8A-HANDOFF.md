# B8A handoff: single instance and file associations (F068, UX-08, SYS-04)

**State: the first review (`docs/verification/B8A-REVIEW.md` on `claude/review-b8a-r1`, CHANGES REQUIRED) is answered. Not yet compiled or run.** The runs are queued; "Test evidence" below says what is missing.

| Part | Branch | PR | Base | Code tip |
|---|---|---|---|---|
| 1. One window for files from outside | `claude/b8a-single-instance` | 164 | `lead/integrate-19` at `a38fd11a52b24b78d94f6531a0075d61f3372e5c` | `9ab2ff5d170d25da29fe95848d1abaa95664f1ce` |
| 2. The entry in the file manager | `claude/b8a-associations` | 165 | part 1 at `9ab2ff5d` (merged in) | `ddd976b589a566f2b0474097b6b19fbedabcf81b` |

The review looked at `4ab3efdf` and `0451b928`. Only documents come after these tips. The runs use the tip of part 2, which holds both parts. Part 1 on its own has not been queued.

## What a person sees

- A photo that is opened from Explorer or a file manager while Glancelot runs opens in the window that was used last, in its current tab, like a dropped file. That window comes to the front, or its taskbar button flashes when the system doesn't allow that. A folder opens as a folder.
- Several files opened at once make one window. The first one is shown, and the arrow keys reach the others in its folder. A notice counts those from other folders, for example "3 photos from other folders weren't opened."
- If the person goes somewhere else while a slow drive is still being asked about a folder, that counts, and a notice names the folder that wasn't opened.
- Starting Glancelot without a file opens another window, as before.
- Settings > Browsing > Opening photos:
  - "Open photos in a new window" (off). One window for each opening, and one for a selection.
  - "Offer Glancelot in Explorer" (off; on Linux it says "in the file manager"). It adds Glancelot to "Open with" for every photo type that it reads and, on Windows, to the menu of folders. Turned off, nothing that Glancelot wrote is left; what the system noted itself stays (a choice that the person made on Windows, a cache that lists other apps on Linux). On Linux the switch says that the system may then use Glancelot for a type without a default app. If the app has moved, or another copy has the entry, the page says so and one click puts it right. A file of the same name that somebody else made stays as it is, and the page says so. On Windows, "Choose default apps in Windows…" opens the system's own page.

## How it works

- Each window is a process of its own, so each has an endpoint of its own. No process stands in the middle.
- The new process asks before it makes a `QGuiApplication`, reads QML or opens a log. It ends only after the other window has taken the files. That is its interface's decision for the first file of an opening; the others of the same opening get their answer at once, because the window is busy with the first. Whatever goes wrong before that, it opens them itself: in doubt a photo opens twice, never not at all.
- The message is a 4-byte length and JSON with a version and paths, at most 256 KiB. Names that change on the way and lists that don't fit aren't handed over: the process opens them itself. Every other field is ignored. The receiver checks the paths again with the command line's rules.
- Windows: a named pipe with the session and the level of rights in its name, remote clients refused, and an access list with one entry, this user. Linux: a socket in a folder of its own, mode 0700, in the user's runtime folder; owner and mode are checked. Both ends also check the process at the other end.
- `OpenRequests::open(files)` is the one call that goes anywhere. E4's numbered moves can take it over there.

## For F6 (the installer)

`src/app/shell_associations.hpp`: `state(place, program)`, `add(place, program)`, `remove(place)`, with `ownPlace()` and `ownProgram()`. They need a `QCoreApplication`, block, and belong on a worker thread. `add` also refreshes an older entry, and leaves nothing when it fails. `remove` also removes the entry of an older version, and never another program's values. There is no command-line entry: the app itself doesn't need one. An uninstaller that can't call C++ needs one; that is F6's decision.

`Place::tell` is called once after each change. `State::Foreign` means that the file isn't ours.

`types()` is the one place for the list of types. It reads `photoExtensions()` now, and D2's model can feed it later.

## Decisions taken

- A command line with nothing but paths hands over. Any option means a window of its own, so test automation and `--screenshot` behave as before. Safe mode and `--no-resume` neither ask nor answer.
- Only the window that was used last is asked. A second round asks only windows that have come since. So a hanging window costs one wait, not one for each window.
- 300 ms for a window that runs, 10 s for one that is still starting, because that one is sure to open files soon. Files that follow each other within 700 ms belong to one opening, for at most 15 s (it was 5 s: a slow machine needs some seconds to start a hundred processes). The lock may take 2 s, because nobody waits for a window while holding it.
- Files from other folders: a notice, and no background tabs. The app has no small call for one: `newTab()` copies the current place and goes there, and a window has at most 8 tabs.
- A request has a number from its beginning, and each move of the person takes the next one. The controller has no count that others can read, so the moves are seen by its signals: a folder at once, a photo when it is opened. A step that is still waiting for its folder doesn't count yet. PR 159's `recovery` number closes that gap: `OpenRequests` then compares it in place of `m_number`.
- A window with a dialog open declines, and the photo opens in a window of its own. The question on screen is about the files that were open when it was asked.
- Different settings folders never meet. On Linux, neither do different displays. Without a safe runtime folder there is no endpoint, and each photo opens its own window.
- Plain system calls instead of `QLocalServer`: it needs an application object and an event loop, and the new process should be gone before either exists.
- Whether a path is a folder is asked on another thread. After 1 s the window opens the path as a photo, so that it says what it is waiting for.
- On Linux the `.desktop` file doesn't offer folders: some desktops would then make Glancelot the program for folders. An entry of the same name that somebody wrote is left alone.
- `ms-settings:defaultapps?registeredAppUser=Glancelot` on Windows 11, and the plain page before that. Microsoft documents the parameter only from Windows 11 21H2 with the April 2023 update.

## Files changed (grant check)

Granted, in the row or in the lead's brief: `app/main.cpp`, `app/startup_intent.cpp`, `src/app/instance_router*`, `src/app/shell_associations.*`, `src/app/settings_policy.cpp`, `tests/single_instance_tests.cpp`, `cmake/SingleInstanceTests.cmake`, one line in `CMakeLists.txt`, `ui/SettingsDialog.qml`, `translations/glancelot_en_XA.ts`, this row of the queue.

Outside the grant:

| File | Why |
|---|---|
| `app/startup_intent.hpp` | `Intent` now carries the files |
| `src/app/open_requests.*` | The entry point for files from outside. It is beside `viewer_controller`, which isn't touched, so E4 has no conflict |
| `src/app/file_opening.*`, `src/app/file_associations.*`, `ui/FileOpeningSettings.qml` | The two settings, as a component of their own |
| `src/app/settings_file.cpp` | Reset removes the new key (two lines) |
| `tests/recovery_startup_tests.cpp` | Two files on the command line were an error, and are allowed now |
| `tests/path_writes_tests.cpp` | Two rows for the new writes |
| `tests/file_opening_ui_tests.cpp`, `tests/shell_associations_tests.cpp`, `tests/association_scratch.hpp` | Tests |

Neighbours, by `git merge-tree` of part 2 on January 1, 2027: no conflict with PRs 147, 150, 157, 158 and 159. Two conflicts come from B8A: PR 144 (`ui/SettingsDialog.qml`, translations) and PR 166 (`app/main.cpp`). Those with PRs 24, 27, 134, 141 and 163 are in files that conflict without B8A too. PR 140 conflicts in `cmake/AnimationStreamTests.cmake`, which B8A doesn't touch.

Lines in shared places: `app/main.cpp` (four includes, the router after `applicationMetadata()`, one line before `FilmstripModel`, one context line, the first step of `beginViewing`), `ui/SettingsDialog.qml` (one search line, two lines on the Browsing page).

## Acceptance and its tests

| Acceptance | Test in `single_instance` |
|---|---|
| Same user only | `onlyThisUserReachesIt` (on Windows also the pipe's access list), `aStrangersWindowHearsNothing`, `aFolderThatOthersCanEnterIsNotUsed` (Linux) |
| Over the size cap is dropped | `aMessageOverTheLimitIsDropped` |
| Paths and nothing else | `onlyPathsAreRead`, `whatOneMessageCantCarryStaysHere` |
| Two at once, one window | `startedAtOnceMakeOneWindow` and `aHundredFilesAtOnce` (processes), `realWindows` (the app) |
| A recipient that died | `aWindowThatDiedIsNoticed`, `aWindowThatDiesMeanwhileIsNoticed`; hanging: `aWindowThatHangsCostsOneWait`, `aWindowWhoseInterfaceHangsOpensNothingLater` |
| Window state and shared settings survive | `realWindows`, `theAppHandsOverAndEnds` |
| Associations in a scratch root | `shell_associations`, and the switch in `file_opening_ui`. They skip with "UNVERIFIED" and the reason if the scratch key can't be made |

For the findings of the review: `withTheSettingAnotherOpeningHasAWindowOfItsOwn` (B1), `filesFromOtherFoldersAreCounted` (B2), `aLateAnswerUndoesNothing` (B6), `theOthersOfAnOpeningDontWaitForTheInterface` (N1), `aWindowThatIsGoingTakesNothing` (N4), `aSilentSenderDoesntHoldTheEnd` (N5), `addAndRemoveLeaveNothing` (N7), `theSystemIsToldOnce` (N8), `somebodysOwnEntryStays` (N10), `itFitsEveryWindow` (N12: largest text and right to left). B3 and B5 are changes of tests. `single_instance` runs alone (N2).

The "other user" is a stand-in: a test switch makes each end take the other for a stranger. No test signs in a second user.

## Test evidence

Pending. Nothing was built or run on the PC.

- Linux, queued on `ddd976b5`: the main run, one build with 36 faults, each of which must turn its test red, and controls that must pass (that is the fail-before evidence), and the pictures of the settings section.
- Windows, planned: the same tests, and 35 faults (39 in all; seven belong to one system). The pipe, the access list and the registry compile nowhere else. None of them needs the desktop.
- `aHundredFilesAtOnce` writes the number of windows and the time into its log. With much patience it must be one window; with the app's own times it only must lose no file.
- `realWindows` uses the app's own 10 s for a window that is starting. On a machine where a start takes longer than that, it would rightly open a second window and the test would fail.

## Only a real desktop can show (for the runbook)

1. Windows: with Glancelot behind Explorer, double-click a photo. The window comes to the front, or its taskbar button flashes. Also while it is minimized and while it is maximized.
2. Windows: select five photos in Explorer and press Enter. One window, one of the five shown. Then twenty photos, and search results from several folders: one window, and a notice with the right number.
3. Windows: switch on "Offer Glancelot in Explorer". Glancelot is in "Open with" with its icon, and in the menu of folders. The default app for photos hasn't changed.
4. Windows: "Choose default apps in Windows…" opens the page of Glancelot (Windows 11), or the list (Windows 10).
5. Windows: switch it off. "Open with" and the menu of folders no longer show it.
6. Windows: move a portable copy, open its settings, and bring the entry up to date.
7. Windows: one window as administrator and one ordinary one. A photo from Explorer goes to the ordinary one.
8. Windows: a copy of the app in a folder with a percent sign in its name, such as `50%Done`. "Open with" starts it. Explorer may take `%D` for a placeholder.
9. Linux, GNOME and KDE: the switch, "Open with", several files, and coming to the front under Wayland. Check whether Glancelot becomes the default for a type that had none.

## Unverified

- Everything under "Test evidence" and in the runbook list.
- On Linux, whether a desktop takes a newly offered app as the default for types without a chosen one. The `.desktop` file can't prevent that.
- On Wayland the activation token of the new process isn't passed on. The window can only ask to come to the front, and the desktop may refuse. A known limit until somebody has tried it.
- The UI skills that were read: application-interface-design and layout-spacing. The other ones were not.

## Open questions for the lead

None that block. F6 decides whether an uninstaller needs a command-line entry.
