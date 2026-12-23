# FMT-FIXTURES review, round 2

**Verdict: APPROVED** at `dbdc82f19e1d94e88c73cac116f44cc0ccb2619d`; see "Confirmation" at the end. At `16a4687` it was CHANGES REQUIRED, and the text up to there describes that head.

- **Pull request:** 74, `claude/fmt-fixtures`
- **Reviewed:** `8cfbd08d2267d6b099b5808d7e9cdd94a1d4ef94`..`16a468792318cfe7b1171687912b00fcd9f9f357`, the fix diff only
- **Round 1:** `docs/verification/FMT-FIXTURES-REVIEW.md` on `claude/review-fmt-fixtures`
- **Reviewed on:** Windows 11, MSVC 2022, Qt 6.8.3. The reviewer didn't work on the packet.

Findings 2 and 3 of round 1 are closed, and the C++ part needs no change. Every case that round 1 named for finding 1 is caught too. But the page check still passes four other forms that it says it refuses. The fix is about four lines and mechanical.

## Blocking

### 1. The page check still passes some tables that it can't read

The script's description says that anything else in the section that may show as a table is an error, and so is anything that may hide one. The handoff says the same. Each of these changes to the real page passes. GitHub's Markdown API rendered the same constructs in small samples as described.

| Change | What GitHub shows | Cause in `scripts/ci/check_capabilities.py` |
| --- | --- | --- |
| `Also shown`, `:--`, `HEIC` on three lines, also in a quote | A table with one column | Line 104 looks only for a `\|` |
| After the last row, a line with only a no-break space, then `HEIC` | Two more rows of the claimed table | Line 95: `strip()` takes that line for an empty one |
| `<pre>` or `<?x` on a line before `## Image formats` | Neither table: `<pre>` shows them as plain text, `<?x` shows nothing | Line 80 looks for HTML from the heading on; line 79 looks for comments and code from the top of the page |
| A row that starts with two `\|` | An empty first cell, all others moved by one, the last one dropped | Line 64: `strip("\|")` takes off every `\|`, not one |

None of them is on the page today, and no claim on it is wrong.

**Fix:** look for HTML in `lines[:end]`; end a table only at a line of spaces and tabs; take off one `|` at each end; outside the two tables, refuse a delimiter line with a colon and no `|`. Add the four cases to the self-test. With these four edits in a scratch copy, all four cases fail, the real page passes and the self-test passes.

## Not blocking

1. **An APNG without its `acTL` chunk goes unnoticed.** Without it, the file is a plain PNG. `pngFacts` (`tests/format_fixture_tests.cpp:169`) counts `fcTL` chunks only, so with `acTL` removed from both APNG files every test still passed. The gap "Animated" would then test nothing. The files are right today (Pillow finds 3 frames). Compare the number of pictures in `acTL` with the count. Worth doing in the same round.
2. **`tiffFacts` (line 276) checks the number 42 only for `II` files.** For an `MM` file with 43, only `decodes` fails, which is enough.
3. **`gifFacts` (line 207) reads six bytes without a check,** so a file of 3 to 5 bytes that starts with `GIF` would be read past its end. This is test code and reads only generated files.
4. **The page check doesn't see** a heading with a leading space or an underlined one inside the section. Both show the tables, only under another heading.

## Round 1's findings

| Finding | Result |
| --- | --- |
| 1. Page check | The named cases are caught; the ones above are not |
| 2. Format and variant of the files | Closed |
| 3. Known gaps, better and worse | Closed, for the photo and the thumbnail each |
| Baseline TIFF fields | XResolution, YResolution and ResolutionUnit are in every TIFF fixture and every page |
| 4:2:0 shifted by one pixel | `decodes(jpeg-colour-420.jpeg)` fails, for a shift to the right and for one down |
| `docs/DOCKER.md` line 33 | True: the Docker build copies `scripts` and `tests` and runs the whole `ctest`, with `format` (TGA) and `format_fixtures` (WebP) |

## What was checked

### The parser in the test

- **Independent:** it reads the bytes itself, and uses neither Qt's image readers nor anything from the generator.
- **Right by the specifications:** the offsets and meanings were read against the formats' layouts. For all 68 files that aren't RAW, format, size and frame count agree with Pillow 13.0.0. So do depth, compression, tiles or strips, sampling, progressive, profile and orientation where Pillow reports them. It didn't report GIF interlacing or the kind of WebP. The RAW lines were only read.
- **Bounded:** 59,266 shortened files, cut from all fixtures, ended without a crash. The slowest took under 9 ms. The case in note 3 was left out.
- **Something simpler?** No. Fixed checksums don't work, because zlib versions pack differently. Qt reports the format but not most variants. 20 of the 21 wrong files below decode to the right pixels, so only a look at the bytes finds them.

