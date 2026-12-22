# Visual audit rows review (PR 41)

- **Verdict: APPROVED** at `0b75e92f91596e3ecd884973ed3f106ec4e8f40b` (see [Fix confirmation](#fix-confirmation)). The text below reviews `73b230b`
- **Reviewed:** `73b230b6be6ad984fc293efc891aca6740aa882b`, against `main` at `c26891d656d2731828bc25d07269e19f58b8d69d`
- **Reviewer:** fresh context, wrote none of it

## Blocking findings

None.

## Non-blocking findings

1. **The new hot-file table contains a loop** (`docs/audit/2026-12-21/REMEDIATION_ROADMAP.md`, "Order with the visual rows"). The `ui/Main.qml` row puts B1-FOLLOWUP before OPEN-FILTER-STRINGS. The `ui/PhotoGrid.qml` row puts OPEN-FILTER-STRINGS, then GRID-HEADER-STATES, then CONTRAST-AFTER-E6, before B1-FOLLOWUP. As each packet merges once, both can't hold. Followed literally, the PhotoGrid row also makes B1-FOLLOWUP (Wave 2, on the critical path) and DIALOG-FRAME behind it wait for Wave 4 rows. Fix: in the PhotoGrid row, move B1-FOLLOWUP forward. With this order a script finds no loop in the table and `depends` together:

   > A1 (PR 7, then 12) → E6 (PR 25) → B1-FOLLOWUP (the right-click target, one handler) → B3-FOLLOWUPS and OPEN-FILTER-STRINGS (two strings) → A1-DRIFT-FIX if it exists → GRID-HEADER-STATES (header and folder states) → CONTRAST-AFTER-E6 (the filter pin, one line) → RATING-BADGE → CLIPBOARD-FIX

2. **The wave exits don't list the new 1.0 rows** (same file, "Exit" of Waves 1, 2 and 4). The Dec 22 paragraph says that six rows join Wave 4 "and its exit", but that exit is unchanged, and neither TAB-FILE-NAME nor DIALOG-FRAME is in the exit of Wave 1 or 2. The release is still covered: F7 depends on the six rows directly and on the other two through C2. Fix: add each row to its wave's exit.
3. **B2-SLIM-A also changed, and the PR body doesn't say so** (`docs/WORK-QUEUE.yaml`): `ready` to `implementing`, plus its branch. The change is right, since PR 38 is open from `claude/b2-slim-a`. The body's "rows not named above are unchanged" is not. Fix the body.
4. **Three rows are `ready` while their notes still say they wait** (`docs/WORK-QUEUE.yaml`): GATE-HERMETIC ("Waits for PR 31 to merge"), FUZZ-SMOKE ("Waits for SAFETY-01") and LEAD-ANCHORS ("After batch 1"). All three have merged. Fix: drop those sentences.

One more note went to the lead directly.

## What was checked

**Queue, by script, `c26891d` against `73b230b`.**

- It parses with no duplicate key. 152 rows became 169, none removed, all IDs unique. No top-level value changed.
- Every dependency exists, there is no cycle in `depends`, and no `ready` or `implementing` row has a dependency that is not `done`.
- 17 existing rows changed: the eight extended ones (B1-FOLLOWUP, C2, B8A, E4, E6-PART2, F7, FAILED-OPEN-CLEAR, INFO-PANE-FIX), the eight states named in the body, and B2-SLIM-A (note 3).
- The 17 new rows equal the draft field for field, and so do the eight corrections, except for one sentence the lead added to B1-FOLLOWUP's note. Eight are 1.0 and nine are 1.1.

**`done` states.** Each row's reviewed head is a parent of its merge commit, and PRs 31 to 35 and 37 are merged on GitHub.

| Row | PR | Approved head | Merge |
| --- | --- | --- | --- |
| EN-01 | 31 | `e217834` | `be6cd67` |
| SAFETY-01 | 32 | `81de078` | `8a5c9a2` |
| EN-12 | 33 | `0bc7dbe` | `e89400e` |
| FOLDER-TREE-LOCAL | 35 | `3cd8831` | `af4b1a3` |
| LEAD-TOOLING | 37 | `15967c9` | `c26891d` |

**Evidence.**

- The gate ran on `af4b1a3`. PR 34's merge `c326602` has the same tree.
- `ctest-windows.txt` has 58 of 58 passed in 1126 s, and `ctest-docker.txt` 57 of 57 in 637 s, as the README says. The 51 result files add up to 1280 passed, 0 failed, 15 skipped. The skipped functions I compared are in the README's table.
- Five of the six copied reviews are identical to their review branch. FOLDER-TREE-LOCAL-REVIEW differs in one place: a temp path with the account name is now `%TEMP%`.

**Personal paths.** A search of all added lines for user folders, the account name, the PC name and local addresses found none. The absolute paths left are the machine-wide lock folder, a system folder, and a statement that `C:\src` is no longer used.

## Unverified

- Whether each visual finding is real. The reports are not published, and this review compared the rows only with the draft.
- The per-test times and the image ID in the gate README, beyond the totals above.

## Fix confirmation

- **Verdict: APPROVED** at `0b75e92f91596e3ecd884973ed3f106ec4e8f40b`. Only `git diff 73b230b 0b75e92` was read (three files). The same reviewer confirmed it, because the fix is mechanical.
- **Notes 1 to 4 are fixed.** The PhotoGrid row has the order suggested above, all eight 1.0 rows are in their wave's exit, the three state notes are current, and the PR body names B2-SLIM-A.
- `SAFETY-01-REVIEW.md` is left out for now, and the PR body says so. The other copied evidence is unchanged.
- The queue checks above were run again on this head with the same clean result: 169 rows, 17 existing rows changed, no missing or unmet dependency, no cycle.
