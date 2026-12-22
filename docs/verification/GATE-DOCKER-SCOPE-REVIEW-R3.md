# Third review of PR 51: Docker runs only where it is needed

- **Reviewed:** the last fix only, `git diff 909fba3 f2830d0c252f3e73959a71f560f0a887b12b1095`, on `lead/gate-docker-scope`
- **Date:** December 22, 2026. The reviewer wrote none of it and did neither earlier review
- **Verdict: APPROVED.** The second review's blocker is fixed. I found no wrong `docker=false` for a likely change in this repository

## The blocker

Fixed. In `cmake/Phase2ContractTests.cmake` the quoted `#include` no longer hides the rest of the file. The three additions that were missed now ask for Docker:

```text
if(UNIX)     | line 27 is in a branch that Linux may build
find_package | line 27 changes a dependency, a subfolder or an install rule
asound       | line 27 links a library
```

A file whose structure can't be followed to its end now counts as Linux code as a whole.

## The new reader, against this repository

I wrote a second reader for C++ that goes character by character, and compared it with `code_only`. Then I put a small Linux-only block into every C++ and CMake file at about 40 places each, skipping places inside a comment, a string or an unfinished statement.

```text
files 235 insertions 9863 bad 0
```

Both readers see the same conditions in every C++ file, and all 9,863 blocks asked for Docker.

## Made-up cases

32 cases. 25 ask for Docker, as they should:

- **CMake:** bracket arguments and comments with and without `=`, over several lines; `# see [[`; escaped quotes, quoted and unquoted; a backslash before the closing quote; strings over several lines; a quoted condition.
- **C++:** quotes in both kinds of comment; escaped quotes; raw strings with quotes, `/*` or `#ifdef` in them; `'` as a digit separator; CRLF with a continued condition.
- **Line numbers** stay right after a comment and a raw string over several lines.

Seven give a wrong `docker=false`. None of them is in the repository today, and none is a likely change:

1. A condition that goes on after a comment over two lines: `#if defined(Q_OS_WIN) /* a`, then `b */ || defined(Q_OS_LINUX)`.
2. A `//` comment that ends in `\`, so that the `#ifdef Q_OS_WIN` on the next line is a comment too.
3. `u'"'` with `"/*"` later on the same line. The prefix hides the first quote, and what follows is read as a comment. `u'"'` alone is fine; `src/app/metadata_parser.cpp` has it.
4. A string right after a name that ends in `R`, such as `BAR"("`, is read as a raw string.
5. `[[` inside an unquoted CMake argument, such as `[^[[a]`, with `]]` further down.
6. `if("${UNIX}")`: the name is blanked with the quotes, and a condition without names counts as neutral. No condition here holds only a quoted variable. Of the seven, this is the one most worth closing: count a condition with no names as unknown.
7. `#elifdef` after `#ifdef Q_OS_WIN`, still missed (note 4 of the second review).

## `scripts/lead-merge.ps1`

Read and tried with its own selection line on made-up data. I merged nothing.

```text
missing : refuse=True
queued, year 1 + old green : refuse=True
queued, null + old green : THROWS Cannot convert null to type "System.DateTime".
queued, empty text + old green : THROWS Cannot convert value "" to type "System.DateTime". Error: "String '' was not recognized as a valid DateTime."
in progress + old green : refuse=True
waiting + old green : refuse=True
old green, new cancelled : refuse=True
old green, new red : refuse=True
old red, new green : refuse=False
old cancelled, new green : refuse=False
cancelled before it started + old green : refuse=False
green : refuse=False
skipped : refuse=True
```

- An unfinished run now counts before an older green one, which was note 9 of the second review.
- A null or empty start time stops the script with an error. That lets nothing through. By the second review, `gh` prints year 1 instead.
- A run cancelled before it started, with year 1 as its date, loses to an older green run on the same head. That head did pass on Linux, so this is safe.

## Documents

`AGENTS.md` and `docs/CI-GATE-RUNNER.md` now both tell the tester to write "Docker passed", which is what the script looks for. Both match the code.

"Two would have skipped Docker" in the decision file is right: over the same seven merges the script skips PRs 5 and 18. The second review doubted PR 5 because it links `Threads::Threads`. That name is now on the list of known libraries. I agree: it is part of the C library, and other targets already link it.

## What was run

`python scripts/ci/test_gate_scope.py` at `f2830d0`:

```text
Ran 13 tests in 3.961s

OK
```

| Set | Asks for Docker | Doesn't |
| --- | --- | --- |
| Last seven merges with product code | PRs 3, 9, 34, 40, 44 | PRs 5, 18 |
| Heads | PR 16 (`d9a904d`), PR 51 (for the script itself) | PR 49 (`681aed9`) |

## Not verified

- No gate, app build or Docker build was run, and the workflow has not run on the self-hosted runner with this script.
- The hosted `viewer` and `linux-viewer` jobs on this head had not finished.
- A real queued or cancelled `linux-viewer` rerun: the cases above are made up.
