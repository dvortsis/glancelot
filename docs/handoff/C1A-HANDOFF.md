# C1A handoff: the XMP sidecar engine

- **Branch:** `claude/c1a-xmp-engine`
- **PR:** [dvortsis/glancelot#66](https://github.com/dvortsis/glancelot/pull/66)
- **Exact base:** `76b9467a3c19808c45066c78517523d560ede75b`, `main`
- **Code tip:** `5774f6a`, with `main` at `55f646d` merged in. The conflict was in `CMakeLists.txt`: both include lines stay. The commits after it change documents only.
- **Round 2:** answers `docs/verification/C1A-REVIEW.md` at `125b365` (review of `499f709`). See "What changed after the review".
- **Round 4:** answers `docs/verification/C1A-REVIEW-R2.md` at `526c7e5` (review of `ac7fef5`). See "What changed after the second review".
- **Round 5:** answers `docs/verification/C1A-REVIEW-R3.md` at `9d82849` (review of `879c4c2`). See "What changed after the third review".
- **Round 6:** answers `docs/verification/C1A-REVIEW-R4.md` at `f7b635d` (review of `74493f7`). See "What changed after the fourth review".
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## What it is

`src/app/xmp_engine.{hpp,cpp}`, built as `glancelot_xmp` with Qt Core only. Bytes in, bytes out: it opens and writes no file, has no `QObject` and no global state, and takes a `std::stop_token`. Nothing uses it yet.

| Function | For |
|---|---|
| `read` | stars, flag and label, which of them the file has, whether it contradicts itself, and why it could not be edited |
| `rewrite` | the new document for one edit, with the marks before and after. `changed == false` means that there is nothing to write |
| `fingerprint`, `compare` | noticing a sidecar that changed since it was read |
| `sidecarsOf` | which sidecar files belong to a photo, or the name for a new one |

## The experiment, and the change to DEP-01

DEP-01 named `QXmlStreamReader` and `QXmlStreamWriter`. The experiment compared the writer with replacing only the bytes of the value, on one awkward packet (CRLF, single quotes, references, CDATA, comments, padding):

| | `QXmlStreamWriter` | Replacing bytes |
|---|---|---|
| Same content after a rewrite without a change | **No:** `&#13;` in text became a line break | Yes, the identical file |
| Second rewrite identical to the first | **No** | Yes |
| Padding and line breaks around the root | **Lost** | Kept |
| Tokens that differ after changing the rating | not counted | 1 |

So the engine **replaces bytes and doesn't use `QXmlStreamWriter`**. Everything outside the changed values stays byte-identical, except that an xpacket's padding takes up the difference in size. `QXmlStreamReader` still decides what is well-formed and what each name means. The lead approved this; `docs/DEP-DECISIONS.md` has the amendment.

How a result is protected:

1. A small lexer finds the exact bytes of each tag and attribute. It walks beside the parser, and the document is refused if the two disagree on any tag.
2. Only properties directly in a top-level `rdf:Description` count, matched by namespace. A rating in the history or in a placed image is never touched.
3. The result is parsed again with every limit, must hold exactly the requested values, must show the marks that the edit asked for, and must have the same digest of everything else. Only the properties the edit plans to change, and the declarations it adds, are left out of that. If not, `verification-failed` is returned and no bytes.

## Refusals

Each has its own reason (`refusalName`), returns no bytes and never changes the input.

- DEP-01's limits: 8 MiB, depth 64, 200,000 elements, 256 attributes for each element, 1 MiB for an attribute value or the text between two tags. Tested just below, at and just above.
- **Two more limits:** 256 bytes for a name, and 2^23 comparisons of names in a document. Reason and numbers under "Speed".
- DOCTYPE; any entity but XML's own five; processing instructions other than `xpacket` around the root.
- UTF-16, UTF-32 and any declaration that isn't UTF-8. DEP-01 asks for this, and none of the three applications is known to write them. Text that isn't valid UTF-8 has a separate reason.
- An edit of a value with qualifiers, child elements or comments; descriptions about different resources; two `rdf:RDF`. These files can still be read.

## What an edit writes

| Edit | Written |
|---|---|
| Stars 1 to 5, or 0 | `xmp:Rating`. Any rejection ends: `xmpDM:pick="0"`, `xmpDM:good` and `RatingBeforeReject` removed |
| Reject | `xmp:Rating="-1"`, `xmpDM:pick="-1"`, `xmpDM:good="false"`, and the stars, or 0, in `glancelot:RatingBeforeReject`. Since C2A also -1 there, for stars that can't be read now; a pick or no flag then removes `xmp:Rating`, if they still can't |
| Pick | `xmpDM:pick="1"`, `xmpDM:good="true"`; a rating of -1 becomes the kept stars, or 0 |
| No flag | `xmpDM:pick="0"` where one exists, `xmpDM:good` removed; a rating of -1 becomes the kept stars, or 0 |
| Label | `xmp:Label`, and `darktable:colorlabels` where that list has an entry |
| No label | `xmp:Label` removed, and darktable's list emptied |

darktable can put several colors on a photo. **Setting or clearing a label replaces the whole list, so its other colors go.** `conflicting` says beforehand that there are several.

An element is emptied instead of removed where it stands right behind a CR or a `]`, because the text around it could then mean something else.

A property that exists is changed where it is, in every place it occurs. A new one is added as an attribute, with the file's own prefix and white space. If there is no `rdf:Description`, one is added.

`RatingBeforeReject` is in the namespace `https://github.com/dvortsis/glancelot/xmp/1.0/`, which is a name only and is never opened.

## Rejected photos

What a file means. "Ours" is `RatingBeforeReject`: 0 to 5, or a value that can't be read, which counts as present with 0 stars.

| `xmp:Rating` | `xmpDM:pick` | Ours | Reads as |
|---|---|---|---|
| -1 | none, 0 or -1 | present | Rejected by us. No stars shown; `starsBeforeReject` has them |
| -1 | none, 0 or -1 | none | Rejected by another program, such as darktable. Its stars, if there were any, are lost |
| -1 | 1 | any | **Not rejected**, because the marks contradict each other. Shown as a pick. The stars are ours, or 0; `conflicting` |
| none, 0 to 5 | -1 | none | Rejected by another program, such as Lightroom. The stars are shown |
| 0 to 5 | -1 | present | **Not rejected**: another program has changed the rating since. Its rating counts |
| none | -1 | present | **Not rejected**: another program has removed the rating. The stars are ours |
| none, 0 to 5 | 1 | any | Picked, with its stars, or ours if there is no rating |
| none, 0 to 5 | none or 0 | any | No flag, with its stars, or ours if there is no rating |

A pick of 0 only says that no flag is set, and Lightroom writes it by default. So it doesn't lift a rating of -1 (lead decision, December 23).

Also **not rejected**, with `conflicting`: two different ratings or picks of which one is -1, a rating or pick beside a -1 that can't be read, and `pick="-1"` with `good="true"`.

**A photo is reported as rejected only if that can be ended.** Otherwise it isn't rejected, `conflicting` is set, and `editRefusal` has the reason:

- The file is about two subjects or has two `rdf:RDF`. Such a file is always `conflicting`.
- The rating, the pick, `good` or `RatingBeforeReject` has a qualifier, a comment or a child that an edit would lose.
- The file is so near a limit that the edit might not fit: `near-limit`. Nothing is tried out. The pass that reads the document counts what such an edit can add, and `nearLimit()` compares the sums with the limits. The argument why that is always enough stands beside it.

| Limit | What is reserved |
|---|---|
| Size | The bytes of the missing attributes and namespaces, as the edit itself would write them, and what an empty `good` grows by |
| Attributes | One for each of these, in the tag that gets it |
| Length of a name | The longest of the new names |
| Comparisons of names | Exactly what they add in their tag, and for each new namespace one for every element and attribute inside |
| Length of a text | The texts around `good` and `RatingBeforeReject`, as one |
| Elements, depth | Nothing: an edit that ends a rejection adds no element |

The reserve doesn't deduct what the same edit removes or takes from the padding, so a rejection can be hidden without need only that close to a limit. It includes "pick", so in a file with 254 attributes in one tag a rejection that "no flag" could still end is hidden.

For the same reason, `rewrite` refuses to reject a photo if it couldn't end the rejection afterwards.

**Rejected, with stars:** `Marks::rejectedWithStars()`. Lightroom keeps the stars of a rejected photo. A photo that was rejected here and then rated by a program that drops our property looks exactly the same.

What each action does to any row. "The stars" are those the table gives, shown or not.

| Action | Rating | Pick and good | Ours |
|---|---|---|---|
| Stars n | n | a -1 becomes 0, good removed; a pick stays | removed |
| Reject | -1 | -1, `false` | the stars, or those given with the edit |
| Pick | -1 becomes the stars; none does if ours has any | 1, `true` | removed |
| No flag | -1 becomes the stars; none does if ours has any | 0 where there is one, good removed | removed |
| Label only, rating isn't -1, ours is present, everything can be read and edited | unchanged; none becomes the stars, if ours has any | a -1 becomes 0, good removed | removed |
| Label only, anything else | unchanged | unchanged | unchanged |

`rejectionTable` tests all 256 combinations of rating (none, 0 to 5, -1), pick (none, 0, 1, -1) and ours (none, 0 to 5, invalid), with eight actions on each.

**Known limit:** if another program rates the photo and later rejects it again with -1, our older stars count again. The file looks exactly as we left it.

## Compatibility

"Published" means the named page says so. "Unverified" means a forum post, a bug report or a guess. **Nothing here was tested with the applications.** That needs the user's files.

| Application | Item | What it does | Source |
|---|---|---|---|
| XMP standard | `xmp:Rating` | -1 rejected, 0 unrated, 1 to 5 | Published: Adobe's XMP Basic page |
| XMP standard | `xmp:Label` | Any text, chosen by the user | Published: same page |
| ExifTool | `xmpDM:Pick`, `xmpDM:Good` | An integer and a boolean, without a meaning | Published: ExifTool's tag names |
| Lightroom Classic | Pick and reject | From 13.2: `pick` 1, 0, -1, with `good` true, absent, false | Unverified: ExifTool forum, March 2024 |
| Lightroom Classic | Rating -1 | Not taken as a rejection, so `pick` is written too | Unverified: FastRawViewer's forum |
| Lightroom Classic | Default label names | Red, Yellow, Green, Blue, Purple; other languages use their own words | Names unverified; a forum post shows German ones |
| Lightroom Classic | JPEG, TIFF, PSD, DNG | Metadata goes inside the file; sidecars are for proprietary RAW files. **A sidecar beside these formats may be ignored.** Users report that it does read one beside a DNG | First half published: Adobe help. The rest is unverified |
| Capture One | `xmp:Rating` | Read and written | Unverified: its forum |
| Capture One | `xmp:Label` | Red, Orange, Yellow, Green, Blue, Pink, Purple, as an element | Element form: KDE bug 405472. Names: its forum. Whether it reads them back is disputed |
| Capture One | Pick or reject | No such mark. Rating -1 is an open feature request | Unverified: its forum |
| Capture One | `photoshop:Urgency` | Also written for a color. Users report different numbers, so the engine **leaves it alone**; Capture One may show the old color | Unverified |
| Capture One | Sidecars by format | Sidecars can be updated, embedded metadata can't. Whether it reads one beside a JPEG, TIFF or DNG is unknown | Unverified: search summary of a support page that couldn't be opened |
| darktable | Rating | -1 is reject and replaces the stars, as here | Published: its source (`image.c`) |
| darktable | `darktable:colorlabels` | A list of numbers: 0 red, 1 yellow, 2 green, 3 blue, 4 purple. No orange or pink | Published: its source (`exif.cc`) |
| darktable | `xmp:Label` | Read before its own list, unless it is empty. Not written in the parts of the source that were read | Published: its source, read in part |
| darktable | `xmpDM:pick` | Not seen in its source, so a pick doesn't show there | Unverified: read in part |
| Lightroom Classic | Properties it doesn't know | Nothing found that says whether it keeps them | Unverified |
| Capture One | Properties it doesn't know | Nothing found. Its forum warns that Media Pro, from the same company, overwrote whole sidecars | Unverified |
| darktable | Properties it doesn't know | Reads the existing `IMG.CR2.xmp` before writing and keeps what it doesn't manage, except when it is told to force the write | Published: its source, read in part |
| darktable | Names | Reads `IMG.xmp`, but writes only `IMG.CR2.xmp` | Published: user manual 5.8 |

## Naming

`sidecarsOf` works on a `GroupingSnapshot` (ASSET-GROUP) and never guesses:

- Existing files are returned together, `IMG.CR2.xmp` before `IMG.xmp`. An edit belongs in each of them, or two applications show different ratings.
- A new sidecar is `IMG.xmp`, as Lightroom and Capture One name it. It is `IMG.NEF.xmp` if another photo may own the plain name.
- An `IMG.xmp` that may describe two photos is not used, and `ambiguous` says so.
- A TIFF, PNG or other file that doesn't own the plain name gets `IMG.tif.xmp`.
- **`IMG.CR2.jpg` gets `IMG.CR2.jpg.xmp`**, because `IMG.CR2.xmp` is the name of the RAW's sidecar. It doesn't read `IMG.CR2.xmp` either, even when the RAW isn't there; `ambiguous` says so. This holds when the name without its last extension ends in a photo or video extension that ASSET-GROUP or the viewer knows, or in one of 28 others that other programs write sidecars for: raw formats such as SRW, 3FR and CRW, PSD and HIF. They are listed in `namesAPhoto`.
- `incomplete` means that the snapshot can't say: the listing was cut off, the photo's group is full (16 files, so it may have left some out), or the format is never grouped (GIF, BMP, TGA). C1B then has to look for both names itself. The caller passes whether the listing was cut off, because a snapshot has no entry for a photo that stands alone.

**ASSET-GROUP** doesn't forbid this. It attaches `IMG.CR2.xmp` to `IMG.CR2.jpg` by stem when the RAW is missing, for deleting and moving, and leaves the choice of sidecar to C1. Grouping is unchanged.

## For C1B

- Create a new sidecar so that it fails if one appeared in the meantime. Compare fingerprints just before the replace.
- **Rejecting a photo whose stars are only inside the photo:** when `hasStars` is false, pass the photo's own stars with the rejection, `{stars, Reject}`. Otherwise unmarking writes 0, which hides them. The same goes for a rating such as 3.5.
- `sidecarsOf` needs to know whether the listing was cut off.
- `changed == false` needs no journal entry.
- **For C2:** "delete rejected photos" leaves out those with `rejectedWithStars()` unless the user includes them (lead decision).
- `Marks::starsBeforeReject` has the stars of a rejected photo, for the UI.
- `glancelot_xmp` can be linked to the decoder alone, which helps the "no XMP parse in the viewer" test.

## What `metadata_parser.cpp` could reuse later

`screen()` (limits and refusals before the parser), the namespace count that follows the scope instead of the whole document, and reading ratings and labels for the information pane.

## Decisions taken

- **Bytes instead of the writer**, above. Alternative: `QXmlStreamWriter`.
- **UTF-16 is refused, not converted.** The brief lists it as a case, DEP-01 rejects it. Converting would rewrite every byte.
- **`xmpDM:good` alone is no flag.** Video programs use it for good takes, and `false` would show every clip as rejected.
- **Label names match exactly.** `red` is custom text, because it is not the name an application writes.
- **`xmp:Label` wins over darktable's list**, as in darktable, and `conflicting` is set. If someone changes a color in darktable after Glancelot wrote one, the old one can still show here.
- **Reading `{stars, Reject}` as "these are the stars to bring back"**. It was refused before.
- **A label edit doesn't touch such a contradiction**, only a rejection that is over.
- **Undoing an edit** gives the same marks and size, but not always the same bytes: spaces taken from several padding lines come back on the last one. If an edit used up a small padding, the file also ends a few bytes shorter, because there is no space left to add to.
- **`end="r"`** (read-only) is ignored, because it is about packets inside other files.
- **Padding:** the packet keeps its size while there are spaces to use. Without any, the file grows; a sidecar may.
- **`x:xmpmeta` without an `rdf:RDF` is refused** as `not-xmp`. Nothing says what such a file is.
- **The first `<?xpacket end?>` counts** if there are several, so an edit that uses up its last space finds the same place again.
- **Padding stays within the limit for a text.** The file gets shorter instead.
- **A label edit moves stars that are only in our property into the rating.** Alternative: leave them. Then they are lost if another program drops our property.
- **HIF is among the other formats**, beyond the review's list, because cameras write HIF and JPEG pairs.
- **0 stars is written as 0**, so that it also overrides a rating inside the photo.

## Open questions for the lead

None.

## What changed after the review

| Finding | Now |
|---|---|
| B1, rejections that don't end | The rules above, with the table test and the sequences from the review |
| B2, slow reading | Names are hashed as written, not with their namespace. Prefixes are looked up for two tags of a document. Two new limits. `read` makes no digest. Every token checks for a stop |
| B3, `IMG.CR2.jpg` | See "Naming" |
| 1, `incomplete` | A parameter |
| 2, stars inside the photo | `{stars, Reject}`, and "For C1B" |
| 3, `verification-failed` for good edits | All three fixed |
| 4, label edit and an unreadable -1 | The property stays |
| 5, 6, 8 | Written down here and in the header |
| 7, final comparison | One digest for each property and one for the rest. `detail::differOnlyIn` lets a test call it |
| Four surviving mutations | Each has a test |

## What changed after the second review

| Point | Now |
|---|---|
| R2-1, two subjects or two `rdf:RDF` | Never rejected, always `conflicting`. The rule covers every reason for a refusal: `everyRejectionCanBeLifted` |
| R2-2, `IMG.SRW.jpg` | 28 more formats |
| R2-3, two protections without a test | Three rows in total for `rdf:RDF` in another document and what a label edit may not remove |
| 1, rejected and rated | `rejectedWithStars()`, "For C1B" and "Unverified" |
| 2, another program removed the rating | Our stars count and are kept |
| 3, a rejection that stars can't end | Not reported as one; `editRefusal` says why |
| 4, stopping | The figures below. There are two more checks after the parser |
| 5, `verification-failed` | All four cases fixed. A result past a limit has that limit's reason, so the fuzz target still treats `verification-failed` as a defect |
| 6, size after undoing | Corrected above |
| 7, a full group | `incomplete` |
| 8 | The comment in `cancelsInTheMiddle` is corrected |

## What changed after the third review

| Point | Now |
|---|---|
| R3-1, three texts that join | `nearLimit()` counts them as one. Both files are in the tests |
| R3-2, slow reading of rejected files | Nothing is tried out, in `read` or in `rewrite`. `aRejectionTakesNoSecondPass` counts it |
| R3-3, two protections without a test | A row each: 20 bytes below the size limit, and a TIFF beside a full group |
| Note 1, a pick on many empty `good` | Their growth is counted |
| Note 3, `editRefusal` without a rejection | Tested |

`nothingRejectedIsStuck` is the property test: random documents just below, at and above each limit. When `read` says rejected, stars, no flag and a pick all succeed. When it hides a rejection, one of them really fails (checked where there are no kept stars). After every rejection by `rewrite`, stars and no flag succeed.

The sums are finished after the pass, not in `screen()`, because only the parser knows which description gets the attributes. `screen()` supplies the counts.

The test program now takes about 45 to 57 s here on a busy machine, because the files at the size limit are 8 MB each. Its time limit went from 120 to 300 s, for slower hosted machines.

## What changed after the fourth review

- **R4-1:** `declaresNamespace()` says what a namespace is: `xmlns` or `xmlns:`. For each element, `screen()` hands its own counts of attributes, namespaces in scope and weight to `nearLimit()`, which counts none of them again. The formula for comparisons and the size of a text were shared already.
- **R4-2:** two rows, "one namespace more" and "two namespaces more". A third one covers the namespaces in scope of the tag that gets the attributes.
- **Two files with names like `xmlnsa1`**, one of about 134 KB as the review proposes and one of about 58 KB, built here because the review doesn't give the 78 KB one. The random documents have `xmlnsa1`, `xmlns-x1`, `xml:lang` and `XMLNS:a`.
- **Found by the random test:** if a photo has `good` but no pick, lifting its rejection leaves `good` in place, but the reserve counts the texts around it as joined. With more than 1 MiB of such text in all, a rejection is hidden without need. That is the safe side, so the code stays and the comment says it.

| Broken in round 6 | Tests that fail | The first of them |
|---|---|---|
| every name that starts with `xmlns` is a namespace | 2 | `everyRejectionCanBeLifted(no namespaces, many elements)` |
| namespaces of a second property in the same tag | 2 | `everyRejectionCanBeLifted(comparisons of names, two namespaces more)` |
| `inside` for the copies in `withPrefix` | 1 | `everyRejectionCanBeLifted(comparisons of names, one namespace more)` |
| the scope of the tag that gets the attributes | 1 | `everyRejectionCanBeLifted(comparisons of names, in one tag with namespaces)` |

Against the engine of `74493f7`, the two files with such names fail. The other new rows pass there, because that code was right. The fuzz target was not run again.

## Verification

Targeted run on Windows, on the code tip:

```
$ ctest --test-dir build-claude-c1a-xmp-engine -R '^xmp_engine$'
100% tests passed out of 1
$ xmp_engine-results.txt
Totals: 516 passed, 0 failed, 0 skipped, 0 blacklisted, 43903ms
```

No other test was run here; nothing that ships links the library. Hosted CI on `7b61a52` failed in two new rows of `workStaysInProportion` ("many attributes", "spaces for padding"): those documents were over a limit themselves. Later commits have the corrected rows, and all jobs passed on `f794fe1`. The results for this head are on the PR.

**Fail-before.** 90 protections were broken one at a time, with the whole test program run after each. "NEW" are those of this round, "SURVIVOR" the four mutations the reviewer found uncaught, and "EDITOR" a planted error that the final comparison has to catch. The first run of this round left two uncaught (a stop while parsing, an emptied property). Both now have a test and were run again.

| Broken | Tests that fail | The first of them |
|---|---|---|
| size cap off by one | 2 | `limits` |
| size cap | 2 | `limits` |
| depth off by one | 1 | `limits` |
| element cap | 2 | `limits` |
| attribute cap | 2 | `limits` |
| attribute value cap | 1 | `limits` |
| text run counted per part | 1 | `limits` |
| NEW element name cap | 1 | `limits` |
| NEW attribute name cap | 1 | `limits` |
| NEW namespace cap | 2 | `limits` |
| NEW name work cap | 1 | `limits` |
| NEW pairs of attributes not counted | 1 | `limits` |
| NEW hashing the namespace with every name | 2 | `workStaysInProportion` |
| NEW prefixes searched for every description | 1 | `workStaysInProportion` |
| NEW no cancel while parsing | 1 | `cancelsInTheMiddle` |
| NEW no cancel while screening and parsing | 2 | `cancels` |
| DOCTYPE screen reason | 2 | `refuses` |
| entity in text | 1 | `refuses` |
| entity in attribute | 1 | `refuses` |
| processing instruction inside root | 1 | `refuses` |
| processing instruction name | 1 | `refuses` |
| declared encoding | 2 | `refuses` |
| UTF-16 without mark | 1 | `refuses` |
| invalid UTF-8 | 1 | `refuses` |
| control characters | 1 | `refuses` |
| parser errors | 7 | `refuses` |
| nested values are not ours | 1 | `readsEachApplicationsForm` |
| namespace checked | 2 | `readsEachApplicationsForm` |
| qualifier refused | 1 | `refusesAnEditThatWouldLoseSomething` |
| comment refused | 2 | `refusesAnEditThatWouldLoseSomething` |
| unsupported form in rewrite | 8 | `doubtfulFilesAreNotRejected` |
| several subjects | 2 | `refusesAnEditThatWouldLoseSomething` |
| SURVIVOR about without a prefix | 1 | `refusesAnEditThatWouldLoseSomething` |
| second RDF | 1 | `refusesAnEditThatWouldLoseSomething` |
| SURVIVOR a list in rdf:Bag | 1 | `editTable` |
| every occurrence edited | 927 | `editTable` |
| escaping | 1 | `editTable` |
| single quote escaping | 1 | `editTable` |
| taken prefix | 2 | `editTable` |
| SURVIVOR a shadowed prefix is used | 2 | `workStaysInProportion` |
| default namespace is no prefix | 1 | `editTable` |
| the file's own line endings | 1 | `editTable` |
| darktable list follows | 4 | `editTable` |
| NEW too many elements after an edit | 1 | `refusesAnEditThatWouldLoseSomething` |
| NEW element between CR and LF | 1 | `editTable` |
| NEW element between ]] and > | 1 | `editTable` |
| padding takes up the edit | 2 | `aCommentBeforeThePaddingSurvives` |
| padding needs a wrapper | 1 | `paddingAbsorbsTheEdit` |
| NEW a comment before the padding | 1 | `aCommentBeforeThePaddingSurvives` |
| an rdf:RDF that is an empty tag | 2 | `editTable` |
| NEW a rejection by rating ignores the pick | 10 | `rejectionTable` |
| ROUND 3 a pick of 0 lifts a rejection, as before | 9 | `rejectionTable` |
| ROUND 3 two picks, one of them -1 | 1 | `doubtfulFilesAreNotRejected` |
| ROUND 3 only the first pick counts | 1 | `doubtfulFilesAreNotRejected` |
| NEW another program's rating doesn't end ours | 50 | `rejectionTable` |
| NEW doubtful files are rejected | 5 | `doubtfulFilesAreNotRejected` |
| NEW two ratings | 1 | `doubtfulFilesAreNotRejected` |
| NEW unreadable marks | 3 | `doubtfulFilesAreNotRejected` |
| NEW a good take beside a rejecting pick | 1 | `doubtfulFilesAreNotRejected` |
| NEW a -1 beats another rating | 449 | `readsEachApplicationsForm` |
| NEW no conflict reported | 21 | `rejectionTable` |
| NEW newer rating called a conflict | 50 | `rejectionTable` |
| NEW an emptied property still says ours | 1 | `anEmptiedPropertyIsNone` |
| kept stars validated | 5 | `keptStars` |
| kept stars shown | 436 | `editTable` |
| NEW no property without stars | 57 | `editTable` |
| NEW stars given with a rejection are lost | 221 | `rejectionTable` |
| NEW stars leave Lightroom's pick | 132 | `editTable` |
| property removed when a rejection ends | 1131 | `rejectedStarsComeBack` |
| NEW a label leaves an old rejection | 197 | `keptStars` |
| NEW a label removes only the property | 49 | `rejectionTable` |
| NEW a label drops the stars of an unreadable rejection | 1 | `aLabelLeavesARejectionItCantRead` |
| NEW other marks not compared | 1 | `comparisonSeesEveryDifference` |
| SURVIVOR declarations not compared | 1 | `comparisonSeesEveryDifference` |
| NEW any declaration of ours allowed | 1 | `comparisonSeesEveryDifference` |
| NEW a mark may move to another description | 1 | `comparisonSeesEveryDifference` |
| hash decides | 1 | `comparesFingerprints` |
| ambiguous sidecar | 3 | `choosesSidecars` |
| TIFF never takes the RAW's name | 1 | `choosesSidecars` |
| NEW IMG.CR2.jpg creates the RAW's sidecar | 3 | `choosesSidecars` |
| NEW IMG.CR2.jpg reads the RAW's sidecar | 2 | `choosesSidecars` |
| NEW a photo format is missing | 1 | `everyPhotoFormatOwnsItsFullName` |
| NEW a photo alone in a cut-off listing | 1 | `saysWhenAListingCantTell` |
| NEW a format that is never grouped | 1 | `saysWhenAListingCantTell` |
| quadratic entity search | 1 | `hostileTextIsReadOnce` |
| EDITOR value one byte short | 1514 | `editChangesOnlyTheValue` |
| EDITOR eats the next attribute | 1335 | `editTable` |
| EDITOR a stars edit also drops the pick | 392 | `editChangesOnlyTheValue` |
| EDITOR the same, marks not compared either | 392 | `editChangesOnlyTheValue` |
| NEW marks after an edit not compared | **0** |  |

