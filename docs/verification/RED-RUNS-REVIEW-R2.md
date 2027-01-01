# Review of PR 132, round 2: the fixes of the red-run tool

**Verdict: APPROVED at `590897e8`** (see the end). At `1b27025d` and `9939bee6` it was CHANGES REQUIRED, for the findings below.

- Reviewed: `git diff f976786d 1b27025d` (tip `1b27025d4030fd7194cba4a0f2752436e906dff5`), against `docs/verification/RED-RUNS-REVIEW.md` on `claude/review-red-runs`, by a fresh reviewer.
- Five of the six findings are fixed. Finding 2 is fixed except for one case. Three of the 15 new entries state a cause or a lesson that isn't true.
- What remains is small: one line in the tool with a test, and the text of three entries.

## Blocking findings

### 1. A crash disappears when the same program fails by name on its retry

`scripts/ci/red_runs.py:77-78`. The hosted jobs run a failed program a second time, and both results are in one log. `programs[current] = match[2]` keeps only the last one. If the first attempt crashed or ran out of time, and the second one names a listed function, the crash is overwritten, the program counts as explained, and the run is settled. Shown with a made-up log; none of the real logs has it.

Fix: `if match[2] and programs.get(current, "Failed") == "Failed":`. With that line the crash shows and the 20 self-tests pass. Add this log as a test.

### 2. `click-area-left-the-view`: the lesson says the opposite of what happened

`docs/RED-RUNS.yaml:241`. "What must stay over a GridView or ListView is its sibling, not its child."

- `d696df21` says: "A child declared in GridView stays on the view, not in its content, so the area left the view as it scrolled". `docs/handoff/A1-HANDOFF.md:71` says the same. The fault was to move the area by `contentX` and `contentY` as if it scrolled with the content.
- The fix kept the area as a child of the GridView, with `anchors.fill: parent`. On `main` it still is one.
- The entry also takes four failures of run 51072669356. At its head `729e127f` this area didn't exist yet. It came with `93060bef`, which fixed another cause: a row that arrived took the press away.

Fix, cause: "The click area was moved along with the scroll position. A child declared in a GridView stays on the view and doesn't scroll, so the area slid away, and it lay over the scroll bar." Lesson: "A child declared in a GridView or ListView stays on the view: fill the view with it, and don't add contentX or contentY. When many tests of one program fail together, look for one cause." For the older run, add an entry of its own or say in this one that it had another cause.

### 3. `test-program-too-long`: the table wasn't too long

`docs/RED-RUNS.yaml:273`. The entry says that one large table ran past the time limit, and advises splitting tables.

- In the log of run 51197825468 (job 158134718776) only eight rows ran in each attempt before the 400 s were over. All eight failed at the same check, `h.fileGrid.count() == media.count + 3`. It waits 15 s, and Qt's macro then waits twice as long again before it reports the failure (`QTRY_TIMEOUT_DEBUG_IMPL`), so eight rows take about 360 s.
- `007b84ad` names the reason: "The grid lists its folder only once it is on screen, so the tests wait for that". It moved the table, and it also took that check out of the shared setup.
- Since then the two programs pass in 20 to 28 s each in most logs, and in 92 s at most. Together they are far below 400 s.

Fix, cause: "Each row waited in vain for the grid to list its folder, which it does only once it is on screen. Eight such rows used up the time limit." Lesson: "Wait for the grid's items only in a view that shows the grid. When a program runs out of time, look first for rows that wait in vain." Fix: "The setup no longer waits for the grid, and the table has its own program."

### 4. `work-beyond-the-budget`: no slow machine was involved

`docs/RED-RUNS.yaml:289`. The entry blames "the slower hosted machine" and a time limit.

- The log (run 51279843028, job 158405660163) says `Actual: too-complex`, `Expected: none`. The engine counts its work and refused the document. The other failed row is `document.size() <= kMaxBytes`. Neither depends on time.
- `docs/handoff/C1A-HANDOFF.md:278`: "those documents were over a limit themselves. Later commits have the corrected rows".
- `7a58ebe1` halves the limit and makes the test documents smaller. "The engine does less work for each attribute" isn't what fixed it.
- The work was already counted and compared in this test, so the lesson describes what the failing test did.

Fix, cause: "Two of the test's own documents were over the engine's limits. One was refused as too complex; the other failed the test's own size check." Lesson: "Compute a test document's size and work from the engine's limits, and run the new rows once before the push." Fix: "The documents are smaller."

## The six findings of round 1

| Finding | Result |
| --- | --- |
| 1. Only the first failure of a kind survives | Fixed. Run 50970393246 now shows its size error too. |
| 2. A program that names no function is dropped | Fixed for other programs and for `Subprocess aborted***Exception`. Open for a retry of the same program (blocking finding 1). |
| 3. Cancelled runs and earlier attempts | Fixed. The three earlier attempts without a red job had only cancelled jobs. No job in the logs ran into its time limit. |
| 4. CAME BACK looks at the wrong commit | Fixed. Every pull request run with a listed failure other than a draft has its tested base from the log. An unknown commit gives UNCLEAR and isn't settled. |
| 5. Entries without `fixed_in` | Fixed. Only `draft-by-design` and `machine-stopped` have none. |
| 6. Entries that aren't true | Fixed; the new texts agree with the handoff, the logs and the pull request numbers. |

