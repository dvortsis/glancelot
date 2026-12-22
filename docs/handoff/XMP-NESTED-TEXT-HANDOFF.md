# XMP-NESTED-TEXT handoff

- **Branch:** `claude/xmp-nested-text`
- **PR:** [dvortsis/glancelot#49](https://github.com/dvortsis/glancelot/pull/49), draft. PR 36 has merged, so GitHub moved the base to `main`
- **Exact base:** `07bafef`, the tip of `claude/safety-02`
- **Code tip:** `1eb474d`. This handoff is the commit after it.
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022.

## The defect

Programs write a title, rights and a description as language alternatives (`rdf:Alt`), creators as an ordered list (`rdf:Seq`) and keywords as an unordered list (`rdf:Bag`). The parser expected plain text. The pane got an empty Title row, and everything after it in the packet was missing. Keywords in XMP were never read.

## What each property shows now

| Property | Row label | List forms | Also read |
|---|---|---|---|
| `dc:title` | Title | the best language entry | plain text, attribute |
| `dc:creator` | Creator | all entries, as `A, B` | plain text, attribute |
| `dc:rights` | Copyright | the best language entry | plain text, attribute |
| `dc:description` | Description | the best language entry | plain text, attribute |
| `dc:subject` | Keywords (new) | all entries, as `a, b, c` | plain text, attribute |

- The container decides, not the property: an `rdf:Alt` gives one entry, an `rdf:Seq` or `rdf:Bag` gives all.
- The language order is the exact interface language, then an entry for the language as a whole, then another region, then `x-default`, then the first entry. Empty entries don't count.
- An empty property adds no row. A later property with a value is still read.
- An unknown element is skipped whole, inside a property, a list or an `rdf:Description`.
- A packet that ends early keeps its complete properties and list entries. A value that was cut off is dropped.

## Precedence

Unchanged for title, creator, rights and description, and the same for keywords:

- Between EXIF, XMP and IPTC, the first block in the file with a value fills the field.
- XMP adds a row only when it fills the field. EXIF and IPTC always add their own rows, so a file with both shows, for example, a Title row from XMP and one from IPTC.
- PNG text replaces the field.

## Decisions taken

- **Keywords are one row**, joined with a comma and a space. IPTC keywords keep one row each. The alternative, one row for each XMP keyword, would break the copy button: it copies the first row with the same key.
- **The interface language** is `GLANCELOT_LANGUAGE` if set, otherwise the system's language, as `app/main.cpp` chooses the translation.
- **Only Dublin Core names count**, or names without a namespace. Before, a `title` of any schema was taken.
- **Properties are read at the top level of an `rdf:Description`.** A title further down can belong to another image that was placed in this one.
- **List entries share the existing limit for rows**, `kMaxMetadataItems`, counted for the whole file. No limit on the length of one value or of a joined row was added: SAFETY-02 decided against one, and a joined row is never longer than the packet text it comes from.
- **`itemCap` changed.** Its XMP case counted the empty rows this packet removes. It now fills the rows from EXIF and adds two from XMP, once as elements and once as attributes.

## Not changed

- XMP in a PNG `iTXt` chunk is still shown as one text row, and XMP inside a TIFF file is not read.
- EXIF and IPTC still add a row for an empty value, for example a blank Artist.
- XML that isn't well-formed ends the reading at that point; what came before is kept.

## Files changed (grant check)

```
$ git diff --name-only 07bafef..HEAD
docs/handoff/XMP-NESTED-TEXT-HANDOFF.md
src/app/metadata_parser.cpp
src/app/metadata_payload.hpp
tests/metadata_safety_tests.cpp
tests/metadata_tests.cpp
```

All granted. `metadata_payload.hpp` changes one comment. `TEXT-SURFACES.md` is a working list outside the repository; the `ThemePicker.qml` label was added there. No UI file or UI string changed.

## Fail-before evidence

Each run replaced only the part named and kept the tests. Windows, Release build.

| Part removed | Failing tests |
|---|---|
| The whole parser change (parser from `07bafef`) | `metadata`: 34 of 48, in `xmpFromPrograms` (all 5 rows), `xmpForms` (19 of 20 rows), `xmpLanguage` (all 8), `xmpPrecedence` and `xmpRowsInTheModel`. `metadata_safety`: 6, in `itemCap` (xmp attributes) and `xmpListEntries` |
| Namespace total over the whole file | `xmpNamespacesCountTheWholeFile` |
| Reading the decoded text instead of the bytes | `xmpIsReadAsTheDecodedText` |
| Counting a name right after a quoted value | `xmpNamespacesCountTheWholeFile` |
| Row limit when a row is added | `itemCap` (xmp attributes 4097) |
| List entry limit | `xmpListEntries` (above) |
| Skipping unknown elements whole | `xmpForms` (another image's title first) |
| The schema check | `xmpForms` (another schema's title first) |
| The language choice | `xmpLanguage`, 6 rows |
| Keywords keep their first source | `xmpPrecedence` |
| Dropping a value that was cut off | `xmpForms` (cut in an entry's end tag, cut in a property's end tag) |

Regression guards that pass on the base too: `xmpForms` (empty attributes), `itemCap` (xmp elements), and "no space between attributes". Qt's XML reader rejects attributes without a space between them, so that gap is tested through the count for the whole file.

## Test output

Windows, at `907e4d8`:

```
metadata_tests            Totals: 48 passed, 0 failed, 0 skipped, 0 blacklisted, 112ms
metadata_safety_tests     Totals: 96 passed, 0 failed, 0 skipped, 0 blacklisted, 625ms
```

`1eb474d` adds two `xmpForms` rows and changes no product code. The first hosted Linux run, at the first commit, passed 61 of 63 tests. The two failures were one row each of `metadata` and `metadata_safety`, both corrected in `907e4d8`.

## Unverified

- The two rows added in `1eb474d` have been seen failing without the fix, but not yet passing with it. The local rerun waits for a full gate; the hosted run covers them too.
- `literal_text_ui` on this PC, for the same reason. No UI file changed.
- Linux and the hosted Windows run at the tip, until the PR's checks finish.
- The full gate.
- Files saved by the real programs: the test packets are written by hand in the shape each program uses.

## Open questions for the lead

None.
