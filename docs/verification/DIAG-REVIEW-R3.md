# DIAG review, round 3

- **PR:** [dvortsis/glancelot#58](https://github.com/dvortsis/glancelot/pull/58), branch `claude/diag`
- **Reviewed:** `git diff 7064fc94517d98c927e552aaa917a8924982da0d c2eea77663986aa6a382247c006316fb02e5f96b`
- **Head:** `25417433474ed2cd3b5fd4602262f4fe956e94f7`. After `c2eea77` it changes only `docs/handoff/DIAG-HANDOFF.md`, as stated
- **Reviewer:** fresh context; implemented none of this packet and wrote neither earlier review
- **Verdict on that head: CHANGES REQUIRED. Now APPROVED on `ace02e735624b983f4e8f9697340e23aa0abb4de`**, see "Confirmation" at the end

Three of round 2's four findings are closed, and the start-up cost is gone. R2-1 is fixed for a flood that ends before the crash. If other threads keep logging, the text of the crash is written and then pushed out of the log again. Two limits that this depends on can also be removed without a failing test. Both are small fixes.

## Blocking

### R3-1. The last lines are written, then pushed out while the crash file is made

There are two causes in `src/app/diagnostics.cpp`:

- **A flood that goes on.** `writeNow` (lines 194 and 1082) is never taken back, and `hurry()` (line 999) turns the limit off while it is set. For as long as the dump takes, the log thread writes up to 50 held back lines in every pass, without a pause. Both files move on, and the text of `qFatal()`, the last error and the reason of the crash go with them.
- **A large backlog of errors.** After 250 ms `writeCrash` writes its line, and the log thread then writes the rest of its batch after it. That can move the files on past the crash line. This needs no thread that still logs. Taking `writeNow` back doesn't fix it.

A program on the library, release build, ten runs a row (three with the stuck dump). "Flood" is threads that log as fast as they can and don't stop at the crash. The numbers say in how many runs the text was still in the log at the end:

| Case | This head: `qFatal()` text | last error | reason line | Round 2 code: reason line |
| --- | --- | --- | --- | --- |
| 4 threads, warnings of 300 characters, `qFatal()` | **1 of 10** | 1 | 10 | 10 |
| 1 thread, warnings of 1,000, `qFatal()` | **0 of 10** | 0 | 10 | 10 |
| 4 threads, warnings of 1,000, `qFatal()` | **0 of 10** | 0 | 10 | 10 |
| the same in the decoder's role | **0 of 10** | 0 | 10 | not run |
| 4 threads, warnings of 1,000, access violation | no such text | 0 | **0 of 10** | 10 |
| 4 threads, errors of 300, `qFatal()` | **3 of 10** | 3 | 9 | 10 |
| 4 × 6,000 errors, all threads finished, access violation | no such text | 10 | **9 of 10** | 10 |
| 4 × 6,000 errors, all threads finished, `qFatal()` | 10 | 10 | **7 of 10** | 10 |
| 5,000 warnings a second, dump gets stuck for 5 s | **0 of 3** | 0 | **0 of 3** | 3 |

The round 2 code lost the text and the last error in all these cases too, but always kept the reason line. That part is a step back.

How likely it is, so the lead can weigh it:

- It takes a very fast flood. With a normal dump and a set rate of lines of 100 characters, all important lines survived up to 100,000 a second (6 runs each at 100, 1,000, 5,000, 20,000 and 100,000).
- I found nothing in today's code that logs that fast. The app itself has three fixed warnings.
- The crash file was complete in every run, except where I made the dump get stuck. It holds the type of the crash, but not the `qFatal()` text.

I block because lost crash information is on the list for this round, several threads at once was named as a case, and the handoff and `docs/DIAGNOSTICS.md` promise that these lines are there.

Wanted: once the crash's lines are written, nothing from the log thread moves them out of the log. One way: the log thread writes what waits once, then stops, and a batch that is still being written stops before it would move the files on. Tests: threads that keep logging through a `qFatal()` and an access violation, and a large backlog of errors.

### R3-2. Two limits have no working test

I removed each one, and all 121 tests passed:

| Removed | What it is for |
| --- | --- |
| the 250 ms limit in `waitForLog` (line 196) | A crash while the log is blocked. With it, a crash that holds the log's own lock ends after 0.33 s with a crash file (3 of 3). Without it, it ends after 5.1 s with **no crash file and no crash line** (0 of 3) |
| the memory limit for errors (`kMaxQueuedChars`, line 1059) | It is new in this round, and is the only bound on waiting errors |

Both work today. Wanted: a test for each.

## Round 2 findings

| Round 2 | Now |
| --- | --- |
| R2-1 last lines before a crash | Closed for a flood that ends before the crash, in both processes. Open: R3-1 |
| R2-1 long wait after a flood | Closed. The wait stays at about 250 ms, also when the log's lock is held |
| R2-2 names and paths | Closed |
| R2-3 Qt's messages | Closed |
| R2-4 dump filters | Closed. Both changes of round 2 now fail: `otherThreadsAreFilteredToo` (2 rows) and `exceptionParametersAreFiltered` |

**The one change the author lets go unnoticed** (a fatal message doesn't set the flag itself) doesn't matter. The crash handler sets the same flag right after. Only the order of the lines could change; no line is lost.

## What I tried

**Last lines, flood over or slow.** 300 to 200,000 errors from one thread, then `qFatal()`, an access violation or a normal exit: the last error, the fatal text and the crash line were there in every run, 10 each. A flood that ends, followed by a kill 3.5 s later: the held back lines are in the file. `std::terminate`, also on a second thread, an access violation on a second thread, and an illegal instruction, as app and as decoder: 5 of 5 each, with a crash file. No file was over its limit, and no line was broken. 4 million empty errors from eight threads: 18 MB of memory at most.

If another program holds the log's lock file, the lines still waiting are lost. The crash line and the crash file are written (6 of 6).

**Names.** 58 texts, each under both systems' rules. Nothing with a path, a drive, an extension or percent-encoding stayed: quotes, brackets, several names, line breaks, `\\?\` and UNC paths, forward slashes, Cyrillic letters, `DOMAIN\name`.

**Text before `C:\` or `\` on Windows.** It stays, as in `rename Paris to C:\x`, which becomes `rename Paris to [rest removed]`. That can only leak a name without an extension or folder, the documented gap. I found no message today that has one there: the app's three warnings are fixed texts, and Qt's put the path first or after fixed words. Not a finding.

**Qt's messages.** Debug and information messages from `qt.quick.window`, `default`, `js`, `qml`, `glancelot` and `glancelotx.y`. None reached the log with `QT_LOGGING_RULES=*=true`, with `QT_LOGGING_CONF`, with a `qtlogging.ini`, or with rules and a file together. Warnings did. With only a `qtlogging.ini`, the details of `glancelot.*` stay out as well, which is safe.

**Cost.** 400 rounds in turn under the gate lock, 5.5 GB of memory free. "Base" is this head without the two lines in `src/worker/main.cpp`:

| Decoder, launch to exit | Median | Difference to its base (95% range) |
| --- | --- | --- |
| Base | 43.44 ms (41.21 to 45.83) | |
| Base, second copy | 43.26 ms (41.40 to 45.74) | 0.23 ms (-0.15 to 0.61) |
| Head | 43.14 ms (41.38 to 45.93) | -0.08 ms (-0.41 to 0.27) |
| Head, second copy | 43.22 ms (41.16 to 45.95) | -0.05 ms (-0.30 to 0.27) |

No measurable cost. The author's 0.3 ms is within the noise.

**Tests.** `diagnostics` on Windows at the head: `Totals: 121 passed, 0 failed, 0 skipped, 0 blacklisted, 40126ms`. No new fixed sleep. `pr_guard.py`: 0 errors. The changed files are all granted.

**Merging.** `git merge-tree` is clean with `main` (`4f2775846c4784236226554d2b0d89fba46438cf`), with PR 61 (`ccd69971d15a7219ea4643e3bf6e91c6aa9e3b36`), and with both together. In the merged `app/main.cpp` the order is right: PR 61's plugin paths, `applicationMetadata()` once, `Session`, `QGuiApplication`, then the final plugin paths. In the decoder, `Session` comes first. I did not build the merged tree.

## Mutations

Fourteen, one at a time, all 121 tests each time. The source was restored afterwards and `git status` was empty.

| Change | Failures |
| --- | --- |
| Other threads' registers kept (round 2) | 2 |
| Exception parameters after the second kept (round 2) | 1 |
| Lines pushed out of the 50 not counted | 7 |
| The end of a session doesn't ask for held back lines | 1 |
| Held back lines without a bound | 7 |
| A long message cut before the check | 1 |
| `image` not a known address | 1 |
| Every 6-byte number kept on the stacks | 3 |
| `waitForLog` without its time limit | **0**, see R3-2 |
| No memory limit for errors | **0**, see R3-2 |
| The crash line written before the wait | 0, changes the order only |
| Held back lines not written when a flood ends | 0, follow-up |
| Details from any category that starts with `glancelot` | 0, follow-up |
| A fatal message doesn't set the flag (the author's) | 0, harmless |

## Follow-ups, not blocking

- A test that held back lines are written one second after a flood.
- `docs/DIAGNOSTICS.md` line 79 still says the queue holds at most 1,000 messages. Errors are no longer bound by that.
- `kMaxQueuedChars` counts only the characters of the text. Very short errors take far more memory than they count. I could not build up a backlog of them.
- **A Qt warning that prints a `QQuickWindow` writes its title, and so the folder's name, to the log.** A probe with `qWarning() << window` shows it. I found no message in Qt or the app that does this: the one I found that prints a window, "External WM_DESTROY received for", appears to use the plain window type, whose text left the title out in my probe.
- `file:Secret`, an address without a slash or extension, stays.

## Claims in the handoff

- "A fatal message is always written": true, but it doesn't always stay (R3-1).
- `linux-viewer` passed on `c2eea77`: true. The Windows `viewer` job was cancelled there, which the handoff doesn't say. It has passed on the head since.
- The cost, the list of changed files, and the clean merge: confirmed.

## Hosted checks

Green on the head: `ci-ok`, `guard`, both `core` jobs, `fuzz-smoke`, `linux-viewer`, and the Windows `viewer`.

## Unverified

- R3-1 on Linux. The log thread's code is the same; I ran it on Windows only.
- Warnings of Qt's real Windows platform plugin. All runs were offscreen.
- The merged tree, beyond the clean merge and reading both `main()` functions.
- The Linux clean-up of `.tmp` files, beyond reading and the hosted tests.
- ARM64, the full gate and `docker build`.

## Confirmation

- **Reviewed:** `git diff 25417433474ed2cd3b5fd4602262f4fe956e94f7 ace02e735624b983f4e8f9697340e23aa0abb4de`, by the same reviewer
- **Verdict: APPROVED** on `ace02e735624b983f4e8f9697340e23aa0abb4de`

The diff changes only `tests/diagnostics_tests.cpp` and the handoff. No shipped code changed.

**R3-1 is accepted by the lead for 1.0. It is not fixed.** Everything important survives up to 100,000 lines a second, and nothing in the app logs that fast. "Known limits" in the handoff says this correctly for a flood that goes on during a crash. It leaves out two smaller parts of the finding, which don't change the decision:

- A backlog of thousands of errors can push out the crash's reason line, even when nothing logs any more.
- "The crash file is still written" doesn't hold when the dump itself gets stuck. `docs/DIAGNOSTICS.md` names that case.

**R3-2 is closed.** I removed each limit and ran the new tests on Windows:

| Removed | Result |
| --- | --- |
| nothing | all of `diagnostics`: `125 passed, 0 failed, 0 skipped`, 40.9 s |
| nothing, the two new tests five more times | no failure, 2.1 to 2.3 s each |
| the 250 ms limit in `waitForLog` | `aStuckLogCostsNoCrashFile` fails in 3 of 3 rows: no crash line |
| the memory limit for errors | `waitingErrorsHaveAMemoryLimit` fails: no number of missing lines |

**Slow machines.** There is no fixed sleep. The tests hold the log's thread, so the result doesn't depend on speed. The deadlines are 30 s for writing the log and 60 s for a child process. The hosted `linux-viewer` job passed on this head.

**Crash dumps.** After every run, those with a limit removed included, the user's crash dump folder had no new file.
