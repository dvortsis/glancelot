# Decision: our own XMP engine, and Qt 6.8.3 for 1.0

- **Date:** decided December 21, 2026; recorded December 22, 2026
- **Decided by:** the lead
- **Source:** audit findings F-014 (December 17) and F-107 (December 21); [`docs/DEP-DECISIONS.md`](../DEP-DECISIONS.md), DEP-01, DEP-16 and section 4; the [December 21 roadmap](../audit/2026-12-21/REMEDIATION_ROADMAP.md); queue row `DEP-01-DECISION`
- **Status:** decided. DEP-01 was the only decision that C1 waited for

## Decision

1. **DEP-01: Glancelot writes its own XMP engine** on `QXmlStreamReader` and `QXmlStreamWriter`. No library is added.
   - **Preservation is at infoset level.** Unknown properties, comments, prefixes and non-RDF XML survive a rewrite. Quoting and white space inside tags may change, so a rewrite is not byte-identical to the original file. This meets META-05's "preserved unknown XML".
   - **Reading and rewriting both run in a worker mode of `glancelot-decoder`**, never in the viewer process. The viewer only writes the returned bytes, through the journal.
   - The hard rejections, the numeric caps and the fuzz target are those of DEP-01 in `docs/DEP-DECISIONS.md`.
2. **Qt stays at 6.8.3 for 1.0**, on Windows and in Docker, with the patch posture below.
3. **DEP-16 (how third-party libraries are supplied) is deferred** to the first 1.x codec packet. No 1.0 packet adds a third-party library.
4. **The libjpeg-turbo experiment moves to 1.1 planning.** It existed to prove DEP-16's route.

## Why

- Only our own engine can keep XML that it does not understand. Exiv2 and the Adobe toolkit rebuild the file from their own data model.
- Sidecars arrive with the photos, so they are untrusted input. SYS-02 wants such parsers behind a process boundary.
- Qt 6.8.3 is the newest 6.8 release with prebuilt packages. The Qt online repository, which our install tool uses, has 6.8.0 to 6.8.3 for Windows and Linux. A later 6.8 release has to be built from source, and a move to a newer minor release means testing every screen again.

## Security-patch posture for Qt 6.8.3

The queue row asks for a posture but does not spell it out. The rules below were drafted with this record, and the lead accepts them by merging it.

Checked on December 22, 2026 at <https://download.qt.io/archive/qt/6.8/>:

- The December 17 audit assumed that open-source 6.8 releases ended at 6.8.3 and asked for a check. That is not so. 6.8.4 (July 2026), 6.8.5 (October 2026) and 6.8.6 (December 2026) are published as open-source source archives, without prebuilt packages.
- The same page lists separate security patches for 6.8, including some for `qtbase` and `qtdeclarative`, which we ship.

The rules for 1.0:

- **The feed** is that page. The modules to watch are the ones we install: `qtbase`, `qtdeclarative`, `qtshadertools` and `qtimageformats`, with the libraries bundled in them.
- **An open High advisory in a shipped module blocks the release, not development.** This is rule 8 of `docs/DEP-DECISIONS.md`, applied to Qt.
- **Before the release**, every patch published for those modules after 6.8.3 is listed with a result: not reachable in Glancelot, with the reason, or fixed. A fix means building 6.8.x or the patched module from source, for both platforms.
- This file does not say which patches matter to Glancelot. Nobody has assessed that yet.

## What would change this

- C1A's fixtures show that the XML subset is too narrow for real sidecars. Exiv2 is then the fallback, but it adds a library to 1.0, so it needs a new decision.
- The patch review finds a problem that a source build cannot fix in reasonable time. Then the Qt line is decided again.
