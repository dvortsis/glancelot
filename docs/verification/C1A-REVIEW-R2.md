# C1A review, round 2: the XMP sidecar engine

- **Verdict for PR 66: CHANGES REQUIRED** (three findings, all small to fix)
- **Verdict for the CI lines of PR 68: APPROVED**, but no status is posted on its head. See "PR 68".
- **Reviewed head, PR 66:** `ac7fef59cd52697bf8bfc2b984a9c90ea44c2149`
- **Fix diff:** `499f709e490a870b8038dbb692c918e81147f89d..ac7fef59cd52697bf8bfc2b984a9c90ea44c2149`
- **Reviewed head, PR 68:** `26cf376b0a56909ff3a4620f50f07e68f67d0baa`
- **Date:** December 23, 2026. Fresh reviewer, local, Windows 11, MSVC 2022, Qt 6.8.3, Release. Other builds were running, so times are upper bounds.

The three blocking findings of round 1 are closed as they were written. The rejection rules, the byte editing and the linear reading held up against new programs of my own. What blocks are two ways left for a photo to read as rejected when it shouldn't, and two protections without a test.

## Blocking

### R2-1. A file about two resources, or with two `rdf:RDF`, can read as rejected, and the user can't lift it

`src/app/xmp_engine.cpp:607`, `:619`: `judge` and `stateOf` never look at `Document::editRefusal`. It is set at `:508` (several subjects) and `:405` (the second `rdf:RDF`, commented "which counts is anybody's guess").

```
two subjects, 5 stars and the other's pick -1
  read: none stars=5 flag=Reject kept=0 conflict=0 edit=several-subjects
  edit stars=5   -> several-subjects
  edit flag=None -> several-subjects
two subjects, the second rejected (-1)
  read: none stars=0 flag=Reject kept=0 conflict=0 edit=several-subjects
two rdf:RDF, -1 in the first and 5 in the second
  read: none stars=0 flag=Reject kept=0 conflict=0 edit=unsupported-form
  edit stars=5   -> unsupported-form
```

The lead's rule is that doubtful files never read as rejected. The engine finds these files too doubtful to edit, but still reports the rejection, without `conflicting`. In the third file the marks even contradict each other. Every edit is refused, so giving stars can't end the rejection, and "delete rejected photos" would take the photo. Such files are rare and break the XMP rules, but the fix is small: with either of these reasons, never report `Reject`, and set `conflicting`. Add both to `doubtfulFilesAreNotRejected`.

### R2-2. `IMG.SRW.jpg` still gets the RAW's sidecar, for RAW formats the viewer doesn't know

`src/app/xmp_engine.cpp:1001`, `namesAPhoto`. This is round 1's B3 for other cameras:

```
{IMG.SRW IMG.SRW.jpg IMG.SRW.xmp } IMG.SRW.jpg: existing=[IMG.SRW.xmp ] create= ambiguous=0 incomplete=0
```

The same holds for 3FR, RWL, CRW, X3F, KDC, DCR, ERF, MEF, MOS, MRW, GPR, RAW and PSD. If darktable rejected the RAW, the JPEG reads as rejected. Rating the JPEG rates the RAW. The grouping drops the RAW, because it has no role for it, so nothing warns. The handoff does say that only known formats are covered.

Fix: add the known RAW extensions (and PSD) to the engine's own list. `everyPhotoFormatOwnsItsFullName` then has to allow more formats than the viewer knows, and should name the extra ones.

### R2-3. Two protections have no test that can fail

| Broken | Tests that fail | What it protects |
|---|---|---|
| `:403`, `meta_ = true`: an `rdf:RDF` under any root counts | **0** | marks in a file that isn't XMP |
| `:709`, the `simple(...)` condition for cleaning up after a label edit | **0** | a qualifier on `xmpDM:good`, or a comment, that the cleanup would delete |

The code is right in both cases, by reading. One row each is enough.

## Not blocking

