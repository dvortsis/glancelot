# MILESTONE-CHECK-FIX review (PR 88)

**Verdict: APPROVED.** No blocking findings.

- Reviewed: `git diff 03906e63a3ed10be4b44ec7eb5c38afbd370fcf1 fea21d56eed8b79b762d0cc100268e83f98044fe`, December 23, 2026.
- Reviewer: a fresh session that wrote none of it.

## Acceptance

The self-tests cover both cases, fail on the present script, and the `guard` job runs them.

| Run | Output |
| --- | --- |
| New tests, new script | `Ran 15 tests`, `OK` |
| New tests, base script | `FAILED (failures=5)`, exit code 1: half-read range, repeated ID, ranges in full, ranges that can't be read, unknown phases |
| `--through M2.1` and `--through M3`, both scripts | Nothing printed, exit code 0 |
| Without `--through`, both scripts | The same 37 lines, exit code 1 |
| `pr_guard.py` | `code=True, 0 error(s)` |

## Attempts to fool it

- **Repeated IDs:** reported in both row orders, across two tables, three times, without spaces in the row, and when one of the rows has an unreadable phase or five cells. The records that either readable row needs stay due.
- **Ranges:** `-`, en dash, minus sign, non-breaking hyphen, `to` in any case, and extra or non-breaking spaces are read in full. `..`, `till`, `thru`, arrows, `~`, `--`, brackets, bold or code marks around the names, chains and reversed M ranges are errors.
- **Workflow line:** a fixed command in the `guard` job. No new permission, action or input from the pull request. A failing test exits with 1, which fails the step, the job and then `ci-ok`.

`guard`, `core` and `fuzz-smoke` had passed on this head at the time of writing; `viewer` and `linux-viewer` were still running.

## Non-blocking notes

1. The docstring says that a range is "never read in part", but some wordings still are: `between M3 and M5` gives M3 and 1.0 without M4, and `M3 and up`, `M3 and beyond`, `M3 upwards`, `M3-end` and `M3 to final` give only M3. The base script did the same, and no row uses these forms today. Extend `OPEN` or soften the sentence.
2. A clause without a milestone name is skipped, so `M3; 4` gives only M3.
3. `E3-E1` is accepted although it is reversed. Harmless, because neither needs a record.
4. Known and outside the row: a status line inside an HTML comment, and an indented row or an ID such as `UX-19a`. An ID in bold is missed in the same way.
