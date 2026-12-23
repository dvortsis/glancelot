# DIAG review

- **PR:** [dvortsis/glancelot#58](https://github.com/dvortsis/glancelot/pull/58), branch `claude/diag`
- **Reviewed head:** `82696e338422af77cf3b56607b3b4d27f7383bcd`, against merge base `1157ace1301de9da989f71bbabed902414387ce5`
- **Reviewer:** fresh context; implemented none of this packet
- **Verdict: CHANGES REQUIRED**

The crash handler and the log hold up well. What blocks is privacy: three gaps in the rules, and two protections that no test guards.

## Blocking

### B1. Part of a photo's name can reach the log

`docs/DIAGNOSTICS.md` says "A photo name without a folder is replaced too." These inputs to `reducePaths()` show where that fails:

| Text | Written to the log | Cause |
| --- | --- | --- |
| `Failed: Ben's cat.jpg` | `Failed: Ben'<path .jpg>` | `reduceNames`, `src/app/diagnostics.cpp:825`: the walk back stops at any quote, so also at an apostrophe in the name |
| `"Ann's cat.jpg" could not be read` | `"Ann'<path .jpg>" could not be read` | the same |
| `Failed: my holiday.apng` | unchanged | `.apng` is missing from the list in `photoExtension`, line 792, but the app opens it (`src/core/navigation.cpp`, `imageCategory`) |
| a path with a line break in a folder name: `C:/Users/Ann/First⏎Secret half` | `<path> \| Secret half` | `reducePaths` handles each line on its own. Linux allows such names |
| a message over 4,000 characters, cut inside `SecretName of Ann and Ben.jpg` | `…: SecretName of Ann` | `enqueue` cuts the text before the names are removed, so the extension is gone |

I found no message in today's code that prints a bare name with an apostrophe. The rule still promises it, for Qt's messages and for later code.

Wanted: each of these fixed or, for the line break and the cut, at least handled by dropping the uncertain rest; a row in `pathsAreReduced` for each; and a test that every extension the app opens is in the list.

### B2. The crash address is written to the dump unfiltered

`copyWithoutPrivateValues` (`diagnostics.cpp`, case `ExceptionStream`) filters `ExceptionInformation` and the registers, but copies `ExceptionRecord.ExceptionAddress` and the nested record pointer as they are. When the program jumps to a damaged address made of text, that text is in the file.

Steps: start a session, call a function pointer with the value `0x4d61726b6572` ("Marker"), read the dump:

```
calltext.dmp 44929 ExceptionAddress=0x4d61726b6572 at file offset 0x660 [('rekraM', 'u8', '0x660')]
```

It is at most eight bytes, but `docs/DIAGNOSTICS.md` says every such value is left out. `anAddressMadeOfTextIsLeftOut` writes to the address and never jumps to it, so it can't see this.

Wanted: the same `allowed()` rule for both fields, and a test that jumps.

### B3. Two privacy protections can be removed without a failing test

Both work today. I removed each one, confirmed that private text then is in a dump, and all 75 tests still passed.

| Removed | What the dump then held | Why no test noticed |
| --- | --- | --- |
| `MiniDumpFilterModulePaths` | the full folder of the crashed program, user name included | The secret in `crashFilesHoldNoPrivateData` is never in the program's own path, and the home folder check only works for a build below the home folder |
| the stack filter for every thread but the crashed one | text from another thread's stack | Only the crashed thread has the marker on its stack |

Wanted: a check that no module name holds a folder, and a second thread with the marker on its stack.

## Notes, not blocking

- **N1. One decoder can empty the log.** The 3 MiB are shared, with no part kept for the app. A process that logged a common JPEG warning in a loop removed all 201 app lines within 0.5 s (30,867 messages). A limit per decoder process would fix it.
- **N2. A crash file that fails costs an old one.** With five files present, the oldest is emptied before the new dump exists. With a writer that hangs, four files were left, and the log said "details in app-crash-1.dmp", which was gone.
- **N3. A crash line is lost when the log is full.** It is not written once the file is at 1 MiB, and only an ordinary message moves the file on. The dump is still made.
- **N4. A crash while the thread holds the heap lock or the loader lock** takes the full 5 s and leaves neither file nor log line. The process then ends with the right code. Worth a line under "When there is none".
- **N5. More text the rule misses:** `\Users\Ann\x` and `\Device\HarddiskVolume3\Users\Ann\x` (one leading backslash), `..\Ann\x`, `D:Ann\x`, percent-encoded paths without a photo extension, a name with `: ` in it, `IMG_Ann.jpg_original`, and names with an extension outside the list. The document names only relative folders as a gap.
- **N6. Linux, by reading only:** `readModules` cuts a line of `/proc/self/maps` at 511 characters. For a program file with a longer path, part of a folder name would be taken as the file name.
- **N7. More changes that no test noticed:** no room kept for the crash line, no `SetThreadStackGuarantee`, logging not stopped when the session ends, no check for a dump that is too large, half a dump kept, no limit on the queue, `..` in a path of the app's own files, no cut at 1,000 characters. The one for the end of the session protects safe mode's deleted folder and deserves a test.
- **N8. Grants.** `docs/DIAGNOSTICS.md` and `src/worker/main.cpp` are not in the row's list, though the handoff says all files are granted. The lead's brief names the worker's two lines.

## What held

**Crashes on Windows.** A separate program on the same library, each kind with and without a session. Every exit code was the same:

| Kind | Exit code | Time with a session | Crash file |
| --- | --- | --- | --- |
| access violation | `c0000005` | 0.2 s | yes |
| own exception code | `e0001234` | 0.1 s | yes |
| pure virtual call | `c0000409` | 0.3 s | yes |
| C++ exception on another thread | `c0000409` | 0.6 s | yes |
| fast-fail, invalid parameter | `c0000409` | 0.3 s, 0.4 s | none, as documented for faults that end the program at once |
| stack overflow on another thread | `c00000fd` | 0.2 s | yes |
| two threads, access violation and abort | `c0000409` | 0.3 s | one |
| 200 more threads | `c0000005` | 0.4 s | yes, 606 KB |
| 3 GB of memory in use | `c0000005` | 2.5 s (1.3 s without) | yes, 46 KB |
| loader lock held, heap lock held | `c0000005` | 5.1 s | none |
| writer that hangs | `c0000005` | 5.1 s | none |

**Dumps.** The marker text on the stacks, the settings path and the user name were not in any of the dumps of the unchanged code apart from B2, in UTF-8 or UTF-16. The only folders are the Windows folder and the build folders of Qt's and Microsoft's own symbol files.

**Decoder.** Twelve generated broken files (PNG, TIFF, JPEG, SVG, WebP, GIF, TGA, APNG) with marker text in names, comments, profiles and tags: no marker in the log. The app outlived crashing decoders with exit code 0, and a photo name with an apostrophe and Chinese characters was not in the log.

**Log.** Under a flood the three files stayed at 3,083,059 bytes. With `glancelot.1.log` held open the current file stopped at its limit. A linked folder and a read-only log did no harm.

**Safe mode.** A crash left the dump and the log in the temporary folder. A normal exit left nothing.

**Linux.** Read line by line: the handler makes only async-signal-safe calls, has an alternate stack on the main thread, a time limit through `alarm`, and ends with the default action. Files are created with 0600 and folders with 0700.

**Tests.** On the unchanged head, on Windows: `diagnostics` 75 passed, 0 failed. `recovery_process`, `recovery`, `recovery_startup`, `decode_client`, `thumbnails`, `build_info` and `literal_text_ui` (SAFETY-02's no-network test) passed, 8 of 8 programs. Hosted `linux-viewer`, `viewer` (Windows, full suite), both `core` jobs, `fuzz-smoke`, `guard` and `ci-ok` passed on this head. No fixed sleep without `// sleep-ok:`.

## Mutations

Fourteen, one at a time, all 75 tests each time. The source was restored afterwards and `git status` was empty.

| Caught (4) | Not caught (10) |
| --- | --- |
| no wait for the log at exit; log limit times eight; the runtime's own filter not called; control characters kept | the two in B3; the eight in N7 |

## Other PRs

`git merge-tree` with PRs 54 (`6249d3c`), 57 (`9e87c93`), 59 (`8f26588`) and `main` (`ff56b6c`): clean. PR 57 changes other parts of `src/worker/main.cpp`. PR 55 (`9ff5ffc`) conflicts in `CMakeLists.txt`: both add an include line at the same place, and both lines stay.

## Unverified

- A real Windows Error Reporting report: the crash children ran with its dialog off.
- A really full disk on Windows, and ARM64.
- The Linux handler beyond the hosted tests and reading.
- Startup time: I did not repeat the handoff's measurement.
- The full gate and `docker build`.
