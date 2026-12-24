# Integration batch 8 review

**Verdict: APPROVED**

- **Pull request:** 80, `lead/integrate-8`
- **Reviewed head:** `60a7f7f5e2fc3432faaab1cc8c26f15a6261a7b7`
- **Scope:** the two merges only, by reading. The reviewer of PR 74 round 2 did this check and wrote none of the code.

## Contents

| Merge | Parents | Reviewed as |
| --- | --- | --- |
| `69402b8e90293788b4bf66b9ca9eea669545444f` | `main` at `7a75bc0563cb55e147c42ffb7527ccd601b85bab`, PR 68 at `d325a3e28a6ed72dddd0d13bcb8d3e64273ac24f` | `C1A-REVIEW-R4.md`: approved for PR 68 and for PR 66 at `a24da39552e6de441f73bc0bae8c2d5411633531`, which PR 68 holds |
| `60a7f7f5e2fc3432faaab1cc8c26f15a6261a7b7` | `69402b8`, PR 74 at `dbdc82f19e1d94e88c73cac116f44cc0ccb2619d` | `FMT-FIXTURES-REVIEW-R2.md`: approved |

Both merges were made again with `git merge-tree --write-tree`:

- **First merge:** one conflict, in `CMakeLists.txt`. The committed tree differs from Git's result only by the three removed conflict markers. Both include lines stay.
- **Second merge:** no conflict, and the same tree, `7783332c777ed2222b6db6a35e9bbdd5c41a4ea6`.

So the batch holds the reviewed heads and `main`, and nothing else.

## CMake

- **Order:** the includes are now `FailedOpenTests`, `XmpTests`, `DiagnosticsTests`, `FormatFixtureTests`. `FailedOpenTests` uses a helper from `MonitorCustomization.cmake` and a target from `FSWatchTests.cmake`; both are included earlier. `XmpTests` defines its own library. `FormatFixtureTests` needs only targets from before the includes. None of the new files uses another.
- **Names:** no target and no test name appears twice in `CMakeLists.txt` and `cmake/`.
- **Labels:** every test that a new file labels is registered in the same file.

## The page check on the result

```
$ python scripts/ci/check_capabilities.py
docs/SUPPORTED-CAPABILITIES.md matches tests/format-fixtures.json: 42 variants.
$ python scripts/ci/test_check_capabilities.py
Ran 6 tests in 0.005s
OK
```

## Unverified

Nothing was configured, built or run apart from the page check. Hosted CI on this head was pending, and the full gate is still to come.
