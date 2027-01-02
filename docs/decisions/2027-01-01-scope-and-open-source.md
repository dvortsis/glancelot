# Scope of 1.0 and ready-made libraries, January 1, 2027

## Eleven small refinements move to 1.1

Decided by the user, to reach 1.0 sooner. The lead chose the rows:

- Choosing whether folders come first in the grid, and which buttons the toolbar shows (UX-17-REST). This replaces clause U-2 (4) of [the decisions of December 22](2026-12-22-open-1.0-decisions.md).
- Searching by name in the grid with letters such as é, or Greek and Cyrillic ones (TYPE-SEARCH-LETTERS).
- More room for the list of kept files beside a long result, at 200 % text in the smallest window (RESTART-REPORT-LONG-RESULT).
- Small points left from the photo details (A2-FOLLOWUP).
- The window title and "Show in folder" follow the same file as Delete (ACTION-TARGET-REST).
- Shortcuts while panels are in windows of their own (DETACHED-KEYS).
- Grid shortcuts that were cleared or changed no longer act (CLEARED-GRID-KEYS).
- Times of copies on real drives (COPY-TIMES).
- The result of a settings import is read out by a screen reader (IMPORT-MESSAGES).
- An Export item in the grid's menu, and small test gaps (B3-FOLLOWUPS).
- A change to the build files that only avoids merge conflicts (LEAD-ANCHORS).

Nothing that protects photos or settings, closes a security gap or affects speed moves. BUILD-ONCE stays in 1.0 because it shortens every full test run.

If a moved row turns out to lose data, crash the app or get in the way every day, it comes back into 1.0 (rule 2 of [December 25](2026-12-25-scope-and-build-rules.md)).

## Ready-made open source comes first

Decided by the user, on the lead's recommendation:

- **1.0:** the Windows installer (F6) is made with an existing open source tool, Inno Setup or NSIS. F6 compares the two. The long stress tests use the compilers' own tools (F4). Colours for each monitor use Qt, and Little CMS only if Qt isn't enough (D4).
- **After 1.0:** new formats and functions use the libraries already looked at in [DEP-DECISIONS.md](../DEP-DECISIONS.md), such as LibRaw, libheif, libavif, libjxl, libjpeg-turbo and libarchive.
- Before something is built from scratch, its brief says which ready-made options were looked at and why none fits.

Each new library or tool still needs the user's OK before it is downloaded, a licence that fits GPL-3.0, a pinned version and an entry in `THIRD_PARTY_NOTICES.md` if it ships. Our own code for XMP files stays, because it is the only option found that keeps what other apps wrote there exactly as it was.
