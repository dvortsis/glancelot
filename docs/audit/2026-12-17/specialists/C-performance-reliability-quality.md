# Specialist C: performance, reliability and quality

Audit GLANCELOT-AUDIT-2026-12-17. Specialist C (Claude Opus 5.5 subagent). Read-only.

## 1. Baseline, mode and scope

- **Baseline:** `main` at `15a8fe838ef0697fc3b33ceaf24c2a9b9508939c`. Open-PR heads as listed in BASELINE.md. Clone: the scratchpad `audit-clone`, with all remote branches fetched.
- **Execution mode:** in-development, unfinished build (Phase 3). There is no release and no tag. The version is `0.1.0`.
- **Assigned IDs:** 10, 18, 19, 20, 22, 23, 24, 25, 26, 35, 40, 41, 48, 55.
- **Inspected:**
  - `tests/` (61 files) and `cmake/*Tests.cmake`, `cmake/TestLabels.cmake`.
  - `.github/workflows/build.yml` and `windows-gate.yml`.
  - `docs/TESTING.md`, `docs/PERFORMANCE-STRATEGY.md`, `docs/verification/PERF-MEASURE-01.md`, `docs/verification/ALPHA-CHECKPOINT.md`.
  - `docs/REQUIREMENTS.md` (SYS-02, SYS-03, SYS-05, PERF-01 to PERF-06), `docs/WORK-QUEUE.yaml`, LEAD-PLAN sections 7 and 9, `docs/SUPPORTED-CAPABILITIES.md`, `AGENTS.md`.
  - Source: `src/app/{settings_file,settings_recovery,thumbnail_service,io_scheduler,decode_cache,viewer_controller}.cpp`, `src/worker/main.cpp`.
  - PR branches: PR 28 (`claude/rel-01-provenance`), PR 26 (`claude/e1-resource-ledger`), PR 7 (`claude/a1-perf-enum`), and the review branch `claude/review-a1` (A1-REVIEW-R3).
  - GitHub Actions history (section 2).
- **Excluded:**
  - No local build or ctest; the environment rules forbid it.
  - Function-level root causes of hosted-CI test failures. The hosted logs do not contain them (C-07).
  - `display_manager.cpp` and the B1 PRs (13, 14, 16), beyond resource limits. Data safety in B1/B2 belongs to B.
  - Security of parsers, which belongs to D. Test coverage of parsers is covered here.

## 2. Commands and E1 evidence (GitHub Actions, read-only)

| ID | Command | Result |
| --- | --- | --- |
| E-C01 | `gh run list -R dvortsis/glancelot --limit 200 --json databaseId,workflowName,headBranch,headSha,event,status,conclusion,createdAt,attempt` | 200 `Build and test` runs, 2026-10-23T03:17Z to 2026-11-12T23:26Z: 168 success, 19 cancelled, 13 failure |
| E-C02 | `gh pr checks 28 -R dvortsis/glancelot`; `gh run view 43328851635 -R dvortsis/glancelot --log-failed` | `viewer` failed (31m37s). `provenance_configure` failed both attempts of `--repeat until-pass:2` (log lines 1619 and 1690): `FAIL: vendored_release: output names "not the root of its own"`. The other 46 checks are ok. 50 of 51 tests passed |
| E-C03 | `gh run view <id> --log-failed` for the 12 other failed runs | Failing tests per run (table in section 5, ID 48) |
| E-C04 | `gh run view <id> --log` for the 50 green runs since 2026-11-05T07:00 (the retry policy, `a5f8a66`) | 42 of them ran `viewer`. 4 carried a hidden failure: `folder_grid` advisory-red in 42025057869, 42055560329 (main `88b14dc`) and 43327532509; `resource_ledger` failed then passed on retry in 43328658766 (PR 26) |
| E-C05 | `gh run list -R dvortsis/glancelot --workflow windows-gate.yml --limit 100` | Only 2 runs ever, both failures: 39870526245 (`c4e0829`) and 39874250713 (`f033070`), 2026-10-22 |
| E-C06 | `gh pr view 28 --json body,comments` | The PR body states that the full offscreen Linux suite ran before handoff. That is an implementer claim, not CI evidence |
| E-C07 | `gh api repos/dvortsis/glancelot/actions/workflows` | Two workflows: `Build and test`, `windows-gate` |

