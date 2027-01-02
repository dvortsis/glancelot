# SAFETY-01 handoff: bounds-safe metadata parsing and terminal launch

- **Branch:** `claude/safety-01`
- **PR:** [dvortsis/glancelot#32](https://github.com/dvortsis/glancelot/pull/32)
- **Base:** `origin/main` at `15a8fe838ef0697fc3b33ceaf24c2a9b9508939c` (merge-base, not stacked).
- **Code tip:** `b781d6b`. This handoff is the next commit and changes no code.
- **Session:** cloud (Linux, Ubuntu 24.04, Qt 6.8.3 from `scripts/linux-bootstrap.sh`). Windows behaviour is checked only by the PR's hosted `viewer` job.

## What changed

### 1. Metadata parser (`src/app/metadata_parser.cpp`)

**Defect class.** Offsets and lengths from the file were 32-bit values cast to `int` and checked as `offset + len <= size`. Near `INT_MAX` that sum overflows (undefined behaviour, negative in practice), the check passes, and the read leaves the buffer. This affected:

- the first-IFD offset;
- sub-IFD pointers (Exif, GPS);
- out-of-line value offsets.

In addition:

- `count * typeSize` was 32-bit, so it could wrap to a small size, and the tag was then read as if it were small.
- PNG and WebP chunk loops checked `pos + chunkLen` in 32-bit unsigned arithmetic. A wrapping length passed the check, then either moved `pos` backwards (an endless loop on the metadata worker) or, for a WebP `XMP ` chunk, copied about 4 GB past the buffer.
- Found by the new fuzz target: an out-of-range `double` to `int` conversion when formatting ExposureTime and GPS degrees and minutes from huge rationals. This is undefined behaviour.

**Fix.**

- `TiffReader` takes `qint64` offsets and lengths and checks `offset <= size && len <= size - offset`. It never adds two values that come from the file.
- IFD offsets, value offsets and next-IFD pointers stay `qint64`, with no `int` casts. `totalBytes = qint64(count) * typeSize` cannot wrap, because (2^32 − 1) × 8 fits. A value larger than the payload is skipped whole.
- The JPEG, PNG, WebP and IPTC loops use `qint64` positions and subtraction-only checks (`chunkLen > rawSize - pos`), so a chunk can only move `pos` forward.
- `string()` takes `qint64` and uses `qsizetype` lengths.
- Exposure and GPS display use `%.0f` on `std::round` or `std::trunc`. Output for in-range values is unchanged, and the existing `metadata` tests still pass.
- The header dispatch formerly inside `MetadataParser::parse` is now `glancelot::detail::parseMetadataHeader(const QByteArray&, MetadataRecord&)`, declared in the new internal header `src/app/metadata_payload.hpp`. `parse()` calls it after its bounded read, so behaviour is unchanged. Tests and the fuzz target call it without a file or `QImageReader`. The shared header `include/glancelot/metadata_parser.hpp` is unchanged.

**Audited and already safe.** The JPEG segment loop (`segmentLen` is 16-bit, and `pos` was bounded first) and the IPTC dataset loop (16-bit length) could not overflow `int`. They were converted to the same `qint64` / subtraction pattern for uniformity. XMP is parsed by `QXmlStreamReader` from a bounded `QByteArray`.

### 2. "Open terminal here" (`src/app/platform_integration.cpp`)

**Defect class.** On Windows, the PowerShell fallback put the folder path inside a `-Command` string and escaped only the ASCII `'`. PowerShell also treats U+2018–U+201B as single-quote delimiters. The `wt.exe` launch passed the path as an argument too, and `wt.exe` parses its own subcommand syntax (`;`) inside its arguments.

**Fix.**

- No launch puts the path in any argument. Each launch passes the folder as the process working directory, through `QProcess::startDetached(program, args, workingDirectory)`, with fixed arguments:
  - `wt.exe -d .`, when `wt.exe` is found;
  - then `powershell.exe -NoExit -Command "Set-Location -LiteralPath ([Environment]::CurrentDirectory)"`. The command is constant and holds no part of the path.
- Linux was already safe: `$TERMINAL` and the PATH candidates were started directly, with no arguments and with the working directory set, never through `sh -c`. Linux now goes through the same plan. The unused `QProcess p` local is gone.
- The plan is pure data in the new internal header `src/app/terminal_launch.hpp`: `detail::windowsTerminalLaunches` and `detail::unixTerminalLaunches`. Both are header-only, so the Windows test adapter, which `#include`s `platform_integration.cpp` with `QProcess` macro-replaced, still compiles without new link dependencies.

## Files changed (grant check)

```
$ git diff --name-only origin/main...HEAD
CMakeLists.txt
cmake/SafetyTests.cmake
docs/handoff/SAFETY-01-HANDOFF.md
src/app/metadata_parser.cpp
src/app/metadata_payload.hpp
src/app/platform_integration.cpp
src/app/terminal_launch.hpp
tests/fuzz/metadata_fuzz.cpp
tests/metadata_safety_tests.cpp
tests/platform_integration_tests.cpp
tests/terminal_launch_tests.cpp
```

| File | Grant |
|---|---|
| `src/app/metadata_parser.cpp`, `src/app/platform_integration.cpp` | The packet's two defects. |
| `CMakeLists.txt` | One line, `include(cmake/SafetyTests.cmake) # SAFETY-01`. Granted. |
| `cmake/SafetyTests.cmake` | New and granted. Holds the two test targets and the `GLANCELOT_FUZZ` target. |
| `tests/fuzz/metadata_fuzz.cpp` | Required by the brief. |
| `tests/metadata_safety_tests.cpp`, `tests/terminal_launch_tests.cpp` | New per-feature test files. |
| `src/app/metadata_payload.hpp`, `src/app/terminal_launch.hpp` | New internal (non-shared) headers. They hold the factored-out pure functions the brief asks to test. Not under `include/glancelot/`. |
| `tests/platform_integration_tests.cpp` | **Outside the explicit list; justified.** Its Windows block asserted the old defective launch: the path in `-d <dir>`, a `-Command "Set-Location -LiteralPath '…'"` string, and an empty working directory. It would fail on the fixed code. Only the Windows terminal expectations and the shared `verify()` helper changed. The helper now takes the expected working directory, empty for reveal. The Linux block is untouched. |
| `docs/handoff/SAFETY-01-HANDOFF.md` | This file. |

No changes to `docs/WORK-QUEUE.yaml`, `.github/*`, `scripts/ci/*`, `scripts/lead-*` or `include/glancelot/*`. `python scripts/ci/pr_guard.py --base origin/main --head-ref HEAD` reported `pr_guard: code=True, 0 error(s)` on both commits.

## Tests

### New tests

**`metadata_safety`** (`tests/metadata_safety_tests.cpp`). The payloads are built in code. Each case must parse with no crash or hang and leave empty or partial fields.

| Test | Input | Expected result |
|---|---|---|
| `firstIfdOffsetNearIntMax` | First IFD at `0x7FFFFFFF` or `0x7FFFFFFE` | No items |
| `subIfdPointerNearIntMax` | ExifIFD pointer at `0x7FFFFFFF` or `0x7FFFFFFE` | Sub-IFD skipped; Model from the same IFD kept |
| `asciiValueOffsetNearIntMax` | Make (ASCII), value offset `0x7FFFFF00`, `0x7FFFFFF0` or `0x7FFFFFFF`, counts from 8 to `0x100000` | Make empty, no Make item; Model kept |
| `countTimesTypeSizeWrapIsRejected` | RATIONAL, SHORT or LONG counts whose `count * typeSize` wraps 32 bits to 2, 4, 8 or 16 | The tag is not reported |
| `truncatedIfdKeepsCompleteEntries` | IFD claims 40 entries but holds two complete ones, one whose value runs past the end, then half an entry | Exactly the two complete entries |
| `pngChunkLengthWrapEnds` | A valid `tEXt`, then a chunk whose length wraps the position back to its own header | Title kept; loop ends |
| `webpChunkLengthWrapEnds` | `XMP `, `JUNK` or `EXIF` chunk with a length of 2^32 − 8 | No items |
| `outOfRangeRationalsFormatWithoutIntConversion` | ExposureTime 1/(2^32 − 1); GPS latitude of (2^32 − 1) degrees and minutes | `1/4294967295s` and `4294967295° 4294967295' 0.0" N` |
| `parseFileWithHostileExifIsSafe` | A JPEG file with a hostile APP1 Exif payload | `MetadataParser::parse` returns a valid record with no Make |

**`platform_terminal_launch`** (`tests/terminal_launch_tests.cpp`). Folder names hold `’`, `‘`, `‚`, `‛`, `'`, `;`, `$(...)`, `&`, `"`, backtick and `|`, and spaces. Both platform plans are checked on every OS.

- Every launch's working directory is the folder.
- No argument contains the folder or its name.
- No argument is `-Command`, `-c`, `/c`, `/k`, `-EncodedCommand` or `-e`, except in PowerShell's exact constant argument list.
- The Windows plan is exactly `wt -d .`, then `powershell.exe -NoExit -Command "Set-Location -LiteralPath ([Environment]::CurrentDirectory)"`.
- On Windows, `powershellOpensInTheFolder` starts the real fallback in a temporary folder and checks where it ends up.
- The Unix plan is `$TERMINAL`, then the found candidates, with no arguments. An empty override or candidate is skipped.

### Fail-before evidence

The base build is `origin/main` (`15a8fe8`) with only the dispatch extracted into `detail::parseMetadataHeader`, with the same int arithmetic. It is built with clang 18, `-fsanitize=address,undefined -fno-sanitize-recover=undefined`. Each data row was run separately, with `timeout 15`:

```
rc=1  firstIfdOffsetNearIntMax:INT_MAX  runtime error: signed integer overflow
rc=1  firstIfdOffsetNearIntMax:INT_MAX-1  runtime error: signed integer overflow
rc=1  subIfdPointerNearIntMax:INT_MAX  runtime error: signed integer overflow
rc=1  subIfdPointerNearIntMax:INT_MAX-1  runtime error: signed integer overflow
rc=1  asciiValueOffsetNearIntMax:0x7FFFFF00 x 0x200  runtime error: signed integer overflow
rc=1  asciiValueOffsetNearIntMax:0x7FFFFF00 x 0x100000  runtime error: signed integer overflow
rc=1  asciiValueOffsetNearIntMax:0x7FFFFFF0 x 0x20  runtime error: signed integer overflow
rc=1  asciiValueOffsetNearIntMax:0x7FFFFFFF x 8  runtime error: signed integer overflow
rc=1  countTimesTypeSizeWrapIsRejected:RATIONAL 0x20000001 -> 8  FAIL!
rc=1  countTimesTypeSizeWrapIsRejected:RATIONAL 0x20000002 -> 16  FAIL!
rc=1  countTimesTypeSizeWrapIsRejected:SHORT 0x80000001 -> 2  FAIL!
rc=1  countTimesTypeSizeWrapIsRejected:LONG 0x40000001 -> 4  FAIL!
rc=124  pngChunkLengthWrapEnds:  (hang, killed by timeout)
rc=1  webpChunkLengthWrapEnds:XMP copies the wrapped length  AddressSanitizer: heap-buffer-overflow
rc=124  webpChunkLengthWrapEnds:unknown chunk loops  (hang, killed by timeout)
rc=124  webpChunkLengthWrapEnds:EXIF  (hang, killed by timeout)
rc=1  parseFileWithHostileExifIsSafe:  runtime error: signed integer overflow
.../base/src/app/metadata_parser.cpp:210:60: runtime error: 4.29497e+09 is outside the range of representable values of type 'int'   (outOfRangeRationalsFormatWithoutIntConversion)
```

Example of a full sanitizer line (`firstIfdOffsetNearIntMax`):

```
.../base/src/app/metadata_parser.cpp:51:50: runtime error: signed integer overflow: 2147483647 + 2 cannot be represented in type 'int'
```

On the base, `truncatedIfdKeepsCompleteEntries` passes, because main already stopped at a short entry. Its fail-before is a mutation on the fixed code. Replacing the value-size check `if (tiff.canRead(valueOffset, totalBytes))` with `if (true)` gives:

```
FAIL!  : MetadataSafetyTests::truncatedIfdKeepsCompleteEntries() Compared values are not the same
   Actual   (record.items.size()): 3
   Expected (2)                  : 2
```

Five boundary rows passed on the base: first IFD at `0x7FFFFFF7`, `0x80000000` or `0xFFFFFFFF`; sub-IFD at `0xFFFFFFFE`; value offset `0xFFFFFF00`. They were removed, so every remaining row fails before the fix.

`platform_terminal_launch` was run against main's launch plan, transcribed into the same `TerminalLaunch` data in the base worktree (that header was not committed). All 24 Windows rows fail (`wt: …` and `powershell: …` for each of the 12 names):

```
FAIL!  : TerminalLaunchTests::windowsPathIsOnlyTheWorkingDirectory(wt: right ’ quote) Compared values are not the same
FAIL!  : TerminalLaunchTests::windowsPathIsOnlyTheWorkingDirectory(powershell: right ’ quote) Compared lists have different sizes.
...
Totals: 15 passed, 24 failed, 0 skipped, 0 blacklisted, 6ms
```

The Unix rows pass on main, because Linux was already argv-safe. Their fail-before is a mutation in which `$TERMINAL` is launched as `/bin/sh -c "cd '<dir>' && exec <term>"`:

```
FAIL!  : TerminalLaunchTests::unixPathIsOnlyTheWorkingDirectory(sub $(expression))
...
Totals: 2 passed, 12 failed, 0 skipped, 0 blacklisted, 8ms
```

The Windows `platform_integration` expectations (wt `-d .`, PowerShell `{"-NoExit"}`, working directory = folder) fail against main by construction, because main passes `-d <path>` and `-Command`. They can only be run on Windows, by the hosted `viewer` job.

### Targeted ctest (fixed code, Release build from `scripts/linux-bootstrap.sh`)

```
$ ctest -R 'metadata|platform'
1/4 Test #19: platform_integration .............   Passed    0.48 sec
2/4 Test #33: metadata .........................   Passed    0.02 sec
3/4 Test #55: metadata_safety ..................   Passed    0.02 sec
4/4 Test #56: platform_terminal_launch .........   Passed    0.01 sec
100% tests passed, 0 tests failed out of 4
```

The same four were run under ASan+UBSan: clang 18, Debug, `-fsanitize=address,undefined -fno-sanitize-recover=undefined`, `ASAN_OPTIONS=detect_leaks=0`. This includes the existing `metadata` tests.

```
3/4 Test #55: metadata_safety ..................   Passed    0.03 sec
4/4 Test #56: platform_terminal_launch .........   Passed    0.01 sec
100% tests passed, 0 tests failed out of 4
```

### Full offscreen suite (fixed code, once, `ctest -j1`)

```
100% tests passed, 0 tests failed out of 56
Total Test time (real) = 665.28 sec
```

No baseline failures. The budget tests (`folder_grid`, `fs_watch`, `fs_watch_budget`, `cache`, `window_slots`, `recovery_controller`, `input_ui`) passed on the first run. The suite ran after the fuzzer had finished, so the machine was quiet.

### Windows (hosted `viewer` job on `b781d6b`)

[Run 50125870836](https://github.com/dvortsis/glancelot/actions/runs/50125870836): the MSVC build succeeded. The non-budget suite passed (`100% tests passed, 0 tests failed out of 50`), including:

```
16/50 Test #19: platform_integration .............   Passed    0.31 sec
27/50 Test #33: metadata .........................   Passed    0.04 sec
49/50 Test #56: metadata_safety ..................   Passed    0.03 sec
50/50 Test #57: platform_terminal_launch .........   Passed    0.02 sec
```

The advisory budget step also passed (`out of 7`). `guard`, `core (ubuntu-24.04)` and `core (windows-2022)` passed too.

### Fuzz target

To build it:

```
cmake -S . -B build-fuzz -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH=$HOME/Qt/6.8.3/gcc_64 \
  -DCMAKE_CXX_COMPILER=clang++ -DGLANCELOT_FUZZ=ON -DBUILD_TESTING=OFF
cmake --build build-fuzz --target metadata_fuzz
```

The target compiles `metadata_parser.cpp` into itself with `-fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined`. It is off by default and never registered with ctest. It needs `libclang-rt-18-dev` on Ubuntu; the cloud image lacked it, and this session installed it.

The seed corpus is five small inputs generated in the session: a TIFF, a JPEG with Exif, XMP, IPTC and ICC segments, a PNG with tEXt and eXIf, and a WebP with EXIF and XMP chunks. The seeds and corpus were not committed.

**Run 1** (fixed code before the rational fix). It stopped after 103,628 executions with a UBSan report. This is the out-of-range `double` to `int` conversion described above, now fixed and covered by `outOfRangeRationalsFormatWithoutIntConversion`.

```
/home/user/glancelot/src/app/metadata_parser.cpp:336:65: runtime error: 2.14748e+09 is outside the range of representable values of type 'int'
SUMMARY: UndefinedBehaviorSanitizer: undefined-behavior /home/user/glancelot/src/app/metadata_parser.cpp:336:65
```

**Run 2** (final code, 11 minutes, with the crash input added to the seeds):

```
$ ASAN_OPTIONS=detect_leaks=0 ./build-fuzz/metadata_fuzz -max_len=65536 -max_total_time=660 -print_final_stats=1 fuzz-corpus fuzz-seeds
INFO: Seed: 3663866352
#252	INITED cov: 626 ft: 1537 corp: 204/26Kb exec/s: 0 rss: 58Mb
#4184456	DONE   cov: 937 ft: 5097 corp: 1001/1578Kb lim: 16608 exec/s: 6330 rss: 645Mb
Done 4184456 runs in 661 second(s)
stat::number_of_executed_units: 4184456
stat::new_units_added:          6161
stat::peak_rss_mb:              645
EXIT 0
```

There were no sanitizer reports, crashes, timeouts or out-of-memory errors.

### Review round 1 fix (B1), Windows 11, MSVC 2022

`powershellOpensInTheFolder`, with `terminal_launch.hpp` from `da91975`, then with the fix:

```
PASS   : TerminalLaunchTests::powershellOpensInTheFolder(plain)
FAIL!  : TerminalLaunchTests::powershellOpensInTheFolder(brackets)   (prompt: C:\WINDOWS\System32\WindowsPowerShell\v1.0>)
PASS   : TerminalLaunchTests::powershellOpensInTheFolder(typographic quote)
Totals: 4 passed, 1 failed

PASS   : TerminalLaunchTests::powershellOpensInTheFolder(brackets)
Totals: 5 passed, 0 failed
```

`ctest -R 'platform_terminal_launch|platform_integration'`: 0 of 2 pass with the old header, 2 of 2 with the fix.

## Failure and cancellation cases covered

- Every hostile offset, length and count class named in the brief, plus the PNG and WebP length wrap, the WebP XMP over-read and the rational conversion.
- Partial results survive: a valid field next to a hostile one is still reported (`cameraModel`, `isoRating`, the PNG title).
- The real entry point (`MetadataParser::parse`) is covered end to end on a hostile file.
- Terminal: missing `wt.exe` (PowerShell only), a missing or empty `$TERMINAL`, empty candidates and no candidates. The existing Windows tests keep the "wt fails, PowerShell runs" and "both fail" rows, with the new expectations.

## Decisions taken

- **An internal header instead of changing the shared header.** `detail::parseMetadataHeader` lives in `src/app/metadata_payload.hpp`, and the terminal plan in `src/app/terminal_launch.hpp`. This avoided a contract change to `include/glancelot/*`.
  - Alternatives: building the test inputs as files through `MetadataParser::parse`. That would run `QImageReader` and its plugins on every input, and it is slow for the fuzzer. Exposing a public static was the other option.
- **Header-only terminal plan.** The Windows test adapter `#include`s `platform_integration.cpp`, so a header-only plan needs no new link step there.
- **`wt.exe -d .` with the working directory.** Passing the path as a separate argument is not enough for `wt.exe`, because it splits its own arguments on `;`. Microsoft documents `wt -d .` as "open in the current directory".
- **A constant `-Command` for PowerShell (review round 1, B1).** The first version used `-NoExit` alone, as the brief asked. Windows PowerShell 5.1 then ignores a working directory whose path contains a bracket pair such as `[a]` and opens in its install folder. The constant command moves it to the process's real working directory without putting the path in an argument.
- **Skip, don't clamp.** A tag whose declared size exceeds the payload is dropped whole. It is not truncated to what fits.
- **Formatting rationals as doubles.** `%.0f` with `std::trunc` or `std::round` gives identical text for in-range values, and well-defined text for huge ones. Clamping to `INT_MAX` would display a wrong number.
- **Boundary rows removed.** Five rows passed on the base and were dropped, to keep every assertion fail-before (see above).
- **Lengths of 0 and other degenerate inputs.** These are handled by the accessors' own bounds checks; a read reports 0 or an empty value.

## Unverified

- **The viewer's menu item is unverified on a real desktop.** The reviewer started `wt.exe -d .` directly and it opened the right folder for names with `’` and `;`, a UNC path and an already-running window. Nobody has used the viewer's own command on such a folder.
- **Known limit: folders beyond `MAX_PATH`.** Windows refuses to start a process with such a working directory (confirmed in review). The terminal doesn't open, `openTerminal` returns false and the viewer shows "Could not open terminal."
- **Known limit: bracketed folders under `wt.exe`.** When Windows Terminal's shell is Windows PowerShell 5.1, a bracketed folder still opens in the wrong place, as it did before this packet (review N3).
- The fuzz target and the sanitizer runs are Linux/clang only.
- **ui-design-skills:** not applicable; there is no UI change.

## Open questions for the lead

None blocking. One for later: should the fuzz target get a nightly or opt-in CI job? This packet does not add one, because `.github/*` is lead-owned.
