# B8A handoff: single instance and file associations (F068, UX-08, SYS-04)

**State: written and reviewed by its author, not yet compiled or run.** The runs are queued; "Test evidence" below says what is missing. Not ready for review until the main run and the faults run are in.

| Part | Branch | PR | Base | Code tip |
|---|---|---|---|---|
| 1. One window for files from outside | `claude/b8a-single-instance` | 164 | `lead/integrate-19` at `a38fd11a52b24b78d94f6531a0075d61f3372e5c` | `5a9a04f43e917bcf1f7c61206fbc307c424694d7` |
| 2. The entry in the file manager | `claude/b8a-associations` | 165 | part 1 at `5a9a04f4` (merged in) | `28eae66b82c1b0c00916e71f5455ac47bd181044` |

Only documents come after these tips. The runs use the tip of part 2, which holds both parts. Part 1 on its own has not been queued.

## What a person sees

- A photo that is opened from Explorer or a file manager while Glancelot runs opens in the window that was used last, in its current tab, like a dropped file. That window comes to the front, or its taskbar button flashes when the system doesn't allow that. A folder opens as a folder.
- Several files opened at once make one window. The first one is shown.
- Starting Glancelot without a file opens another window, as before.
- Settings > Browsing > Opening photos:
  - "Open photos in a new window" (off). Files that are opened together still share one window.
  - "Open photos from Explorer with Glancelot" (off; on Linux it says "the file manager"). It adds Glancelot to "Open with" for every photo type that it reads and, on Windows, to the menu of folders. Turned off, nothing of it is left. If the app has moved, or another copy has the entry, the page says so and one click puts it right. On Windows, "Choose default apps in Windows…" opens the system's own page.

## How it works

- Each window is a process of its own, so each has an endpoint of its own. No process stands in the middle.
- The new process asks before it makes a `QGuiApplication`, reads QML or opens a log. It ends only after the other window's interface has taken the files. Whatever goes wrong before that, it opens them itself: in doubt a photo opens twice, never not at all.
- The message is a 4-byte length and JSON with a version and paths, at most 256 KiB. Every other field is ignored. The receiver checks the paths again with the command line's rules.
- Windows: a named pipe with the session and the level of rights in its name, remote clients refused, and an access list with one entry, this user. Linux: a socket in a folder of its own, mode 0700, in the user's runtime folder; owner and mode are checked. Both ends also check the process at the other end.
- `OpenRequests::open(files)` is the one call that goes anywhere. E4's numbered moves can take it over there.

## For F6 (the installer)

`src/app/shell_associations.hpp`: `state(place, program)`, `add(place, program)`, `remove(place)`, with `ownPlace()` and `ownProgram()`. They need a `QCoreApplication`, block, and belong on a worker thread. `add` also refreshes an older entry, and leaves nothing when it fails. `remove` also removes the entry of an older version, and never another program's values. There is no command-line entry: the app itself doesn't need one. An uninstaller that can't call C++ needs one; that is F6's decision.

`types()` is the one place for the list of types. It reads `photoExtensions()` now, and D2's model can feed it later.

## Decisions taken

- A command line with nothing but paths hands over. Any option means a window of its own, so test automation and `--screenshot` behave as before. Safe mode and `--no-resume` neither ask nor answer.
- Only the window that was used last is asked. A second round asks only windows that have come since. So a hanging window costs one wait, not one for each window.
- 300 ms for a window that runs, 10 s for one that is still starting, because that one is sure to open files soon. Files that follow each other within 700 ms belong to one opening, for at most 5 s.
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

Neighbours, by `git merge-tree` on January 1, 2027: no conflict of either part with PR 157 (`dbc59da7`), 158 (`07f691a4`) and 159 (`3dd8db7c`). PR 134 (`26a1ed9c`) conflicts in `src/worker/main.cpp`, which B8A doesn't touch: that one is there without it.

Lines in shared places: `app/main.cpp` (four includes, the router after `applicationMetadata()`, one line before `FilmstripModel`, one context line, the first step of `beginViewing`), `ui/SettingsDialog.qml` (one search line, two lines on the Browsing page).

## Acceptance and its tests

| Acceptance | Test in `single_instance` |
|---|---|
| Same user only | `onlyThisUserReachesIt` (on Windows also the pipe's access list), `aStrangersWindowHearsNothing`, `aFolderThatOthersCanEnterIsNotUsed` (Linux) |
| Over the size cap is dropped | `aMessageOverTheLimitIsDropped` |
| Paths and nothing else | `onlyPathsAreRead` |
| Two at once, one window | `startedAtOnceMakeOneWindow` (processes), `realWindows` (the app) |
| A recipient that died | `aWindowThatDiedIsNoticed`, `aWindowThatDiesMeanwhileIsNoticed`; hanging: `aWindowThatHangsCostsOneWait`, `aWindowWhoseInterfaceHangsOpensNothingLater` |
| Window state and shared settings survive | `realWindows`, `theAppHandsOverAndEnds` |
| Associations in a scratch root | `shell_associations`, and the switch in `file_opening_ui`. They skip with "UNVERIFIED" and the reason if the scratch key can't be made |

The "other user" is a stand-in: a test switch makes each end take the other for a stranger. No test signs in a second user.

## Test evidence

Pending. Nothing was built or run on the PC.

- Linux, queued on `28eae66b`: the main run, one build with 26 faults, each of which must turn its test red, and controls that must pass (that is the fail-before evidence), and the pictures of the settings section.
- Windows, planned: the same tests, and 25 faults (28 in all; five belong to one system). The pipe, the access list and the registry compile nowhere else. None of them needs the desktop.
- `realWindows` uses the app's own 10 s for a window that is starting. On a machine where a start takes longer than that, it would rightly open a second window and the test would fail.

## Only a real desktop can show (for the runbook)

1. Windows: with Glancelot behind Explorer, double-click a photo. The window comes to the front, or its taskbar button flashes. Also while it is minimized and while it is maximized.
2. Windows: select five photos in Explorer and press Enter. One window, one of the five shown.
3. Windows: switch on "Open photos from Explorer with Glancelot". Glancelot is in "Open with" with its icon, and in the menu of folders. The default app for photos hasn't changed.
4. Windows: "Choose default apps in Windows…" opens the page of Glancelot (Windows 11), or the list (Windows 10).
5. Windows: switch it off. "Open with" and the menu of folders no longer show it.
6. Windows: move a portable copy, open its settings, and bring the entry up to date.
7. Windows: one window as administrator and one ordinary one. A photo from Explorer goes to the ordinary one.
8. Linux, GNOME and KDE: the switch, "Open with", several files, and coming to the front under Wayland. Check whether Glancelot becomes the default for a type that had none.

## Unverified

- Everything under "Test evidence" and in the runbook list.
- On Linux, whether a desktop takes a newly offered app as the default for types without a chosen one. The `.desktop` file can't prevent that.
- The UI skills that were read: application-interface-design and layout-spacing. The other ones were not.

## Open questions for the lead

None that block. F6 decides whether an uninstaller needs a command-line entry.