Note on E-C04: `--repeat until-pass:2` prints the first failure and then the pass. In the runs above, the first `resource_ledger` attempt took 37.56 s and the retry 0.26 s.

## 3. Summary

The test portfolio is large, with 52 CTest suites on `main` and about 950 `QTRY_*` waits. It has strong data-safety fault injection: simulated full volume, ReplaceFileW partial failure, `subst`, and junctions. Its discipline is good: fail-before evidence, a guard against new fixed sleeps, and `RESOURCE_LOCK`s.

The weakness is the **gate around the tests**, not the tests themselves:

- The only authoritative gate is broken. Its runner is offline, and `MAIN_CHECKOUT` points at a deleted path; see D.
- The hosted job treats **seven whole suites as advisory**, because `budget` is a per-binary label.
- The hosted job retries every test once. Flakes therefore become invisible: they turned up in 4 of 42 green runs.
- Hosted logs carry no QTest function-level output, so CI failures cannot be triaged.

On release qualification:

- No milestone evidence commit exists yet. That is planned for Phase 4.
- Soak, fuzzing, sanitizers, physical runbooks and the clean-machine install are all unbuilt. That is planned F4–F6, and nothing claims otherwise.

Performance:

- Performance budgets are well specified (`PERFORMANCE-STRATEGY.md` section 3), but **none has a qualifying measurement**.
- The only baselines are smoke-fixture replays. Their raw data lived in ignored `.cache/` folders that were deleted with the checkout.

Reliability design is sound and evidence-backed:

- Atomic settings (`QSaveFile`) with `.bak` last-good.
- Bounded thumbnail queue and IPC.
- Decoder deadlines and crash replacement.

Development-state backup is the clearest operational failure. The push cadence rule, and gate evidence kept local until merge, caused the loss of B1 round 2.

**PR 28 verdict:** a defect in the new test. It is deterministic on the hosted Windows runner, not a flake, and not a product regression. The product behaviour it checks (a vendored release configure fails) passed. Only the message-substring match failed. The most likely cause is CMake reflowing the long `FATAL_ERROR` text (E4).

## 4. Findings

### C-01: Seven suites, including the grid-delete UI suite, have no blocking CI coverage while the authoritative gate is down
- **Primary audit ID / related IDs:** 10 / 40, 48, 37 (D), 07 (D).
- **Type / severity / confidence / evidence class:** Validation gap and blocker / P1 / high / E1 + E2.
- **Affected:**
  - Every PR. On Windows the suites are `folder_grid`, `input_ui`, `fs_watch`, `fs_watch_budget`, `cache`, `window_slots` and `recovery_controller`. PR 7 adds `perf_enum`.
  - The full Linux viewer suite (all platforms).
- **Observed condition:**
  - `cmake/TestLabels.cmake:120-130` labels whole binaries `budget`. `.github/workflows/build.yml:66-70` runs `-LE budget` as blocking and `-L budget` with `continue-on-error: true`. So every functional assertion in those seven binaries is advisory on hosted CI. That includes `folder_grid`'s delete-batch, partial-failure and Stop cases (74 functions per A1-REVIEW-R3).
  - The `core` jobs build with `GLANCELOT_BUILD_VIEWER=OFF` (`build.yml:49`) and run only 5 tests. No hosted job runs the viewer suite on Linux.
  - The only blocking enforcement was the local tester and `lead-windows-gate`. That gate has run on GitHub twice, both red (E-C05). Its runner is offline and `windows-gate.yml:81` points at the deleted checkout.
  - E-C04: `main` push `88b14dc` (PR 9 merge, run 42055560329) went green with `folder_grid` failing in the advisory step. The tester's gate on `70d864e` had passed 54/54 (`docs/verification/integrate-pr9-2026-11-05/`).
- **Expected condition and source of expectation:**
  - AGENTS.md line 16: the full gate decides done.
  - `docs/TESTING.md`: "These subsets do not replace the full suite."
  - SYS-05: CI coverage.
  - A timing budget should not disable the functional checks that share its binary.