One survives, "marks after an edit not compared": it is a second net under the plan of an edit, which `rejectionTable` tests directly. No input can reach it while the plan is right.

**Round 3** (a pick of 0): with the old rule put back, exactly the eight rows with rating -1 and pick 0 and `aPickOfZeroLiftsNothing` fail. The mutations of the rules for doubtful files were run again. The others and the times are from round 2; only `judge()` and the reading of the pick changed since.

**Round 4.** The new tests against the engine of `ac7fef5`: 46 fail. They are 20 rows of `rejectionTable`, 3 of `keptStars`, 4 of `doubtfulFilesAreNotRejected`, 14 of `everyRejectionCanBeLifted`, and `rejectsOnlyWhatCanBeLifted`, `theFirstEndOfThePacketCounts`, `aLimitIsNoDefect`, `saysWhenAListingCantTell` and `everyPhotoFormatOwnsItsFullName`. The rows for code that was already right (`refuses`, `aLabelKeepsWhatItCantRemove`) fail with that code broken, below. `rejectedWithStars()` is new, so its check doesn't compile there. Earlier mutations were not run again.

| Broken in round 4 | Tests that fail | The first of them |
|---|---|---|
| two subjects read as rejected | 5 | `doubtfulFilesAreNotRejected(two subjects, the first rejected)` |
| two subjects are no conflict | 1 | `doubtfulFilesAreNotRejected(two rdf:RDF, the second rejected)` |
| a rejection in a form that can't be edited | 3 | `everyRejectionCanBeLifted(a comment in good)` |
| and why isn't said | 5 | `everyRejectionCanBeLifted(a comment in the rating)` |
| near a limit, nothing is tried | 8 | `everyRejectionCanBeLifted(attributes, room for the stars only)` |
| picks aren't tried | 1 | `everyRejectionCanBeLifted(attributes, room for the stars only)` |
| stars aren't tried | 4 | `everyRejectionCanBeLifted(attributes, room for the stars only)` |
| tight: attributes | 2 | `everyRejectionCanBeLifted(attributes, room for the stars only)` |
| tight: comparisons | 1 | `everyRejectionCanBeLifted(comparisons of names)` |
| tight: prefix | 1 | `everyRejectionCanBeLifted(a longer prefix)` |
| tight: joined texts | 2 | `everyRejectionCanBeLifted(texts that would join)` |
| tight: size | 2 | `everyRejectionCanBeLifted(size, no room)` |
| tight: copied white space | 1 | `everyRejectionCanBeLifted(size, copied white space)` |
| a rejection that couldn't be ended is made | 1 | `rejectsOnlyWhatCanBeLifted()` |
| a stop while trying is taken for an answer | 1 | `cancelsInTheMiddle()` |
| stars left alone don't count | 23 | `keptStars(another program removed the rating)` |
| they beat a rating that can't be read | 1 | `keptStars(but a rating that can't be read is one)` |
| an edit drops them | 42 | `keptStars(another program removed the rating)` |
| a label drops them | 41 | `keptStars(and a label is set)` |
| hasStars doesn't say so | 20 | `rejectionTable(rating '', pick '', ours '1')` |
| an rdf:RDF in any document | 1 | `refuses(an xmpmeta that isn't Adobe's)` |
| an rdf:RDF below any root | 2 | `refuses(RDF in another document)` |
| a label removes what it can't | 1 | `aLabelKeepsWhatItCantRemove()` |
| another raw format is missing | 1 | `everyPhotoFormatOwnsItsFullName()` |
| a full group | 1 | `saysWhenAListingCantTell()` |
| the last end of the packet counts | 1 | `theFirstEndOfThePacketCounts()` |
| the same, always | 1 | `aLimitIsNoDefect()` |
| a limit is called a defect | 4 | `everyRejectionCanBeLifted(texts that would join)` |
| padding past its limit | 1 | `aLimitIsNoDefect()` |

The two added checks for a stop after the parser have no test of their own: they only make a stop somewhat earlier.

**Round 5.** The reserve was broken in these ways. Mutations of the trial, above, no longer apply; the other rows of round 4 were not all repeated. The first runs took the whole test program each, the later ones the five test functions concerned.

Against the engine of `879c4c2`, 19 of the new or changed tests fail: 12 rows of `everyRejectionCanBeLifted`, all five of `nothingRejectedIsStuck`, `rejectsOnlyWhatCanBeLifted` and `aRejectionTakesNoSecondPass`. Most of them fail only because the reason was another one then. Those that show wrong behaviour of the old engine are the three texts that join, the many elements that would grow, and the second pass. The rest is shown by the mutations. The row of the full group and the one for 20 bytes test code that was already right.

| Broken in round 5 | Tests that fail | The first of them |
|---|---|---|
| comparisons of the tag itself | 1 | `everyRejectionCanBeLifted(comparisons of names, in one tag)` |
| weights without attributes | 1 | `everyRejectionCanBeLifted(comparisons of names, of attributes)` |
| size | 5 | `everyRejectionCanBeLifted(size, 20 bytes of room)` |
| what is added isn't counted | 4 | `everyRejectionCanBeLifted(size, 20 bytes of room)` |
| elements that grow | 1 | `everyRejectionCanBeLifted(many elements that would grow)` |
| a second place | 1 | `nothingRejectedIsStuck(attributes)` |
| groups that left the photo out | 1 | `saysWhenAListingCantTell()` |
| editRefusal without a rejection | 1 | `aLabelLeavesARejectionItCantRead()` |
| a rejection that couldn't be ended is made | 2 | `nothingRejectedIsStuck(texts)` |
| element between CR and LF | 3 | `editTable(an element between CR and LF is emptied)` |
| element between ]] and > | 1 | `editTable(and one between ]] and >)` |
| two subjects read as rejected | 5 | `doubtfulFilesAreNotRejected(two subjects, the first rejected)` |
| two subjects are no conflict | 1 | `doubtfulFilesAreNotRejected(two rdf:RDF, the second rejected)` |
| a rejection in a form that can't be edited | 3 | `everyRejectionCanBeLifted(a comment in good)` |
| and why isn't said | 5 | `everyRejectionCanBeLifted(a comment in the rating)` |
| the reserve isn't used | 16 | `everyRejectionCanBeLifted(attributes, room for the stars only)` |
| attributes | 3 | `everyRejectionCanBeLifted(attributes, room for the stars only)` |
| attributes, one too few | 2 | `everyRejectionCanBeLifted(attributes, room for the stars only)` |
| attributes, one too many | 3 | `everyRejectionCanBeLifted(attributes, room for all)` |
| comparisons | 2 | `everyRejectionCanBeLifted(comparisons of names)` |
| comparisons below it | 2 | `everyRejectionCanBeLifted(comparisons of names)` |
| joined texts | 4 | `everyRejectionCanBeLifted(texts that would join)` |
| only two texts join | 3 | `everyRejectionCanBeLifted(three texts that would join)` |
| every text joins | 3 | `everyRejectionCanBeLifted(texts with an element between them)` |
| an element that stays joins | 1 | `everyRejectionCanBeLifted(texts with an element that stays)` |
| text before the end of the description | 4 | `everyRejectionCanBeLifted(texts that would join)` |
| names | 2 | `everyRejectionCanBeLifted(a longer prefix)` |

**Fuzzing** on the round 5 code, on Windows, clang with address and undefined-behaviour checks: 24857 runs in 56 seconds, no finding. After it, only a check that nothing could reach was removed. The target also stops when the work is out of proportion to the size, when a photo with new stars still reads as rejected, and when a photo reads as rejected but an edit that ends the rejection is refused.

## Speed

Measured in round 2, best of five while other builds were running, on the documents that are slowest inside every limit. "Parser alone" is `QXmlStreamReader` reading the document and doing nothing else. "Stop" is the longest of 78 delays between a stop request, at different moments of a read or a rewrite, and the return. The second review's documents were worse: up to 432 ms, with seven attributes of 1 MiB made of character references. The check runs between tokens, and one tag can be 7 MB. The lead accepts that for hostile files.

| Document | Size | Parser alone | `read` | `rewrite` | Stop |
|---|---|---|---|---|---|
| ordinary, 199,998 elements | 7.4 MB | 199 ms | 423 ms | 1218 ms | 17 ms |
| 8 texts of 1 MiB | 7.3 MB | 67 ms | 97 ms | 293 ms | 48 ms |
| 250 attributes each | 0.6 MB | 157 ms | 176 ms | 401 ms | 1 ms |
| 250 longer attributes each | 2.1 MB | 227 ms | 274 ms | 624 ms | 3 ms |
| 250 longest prefixes in scope | 8.1 MB | 575 ms | 1045 ms | 2128 ms | 4 ms |
| one name in 120 namespaces | 4.7 MB | 133 ms | 171 ms | 418 ms | 19 ms |

- The time now grows with the size. The files of the review that took 1.4 to 105 s have names of 1 KiB to 64 KiB and are refused as `name-too-long`; the same shape with the longest allowed name is in the tests.
- **The aim of 200 ms at the limit is not met for every document.** The parser alone needs that long for 200,000 elements, and longer with the longest prefixes. A sidecar of a few KB takes well under a millisecond.
- **Why 2^23:** the budget allows 100,000 elements with two attributes each and 25 namespaces in scope. That is far more than the sidecars known to me; no real one was measured.
- `workStaysInProportion` counts bytes looked at and names compared for eight such documents. Its time limits (10 and 20 s) are only a net for work that nothing counts.

**Rejected files, before the trial (`ac7fef5`) and now.** Best times of one run each, in the shape of the third review's table but generated here, so smaller. Other builds were running; the row that isn't rejected shows how much that matters.

| File | Size | `read` before | now | `rewrite` to rejected before | now |
|---|---|---|---|---|---|
| a few KB, rejected | 2.3 KB | 0.08 ms | 0.09 ms | 0.24 ms | 0.26 ms |
| 200 settings, 50 history, rejected | 12.1 KB | 0.57 ms | 0.64 ms | 1.48 ms | 1.71 ms |
| 235 settings, 50 history, rejected | 13.0 KB | 0.68 ms | 0.80 ms | 1.72 ms | 2.03 ms |
| 200 settings, 5000 history, 60 masks, rejected | 694.6 KB | 20 ms | 23 ms | 58 ms | 65 ms |
| 215 settings, 2000 history, 1000 masks, rejected | 1078.1 KB | 34 ms | 35 ms | 91 ms | 94 ms |
| the same with 3 stars, not rejected | 1078.1 KB | 36 ms | 51 ms | 98 ms | 143 ms |
| 250 longest prefixes, rejected | 7348.7 KB | 565 ms | 607 ms | 685 ms | 745 ms |
| 199,998 elements, rejected | 5200.1 KB | 459 ms | 401 ms | 1309 ms | 1136 ms |

The file with the longest prefixes can't be rejected, before or now (`too-many-attributes`), so its last two times are those of a refusal.

## Unverified

- Every application, as the table says.
- That names in real sidecars stay under 256 bytes and their work under the budget. The user's files will show it.
- Fuzzing on Linux: that is PR 68.
- **A photo rejected here and then rated in a program that drops `RatingBeforeReject`** still reads as rejected, with its stars. The file is the same as after a rejection in Lightroom. `rejectedWithStars()` tells the caller, and C2 has to leave such photos out.
- Whether Lightroom and Capture One keep `RatingBeforeReject`. If one drops it, the stars of a rejected photo are lost at its next save.
- Memory was not measured here. The reviewer measured 74 MB to read and 136 MB to rewrite 5.2 MB; the digests are small.

## Files changed (grant check)

```
$ git diff --name-only 55f646d..HEAD
CMakeLists.txt
cmake/XmpTests.cmake
docs/DEP-DECISIONS.md
docs/handoff/C1A-HANDOFF.md
src/app/xmp_engine.cpp
src/app/xmp_engine.hpp
tests/fuzz/corpus/xmp/.gitattributes
tests/fuzz/corpus/xmp/README.md
tests/fuzz/corpus/xmp/awkward-packet-handwritten.xmp
tests/fuzz/corpus/xmp/capture-one-elements-handwritten.xmp
tests/fuzz/corpus/xmp/darktable-list-handwritten.xmp
tests/fuzz/corpus/xmp/lightroom-attributes-handwritten.xmp
tests/fuzz/xmp_fuzz.cpp
tests/xmp_engine_tests.cpp
```

All granted; `docs/DEP-DECISIONS.md` by the lead's message for the amendment. `tests/fuzz/corpus/xmp/` holds the samples for both the tests and the fuzzer, with a `.gitattributes` that keeps their line endings.

The fuzz lines for CI are in PR 68 (`lead/xmp-fuzz`).
