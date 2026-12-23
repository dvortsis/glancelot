# Second review of PR 51: Docker runs only where it is needed

- **Reviewed:** the fix only, `git diff c10db2f 909fba3404dcd4fe6301cb6fb0a72a32bac76581`, on `lead/gate-docker-scope`
- **Date:** December 22, 2026. The reviewer wrote none of it and did not do the first review
- **Verdict: CHANGES REQUIRED.** One finding blocks. Every case that the first review listed now gets the right answer

## Blocking

**The new CMake reader loses the rest of a file that is in the repository today, and then answers `docker=false`.**

- *Cause:* `without_comment` (`scripts/ci/gate_scope.py:57-58`) cuts a CMake line at the first `#`, also inside quotes. `statements` (`:67-69`) counts parentheses in what is left. In `cmake/Phase2ContractTests.cmake:12`, the text `"#include \"glancelot/...` loses its closing parenthesis, so lines 12 to 27 become one unreadable statement. No condition or dependency in them is seen.
- *Effect:* adding `if(UNIX) ... endif()`, a `find_package` or a system library to that file prints `docker=false`. The version before this fix, `c10db2f`, caught the first two.
- *It already gives a wrong answer.* PR 5 is one of the seven merges used to measure the saving. The script says `docker=false`. With quoted text blanked out first, its own rules ask for Docker, because line 17 links `Threads::Threads`.
- The same happens after a lone parenthesis in quotes, such as `message(STATUS "a (b")`.

Smallest fix:

1. Blank out quoted text before looking for `#` and counting parentheses.
2. When the reader ends in a state it can't explain, count the whole file as Linux code. That is: a parenthesis still open at the end of the file, a condition that is never closed, or an `endif` without an `if`. No C++ file in `src`, `app`, `include` or `tests` has unbalanced conditions, and only the file above has an open parenthesis, so this costs almost nothing.
3. Add that file's line 12 as a test, and correct "two would have skipped Docker" in the decision file if PR 5 now asks.

## The first review's findings

| Finding | Result |
| --- | --- |
| B1, unknown conditions | Fixed. Unknown macros, `__GNUC__`, `__has_include`, compiler checks, conditions over several lines (also with CRLF), `PLATFORM_ID` and code after `return()` all ask |
| B2, what the image is built from | Fixed, except in the file above. New top-level folders, a `find_package` over several lines, `find_library` and linked libraries ask. The remaining limit is written down |
| B3, the released commit | Fixed. Step 4 of the release checklist runs Docker on the merged commit, before the tag |

## Notes, not blocking

Other ways to a wrong `docker=false`. None of these patterns occurs in the C++ or CMake files today, except where stated.

1. **Names on the neutral list can hide a platform** (`:36-37`). `\w+_H` also accepts `HAVE_SYS_INOTIFY_H`, and `GLANCELOT_\w+_TESTING` accepts `GLANCELOT_LINUX_TESTING`. New in this fix. List the include guards and the test macros that exist, or refuse names that start with `HAVE_` or match `LINUX_NAME`.
2. **A Windows macro in a comparison** counts as Windows only: `#if _MSC_VER < 1930` is true on Linux, where the macro is 0. So is `defined(Q_OS_WIN) == 0`. Accept only names, `defined`, `&&` and parentheses.
3. **Conditions inside comments and raw strings** are read as real: `#[[ ... ]]` in CMake, `/* ... */` and `R"( ... )"` over several lines in C++. Step 2 of the fix above catches those that leave the file unbalanced.
4. `#elifdef` and `#elifndef` are not recognised, so the branch stays "Windows only".
5. Code that only Linux reaches, after a `return` inside `#ifdef Q_OS_WIN` in C++ or `continue()` in CMake, is not seen. For C++, only the simplest form was searched for, and it was not found. Record it as a known limit.
6. `$<CXX_COMPILER_ID:GNU>` and `ExternalProject_Add` are not seen.

About `scripts/lead-merge.ps1`:

7. "Docker passed" also matches "no Docker passed". Only the decision file and the script name this wording. `AGENTS.md` and `docs/CI-GATE-RUNNER.md` don't tell the tester to use it, and an earlier gate wrote "Docker 62/62", which doesn't match. That is the safe direction: the script then wants a green `linux-viewer`.
8. The script doesn't notice when `gate_scope.py` asked for Docker and the gate ran without it. The reviewer of the evidence has to.
9. A missing `startedAt` (null) stops the script with an error at line 53, also for a PR without code. It never lets a merge through. `gh` prints year 1 instead of null. With that value, an older green run on the same head would win over a queued one.

Documents:

10. The decision file's list leaves out `.gitattributes`. Apart from this and note 7, `AGENTS.md`, `docs/RELEASING.md`, `docs/CI-GATE-RUNNER.md` and the decision file agree with the code.
11. PR 53 no longer conflicts with this one. `git merge-tree` merges both heads cleanly.

## How often it asks

| Set | Asks for Docker | Doesn't |
| --- | --- | --- |
| Open PRs with product code | 8 of 10: PRs 7, 12, 13, 14, 16, 24, 27, 38 | PRs 49, 52 |
| Other open PRs | PR 51, for the script itself | PRs 45, 53 |
| Last seven merges with product code | 5 of 7: PRs 3, 9, 34, 40, 44 | PR 18, and PR 5 (wrong by the script's own rules, see above) |

The false alarms named in the first review are gone: a QML import that the app already has, and a new block that holds only Windows code.

## What was run

`python scripts/ci/test_gate_scope.py`:

```
Ran 10 tests in 4.246s
OK
```

Own cases against `909fba3` (extract). `MISS` means that Docker was needed and not asked for:

```
ok    B1 unknown macro | docker=true
ok    B1 continued #if CRLF | docker=true
ok    B1 return() | docker=true
ok    B2 multi-line find_package | docker=true
MISS  REAL Phase2ContractTests.cmake + if(UNIX) block | docker=false
MISS  REAL Phase2ContractTests.cmake + find_package | docker=false
MISS  REAL Phase2ContractTests.cmake + asound | docker=false
MISS  ( in a string, then if(UNIX) | docker=false
ok    ( in a comment | docker=true
MISS  endif in a bracket comment | docker=false
ok    neutral if, elseif(UNIX) | docker=true
ok    else(WIN32) | docker=true
ok    return in function | docker=true
MISS  #ifdef Q_OS_WIN in a raw string | docker=false
ok    elif chain | docker=true
MISS  elifdef | docker=false
ok    nested else | docker=true
ok    stray endif | docker=true
MISS  HAVE_SYS_INOTIFY_H | docker=false
ok    removed Linux line | docker=true
ok    wrap existing code | docker=true
ok    whole block with else | docker=true
ok    new Windows-only block | docker=false
ok    known QML import | docker=false
SWALLOWED TO END cmake/Phase2ContractTests.cmake from line 12 to 27
```

The same file with the version before the fix, and PR 5 with this one:

```
c10db2f if(UNIX) block line 27 is in a branch that Linux builds
c10db2f find_package line 27 changes a dependency or an install rule

PR 5, as is: []
PR 5, strings blanked first: ['cmake/Phase2ContractTests.cmake: line 17 links a library']
```

The `linux-viewer` rule, with its selection line copied out of the script:

```
none: refuse=True
null start: THROWS Cannot convert null to type "System.DateTime"
year 1, queued + old success: refuse=False
rerun green: refuse=False
rerun red: refuse=True
later skipped: refuse=True
in progress: refuse=True
```

`lead-merge.ps1 -Check` ran on PRs 38, 51 and 53. For PR 38 it names `linux-viewer`, which was still running. For PR 51, which has no product code, it doesn't. PR 53 is a draft, so the script stops there.

## Not verified

- No gate, app build or Docker build was run.
- The changed script has not run on the self-hosted runner.
- No PR with a real rerun or two finished `linux-viewer` runs on one head was at hand, so those cases use made-up data.
- `ci-ok` on this head was not green yet when `-Check` ran.