- **Evidence:** E-C01, E-C04, E-C05, `build.yml:49,66-70`, `cmake/TestLabels.cmake:120-130`.
- **Impact, likelihood, preconditions:** With the gate down, any merge of PR 7, 12 or 13–16 has no blocking check of grid selection or delete UI, filesystem-watch correctness, or window-slot locking. Those are the areas these PRs change. The likelihood of an undetected regression is material, because A1 rewrites `PhotoGrid.qml` and the model.
- **Root cause:** The label is coarse. Timing assertions are mixed into functional suites. The authoritative gate is a single machine-bound path with no fallback.
- **Simplest recommended remedy:**
  - Split the timing assertions into separate `*_budget` test binaries or test-function filters, for example a second `add_test` with QTest function arguments. The functional part of each suite then becomes blocking on hosted CI.
  - Until that is done, make the hosted `-L budget` step blocking for non-timing failures. Alternatively, require a recorded `local-gate` status before any merge, and freeze merges while the gate is down.
- **Alternatives and tradeoffs:**
  - Relax budgets on hosted runners with an environment multiplier. Coverage stays, timing signal is lost.
  - Add a Linux viewer job: Docker build or `ubuntu` with Qt. It costs about 20 minutes of CI.
- **Dependencies, effort:** Restore the gate first; D owns that. Splitting is S–M (test registration only).
- **Acceptance criteria:**
  - `ctest -N -L budget` lists only timing-only tests.
  - `folder_grid` functional cases fail the hosted `viewer` job when broken. Prove it with a mutation.
  - At least one blocking Linux viewer-suite run per PR.
- **Recommended disposition:** Fix before dependency: before merging PR 7, 12, 13, 14 or 16.
- **Limitations:** Which `folder_grid` functions failed in the three advisory reds is unknown (C-07).

### C-02: The retry-once policy hides flakes; PR 26's `resource_ledger` failed and went green
- **Primary audit ID / related IDs:** 48 / 10, 20, 25.
- **Type / severity / confidence / evidence class:** Validation gap / P2 / high (observation), low (cause) / E1 (observation), E4 (cause).
- **Affected:** PR 26 (`claude/e1-resource-ledger` @ `5ff64cf`, E1 resource ledger, draft, unreviewed). The policy affects every PR.
- **Observed condition:**
  - `build.yml:67`: `--repeat until-pass:2`.
  - Run 43328658766: `resource_ledger` failed after 37.56 s, then passed in 0.26 s, and `ci-ok` was green.
  - The test uses `QTRY_*_WITH_TIMEOUT(…, 10000)` on reclaim and pressure signals from the ledger's own thread (`tests/resource_ledger_tests.cpp:271-367` on that branch). A 37 s failure fits several 10 s waits expiring. That points to a timing-dependent reclaim or notify path, possibly in product code.
  - Across all green runs since the policy began, 4 of 42 that ran the viewer carried a hidden failure (E-C04).
- **Expected condition:** A test that passes only on retry is reported and triaged. AGENTS.md line 79 treats known flakes explicitly, with a label and a fix PR.
- **Impact:** A race in the new aggregate memory ledger, which decides cache reclaim, could ship unnoticed. Flake rates are invisible to the lead.
- **Root cause:** Retries without annotation (confirmed). The ledger's cause is unknown.
- **Simplest recommended remedy:**
  - Have the `viewer` job fail or annotate (`::warning::`) when ctest output contains `***Failed` before a pass. A grep over the log is enough.
  - The PR 26 reviewer should run `resource_ledger` with `--repeat until-fail:50` under load.
- **Acceptance criteria:**
  - A retried pass produces a visible annotation.
  - `resource_ledger` passes 50 or more repeats on the hosted runner, or a cause is recorded.
- **Recommended disposition:** Fix before dependency (PR 26 review and merge). The annotation is fix now (XS).

### C-03: PR 28 `viewer` red: deterministic test defect in `provenance_configure`, not a product regression
- **Primary audit ID / related IDs:** 48 / 10, 40, 33 (D).
- **Type / severity / confidence / evidence class:** Defect (test) / P3 / medium-high / E1 (failure), E2 (logic), E4 (exact mechanism).
- **Affected:** PR 28 `claude/rel-01-provenance` @ `b4298cd`, test `tests/provenance/run_configure_tests.cmake:160-169`.
- **Observed condition:**
  - Both ctest attempts failed identically (E-C02).
  - The checks for configure exit codes passed, including `vendored_release: a release inside another repository fails`. Only `expect_output(vendored_release "not the root of its own")` failed.
  - The product message is built at `cmake/ProvenanceGenerate.cmake:71`, `"${source_dir} is inside the Git work tree ${top}, not the root of its own"`, and embedded in a `FATAL_ERROR` at `:88`.
  - The needle follows two long absolute runner paths (`D:/a/glancelot/glancelot/build/provenance_configure/git_release/src/vendored`).
  - Every needle that passes sits at the start of its message or before any path.
