# SAFETY-01 review (PR 32)

- **Current verdict: APPROVED** at `81de078c7dbe2de57c15434b0d6a11c4eefdb250` (see [Round 2](#round-2)).
- **Round 1 verdict: CHANGES REQUIRED.** One blocking finding (B1), a small fix in the PowerShell fallback.
- **Reviewed:** `git diff 15a8fe838ef0697fc3b33ceaf24c2a9b9508939c da91975538ed0cef0b6fbf99f0a3c2d8243e031b`
- **Reviewer:** fresh context, did not implement the packet. Windows 11, MSVC 2022, Qt 6.8.3, Release.

Both security defects (F-004 and F-025) are fixed. B1 is a behaviour regression that the F-025 fix introduces, not a remaining injection.

## Blocking

### B1. The PowerShell fallback opens the wrong folder when the path contains `[` and `]`

`src/app/terminal_launch.hpp:28` (`windowsTerminalLaunches`)

Windows PowerShell 5.1 does not start in its working directory when that path contains a bracket pair such as `[a]`. It starts in its own install folder under `System32`, and `openTerminal` still returns true, so the user gets no error. The base handled these folders correctly, because it used `Set-Location -LiteralPath`. Bracketed names are common for photo folders, and this fallback is the only launch on a PC without Windows Terminal.

Measured on this PC by starting the process with the folder as its working directory and recording `Get-Location`:

| Launch | Folder name | Result |
|---|---|---|
| Base form (`Set-Location -LiteralPath '<path>'`) | contains `[a]` | Correct folder |
| PR form (working directory only) | contains `[a]` | **Wrong: `C:\WINDOWS\System32\WindowsPowerShell\v1.0`** |
| PR form | plain, U+2019, the other typographic quotes, `'`, `;`, `&`, backtick, `$( )` | Correct folder |
| Suggested fix below | contains `[a]` | Correct folder |
| Suggested fix below | contains U+2019 | Correct folder |

The bracket result and the suggested fix were also confirmed with the exact interactive arguments (`-NoExit` alone, and the fix's full argument list), reading the location through standard input.

**Fix.** Keep the working directory and add a constant command that contains no path:

```
-NoExit -Command "Set-Location -LiteralPath ([Environment]::CurrentDirectory)"
```

The folder still never appears in an argument, so F-025 stays fixed. Also:

- In `tests/terminal_launch_tests.cpp`, add a bracketed name to `hostileNames()`. Replace the blanket ban on `-Command` for the PowerShell launch with an exact comparison against the constant argument list. Keep the checks that no argument contains the folder or its name.
- In `tests/platform_integration_tests.cpp`, update the expected PowerShell arguments.
- The pure plan test cannot see this defect. If practical, add a Windows test that starts `powershell.exe` in a bracketed temporary folder and checks its reported location. Otherwise, record a manual check in the handoff.

## Non-blocking

### N1. Folders beyond `MAX_PATH` no longer open a terminal

`src/app/platform_integration.cpp:69`. Windows refused to start `powershell.exe` with a 347-character working directory ("The directory name is invalid"). The handoff lists this risk as unverified; it is now confirmed for process creation. The launch fails, so `openTerminal` returns false and the user sees an error. That is acceptable for this packet; record it as a known limit.

### N2. Dense overlapping IFDs take seconds to parse (already on the base)

`src/app/metadata_parser.cpp:123`. The `visited` set and the depth limit stop cycles, but nothing bounds the total number of entries read. A generated 256 KB TIFF made of overlapping directories took 3.3 s on the head and 3.8 s on the base. It ends and stays in bounds, so it is outside F-004. Follow-up: cap the total IFDs or entries per file.

### N3. Bracketed folders under `wt.exe` when the shell is Windows PowerShell (already on the base)

`wt.exe -d .` running `powershell.exe` in a bracketed folder also starts in the wrong place, and so does the base form `wt.exe -d <path>`. This comes from PowerShell 5.1, not from this PR. PowerShell 7 started directly in a bracketed folder was correct.

### N4. Normal GPS text is only loosely tested

`tests/metadata_tests.cpp:374` checks only that the parsed GPS strings contain `N` and `W`. The formatting changed here, so an exact assertion on a normal coordinate would be worthwhile. I checked it by hand (see below) and it is unchanged.

## What was checked

**Parser.**

- `canRead` compares by subtraction in 64 bits, and every TIFF accessor goes through it. `count * typeSize` is 64-bit and cannot wrap.
- No `int` cast of a file-supplied offset or length remains. The one `int` length, the JPEG `payloadLen`, comes from a 16-bit field.
- The JPEG, PNG, WebP and IPTC loops check by subtraction, and every iteration moves forward. XMP goes to `QXmlStreamReader` from a bounded buffer.
- `%.0f` over `std::round` or `std::trunc` gives the same text as the old `int` conversion for in-range values.

Independent comparison through `MetadataParser::parse`, with the base and head parsers compiled by MSVC and run on the same generated files:

| Input | Base | Head |
|---|---|---|
| Normal TIFF, 1/250 s and a GPS latitude | `1/250s`, `37° 46' 29.6" N` | Identical |
| TIFF whose first IFD offset is near the 32-bit signed limit | Access violation (`0xC0000005`) | Returns with no Exif fields |
| PNG whose second chunk length wraps the position | Hang (stopped after 30 s) | Returns, title kept |

**Terminal launch.**

- No launch on either platform puts the folder in an argument. On Linux, `$TERMINAL` and the candidates start directly with no arguments, as before.
- `wt.exe -d .` opened the right folder for names with U+2019 and with `;`, when handed to an already running Windows Terminal window, and for a UNC path. PowerShell also started correctly in the UNC path.
- These probes used the same process-creation inputs as the plan, with a short script added to record the location. They did not go through the viewer's menu.

**Tests.**

- The fail-before evidence is credible: I reproduced one crash and one hang on the base, on Windows. The sanitizer and 11-minute fuzz results are the implementer's; I did not rerun them.
- There are no fixed sleeps in the new tests.
- The fuzz target is behind `GLANCELOT_FUZZ` (default `OFF`), rejects compilers other than clang with the GNU-style driver, and is not registered with `ctest`. I checked this by reading the CMake and did not build it.

**Grants.**

- Every changed file is granted except the two internal headers under `src/app/` and the handoff. The headers hold the pure functions the tests need, which is justified.
- The handoff calls `tests/platform_integration_tests.cpp` outside the grant, but the row grants `tests/*`.
- `include/glancelot/*` is unchanged. The root `CMakeLists.txt` change is the one granted include line.

## `ctest` output

`ctest --test-dir build-review-safety-01 -R 'metadata|platform' --output-on-failure` at `da91975`. Only the targets for these tests were built to completion; the full suite was not run here.

```
1/4 Test #19: platform_integration .............   Passed    0.87 sec
2/4 Test #33: metadata .........................   Passed    0.20 sec
3/4 Test #56: metadata_safety ..................   Passed    0.21 sec
4/4 Test #57: platform_terminal_launch .........   Passed    0.07 sec

100% tests passed out of 4

Total Test time (real) =   1.49 sec
```

The hosted `guard`, `core`, `viewer` and `ci-ok` checks are green on this head.

## Re-review

The B1 fix is mechanical if it follows the suggestion, so the same reviewer may confirm the fix diff from `da91975`.

## Round 2

- **Verdict: APPROVED** at `81de078c7dbe2de57c15434b0d6a11c4eefdb250`. No blocking findings remain.
- **Scope:** the fix diff only, `git diff da91975 81de078` (one commit, four files). The same reviewer confirmed it, because the fix is mechanical and follows the round 1 suggestion.

### B1 is resolved

- The PowerShell fallback in `src/app/terminal_launch.hpp` now uses the suggested constant command and keeps the working directory. No argument contains any part of the path, so F-025 stays fixed.
- `tests/terminal_launch_tests.cpp` skips the `-Command` ban only when the whole argument list equals the constant one. The checks that no argument contains the folder or its name still run first.
- The new Windows test `powershellOpensInTheFolder` starts the real `powershell.exe` from the plan and checks where a marker file lands. It has no fixed sleeps.

I compiled the test file from `81de078` with MSVC against each version of the header and ran it on this PC:

| Header | `plain` | `brackets` | `typographic quote` |
|---|---|---|---|
| `da91975` | Pass | **Fail** (PowerShell was in its `System32` install folder) | Pass |
| `81de078` | Pass | Pass | Pass |

The whole test file against the fixed header:

```
Totals: 45 passed, 0 failed, 0 skipped, 0 blacklisted, 4927ms
```

This was a standalone build, not `ctest`. I did not rerun `platform_integration`; the implementer reports `ctest -R 'platform_terminal_launch|platform_integration'` passing 2 of 2. The hosted `viewer` job was still running on this head when this was written.

### Round 1 notes

- **N1 and N3** are recorded in the handoff as known limits.
- **N2** is kept by the lead as a follow-up. **N4** is not addressed. Neither blocks.

### New non-blocking note

- **N5. The test's own deadlines exceed its `ctest` timeout.** The new test waits up to 30 s for PowerShell to start and 60 s for it to finish, but `cmake/SafetyTests.cmake` gives `platform_terminal_launch` a 30 s `TIMEOUT`. It took about 5 s here. On a slow machine `ctest` would stop it before its own messages appear. Raise the `TIMEOUT` if it ever flakes.
