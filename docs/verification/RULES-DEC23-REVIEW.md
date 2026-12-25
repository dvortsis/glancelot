# Rules of December 23 review (PR 89)

**Verdict: APPROVED** at `0660cc5d8a33075e291beb7e64c4f7662712fa05`, after one fix round (see "Confirmation" at the end). The first round, below, was CHANGES REQUIRED at `4ac84492`: two rules in `AGENTS.md` needed new wording.

- Reviewed: `git diff 03906e63a3ed10be4b44ec7eb5c38afbd370fcf1 4ac84492d1e4ec104f01ca73a6713af790b0579f`, December 23, 2026.
- Reviewer: a fresh session that wrote none of it.

## Blocking

1. **The batch rule excuses a red `fuzz-smoke`, which CI never does** ("Keeping PRs from colliding"). It says that `linux-viewer` and `fuzz-smoke` are green before the full gate, "or excused as a known red check". In `build.yml`, `ci-ok` exits with 1 on a needed `fuzz-smoke` that isn't green before it looks at the `ci-known-red` label, on purpose: "a finding in the parser blocks every change that runs the fuzzer, even one that was in main already". A lead who follows the rule spends a full gate on a head that can't merge. Let only `linux-viewer` be excused, and only when the gate runs Docker, as the known-red rule already says. That rule is also above this one, not "(below)".
2. **The rule about deleting files forbids normal work** ("Engineering rules"). It covers every "test, script or experiment that deletes, moves or overwrites files" and allows only a root at least two folders below the system's temporary folder.
   - `scripts/build.ps1`, the gate command in the same section, overwrites its build folder, and with `-Package` deletes folders in `dist`. Neither is under the temporary folder.
   - `QTemporaryDir` (64 test files) and Python's `TemporaryDirectory` (this PR's own `test_gate_scope.py` too) make a folder one level below it. A reviewer who applies the rule has to reject them in a plain `ctest -R` or a direct run. Only the gate's test runner adds a level.
   - Some tests need a folder on another volume (`tests/asset_group_tests.cpp`).

   Say what it is meant for, such as new destructive tests and experiments and not build scripts that clean their own output, and either accept the standard temporary-folder classes or say how to get the second level.

## Non-blocking notes

1. **Full Windows paths:** in Git Bash an unquoted `C:\folder\file` becomes `C:folderfile`, a relative path, which is what the rule wants to prevent. Add "in quotes, or as `C:/folder/file`". Say too that this is about commands a session types: committed scripts and documents may not name a checkout's location ("Gate lock").
2. **4 GB of free memory:** the rule doesn't say what to do when there is less.
3. **Ten minutes per build slot:** `build-slot.ps1 -Run` holds the slot until its command ends, so say what to do with one build that takes longer.
4. `docs/decisions/2026-12-22-docker-gate-scope.md` lists what asks for Docker, and names none of the `tools/platform` files.

The rule on UI test programs is clear, fits its section and contradicts nothing.

## Gate scope

The claim is right. The Dockerfile copies `tools` and runs `ctest` in the build stage. `packaging_checks` imports `stage_linux.py`, which imports `artifacts.py` and `collect_build.py`. Those two import nothing else from the repository.

| Run | Output |
| --- | --- |
| New tests, new script | `Ran 13 tests`, `OK` |
| New tests, base script | `FAILED (failures=1)`: `None is not true : tools/platform/artifacts.py` |
| `test_packaging_checks.py` in a copy without a Dockerfile | `Ran 9 tests`, `OK (skipped=2)` |
| The same with an error added to `artifacts.py`, then to `collect_build.py` | `RuntimeError: broken` at the import, exit code 1, both times |
| Path decision for all 6470 tracked files, base script against new | Two gained (these files), none lost |
| `gate_scope.py` on this head | `docker=true` |
| `pr_guard.py` | `code=True, 0 error(s)` |

So the script still errs towards Docker. The image was not built for this review.

## Confirmation of the fix

Read by the same reviewer: `git diff 4ac84492d1e4ec104f01ca73a6713af790b0579f 0660cc5d8a33075e291beb7e64c4f7662712fa05`, one commit that changes only `AGENTS.md` and one line of the decision document. **No blocking findings.** The scripts and their tests are unchanged, so they were not run again.

| Finding | Now |
| --- | --- |
| Blocking 1, batch rule | Resolved. Only `linux-viewer` can be excused, and only when the gate runs Docker. That matches `ci-ok` and the known-red rule. "(below)" is gone |
| Blocking 2, deleting files | Resolved. It covers new tests, scripts and experiments that try out such steps, so the build scripts are outside it. `QTemporaryDir` and `TemporaryDirectory` are the named way, with the files in a subfolder. A test on another volume makes its own folder there |
| Note 1, Windows paths | Resolved. In quotes or as `C:/folder/file`, and only for typed commands |
| Note 2, 4 GB | Resolved. Wait or tell the user, and don't stop programs of others |
| Note 3, build slot | Resolved. A single longer build may finish |
| Note 4, decision document | Resolved. It names the `tools/platform` files and points to the script for the list |
