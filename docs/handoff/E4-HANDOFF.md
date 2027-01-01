# E4 handoff: when a photo, a folder or a drive can't be opened (F061, NAV-08)

- **Branch:** `claude/e4-recovery`, PR [#159](https://github.com/dvortsis/glancelot/pull/159). The tip is the head of the PR.
- **Base:** `07f691a4e9c0ef6ba869a141d84db09a093d46e9`, the head of `claude/d2-capability` (PR 158). Nothing else is stacked in between.
- **Nothing of it has been compiled or run yet.** Three runs wait on the Linux machine, all at `fb95b57d41011a76d5c540dfc7be664fb97c7d77`. The commits after it change only this document and the queue row. Their output follows here.

## What a person sees

| State | What it says | What it offers |
| --- | --- | --- |
| A photo can't be opened | Its name and the reason, for as long as it's true, also while it is tried again | Try again, Skip, Open folder. Skip comes first when the file itself is damaged, Try again when that may help. At the last photo Skip reads "Previous photo", and it is gone when there is no other photo. In the Both view there is no Open folder, because the grid is beside it. |
| Its decoder is missing | "This copy of Glancelot can't open WebP photos, because the part that reads them is missing. …" | The same |
| Its drive or share is away | "Glancelot can't reach the folder of this photo. Check that its drive or network share is connected, then try again." Never that the file is damaged. | Try again, Open a photo. It opens by itself when the folder is back. |
| The folder is lost while a photo shows | The photo stays, under "This folder can't be reached. …" | Try again. The message goes by itself when the folder is back. |
| The last folder doesn't answer at the start | Nothing for 600 ms, then "Opening photos…" and "Glancelot is still waiting for its drive to answer." | Open a photo. The whole window works meanwhile. |
| The folder of the last session or of a tab is gone | "photos is unavailable" and the folder's path, as tabs already had | Retry, Open a photo. The saved place is kept. |
| That folder is there but may not be read | The same, with a hint about permissions in place of the drive | The same |
| A folder without photos, in photo view | Its name and "There are no photos in this folder." in place of the first-run welcome | Open folder, Open a photo |

- **Keyboard:** the photo keeps the keys, so Next and Previous go on from an error. Tab goes from the photo to the buttons and on, Shift+Tab back. A held key presses nothing. When a button that has the keys goes away, the photo gets them back.
- **Screen reader:** the message is the alert, once. The buttons aren't part of it.

## How it works

- `src/app/drive_look.hpp` puts one question to a drive on a thread of its own, which is left behind when the drive hangs. Every caller limits how many there are.
- `src/app/recovery_ux.*` (`viewer.recovery`) holds the facts the view needs: `retryHelps`, `skip`, `formatItem`, `folderLost`, `folderDenied`, `asking`, `waitingFolder`. The words are the view's. A photo that is only online (CLOUD-FILES) will be one more fact there.
- `ui/RecoveryState.qml` has the buttons and the message about a lost folder.
- **A folder is "lost"** when the watcher can't read it nor the one above it, or when that one still lists it (a mount that doesn't answer). If only the folder is gone, it was deleted or renamed, and everything stays as it was.
- **Places that no longer ask a drive on the GUI thread:** the restore of the last folder at the start, the switch to another tab, Back and Forward, the photo to open after them, and two comparisons of folders in `viewer_controller.cpp` that went through `QDir`. The kind of storage is still asked for there (see "Limits").
- **A folder job that hangs** is passed after 500 ms, as soon as another one waits. The new one gets a thread of its own, at most three. What the old one brings later is dropped.

## Decisions taken

| Decision | Why, and what else was possible |
| --- | --- |
| A tab switch opens the photo at once and asks the drive meanwhile | A switch stays as quick as it was. Asking first would add a round trip to every switch. |
| Retry on a failed photo opens it directly | Through the watcher, as F5 works otherwise, it would wait for the very drive that hangs. |
| A tab or last folder that is unavailable isn't tried again by itself | Nobody watches it, and a timer would be a poll of a dead drive. Retry does it. |
| The photo stays on screen when its folder is lost | It is still worth seeing. Taking it away would be a second loss. |
| Back and Forward wait one second for the drive, then go to the folder anyway | The view then says that it waits. Passing the folder over would lose it from the history. Folders that are gone are passed over as before. |
| The order of the history goes back to where the view really is when a folder can't be opened | Before, the history believed that the view had arrived. |
| Presses of Back while the drive is asked are counted | Two presses go two folders back. |
| A photo that may not be read still has neighbours | Otherwise Skip and Next were dead there. |
| "Try again" on a photo, "Retry" on a tab | The comparison view (C3) and the grid say "Try again". A test of the tab state asks for "Retry", so that stays. |

