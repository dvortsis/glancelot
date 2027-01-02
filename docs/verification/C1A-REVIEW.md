# C1A review: the XMP sidecar engine

- **Verdict: CHANGES REQUIRED** (three blocking findings)
- **PR:** [dvortsis/glancelot#66](https://github.com/dvortsis/glancelot/pull/66)
- **Base:** `76b9467a3c19808c45066c78517523d560ede75b`
- **Reviewed head:** `499f709e490a870b8038dbb692c918e81147f89d`
- **Date:** December 23, 2026. Fresh reviewer, local, Windows 11, MSVC 2022, Qt 6.8.3, Release. Other builds were running, so times are upper bounds.

The byte editing itself held up: 46,647 random single edits gave exactly the expected bytes, and 93,294 more in sequences gave the expected marks. The three blocking findings are about what the marks mean after another program's edit, the cost of hostile files, and one file name.

## Blocking

### B1. A photo we rejected stays rejected after another program, or the user, gives it stars

`src/app/xmp_engine.cpp:566`, `:602`; test gap in `keptStars` (`tests/xmp_engine_tests.cpp:391`).

Reject writes three marks: rating -1, `xmpDM:pick="-1"` and `good="false"`. A program that changes the rating and keeps properties it doesn't know replaces the -1 and leaves the pick. By the handoff's table darktable is one; for Capture One this is unknown. The engine then still reports a rejection, and giving stars in Glancelot doesn't end it:

```
rejected by us: stars=0 flag=Reject kept=4
then another program sets 3: stars=3 flag=Reject kept=0 conflict=0
  stars 5 -> changed=1 stars=5 flag=Reject     xmp:Rating="5" xmpDM:pick="-1" xmpDM:good="false"
no stars before, other sets 3: stars=3 flag=Reject kept=0 conflict=0
```

This breaks two of the lead's rules: another program's newer rating wins, and giving stars ends the rejection. The result matters because C2 deletes the filtered rejects: a photo with five stars would be among them. The tests miss it because no `keptStars` row has the `pick="-1"` that the engine itself writes.

The handoff keeps stars and rejection together for a real Lightroom rejection. That can stay for reading, but the two cases must be told apart. Suggested:
- A stars edit without a flag always ends a rejection, whichever mark holds it. This is the lead's rule as written. The existing row "stars keep Lightroom's rejection" (`editTable`) asserts the opposite, so **the lead has to decide** whether Lightroom's form is an exception.
- When reading, a rating of 0 to 5 beside our out-of-date `RatingBeforeReject` means that our rejection was lifted. A rejection without earlier stars leaves no such trace, so that case needs a marker too, or `conflicting`.
- The reverse is also open: `pick="0"` or `"1"` beside our -1 (a program that knows only the pick) reads as a rejection. With `"0"`, `conflicting` isn't set either.

Tests: each sequence above, starting from the bytes that `rewrite` returns for a rejection.

### B2. A small file keeps the reader busy for minutes, and cancelling doesn't help

`src/app/xmp_engine.cpp:378`, `:383`; cancel checks at `:150` and `:302`.

The digest hashes the full namespace name again for every element and attribute. A name may be 1 MiB long, and the namespace budget counts lookups, not bytes. `read` pays for this too, although only `rewrite` uses the digest. Every file here is inside all limits:

| File | Parser alone | `read` |
|---|---|---|
| 401 KB, 1 KiB name, 20,000 elements with 2 attributes | 22 ms | 1.4 s |
| 404 KB, 4 KiB name | 17 ms | 5.7 s |
| 416 KB, 16 KiB name | 22 ms | 20.7 s |
| 466 KB, 64 KiB name | not measured | **105 s** |
| 1.8 MB, 1000 KiB name, 199,000 elements | not measured | over an hour, extrapolated; stopped |

Cancelling is checked every 256 tokens, whatever they cost. With a 100 KiB name and 250 attributes per element (414 KB), `read` returned **57 s after the stop request**. So the header's statement that the budget prevents work that grows with the square of the size is wrong.

A second, smaller case is `placeIn` (`:252`): 250 prefixes bound to the XMP namespace on `x:xmpmeta` and rebound on `rdf:RDF`, then descriptions that each declare one prefix. 6,000 of them (194 KB) take 2.6 s. The budget allows about 66,000, so about 29 s, extrapolated.

Suggested: hash each distinct name once and feed a short id or its hash, or limit the length of a namespace name; make the digest only for `rewrite`; look up the prefixes once per description at a bounded cost; check for cancellation by bytes of work as well. Tests: both files, with a generous time limit, and a stop in the middle.

### B3. `IMG.CR2.jpg` is given the sidecar of `IMG.CR2`

`src/app/xmp_engine.cpp:868-870`.

Some programs export `IMG.CR2` as `IMG.CR2.jpg`. The new sidecar for that JPEG is `IMG.CR2.xmp`, which by ASSET-GROUP always belongs to `IMG.CR2`:

```
{IMG.CR2 IMG.CR2.jpg } IMG.CR2.jpg: existing=[] create=IMG.CR2.xmp ambiguous=0
{IMG.CR2 IMG.CR2.jpg IMG.CR2.xmp } IMG.CR2.jpg: existing=[] create=IMG.CR2.xmp ambiguous=0
```

In the first case, rating the JPEG rates the RAW file, and the JPEG doesn't find its own rating again. In the second, `create` names a file that exists, so the edit can never succeed. The plain name must not be used when it is the full name of another file in the folder; `IMG.CR2.jpg.xmp` is right. `GroupingSnapshot` leaves single files out, so `sidecarsOf` may need the listing, or must avoid the plain name when the stem itself ends in a photo extension.

## Not blocking, to fix in the same round

1. **`incomplete` is lost for a single file** (`:851`). It is read from group flags, and a file without companions has no group. `{IMG.CR2}`, cut off, gives `create=IMG.xmp incomplete=0`, although the header promises the opposite (`xmp_engine.hpp:113`). This is exactly when an unseen `IMG.xmp` is likely. The test passes only because its folder has a pair.
2. **Reject and unmark can hide the stars inside a photo.** With no rating in the sidecar, reject keeps nothing and unmarking writes `Rating="0"`, which then overrides a rating embedded in the JPEG. `{stars: 4, Reject}` is refused as `invalid-edit`. The caller can write the stars first and reject in a second edit, but neither the header nor "For C1B" says so. The same happens to a value such as `3.5`.
3. **`verification-failed` isn't always a defect of the engine**, as `xmp_engine.hpp:42` says. All of these are safe refusals, but they block a valid edit or give the wrong reason, and the fuzz target aborts on this value (`tests/fuzz/xmp_fuzz.cpp:23`), so a long run can fail on them:
   - a comment between the root and space-only padding, when the edit uses up every space;
   - removing a label element that stands between CR and LF, or between `]]` and `>`;
   - a file at the element limit without a description (the reason should be `too-many-elements`).
4. **A label edit can drop the kept stars** when the rating of -1 is in a form the engine doesn't read (a qualifier or a comment). `RatingBeforeReject="4"` is removed although the rating is still -1. Rare.
5. **Several darktable colors.** darktable can put more than one color on a photo. Setting a label replaces the whole list. `conflicting` is set, but the handoff should say that the other colors go.
6. **Undoing an edit across padding lines** gives the same size, but not the same bytes: the spaces come back on another line. Harmless. The handoff should not suggest more.
7. **The final comparison doesn't cover every mark.** A stars edit leaves pick and good out of the digest (`touched` in `rewrite`), and the check after it looks only at properties the edit planned. I broke the editor so that a stars edit also deletes the pick, and called it directly: it returned `none` (success) with the pick gone. The current editor doesn't do this, and the author's tests catch that change. But DEP-01's amendment says that an edit is refused if anything else differs. Leave out only what the plan changes, and test it. Declarations of the three edited namespaces are left out in the same way.
8. **Known limit to write down:** if another program sets a rating and later rejects again with -1, our older kept stars count again. The file can't show this.

## What was tried and held

- Attribute and element together, several descriptions, rebound and default namespaces, single quotes, character references, CDATA, comments that look like ratings, nested ratings, empty tags, no description, `xml:lang`, CR, LF and CRLF, a byte order mark, multi-byte text before the edit, no padding and too little.
- `end="r"` is edited like any other packet. That is right for a sidecar, but it isn't stated or tested. Text after the packet is refused as malformed; white space and comments are kept.
- Values: `0`, `-0`, `5.0`, `"3 "`, `+3`, `-1.0` and `&#51;` are read as numbers. `6`, `-2`, `NaN`, `inf`, empty, `1e999`, `3.5`, `0x3` and `4,0` are no rating; a stars edit replaces them, a label edit leaves them.
- Two prefixes for one namespace holding the rating twice in one tag: malformed.
- Limits and refusals: each has its own name and tests at, below and above. DOCTYPE and entities don't get through.
- Memory: 199,000 rating elements (5.2 MB) peaked at 74 MB to read and 136 MB to rewrite.
- Cancelling in the middle of an ordinary large rewrite: refused as `cancelled`, no bytes, 180 ms after the start. **The untested memory use and mid-way cancel would not block by themselves; B2's cancel delay does.**
- The API has no `QObject` and no global state, and results are values.
- `compare`: the same size and time with other content is `Changed`; appeared and vanished are told apart.
- Grant: the changed files match the row. `docs/DEP-DECISIONS.md` is covered by the lead's amendment, and the `.gitattributes` and README are inside the granted corpus folder. No fixed sleeps, user names or paths.

## What was run

The author's suite, unchanged:

```
1/1 Test #69: xmp_engine .......................   Passed    1.43 sec
Totals: 160 passed, 0 failed, 0 skipped, 0 blacklisted, 1351ms
```

My property test builds random documents from pieces with known positions and computes the expected bytes itself, without the engine's digest. It checks the exact result, that repeating an edit changes nothing, that undoing it restores the bytes, that a pick is a single insertion, and random sequences against a small model of the rules:

```
PASS seed 1: 15549 documents, 46647 single edits, 28129 undone byte for byte, 15549 insertions, 93294 edits in sequences, 60 s
```

Its sequences contain only our own edits, which is why B1 needed separate probes. Its first run stopped on a mistake in my expected value, not in the engine; that was corrected.

Mutations of my own, with the author's tests:

| Broken | Tests that fail |
|---|---|
| a stars edit silently drops the pick | 3 |
| byte order mark ignored after a splice | 3 |
| a deeper rating counts | 1 |
| pick beside -1 is no conflict | 1 |
| a cut-off listing is not reported | 1 |
| padding not given back | 1 |
| `IMG.xmp` listed before `IMG.CR2.xmp` | 1 |
| darktable's yellow and green swapped | 1 |
| `read` doesn't say why edits are refused | 1 |
| `Touched` reported as `Same` | 1 |
| **a shadowed prefix is used** (`:253`) | **0, survives** |
| **namespace declarations left out of the comparison** | **0, survives** |
| **`about` without a prefix ignored** | **0, survives** |
| **`colorlabels` in an `rdf:Bag` refused** | **0, survives** |

The unchanged code handles a shadowed prefix correctly (probed). The four survivors need a test each; the first matters most.

## The compatibility table

Checked against public pages, all correct:
- darktable writes -1 for a rejected photo, and reading -1 clears the stars (`src/common/image.c`).
- darktable reads `IMG.xmp` but writes only `IMG.CR2.xmp` (user manual 5.8, "Importing sidecar files").
- ExifTool lists `xmpDM` Pick as an integer and Good as a boolean.
- XMP Basic: `Rating` is -1 for rejected, 0 for unrated, up to 5; `Label` is free text (Adobe's `xmp-docs`).

## Unverified

- Every claim about how the three applications behave with real files.
- Linux: read only through the hosted jobs, which are green on this head. The fuzz target was not run.
- The extrapolated times in B2.
- Which export programs write `IMG.CR2.jpg`.
- The lead's separate commit with the fuzz lines.