- **Root cause (E4, unverified):** CMake reflows `message(FATAL_ERROR)` text to a fixed width. On the long hosted path, a line break with indentation falls inside "not the root of its own", so `string(FIND)` misses it. That is consistent with:
  - the deterministic failure, and
  - the implementer's claim that the Linux run, on a different path length, passed.
- **Not a flake:** It failed both attempts in the same way. Not a regression: the test and the logic are both new in this PR. Linux CI never ran it, because the `core` job is `VIEWER=OFF` and `ProvenanceTests.cmake` is in the viewer block.
- **Simplest recommended remedy:** In `expect_output`, collapse whitespace in the captured output (`string(REGEX REPLACE "[ \t\r\n]+" " " …)`) before `string(FIND)`, and fix the message.
- **Acceptance criteria:** `provenance_configure` passes on the hosted `viewer` job and on a path longer than 120 characters. A mutation that makes vendored release configure succeed still fails it.
- **Recommended disposition:** Fix before merge of PR 28.

### C-04: Flakes concentrate in suites with grandfathered fixed waits
- **Primary audit ID / related IDs:** 48 / 10, 55.
- **Type / severity / confidence / evidence class:** Validation gap / P2 / medium / E1 (failure history), E2 (code counts).
- **Observed condition:**
  - `tests/` holds 239 `QTest::qWait(` calls without `sleep-ok`. The heaviest files are `grid_ui_tests.cpp` (87), `input_ui_tests.cpp` (42) and `fs_watch_tests.cpp` (24).
  - The guard blocks only new ones (AGENTS.md "Before pushing").
  - The suites that recur in the failure history are `folder_grid`, `input_ui` and `fs_watch`, the same three files.
  - EN-11 was closed (done) after 3 clean gates. `folder_grid` nevertheless failed hosted advisory runs 3 times after that (E-C04).
  - A1-REVIEW-R3 R3-I1: `perf_enum_ui` failed 1 run in 4 on the gate PC, by one line off. The test is not `budget`, so the hosted retry would hide it about 94% of the time.
- **Expected condition:** AGENTS.md: no fixed sleeps. Wait on conditions.
- **Simplest recommended remedy:**
  - Track the legacy count as a ratchet in `pr_guard`: the count may only fall.
  - Convert `grid_ui_tests.cpp` and `input_ui_tests.cpp` first.
  - Treat R3-I1 as a possible product race, as the reviewer suggests, when fixing R3-B1.
- **Acceptance criteria:** No unmarked `qWait` remains in `grid_ui_tests.cpp` or `input_ui_tests.cpp`. 20 consecutive hosted `viewer` runs pass with no retry and no advisory red on `folder_grid`.
- **Recommended disposition:** Before release. The R3-I1 part is before PR 7 merges.

### C-05: Performance budgets are defined but unmeasured; the raw baselines were lost with the checkout
- **Primary audit ID / related IDs:** 18 / 19, 20, 22, 40.
- **Type / severity / confidence / evidence class:** Validation gap (largely planned work) / P2 / high / E3 + E2.
- **Observed condition:**
  - `docs/PERFORMANCE-STRATEGY.md:3` states it is "not benchmark evidence". Its section 3 budgets have no qualifying run:
    - 24 MP first image p95 at most 250 ms;
    - 10k-file grid p95 at most 500 ms;
    - pan and zoom p99 at most 6 ms;
    - a 30-minute memory soak.
  - `docs/verification/PERF-MEASURE-01.md:271-284,347-355` records smoke-fixture replays only: Windows startup p95 1816.8 ms and Linux software-GL enumerate p95 599 ms. The conditions were uncontrolled: Docker overlapping, power not fixed, active GPU unverified. The document says no R1 claim follows. It also says the `cache_lookup` stage cannot be read as a hit rate.
  - Raw evidence sat in `.cache/perf-native-baseline-50` and `.cache/perf-linux-results/…`, which were ignored and are now deleted.
  - Implementer timings, such as A1's "about 18 ms with all 100k selected" (A1-REVIEW-R3:119), are E3.
  - In-test 250 ms GUI budgets (`fs_watch_budget_tests.cpp:128,173-175`, PR 7 `perf_enum_tests.cpp:25`) are the only enforced numbers, and they are advisory on hosted runners (C-01).