1. **For the lead: rejected here, then rated by a program that drops our property.** What is left is rating 3 with pick -1, which reads as rejected with 3 stars, exactly like Lightroom's own rejection. It follows from the decided rules, and the file can't show the difference, so it isn't a finding against the code. But it is the feared case: a photo the user has given stars is still rejected. Stars given in Glancelot do end it. The handoff's "Unverified" names only the loss of the stars. It should name this too, and "delete rejected photos" could list rejected photos that have stars separately.
2. **For the lead: another program removes the rating instead of changing it.** `RatingBeforeReject="4"` with no rating reads as 0 stars and not rejected, and the next edit discards the 4. The author's table says so, and it is safe for deletion. But nobody gave a newer rating, so the 4 could be shown and kept. `hasStars` is false there, which helps the caller.
3. **For the lead: a real rejection that stars can't end.** With rating -1 and an `xmpDM:good` that has a qualifier, the photo reads as rejected with `editRefusal` none, and giving it 5 stars is refused as `unsupported-form`. The rejection is genuine and the refusal is safe, but it goes against "giving stars always ends a rejection", and the caller isn't warned beforehand. Either say so in the header, or report it in `editRefusal`.
4. **Stopping takes longer than the 50 ms that the decision assumes.** The check runs between tokens, and one tag can be 7 MB; the steps after the parser don't check at all. Longest delays here: 432 ms (seven attributes of 1 MiB made of character references), 220 ms (199,990 ratings). The slowest edit took 1.6 s (8 MB of descriptions with a rating each). Nothing hangs. The handoff's "Stop" column should say this.
5. **`verification-failed` is still not always a defect of the engine**, as `xmp_engine.hpp` says and the fuzz target assumes. All of these are safe refusals of a valid edit:
   - the file's own prefix is 250 bytes long and a rating is added, so the name passes 256 bytes;
   - a label between two texts of 600 KB is removed, so the texts together pass 1 MiB;
   - padding of 1 MiB, and an edit that shrinks the file;
   - several `<?xpacket end?>` with one space between them, and an edit that uses up the last space. Measured on a file of 8 MB; by reading, a small file does the same, so the fuzzer could find it.
6. **Undoing doesn't always give the same size**, as the handoff says. If an edit uses up the last space of a tiny padding, there is no padding left to give it back to, so the file ends a few bytes shorter. Harmless.
7. **More than 16 files with one stem:** for `IMG.CR2` with `IMG.CR2.xmp` there, `existing` is empty and `create` names the existing file, with `incomplete` false. The handoff tells C1B to create without overwriting, so nothing should be lost. A group at `kMaxMembers` should count as incomplete.
8. Four more mutations survive. The first can't be reached while lexer and parser agree. The next two only turn an edit into a refusal, by reading the code. The last makes a stop somewhat later.
   - the lexer and the parser may disagree about a tag;
   - prefixes of a closed element are remembered;
   - a default namespace counts as a prefix in a later description;
   - no cancel check in `screen()`. The comment in `cancelsInTheMiddle` says that a stop after a tenth covers it, which this shows isn't so.

## Round 1, point by point

| Finding | State |
|---|---|
| B1, rejections that don't end | Closed |
| B2, minutes of reading | Closed |
| B3, `IMG.CR2.jpg` | Closed for the formats the viewer knows; see R2-2 |
| 1, `incomplete` for a single file | Closed |
| 2, stars inside the photo | Closed |
| 3, `verification-failed` | The three named cases are fixed; four others are above |
| 4, label edit and an unreadable -1 | Closed |
| 5 and 8, notes to write down | Closed |
| 6, undo across padding | Written down, but see point 6 above |
| 7, the final comparison | Closed |
| Four surviving mutations | Each has a test, by reading; I didn't repeat the mutations |

## What was run

**The author's suite**, unchanged: `Totals: 460 passed, 0 failed, 0 skipped, 0 blacklisted, 10470ms`

**The rejection table.** I wrote the rules from the lead's decisions and read the marks with a small parser of my own. All 256 combinations, 40 variants each: attributes and elements, up to three descriptions, odd prefixes (also a non-ASCII one, and `xmp` for another namespace), references, CDATA, doubled and unreadable marks, and a rating of -1 inside a list as a decoy. Eight edits on each:

```
table: 10240 documents, 81920 edits, 0 failures
```

For the 256 plain combinations my rules and the author's table agree. `good="true"` beside a rejecting pick is the author's addition; it errs on the safe side.

**Sequences** of ten steps, ours mixed with another program's (stars, -1, pick with `good`, our property dropped, the rating dropped):

```
sequences: 10760, steps 107600, failures 0; other program rated a photo that stays rejected without our property: 533; kept stars dropped by another program: 886
```

The 533 are point 1 above.

**Random documents**, with the expected bytes computed from known positions:

```
random: 28550 documents, 142750 edits, 72721 insertions, 6855 undone byte for byte, 0 failures, 65000 ms
```

An earlier run with another seed (27,214 documents) reported 33 failures. The 12 it printed were all undone label edits with a padding of one or two spaces, which is point 6. My test had wrongly expected the bytes back. The run above leaves out the undo check for paddings of 1 to 12 spaces, and nothing else.

**Hostile files**, 27 kinds. "Stop" is the longest of 40 delays, "peak" the added memory for `read` and for `rewrite`. The slowest and largest:

