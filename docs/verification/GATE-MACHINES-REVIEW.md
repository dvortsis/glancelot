# Review: the gate on two virtual machines (PR 120)

**Verdict: APPROVED** at `011bca34cefefd67da5686511c923cb9706b2a46`. The first round, at `86621926`, asked for two changes; both are made ([fix check](#fix-check)). The findings below describe `86621926`.

- Reviewed: `git diff origin/main...86621926a551c4f38aed7ad371e4aca94968058d`, branch `lead/linux-gate`.
- Reviewer: a fresh session that wrote none of it. Nothing was built and no workflow was started.

## Blocking

### 1. Half a gate can pass the merge check

`.github/workflows/windows-gate.yml:99,189,208`; `scripts/lead-merge.ps1:62-77`

Before this change, one run did the Windows part and asked `gate_scope.py` about Docker. A green run with `docker=auto` therefore meant that both were settled. Now each half can be green alone, and `lead-merge.ps1` doesn't notice which half is missing:

- **Docker missing.** A `part=windows` run never asks `gate_scope.py`; its summary prints the same sentence every time. With that run's URL in `local-gate` and a green `linux-viewer`, the merge check passes. Batch 16 (`456c1878`) is a real case: `gate_scope.py` answers `docker=true` for it.
- **Windows missing.** A `part=linux` run is green too. A `local-gate` with that URL and "Docker passed" passes the check, although no Windows test ran.

Smallest fix, in `scripts/lead-merge.ps1` after the `git fetch` on line 78 and its error check:

```powershell
    # The two halves of a gate can be two runs, so a run URL alone doesn't show that both passed.
    $gateText = "$((@($statuses.statuses) | Where-Object { $_.context -eq 'local-gate' -and $_.state -eq 'success' }).description)"
    if ($gateText -notmatch '\bWindows passed\b') { $problems.Add("local-gate on $sha doesn't say that Windows passed.") }
    $scope = @(python (Join-Path $PSScriptRoot 'ci/gate_scope.py') --base origin/main --head $sha)
    if (($LASTEXITCODE -ne 0 -or -not $scope.Count -or $scope[0] -ne 'docker=false') -and -not $dockerPassed) {
        $problems.Add("gate_scope.py asks for Docker on $sha, and local-gate doesn't say that Docker passed.")
    }
```

The scope lines were tried on three heads: batch 16 needs Docker, this PR doesn't, and an unknown commit counts as "needs Docker". The whole block was not run inside the script.

AGENTS.md:21 and docs/CI-GATE-RUNNER.md:11 then need the wording. A status description holds 140 characters and two run URLs with words take 148, so give a form that fits: `Windows passed <run URL>, Docker passed, run <id>` (109 characters), or the evidence folder.

### 2. The two halves block each other on the same branch

`.github/workflows/windows-gate.yml:29`

Both halves share the group `windows-gate-<ref>`, and one run at a time holds it. If `part=windows` is started while that machine is off, `part=linux` on the same branch waits behind it although its machine is free, until Windows comes on or GitHub gives up after 24 hours. A push to `gate/**` starts both parts and holds the group in the same way. A third start replaces the waiting one, which GitHub cancels. This is the normal case here, because the machines are not meant to be on together.

```yaml
  group: windows-gate-${{ github.ref }}-${{ inputs.part || 'both' }}
```

Each runner takes one job at a time, so runs of different parts still can't overlap on a machine.

## Not blocking

3. **A cached Docker pass may run no tests** (`windows-gate.yml:238`). The build cache stays on a machine that also takes builds over SSH. If the same files were built there before, the `RUN ... ctest` layer can come from the cache, and the gate passes in seconds without test output. Use `docker build --no-cache-filter build ...`, which reruns the `build` stage and keeps the Qt layers. By reasoning, not tried.
4. **`--keep-storage` works, but is deprecated** (`windows-gate.yml:241-242`). buildx 0.30.1 maps it to `--reserved-space`, and the cache is cut to 40 GB, so the disk doesn't fill up today. Once the old name goes, the hidden error would let the cache grow unseen. Also, the comment says that the machine belongs to the gate alone, but AGENTS.md sends targeted runs there. Proposed: `docker builder prune --force --reserved-space 40GB > /dev/null || echo '::warning::Could not trim the build cache'`.
5. **Older branches still ask for the PC's runner.** A run uses the workflow file of its own branch. Batch 16 has the label `glancelot-gate` and no `part` input. `lead-merge.ps1` demands a merge of `main` before merging, but nothing does before a gate starts. Add to docs/CI-GATE-RUNNER.md, "Requesting a gate": "Merge `main` into a branch cut before December 25, 2026 first. Its workflow still names the PC's runner."
6. **AGENTS.md still gives orders that the new bullet cancels.** "This comes before every sentence" isn't enough where a sentence tells an agent what to do:
   - Line 19, *Local tester*: full gates in `.worktrees/lead-tester`, in one gate-lock block. Proposed: "*Local tester* is one subagent that starts every full gate with `windows-gate.yml` on the exact commit to be merged, one at a time per machine, and checks both parts. Evidence is a summary committed under `docs/verification/` that names the runs; raw logs stay as CI artifacts."
   - Line 20: "At most three local builds at once" should name the gate machine, not the PC.
   - Line 84: "when `lead-windows-gate` ran the gate" should be "after checking that both parts passed on that head".
   - Line 56, "Gate lock (this Windows machine)": say "the Windows gate machine". Line 60 also says that the lock isn't machine-wide yet; `lock-common.ps1` already makes it so.
   - Line 12: "the lead's queue script" isn't in the repository. Name its place or say that it is local.
7. **docs/CI-GATE-RUNNER.md.**
   - "Requesting a gate" (line 118) only knows the push, which always starts both parts. Add: "If only one machine is on, don't push. Start its part on the branch with `-f part=...`."
   - The setup needs what a fresh machine lacks: Visual Studio Build Tools, Git and PowerShell 7 beside Python, and an automatic sign-in, because the runner starts only at sign-in.
   - Lines 18, 19, 62 and 129 say "this PC". Lines 28 and 49 say "both jobs", but the workflow now has three.
8. **docs/CI-GATE-LINUX-VM.md:46** calls OpenSSH optional. AGENTS.md now relies on it for targeted runs.
9. **BUILDING.md:54** still says that Docker runs in `lead-windows-gate`. `scripts/linux-bootstrap.sh:159-165` says it too, but leave that for a code PR: changing it here would make this PR need a full gate with Docker.

## Checked and found right

- **Triggers.** Only pushes to `gate/**` and manual starts, so no event from a fork can start this workflow. The token is read-only, no secrets are used, and every action is pinned by commit SHA. `pr_guard.py:179` matches both new labels. As the runbook says, that is a backstop: the real barrier is the approval of runs from forks.
- **Injection.** The Linux job takes the SHA and the `docker` input through the environment and uses no branch name.
- **`part`.** Empty on a push, so both jobs run; `both`, `windows` and `linux` select the right jobs.
- **Failing builds.** `shell: bash` sets `pipefail`. With a stand-in for `docker`, the step's own script ended with 0 for a pass, and with 1 for a failed and for a killed build.
- **Docker decision.** `always` gives true, `never` gives false, `auto` follows the script, and an unknown commit gives true.
- **Order, names and limits.** Variables are set before use, `if: env...` is valid on a step, the two log artefacts have different names, and 180 minutes fits a build of about an hour.
- **Windows job.** No leftovers of the Docker part.
- **Setup guide.** The Ubuntu file and its hash match Ubuntu's published list.
- **New text.** No private address and no computer name of the PC.
- **Tests.** `test_pr_guard` 47, `test_gate_scope` 13, `test_ctest_report` 44 (28 skipped) and `test_milestone_check` 15: all OK. On the PR, `guard` and both `core` jobs are green; `ci-ok` is red because the PR is a draft.

## Not verified

- A real run on either machine. Try `part=linux` on this branch before the merge; the Windows part has to wait for its machine.
- That a run waiting for a runner holds its concurrency group. GitHub's documentation describes the group, not this case.
- `actionlint`: not installed here.

## Fix check

`git diff 86621926 011bca34`, by the same reviewer: the changes follow the proposed text.

| Finding | Result |
|---|---|
| 1. Half a gate passes the merge check | Fixed. `lead-merge.ps1 -Check` ran on PR 124 (batch 16) with stand-in descriptions, and writes to GitHub were refused. A run URL alone is refused twice, "Windows passed" alone is refused for Docker, and "Docker passed" alone is refused for Windows. With both, only the unfinished `ci-ok` is left |
| 2. The two parts block each other | Fixed: each part has a group of its own |
| 3. Cached tests | Fixed with `--no-cache-filter build`; buildx 0.30.1 has the flag, and `build` is the stage that runs the tests |
| 4. Trimming the cache | Fixed. With a stand-in for `docker`, a failed trim shows the warning and the step still ends with 0; a failed build ends with 1 |
| 5 to 9. Documents | Fixed. `scripts/linux-bootstrap.sh` waits for a code PR, as proposed |

One wording note that doesn't block, AGENTS.md:84: "The tester posts `local-gate`; the lead posts it after checking" names two people for one step. Clearer: "The tester or the lead posts `local-gate` after checking that both parts passed on that head, and names the run URL."

Still not verified: a real run on either machine. The lead starts `part=linux` on this head before the merge.
