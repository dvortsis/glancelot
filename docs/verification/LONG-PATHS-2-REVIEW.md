# LONG-PATHS part 2: review

- **Verdict: CHANGES REQUIRED**
- **PR:** [dvortsis/glancelot#114](https://github.com/dvortsis/glancelot/pull/114)
- **Reviewed:** `53324f9ce33b16f2a9bb06b98251b261b6a11607`, only what it adds to part 1 (`4b0cb2a5`) and `main` (`c24483a6`)
- **Reviewer:** a fresh session that wrote none of this code and didn't review part 1

Opening, listing, thumbnails, watching and copying out work at long paths and beside a neighbour with nearly the same name. Two refusals that the packet promises are incomplete. Line numbers are those of the reviewed commit.

## Blocking

### 1. The check of a folder's contents before a delete is incomplete

`countContents()` (`src/core/file_operations.cpp:178`) looks for a path of 260 characters or more inside the folder. The folder is accepted, although it holds a path of 300 characters, in each of these cases:

| Case | Result |
|---|---|
| The look ahead reaches its limit. All chosen items share it, so a large folder can use it up for the next one | 1 target, 0 rejected, `contentCountComplete` false |
| A subfolder can't be read | 1 target, 0 rejected |
| The long path is made after the plan. `executeDeletion()` (line 313) checks only the chosen path itself | accepted |
| The folder is given by its short 8.3 name, so the paths inside are measured too short | 1 target, 0 rejected |

With no limit in the way, the same folder is refused as intended.

**Needed:**

- Refuse when the look ahead ends early or can't read a subfolder, and say that the folder can't be checked completely.
- Measure with the real, long name of the folder.
- Look again right before the delete.
- One test for each row, with a counting trash backend.

### 2. Rename isn't refused in the app

`tooLongForCommands()` is checked only in the plan (`src/app/mutation_service.cpp:88`). The dialog renames through `renamePath()` (`ui/RenameFlow.qml:136`), which has no such check:

- A file at 286 characters is renamed. The handoff says that rename refuses it.
- `validateTargetName()` accepts it as well, so the dialog shows no reason. The new translated text never appears when a single file is renamed.
- A rename can also create a path of 260 characters or more (285 in the probe). Rename and delete are then meant to refuse it.

**Needed:** the refusal in `renamePath()` itself, for the old path and the new one; the same answer from the live check of the name; and tests that call `renamePath()` and the dialog.

## Should fix

### 3. Copying out of a folder with a dot at the end fails on a network share

From a share, a file in `trip.` isn't copied: "Unreadable: it couldn't be checked." Nothing is written, and with a neighbour `trip` nothing wrong is copied ("Changed"). A folder with a space at the end works, and so does a path of 300 characters. `winPath()` (`copy_move_service.cpp:184`) uses `QFileInfo::absoluteFilePath()`, and Qt makes `trip/a.png` of `trip./a.png` on a share, but not on a drive. The place where such names are most likely is a share. Use the packet's own path rule there, and add a test row or name the limit in the handoff.

### 4. Tests that don't notice when a rule is removed

32 single changes to the code, each run with `long_paths_tests` and `distinct_names_tests`. 17 were caught. These 14 weren't:

| Place | Change that goes unnoticed |
|---|---|
| `copy_move_service.cpp`, `openPlanned()` | The volume and file number aren't compared. A file of the same size and time, put there after the confirmation, is then copied: a probe shows it, and shows that the reviewed code refuses it. **The most important row** |
| `copy_move_service.cpp`, `openPlanned()` | The state read at the start isn't compared with the opened file |
| `copy_move_service.cpp`, folder branch | `!proven` removed |
| `copy_move_service.cpp`, plan | Folders, links and files without a file number are no longer refused; a name of the item itself with a dot or space is no longer refused (two changes) |
| `navigation.cpp` | The long form is kept for long paths too. The test's `shown()` removes the prefix before it compares; compare `.native()` |
| `folder_tree_model.cpp` | The plain path is used instead of the long form |
| `viewer_controller.cpp` | The same in restoring the window and in going to a stored place (two changes) |
| `asset_group.cpp` | The narrow probe is used instead of the wide one in the companion lookup |
| `selection_export.cpp`, `selection_export_service.cpp` | The same in two places, and the plain path instead of the long form in the check that the destination is no chosen photo |
| `numbered_name.cpp` | The plain path instead of the long form. `copy_move` may cover it; it didn't run here |

One more, the shortcut in `collectStats`, changes nothing a user could see and needs no test. The other suites didn't run against these changes, so one of them may cover a row; the handoff should then name it.

### 5. No UI test for the new reasons

`DeleteFlow.rejectionText()` has a new second argument and `TransferFlow` a new reason. Nothing checks the text that the dialogs show. By eye it is right: see below.

## Minor

- **A photo with a companion.** With the photo at 257 characters and its sidecar at 261, delete accepts the photo and refuses the sidecar, and move leaves the sidecar behind. Each refusal is reported. Refusing the whole group would keep it together.
- **Wrong reason for a locked file.** Copying a file that another program holds open out of such a folder says "Changed: it isn't the file you confirmed." In an ordinary folder it says "Cannot open source file."
- **Refused move.** For a dot or space folder, the text doesn't mention that copying the file works. The text for a long path does.
- **Handoff.** "Rename … refuse[s] 260 characters or more" isn't true yet (finding 2). "Paste stays refused in dot and space folders" is true only without a confirmation. From reading, paste in the app goes through the confirmed plan, which allows it.

## What was checked and is right

- **Copy out beside a neighbour:** photo, raw file and both sidecars come from the right folder, also when the neighbour's folder has the photo's name.
- **Interruptions:** after a cancel, a read error or a write error half way, nothing is left in the target and the source is intact. A name taken in the target just before is kept. A changed or swapped source is refused. Without a confirmed plan the copy is refused.
- **Own name with a dot or space, whole folders, move, and copying into such a folder:** refused.
- **Watcher:** a new file is noticed at every folder length tried (239, 240, 246 to 249, 255 to 261).
- **Spellings:** plain, native, `\\?\`, `\.\`, `\..\` and a lower-case drive letter open the same photo with the same path, also with emoji and accents.
- **Dialogs:** at 540 × 360, also with 200 % text, and at 1180 × 780, the three new reasons wrap inside the dialog, and what doesn't fit can be scrolled to. Seen in pictures drawn off screen.
- **Thumbnail server:** answers for a path of 32,088 characters.
- **Cost:** the new file stamp takes 70 to 93 µs per file, `QFileInfo` 58 to 93 µs. The check per folder entry takes 3 to 6 ns.
- **Windows long path setting:** no program built here declares `longPathAware`, so the setting has no effect on them. It was on, and wasn't changed.
- **`processError`:** ordinary retries behave as before.

## Merging

| Branch | Result of a trial merge |
|---|---|
| `main` | clean |
| `claude/a2-background` (`cc969991`) | clean |
| `claude/b2-slim-b2` (`25ace073`) | Clean as text, but the journal uses the narrow `snapshotTarget`. Files at 260 characters or more are recorded without an identity and may look absent after a crash. It also refuses sources in dot and space folders, which ends the batch. The handoff names only the second point |
| `claude/dialog-frame` (`c9e26812`) | Conflict in `ui/DeleteFlow.qml`. Keep the second argument of `rejectionText()` |

## What ran

Windows 11, MSVC 2022, Qt 6.8.3, own build. `path_writes_tests`, the three UI suites and the probes ran on a build that also contained the reviewer's switchable changes, all switched off.

```
long_paths_tests              Totals: 45 passed, 0 failed, 0 skipped, 0 blacklisted
distinct_names_tests          Totals: 68 passed, 0 failed, 1 skipped, 0 blacklisted   (the row for other systems)
path_writes_tests             Totals: 29 passed, 0 failed, 0 skipped, 0 blacklisted, 180ms
asset_group_ui_tests          Totals: 70 passed, 0 failed, 0 skipped, 0 blacklisted, 216156ms
translation_coverage_ui_tests Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 43580ms
command_handlers_ui_tests     Totals: 35 passed, 0 failed, 0 skipped, 0 blacklisted, 177081ms
```

The reviewer's own probes aren't committed. Two of them against a removed rule:

```
file number not compared: FAIL!  : Probe::swappedInBetween() '!pathtest::exists(to + "/swap.png")' returned FALSE. ()
long form kept:           FAIL!  : Probe::spellings() 'n.snapshot().files[0].native() == native(photo).native()' returned FALSE. ()
```

## Not verified

- Linux and the hosted Windows job: every commit has `[skip ci]`.
- The full suite, `folder_grid` and `fs_watch_budget`.
- The real Recycle Bin. Every delete here went to a counting stand-in.
- A share on another machine. The share was one of the same PC.
- A PC whose long path setting is off, and OneDrive folders.
