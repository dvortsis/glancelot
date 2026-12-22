# Milestone M2.1: folder tree and window resume

Written December 22, 2026. The M3 parts of the same requirements are in [MILESTONE-M3.md](MILESTONE-M3.md).

**Result:** 0 verified, 0 partial, 2 unverified. Both features are built and well tested. Each lacks one check that its requirement names.

**Status rule.**

- **verified**: the evidence shows every clause of the requirement that belongs to this milestone, on merged code. The test bodies were read, not only their names.
- **unverified**: the behaviour is in the code as far as reading shows, but a check that the requirement names has not been run. The missing check is named.
- **partial**: part of the behaviour is not built or not merged. The missing part and its queue row are named. "No row" means that nothing in `docs/WORK-QUEUE.yaml` covers it.

In doubt, a row is unverified or partial. A skipped test is not evidence.

**Evidence base.** The gate on `f996a2d` (PR 40, merged as `98a32a5` on December 22, 2026): Windows 63 of 63 tests, Docker 62 of 62. `main` has had only documents since. The record is `docs/verification/INTEGRATE-2/README.md`. Suites without a file under `windows-results/` are shown by their line in `ctest-windows.txt` and `ctest-docker.txt`; the functions named for `tests/navigation_tests.cpp` run inside that one test. No physical check by the user is recorded yet.

## Requirements

| ID | Clause | Status | Evidence, and what is missing |
| --- | --- | --- | --- |
| UX-03 | Core folder tree | unverified | `tests/folder_tree_tests.cpp` with `docs/verification/INTEGRATE-2/windows-results/folder_tree-results.txt` shows lazy one-level listing, cancellation, reveal of the current folder only, no eager scan, and that visibility, pin and shortcut persist. `treeRowClickEnterAndChevron` in `tests/grid_ui_tests.cpp` with `docs/verification/INTEGRATE-2/windows-results/folder_grid-results.txt` shows click, Enter and the chevron. `docs/verification/TREE-01.md` records the theme and narrow-width review. **Missing check:** no committed test moves through the tree with Up, Down, Left and Right; that report covers those keys by reading and with a harness. No row |
| UX-12 | Last folder and image per window slot | unverified | `tests/window_slot_tests.cpp` with `docs/verification/INTEGRATE-2/windows-results/window_slots-results.txt` shows stable slots, reverse close order, simultaneous launches, restore, missing image and folder, an unreadable folder (Windows), explicit open first, a killed writer, and that other settings survive. `docs/verification/WINDOW-SESSIONS.md` records two real processes across a full restart. **Missing check:** no test changes the sort between closing and restoring. `restoreOpensSavedImageOrFirstImageOfSavedFolder` only adds files that sort earlier. No row |

## Check

`python scripts/ci/milestone_check.py --through M2.1` printed nothing (exit code 0) on December 22, 2026.