```
the same, character references      7.0 MB parser 220 read 250 rewrite  524 ms stop 432 ms peak +28 / + 44 MB
199990 ratings                      5.0 MB parser 112 read 292 rewrite  882 ms stop 220 ms peak +68 / +144 MB
kept stars behind CR, many          8.0 MB parser 161 read 411 rewrite 1143 ms stop  82 ms peak +81 / +147 MB
descriptions, each with a rating    8.0 MB parser 228 read 556 rewrite 1584 ms stop 182 ms peak +75 / +145 MB
```

**Files like real ones**, built to the shape Lightroom and Photoshop write:

```
200 settings, 50 history                                        0.02 MB  0.4% of the comparison limit
200 settings, 5000 history, 60 masks, 20 snapshots, 20000 dabs  1.90 MB 21.8%
200 settings, 20000 history                                     3.94 MB 34.2%
215 settings, 2000 history, 1000 masks, 100 snapshots           2.86 MB 65.2%
190000 list entries (Photoshop's ancestors)                     6.53 MB 49.9%
```

All were read and edited, so the two new limits leave plenty of room. The older limit of 256 attributes is closer: ExifTool's list has very roughly 200 to 260 simple camera-raw settings. That is extrapolated from the part of the page that could be read, and Lightroom doesn't write all of them. The user's files should settle it.

**Names:** 44 cases, with RAW and JPEG pairs, three extensions, letter case, dots and names that are only an extension. Right except for R2-2 and the 16-file case. `.CR2.jpg` beside a file named `.CR2` reads `.CR2.xmp`, which nobody will meet.

**Mutations**, 13, each against the author's whole suite. Caught: a pick of 1 lost beside a -1 (1 test), five kept stars lost (36), `good` left behind (2), stars that leave the rejecting pick (68), a second rejection forgetting the stars (21), an unreadable `RatingBeforeReject` not counting as ours (7). Not caught: the two in R2-3, the four in point 8, and the one the handoff declares, "marks after an edit not compared". That one does work: with the plan of an edit broken, it refused the result as `verification-failed` instead of returning a photo with stars that is still rejected.

**Grant and sleeps:** the changed files match the row and the handoff's list. The one `sleep_for` is marked and justified.

## PR 68

**The two files are right: APPROVED.** `fresh-review` is not posted on `26cf376b0a56909ff3a4620f50f07e68f67d0baa`, because that head also carries PR 66's code, which needs changes.

- **It builds and runs `xmp_fuzz`.** From the hosted log of run 51270525063: both targets are linked, all four XMP samples replay, and `xmp_fuzz` did 100,000 runs in 20 seconds at a peak of 440 MB.
- **That run was on `94633fb9af1e320c5ab605eb82dcbb77218ce258`.** The run for the present head was still queued. The two files are the same in both, the engine isn't.
- **A finding fails the job and prints no details.** I ran the step's own script with stand-in programs that print a marker and fail:

  ```
  metadata=0  xmp=0  minutes=- -> exit 0, xmp ran: 1, details leaked: 0
  metadata=77 xmp=0  minutes=- -> exit 1, xmp ran: 0, details leaked: 0
  metadata=0  xmp=77 minutes=- -> exit 1, xmp ran: 1, details leaked: 0
  metadata=0  xmp=0  minutes=5 -> exit 0, xmp ran: 0, details leaked: 0
  metadata=77 xmp=0  minutes=5 -> exit 1, xmp ran: 0, details leaked: 0
  metadata=0  xmp=77 minutes=5 -> exit 0, xmp ran: 0, details leaked: 0
  ```

  The last row: a long manual run never fuzzes the XMP engine. The workflow says that this is intended.

  The replay step prints one line of the error for a committed input, as before. Those inputs are public.
- **The metadata part has the same options, inputs and order as before.** Only the name of its empty work folder changed.
- **The time is bounded:** 240 and 120 seconds at most, in a job limited to 20 minutes. The whole job took 2 min 15 s.
- The list of paths that start the job covers the engine and the headers it includes.
- Note: the target aborts on `verification-failed`, so the last case of point 5 could turn this job red without a defect. That is by reading, not seen.

## Unverified

- Everything about how Lightroom, Capture One and darktable treat real files.
- Linux on this head: its hosted run was still queued. The run before the last code change (`f794fe16bf4b64ad4e063adaad5fa3797af3af38`) was green in all jobs.
- `xmp_fuzz` was not run by me.
- The number of settings in a real Lightroom sidecar.

**A slip of mine:** my first configure let the project's CMake download its two pinned source archives (qtimageformats, libtiff) into my own build folder, although this review was to download nothing. I stopped it, deleted the folder, and built from the existing local cache after checking its checksums.