## Notes that don't block

1. The self-tests don't notice four faults: `open_causes |=` changed to `=` (the last failure alone would then decide; put the unlisted failure first), no fetch in `has()`, a crash or timeout that counts as explained when its program also named a function, and digits kept in the key. The code is right in all four.
2. A job that is cancelled after a test had already failed counts as cancelled, so it isn't read. Of 270 cancelled jobs that ran longer than 8 minutes, 8 have a failure in the log. Two of those runs have no other red job: 50975190817 and 51122969922.
3. Failures that differ only in digits become one, also when the digits are in a function's name. `trace10k` and `trace100k` in `tests/perf_enum_tests.cpp` are such a pair: with the same message, only the first is shown. Replace digits in the message only.
4. The runs are listed by their creation time. A rerun of a run older than `--days` is missed.
5. `watcher-found-the-file-first`: the commit that holds the listing back is `936459d2`. `caf7a25f` comes after it on the same branch, so the result is right.
6. `order-of-the-file-system`: exFAT doesn't list by name, but its order isn't random. "Not by name" would do.
7. `guard-compared-with-old-main` now also takes real size errors, such as 3,304 lines in PR 7. Its cause isn't theirs. From this pull request on such a hit shows as CAME BACK, so nothing is hidden.
8. `machine-stopped` fits any runner's shutdown, a hosted one too, where no window was closed.
9. AGENTS.md: a cloud session can't message the lead, and its handoff is public. Say how it reports a security cause.
10. The pull request's text says that December 22 to 26 has three untraced failures. That holds from the evening of December 22 (19:05 UTC): 61 red runs, 3 NEW. From the start of that day it is 91 red runs and 39 NEW.
11. An earlier attempt has no result of its own in the tool. If it has only a red `ci-ok` beside a cancelled job, it is settled without a word. That is right for a cancelled run. It would be wrong if GitHub reported a job that ran out of time as cancelled; I found no such job. Reading the attempt's own conclusion would settle it.
12. A report line without a function for the last attempt (`a_ui; first attempt: Suite::function`) becomes a `rule check`, and a listed entry can claim it. The program's CTest line still shows the failure, so only the label is wrong.

## Entries checked

All 15 new entries, against their commits, logs and handoffs. True: `property-the-item-does-not-have`, `acted-before-the-grid-settled`, `order-of-the-file-system` (note 6), `windows-macro-as-a-name`, `message-fits-on-the-other-system`, `same-millisecond`, `drag-shorter-than-a-frame` (the drag half is `9c303fce`, before `55aa41d1`), `rule-check-read-a-number-as-a-time`, `rule-check-on-a-changed-old-line`, `keys-off-while-loading`, `class-name-differs-by-system`, `known-gap-of-one-system`. Not true: blocking findings 2 to 4.

Of the changed ones: `drag-with-a-fixed-number-of-moves`, `names-and-widths-in-tests`, `vexing-parse-qrectf` and `wrong-key-for-ticking` (both fixes are in the named merge commits), `ready-without-compiling`, `semaphore-without-count`, `counted-before-given-back`, `copy-race-with-failed-full-detail` and `not-in-no-qtest` have a `fixed_in` that contains the fix.

**AGENTS.md and the decision file** agree with each other, and the decision file replaces the hourly timer by name. A search of the added lines for user names, LAN addresses and machine paths found nothing.

## What I ran

Only Python, git and `gh`; nothing was built. The logs are those of every red job in 314 attempts from December 22 to 26. The tool itself ran in a separate clone, so that its memory stayed out of the shared git folder.

```text
$ python scripts/ci/test_red_runs.py
Ran 20 tests in 1.158s
OK
$ python scripts/ci/pr_guard.py --base origin/main --head-ref lead/red-runs
pr_guard: code=True, 0 error(s)
$ python scripts/ci/red_runs.py --days 3       (first run, exit 3)
47 red runs looked at, 2 causes to trace
$ python scripts/ci/red_runs.py --days 3       (second run, exit 3)
2 red runs looked at, 2 causes to trace
```

Finding 1, `failures()` and `known()` on made-up logs:

```text
## crash, then named failure on retry
    crash-code-differs | test DiagnosticsTests::crashesAreRecorded: x
## timeout, then named failure on retry
    crash-code-differs | test DiagnosticsTests::crashesAreRecorded: x
## named, then crash on retry
    crash-code-differs | test DiagnosticsTests::crashesAreRecorded: x
    NEW | test diagnostics: Exception
the first log with the proposed line:
['test DiagnosticsTests::crashesAreRecorded: x', 'test diagnostics: Exception']
```

The states, one invented listed failure with real commits:

