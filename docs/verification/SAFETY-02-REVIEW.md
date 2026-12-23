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

## Round 2

- **Head:** `07bafefec37ca773a90bfa8ec1accea2198c1153`
- **Reviewer:** a new session; implemented none of this packet and did not write round 1
- **Scope:** `git diff 5fa6f64 07bafef` (8 files) and the merge of `main` at `5fa6f64`. The rest of the PR stands as reviewed in round 1.
- **Verdict: APPROVED.** No blocking findings.

This section stays at the level of detail of the queue row, like the rest of the document. The lead has the details.

### Round 1 findings

| Finding | Result |
|---|---|
| B1, parser caps | Fixed. The parser's work on one file stayed bounded in every case tried, up to the largest header it reads |
| B2, no network from the QML engine | Fixed. On Windows only drive-letter paths and the app's own folders are accepted |
| N1, one cap not tested over several blocks | Fixed, with a test |

### What was checked

- **Merge of `main`.** No conflict was resolved by hand: the merge matches git's own automatic result.
- **Metadata counting.** The new check was compared with Qt's XML reader on 4.3 million generated texts. It never counted less than Qt read. In the refusals that were printed, the text held a document type declaration, which XMP doesn't allow.
- **Ordinary photos.** Simple packets gave the same title and creator as on `main` in UTF-8, UTF-16 and UTF-32, with and without a byte order mark, with padding, and with two packets in one file. By estimate, the limits leave clear room above what Lightroom, Camera Raw, Photoshop, Capture One and darktable write, including long histories. No files from those programs were used.
- **One deliberate change.** A packet that declares an encoding other than Unicode is now read as Unicode, so its accented letters may show wrongly. XMP requires Unicode.
- **URL check.** About 50 spellings by hand and 3 million generated ones, with no network share contacted. On Windows, none of the accepted ones named another computer. Relative addresses are checked again after they are resolved. No local file that the app needs was found to be refused, on Windows by test and on Linux by reading.
- **Accepted limit.** A mapped network drive has a drive letter, so it counts as local.
- **UI changes.** `AboutBuildInfo.qml` and `ThemePicker.qml` only gain plain-text settings. The new source rule reports the element types it names, and its test covers both outcomes.
- **Public texts.** The PR body, handoff and header comment follow the disclosure rule.

### Mutations

Eleven, chosen to add to the author's list. Each was built and run against `metadata_safety` or `literal_text_ui`, then reverted.

| Part | Caught | Not caught |
|---|---|---|
| Metadata counting | 3 | 4 |
| URL check | 2 | 2 |

Three of the six that were not caught are test gaps (N3). By reading, the other three make no difference that matters.

### Non-blocking

- **N3.** Three details of the metadata counting have no test that would notice a break. The code is right in each.
- **N4.** The lead's text-surface list lacks the note label in `ThemePicker.qml`. The label itself has the plain-text setting.

### Tests run

Windows, Qt 6.8.3, MSVC 2022, on this head, on the performance cores:

```
platform_integration .............   Passed    0.88 sec
metadata .........................   Passed    0.14 sec
metadata_safety ..................   Passed    0.45 sec
platform_terminal_launch .........   Passed    3.88 sec
literal_text_ui ..................   Passed    9.73 sec
100% tests passed out of 5
```

Hosted run 51066086714 on this head was still going at the time of review: `guard` and both `core` jobs had passed, and `viewer` and `linux-viewer` were running.

### Unverified

- Round 2 on Linux, until `linux-viewer` finishes.
- A mutation that removes the `ThemePicker.qml` setting. It was waiting for a build slot; the handoff reports that the source check catches this kind of omission.
- The full suite, `docker build` and the full gate.
- Real network shares, and starting the app from one.
