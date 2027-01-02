# F5B and F7 handoff: the checks that only a person can do

| | |
| --- | --- |
| Branch | `claude/f5b-runbooks`, draft PR 208 |
| Base | `4a725da367c93af14c92f0afdc03f6c8c6a788e9`, on `lead/integrate-27` |
| Code | `27391b20` |
| Kind | Documents only. No program code, no script, no strings |
| Since then | Changed on `lead/integrate-28` after the review, see [the next section](#after-the-review). Where the rest of this file says something else, that section counts |

## After the review

| List | Before | Now |
| --- | --- | --- |
| A, with all the hardware | 178 minutes | 137 |
| A, without a second monitor, a colour profile, a screen reader and OneDrive | 123 | 91 |
| B | 208 | 234 |
| C | 120 | 115 |

The review reckons 116 and 83 from the old estimates. A5, A6, A7 and A10 were too short in them, so they got more: 25, 15, 18 and 12 minutes. Nobody has timed any of it.

- **What left the user's list** is in `BY-AGENT.md` under "Proven by tests", each with its program and test, or in list B (B3, B9, B10, B11, B12 and the new B13). The user's part of the final try-out is five tasks.
- **Photos and speed** is one sitting: two runs at the highest rate and one at 60 Hz. The rings are looked at in the first of them.
- **The remote desktop session** (`monitor-colours.md` 7, `graphics-driver.md` 7) and another profile (`monitor-colours.md` 4) are in list B. If the test machine can't do them, they are "not done".
- **One block** makes all test files. Only the command `Test-Speed` has its own, because it lives in one PowerShell window.
- **Preparing:** the copy of the settings comes before the install, and the user's own install steps are in the README. The clean-up keeps both settings folders.
- **Numbers of checks stay,** so some are missing, because other documents name them. `frame-pacing.md` is the exception (the highest rate comes first now), and `ONEDRIVE.md` counts anew.
- **List A goes to the user** only with pull requests 193 (200% text) and 210 (keyboard pan) in the release candidate.
- **The screen reader** stays with the user for check 1: NVDA on the test machine would be a download.
- **Unverified:** everything that needs a run. The PowerShell blocks were checked for syntax and not run. That Edge shows the colours of the main monitor right is from general knowledge.

## What is there

`docs/runbooks/README.md` sorts every check into three lists. The times are estimates for a person; nobody has timed any of it.

| List | Who | Time |
| --- | --- | --- |
| A | The user, before 1.0 | 173 minutes with all the hardware; about 123 without a second monitor, a colour profile, a screen reader and OneDrive |
| B | An agent on the Windows test machine's desktop, `docs/runbooks/BY-AGENT.md` | 208 minutes by a person's estimate; the agent's time is unknown |
| C | Good to have | 120 minutes |

Before this round the user had 392 minutes of "must". Each runbook has a line under each heading that says its list.

New: `BY-AGENT.md`, `frame-pacing.md`, `graphics-driver.md`, `opening-from-explorer.md`, `F7-UX-RETEST.md`. `monitor-colours.md` is linked and **not** here: it comes with PR 203.

## Cut, because an automated test proves it

These tests were read, not run.

| Cut | Test |
| --- | --- |
| `decoding.md` broken files: empty, renamed text, cut short, too large, then the next good photo | `failed_open_ui_tests` `stepOntoABadFile`, `aJpegCutInItsPixelsNeverShowsThePreviousPhoto` |
| `decoding.md` go fast | `keys_ui_tests` `repeatsMakeNoQueue`, `noPhotoIsPassedUnseen`; `failed_open_ui_tests` `aLateFailureNeverReplacesANewerPhoto` |
| `keyboards.md` tags and the marks filter | `mark_filter_ui_tests` `aTagWritesNoFile`, `theGridShowsWhatTheFilterSays`, `nextGoesOnFromThePhotoThatWasMarked`, `rejectedPhotosGoThroughTheConfirmation` |
| `trackpad.md` mouse wheel | `input_ui_tests` `wheelMatrixAndHighResolutionDeltas` (wheel events that the test makes) |

A photo replaced while it's open moved to list B (`BY-AGENT.md` B3): the tests write the file in place, which is not what Explorer does.

Not cut although tests exist: Recycle Bin, clipboard, high contrast, layouts. Their tests use stand-ins or don't run on a real desktop, so they went to list B.

## Lead's points: where each is now

| Point | File and check | List |
| --- | --- | --- |
| AltGr, input method, Alt+Tab, Z on Russian, held keys | `keyboards.md` 1 to 6 | B |
| Picture quality and speed on a real card | `photo-quality.md` 1 to 3; `frame-pacing.md` | A |
| Trackpad | `trackpad.md` | C |
| Real clipboard, two windows | `windows-integration.md` 5, 6, 10 | B |
| Sign-out with open marks; with a slow drive | `windows-integration.md` 9; `storage.md` 7 step 4 | B; C |
| A drive pulled while marks are written | `storage.md` 6 | A |
| FAT32 and exFAT | `storage.md` 5, on a virtual disk | B |
| Graphics message with a screen reader at 200% | `graphics-driver.md` 4 | C |
| Driver restart, sleep, lock; driver off, dock, remote desktop, HDR | `graphics-driver.md` 1 to 3; 5 to 8 | A; C |
| Map in a browser | `windows-integration.md` 11 | C |
| Opening from Explorer (B8A) | `opening-from-explorer.md` | B |
| Screen reader on the incomplete-photo notice | `screen-reader.md` 7 | A |
| OneDrive; install (F6) | `ONEDRIVE.md`; `INSTALL.md` | A; B |

## Matrix script

The lead's decision: it belongs to PERF-QUAL, and F5B's acceptance loses it. `tools/perf` has none of the matrix switches of `docs/PERFORMANCE-STRATEGY.md`.

## Text that the base doesn't have

Each affected step says what to write if the build lacks it.

| What | Branch and head | Where |
| --- | --- | --- |
| 200% text | `claude/text` (PR 193) | `text-size.md`, `F7-UX-RETEST.md`, `graphics-driver.md` 4, `screen-reader.md` 6 |
| "Show on map" | `claude/f3-gps-handoff` (PR 24) | `windows-integration.md` 11 |
| "Pan left" and Shift+arrow | `claude/keyboard-pan` `188a3d96` (no handoff yet when read) | `F7-UX-RETEST.md` I3 |
| `monitor-colours.md` | `claude/d4-monitor-colour` (PR 203) | links in `README.md`, `graphics-driver.md`, `second-monitor.md` |

## Joins

- PR 203 changes the table of `README.md`, its "What comes later" and the "Later" line of `second-monitor.md`. Take this branch's text, and put the list line of `monitor-colours.md` (A) under its headings. Until 203 lands, the links to it are dead.
- Commit `6cb52c2b` is labelled F7 but also took the F5B files; `8df0955a` takes them out and `8522e735` brings them back.

## Tests

None. No assertion is new, so there is no fail-before run. Nothing was built or run. The PowerShell blocks (`README.md`, `photo-quality.md`, `F7-UX-RETEST.md`, `BY-AGENT.md`) were read, not run or parsed.

## Unverified

Every expected result comes from reading the code and handoffs. Above all: whether Ctrl+Windows+Shift+B makes the app lose its device; whether the virtual-disk block of `BY-AGENT.md` B10 runs as written; whether the test machine has a clean Windows for B1, an elevated shell for B10 and the administrator window, and a way to send keys by scan code for B6; Explorer's menus on Windows 11; `keyboards.md` 6 step 2 with the keyboard pan joined (pressing Shift while Right is held sends no new Right press, so nothing should pan).

## Decisions taken

- List A is what can lose photos in a way only real hardware shows, or needs a card, monitor, drive, ear or the user's own account. The trackpad and the graphics message are C: they lose nothing.
- FAT32 and exFAT moved to a virtual disk: the same Windows file system driver, and the user formats nothing.
- F7: the user does ten tasks (cull, move, restore, crash); an agent does all of them.
- UI skills weren't read: no UI was designed or changed.

## Open questions for the lead

1. F6's acceptance says `INSTALL.md` is run **by the user** on a clean Windows 11 VM. It is in list B here. If it stays with the user, list A is 193 minutes: over 3 hours.
2. F5B's and F7's rows say "after the user's run". List B's results need to count there.

## Grant check

`git diff --name-only 4a725da3..27391b20`: files under `docs/runbooks/`, `docs/E6-HIGH-CONTRAST-RUNBOOK.md` (two list lines; outside the rows' `docs/runbooks/`, because the checklist links it) and this handoff.
