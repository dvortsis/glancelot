# Integration batch 6 review

- **PR:** [dvortsis/glancelot#70](https://github.com/dvortsis/glancelot/pull/70), branch `lead/integrate-6`
- **Reviewed head:** `8f3525b26ebbc1a2e4bd8434e553ef1f03e9d877`, on `main` at `4f2775846c4784236226554d2b0d89fba46438cf`
- **Reviewer:** fresh context for PR 61, PR 7 and the lead's commit. The same reviewer approved PR 58
- **Verdict: APPROVED**

## The lead's commit, `8f3525b`

It changes only `tests/diagnostics_tests.cpp`. In `crashesAreRecorded(overflow)`, the comparison child, which runs without the log, may now also end with `c0000005`.

**It can't hide a defect in shipped code.**

- The comparison child (`crash-plain`) crashes before a `Session` exists. No handler, log or reserved stack is involved, only the test's own endless recursion.
- The child with the log must still end with exactly `c00000fd`: `sameCrash(result, kind)` compares with a fixed code. The skipped line, `result.code == plain.code`, adds nothing to that for an overflow.
- The exception covers one row and one code, and only a child that crashed and finished in time. On Linux it never applies.
- What is no longer checked: that Windows itself reports an overflow without the log as `c00000fd`. That isn't our code.

**Other comparisons.** `crash-plain` is used only here. The only other child without the log is `console-plain`, which doesn't crash.

**The hosted failure** (run 51289442313, job `viewer`): `diagnostics` failed in both attempts, and the report names only `crashesAreRecorded(overflow)`. The other tables with overflow rows, all with the log, therefore passed there.

**The explanation is plausible, but not proven.** I could not get `c0000005` on this PC (12th generation Intel Core, Windows 11). Every overflow ended with `c00000fd`:

| Tried | Runs |
| --- | --- |
| Without the log: the test's own overflow, and steps of 64, 3,000 and 9,000 bytes, from 128 starting points, on the main and on a second thread | 1,024 |
| The same with 32 KB reserved | 1,024 |
| With the log: 32 starting points each | 256, all with crash line and crash file |
| Up to 12 pages at the end of the stack made unusable, the test's own overflow, without and with the log | 208 |
| Steps of 64, 3,000 and 4,000 bytes from 256 starting points: plain, with 12 pages unusable, and with 32 KB reserved | 2,304 |

A processor that saves more registers needs more stack to report a fault. That would fit a failure on the hosted machine only, in both attempts, but I couldn't test it. The decision doesn't depend on the cause, for the reasons above.

## The merges

`git merge-tree` of each merge's two parents gives exactly the tree that was committed, so nothing was changed by hand:

| Merge | Second parent | Review |
| --- | --- | --- |
| `17c9e99`, PR 61 | `ccd69971d15a7219ea4643e3bf6e91c6aa9e3b36` | `OWN-PLUGINS-FIRST-REVIEW-R2.md`, APPROVED on this commit |
| `684df8c`, PR 58 | `ace02e735624b983f4e8f9697340e23aa0abb4de` | `DIAG-REVIEW-R3.md`, APPROVED on this commit |
| `535c964`, PR 7 | `8f5e19caa9918d52b245febfb70c4e1af1387311` | `A1-REVIEW-R8.md`, APPROVED on this commit |

**Order in `main()`.** App: own plugins first, then the arguments and safe mode, `applicationMetadata()`, the log, `QGuiApplication`, and the final plugin paths. Decoder: the log, `QCoreApplication`, then the plugin paths. The decoder's log comes first there because the plugin paths need the application object. No plugin is loaded before the paths are set.

## Build and tests on Windows

```
diagnostics   125 passed, 0 failed, 0 skipped   42.66 s
diagnostics   125 passed, 0 failed, 0 skipped   46.85 s
diagnostics   125 passed, 0 failed, 0 skipped   46.98 s
perf_enum     Passed  109.36 s
own_plugins   Passed   35.55 s
```

The user's crash dump folder got no file from any test or probe.

## Note, not blocking

The comment in the test gives the missing room as the reason. "Possibly because it has no room to report the overflow; the cause isn't proven" would be more exact.

## Unverified

- The cause of the hosted failure, see above.
- Hosted `viewer` and `linux-viewer` were still running on this head. The other hosted checks were green.
- I built the app, the decoder and these three test programs, not every target. `perf_enum_ui`, the full suite and the full gate are left to the gate.
