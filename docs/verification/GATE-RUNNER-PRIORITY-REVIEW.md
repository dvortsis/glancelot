# Gate runner priority review (PR 39)

- **Verdict: APPROVED**, with two non-blocking notes on the runbook
- **Reviewed:** `d2ee0ee19b25223fa157ed8ba29ed78f26c25d7a`, against `main` at `c26891d656d2731828bc25d07269e19f58b8d69d`
- **Reviewer:** fresh context, wrote none of it
- **Files:** `.github/workflows/windows-gate.yml` (+11), `docs/CI-GATE-RUNNER.md` (+4, -1)

## Blocking findings

None.

## Non-blocking findings

1. **The runbook has no step for a task that already exists** (`docs/CI-GATE-RUNNER.md:63-64`). `Register-ScheduledTask` replaces an existing task only with `-Force`, and the machine that needs the new settings already has the task. Add `-Force` to the command. Not run here: this review registered no task.
2. **The explanation joins two settings** (`docs/CI-GATE-RUNNER.md:67`). It says that without `-Priority 5` the task is also stopped after three days. The three-day stop comes from `-ExecutionTimeLimit` (default `PT72H`), not from the priority. The next sentence, that an older task "still gives valid results", therefore holds for priority only: an older task can still be stopped in the middle of a gate. Suggested text: "Without these settings, Task Scheduler starts the runner with low CPU, disk and memory priority and stops it after three days. The gate job sets its own priority back to normal, so an older task's results are valid, but the time limit can still end a gate early."

## What was checked

**Constants and sizes.** They match the published definitions.

| Code | Definition |
| --- | --- |
| class 33, value 2, size 4 | `ProcessIoPriority`, an `IO_PRIORITY_HINT` enum; `IoPriorityNormal` is the third member, so 2 |
| class 39, value 5, size 4 | `ProcessPagePriority`, a structure with one `ULONG`. After the call, the documented `GetProcessInformation(ProcessMemoryPriority)` reports 5, which is `MEMORY_PRIORITY_NORMAL` |

Microsoft's table for `TaskSettings.Priority` gives below-normal for 7 (the default) and normal for 4 to 6, so `-Priority 5` is right.

**Inheritance, measured.** A throwaway process lowered itself to below-normal CPU, I/O priority 1 and page priority 2. It then started a second process, as the runner starts the step. The second process ran the PR's lines, extracted unchanged from the workflow, and started a test process through `cmd`. No administrator rights were used, and the runner was not touched.

```
lowered-runner class=BelowNormal io=1(0) page=2(0) documentedMemoryPriority=2(True)
step-inherited class=BelowNormal io=1(0) page=2(0) documentedMemoryPriority=2(True)
Priority: was BelowNormal, now Normal (CPU, disk and memory).
test-process class=Normal io=2(0) page=5(0) documentedMemoryPriority=5(True)
```

With only the CPU class raised, the child stays low on the other two, so all three calls are needed:

```
child-cpu-only class=Normal io=1(0) page=2(0) documentedMemoryPriority=2(True)
```

**Failure stops the gate.** Each of the three settings was broken in a copy of the block, followed by a line that prints `GATE CONTINUED`. That line never printed, and each run exited 1:

```
Could not set normal priority (class Normal, disk status -1073741820, memory status 0).      (wrong I/O size)
Could not set normal priority (class Normal, disk status 0, memory status -1073741820).      (wrong page size)
Could not set normal priority (class BelowNormal, disk status 0, memory status 0).           (class not raised)
```

The block runs before the gate lock is taken, so a failure leaves no lock behind.

**Security.** The workflow diff is only the 11 added lines. There is still no `pull_request` trigger, `permissions` is still `contents: read`, and every action is still pinned by commit SHA. The added code is constant, takes no input from the event or branch name, and changes only its own process.

**Runbook command.** `New-ScheduledTaskSettingsSet` with the documented arguments gives priority 5, limit `PT0S` (none) and no battery stop. The defaults are 7 and `PT72H`.

## Unverified

- That Task Scheduler itself lowers I/O and memory priority at 7, and leaves both normal at 5. Microsoft documents only the CPU class; no task was registered here.
- That low priority was the whole cause of the runner's failures. See the next section.

## Addendum: the first real gate with this change failed

Run 51007984040 gated `6c91db0`, which contains this commit and PR 40's theme changes. Its log says `Priority: was BelowNormal, now Normal (CPU, disk and memory).`, so the change works on the real runner. The gate still failed: `folder_grid` timed out at 400 s, and 59 of 60 tests passed.

| | Unfixed run 50988508742 (from the PR) | This run | PR 34's local gate |
| --- | --- | --- | --- |
| All tests | 2057 s | 1723 s | 1126 s |
| `folder_grid` | timeout | timeout, 400 s | 209 s |
| `input_ui` | timeout | 112 s | 77 s |
| `directory_model` | failed, 545 ms stall | 41 s, passed | 24 s |

The runner is faster than before, but still much slower than a local gate. Either priority was not the only cause, or something else slowed this run. PR 40 also changes `ui/PhotoGrid.qml`, so `folder_grid` may have a cause of its own. This run can't separate them.

The verdict on the code stands: it does what it says and fails closed. The runbook's "an older task still gives valid results" is not supported by this run and should be reworded, and the run is not the proof the PR description promises.
