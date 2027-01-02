# F5B and F7 handoff: the checks that only a person can do

| | |
| --- | --- |
| Branch | `claude/f5b-runbooks`, draft PR 208 |
| Base | `4a725da367c93af14c92f0afdc03f6c8c6a788e9`, the tip of `lead/integrate-27` |
| Code | `2784810c` |
| Kind | Documents only. No program code, no script, no strings |

## What is there

- `docs/runbooks/README.md`: one checklist for the release candidate. Must be done before 1.0: 392 minutes of estimates (about 6½ hours) with all the hardware, about 337 without a virtual machine, a second monitor, a trackpad and OneDrive. Good to have: 95 minutes. Nobody has timed any of it.
- New: `frame-pacing.md`, `graphics-driver.md`, `opening-from-explorer.md`, `F7-UX-RETEST.md`.
- New checks in existing runbooks (see the table), and stale steps corrected: **1** is "Rate 1 star" now (`photo-quality.md`, `keyboards.md`), 200% text, the cut-short photo's line, the one Tab stop of the filmstrip. `Test-Speed` now points at the installed program.
- `monitor-colours.md` is linked and **not** here: it comes with PR 203.

## Where each collected point is

| Point | File and check |
| --- | --- |
| AltGr on German and Polish; an input method; Alt+Tab while recording; Z on a Russian layout | `keyboards.md` 1, 4, 5, 3 (were there) |
| A key held after Ctrl or Shift | `keyboards.md` 7 (new) and 3 |
| Picture quality and speed on a real card | `photo-quality.md`; `frame-pacing.md` |
| A real trackpad; a real clipboard | `trackpad.md`; `windows-integration.md` 5, 6, 10 |
| Two real windows | `windows-integration.md` 10; `graphics-driver.md` 2 (main, presentation, reference) |
| Sign-out with open marks, slow drive | `windows-integration.md` 9; `storage.md` 7 |
| A drive pulled while marks are written | `storage.md` 6 |
| FAT and exFAT: moves and a comparison | `storage.md` 5 |
| Graphics message with a screen reader and at 200% | `graphics-driver.md` 4 |
| Driver restart, driver off or installed, sleep, dock | `graphics-driver.md` 1 to 7 |
| Lock, remote desktop, HDR | `graphics-driver.md` 5, 8, 9; `monitor-colours.md` 5, 6 |
| The map in a real browser | `windows-integration.md` 11 |
| Opening from Explorer (B8A) | `opening-from-explorer.md` 1 to 7 hold the eight Windows steps of `B8A-HANDOFF.md`; 8 is the new-window setting |
| A screen reader on the incomplete-photo notice | `screen-reader.md` 7 |
| OneDrive, keyboards, install | `ONEDRIVE.md`, `keyboards.md`, `INSTALL.md` in the checklist |
| Colours on each monitor | link to `monitor-colours.md` |

## No matrix script

PERF-WINDOWS and PERF-LINUX are not a thin wrapper around `tools/perf`, so none was written.

- `docs/PERFORMANCE-STRATEGY.md` asks for D3D11 against D3D12, a DPI, adapter, packaging and profile matrix and ETW or presentation traces (Windows); Wayland, X11, drivers, limits, watcher stress and the package (Linux).
- `tools/perf` has none of these switches. `replay.py` takes runs, steps, cycles and `--require-render`. It starts in the folder of 1,000 entries with 64x48 tiles, and has no choice of photo size, folder size or drive.
- The fixture generator has to be compiled, so a wrapper would also build on the user's PC.

So F5B's acceptance "the matrix script runs on this PC and writes a summary under docs/verification/F5B/" is **not met**. It also predates the gate-machine decision of December 25. The lead has to amend the row or give the matrix a packet of its own. `frame-pacing.md` and `photo-quality.md` give real-card numbers from the app's `--perf-report` meanwhile.

## Text that the base doesn't have

Read from these heads; each affected step says what to write if the build lacks it.

| What | Branch and head | Where |
| --- | --- | --- |
| 200% text | `claude/text` `a99137bf` (PR 193) | `text-size.md`, `F7-UX-RETEST.md`, `graphics-driver.md` 4, `screen-reader.md` 6 |
| "Show on map", its question | `claude/f3-gps-handoff` `2a32bede` (PR 24) | `windows-integration.md` 11 |
| `monitor-colours.md` | `claude/d4-monitor-colour` `07124aa7` (PR 203) | links in `README.md`, `graphics-driver.md`, `second-monitor.md` |

## Joins

- PR 203 changes the table of `README.md`, its "What comes later" and the "Later" line of `second-monitor.md`. Both will conflict: take this branch's text. Until 203 lands, the three links to `monitor-colours.md` are dead.
- Commit `6cb52c2b` is labelled F7 but also took the F5B files: the commit hook refused the F5B subject, and the next command committed what was staged. Nothing was force-pushed. `8df0955a` takes the F5B files out again and `8522e735` brings them back, so each packet can still be taken out. The tree is the same as at `6cb52c2b`.

## Tests

None. No assertion is new, so there is no fail-before run. Nothing was built or run. The PowerShell block in `F7-UX-RETEST.md` and the changed `Test-Speed` block have **not** been run or parsed.

## Unverified

Every expected result comes from reading the code and handoffs. Above all: whether Ctrl+Windows+Shift+B makes the app lose its device at all; whether four restarts within a minute reach the message or first leave the photo out; the usual frame gap at 144 Hz; Explorer's menus on Windows 11; whether Explorer lets a folder be renamed while the app shows it; the pane after a rename on FAT.

## Found while writing

- **No key moves a zoomed photo in the main window.** Arrows step between photos, and no command pans the canvas (the presentation has pan commands). `F7-UX-RETEST.md` I3 asks for it and will probably fail. The lead rates it before the run.

## Decisions taken

- The release candidate's installer, not a build on the user's PC. It uses the real settings folder, so `README.md` now has the user copy that folder first and put it back at the end.
- A result box per check, not per step.
- "Must" is what can lose or change photos, stop the app from being used, or is named by a 1.0 row's acceptance.
- New checks went into the runbook whose set-up they share.
- UI skills weren't read: no UI was designed or changed.

## Open questions for the lead

1. Amend F5B's acceptance for the matrix script, or give it its own packet?
2. Does the missing keyboard pan get a row now?

## Grant check

`git diff --name-only 4a725da3..2784810c`: only files under `docs/runbooks/`, plus this handoff. The rows name `docs/runbooks/`.