- **Expected condition:** SYS-05 asks for exact hardware and workloads with p50/p95/p99. PERF-02 is an M6 gate. Measurement is planned (PERF-DECODE, PERF-RENDER, PERF-SOAK and the F5 matrix in LEAD-PLAN), so this is not a defect.
- **Simplest recommended remedy:**
  - Commit or archive raw perf reports, which are compact JSON, with every baseline, or attach them as release assets.
  - Do not compare the smoke startup figure with the 250 ms budget.
  - Run the R1 24 MP and 10k-grid workloads with `tools/perf` before any optimization work.
- **Acceptance criteria:** Each section 3 row has a committed run record with hardware, workload, sample count and p95/p99. Raw reports are retrievable from the repository or its assets.
- **Recommended disposition:** Planned (D3, F4, F5). The archiving part is fix now (XS).

### C-06: Development-state backup: the push cadence and local-only evidence caused avoidable loss
- **Primary audit ID / related IDs:** 26 / 40, 39 (D).
- **Type / severity / confidence / evidence class:** Design risk (process) / P1 / high / E2 + E3.
- **Observed condition:**
  - BASELINE: 25 unpushed B1 round-2 commits (`047771e`) and the cloud slices D1, D2, B8 and E5 were lost or remain unrecoverable. So were about 41 worktrees and uncommitted gate evidence.
  - AGENTS.md line 87: "Push once per round of fixes. Each push cancels and restarts that PR's CI." That discourages pushing work in progress.
  - AGENTS.md line 14: tester evidence is committed to `docs/verification/` only after the gate.
  - EN-10 (`WORK-QUEUE.yaml:1238`) had recorded on 2026-11-04 that "41 remain, most with uncommitted or unpushed work". The risk was known and left open.
  - `build.yml` triggers only on `push: main` and `pull_request`, so pushing to a non-PR branch costs no CI.
- **Expected condition:** Authoritative work is never only on one disk. RPO should be close to one working session.
- **Simplest recommended remedy:**
  - Add a rule: at the end of every work block, and before any pause, push work in progress to `wip/<task>` (no PR, so no CI), or as a draft commit on the PR branch after CI is not needed.
  - Commit gate logs to a `lead/evidence-*` branch as soon as the gate finishes.
  - Run a weekly `git for-each-ref` check that lists local commits absent from origin, and use it as a pause checklist item.
  - Cloud sessions push a branch before they report.
- **Alternatives:** `git bundle` to cloud storage nightly.
- **Acceptance criteria:** A pause checklist in AGENTS.md. `git log --branches --not --remotes` is empty at every pause. EN-10 is closed with zero unpushed worktrees.
- **Recommended disposition:** Fix now (XS).

### C-07: CI failures cannot be triaged: no QTest detail in hosted logs and no result artifacts
- **Primary audit ID / related IDs:** 35 / 10, 48.
- **Type / severity / confidence / evidence class:** Unexpected gap (partly planned in EN-01) / P2 / high / E1.
- **Observed condition:**
  - In every failed hosted run inspected (E-C03, E-C04), the line after `***Failed` is the next test's `Start`. No `FAIL!` line appears anywhere in the logs. For example, 39962094741 has one occurrence of "FAIL", the summary line.
  - Tests write `-o <file>,txt -o -,txt` (`CMakeLists.txt:108-318`), but `build.yml` uploads no artifacts.
  - EN-01 (implementing) added the upload only to `windows-gate.yml`.
  - Why stdout is missing is not established (E4).
- **Impact:** Every hosted red needs a local rerun. That machine no longer exists.
- **Simplest recommended remedy:** Add an `actions/upload-artifact` step with `if: failure()` (or `always()`) for `build/*-results.txt`. Optionally `cat` the results files of failed tests in the job.
- **Acceptance criteria:** A forced failure shows the function name and `Loc:` in the job log or an artifact.
- **Recommended disposition:** Fix now (XS). Fold it into EN-01.

