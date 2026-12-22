# INTEGRATE-4 review: PR 56

**Verdict: APPROVED** at `0f6a6e7bb7c2e45ad583d4ab7448105ede4b8578`. Nothing blocks. The hosted run, `fuzz-smoke` included, was still queued; see "Not verified".

- **Reviewer:** a fresh-context local Opus subagent on the lead's Windows PC. I wrote none of this batch. I also reviewed PR 52, one of its packets.
- **Method:** read from Git objects. Nothing was built, as asked: the full gate builds and tests this head.

## The three packets

Each parent below is the approved head and the current head of its PR, and carries a successful `fresh-review` status.

| PR | Packet | Merged head | Review |
| --- | --- | --- | --- |
| 49 | XMP-NESTED-TEXT | `681aed9b92ae4e6749340852bbab3ab4d5cc8f7d` | `docs/verification/XMP-NESTED-TEXT-REVIEW.md` |
| 16 | B1 | `d9a904d9cf2bb69a4fd0ce4349bb6e5bc646666b` | `docs/verification/B1-REVIEW-R5.md` |
| 52 | READER-FORMATS | `216379fe650766dab07fcb64a0bb95558ef02c92` | `docs/verification/READER-FORMATS-REVIEW.md` |

## The merges

`git show --remerge-diff` is empty for the batch's four merges (`85322b3`, `260b956`, `0723748`, `48c8d7f`): no conflict and no hand edit. `main` at `98455c1` is included. The only other commit made for the batch is `0f6a6e7`.

## Where the packets meet

| Place | Result |
| --- | --- |
| Metadata parser, animation, decoder and their tests | The same as at `216379f`, which already contains PR 49. B1 doesn't touch them |
| Root `CMakeLists.txt` | The same as at `d9a904d`. Against `main` it adds only B1's sources, QML files, `glancelot_core` link and test include; E1's lines are kept |
| `ui/` and `translations/glancelot_en_XA.ts` | The same as at `d9a904d`. PRs 49 and 52 change no UI file and no UI string. The catalog has 776 entries, none twice and none empty, and every literal `qsTr` text in `ui/` is in it |
| `Text.PlainText` on new labels | B1 is the only packet with new labels, and its review ran `literal_text_ui` on these same files: 79 passed |
| The rest against B1's head | Only PRs 49 and 52, `main`'s gate scripts and documents, and `0f6a6e7` |

## The lead's commit `0f6a6e7`

Right and complete, from reading.

- `metadata_fuzz` compiles `metadata_parser.cpp` itself instead of linking `glancelot_platform`. That file now calls `RawPreviewExtractor::isRawExtension`, so the target needs `raw_preview.cpp`, which uses only Qt Core and Qt Gui; the target links both. No other target compiles the parser on its own.
- The three added paths in `.github/workflows/build.yml` are the files the target newly depends on. The change to `cmake/SafetyTests.cmake` makes the job run for this PR.

## Note, not blocking

The fuzz target calls `parseMetadataHeader`, so it doesn't reach `rawPhotoSize`, the new RAW size reading. The review of PR 52 ran that code on 60,000 random files. A later change could add it to the target.

## Not verified

- Hosted checks on this head: `guard` was queued and `fuzz-smoke` hadn't started. `ci-ok` needs `fuzz-smoke` to pass.
- Any build or test of the combined tree. That is the full gate's part, Docker included.
