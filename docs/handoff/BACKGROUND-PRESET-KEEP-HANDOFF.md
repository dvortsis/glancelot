# BACKGROUND-PRESET-KEEP handoff

- **Branch:** `claude/background-preset-keep`, PR [#150](https://github.com/dvortsis/glancelot/pull/150). The tip is the head of the PR.
- **Base:** `main` at `f4e12ffd` (batch 18 and its evidence).
- **State:** the code is written and read twice. Nothing is built yet: the Linux runs are queued, and their output goes into "Test output" below.

## Cause

The backdrop was a value of the canvas alone. The command (B) changed `ImageCanvas`, `ui/Main.qml` set dark gray at every start, and nothing wrote or read a setting. "Reset viewing settings" already removed a key `backdrop` from `settings.json` that nobody wrote.

## What the change does

- `settings.json` keeps the choice as `backdrop`: `#191919`, `#000000`, `#808080`, `#ffffff` or `checker`. The format stays schema 1. A file without the key, or with anything else in it, gives dark gray. Older versions leave the key alone.
- It is one choice for the app, like the theme and the mouse wheel. Every tab shows it. The last one picked is what the next window starts with. A window that is already open keeps its own, until a reset or an import there reads the settings again. Resetting only the shortcuts in window A therefore also shows the backdrop that window B picked. The other settings do the same.
- "Reset viewing settings", "Reset all" and an import show at once. A choice that wasn't written yet doesn't come back after them.
- Restoring the "Viewing" part of a saved copy takes the backdrop along; a copy with a broken value is refused, as for the other settings.
- The settings page marks the "Canvas backdrop" row when it isn't the default, as it does for the other rows.

## Decisions taken

- **The file follows a quarter of a second after the last step,** because a person steps through several backdrops in a row and each write goes to the disk from the interface thread. Closing writes a choice that still waits, and drops an earlier one that waited for the file, so the last one wins.
- **The checkerboard comes back with white around the photo,** as when one steps to it. Only the colour is not enough to restore it.
- **Any `#rrggbb` is accepted,** so the custom colour planned for 1.1 needs no new format. The command goes on from such a colour with dark gray.
- **A small class of its own (`src/app/canvas_backdrop.hpp`)** instead of a property of the viewer: the viewer's header is a shared contract, and another packet changes it now. The alternative is a `viewer.backdrop` property; moving it there later changes one line in `ui/Main.qml`.
- **A failed write is logged, and made up for later.** The choice still holds in the window and counts as not saved until a write succeeds: the next choice writes again, and so does closing. The status line belongs to the viewer, and a message about a colour would cover the photo's own.
- **`background: "#191919"` stays in `ui/Main.qml`,** although it no longer decides anything. PR 141 inserts a line directly below it, so removing it now would conflict.
- **The settings policy's revision changes,** because the list of known settings does. A restore that was previewed by an older version has to be previewed again.

## Grant check

The row grants "agreed with the lead at the start". Changed files:

| File | Why |
| --- | --- |
| `src/app/canvas_backdrop.hpp`, `src/app/canvas_backdrop_value.hpp` | new: keeps the choice; says which values are valid |
| `src/app/viewer_context.hpp` | hands it to the window |
| `src/render/image_canvas.hpp`, `.cpp` | the backdrop as one value, and the signal that the person picked one |
| `ui/Main.qml` | one line, below `objectName: "canvas"` |
| `ui/SettingsDialog.qml` | one line: the mark on the row |
| `src/app/settings_policy.cpp` | the key belongs to "Viewing" |
| `tests/layout_presets_ui_tests.cpp`, `tests/translation_coverage_ui_tests.cpp` | they list the window's objects themselves, so they need the new one |
| `tests/backdrop_keep_ui_tests.cpp`, `cmake/BackdropKeepTests.cmake`, one line in `CMakeLists.txt` | new test |
| `docs/WORK-QUEUE.yaml` (own row), this file | |

No text changed, so `translations/glancelot_en_XA.ts` stays as it is.

## Failure cases covered

Values that are no colour (a number, a list, a name, a short or a wrong hex value); a window that closes before the choice was written; two windows; another window that holds the file; a write that fails while the window is open; a reset and an import while a choice waits.

## Test output

Queued, not run yet.

## Design skills

`application-interface-design` was read after the change, for a focused adjustment: one mark on an existing settings row. The mark is the dot of `SettingRow` that the other rows use, with its own name for a screen reader. No text, layout or colour is new, so the other skills don't apply.

## Not verified

- Nothing ran on Windows or on a real desktop. The colours are read from the canvas, not from the screen.
- A full disk while the backdrop is written.

## Open questions for the lead

None.
