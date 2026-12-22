# SAFETY-02 review

- **PR:** [dvortsis/glancelot#36](https://github.com/dvortsis/glancelot/pull/36), branch `claude/safety-02`
- **Reviewed head:** `d795ba02acd916a2bc219294e65fe3804bf230f2`, against merge base `c26891d656d2731828bc25d07269e19f58b8d69d`
- **Reviewer:** fresh context; implemented none of this packet
- **Verdict: CHANGES REQUIRED**

This document stays at the level of detail of the queue row. The full detail of each finding went to the lead privately.

## Blocking

- **B1. Parser caps.** The three caps work as described, but they do not yet bound all of the parser's work on one file. Detail is with the lead.
- **B2. No network from the QML engine.** The barrier's URL decision does not match everything the handoff says it covers. No way to reach this from the interface was found. Detail is with the lead.

Both need small changes and a test each. Neither is a regression from this PR.

## What was checked

- **Plain text.** A separate count of `ui/` found 156 text elements, all with `Text.PlainText` in their own body. Every control that keeps a built-in label is one of the seven fixed favourites rows. Dialog titles are fixed text and counts. C++ paints text only with `drawText`. No string relied on markup.
- **Look.** Seven ordinary strings, including line breaks, wrapping and non-Latin text, measured the same width and height with and without the new setting.
- **Engine.** The app has one QML engine, and the barrier is installed before it loads anything.
- **Program paths.** Every process start in `app/` and `src/` was read. All use a full path on Windows.
- **Parser caps.** The limits are far above what the parser reads from ordinary camera files, and a generated 40-page TIFF still gave its values. Rows read before a cap are kept.

## Mutations

Each one changed one thing, on the reviewed head. The unmodified tests passed first with the same function filters. A mutation counts as caught when the test program exited with a small failure count; the names of the failing functions were not captured.

| Part | Caught | Not caught | Inconclusive |
|---|---|---|---|
| Plain text | 6 | 0 | 0 |
| QML engine barrier | 4 | 0 | 2 |
| Program paths | 6 | 0 | 0 |
| Parser caps | 6 | 1 | 0 |

## Non-blocking

- **N1.** One parser cap is not tested across several metadata blocks of one file. The code is right; only the test is missing.
- **N2.** Making the shared tooltip literal creates it at start-up: about 2 to 6 ms once, measured in three fresh processes. It was created on first use before.

## Tests run

Windows, Qt 6.8.3, MSVC 2022, on the reviewed head:

```
platform_integration .............   Passed    0.68 sec
metadata .........................   Passed    0.13 sec
metadata_safety ..................   Passed    0.11 sec
platform_terminal_launch .........   Passed    3.91 sec
literal_text_ui ..................   Passed   13.29 sec
100% tests passed out of 5
```

Hosted run 51022461082 on the same head: `guard`, both `core` jobs, `linux-viewer`, `viewer` and `ci-ok` passed.

## Unverified

- Two mutations of the QML engine barrier hit the 60 s limit and one was not run, so they show nothing either way.
- The merge with PR 40 was not tried: PR 40 is on `main` now, and the author adds the missing lines when merging it.
- The full suite, `docker build` and the full gate were not run, as instructed.
- No physical display, real Explorer or Windows Terminal window, or network share was used.
