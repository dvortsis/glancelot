# Review of PR 53: Qt patch review

- **Reviewed:** `lead/qt-patch-review` at `38e9cddf61fe637e962c058e03b7114fa23c55ec`
- **Date:** December 22, 2026. The reviewer wrote none of it
- **Verdict: CHANGES REQUIRED.** Two findings block. Both are small text changes

## Blocking

**B1. One row's result isn't supported by the evidence given.** The lead has the identifier.

**B2. The repeatable steps don't carry the disclosure rule for unknown rows.** `docs/RELEASING.md:106` limits the public text of a row that needs a fix. Line 107, for unknown rows, says only "say so when the sources don't settle it". Someone new would write down what they suspect. Add that an unknown row also gets only the identifier, the module and the result, and that the lead gets the rest privately. Say too that this covers commit messages, the PR text and the handoff, because a sentence that is removed later stays in the history.

## Disclosure

No disclosure that needs history removed. For the 2 rows that need a fix and the 13 unknown rows, these hold only the identifier, the module and the result: the review, the handoff, both commit messages, the PR text and its one earlier version. The branch had two pushes and no force-push. The second commit added its unknown rows as new lines, so no earlier reasoning about them exists.

## Rows checked against the source

These "not affected" rows hold. Qt files are the v6.8.3 versions.

| Row | What was checked |
| --- | --- |
| CVE-2026-78253 | `metadata_parser.cpp:482-491` calls `readElementText()` without an argument |
| CVE-2026-123706 | Qt's patch text says the fault needs a system without 32-bit indices |
| CVE-2026-105923 | The patch is in Qt's triangulator. `UiIcon.qml` uses that too, but with constant paths (note 1) |
| CVE-2026-107157 | No CBOR in `app`, `src`, `include` or `ui` |
| CVE-2026-82292 | Qt XML is neither linked nor used |
| CVE-2026-12912, libtiff #824 | `tif_pixarlog.c`: the guessed format is never the one named, and `tif_getimage.c` sets none |
| libtiff #699 | `tiffconf.h:54` defines `HAVE_IEEEFP` |
| libtiff #717, #826, #892 | `tiffconf.h:71`: JPEG support is off |
| libtiff #764 | The warning that the report quotes doesn't exist in 4.7.0 |
| Commits 47d2f81e, 9b97b2ac | `qtiffhandler.cpp` opens with `rh` in both places |
| CVE-2025-9900 | Qt passes the size it read from the file |
| CVE-2026-25646, CVE-2025-64505 | No `png_set_quantize` in `qpnghandler.cpp` |
| CVE-2026-46675 | Rows are read at line 550, `png_read_end` at 573 |
| libjpeg-turbo skipping and cropping | `qjpeghandler.cpp` calls neither, and never enlarges |
| GHSA-q4gc-p4hh-3765 | `qtextengine.cpp:1634` passes offset 0 |
| CVE-2026-113679 | No WebAssembly source in Qt's HarfBuzz build file |
| CVE-2026-89161 and the PCRE2 rows under R6 | The two patterns are as described. Qt never asks for a copied subject |
| CVE-2026-50811 | Debian dates the fault to 2.14.0 |
| SQLite rows | No Qt SQL use in the app |

**Identifiers, versions, links and scores.** A script counted the rows: 164, 7, 2 and 13, which is 186, plus the libwebp line without an advisory. It found no duplicate and no link whose number differs from its label. It looked up 117 CVE identifiers. 114 have a CVE record, and every score that the document takes from a record matches. The other three are CVE-2026-105943, CVE-2026-36849 and CVE-2026-46675. All nine library versions match Qt's component files. All 22 PCRE2 advisories are there.

## Notes, not blocking

1. CVE-2026-105923: give the constant paths as the reason. "`VectorImage` is not used" is true, but the patched code also serves shapes.
2. CVE-2025-61143: the CVE record names a library file, not a tool. Debian calls it a crash in a command-line tool. Say that the two differ.
3. Two entries are missing although the heading says "Every advisory": CVE-2026-124750 (Qt WebEngine, 6.8.8 and later) and CVE-2026-40930 (libpng's development branch only). Neither can affect 6.8.3.
4. CVE-2026-46675 and CVE-2026-36849 have no CVE record yet, so their first link leads nowhere. Link the project's own page first.
5. R6 speaks of constructs in patterns. A few rows under it are about functions that Qt never calls, such as `pcre2_serialize_encode`. The result is the same.
6. GitLab limits automated reading. Mention it in the libtiff line of `docs/RELEASING.md`, so that the next reviewer plans for it.
7. PR 51 changes the same step 1 of the release checklist in `docs/RELEASING.md`. The one that lands second will conflict there.
8. The handoff's first open question, about `THIRD_PARTY_NOTICES.md`, still needs an owner.

Apart from B2, the steps in `docs/RELEASING.md` can be followed by someone new: they name what to list, where to look and what each result means.

## What was run

Reading and comparing only: `git`, `gh api`, `curl` for public sources, and short Python scripts. Script output:

```
Counter({'Not affected': 164, 'Unknown': 13, 'Mitigated': 7, 'Needs a fix': 2, 'No advisory found': 1}) 187 []
117 checked
on Qt page, not in the document: ['124750']
```

## Not verified

- Nothing was built or reproduced.
- Rows outside the table were checked only for identifier, link, score and count.
- GitLab refused requests for libtiff #26, #648, #711, #749, #782, #784, #788, #805 and #850, and for the four commits. Their descriptions rest on the release notes.
- The finished Windows package and the image were not opened.