```text
old branch, merged into a main with the fix ['CAME BACK'] settled []
old branch alone ['known'] settled ['1:1']
main ['CAME BACK'] settled []
a commit nobody has ['UNCLEAR'] settled []
guard error with this PR on main ['CAME BACK']
```

Findings 2 to 4:

```text
729e127fd gridClicks: 0      93060befb gridClicks: 1
56/68 Test #56: b1_followup_ui ...................***Timeout 400.03 sec
FAIL!  : B1FollowupUiTests::commandsActOnWhatTheFocusedPaneShows(grid, p1.png) 'h.viewer.imageReady() && h.fileGrid.count() == media.count + 3' returned FALSE. ()
FAIL!  : XmpEngineTests::workStaysInProportion(many attributes) Compared strings are not the same
   Actual   (refusalName(result.refusal)): too-complex
   Expected ("none")                     : none
FAIL!  : XmpEngineTests::workStaysInProportion(spaces for padding) 'document.size() <= kMaxBytes' returned FALSE. ()
```

Faults put into copies of the tool, against the self-tests:

```text
SURVIVED open_causes |= -> =
caught   explained not from FAIL
caught   explained not from report
caught   stopped always False
SURVIVED no fetch in has
caught   130/255 not a stop
caught   merged base ignored
caught   cancelled runs not read
caught   UNCLEAR settles
caught   None hidden by False
SURVIVED digits kept in key
SURVIVED crash only if unexplained
caught   failed download ignored
caught   silent log hidden
caught   exit code 0
caught   earlier attempts skipped
caught   expected before unclear dropped
```

## Confirmation of `9939bee6`

**Verdict: CHANGES REQUIRED**, for one line. Reviewed: `git diff 1b27025d 9939bee6`, by the same reviewer. The four blocking findings above are fixed. The new reading of cancelled jobs opens one gap.

### Blocking: a failed run without a reason can now be settled silently

`scripts/ci/red_runs.py:211`. `red_jobs()` now also returns cancelled jobs that ran for more than 5 minutes. If such a job has no failure in its log, `read_attempt()` leaves it out. But `if not jobs and attempt["conclusion"] in (...)` still sees a job, so the run doesn't get its "unexplained" line either.

A run that failed with only `ci-ok` red beside such a job was NEW at `1b27025d`. Now nothing is shown and the run is remembered as sorted. A `fuzz-smoke` job that runs out of its 20 minutes would look like this if GitHub reports it as cancelled. None of the runs from December 22 to 26 has this shape.

Fix: `if not found and attempt["conclusion"] in (...)`. With it the run is NEW again, an ordinary cancelled run stays quiet, and the 21 self-tests pass. Add this case as a test. The fix is mechanical, so I can confirm it.

Made-up runs, with the job's minutes as the last number:

```text
at 9939bee6
failure [('ci-ok', 'failure', 1), ('fuzz-smoke', 'cancelled', 4)] -> [('NEW', 'unexplained log: no failure found, read it')] settled []
failure [('ci-ok', 'failure', 1), ('fuzz-smoke', 'cancelled', 20)] -> [] settled ['1:1']
with the fix
failure [('ci-ok', 'failure', 1), ('fuzz-smoke', 'cancelled', 20)] -> [('NEW', 'unexplained log: no failure found, read it')] settled []
cancelled [('ci-ok', 'failure', 1), ('viewer', 'cancelled', 20)] -> [] settled ['1:1']
```

### What holds

- **Overwritten crash and digits:** both are right and tested, in either order of the two attempts.
- **Cancelled jobs, on real runs:** 324 cancelled jobs ran or waited for more than 5 minutes. Reading them adds failures in 8 runs, 2 of which showed nothing before. All are failed tests or build errors. None comes from the cancellation itself.
- **Missing logs:** GitHub has no log for 176 of those jobs. 164 never got a machine, and 12 had started. So it is right not to call such a log unexplained.
- **Entries:** the three corrected entries, `watcher-found-the-file-first` (`936459d2` holds the listing back), `order-of-the-file-system`, `machine-stopped` and the guard lesson are true. `focus-taken-back-from-a-dialog` agrees with the log (eight rows, all at the check of the rename dialog's field), with `e1457fb5`, which comes after the failed head, and with `docs/handoff/DIALOG-FRAME-HANDOFF.md:96`.
- **Self-tests:** 21 pass, and they now notice the three faults of note 1 that I ran again. The digits have a test of their own.
- **Private details:** none in the added lines.

### Notes that don't block

1. `click-area-left-the-view`: "the four failures of December 22" is unclear, because the other runs were on the evening of that day in local time. Name run 51072669356 instead.
2. AGENTS.md: "private finding, ask me" helps only if the lead can ask. The same file says that cloud sessions can't be messaged back. Say that the user passes the question on, or how else the lead reaches it.

**APPROVED at `590897e834ee739cb3f9613a864c636a6b28bb05`** (`git diff 9939bee6 590897e8`): line 211 has the fix, the made-up run above is NEW again, all 21 self-tests pass and one fails without the fix, and both notes are applied.
