# Integration batch 17: gate evidence

> **OPEN: the final gate.** The lead fills in this line: final head, Windows run, Linux run, hosted run, merge commit.
> No full gate has passed on the present head `c1ac7a0345ca2294f5e6b4123882c6215b02ac47`. Both parts have to run again on the commit that is merged.

PR 135. It contains all of [batch 16](../INTEGRATE-16/README.md) and `main` at `feed893e`, and adds PR 114 (LONG-PATHS, part 2), PR 121 (ABOUT-PAGE), PR 122 (RATING-BADGE) and PR 123 (STEP-WITHOUT-LISTING).

| Check | Head | Result | Evidence |
| --- | --- | --- | --- |
| Windows `scripts/build.ps1 -Test` | `96c8ea1f` | **Failed:** one compile error, no test ran | [run 52724463136](https://github.com/dvortsis/glancelot/actions/runs/52724463136) |
| `docker build` | `96c8ea1f` | 111 of 111, 2274 s | [run 52710417591](https://github.com/dvortsis/glancelot/actions/runs/52710417591), [ctest-docker-96c8ea1f.txt](ctest-docker-96c8ea1f.txt) |
| Windows, Docker and hosted CI | the final head | **OPEN** | |

## What failed on the way

- **`rating_badge_ui`** failed in the first targeted Linux run, at `e2a2b5fc`. STEP-WITHOUT-LISTING lists a new folder a second time, and the viewer's report then took away the photo that the test had set in the grid. In the app both always name the same photo. The test was corrected in `96c8ea1f`.
- **The Windows build** stopped at `96c8ea1f`. A line of `tests/long_paths_tests.cpp` that only Windows compiles called `at()`, which the shared photo list of STEP-WITHOUT-LISTING doesn't have. Corrected in `c1ac7a03`.

Both causes are in `docs/RED-RUNS.yaml`.

## Reviews

| Part | Document |
| --- | --- |
| LONG-PATHS, part 2 | Approved; the review documents are filed after the merge |
| ABOUT-PAGE | [ABOUT-PAGE-REVIEW.md](../ABOUT-PAGE-REVIEW.md) |
| RATING-BADGE, and its test at `96c8ea1f` | [RATING-BADGE-REVIEW.md](../RATING-BADGE-REVIEW.md), [RATING-BADGE-REVIEW-R2.md](../RATING-BADGE-REVIEW-R2.md) |
| STEP-WITHOUT-LISTING | [Round 1](../STEP-WITHOUT-LISTING-REVIEW.md), [2](../STEP-WITHOUT-LISTING-REVIEW-R2.md), [3](../STEP-WITHOUT-LISTING-REVIEW-R3.md), [4](../STEP-WITHOUT-LISTING-REVIEW-R4.md) |
| The merge conflict, the build lines and `c1ac7a03` | [BATCH-17-MERGE-REVIEW.md](../BATCH-17-MERGE-REVIEW.md) |
