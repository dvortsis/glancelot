# MILESTONES handoff: M2.1 and M3

Docs and one CI script. Branch `lead/milestones`, base `abf09e9`. The tip is the head of its pull request. No build and no `ctest` run.

**Changed:** `docs/milestones/MILESTONE-M2.1.md`, `docs/milestones/MILESTONE-M3.md`, `scripts/ci/milestone_check.py`, `scripts/ci/test_milestone_check.py` (all new), this row in `docs/WORK-QUEUE.yaml`, this file. The lead granted `scripts/ci/` for this packet.

## Result

| Record | Verified | Partial | Unverified |
| --- | --- | --- | --- |
| M2.1 | 0 | 0 | 2 |
| M3, its own requirements | 1 | 35 | 7 |
| M3, earlier milestones (M0 to M2) | 3 | 6 | 6 |

## Requirements that no open queue row names

NAV-03, NAV-04, NAV-05, NAV-07, UX-07, UX-12 and COLOR-04 are open here, and no unfinished row lists them under `requirements`. For NAV-05, C2 must include tags that survive a folder crossing. VIEW-03 is listed only by CANVAS-UI, which does not cover its open part. Outside these records, UX-09, VIEW-02 and META-03 are not listed either; F3 (PR 24) covers META-03 in its text.

## Clauses with no queue row

Not built:

- IN-01: remapping mouse buttons and double-click; gesture input
- UX-01: a window sized to the image
- UX-02: filter controls in the top bar in photo view
- UX-05: pixel coordinates; the "scanning" state
- UX-06: separate edge triggers, a configurable delay, the corner rule
- UX-07: a custom background color; saving the choice
- VIEW-03: a loupe at 200 or 400 percent or a chosen value
- NAV-04: showing which locations were skipped

Built, but a named check is missing:

- M2.1: UX-03 (arrow keys in the tree), UX-12 (a sort change before a restore)
- M3: IN-02 (full screen), NAV-07 (discarding stale work, the final-three trigger), UX-03 (opening a favorite), UX-13 (long and UNC paths), UX-14 (display scaling), UX-18 (native captures on a current build), META-04 (reaction time)
- Earlier: IN-04 (reason for a disabled command), NAV-03 (a folder with one file), COLOR-02 (other profiles, an invalid profile), COLOR-04 (the HDR surface proof)

Already known as U-2 and still without a confirmed row: IN-06, UX-17, PERF-05, FMT-06, SYS-01 and SYS-04, as named in the record.

## Claims the evidence does not support

The December 17 requirement table (`docs/audit/2026-12-17/specialists/A-product-ux-completion.md`) is an audit record and is unchanged. It rates these as verified, and the record does not:

- **Something is missing or wrong in the code:** UX-02, UX-05, VIEW-03, NAV-04, UX-15 and FS-02 (B1-FOLLOWUP), UX-16 (PR 48), SYS-03 (FILE-SAFETY-02). NAV-05 waits for tags. PERF-03 has no quality label.
- **A named check is missing:** NAV-03, NAV-07, IN-04, UX-03, UX-12, UX-13, UX-14, UX-18, META-04, FMT-01.

`docs/verification/CACHE-01.md` says that lookahead cancellation is verified, but its two tests assert nothing about it. `docs/verification/META-HUD-01.md` passes UX-05 without pixel coordinates. UX-09 in `docs/REQUIREMENTS.md` keeps an always-on-top window "as built"; no code sets one. `docs/verification/UI-SETTINGS-01.md` claims full accordance with UX-06 and UX-07, which have no edge delay and no saved background. `docs/SUPPORTED-CAPABILITIES.md` still lists COPY-SAFETY-01 as open.

## Script

Run on this branch:

```text
$ python scripts/ci/test_milestone_check.py
Ran 9 tests in 0.001s
OK
$ python scripts/ci/milestone_check.py --through M3     (no output, exit code 0)
$ python scripts/ci/milestone_check.py | wc -l
37
```

The 37 lines are the status lines still missing from the M4 record (20) and the 1.0 record (17).

It can fail. Without `docs/milestones/` it printed 60 lines. With the UX-08 line removed and one path in the wrong case it printed:

```text
MILESTONE-M3.md: VIEW-01: evidence path does not exist: tests/Canvas_tests.cpp
MILESTONE-M3.md: UX-08: no status line
```

It also caught 12 wrong paths while the record was being written.

CI does not run the self-test yet, because the workflow was not granted. The line to add in `.github/workflows/build.yml`, after the one for `test_ctest_report.py`:

```yaml
      - run: python3 scripts/ci/test_milestone_check.py
```

## Decisions taken

- **`--through` argument.** The queue row asks for a script that prints nothing. That is not possible before the later records exist, so `--through M3` limits the check. Without it every record is checked.
- **Earlier milestones go in the M3 record.** M0 to M2 have no planned record, and 15 requirements belong only to them or have a part there.
- **A split requirement needs a line in each record it is due in**, so a finished M2.1 part cannot hide an open M3 part.
- **Strict reading.** If one named check is missing, the row is unverified even when the rest is well tested.
- The queue row is `implementing`, not `review`, because two records are still owed.

## Open questions for the lead

1. Which rows take the clauses listed above, or are they moved out of 1.0? The second is a product choice for the user.
2. Does M0's HDR capability proof (COLOR-04) still count for 1.0, now that HDR output is E3?

## Unverified

The script checks that a path exists, not that the file proves the claim. The tests were read, not run again. The gate files are from `f996a2d`.