### C-08: Data-safety integration tests that are opt-in run in no gate
- **Primary audit ID / related IDs:** 10 / 24, 25, and B's B1/B2 data-safety work.
- **Type / severity / confidence / evidence class:** Validation gap / P2 / high / E2.
- **Observed condition:**
  - These tests skip unless their environment variables are set:
    - `file_operation_service_tests.cpp:196,264` (`GLANCELOT_TRASH_SMOKE`, real Recycle Bin);
    - `:231` (`GLANCELOT_OTHER_MOUNT`, POSIX cross-filesystem trash);
    - `copy_move_tests.cpp:754` (`GLANCELOT_CROSS_VOLUME_DIR`, cross-volume move).
  - Grep over `scripts/`, `.github/`, `Dockerfile` and `cmake/` finds no setter. Only two handoffs mention them.
  - So the real trash and the cross-volume copy-then-delete move have never run in any automated gate.
  - Other `QSKIP`s, about 50, are legitimate platform or capability guards: Windows-only, capture-only, native-display-only.
- **Simplest recommended remedy:**
  - Set `GLANCELOT_TRASH_SMOKE=1` in the gate and the Docker build, using generated files.
  - Create a second volume for the cross-volume tests: a VHD or `subst` is not enough, so use a tmpfs bind in Docker or a RAM disk on the runner.
  - Record each skip count in the gate summary.
- **Acceptance criteria:** The gate log shows these functions as PASS, not SKIP, on at least one platform each.
- **Recommended disposition:** Before release, and before B2 (move) merges.

### C-09: No fuzzing or sanitizer builds, while a 695-line binary EXIF parser runs inside the viewer process
- **Primary audit ID / related IDs:** 24 / 10, 25, 31 (D).
- **Type / severity / confidence / evidence class:** Planned work with a sequencing risk / P2 / medium / E2.
- **Observed condition:**
  - SYS-02 (M1–M6) requires a fuzz corpus. LEAD-PLAN F4 plans libFuzzer, ASan and UBSan at the end of the plan.
  - No fuzz or sanitizer configuration exists (grep over `tests/`, `tools/`, `cmake/`, `Dockerfile`, `.github/`).
  - `MetadataParser::parse` (`src/app/metadata_parser.cpp`, 695 lines) is called in-process (`viewer_controller.cpp:327`). The decoder, by contrast, is out of process with a deadline.
  - There are 17 handcrafted malformed-input cases in the acceptance, metadata and format tests (E2 count).
- **Impact:** A hostile or corrupt file can crash the whole viewer, not just a worker. Security severity belongs to D.
- **Simplest recommended remedy:** Pull F4's metadata fuzz target forward: one libFuzzer target on the Linux Docker build, with ASan. Alternatively, run the parse in the worker.
- **Acceptance criteria:** A fuzz target with a seed corpus runs 10 minutes or more in CI without a finding.
- **Recommended disposition:** Before release. Recommended to start before E2 (RAW) widens the parser surface.

### C-10: Thin diagnostics: no log categories, no persistent log, no crash capture
- **Primary audit ID / related IDs:** 35 / 25, 40.
- **Type / severity / confidence / evidence class:** Unexpected gap for release, acceptable for the current stage / P3 / medium / E2.
- **Observed condition:**
  - `src/` and `app/` contain no `Q_LOGGING_CATEGORY`, only 3 `q*` log calls, and no message handler, minidump or crash handler.
  - The ad-hoc `GLANCELOT_TRACE_FILE` (`viewer_controller.cpp:63-67`) opens and closes the file on every event.
  - `perf_trace` is well designed: off by default, a bounded ring of 65,536 spans, path redaction. It is a measurement tool, not a field diagnostic.
  - SYS-01 (offline, no telemetry) rules out remote reporting. A local log or crash file is compatible with it.
- **Simplest recommended remedy:** Add a rotating local log with Qt logging categories and a local crash dump (`MiniDumpWriteDump`, or core files on Linux), and document them in the issue template. Owner: F6 or REL.
- **Recommended disposition:** Before release.

## 5. Coverage per assigned ID