## Where it meets other open changes

Checked with `git merge-tree` on January 1, 2027. No conflict with PR 144 (A7A) or `main`.

- **PR 153 (E1B), 156 and 157 (C3): `submitNavigation` in `viewer_controller.cpp`. Not only text.** They run the folder jobs on a pool of their own (`stepPool`). `roomForNavigation()` must then set the size of `stepPool` instead of `navigationPool`, and `stuckLookahead` is no longer needed. Keep both `hold` and `started->store(true)` in the job. Their tests that hold a job with `beforeNavigation` while another one waits need `glancelot::drive_look::testStuckMs = 60000`, as `late_baseline_tests` here.
- PR 156 and 157: `cmake/ViewerSources.cmake`. Keep both sides.
- PR 157: the lists of panes in `onInputFocusItemChanged` in `ui/Main.qml`. Keep `compareFlow` and `recoveryState`.
- PR 134 (C2A) and 157: the status toast in `ui/Main.qml`. Keep this packet's line of `onCanvas` and their `visible`. PR 134 also conflicts with the base without this change, there, in `src/worker/main.cpp` and in the translations.
- `translations/glancelot_en_XA.ts`: keep both sides.

## Grant check

`git diff --name-only 07f691a4..HEAD`. In the row, in the task or granted by the lead during the work: `CMakeLists.txt` (one line), `app/main.cpp` (`navigationRequested`), `cmake/RecoveryUxTests.cmake`, `cmake/ViewerSources.cmake`, `docs/WORK-QUEUE.yaml` (own row), `include/glancelot/viewer_controller.hpp` (`recovery`), `src/app/recovery_ux.*`, `src/app/folder_history.cpp`, `src/app/viewer_controller.cpp`, `tests/recovery_ux_ui_tests.cpp`, `translations/glancelot_en_XA.ts`, `ui/Main.qml`, `ui/RecoveryState.qml`. `include/glancelot/folder_history.hpp` is unchanged. Outside the grant:

- `src/app/drive_look.hpp`: `folder_history.cpp` also compiles in a test program without the viewer, so it can't use `recovery_ux.hpp`.
- `tests/folder_history_tests.cpp`, one line: the answer of Back now comes through the event loop, so the test waits for it.
- `tests/failed_open_ui_tests.cpp` and `tests/late_baseline_tests.cpp`: they hold a folder job on purpose, and the new rule would pass it after 500 ms. They switch that off.

## Tests

`tests/recovery_ux_ui_tests.cpp` (CTest `recovery_ux`), through the shipped `Main.qml` with the real decoder. For the faults, one build has each fault behind a switch. Each `e4_fault_*` must fail, and `e4_control` runs the same rows without a fault and must pass.

| Run | Log | Result |
| --- | --- | --- |
| Targeted tests | `e4-fb95b57d.log` | waits |
| Pictures of each state (light, dark, high contrast, 200 %, 540x360, right to left) | `e4-fb95b57d-shots.log` | waits |
| 23 faults and the control | `e4-fb95b57d-faults.log` | waits |
| Windows, plain and faults | the lead's plan | not started |

## Limits and what is unverified

- No real network share, unplugged drive or screen reader has been tried. The tests hold an answer back, rename a folder or make the watcher see nothing.
- On Windows the two rows of `aShareThatGoesAwayIsNotTheFilesFault` skip if the system refuses to rename a folder that is watched.
- The watcher has one thread. If that one hangs on a dead share, a lost folder is noticed only when it comes back. The buttons don't depend on it.
- At most three hanging folder jobs are passed. After that, the next one waits for one of them.
- On Linux, a share that is unmounted while its empty mount folder stays looks like a folder whose photos were deleted, as before.
- `isPrefetchPermitted` and `effectiveStorageType` still ask for the kind of drive on the GUI thread. That is E1B's. So the limit of 50 ms at the start is shown for the restore of the last folder, whose question the test holds back, and not for every question to a drive at the start.
- The `navigationRequested` handler in `app/main.cpp` has no test of its own. Its two parts, `RecoveryUx::look` and the history, are tested.
- The skills application-interface-design, layout-spacing, typography-ui and design-review were read before the UI work.

## Open questions for the lead

None.
