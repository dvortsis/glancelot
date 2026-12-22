# Integration batch 2 review (PR 40): the lead's own commits

- **Verdict: APPROVED**, with four non-blocking notes. The full gate on this head is still required
- **Reviewed:** `f996a2d17f7ad7b52a87c51c5253881597a9f68f`, as `git diff 3c0b236 f996a2d` (5 files), plus the four merges below it
- **Reviewer:** fresh context, wrote none of it
- **Packets, reviewed separately:** E6 (`E6-REVIEW-R2.md`), REL-01 (`REL-01-REVIEW-R2.md`), gate runner priority (`GATE-RUNNER-PRIORITY-REVIEW.md`)

## Blocking findings

None.

## Non-blocking findings

1. **The message is wrong on some machines** (`scripts/performance-cores.ps1:35`). "All cores are equal" is also printed with two processor groups, with more than 64 processors, and outside Windows. In those cases the cores were not compared, or can't be selected this way. Suggested text: "affinity unchanged (equal cores, or a machine this script doesn't handle)".
2. **It doesn't say when no performance core was available** (`:31-34`). If the caller had already limited itself to efficiency cores, the line reads `affinity 0xF0000 of 0xF0000` and no warning follows. A slow run would then look like a run on the performance cores.
3. **Variables in the block can be hidden by the script's own** (`:27-37`). `$mask`, `$self`, `$before`, `$allowed` and `$Run` from the caller are replaced inside the block: a caller's `$mask = 'mine'` arrived as `4095`. `build.ps1` uses only `$BuildDir` and `$CtestArgs`, so it isn't affected. A line in the header is enough.
4. **The gate now tests one hardware shape** (`docs/TESTING.md:57`). Programs see 12 processors instead of 20 on this PC, so thread pools are smaller, and timing budgets say nothing about efficiency cores. That is right for a visible viewer, but worth stating there. The hosted `viewer` job still runs without the script unless `build.ps1 -Test` starts it.

## The merges

`git show --remerge-diff` prints nothing for any of the four, so none holds a hand edit.

| Merge | Second parent | Reviewed head |
| --- | --- | --- |
| `ab1ca4f` PR 25 | `a37c08a` | the same |
| `6c91db0` PR 39 | `d2ee0ee` | the same |
| `c8fc086` `main` | `f784806` | current `origin/main` |
| `3c0b236` PR 28 | `33cff60` | the same |

The E6 review left the hosted run on `a37c08a` open. Run 50965378282 has since succeeded.

## `scripts/performance-cores.ps1`

**Structure offsets.** They match Microsoft's `SYSTEM_CPU_SET_INFORMATION`: `Size` 0, `Group` 12 (WORD), `LogicalProcessorIndex` 14 (BYTE), `EfficiencyClass` 18 (BYTE), higher is faster. The loop steps by each record's `Size`, as Microsoft asks. It does not skip records of an unknown `Type`; only one type is defined today.

**Through the real path.** The probe used the unchanged `gate-lock.ps1`, `lock-common.ps1` and `performance-cores.ps1`, and `build.ps1` with only its toolchain, configure and build lines removed. The locks were in a scratch folder. A stand-in `ctest` started a child process that read its own affinity. PowerShell 7.6 and Windows PowerShell 5.1 gave the same output:

```
--- rc 0
Performance cores: affinity 0xFFF of 0xFFFFF.
ctest argv ['--test-dir', 'my dir', '--output-on-failure', '--output-junit', 'j.xml']
grandchild affinity 0xfff
build.ps1: passed
affinity after 0xFFFFF
--- rc 8
Performance cores: affinity 0xFFF of 0xFFFFF.
ctest argv ['--test-dir', 'my dir', '--output-on-failure', '--output-junit', 'j.xml']
grandchild affinity 0xfff
build.ps1 threw: Tests failed.
affinity after 0xFFFFF
--- block throws
caught inner
affinity after 0xFFFFF
--- missing program with stale LASTEXITCODE 0
caught The term 'no-such-ctest' is not recognized ...
--- caller limit 0xF000F
Performance cores: affinity 0xF of 0xF000F.
LEC 5
after 0xF000F
```

So `$BuildDir` and `$CtestArgs` reach the block through the gate lock's closure, a failing `ctest` still fails the gate, exceptions pass through, and the affinity is restored each time. This PC is an i7-12700H: 12 performance threads (`0xFFF`) and 8 efficiency threads.

**Other machines.** The Windows call was replaced by a stand-in with made-up processor data. The block ran and its exit code (7) survived in every case, in both PowerShell versions:

| Machine | Result |
| --- | --- |
| 20 equal cores | unchanged |
| Three classes, 40-byte records | only the fastest class (`0xF`) |
| Two processor groups | unchanged |
| Processor 63 is the only fast one (sign bit) | no error; no overlap with this PC, so unchanged |
| The call fails | warning, unchanged, block still runs |
| Not Windows (5.1 with `OS` unset) | unchanged, exit code 3 kept |

**A broken test can't pass because of it.** The script never reads or changes a result. Every failure to select cores ends in a warning before the block runs, and `build.ps1` checks `$LASTEXITCODE` after it.

## Documentation

- **`docs/RELEASING.md`:** the three lines were taken from the file and run in both shells with stand-ins for `python` and `docker`, an old `$buildArgs` and a previous exit code of 0. Python succeeds: `DOCKER build --tag x:sha-1 .`. The script refuses: it throws. Python is missing: it throws. Docker was not started in the last two.
- **`docs/CI-GATE-RUNNER.md`:** `Register-ScheduledTask` has `-Force`, and the text now separates the three-day limit from the priority. No task was registered.

## Unverified

- The gate on this head. It was running during this review.
- A real machine with several processor groups or more than 64 processors, and PowerShell on Linux itself.
- The figures 57 s and 11 s in `docs/TESTING.md`; they are the lead's measurements.