| ID | Applicability | Maturity | Disposition | Evidence | Findings |
| --- | --- | --- | --- | --- | --- |
| 10 Testing and QA | Applicable | Mature unit, UI and integration portfolio. No fuzz, soak or sanitizers (planned F4) | Reviewed, findings recorded | E-C01–E-C05, TestLabels, build.yml | C-01, C-02, C-04, C-07, C-08, C-09 |
| 18 Performance | Applicable | Instrumentation done (PERF-MEASURE-01). Qualification not started | Reviewed, findings recorded | PERF-MEASURE-01, PERFORMANCE-STRATEGY | C-05 |
| 19 Scalability | Applicable (100k folders, multiple windows) | 10k/100k traces exist in PR 7 tests, budget-labelled and advisory. Multi-window budget unmeasured | Partially reviewed. The PR 7 trace numbers were not re-read | `perf_enum_tests.cpp:24-25,187` @ `5018b8f` | C-01, C-05 |
| 20 Resources and scheduling | Applicable | Bounded queues and admission exist. Limits are fixed constants: IoScheduler 256 MiB (`io_scheduler.cpp:188,291`), DecodeCache 128 MiB (`decode_cache.hpp:13`), thumbnail `kMaxQueue` (`thumbnail_service.cpp:255`), worker request 128 KiB (`worker/main.cpp:50`). No aggregate or cgroup-aware ledger yet: planned E1 (PR 26) | Reviewed, findings recorded | as cited | C-02, C-05 |
| 22 Retrieval and caching | Applicable | Caches keyed with a source token (`decode_cache.cpp:4-11`), cost-bounded `QCache`. Hit rate unmeasured (PERF-MEASURE caveat) | Reviewed, no further material findings | as cited | C-05 |
| 23 Storage lifecycle | Applicable | No persistent disk cache in the product. Temporary files beside the target with RAII removal (`copy_move_service.cpp:299-306`). Full volume simulated (`copy_move_tests.cpp:596,614`). Settings `.bak` is a single generation | Reviewed, no material findings | as cited | none (positive) |
| 24 Edge cases | Applicable | Strong handcrafted cases. No fuzzing | Reviewed, findings recorded | grep counts | C-08, C-09 |
| 25 Fault tolerance | Applicable | Decoder deadline 15 s and crash path (`viewer_controller.cpp:380-386,1070-1085`). Thumbnail worker replacement (`thumbnail_service.cpp:127-242`). Atomic settings with last-good fallback (`settings_file.cpp:52-62,93-94,201`). Recovery checkpoints with tests. Power loss untested (planned F4/E4 per LEAD-PLAN:248) | Reviewed, findings recorded | as cited | C-02, C-09 |
| 26 Backup and DR | Applicable to user settings (`.bak`, settings recovery export) and to development state | Settings: good. Development state: failed | Reviewed, findings recorded | BASELINE, AGENTS.md:14,87, EN-10 | C-06 |
| 35 Observability | Applicable | perf_trace good. Runtime logging minimal. CI diagnostics weak | Reviewed, findings recorded | as cited | C-07, C-10 |
| 40 Release qualification | Applicable as future gates | No release. No milestone evidence commit (planned Phase 4). Committed gate evidence exists for the merged PRs (`docs/verification/integrate-pr{3,5,9,18,19}-*`). The open PRs' gate evidence is local-only or lost | Reviewed, findings recorded | E-C05, LEAD-PLAN:195-197,204,267 | C-01, C-05, C-06, C-09, C-10 |
| 41 End-to-end integration | Applicable | `viewer_acceptance` and `recovery_process` drive the real executable. CANVAS-UI and DECODE-01 stay `integration` until physical runbooks run. MONITOR-VERIFY-01 is `ready`, not started. The capabilities page honestly lists what is unverified (`SUPPORTED-CAPABILITIES.md:141-153`) | Partially reviewed. Physical evidence is E5 | queue rows 286-303, 518-528 | C-01 |
| 48 Defect history | Applicable | Full history pulled. Failure-level details are absent from the logs | Reviewed, findings recorded | E-C01–E-C04 | C-02, C-03, C-04, C-07 |
| 55 Temporary implementations | Applicable | No TODO, FIXME or HACK in `src`, `app`, `include`, `ui`, `tests`, `scripts` or `cmake` (grep). 11 `sleep-ok` markers. 239 grandfathered `qWait`. Test seams in product code: thread-local `ControllerTestHooks` (`fs_monitor.hpp:36-49`), and `GLANCELOT_PERF_REPLAY` (`perf_replay.hpp:165-170`) compiled into the shipped binary. The user-visible status "display profile not yet managed" (`viewer_controller.cpp:1013,1059`) is an honest placeholder until D4 | Reviewed, findings recorded | as cited | C-04 (P4 note: gate or document the replay environment variable before release) |

