# CI usage: review of PR 107

**Verdict: APPROVED**

- **Reviewed:** `0f11a152cf00e80acdd131a7683e51bc241b5ba3` against `a3df49fc`, by a fresh reviewer who wrote none of it.
- **Result:** what a merge needs is not weaker. For a given event and base, no input makes `ci-ok` green for a code pull request whose long jobs didn't pass on that head, except the existing `ci-known-red` label. L6 is an older gap. Nothing blocks. M1 and M2 need a follow-up by the lead.

## Findings

### Blocking

None.

### Medium (follow-up, not blocking)

**M1. WAVE0-EXIT check 2 can now pass without proving anything.** The row in `docs/WORK-QUEUE.yaml` asks for "a red ci-ok run from a throwaway draft PR that breaks one folder_grid assertion". After this change a draft with code is always red, and `folder_grid` doesn't run on it. Change it to a pull request marked ready, and ask for the failed `folder_grid` test in the run.

**M2. "Also red on `main`" has no fresh evidence between Sundays.** AGENTS.md and the `ci-known-red` comment in `build.yml` accept a failure that is also red on `main`. Two of the last 12 runs on `main` were red only in `linux-viewer` (`failed_open_ui`, runs 51410600194 and 51491616238), and the first came right after PR 76, whose own `linux-viewer` was green. Runs after a merge therefore did find intermittent faults. The full suite also can't be started on `main` by hand: a manual run is only the fuzzer, and rerunning a push run skips the long jobs again.

Smallest fix, which also covers L1: a boolean `suite` input for `workflow_dispatch` that runs `core`, `viewer` and `linux-viewer` instead of the fuzzer. The check name stays `no-merge-check`. Until then, name a failing run of another pull request, or the fix PR, as the evidence.

### Low

- **L1. Caches after a key change.** The weekly run is enough while the keys stay the same: pull requests that read `main`'s caches also keep them in use, and if a quiet week lets one expire, the Sunday run saves it again. After a change of `cmake/TiffSources.cmake` or the Qt version, `main` has no new cache until Sunday, so each pull request downloads its own copy (about 5 MB for TIFF, 240 to 330 MB for Qt). This costs time, not correctness. The M2 input, started once after such a merge, fixes it.
- **L2. The decision record says a little too much.**
  - "`ci-ok` is red on a draft": not for a draft with only documents, which is green. GitHub and `scripts/lead-merge.ps1` refuse to merge any draft, so nothing gets through.
  - "Every head that is merged and changes code still needs a green `viewer` and `linux-viewer`", and the `build.yml` comment "main holds only heads whose pull request passed the long jobs": a `ci-known-red` merge is the exception.
  - "A merge needs a head that contains the code of `main`": `scripts/lead-merge.ps1` doesn't check this for pull requests with only CI tooling. Two of them can land untested together, and now only the Sunday run would show it.
- **L3. The Sunday run shares its concurrency group with pushes to `main`.** GitHub keeps one waiting run per group, so a later merge can displace a waiting Sunday run, and the runs after a merge wait while it runs. Add `github.event_name == 'schedule'` to the condition that gives a manual run its own group.
- **L4. Rerunning a draft's run doesn't help.** It replays `draft: true`, so it stays red. If the ready run is still going, the rerun cancels it. If the ready run has finished, the rerun hides its green result. It always fails safe. One sentence in AGENTS.md would save time: start again with `gh pr ready --undo` and `gh pr ready`, never by rerunning the draft's run.
- **L5. `-f hosted=true` also queues the authoritative gate** on the PC, for whatever branch is named. `docs/CI-GATE-RUNNER.md` says "also starts", which is true but easy to miss.
- **L6. A changed base branch starts no run (older than this change).** `guard` decides "only documents" against the base at the time of the event. A stacked pull request that only adds documents to its parent gets a green `ci-ok` and keeps it when its base becomes `main`, even if it then carries code. `scripts/lead-merge.ps1` reads the files again and asks for `local-gate`, and for a green `linux-viewer` or "Docker passed", so it is mostly caught. After such a change, push or switch the pull request to draft and back.

### Order of merging

- `scripts/lead-merge.ps1` counts this change as code when it looks for drift. If it lands before a batch that is already gated (PR 102), that batch must merge `main` and be gated again. **Merge the gated batch first.**
- Mark that batch ready before this change lands. Afterwards, marking it ready starts the long jobs again on a head that already passed them.

### Further savings (notes)

- **Let the long jobs wait for a green `guard`.** With a failed `guard`, `ci-ok` is red whatever they do, and rerunning `guard` reruns them too. The reason in the comment on `core` (compile feedback for a draft) no longer applies to them. This saves up to about 70 minutes each time.
- **Let the long jobs wait for `core`.** It takes about 2 minutes, and a core failure makes `ci-ok` red as well. A core failure under `ci-known-red` would then need thought, because skipped jobs are never accepted.
- **Stop at once on return to draft.** `gh pr ready --undo` doesn't stop running long jobs; the next push does. The `converted_to_draft` event would, at the price of one short run.

## What was checked

**Method.** A script read the `if:` lines and the Decide step from `build.yml` at the reviewed head, evaluated the conditions for each event, and ran the real shell text with a fake `gh`.

| Event | `core` | `viewer` | `linux-viewer` | `fuzz-smoke` | `ci-ok` |
| --- | --- | --- | --- | --- | --- |
| Draft, code | runs | skipped | skipped | skipped | **red** |
| Draft, parser code | runs | skipped | skipped | runs | **red** |
| Draft, only documents | skipped | skipped | skipped | skipped | green |
| Ready, code | runs | runs | runs | skipped | green if all pass |
| Ready, only documents | skipped | skipped | skipped | skipped | green |
| Push to `main` | runs | skipped | skipped | skipped | green if `core` passes |
| Sunday | runs | runs | runs | skipped | green if all pass |
| Manual run | skipped | skipped | skipped | runs | not run, other name |

