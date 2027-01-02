# SETTINGS-LIMIT handoff: how deep a settings file may be nested

| | |
| --- | --- |
| Branch | `claude/settings-limit`, draft PR with base `lead/integrate-27` |
| Base | `64738daf` of `lead/integrate-27` |
| Status | Not yet compiled. One Linux run and one run with faults are queued; the lead adds their results. A Windows plan is ready |

A settings file whose lists and objects are nested more than 32 levels deep is no longer used. The deepest that the app writes has 10: a saved workspace (`monitorCustomization`, slots, a slot, presets, a preset, snapshot, dock, panes, a pane, and the outermost object). The test makes one and counts.

## What a person notices

| Where | What happens with such a file |
| --- | --- |
| Import | Nothing is imported. The status says "Import file is nested too deeply to be used.", in the place where a file that is too large is refused |
| The app's own `settings.json` | As with one of a newer version: "Settings are invalid or from a newer version; defaults are active. Start Glancelot with --reset-settings to set a damaged file aside." No byte in the folder changes |
| The last good copy | Isn't put in the place of a damaged file |
| A backup | Is still made, byte for byte. It isn't offered for a restore |

## How it works

- `src/app/settings_nesting.hpp` counts the levels in the text and ignores brackets inside strings. It runs after the JSON reader and after the check of the version, so a damaged file and one of a newer version are treated as before.
- `fileText()` there makes the text that is written. It looks at the short form first, and refuses what is too large or too deep before it makes the indented text. So the app never writes a file that it would refuse at its next start. The writer and the preview of a restore both use it.
- The other places that write indented text (the export, unreadable presets, the display settings) get their contents through these readers.

## Files against the grant

Granted: `src/app/settings_file.cpp`, new tests with their cmake file, one line in `CMakeLists.txt`.

| Also changed | Why |
| --- | --- |
| `src/app/settings_nesting.hpp` (new) | One rule for the three files that read or write settings. Only a header, so no list of sources changes |
| `src/app/settings_recovery.cpp`, `src/app/settings_restore.cpp` | Checkpoints and restores read and write the same file |
| `docs/RELEASING.md` | One line in the rules for files that a later version reads |

## Tests

`settings_nesting` (new): counting, an import, as many levels as allowed, the app's own file, one look at it instead of eight, the last good copy, a newer version's file, a backup, writing, and the deepest settings of the app. The cases with a file also have a limit for time and for memory. Memory is measured on Linux and Windows.

**Results:** none yet. Nothing was built or run when this was written. Must be green: `settings_nesting`, `portable_settings`, `ui_settings`, `unreadable_presets`, `recovery`, `recovery_startup`, `recovery_controller`, `recovery_process`, `tabs_recovery`, `persisted_format`, `monitor_customization`, `layout_presets_ui`, `pane_layout`, `favorites`, `window_slots`, `path_writes`.

**Fail-before:** a patch builds the faults in, one for each environment value. `sl_control` must be green and each `sl_fault_*` red:

| Fault | What is taken back | Test |
| --- | --- | --- |
| a1, a2 | The check of the app's own file and of its last good copy | `theOwnFileStaysAsItIs`, `theLastGoodCopyIsNotUsed` |
| f | Such a file counts as one that can't be read now, and is read eight times | `theOwnFileIsReadOnce` |
| b1, b2 | The check in the recovery's reader | `theOwnFileStaysAsItIs`, `aBackupIsNotRestored` |
| c | The check of an import | `anImportIsRefused` |
| d | The writer's check of the short form | `whatCouldNotBeReadAgainIsNotWritten`, the rows "one level too many" and "many levels" |
| e | Strings are left out of the count | `theyAreCounted` |

## Decisions taken

1. **32 levels:** three times what the app needs. A restore's comparison stops at 64 already, so this is the lower one.
2. **The app's own file counts as unsupported, for the settings and for the recovery alike.** A damaged file is replaced by the last good copy at the next change; this one stays as it is. It counted as unreadable first. The review ([SETTINGS-LIMIT-REVIEW.md](https://github.com/dvortsis/glancelot/blob/claude/review-small-jan3/docs/verification/SETTINGS-LIMIT-REVIEW.md)) pointed out that this is for a file that can't be opened for a moment: each place that reads settings looked eight times, with pauses, and the message didn't name `--reset-settings`.
3. **The sentence of the import isn't translated,** like the others for a file that can't be used at all.

## Unverified

- Everything until the runs are in.
- The branch for F4 (`claude/f4-soak`) has inputs for the settings that aren't in this base. They were not used.

No open questions.
