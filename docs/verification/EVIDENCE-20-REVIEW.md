# Review of the records of batch 20 (PR 178)

**Verdict: APPROVED.** Nothing blocks. Note 1 is worth fixing before the merge, because the tool gives a wrong answer without it.

| | |
| --- | --- |
| Head | `675bd461a43af40dbe954ef7f22b52f470c1e337` (`lead/evidence-20`) |
| Base | `05e557d0a7d8e621a63ef8f685db22c25c0471e0` (`main`, batch 20) |
| Method | Reading, `git`, `gh` and small Python scripts. Nothing was built or tested. The reviewer wrote none of it |

## Blocking

None.

## Notes

1. **`docs/RED-RUNS.yaml:466-471`, one entry with two fixes.** `fixed_in` is `440bb677`, the fix of the culling test. The test for hidden items, added to the same pattern, was fixed by `956a79a5`. `lead/integrate-21` has the second commit and not the first. If that test turns red there again, the tool takes it for known and doesn't say CAME BACK. Give the hidden items an entry of their own with `fixed_in: "956a79a5"`.
2. **`docs/WORK-QUEUE.yaml:18-21`, three holds are out of date.**
   - `TEST-MACHINE` still says "one gate machine works at a time". The new decision ends that.
   - `B3-FOLLOWUPS` and `DETACHED-KEYS` are 1.1 now, so they need no hold.
3. **`docs/decisions/2027-01-01-both-gate-machines.md:9-18`, the comparison leaves something out.**
   - Batch 19 had two Linux runs. The table uses the second. In the first, `fs_watch_budget` missed its budget (27.8 s) and `folder_grid` took 370.6 s. Say "second run".
   - "The speed tests are as steady as before" is more than one run can show. "In this run they took about as long as before" is what the data has.
4. **The same file, line 19, the longer build.** That the rest is mostly the build is right: from the logs, 41 to 49 minutes on Windows and 37 to 50 on Linux. But batch 20 also has 9 % more build steps on Windows (1990 instead of 1829). Name that beside the other machine as a possible reason.
5. **`AGENTS.md:9`, "each pushed state of the code".** Every commit is pushed, work in progress too, so read literally each of them has to be compiled. Meant is the head that is reviewed. Suggestion: "The reviewed head is compiled once before its review counts". It could also say who starts that run.
6. **`AGENTS.md:100`, "`src/worker` or what it includes".** In batch 20 the trouble came from what a linked file called (`src/app/asset_group.cpp`), not from an include alone. "Or a file that the decoder links" would cover that.
7. **`docs/decisions/2026-12-25-gate-machines.md:8`** still says that the machines are not meant to run at the same time. One sentence with a link to the new decision helps whoever reads only that file.
8. **`docs/RED-RUNS.yaml`, wide patterns.**
   - Line 564 takes every compile error with the word `Again`, in any file. Add `restart_report\.cpp`.
   - Lines 597, 613 and 621 take any failure of the program when the log names only the program. Lines 605, 629 and 637 take any failure of that test function. On a commit that has the fix, the tool still says CAME BACK. On an older one, another fault would pass as known.
9. **`docs/WORK-QUEUE.yaml:1337`, `1702` and `1901`.** RAW-DATES, FILE-SAFETY-02 and E1B are in batch 21 or 22, but their rows still say `implementing`. Commit `ba0f56c4` leaves lines alone that open branches change, so this is on purpose. Set them when those batches land.

## What was checked

**Private things.** Every added line was searched for network addresses, user and machine names, local paths, e-mail addresses, tokens and encoded paths, base64 and percent-encoded ones included. The result files have only `<temp>`, `<runner>`, `<file>` and made-up test paths.

**Numbers, all right unless a note says otherwise.**

| What | Found |
| --- | --- |
| Head and merge | All three runs ran on `aaa37163`, which is the head of PR 167; merged as `05e557d0` |
| Windows gate | 129 of 129, 4496.93 s, "0 passed only on a retry", 127 minutes |
| Linux gate | 126 of 126, 2765.71 s, 96 minutes |
| Hosted | 129 in 3770.71 s, 127 in 2153.19 s, all jobs green |
| QTest totals | 6146, 2 and 167 skipped on the gate; 6151, 2 and 162 hosted Windows; 5901, 2 and 211 hosted Linux |
| New skip | Only `aLinkedSidecarIsNotFollowed`, and it passed in both hosted jobs. No skip of batch 19 is gone |
| The two failures | Both in `budget_selftest_strict`, as said |
| Times against batch 19 | Median 1.010 on Windows and 1.0045 on Linux (against its second run); both named programs as in the table |
| New programs | Eight: 433 s on Windows, 273 s on Linux |
| Kept files | 27.2, 13.3, 26.2, 8.4 and 2.7 seconds are in the handoff of KEPT-FILES-CLEAR, in its newest form on `claude/kept-files-single-speed` |
| Before the gate | Run 53177755735 was red only in `theDecoderStaysSmall`, on both systems. The targeted results agree with `BATCH-20-REVIEW.md` and the handoff of KEPT-FILES-CLEAR where these name them |

**Rules.** The third new rule (`[skip ci]` before `gh pr ready`) is clear. Both machines at once fits "one run at a time on each" and "they need not be on at the same time" in `AGENTS.md`.

**Red runs.** `test_red_runs.py` passes, 21 tests. No example fits two entries. Both forms of `theDecoderStaysSmall` in run 53177755735 are recognised. All commits under `fixed_in` of the new and changed entries exist, and their subjects fit.

**Queue.** The packets marked `done` are on `main`. The six rows that this PR sets to `integration` or adds with it (A7A, E5-REQ, KEPT-FILES-SINGLE-SPEED, C2A, SHOWN-FILE-IDENTITY, B8A) are in the branch of batch 21 or 22. Rows with that state from before weren't looked at. CONTRAST-AFTER-E6 stays open, as the evidence says. All dependencies exist, and no 1.0 row depends on one that moved to 1.1.

**Filed reviews.** All 20 are equal to the versions on their `claude/review-*` branches, apart from line endings. The links in the new decisions and the evidence work.

## Not verified

- The logs of the targeted runs, which are only on the test machines.
- "That cost 20 minutes" in `docs/decisions/2027-01-01-build-before-review.md:11`.
