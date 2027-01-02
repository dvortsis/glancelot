# MARKS-AT-FORCED-EXIT handoff: marks that couldn't be saved are offered at the next start

- **Branch:** `claude/marks-exit`, PR [#192](https://github.com/dvortsis/glancelot/pull/192), a draft. The tip is the head of the PR.
- **Base:** `c94445fc0d834784bb03ef70f6d6f66ca73e47a4`, a commit of `lead/integrate-25`.
- **Runs:** this code had not been compiled when this was written. `9f7bff32c90a21d1955bdc8e0f85cc1dbd76e219` is queued on the Linux machine as `marks-exit-9f7bff32` and, with faults, as `marks-exit-9f7bff32-faults`. Nothing has run on Windows; the plan is `win-marks-exit`.
- **Two parts.** (a) `fde72eb8`, `fix(culling)`: the whole wait is used. (b) the commits after it: the marks are kept and offered. (a) works without (b).

## What a person sees

| When | What happens |
| --- | --- |
| Glancelot closes while marks are still to be written | All of them are written in the order in which they were given, for as long as there is time. A photo that was marked several times is written once, with the last marks. |
| The next start, if some couldn't be written | One notice: "The marks for 12 photos in “Trip” weren't saved when Glancelot closed." with the button "Save them now". It never takes the keyboard, and waits behind the other notices that stay. |
| "Save them now" | The marks go the way of every other mark. A photo whose sidecar was changed since keeps what it has now, and a notice says so. |
| The notice is closed | They are kept, and the notice says that the next start asks again. |
| The command "Marks that weren't saved" | A window with "Save them now" and "Discard them". Escape keeps them. This is the only place where they can be discarded. |
| A photo isn't there, is another one now, or can't be read | It is named, and its marks are kept for the next start. |
| The window waits for marks at closing | It says "If you close it now, it offers to save them at the next start." once they are really on the disk; until then the old text stays. |

## How it works

- `SidecarService::finishing()` comes once at the end, while `write()` still takes something. The controller then hands over everything that it holds.
- `src/app/kept_marks.*` has the file, `marks-to-save-<n>.json` in the settings folder, and the question what may still be written. The file has a version and a checksum. Each window holds a lock beside its own file, which the system frees when the window ends in whatever way. The next start takes over the files of windows that are gone and makes one of them.
- At closing, the file is written first and forced to the disk, then the marks are written, then the file is brought up to date or removed. If the app is ended in between, the file has more than it needs, and the next start recognises what is saved.
- For each mark the file keeps which file the person saw (the identity that file commands use) and what its sidecars said before. At "Save them now" both are compared on a worker thread.

## Limits

- 100,000 marks. The newest stay, and the offer says how many had no room.
- The file holds paths. It isn't part of an export of the settings or of a report, because neither reads other files of the folder.
- A damaged file is renamed to `marks-to-save-<n>-damaged-<k>` and named in a notice. Nothing in it is used. Paths get the checks of journal records. A file of a later version is left alone.
- While the app runs as usual, nothing is written ahead. So marks that are still on their way when the app itself crashes are not covered. They are at log-off, at shutdown and at closing.

## Decisions taken

| Decision | Instead of | Why |
| --- | --- | --- |
| A file for each window, with a lock | One for each window slot | There is no slot with `--no-resume` and in safe mode, and the lock also covers a crash |
| The file before the last writes, and again after them | Only after them | Nobody knows how long the system waits |
| Closing the notice keeps the marks | Discarding them | Only a clear answer may lose work |
| Marks older than seven days are offered with their date | Dropping them | The date lets the person decide |
| A sidecar that was changed since wins, for stars with rejection, flag and label each on its own | The whole sidecar at once | A label from another program doesn't cost the stars |
| If it isn't known what the sidecar said before, one that is older than the mark counts as unchanged | Refusing | Nobody has written it since. In doubt the sidecar wins |
| A photo that can't be proven to be the same isn't written, and its mark stays | Trusting the name | Camera names repeat |
| Marks that failed earlier are kept too, unless their notice was closed | Only those that waited | The person hasn't seen them as settled |
| What was marked in this run wins over a kept mark | The order of the answer | It is the newer one |

## Files

`git diff --name-only c94445fc..HEAD`: `CMakeLists.txt` (one line, granted), `app/main.cpp` (one line), `cmake/CullingTests.cmake` (the two new sources), `cmake/KeptMarksTests.cmake`, `src/app/kept_marks.*`, `src/app/culling_controller.*`, `src/app/sidecar_service.*` (the signal), `src/app/file_grid_wiring.hpp` (which files the person sees), `src/app/command_registry.cpp` (own block), `ui/KeptMarks.qml`, `ui/SavingMarks.qml` (two sentences), `ui/Main.qml` (three lines), `ui/CompareFlow.qml` (one word), `tests/kept_marks_tests.cpp`, `tests/kept_marks_ui_tests.cpp`, `tests/culling_controller_tests.cpp` (one test), `tests/path_writes_tests.cpp` (one line), `translations/glancelot_en_XA.ts` (27 messages, added by a script because `lupdate` isn't here), `docs/SUPPORTED-CAPABILITIES.md` (one row), `docs/RELEASING.md` (the list of files that later versions read).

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
| `kept_marks_ui` | the button saves nothing; closing discards; the damaged file isn't named; the old sentence | all four tests |

In the run with faults, `kept_marks` itself has none and must be green. In `marks-exit-9f7bff32` everything must be green.

Covered: a drive that is slow at the end, one that refuses every write, an end between the file and the writes, two windows, a damaged file, a photo that was replaced, removed or never seen, a folder that is away, a sidecar that was changed or can't be read.

## Unverified

- Compiling, and every test, until the two runs are read. Windows entirely.
- A real log-off and shutdown, on both systems. The user can do that from a RUNBOOK packet.
- The look of the notice and the window at 200 % text. They use the notice and the dialog frame that all others use.

## Open questions for the lead

1. The command "Marks that weren't saved" is new to the person. Without it, a closed notice couldn't be reopened and nothing could be discarded. Is that right for 1.0?
2. Should marks also be kept while the app runs, for a crash of the app itself? It costs a write to the settings folder whenever marks wait for longer than a moment. It isn't in this packet.

`ui-design-skills`: application-interface-design was read for the notice.