### Flake and failure list (ID 48)

**Clean flake evidence.** These are reds on `main`, or a pass only after retry:

| Run | Head | Test or step | Class |
| --- | --- | --- | --- |
| 39909560078 | main `d0c4718` | `fs_watch` | Flake (EN-11 era) |
| 39955368799 | main `7711988` | build: rcc `qrc_input_brand_assets.cpp` "being used by another process" (MSB8066) | Environment (parallel MSBuild or AV) |
| 42055560329 | main `88b14dc` | `folder_grid`, advisory | Flake (hidden) |
| 42025057869 | PR 3 `da2280a` | `folder_grid`, advisory | Flake (hidden) |
| 43327532509 | PR 24 `3373fd4` | `folder_grid`, advisory | Flake (hidden) |
| 43328658766 | PR 26 `5ff64cf` | `resource_ledger`, retried | Flake, or a product race (C-02) |
| local (A1-REVIEW-R3) | PR 7 `5018b8f` | `perf_enum_ui` anchor test, 1 in 4 | Flake, possibly a product race (R3-I1) |

**Deterministic:** 43328851635, PR 28: `provenance_configure` (C-03). 43326298648, PR 12: guard only. The queue rows EN-07 and REL-01 were edited by a stacked branch, a known artefact.

**Unclassified history.** These are pushes to review or experiment branches before the retry policy, and may be work in progress or fail-before runs:

| Test | Count | Runs |
| --- | --- | --- |
| `folder_grid` | 4 | 39962094741, 39925460164, 39908780281, 39908635293 |
| `input_ui` | 3 | same as `folder_grid` except 39962094741 |
| `fs_watch` | 1 | 39895434624 |
| `late_baseline` (`sharedReaderAllowsAtomicReplace`) | 1 | 39894499556 |
| `translation_coverage_ui` | 1 | 39925735186 |
| `recovery_process` | 1 | 40143687002 |
| PR 5 attempt 3 (41984176049) | 4 tests | `fs_watch_budget`, `recovery_controller`, `tabs_recovery`, `monitor_customization_ui` |

`folder_grid` sat at 180–275 s against a `TIMEOUT 400` on hosted runners.

## 6. Positive assurances (retain)

- Test discipline: fail-before evidence, a guard against new sleeps and short deadlines, and labels validated at configure time.
- `RESOURCE_LOCK` for budget and clipboard tests (`cmake/TestLabels.cmake:95`).
- Data-safety fault injection: simulated full volume at write and at flush; ReplaceFileW partial failure; `subst`, junction and symlink fixtures.
- Settings: `QSaveFile` atomic commit, `.bak` last-good, and a recovery export or restore manifest (`settings_recovery.cpp:177-227`).
- Bounded IPC and queues; decoder deadlines; worker replacement on crash, deadline or protocol violation.
- perf_trace: bounded, redacted, off by default, with a replay harness and a regression comparator (PERF-MEASURE-01).
- An honest capability page that never relabels headless results as physical.

## 7. Cross-domain dependencies and blockers

- **D:** the broken `lead-windows-gate` (`windows-gate.yml:81`, runner offline) is the blocker behind C-01. Parser security is behind C-09. Release provenance (PR 28) relates to C-03.
- **B:** the data-safety work in B1 and B2 depends on C-08 (cross-volume and trash tests) and C-01 (`folder_grid` blocking).
- **A:** physical runbooks (MONITOR-VERIFY-01, D3, E6 NVDA/Orca) are E5 here.
- **Blocked or not verified:**
  - Any E1 reproduction outside hosted CI.
  - Function-level causes of the hosted flakes (C-07).
  - The PR 28 wrap hypothesis, which needs one hosted run with whitespace-normalized matching.
  - Physical performance and display evidence.