| Case | `ci-ok` |
| --- | --- |
| Draft, `ci-known-red`, attempt 2 | red |
| Draft, `core` failed | red |
| Draft run cancelled while `guard` runs | red |
| Ready, `viewer` failed | red |
| Ready, `viewer` failed, `ci-known-red`, attempt 1 | red |
| Ready, `viewer` failed, `ci-known-red`, attempt 2 | green with a warning, as before |
| Ready, `linux-viewer` cancelled, `ci-known-red`, attempt 2 | red |
| Ready, `viewer` skipped, `ci-known-red`, attempt 2 | red |
| Ready, `guard` failed, the rest green | red |
| Push, `core` failed or cancelled | red |
| Sunday, `viewer` failed, or both long jobs skipped | red |

**Sweep.** 2,800 inputs: every result of the three build jobs with a passing `guard`, and every result of `guard` and `fuzz-smoke` with builds that would otherwise pass. Pull requests were green without all three builds in 28 cases: 14 through the label on attempt 2, and 14 with `code` not `true` and all builds skipped. Four of those have an empty `code`, which `pr_guard.py` never writes when it passes; the line is older than this change. No draft with code was green, and nothing was green with a failed `guard` or a wrong `fuzz-smoke`.

**Order of events** (read, not run)

- **Marked ready while the draft run is going:** same group, so the draft run is cancelled and the ready run decides.
- **Back to draft after a green run:** the green check stays, but it is for that exact head, and a draft can't merge. Marking it ready runs everything again.
- **Schedule:** the event has no pull request, so `pr_guard.py` reports `code=true` and the whole suite runs.

**Skipped checks.** Branch protection requires only `ci-ok`, `fresh-review` and `local-gate`, for administrators too. `ci-ok` uses `always()`, so only a manual run skips it, under another name. A skipped `viewer` or `linux-viewer` is not a required check.

**`scripts/lead-merge.ps1`.** Its two selection lines were run on made-up check lists:

| Runs on the head | `linux-viewer` accepted | `ci-ok` read as |
| --- | --- | --- |
| Draft only | no | red |
| Draft, then ready and green | yes | green |
| Draft, then ready and queued | no | red |
| Ready and green, then the draft run again | no | red |
| Draft, then ready and failed | no | red |

**Live.** PR 107 is itself a draft on this head: `guard`, both `core` jobs and `fuzz-smoke` passed, `viewer` and `linux-viewer` were skipped, and `ci-ok` was red (run 51726680585).

**`windows-gate.yml`.** On a push `inputs.hosted` is empty, and `null == true` is false in GitHub's expressions, so the job is skipped. No job needs it.

**Other uses of `ci-ok` on `main`.** No script or runbook uses it. WAVE0-EXIT check 1 needs `lead-windows-gate`, which doesn't change. Earlier decision records still describe CI on every push; they are history, and the new record replaces them.

## Not verified

- A real ready, Sunday or `hosted=true` run of the new workflows: no run was started for this review.
- The minutes in the decision record. The run counts and averages do add up to its 91 %.

## Round 2

**Verdict: APPROVED** at `6590810123e6cc449038b5b84ebb906ae4e4040b`. Only `0f11a152..65908101` was reviewed. M2, L1, L2 and L3 are fixed, and `converted_to_draft` is in. The lead takes M1 in the next queue update, and the merge order is settled, because this lands inside PR 102's batch.

The conditions, the job name, the concurrency group and the fuzz step were read from the new `build.yml` and evaluated or run for each event:

| Event | `core` | `viewer`, `linux-viewer` | `fuzz-smoke` | Last job | Group |
| --- | --- | --- | --- | --- | --- |
| Push to `main` | runs | skipped | skipped | `ci-ok` | branch |
| Sunday | runs | run | skipped | `ci-ok` | its own |
| Draft, `converted_to_draft` included | runs | skipped | if the parser changed | `ci-ok` | PR number, cancels the running run |
| Ready | runs | run | if the parser changed | `ci-ok` | PR number, cancels the running run |
| Manual | skipped | skipped | runs (long) | `no-merge-check`, skipped | its own |
| Manual, `suite=true` | runs | run | skipped | `no-merge-check`, skipped | its own |

- **Manual run without `suite`:** the same as before, so the release step in `docs/RELEASING.md` still holds.
- **`inputs.suite` on other events:** empty, so it changes nothing.
- **Return to draft:** the new run cancels the long jobs, and `ci-ok` is red for a pull request with code. One with only documents stays green, as the decision record now says.
- **Decide step:** unchanged, byte for byte. The round 1 cases and the 2,800-input sweep gave the same results: no draft with code is green.
- **Texts:** the changed sentences in AGENTS.md and the decision record are true.

Two notes, not blocking:

- In AGENTS.md, the new sentence about a fresh result on `main` stands between "First rerun the failed jobs" and "If it stays red", so "it" can be read as `main`. Move it to the end of the paragraph.
- A `suite=true` run started on a pull request's branch adds its own `linux-viewer` result to that head, and `scripts/lead-merge.ps1` reads the newest. The result is a true one for that head, and `ci-ok` is still needed, so nothing gets weaker. Start it on `main` only, as the documents say.

**Not verified:** no real `suite=true` or `converted_to_draft` run was started. The head has no run of its own (`[skip ci]`), so the batch's run is the first real one.
