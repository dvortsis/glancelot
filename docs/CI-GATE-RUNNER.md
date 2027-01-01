# Windows gate runner

Written for: the repository owner setting up the lead's Windows machine, and agent sessions that request gates.

**Since December 25, 2026 the gate runs on two virtual machines, not on the owner's PC** ([decision](decisions/2026-12-25-gate-machines.md)). The Windows part goes to a runner with the label `glancelot-gate-vm`, the Linux part to one with `glancelot-gate-linux` ([setup](CI-GATE-LINUX-VM.md)). "This machine" below means the Windows gate machine. The PC's runner has the label `glancelot-gate`, which the workflow no longer uses.

Cloud sessions cannot run `scripts/build.ps1 -Test` themselves. To get a real Windows gate, the lead pushes a branch named `gate/<name>`. The `windows-gate` workflow (`.github/workflows/windows-gate.yml`) then runs on this machine as a self-hosted runner:

1. It checks out the pushed commit in the runner's own work folder. Nothing depends on where any other checkout of the repository lives.
2. It installs Qt 6.8.3 (`win64_msvc2022_64`, the Dockerfile's modules and archives) once into the runner's tool cache, `<runner>\_work\_tool\glancelot-qt`. It tries `download.qt.io` first and a mirror second. aqt checks every archive's hash either way.
3. Under the machine gate lock, it runs the full Windows gate. The `linux-gate` job runs the Docker gate on the Linux machine if the change needs it. `scripts/ci/gate_scope.py` decides, and the run's summary gives its reasons. For a release, start the workflow by hand with `-f docker=always`. If only one machine is on, start its part alone with `-f part=windows` or `-f part=linux`; a full gate needs both on the same commit. In the `local-gate` description write "Windows passed" and, if the Docker part ran and passed, "Docker passed", because `scripts/lead-merge.ps1` looks for both: `Windows passed <run URL>, Docker passed, run <id>` ([decision](decisions/2026-12-22-docker-gate-scope.md)).
4. It writes a pass/fail summary and a test report, and uploads the logs, the CTest JUnit XML and the QTest result files.

**Required opt-in tests.** Three tests need something the machine must offer, so they skip unless a variable is set:

| Variable | Tests | Where they run |
|---|---|---|
| `GLANCELOT_CROSS_VOLUME_DIR`: a writable folder on another local volume than TEMP | `testOverwriteMoveCrossVolume` in `copy_move` | Always in the hosted Windows `viewer` job of `build.yml`. On this machine only if you set the variable (setup step 7) |
| `GLANCELOT_TRASH_SMOKE=1` | `realTrashSmoke` and `realTrashLockedFileStays` in `file_operation_service` | Always in the hosted Windows `viewer` job. Off on this machine unless you set the variable. They trash only files they made, with a GUID in the name |

The list is `REQUIRED_OPT_IN` in `scripts/ci/ctest_report.py`. Every run's report has a line `required opt-in tests: N ran, N skipped`, and names each test with its state:

- **not run here**: the variable isn't set. The run doesn't fail, because the hosted `viewer` job covers the test, and every code change needs that job through `ci-ok`.
- **skipped**: the variable is set, but the test skipped or left no result. The run fails.

`scripts/build.ps1 -Test -OptIn require` makes them mandatory: a variable that isn't set then fails the run too. The hosted `viewer` job works this way.

**No run depends on an earlier one.** `scripts/build.ps1 -Test`, and so both Windows jobs of this workflow, and the two viewer jobs start ctest through `scripts/ci/ctest_report.py run`:

- TEMP, TMP and TMPDIR name a new folder `glt-<8 hex digits>` in the account's temporary folder. Only the run that created it deletes it. If a program still holds a file in it after 10 seconds, or the run is killed, the folder stays, and its path is in the log. No run deletes another run's folder; do that by hand.
- Each test has its own settings and QML cache in `test-home/<test>` in the build directory. Every configure and every run empties them.
- Old result files are deleted first, so a test that never started can't show an old pass.
- In the build directory it deletes a folder only if it has the marker file `.glancelot-test-run`, which CMake or an earlier run wrote. If a link or junction lies on the way to anything it would delete, or the marker is missing, the run fails, and the log names the path. While it deletes, it works in the build directory and renames `test-home` and `Testing`. If it is stopped then, `<folder>.deleting-<16 hex digits>` stays; configure again. This protects against links, mix-ups and parallel runs, not against a program that attacks the PC on purpose.

**Three tests run at a time, and the tests that measure time run alone.** `scripts/ci/ctest_report.py run` decides how many: `--jobs`, by default 3, which the gate machines with their 8 threads use. `scripts/build.ps1 -Test` and the `docker build` take that default; `-TestJobs N` changes it for one run. The hosted jobs have 4 vCPUs and name 2. The number can't be given among the ctest arguments.

- It is one ctest run. So there is one `LastTest.log`, one `ctest-junit.xml` and one report, as when the tests ran one after another.
- The long tests start first. The tests with the label `budget`, and a few short ones with tight limits, have `RUN_SERIAL` and the lowest `COST`: ctest starts them one by one when nothing else runs any more. Two tests with the same lock never run together. All of this is in `cmake/TestLabels.cmake`; [TESTING.md](TESTING.md) says when a new test needs which.
- A run that stops before the tests that run alone is red, because they never started. The report names the tests that the ctest arguments left out.
- `-RetryFailed` runs the failed tests of both kinds once more, one at a time.

**A run fails if it proves less than it seems to:** no test was selected, a selected test never started in the first attempt, or a test passed without proof. Proof is a QTest result file (`-o <build>/<name>-results.txt,txt`) with a `Totals:` line that counts no failure. Programs without QTest are listed in `NO_QTEST` in `scripts/ci/ctest_report.py`; add a new one there. A retry doesn't excuse any of these. Tests disabled in CMake are named in the report and don't count.

The workflow refuses any commit that does not contain merge `334065e` (the Windows native fixture hold).

On request, the run also starts the **hosted-windows (advisory)** job on a GitHub-hosted `windows-2022` VM: `gh workflow run windows-gate.yml --ref <branch> -f hosted=true`. It is off by default, because the `viewer` job of a ready pull request covers the same head. The VM is free for public repositories and runs even when this machine is off. The job installs Qt 6.8.3 with the Dockerfile's archives (cached between runs), builds with MSVC and runs the full CTest suite.

The hosted job only catches MSVC compile errors and most test failures early. It never qualifies a packet:

- it has no GPU (it renders with the WARP software rasterizer);
- its timing is noisy on 4 shared vCPUs. The `build.yml` viewer jobs therefore set `GLANCELOT_BUDGET_ADVISORY=1`: a missed timing budget (`tests/budget_assert.hpp`) is a warning there, while every functional assertion in the budget suites still fails the run. The gate leaves the variable unset, so budgets are strict;
- its native desktop session is not guaranteed.

A failure seen only on the hosted job is triaged against the authoritative **lead-windows-gate** job before anyone acts on it.

Every job that runs the viewer suite (the two `build.yml` viewer jobs, Windows and Linux, and both gate jobs) ends with `scripts/ci/ctest_report.py`. It reads every attempt from `Testing/Temporary/LastTest.log` and the QTest result files, and writes to the run summary:

- each failed test, with the QTest functions that failed (also an `::error::` annotation);
- each test that passed only on a retry, with the function that failed first, as a `::warning::` annotation, so a flake is visible instead of hidden by the retry. Only the viewer jobs in `build.yml` retry: they run the failed tests once more, one at a time, and keep the first attempt's logs and result files in `Testing/run/attempt-1`, which is uploaded too. The gate never retries. For a local run there is `scripts/build.ps1 -Test -RetryFailed`;
- each timing budget missed on a hosted runner, as a `::warning::` annotation;
- the required opt-in tests, and every other test function that skipped, with its reason.

**A new skip doesn't fail a run.** The report's first line gives the number: `114 tests, 0 failed, 0 passed only on a retry, 158 skips.` The evidence of each gate compares it with the last gate on the same machine, and explains every difference from the list of skips in the two reports.

The JUnit XML (`ctest-junit.xml`), `LastTest.log` and the `*-results.txt` files are uploaded as run artifacts. Evidence in the repository links the run instead of copying raw logs.

## One-time setup (owner, on this machine)

The repository is public, so these steps are done by hand.

1. **Lock down fork workflows.** In GitHub, open the repository's *Settings → Actions → General*. Under *Approval for running fork pull request workflows from contributors*, choose **Require approval for all external contributors**. Never add a `pull_request` trigger to `windows-gate.yml`: pull-request workflows would run untrusted code on this machine.
2. **Install the runner.** The machine needs Visual Studio 2022 Build Tools with the C++ workload, Git, PowerShell 7 and Python 3 (on the PATH as `python`). It signs in by itself after a restart, because the runner starts only with a desktop session. Also, the runner must run under the same Windows account as local builds: another account cannot remove this account's stale lock files.
   1. Open *Settings → Actions → Runners → New self-hosted runner → Windows x64*.
   2. In a new empty folder, `C:\actions-runner-glancelot`, run the download, hash-check and extract commands that page shows.
   3. Configure:

      ```powershell
      cd C:\actions-runner-glancelot
      .\config.cmd --url https://github.com/dvortsis/glancelot --token <token from that page> `
        --name glancelot-windows-gate --labels glancelot-gate-vm --work _work --unattended
      ```

      Do not install it as a service. The native UI tests need your interactive desktop session.
3. **Start it with your desktop session.** Run `C:\actions-runner-glancelot\run.cmd` now. To start it at every logon:

   ```powershell
   $action  = New-ScheduledTaskAction -Execute 'C:\actions-runner-glancelot\run.cmd' -WorkingDirectory 'C:\actions-runner-glancelot'
   $trigger = New-ScheduledTaskTrigger -AtLogOn -User $env:USERNAME
   $settings = New-ScheduledTaskSettingsSet -Priority 5 -ExecutionTimeLimit 0 -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
   Register-ScheduledTask -TaskName 'Glancelot gate runner' -Action $action -Trigger $trigger -Settings $settings -RunLevel Limited -Force
   ```

   Without `-Priority 5`, Task Scheduler starts the runner with low CPU, disk and memory priority, and stops it after three days. The gate job sets its own priority back to normal, but it can't lift the three-day limit, which can stop a gate partway. `-Force` replaces an older task: run these lines again when no gate is running.

4. **Keep it away from the home network.** If this machine is a virtual one, block its way to the home network as described for the [Linux machine](CI-GATE-LINUX-VM.md#keep-it-away-from-the-home-network), and check it after each restart of the server.
5. **No Docker here.** The Linux machine runs that part ([setup](CI-GATE-LINUX-VM.md)).
6. **Smoke test:**

   ```powershell
   gh workflow run windows-gate.yml --repo dvortsis/glancelot --ref main -f part=windows
   ```

   It should appear as a run, take the gate lock (check it with `scripts/gate-lock.ps1 -Status`) and finish with a summary.
7. **Optional: a second volume.** The hosted `viewer` job already runs the cross-volume test. To run it here as well, create an empty folder on another local drive and set the repository variable `GLANCELOT_CROSS_VOLUME_DIR` to it (*Settings → Secrets and variables → Actions → Variables*). For a local `scripts/build.ps1 -Test`, set the environment variable of the same name. From then on, the gate fails if the test skips.

While a gate runs, avoid starting other full gates or heavy builds on this machine. Several tests have wall-clock budgets.

## Branch protection on main

`main` is protected, for administrators too:

- every change needs a pull request;
- the `ci-ok` check from `.github/workflows/build.yml` must pass (it is not required to be up to date with `main`);
- force pushes and deletion are off.

The rules around it are in AGENTS.md, "Pull requests and merging". `.github/workflows/build.yml` uses hosted runners only. This self-hosted runner still takes only `gate/**` pushes and manual runs, and `scripts/ci/pr_guard.py` fails any workflow that pull requests can start and that names a runner other than a hosted one. That lint is a backstop, since a pull request runs its own copy of it. The real barrier is the approval policy for forks in the setup above.

To read or lift the protection, use *Settings → Branches* in GitHub, or:

```powershell
gh api repos/dvortsis/glancelot/branches/main/protection
gh api -X DELETE repos/dvortsis/glancelot/branches/main/protection
```


## Requesting a gate (agents)

**If only one machine is on,** don't push a `gate/*` branch, which starts both parts. Start that machine's part on the branch itself: `gh workflow run windows-gate.yml --ref <branch> -f part=linux`.

**For a branch older than the two gate machines,** merge `main` into it first. A run uses its own branch's workflow file, and an older one still names the PC's runner.

1. Push the exact commit to be gated as `gate/<task>-<n>`, for example `git push origin HEAD:refs/heads/gate/stack-correction-1`.
2. Find and follow the run: `gh run list --repo dvortsis/glancelot --workflow windows-gate.yml --branch gate/<task>-<n>`, then `gh run watch <id>`.
3. Record in the evidence:
   - the run URL;
   - the summary;
   - the downloaded logs (`gh run download <id>`).
4. A run queued with no runner online means this machine is off. Report the gate as pending; do not mark the task done.
5. Delete the `gate/*` branch after its result is recorded.

## Local capacity and inbox (lead)

Two read-mostly helpers for the lead, run from any checkout of the repository in one PowerShell 7 process.

**Build slots.** `scripts/build-slot.ps1` caps local builds at three at once and keeps builds and full gates apart.

```powershell
& <repo>\scripts\build-slot.ps1 -Branch claude/x -Run { cmake --build build-claude-x }
& <repo>\scripts\build-slot.ps1 -Status
```

- Each slot is a file `glancelot-build-slot-<n>.json` in the machine-wide lock directory: `$env:GLANCELOT_LOCK_DIR` when set, otherwise `%ProgramData%\Glancelot\locks` on Windows and `/tmp/glancelot-locks` elsewhere. Every checkout, worktree and the gate runner on the machine share it. It is never under `%APPDATA%` or `%LOCALAPPDATA%`, which some desktop apps redirect per app. Each file records pid, host, branch, cwd and start time.
- Every claim (slot, gate ticket, gate `owner.json`) is an exclusive file create (`FileMode.CreateNew`). The holder keeps the file open until it releases, so exactly one process wins a claim and, on Windows, a live holder's file cannot be deleted. On release the holder empties the file through its handle, closes it and deletes it, retrying while another reader has it open.
- `-Run` waits for a free slot, up to `-TimeoutMinutes` (default 120). A claim is stale when its holder process is dead, its PID now belongs to a later process, or nobody holds the claim file open any more (a leftover from a release); a live build keeps its slot however long it runs. `-StaleHours` (default 6) applies only to records from another host. A stale file is removed only if a re-read still shows the record judged stale. The scripts never kill processes.
- A full gate and a build never overlap, in either direction:
  - `-Run` waits while another process tree holds the gate lock or has a gate request pending.
  - `gate-lock.ps1 -Run` first takes a ticket, `glancelot-gate-pending-<ticket>.json`, so no new slot starts while it waits. Requests are served first come, first served: only the lowest live ticket may claim the gate (a crashed requester's ticket is skipped), so a waiting gate is not starved by later requests. The head of the queue then waits ("Waiting: N build slots held", within `-WaitMinutes`, polling every `-PollSeconds`, default 5) until no other process tree holds a slot, takes the lock, and removes its ticket.
  - An older `gate-lock.ps1` without tickets still competes for a free lock, but never overlaps a gate.
  - A live but stalled request at the head of the queue holds everything behind it until its process exits; `-Status` shows its ticket, PID and branch. The scripts never kill processes.
  - The gate is claimed by creating `glancelot-gate-lock\owner.json` exclusively. The directory is kept, so an older `gate-lock.ps1` that claims the directory still sees the lock, and a lock held by an older copy is honoured.
  - Pending markers are stale-safe like slots: a crashed gate request does not block builds.
- Nothing deadlocks on itself:
  - A gate does not wait for slots held by its own process tree, or by a tree that is itself waiting for or holding the gate (that holder is blocked, not building). So a reviewer that holds a slot can call `gate-lock.ps1` for its targeted tests, and two slot holders that both request a gate take the gate one after the other.
  - A child or grandchild process started inside a gate's `-Run` block that calls `gate-lock.ps1` again (for example `pwsh -File scripts/build.ps1 -Test`) runs without waiting and sets `GLANCELOT_GATE_LOCK_HELD` to its own PID, so `build.ps1` does not recurse.
  - A build started inside the gate holder's own tree (same process, an ancestor, or a child that inherits `GLANCELOT_GATE_LOCK_HELD`) runs at once without taking a slot.
  - The gate lock itself is never removed by `build-slot.ps1`.
- Nested calls in the same process, or in a child of the slot holder, reuse the slot (`GLANCELOT_BUILD_SLOT_HELD`).
- Use one slot count for every caller: `-Slots` (default 3) or `$env:GLANCELOT_BUILD_SLOTS`. A caller only looks at slots 1 to N.
- `gate-lock.ps1 -Status` and `build-slot.ps1 -Status` both show the gate lock, queued gate tickets and every slot; stale files are listed but not counted. The shared lock code is `scripts/lock-common.ps1`.
- A gate run through a `gate-lock.ps1` older than the machine-wide lock directory uses its repository's git directory instead and does not see these locks. Run gates through a current checkout's script.

**Inbox.** `scripts/lead-inbox.ps1` fetches with `--prune` and prints one row per `origin/claude/*` packet branch. It is read-only.

- Each row shows: tip SHA and date, task id, queue state on `origin/main`, merged into `origin/main` or not, the handoff, the latest "Review round" heading, and each `origin/claude/review-<task>[-*]` branch with the verdict from its newest review file.
- The queue row is matched by its `branch:` field. Rows without one are matched by the id parsed from the branch name and marked `*`.
- The handoff is the newest `docs/handoff/*-HANDOFF.md` that the branch's own commits touched, else `<TASK>-HANDOFF.md`.
- A review branch that matches no packet gets its own row. `-Json` gives machine output, `-NoFetch` skips the fetch.