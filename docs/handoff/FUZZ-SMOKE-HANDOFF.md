# FUZZ-SMOKE handoff: committed fuzz corpus and hosted fuzz-smoke job

- **Branch:** `lead/fuzz-smoke`, [PR 43](https://github.com/dvortsis/glancelot/pull/43). The tip is the commit that adds this file.
- **Base:** cut from `f784806`, with `main` at `98a32a5` merged in. Not stacked.
- **Code under test:** unchanged. No file under `src/` differs from `main`.

## What changed

- **Corpus** (`tests/fuzz/corpus/`): five seeds and nine regression inputs, 34 to 842 bytes each, all written by `generate.py`. `README.md` lists them.
- **`fuzz-smoke` job** (`.github/workflows/build.yml`): checks the corpus against its generator, builds `metadata_fuzz` with clang 18, replays each input in its own process, then fuzzes. It runs on pull requests that change `src/app/metadata_*`, `include/glancelot/metadata_*`, `tests/fuzz/`, `cmake/SafetyTests.cmake` or `build.yml`.
- **Manual run:** `gh workflow run build.yml --ref <branch> -f minutes=<1-300>` runs the same job with `-max_len=262144`, a new seed each time and 60 minutes by default. It builds nothing else.
- **`ci-ok`:** waits for `fuzz-smoke` too (table below).
- **`docs/RELEASING.md`:** the 60-minute run is step 4, before the tag.

| Setting | Pull request | Manual run |
|---|---|---|
| Budget | 2,000,000 runs, at most 240 s | `minutes` |
| `-seed` | 1 | From the run ID |
| `-max_len` | 4096 | 262144 |
| `-timeout`, per input | 25 s | 120 s |
| `-rss_limit_mb` | 2048 | 4096 |

The replay step uses 10 s per input.

## Files changed (grant check)

`git diff --name-only origin/main...HEAD` lists `.github/workflows/build.yml`, `docs/RELEASING.md`, files under `tests/fuzz/corpus/` and this handoff. All are granted. `cmake/SafetyTests.cmake` was granted and needed no change.

## Fail-before evidence

**Hosted.** [Run 51045183343](https://github.com/dvortsis/glancelot/actions/runs/51045183343) is a manual run on the throwaway branch `lead/fuzz-smoke-proof` (`5e6d486`), where `canRead` is back to `offset + len <= size` in `int`. `fuzz-smoke` failed in 69 s, in the replay step:

```
ascii-value-offset-near-int-max.bin  metadata_parser.cpp:53:50: runtime error: signed integer overflow: 2147483392 + 512 cannot be represented in type 'int'
first-ifd-offset-int-max.bin         metadata_parser.cpp:53:50: runtime error: signed integer overflow: 2147483647 + 2 cannot be represented in type 'int'
sub-ifd-pointer-int-max.bin          metadata_parser.cpp:53:50: runtime error: signed integer overflow: 2147483647 + 2 cannot be represented in type 'int'
```

**Local.** The whole parser from before SAFETY-01 (`15a8fe8`, with only the header dispatch moved into a function) fails on eight of the nine regression inputs. Windows 11, clang 23, ASan and UBSan, with MSVC's libFuzzer:

```
rc=1   ascii-value-offset-near-int-max.bin  runtime error: signed integer overflow
rc=0   count-times-size-wrap.bin
rc=1   exposure-time-beyond-int.bin         runtime error: 4.29497e+09 is outside the range of representable values of type 'int'
rc=1   first-ifd-offset-int-max.bin         runtime error: signed integer overflow
rc=1   gps-degrees-beyond-int.bin           runtime error: 4.29497e+09 is outside the range of representable values of type 'int'
rc=70  png-chunk-length-wrap.bin            ERROR: libFuzzer: timeout after 12 seconds
rc=1   sub-ifd-pointer-int-max.bin          runtime error: signed integer overflow
rc=70  webp-chunk-length-wrap.bin           ERROR: libFuzzer: timeout after 12 seconds
rc=71  webp-xmp-length-wrap.bin             ERROR: libFuzzer: out-of-memory (malloc(4294967306))
```

`count-times-size-wrap.bin` made the old parser report a wrong value without leaving the buffer, so the fuzzer can't detect it. The `metadata_safety` test covers that defect.

**`ci-ok`.** The decision script was run locally against 15 combinations, all as expected:

| `fuzz-smoke` | Needed | `ci-ok` |
|---|---|---|
| success | yes | Decided by the other jobs |
| skipped | no | Decided by the other jobs |
| failure, cancelled or skipped | yes | Fails, for docs-only changes too |
| failure on a rerun with `ci-known-red` | yes | Fails |
| skipped, and `guard` gave no answer | unknown | Fails |

## Passing evidence

- **Hosted, on the pull request:** [run 51045169946](https://github.com/dvortsis/glancelot/actions/runs/51045169946). All 14 inputs passed, then `Done 500000 runs in 13 second(s)`, peak 484 MB, whole job 50 s. [Run 51061217049](https://github.com/dvortsis/glancelot/actions/runs/51061217049) then did `Done 3000000 runs in 118 second(s)`, peak 573 MB, whole job 3 min. The count is now 2,000,000, about 80 s, because 118 s was too close to the 120 s cap of that commit.
- **Local, pull request settings with 3,000,000 runs:** `Done 2903273 runs in 901 second(s)`, with the time cap raised to 900 s for a slower build. No finding, peak 723 MB, no input over 1 s.
- **Local, manual-run settings:** `Done 2355740 runs in 601 second(s)`, no finding, peak 751 MB.
- `test_pr_guard.py` (47 tests) and `test_ctest_report.py` (6 tests) pass. `pr_guard.py --base origin/main --head-ref lead/fuzz-smoke` reports 0 errors.
- The `minutes` check, run locally, refuses 0, 301, 60.5, an empty value and shell text, and accepts 1 and 300.
- No `ctest` run: nothing that `ctest` builds has changed.

## Failure and cancellation cases

- A failed, cancelled or wrongly skipped `fuzz-smoke` blocks `ci-ok`.
- A manual run skips `ci-ok` and changes its name, because GitHub counts a skipped required check as passed. On the proof commit the check shows the unevaluated name expression, not `ci-ok`.
- A manual run has its own concurrency group, so it can't displace a queued build of `main`.
- If the fuzzer finds a new input, the log says only that it failed and how to reproduce it. The fuzzer's output stays on the runner, and nothing is uploaded or cached.

## Decisions taken

- **Run count as the budget, time as a cap.** With a fixed seed, the same commit then gives the same result on a fast or slow runner, as long as the cap isn't reached. A time budget alone would stop at a different input each time.
- **`-max_len=4096` on pull requests.** It keeps each run fast. Larger inputs are left to the manual run.
- **`ci-known-red` doesn't excuse `fuzz-smoke`.** The label is for failures in code the pull request doesn't touch, and this job runs only when it does.
- **A change to `build.yml` also runs the job,** so an edit to the job tests itself.
- **The seeds are new.** SAFETY-01's five were never committed. These cover the same formats, with TIFF in both byte orders.
- **The proof used a manual run,** not a throwaway pull request, so it cost no Windows or Linux viewer builds.

## Unverified

- The final count of 2,000,000 on a hosted runner, until the tip's own run finishes.
- The 60-minute run itself. The longest run with those settings is the 10-minute local one, where libFuzzer's length control had raised inputs only to about 10 KB. `-max_len` is a ceiling, so a run may not get near 262144 bytes.
- `fuzz-smoke` being skipped on a hosted pull request that doesn't touch these paths. Locally, the path filter selects only PR 34 among the last eight merges to `main`, which is right.

## Open questions for the lead

None.
