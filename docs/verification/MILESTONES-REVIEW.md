# MILESTONES review (PR 47)

**Verdict: APPROVED.** No blocking findings.

- Reviewed: `git diff origin/main...089d8d8e55bac3bd0042a50e6670d075a6b13076`, base `abf09e97fcd4c36e165b79c866474310cc86c216`, December 22, 2026.
- Reviewer: a fresh session that wrote none of it. Tests were read, not run again.

## Evidence base

`git diff --name-only f996a2d origin/main` lists nothing outside `docs/`, so the gate files are for the code on `main`. `ctest-windows.txt` ends with 0 failed of 63, `ctest-docker.txt` with 0 failed of 62. The counts in the records, the handoff and the PR agree: M2.1 0/0/2, M3 4 verified, 41 partial, 13 unverified.

## Rows sampled (24)

"Verified", all four:

| ID | Checked | Result |
| --- | --- | --- |
| IN-05 | The four test bodies and their PASS lines: timeout, Escape, focus loss, dialog, prefix conflict; the hold ends on release, focus loss, pointer cancel and image change, with exact restore | Fair |
| NAV-01 | `traversal`, `generatedOracle`, `generatedTreeReverseOracle`: independent expected order, forward and exact reverse. Comparator rules are stated in the test and `navigation.hpp` | Fair |
| NAV-02 | The matrix in `fileSorting`: four sorts, two directions, three boundary modes | Fair |
| VIEW-01 | `fitModes`, `portraitAndResize`, `rotationAndInverseMapping` | Fair, see note 1 |

"Unverified" and "partial":

| ID | Checked | Result |
| --- | --- | --- |
| UX-03 (M2.1) | No test sends arrow keys to the tree and checks the row | Fair |
| UX-12 | The restore test adds earlier files and never changes the sort | Fair |
| UX-03 (M3) | No UI test opens a favorite | Fair |
| NAV-03 | Stop and loop are tested with two files only | Fair |
| NAV-04 | Traversal keeps no list of skipped folders; the permission test is Linux only and passes either way | Fair |
| NAV-07 | The two "cancellation" tests assert nothing about discarded work | Fair |
| IN-04 | No palette test checks the reason of a disabled command | Fair, see note 2 |
| UX-05 | `imagePointAt` is not used in `ui/`; no "scanning" text | Fair |
| UX-06 | One shared timer, `hideHud`, in `ui/Main.qml` | Fair |
| UX-07 | `cycleBackground` has fixed colors; no test of the checker | Fair |
| UX-13 | `addressEditingClipboardAndEscape` uses short local paths | Fair |
| UX-18 | `TOPBAR-THEME-01.md:87` says that the captures were not repeated | Fair |
| VIEW-03 | `beginLoupe` takes a position only; the test expects zoom 1 | Fair |
| VIEW-05 | No Lanczos, bicubic or Mitchell in `src` or `ui` | Fair |
| META-04 | The 50 ms target is in `docs/BUILD-PLAN.md:406` | Fair |
| COLOR-01 | The native GPU patch test is a SKIP in the gate file | Fair |
| FMT-01 | The PNG test is one RGBA file; no CMYK or gray fixture | Fair |
| FMT-02 | `testBmpDecode` uses `QImageReader` directly | Fair |
| FMT-03 | WebP and APNG appear only as file names | Fair |
| UX-16 | The wrong right-click target is PR 48, still open | Fair |

## Script

The 9 self-tests pass. `--through M3` and `--through M2.1` print nothing (exit 0); without `--through` it prints 37 lines. Attempts to fool it, on copies:

| Change | Printed |
| --- | --- |
| VIEW-01 line removed | `VIEW-01: no status line` |
| VIEW-01 line twice | `VIEW-01: more than one status line` |
| `canvas_test.cpp` for `canvas_tests.cpp` | `evidence path does not exist`, once for each of the three rows |
| Bold ID, indented line, `Verified`, path with `:14` | Reported |
| **VIEW-01 twice in `REQUIREMENTS.md`, the second one 1.x, and its status line removed** | **Nothing** |
| **Status line inside an HTML comment** | **Nothing** |
| **Phase `M2.1-M4` or `M3 to M5`** | **Nothing: read as M2.1 only, and as M3 and 1.0** |
| **Requirement row that is indented or has an ID such as `UX-19a`** | **Nothing** |

`REQUIREMENTS.md` has none of the last four today: 96 rows, the number it states itself.

## Non-blocking

1. **VIEW-01.** Fill, width and height are tested with a landscape image only; the portrait and rotated cases use shrink. Under the record's strict rule this is the weakest "verified". One portrait case for each mode would settle it.
2. **IN-04.** `tests/monitor_customization_ui_tests.cpp:165` does check that `commandBlockedReason` is not empty for one locked command. The missing part is the palette showing it.
3. **`scripts/ci/milestone_check.py:62`** (`due[name] = ...`): report an ID that appears twice in `REQUIREMENTS.md`. Today the last one wins, so a repeated row can hide a due requirement.
4. **`scripts/ci/milestone_check.py`, `due_in`:** report a range it reads only in part (`M2.1-M4`, `M3 to M5`), instead of dropping a milestone.
5. Fix 3 and 4 before the M4 record. The self-test also does not run in CI yet; the handoff gives the line to add.

## Disclosure

The rows that name SAFETY-02 say only "in review (PR 36)". That is less than the queue on `main` already says.

## Unverified

The other 36 rows were not opened. Hosted CI had no result for this head at the time of the review. `pr_guard.py` run locally: `code=True, 0 error(s)`.
