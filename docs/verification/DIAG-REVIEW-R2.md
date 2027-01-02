# DIAG review, round 2

- **PR:** [dvortsis/glancelot#58](https://github.com/dvortsis/glancelot/pull/58), branch `claude/diag`
- **Reviewed:** `git diff 82696e338422af77cf3b56607b3b4d27f7383bcd 7064fc94517d98c927e552aaa917a8924982da0d`
- **Reviewer:** fresh context; implemented none of this packet and did not write round 1
- **Verdict: CHANGES REQUIRED**

The dump rules now hold against everything I planted. Four things block: the new limit on lines drops the messages just before a crash, which round 1 kept; part of a bare photo name can still reach the log; with Qt's own detail turned on, the folder's name does reach it; and two dump filters can be removed without a failing test.

## Blocking

### R2-1. The last lines before a crash are the ones left out

`enqueue` (`src/app/diagnostics.cpp:996`) drops every message once the allowance of 100 lines is used up. It makes no exception for `QtFatalMsg` or errors, and it keeps nothing back for a crash. So the reason for the crash is lost exactly when a fault repeats itself first.

Steps: a program on the library logs 300 different warnings, then one last message, then ends. "Last message" is the text of the `qFatal()` itself in the first row, and a `qCCritical` in the others.

| End | Round 1 head (`82696e3`) | This head |
| --- | --- | --- |
| `qFatal()` | 300 warnings and the last message | 100 warnings, last message **missing** |
| access violation | 300 and the last message | 100, last message **missing** |
| `abort()` | 300 and the last message | 100, last message **missing** |
| normal exit | 300 and the last message | 100, last message **missing** |

```
now fatal 300:
  … I glancelot.diagnostics: 201 lines left out
  … F glancelot.crash: abort 0x40000015 in probe_now.exe+0xa0a2
  … F glancelot.crash: details in app-crash-1.dmp
```

The text of a `qFatal()` is in no other file: the dump leaves it out on purpose.

Wanted: a fatal message is always written. The newest messages that were left out (some tens are enough) are kept in memory and written before the crash line, and at the end of the session. A test for each that floods first. `crashesAreRecorded` logs a single line before the crash, so it can't see this.

A smaller effect of the same change: after a flood the crash takes about 1.2 s instead of 0.1 s. `writeCrash` (line 464) waits for `pendingLines`, but the log thread holds the count back until its second is over, and nothing sets `flushing`. The wait is meant to be 250 ms, but it counts `Sleep(5)` calls, which each take up to 16 ms.

### R2-2. A name's start is still taken as certain when it isn't

`placeAt` (lines 851 to 858) trusts a drive letter, a backslash or a scheme that follows a space. Linux allows `:` and `\` in names, so each can be in the middle of one:

| Text | Written to the log |
| --- | --- |
| `Failed: Secret plan B:final.jpg` | `Failed: Secret plan [rest removed]` |
| `Failed: Secret \x.jpg` | `Failed: Secret [rest removed]` |
| `Cannot open Secret trip:/x` | `Cannot open Secret [rest removed]` |

The first two are photo names without a folder, for which `docs/DIAGNOSTICS.md` promises that the whole text goes. On Windows no file can have such a name. As in round 1, I found no message in today's code that prints one. It is the same kind of gap as B1, and the row "name with a colon" tests only `Trip: Paris.jpg`, with a space.

Wanted: outside Windows, a drive letter or a backslash never counts as a certain start. A scheme counts only if it is a known one (`file`, `http`, `https`, `image`, `qrc`). One test row for each.

The other way round, a drive without a separator is missed when it doesn't follow a space: `path=C:Secret` and `open(D:Secret)` stay whole. Please cover it in the same change.

### R2-3. With Qt's detail turned on, the folder name is in the log

This one is from the real program. A folder named `Ann's Secret 配置`, opened with `QT_LOGGING_RULES=qt.quick.window=true`, three runs of three:

```
… app 47780 D qt.quick.window: Updating child window stacking order for Main_QMLTYPE_0(… title="Ann's Secret 配置 — Glancelot", name="viewerWindow", …)
```

The window title holds the folder's name without a path, so no rule sees it. `qt.quick.focus` prints the title as well. With `*=true` it was in the log in one run of nine, depending on which lines fitted into the limit.

It needs a setting only a developer would use: with the default, and with the `glancelot.*=true` that the document recommends, there was no private name in any run. The document names the gap in general (`Paris`), but not that a real message prints such a name, while it tells people that they can attach the log to a bug report.

Wanted: debug and information messages go to the file only from `glancelot.*` categories (and `default`); Qt's stay on the console. Or the lead accepts it and the document says so plainly. A test with the title in a `qt.*` debug message.

### R2-4. Two dump filters can be removed without a failing test

The same kind of finding as B3 in round 1. Both work today. I removed each one: all 95 tests still passed, and my planted text was then in the dump.

| Removed | What the dump then held |
| --- | --- |
| the register filter for every thread but the crashed one (`copyContext(threads[i].ThreadContext)`, line 434) | text from a second thread's registers, in all 12 kinds of crash I tried |
| the filter for the exception parameters after the second | the text passed in the parameters of `RaiseException` |

Wanted: a second thread that holds the marker in its registers, and an exception with the marker in all 15 parameters.

## Round 1 findings

| Round 1 | Now |
| --- | --- |
| B1 names in the log | Every row of its table is fixed. Open: R2-2, R2-3 |
| B2 crash address | Closed. Jumps to an address made of text and into a heap block full of text leave neither in the file |
| B3 two filters without a test | Closed for those two. Open: R2-4 |
| N1 flooding decoder | Closed for the app's lines, but caused R2-1 |
| N2 a failed dump costs a good one | Closed |
| N3 crash line in a full log | Closed as documented |
| N4 heap or loader lock | Accepted by the lead, documented |
| N5 more text the rule misses | Closed, apart from R2-2 |
| N6 long paths on Linux | Closed, by reading and by the hosted test |
| N7 changes no test noticed | The important ones have tests now |

## Notes, not blocking

- **`..` in a `qrc:/` address.** `qrc:/SecretAnn/../diagnostics/Built.qml` counts as built in, because the lookup tidies the path first (`builtInFileEnd`, line 869), and the folder name stays. A real folder would have to be called `qrc:`. Refusing `..` closes it. Every other imitation I tried was removed.
- **More names that stay:** `Secret.001`, and an extension that starts with an invisible direction mark. The app opens neither.
- **Numbers below 65,536 in the dump.** Fifteen exception parameters can carry fifteen characters, one each (`0x50 0x72 0x69 0x76 …`). That takes an exception raised with one letter per parameter. I think it is fine to keep.
- **More changes no test noticed:** the decoder's smaller log limit; numbers up to five bytes kept on the stack or in registers; the nested record pointer; reuse of a left-over `.tmp`; the line rate never recovering after the first 100 lines (after that a long session would log nothing).
- **Left-over `.tmp`.** A new crash takes the first usable name, so an old `decoder-crash-2.tmp` stays until two crashes overlap. It is at most 2 MiB for each name, but the document's total of 19 MiB leaves it out.
- **A very long module path** (over 512 characters) makes the dump's module list empty, and with it nearly the whole stack. The log line then reads `in +0x1000`. No name leaks.
- **What gets lost with the names:** `ReferenceError: viewer.photo is not defined` keeps its file and line only, `Input/output error` goes completely. Acceptable, but good to know.
- **CMake output.** `Built.qml` holds only a comment, so configuring prints `Expected token 'numeric literal'` for it dozens of times. `import QtQml` and `QtObject {}` would stop that.

## What held

**Dumps.** Text on the stacks of two threads, in the registers of a third, in the parameters, and in the settings folder's name, for 12 kinds of crash: write with text in all registers, `RaiseException` with 15 parameters (two forms), nested record, jump to text, jump into the heap, `abort()`, C++ exception, stack overflow, a program file loaded from a secret folder, one loaded and unloaded again, one under a path over 512 characters. No piece of five characters or more was in a dump, in UTF-8, UTF-16 or reversed, and none of four or more in a log. No module name holds a folder. Every exit code is the one of the crash.

**Names.** About 80 texts: quotes of every kind, apostrophes, hidden files, several names in one message, combining, Hebrew, Cyrillic and Chinese characters, percent-encoding, UNC and `\\?\` paths, line breaks, a name across the 4,000 cut. All as documented, apart from the above.

**Usefulness.** Messages of libpng, libjpeg and libtiff, of Qt Quick and of the app stay whole. From the real app: `qrc:/qt/qml/Glancelot/ui/Filmstrip.qml:125:17: QML QQuickImage*: Image decode failed: Unable to read image data`. Eight damaged and good photos with `Secret` in their names, in the app and the decoder: no name in either log.

**`decoder.log`.** Six decoders flooding at once for 20 s, 169 of them killed while writing: the files stayed at 520,256 and 523,257 bytes, no line was broken, the app's log was untouched, and the next decoder could write.

**Crash files.** Eight decoders crashing at once: three files, all complete; two processes logged `no crash file`. 120 decoders killed at a random moment of the dump: no broken `.dmp`, one `.tmp` left. All older files held open: none lost, `no crash file` logged.

**Safe mode.** Nothing in `GLANCELOT_CONFIG_DIR`, nothing left after a normal exit, and the dump and log in the temporary folder after a crash.

**Tests.** `diagnostics` on Windows: 95 passed, 0 failed, 0 skipped, 37 s. No fixed sleep without `// sleep-ok:`. All hosted checks are green on this head: `ci-ok`, `guard`, both `core` jobs, `viewer`, `fuzz-smoke`, and `linux-viewer` with 68 of 68.

## Mutations

Fifteen, one at a time, all 95 tests each time. The source was restored afterwards and `git status` was empty.

| Caught (5) | Not caught (10) |
| --- | --- |
| decoder's crash line in the app's log; a free slot not preferred; line breaks kept; a relative path's start taken as certain; an unfiltered crash address | the two in R2-4; the six under "Notes" (stack and registers counted apart); no wait for waiting lines before a crash, and no flush after a fatal message, which cover for each other |

## Start-up cost

New and base in turn. "Base" is this head without the two `Session` lines. Other builds were running on the PC.

| | Base | New |
| --- | --- | --- |
| Decoder, start to exit, 200 runs each | 37.33 ms (33.44 to 43.12) | 40.25 ms (35.89 to 45.79) |
| the same, an earlier 100 each | 35.40 ms (33.85 to 38.02) | 37.69 ms (36.24 to 40.67) |
| App, start to exit with `--quit-after 100`, 10 runs each | 2,499 ms (1,862 to 2,920) | 2,590 ms (2,067 to 3,038) |

The decoder is 2 to 3 ms slower in both series, where the handoff found no difference. The app's numbers spread too much to say anything. Please measure the decoder again on a quiet PC.

## Unverified

- R2-2 on a real Linux system: the function is the same on both, and I ran it on Windows.
- A really full disk, a real Windows Error Reporting report, ARM64, and the Linux handler beyond reading and the hosted tests.
- The full gate and `docker build`.
