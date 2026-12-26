# Evidence of batches 14 and 15, and the scope of 1.0: review

**Verdict: APPROVED** at `22bcc944644ee2e1cef466fec42f752bc57174e2`

- **PR:** [dvortsis/glancelot#127](https://github.com/dvortsis/glancelot/pull/127), documents only
- **Reviewed:** `git diff e252d4f1 22bcc944`
- **Reviewer:** a fresh session that wrote none of it. Nothing was built or run for this review except scripts that read documents, logs and result files.

## Blocking

None.

## Not blocking

1. **Old wording that still names the moved features for 1.0.** The new text beside it, or `wave: "1.1"`, corrects each one, so nobody would build them for 1.0.
   - `docs/WORK-QUEUE.yaml` 2018 (B8B): "one file per tool call in 1.0"
   - `docs/WORK-QUEUE.yaml` 2499 (SETTINGS-SEARCH-FEEDBACK): "VIS-9, the 1.0 part"
   - `docs/WORK-QUEUE.yaml` 1393 (the split parent B8): "1.0 splits it: ... B8b tool slots (META-10)"
   - `docs/audit/2026-12-21/REMEDIATION_ROADMAP.md` 159: `SettingsSearchTests` stands before "and for after 1.0"
2. **B2-SLIM-B names a merged PR.** The row (`docs/WORK-QUEUE.yaml` 1876 to 1888) is `implementing` with `pr: 100`. The work under way is PRs 106 and 125. The branches are named.
3. **COPY-DURABLE is "Stacked on PR 106"** (2229), but its `depends` (2232) has only B2-SLIM-A, not B2-SLIM-B.
4. **New rows and the new rule.** `docs/decisions/2026-12-25-scope-and-build-rules.md`, rule 2, lets a new finding into 1.0 only for data, crashes, security or everyday use. SOURCE-CACHE-DEFAULT (2712), HARDENING-CHECK-POLISH (2748, "Low priority") and ADAPTIVE-WAIT (1729, "Optional for 1.0") are in wave 5. Move them to 1.1, or say why they are in.
5. **The figure for moving to another drive is from a stand-in.** The decision says 69 percent. In the handoff of PR 106 a rename was made to fail on one and the same drive, with other builds running. Half a sentence would say so.
6. **REQUIREMENTS.md records only external tools.** The PR's description says that it says the same as the roadmap and the queue about all four features. It names META-10 and not the other three, which have no requirement row of their own. PERF-06 (line 48, M3-M6) still asks for "tiled/scaled decode where supported", which can be read as LARGE-PHOTO-MEMORY. A few words in the amendment would settle that.

## What was checked

**Scope.** The roadmap, the queue and the decision agree on the four features, and REQUIREMENTS.md agrees on external tools (the amendment and the META-10 row; see note 6 for the others). All four rows have wave 1.1. No 1.0 row depends on a row that is 1.1. The only rows that depend on one of the four are 1.1 themselves.

**Queue.** It parses, with 219 rows, no ID and no key twice, and no unknown dependency. No row was removed. The branch and PR number of every new or changed row match GitHub. The requirement IDs of the new rows exist. ABOUT-PAGE is under way before DIALOG-FRAME has landed.

**Evidence.**

| | Batch 14 | Batch 15 |
| --- | --- | --- |
| Windows, list and README | 100 of 100, 2795.56 s | 106 of 106, 2885.12 s |
| Docker, list and README | 98 of 98, 1600.73 s | 104 of 104, 1948.97 s |
| QTest files, counted again | 4151 passed, 2 failed, 138 skipped | 4502 passed, 2 failed, 139 skipped |
| Skipped rows of `b1_followup_opened_ui`, run in the four other programs | 116 | 116 |

- Every Windows line, and batch 14's Docker lines, have the same test and time in the log of the gate run. The logs say "0 passed only on a retry".
- The gate runs and the hosted runs were on the heads that the READMEs name, and all their jobs that ran are green.
- The two failures are both in `budget_selftest_strict`.
- Both Docker lists hold the Windows tests without `docker_start` and `reference_pin_native`.
- Run 51821162030 was on `88ae0c87` and ended with a shutdown signal during the tests, as the README says.
- All six merges are without a conflict or an addition by hand (`git show --remerge-diff` is empty). The other commits of the two batches change what the READMEs say.
- PR 78 landed at `33ffbc7c`, which its review approved. Its last commit changes only the handoff, which this PR brings.
- The review documents and probes are the same files as on their review branches.

**Links.** Every link in the changed Markdown files points to an existing file. Most paths in the queue that don't exist yet are results that rows still have to deliver. One is an older gap: `EN-09-REVIEW-R3.md` (1235).

**Checks.** `pr_guard.py` reports no errors, and `guard` and `ci-ok` are green on this head.

## Not verified

- Batch 15's Docker part on the Linux machine: there is no run to compare with, and the log names no commit. The README says both. The hosted `linux-viewer` job passed on the same head.
- Why the runner stopped in run 51821162030. The log shows only the signal.
- The measurements inside the filed reviews were read, not repeated.