### Mutations of the parser

`everyFixtureIsWhatTheListSays`, one part broken at a time. All 12 are noticed.

| Broken | Files that fail |
| --- | --- |
| Progressive marker | 1 |
| JPEG sampling | 1 |
| PNG depth | 11 |
| PNG interlacing | 1 |
| GIF colour table size | 4 |
| WebP alpha bit | 2 |
| BMP top row first | 1 |
| TIFF tiles | 2 |
| TIFF compression | 5 |
| TIFF values inside the entry | 29 |
| TIFF number 42 | 17 |
| Linked directories in RAW | 5 |

### Mutations of the files

- **21 files with another format or variant** at once, among them an ICC file without a profile, a turned TIFF stored turned, big-endian as little-endian, a 4-bit palette at 8 bits, 4:2:0 at full resolution and a RAW preview as a plain JPEG. All 21 fail in `everyFixtureIsWhatTheListSays`. `decodes` finds one of them.
- **More:** strips instead of tiles, a lossless WebP with an extra alpha chunk and a RAW with another layout fail as well. The missing `acTL` doesn't (note 1).

### Mutations of the known gaps

The decoder was changed to give another result for the seven gaps (one file each; `jpeg-ycck.jpg` was left out), for the photo only and for the thumbnail only.

| Result instead | Photo only | Thumbnail only |
| --- | --- | --- |
| The right picture | 6 of 6 fail | 6 of 6 fail |
| A mirrored picture | 7 of 7 fail | 7 of 7 fail |
| Another error | 7 of 7 fail | 7 of 7 fail |

The animated APNG isn't in the first row, because its first picture is right already. With a file that does play in its place, `playsAndPages` fails.

### The page check

42 changes to the real page: 30 are caught. The 12 that pass:

- six are in the finding above: the one-column table, plain and in a quote, the no-break space, the double `|`, `<pre>` and `<?x`;
- `<!X` before the section hides the tables in the same way, and the same fix catches it;
- `<details>` and `<script>` before the section also pass. GitHub folds the tables into a closed section for the first and prints the second as text. The same fix catches both;
- the two headings of note 4 pass;
- a picture whose text makes a claim. A table check can't cover that, nor a claim in prose, as the script says.

### Results

```
Windows, unchanged head
Totals: 173 passed, 0 failed, 0 skipped, 0 blacklisted, 21032ms

$ python scripts/ci/check_capabilities.py
docs/SUPPORTED-CAPABILITIES.md matches tests/format-fixtures.json: 42 variants.
$ python scripts/ci/test_check_capabilities.py
Ran 6 tests in 0.002s
OK
```

Hosted run 51392916325 on this head: all jobs passed.

```
viewer        73/77 Test #73: format_fixtures   Passed    8.86 sec    100% tests passed, 0 tests failed out of 77
linux-viewer  72/76 Test #72: format_fixtures   Passed    2.02 sec    100% tests passed, 0 tests failed out of 76
```

- No fixed sleeps in the diff.
- The changed files are those of the grant, with the lead's additions; the pull request has the `lead-grant` label.

## Unverified

- The Docker build and the full gate.
- Files from real cameras and other programs; all fixtures are generated.

## Confirmation

**APPROVED.** Only `16a468792318cfe7b1171687912b00fcd9f9f357`..`dbdc82f19e1d94e88c73cac116f44cc0ccb2619d` was checked, by the same reviewer. The fix is mechanical.

- **The four forms fail now,** on the real page and in the self-test, which has six new cases for them. With the previous script, exactly those six fail. The one-column table is also caught with `:-:`, in a quote and in a list; `<!X` and `<details>` before the section are caught too.
- **The page as it is passes.**
- **`acTL`:** by reading, a missing chunk or another count adds "unknown" to what the test finds in the file, so the comparison with the list fails. The author's run shows it for both APNG files. The C++ part wasn't built or run again here.
- Notes 2 to 4 are unchanged and don't block.

```
$ python scripts/ci/check_capabilities.py
docs/SUPPORTED-CAPABILITIES.md matches tests/format-fixtures.json: 42 variants.
$ python scripts/ci/test_check_capabilities.py
Ran 6 tests in 0.004s
OK
```

**Unverified:** hosted CI on this head was still pending. The author reports 173 passed on Windows.
