# Integration batch 12 review: PR 102

**Verdict: APPROVED** at `e5c60f213a6ee0cefc691cb01a9a28117e44a696`. Nothing blocks. One test needs a short temporary folder (N-1), which matters for the gate.

- **Reviewer:** a fresh-context local Opus subagent. I wrote none of the code. I reviewed PR 96 before, and this batch at `b9f4ad79`.
- **Scope:** the merges and the batch's own changes: `a3df49fc..b9f4ad79`, then `b9f4ad79..e5c60f21`. Each PR's content has its own review, listed below.
- **Environment:** Windows 11, MSVC 2022, Qt 6.8.3, Ninja, Release, offscreen, in a build slot.

## What is in the batch

Each head below is an ancestor of the reviewed head, and each has `fresh-review` on it.

| PR | Head | Review |
| --- | --- | --- |
| 93 FMT-ICO | `793541a5` | `FMT-ICO-REVIEW-R2.md` |
| 94 COMMAND-LIST-ENTER | `687e6a6c` | `COMMAND-LIST-ENTER-REVIEW.md` |
| 95 CHEATSHEET-LABELS | `725de430` | `CHEATSHEET-LABELS-REVIEW.md` |
| 96 DIAG-OPEN-FOLDER | `04d55d9b` | `DIAG-OPEN-FOLDER-REVIEW.md` |
| 97 BUILD-HARDENING | `fb8945bf` | `BUILD-HARDENING-REVIEW.md` |
| 78 TAB-FILE-NAME | `065925c4` | `TAB-FILE-NAME-REVIEW-R2.md`, round 3 |

## Notes (not blocking)

- **N-1: `tab_file_name_ui` fails when the temporary folder has a long path.** `unusualNamesShowAsWritten` creates a photo with a name of about 110 characters, several folders deep. My first run used a temporary folder whose path has 109 characters, and the case failed every time, also when repeated alone. With 82 characters the photo's path has 268 characters and doesn't open. With 56 it has 242 and the test passes. So `TEMP` must stay below about 74 characters. The usual `AppData\Local\Temp` is short enough; a deep scratch folder isn't. Fix: a shorter name in the test.
- **N-2: a photo whose path is over 260 characters doesn't open on Windows.** This is what N-1 runs into. The message is "Glancelot can't reach this file", although the file is there. From reading, the decoder opens the path without the prefix for long paths that the copy and journal code uses (`src/worker/main.cpp`, line 42). The batch doesn't change that code. It deserves its own task.
- **N-3: there is no icon plugin of our own to protect.** Icons are read by Qt's own plugin, which ships as Qt built it, like Qt's other plugins. Our icon code is a header compiled into the decoder, and that is protected.

## What I checked

| Question | Result |
| --- | --- |
| Conflict resolutions | I redid every merge and compared. By hand: neighbouring include lines in `CMakeLists.txt`, the footer and Help card of `ui/ShortcutCheatSheet.qml`, `doneButton` in one test and 39 rows in another. All right. The merges of PR 97 and PR 78 have no difference from the automatic result |
| Lost or doubled | I compared the lines that each PR adds and removes with the head. Nothing of PRs 94, 97 and 78 is missing. In PRs 95 and 96 only the lines replaced by hand differ. PR 93 lacks a few lines about format names because it was built on an earlier commit of OPEN-FILTER-STRINGS, and `main` has their later version |
| `ui/Main.qml`, top bar | No other PR of the batch changes this file, and PR 78 already holds `main` at `a3df49fc`. The file is identical to the one reviewed in round 3 |
| CMake | No include is doubled. `glancelot_harden` runs after everything that adds sources or libraries to the shipped targets, the TIFF plugin included |
| Protections reach the new sources | In this build's compile commands, every C and C++ file of the app, the decoder, the TIFF plugin and our five libraries in them has `/GS` and `/guard:cf`. That includes `diagnostics_folder.cpp`, the decoder with the icon code, `navigation.cpp`, `command_registry.cpp` and `diagnostics.cpp` |
| `NO_QTEST` | The build has 98 tests, no name twice. Those without a QTest result file are exactly the 15 names in the list, `docker_start`, `build_hardening` and `build_hardening_tool` among them |
| Line in `docs/DIAGNOSTICS.md` | True. The review of PR 97 measured it: the program ends with `0xC0000409` and the crash handler isn't called. I didn't repeat that. The line stands under "Windows", and only release builds have the protection |
| Translations | The new texts of PRs 78, 94 and 96 are all there, and the coverage test passes with PR 78's plural forms |
| 540x360, 200 % text | At `b9f4ad79`, in a plain test window: Help card, footer and the folder message are complete and inside the sheet. The sheet hasn't changed since |

## Runs

At `e5c60f21`:

```
shortcuts_help ...........   Passed    6.36 sec
format ...................   Passed   16.03 sec
translation_coverage_ui ..   Passed   32.87 sec
diagnostics_folder_ui ....   Passed   45.35 sec
tab_file_name_ui .........***Failed  100.24 sec   (long temporary folder, N-1)
format_fixtures ..........   Passed   21.84 sec
format_gaps ..............   Passed    2.07 sec
build_hardening ..........   Passed    1.01 sec
build_hardening_tool .....   Passed   15.91 sec
```

The failed run: `Totals: 16 passed, 1 failed, 0 skipped, 0 blacklisted, 100111ms`. The failing case alone, with a temporary folder of 56 characters and one added log line in a test helper (not committed):

```
Totals: 3 passed, 0 failed, 0 skipped, 0 blacklisted, 6063ms
```

I did not get a complete green run of `tab_file_name_ui` in one piece, because no build slot was free for the repeat. The other 16 passed in the first run, and the gate runs all of them on this head.

`python -m unittest discover -s scripts/ci -p "test_*.py"`: `Ran 125 tests`, `OK (skipped=28)`.

At `b9f4ad79`, `command_list_ui` and `command_routing` passed as well. I did not repeat them at the final head.

## Not verified

- The full suite, the gate, Linux and Docker. The hosted `linux-viewer` job passed on this head; the Windows `viewer` job was still running when I wrote this.
- A real screen, a real file manager and a real screen reader.
