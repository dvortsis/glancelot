# Review: the records of batch 19

**Verdict: APPROVED.** Nothing in this pull request is wrong in a way that misleads, and I found nothing private in it. The notes below can wait for the next bookkeeping change.

| | |
| --- | --- |
| Pull request | 168, `lead/evidence-19` |
| Reviewed | `git diff origin/main...025804f3a1e0ab0bed0571e5cef3ac8293a689f3`, with `main` at `0052c1b7`, and each of the nine commits for private content |
| Reviewer | Fresh context, wrote none of it |
| Method | Reading, comparing with the logs and with GitHub, and small Python checks. Nothing was built |

## The gate's numbers

I compared every test in the three lists with the logs, not only ten.

| Run | In the log | In the files |
| --- | --- | --- |
| 53125707778, Windows | 121 of 121, 4009.77 s, no test twice | The same, all 121 lines |
| 53115724889, Linux | 117 of 118, 3346.80 s. Only `fs_watch_budget` failed, with a maximum of 292 ms | The same, all 118 lines |
| 53137578094, Linux | 118 of 118, 2464.47 s | The same, all 118 lines |

- All three logs, and the hosted run 53107128194, name `a38fd11a52b24b78d94f6531a0075d61f3372e5c`. All jobs of the hosted run passed; its times and its 162 and 211 skips fit too.
- The result files add up to 5771 passed, 2 failed and 166 skipped, as the summary says.
- The comparison of the two Linux runs is right: 62 programs, 1.01 to 3.00 times as long, and half of them at least 1.22 times.
- The heads that `fresh-review` names are all in `a38fd11a`. All links of the summary lead to a file.
- Not compared with logs: the table "Before the gate", and the passed tests of the two hosted jobs.

## Private content

- I searched everything that the nine commits add, also what a later commit takes out again, and the commit messages: user and machine names, network addresses, local paths, e-mail addresses, tokens, and encoded thumbnail paths. None found. Paths and addresses in the results are `<temp>`, `<runner>` and `<file>`, this computer's own loopback address, or made-up names in the tests.
- I read the review documents that are added. Findings that went to the lead are only mentioned in them, not described.

## Queue

It parses, its 244 ids are unique, and every dependency exists. The states that changed fit the pull requests. Each row that became `done` is on `main` with a review and this gate. After the last review of D1B (`6fbfd34c`) came only a merge of `main` without anything resolved by hand, a longer time limit for one test, and the handoff.

## Causes of red runs

- The self-test passes (21 tests). Each new example is found by its own entry and not by an earlier one, and the failure in the log of run 53115724889 by the entry for the slow period. Four of the five patterns fit their cause. The fifth is too wide, see note 5; what keeps that harmless is the next point.
- **The two entries with `fixed_in: "0052c1b7"` and no fix** are explained, in the entries and in the header, and harmless: on any code that has batch 19, the tool says CAME BACK, so somebody looks. See note 5 for older branches.

## AGENTS.md and the decisions

- The new sentence is in the right place and contradicts nothing. It is also true: `scripts/lead-merge.ps1` deletes the branch, and pull requests 153 and 155 were closed in that second and had to be opened again.
- The decisions are short and plain, and fit AGENTS.md but for note 7.

## Notes, none blocking

1. **Summary of the gate, "Slower than in batch 18".** `thumbnails` is missing. It took 2.2 times as long in the second run, more than `animation_stream` with 2.1. Name it too.
2. **Four rows are behind their pull requests:** `BACKGROUND-PRESET-KEEP` (150), `EXPORT-QUESTION-TIMING` (142) and `CONTRAST-AFTER-E6` (143) say `ready`, and `CLOSE-CLEAN-SLOW` (151) says `planned`. All four are in batch 20, whose queue already has them as `implementing`, so this ends when it lands.
3. **`D1B`, `state_note`.** "Animation frames and TIFF pages keep their own colour profile today … convert them too" is out of date: D1B converts them (`src/worker/animation_reader.hpp:284`).
4. **`COPY-DURABLE` is `done`, but its acceptance asks for measured times.** The note says that they are still to be measured. Give that a row or a runbook, or it will be forgotten.
5. **`docs/RED-RUNS.yaml`, `a-window-test-without-a-screen`.** The pattern fits every plain failure of `recovery_process`. In ten older logs that it matches (some are copies of the same run), only one is the run over SSH. The others failed for other reasons, for example "No-resume launch changed original namespace". On code with batch 19 the tool asks again. For a test machine's log of an older branch, or a pull request that is stacked on one, it says "known" and names the wrong cause. So look at such a failure by hand until those branches have `main` in them. Better: let the tool read the line "Recovery process verification FAILED: …" that the test prints, and match that.
6. **AGENTS.md, the new sentence** is hard to read ("as its base `main` as the new base"). Clearer: "Before a batch is merged, the lead changes the base of every open PR that is based on the batch's branch to `main`."
7. **The decisions are in one file,** and AGENTS.md asks for one file for each. There is a precedent (`2026-12-25-lead-build-decisions.md`), so either is fine, but the rule could say so. `docs/decisions/README.md` also asks for the reason, which most lines leave out.
