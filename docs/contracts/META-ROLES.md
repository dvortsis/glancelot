# META-ROLES contract

Status: **frozen** by PHASE2-CONTRACTS, amended by A2 on lead decisions of 2026-12-24 (see [Amendments](#amendments-2026-12-24)). Code references are at `b1d57cd`. Owner: Track A. Implementing packet: A2 (F042 core). Decisions and their alternatives: [2026-11-05-phase2-contracts.md](../decisions/2026-11-05-phase2-contracts.md). Plan: [LEAD-PLAN-2026-10-22.md](../handoff/LEAD-PLAN-2026-10-22.md) section 6.

## Purpose

Give the grid, the filmstrip and traversal one source of capture time, oriented pixel dimensions, rating and metadata state. Add `captured` and `dimensions` sorts that next/previous, the filmstrip and the grid all use, with no metadata read in a QML delegate.

## Consumers

| Consumer | Uses |
| --- | --- |
| A2 (F042 core) | Implements both paths below. Owns `MetadataKeyCache` and the reader. |
| A3 (F013 group headers) | Date and rating roles; `metaState` gives the "unknown" group. Calls `requestAllMetadata` while grouping by those values. |
| A4 (F042 chips, F014 badges) | Rating and dimensions roles, counts over `metaState == "ready"`. Calls `requestAllMetadata` while a chip is on; `metadataPending` says the counts are still growing, `metadataPartial` that some photos could not be read. |
| A6 (F009 columns), A7 (F008 jump to date) | Roles and sort keys. A7 calls `requestAllMetadata` for a date jump. |
| C1, C2 (F025) | C2 reads the rating role. C1 installs the sidecar rating overlay and invalidates rows after a write. |
| C5 (F028 bursts) | `captureTime` role and the captured order. Calls `requestAllMetadata` while bursts are on. |

## Three paths, deliberately separate

1. **Display path (visible window).** `requestMetadata(firstRow, lastRow)` fills roles for the rows on screen. It is bounded by the window, fenced by generation and never changes order.
2. **Order path (whole folder).** `captured` and `dimensions` need a key for every image, because next/previous crosses the whole listing. One reader per folder reads the keys on its own thread, and the workers that list the folder, the grid's and navigation's, wait for it. It is cancellable, admitted at `JobPriority::Metadata` and bounded per file; the wait is bounded per folder. The order is published once when the keys are in, as A1 requires. Until then the previous order stays and `sortPending` is true. If the folder budget runs out first, the unread files count as missing and go last, and `sortPartial` is true. The reader then goes on in the background through the whole folder, and the final order is published exactly once, when it is complete.

3. **Key pass (whole folder, no reorder).** `requestAllMetadata()` reads the whole folder in the background, by the background part's rules and with no time or file limit, for features that need every row's value under any sort. `metadataPending` stays true until it is through. Rows become `ready` through the display path's `dataChanged` batching, and the order never changes. A feature calls it only while it is on.

All three share one bounded `MetadataKeyCache`. Rows read for the order arrive with their roles already `ready`, and rows read for display speed up a later sort.

## Frozen interface

### In the tree now: `include/glancelot/navigation.hpp`

`SortKey::Captured` and `SortKey::Dimensions` (appended; values are not persisted), the extended `FileMeta` fields (`captured`, `pixelWidth`, `pixelHeight`, `capturedKnown`, `dimensionsKnown`; appended, defaulted) and the `SortKeyReader` alias.

Until A2 lands both keys are unreachable, and they give natural order: `sortKeyName` knows them (`viewer_controller.cpp:99`), `sortBefore` treats every value as missing (`navigation.cpp:221`), and no string parses to them (`viewer_controller.cpp:591-595`, `:1987-1991`, `directory_entry_model.cpp:64`).

### Applied by A2 (A2's brief grants these exact diffs)

`include/glancelot/navigation.hpp`:

```diff
+// Process-wide, installed once by the app before the first worker runs (core stays Qt-free). Every Navigator, sortedImageFiles and
+// listDirectory reads it, so no construction site can miss it. Empty: Captured/Dimensions treat every key as missing, which gives
+// natural-name order, deterministic and identical across traversal, filmstrip and grid. Thread-safe to read.
+void setDefaultSortKeyReader(SortKeyReader reader);
 std::vector<std::filesystem::path> sortedImageFiles(const std::filesystem::path& directory, const SortSpec& sort,
-    std::stop_token cancel = {}, std::vector<FileMeta>* meta = nullptr);
+    std::stop_token cancel = {}, std::vector<FileMeta>* meta = nullptr, bool* partial = nullptr);
@@ class Navigator
+    bool sortPartial() const { return sortPartial_; }
 private:
+    bool sortPartial_{};
```

`include/glancelot/directory_listing.hpp`: `DirectoryListing` gains `bool sortPartial{false}`. If A1 has changed these signatures by then, A2 appends to A1's form. PR 7 (A1, not merged at this freeze) moves the grid from `listDirectory` to a scan in `src/app/directory_scan.hpp`, so once it lands the grid path means that scan: it reads the same default reader, and A2 adds `sortPartial` to its result. Its `ScanOrder` already sends these two keys through `fileSortBefore`, so they keep natural order until A2. `Navigator` is constructed fresh at several controller sites (`viewer_controller.cpp:1197`, `:1341`, `:1838`, `:1953`, `:1966`), which is why the reader is process-wide: a per-instance setter would silently give natural order at any site it missed.

`include/glancelot/directory_entry_model.hpp`:

```diff
     enum Role { NameRole = Qt::UserRole + 1, PathRole, KindRole, LinkRole, HiddenRole, SizeRole, ModifiedRole,
-                SelectedRole, CursorRole, CurrentRole };
+                SelectedRole, CursorRole, CurrentRole,
+                // META-ROLES (appended; existing values unchanged). Undefined QVariant while unknown.
+                CaptureTimeRole, PixelWidthRole, PixelHeightRole, RatingRole, MetaStateRole, OwnRatingRole };
+    Q_PROPERTY(bool sortPending READ sortPending NOTIFY sortStateChanged)   // keys still being read; old order shown
+    Q_PROPERTY(bool sortPartial READ sortPartial NOTIFY sortStateChanged)   // budget ended; unread files are last until the rest is read
@@
-    // "name" | "modified" | "size" | "shuffle"; folders stay first ...
+    // "name" | "modified" | "size" | "shuffle" | "captured" | "dimensions"; folders stay first ...
     Q_INVOKABLE void setSort(const QString& key, bool descending, quint64 seed = 1);
+    // Display path: fill metadata roles for rows [firstRow, lastRow] of the current listing. The range is clamped
+    // to the listing and to kMaxMetadataWindow rows (centred on the middle of the request). Each call replaces the
+    // previous window: queued rows outside it are cancelled. Only image rows are read; others report metaState
+    // "unavailable" without I/O.
+    static constexpr int kMaxMetadataWindow = 512;
+    Q_INVOKABLE void requestMetadata(int firstRow, int lastRow);
+    // Whole-folder key pass with no reorder: the order path's worker, budget, cancellation and fencing. Rows become ready through
+    // the same dataChanged batching. Idempotent per listing generation; cleared by setDirectory, setActive(false) and a new listing.
+    Q_INVOKABLE void requestAllMetadata();
+    Q_PROPERTY(bool metadataPending READ metadataPending NOTIFY sortStateChanged)
+    Q_PROPERTY(bool metadataPartial READ metadataPartial NOTIFY sortStateChanged)  // budget ended; unread rows stay unknown
+    bool sortPending() const; bool sortPartial() const; bool metadataPending() const; bool metadataPartial() const;
 signals:
+    void sortStateChanged();
```

Role names, added to `DirectoryEntryModel::roleNames` (`directory_entry_model.cpp:454`): `captureTime` (QDateTime, `Qt::LocalTime` built from the wall-clock fields), `pixelWidth`, `pixelHeight` (int), `rating` (int), `ownRating` (int, C2B: what the file itself says, whatever a sidecar says), `metaState` (`"unrequested" | "pending" | "ready" | "unavailable" | "failed"`).

New `src/app/metadata_keys.hpp` (Track A owned, not a shared header):

```cpp
#pragma once
#include <QString>
#include <cstdint>
#include <functional>
#include <optional>
#include <stop_token>
namespace glancelot {
enum class MetaState : std::uint8_t { Unrequested, Pending, Ready, Unavailable, Failed };
// Unreadable: something in the file points to a rating that can't be read, its metadata goes on past the part that is read, or the file is
// damaged or can't be read. NotSearched: nobody looks for stars in this format, such as CR3, RAF, ORF and RW2.
enum class OwnStars : std::uint8_t { None, Some, Unreadable, NotSearched };
// Lightweight per-file keys, not the HUD's MetadataRecord. Parsed from at most kMaxReadBytes of the file header
// with a direct JPEG/TIFF/PNG/WebP header reader. No QImageReader, no pixel decode, never on the GUI thread.
struct MetaKeys {
    static constexpr qint64 kMaxReadBytes = 64 * 1024;
    // EXIF DateTimeOriginal (+SubSecTimeOriginal) as wall-clock ms on a fixed epoch, ignoring OffsetTimeOriginal
    // for ordering. No fallback to file modified time.
    std::optional<std::int64_t> captureTime;
    std::optional<std::int16_t> captureOffsetMinutes;   // display only, when OffsetTimeOriginal exists
    std::uint32_t pixelWidth{}, pixelHeight{};          // display-oriented (EXIF orientation applied); 0 = unknown
    // -1 = rejected, 0 = explicitly unrated, 1..5 stars; nullopt = no rating found. Embedded EXIF 0x4746 or the
    // embedded XMP packet's xmp:Rating, overridden by the sidecar overlay when one is installed.
    std::optional<std::int8_t> rating;
    // What the file itself says, in the same numbers. A sidecar never has a say in it, so it stays right when the sidecar changes or goes (C2B).
    std::optional<std::int8_t> ownRating;
    // Whether the file's own rating is known, also that it has none (C2A). False for a format that isn't searched, past the read limit,
    // and where something looks like a rating that can't be read. `state` doesn't tell. Writing a rating beside the photo needs it.
    bool ratingKnown{};
    // What the file itself says about stars, also behind a rejection of its own, and when a sidecar has the say in `rating` (C2B).
    OwnStars ownStars{OwnStars::None};
    MetaState state{MetaState::Unrequested};
};
// Thread-safe (internal mutex), bounded LRU keyed by (path key, size, modified). A stale revision is a miss.
// Holds at most kMaxEntries (equal to the listing cap, 100000; about 6 MB). Memory only, never written to disk.
class MetadataKeyCache {
public:
    static constexpr std::size_t kMaxEntries = 100000;
    static MetadataKeyCache& instance();
    std::optional<MetaKeys> find(const QString& pathKey, std::uintmax_t size, std::int64_t modified) const;
    void store(const QString& pathKey, std::uintmax_t size, std::int64_t modified, const MetaKeys& keys);
    void invalidate(const QString& pathKey);   // fs-watch, sidecar write (C1)
    void clear();                              // E2 "clear disposable caches"
    std::size_t size() const;
};
// Sidecar rating (C1). Installed once at startup, called on the reading worker only when ratings are wanted (the display path and
// requestAllMetadata, not a captured or dimensions sort), because it does sidecar I/O outside the per-file bound. nullopt keeps the
// embedded value. A cache entry read without the overlay counts as a miss for rating, so a later display read still applies it.
using RatingOverlay = std::function<std::optional<std::int8_t>(const QString& imagePath)>;
void setRatingOverlay(RatingOverlay overlay);
// Worker-thread reader used by both paths and installed as the SortKeyReader.
MetaKeys readMetaKeys(const QString& path, std::stop_token cancel);
}
```

## Sort semantics (`fileSortBefore`)

- `Captured`: `capturedKnown` first in both directions, then `captured`, then natural name.
- `Dimensions`: `dimensionsKnown` first in both directions, then `pixelWidth*pixelHeight` (64-bit), then `pixelWidth`, then natural name.
- An empty or failing reader makes every key missing, so the result equals ascending natural order in both directions. Shuffle, Name, Modified and Size are unchanged byte for byte.
- `needMeta` in `sortedImageFiles` (`navigation.cpp:241`) becomes `Modified || Size || Captured || Dimensions`, so the reader receives each file's stat data (size and modified), which it needs as the cache revision. The reader is then called once over the listed files before sorting. Name and Shuffle still skip stat.
- **One pass per folder and revision.** The grid and navigation workers wait for the same reader and take the same record, so their unread sets, and `sortPartial`, agree, and traversal matches the grid even when partial. The record is separate from `MetadataKeyCache`, which can learn a key in between.
- **The background part.** It runs while the grid or the controller shows the folder in such an order (`SortKeyLease`). It goes behind everything else: a photo being opened, refused thumbnails, the rows on screen and any folder that somebody waits for. It stops when nobody shows the folder; what was read stays in the cache, and the next visit gets a first order again, made of all that is known by then.
- **The final order** replaces the partial one in place. The current photo, the selection and the scroll position stay where they are for the user.
- **Files that come or change meanwhile.** A listing waits up to 50 ms for them. After that a new file is last and a changed one keeps its place, until the background part is through.
- **A step in the folder that is shown never waits.** It takes the order that is published at that moment, also while a newly chosen order is being read: then that is still the old one.
- **Arrival (A1).** While a captured or dimensions sort reads its keys, rows stay in the order they arrived. `arriving` (PR 7) and `sortPending` stay true until the keys are in, and the definitive order is published once.
- **Crossing a folder under these sorts.** There is no previous order to keep, so the landing waits for the pass or its budget, at most 4 s, with `navigating` showing (PR 3). Any key press, Next and Previous end the wait: the folder then shows the partial order, and the background part goes on.
- Capture time orders by the wall-clock value the camera recorded. The offset is shown, never used for ordering.

## Threading, fencing and bounds

- **GUI thread:** `DirectoryEntryModel`. `data()` never reads a file. It returns what the cache has for the row, or undefined plus `metaState`.
- **Workers:** the display path uses a second `QThreadPool` in the model, separate from the listing pool (`kMaxConcurrentListings`, `directory_entry_model.cpp:27`), with at most `IoScheduler::maxConcurrentBackgroundWorkers(directory)` threads and never more than 2. The order path's readers have a pool of their own. A choice of a new order waits for them away from the navigation worker. Each file read is admitted through `glancelot::detail::admitIoJob(JobPriority::Metadata, kMaxReadBytes, path)` (`src/app/io_job_lease.hpp`). `tryAdmit` refuses non-foreground work while the background slots are busy, so a worker pass waits for admission with cancellation, and that wait counts against the folder budget. One header is read at a time in the whole process, so on storage with two background slots one stays free for thumbnails.
- **Fencing:**
  - each `requestMetadata` call increments `metaGeneration`;
  - `setDirectory`, `setActive(false)` and a listing apply all increment it and request a stop;
  - a display-path result is applied only when its `metaGeneration` and listing `generation` both match (a key-pass result needs only the listing `generation`, so scrolling can't discard the pass), and only to the row found by **path key** at apply time, never by the row index captured at request time;
  - a result whose (size, modified) differs from the row's is discarded, and the row returns to `unrequested`.
- **Bounds:**
  - display queue: at most `kMaxMetadataWindow` pending rows, with at most 64 rows per `dataChanged` emission, coalesced on a 16 ms timer so GUI work per tick stays bounded;
  - per-file read: `kMaxReadBytes`;
  - folder budget for the first order: 20,000 image files or 4 s, waiting included, on every kind of storage, both named constants that only the lead may change. The background part and the key pass have none; they are bounded by the listing cap and the cache;
  - cache: `kMaxEntries`.
- **Truncated listings:** sorting covers only the listed subset; `truncated` already says so.
- **Parser trust:** the reader parses untrusted headers in-process on a worker thread, as `MetadataParser::parse` does. F4 must include it as a fuzz target.

## Failure and cancellation

| Case | Result |
| --- | --- |
| Admission refused | The row stays `pending` and is retried by the waiting worker every few milliseconds |
| Read error, unsupported format, truncated or cyclic metadata | `metaState` is `failed` or `unavailable`; the `*Known` flag stays false; the file sorts last; nothing throws across the worker boundary |
| The content isn't on this computer (Windows) | Not read. `metaState` is `unavailable`, the file sorts last, and nothing counts as partial |
| Cancel during the order pass | Cooperative through `std::stop_token` between files (a blocked OS read cannot be interrupted, the same limit as listing). No order is published and the old order stays |
| Folder budget exhausted | Publish with unread files last and `sortPartial = true`, read the rest in the background, publish once more |
| Key pass: a file can't be read, or the cache's bound was reached | The row stays unknown or `failed`, and `metadataPartial = true` |
| File changed during a read | The stale key is discarded |
| Listing replaced mid-pass | The stale result is dropped by generation |
| Reader absent (tests, or a core-only build) | Every key is missing, so natural order |

## Migration without behaviour change

| Site | A2's change |
| --- | --- |
| `navigation.cpp` `sortBefore` | Replace the two-key natural-order return with the semantics above. The old keys go through the same code. |
| `viewer_controller.cpp:591-595` (settings parse), `:1987-1991` (`setSortKey`) | Accept both strings. Unknown strings still fall back to Name, so older builds read new settings as Name. |
| `viewer_controller.cpp:1715` (`sort` command cycle) | **Unchanged**: four keys. The new keys come from the sort menu and Settings only. |
| `settings_policy.cpp:140` (`sort.key` choice) | Accept both, or a saved new key would fail settings validation. |
| `directory_entry_model.cpp:64` `sortSpec()` | Accept both. |
| `ui/SettingsDialog.qml:637-638`, `ui/Main.qml:1827` | Add both names. A2's brief grants these lines. |
| App startup | The app calls `setDefaultSortKeyReader(...)` once, before any worker runs. Tests without it keep current behaviour. |
| `FileMeta{a,b,c}` (`directory_listing.cpp:78,114`, `navigation.cpp:102`) | Compile unchanged. `FileMeta` grows from 24 to 48 bytes, about 2.4 MB more at the 100,000-entry cap. |
| `MetadataParser::parse` and the HUD | Untouched. The HUD keeps its full record; grid keys never go through it. |
| Roles | Appended after `CurrentRole`; existing role numbers and names unchanged. |

With no QML calling `requestMetadata` and no new sort selected, behaviour and I/O are identical to today.

## Acceptance tests A2 must pass

Generated media only. New `tests/meta_roles_tests.cpp` (core, no display) and `tests/meta_roles_ui_tests.cpp` (model plus QML grid), through a lead-provided `cmake/MetaRolesTests.cmake`.

- **Reader:** generated JPEGs with DateTimeOriginal, SubSec and Offset; no EXIF; orientation 6 (swapped dimensions); PNG IHDR; TIFF; a truncated APP1; a cyclic IFD; a 100 KiB APP1 beyond the read cap; EXIF Rating 0x4746 values -1, 0, 3 and 5; an XMP packet rating. Each case asserts the keys or the missing flags, and that nothing reads past `kMaxReadBytes`.
- **Sort:**
  - ascending and descending, with missing values last in both directions;
  - equal keys break ties by natural name;
  - an empty reader equals ascending natural order;
  - traversal (`Navigator::step`), `sortedImageFiles`, `listDirectory` and the grid's own listing path produce the same image order for the same folder.
- **Settings:** a saved `captured` key survives `settings_policy` validation and a restart; a build that does not know the key falls back to Name.
- **Parity across construction sites:** under `captured`, a step that crosses a folder boundary, a lookahead and a folder jump all use the installed reader, with no site falling back to natural order.
- **Order path:**
  - cancel mid-pass (no publication, old order kept);
  - folder budget exhausted on every kind of storage (`sortPartial`, unread files last), then the final order, published once;
  - steps go on while a new order is read, and a key press ends the wait for another folder;
  - the background part yields to a photo being opened and to a folder somebody waits for, and stops when the folder is left;
  - a file changed during the pass (stale key discarded);
  - a listing replaced mid-pass by a newer generation (stale result dropped);
  - admission held busy, then released: the pass waits, then continues, and the wait counts against the budget;
  - the grid and traversal read one folder at once: one pass, the same unread set and the same order when partial.
- **Key pass:**
  - `requestAllMetadata` leaves the order unchanged under every sort and fills off-screen rows;
  - scrolling during the pass discards nothing;
  - a second call in one listing generation starts nothing;
  - `setDirectory` and `setActive(false)` cancel it;
  - it reads past the first order's budget, and a file that can't be read reports `metadataPartial`;
  - a chip filter and a rating group settle once the pass ends.
- **Display path:**
  - window clamped to 512 rows;
  - scroll storm: 50 windows in a row leave at most 512 queued and only the last window applied;
  - a result for a row that moved, by an inserted file, lands on the right path;
  - a result after `setDirectory` is dropped;
  - `setActive(false)` cancels;
  - admission refused leaves the row `pending`, then fills after release;
  - a non-image row is `unavailable` with no I/O (counted through a reader hook);
  - no `data()` call performs I/O (hook counter stays 0 while delegates scroll).
- **Overlay:** an installed overlay overrides an embedded rating; a cleared overlay value keeps it; `invalidate` makes the next read see a new sidecar value; a `captured` sort pass doesn't call it, and a display read afterwards shows the sidecar's rating, not the embedded one.
- **Budget:** 10k generated rows, with `requestMetadata` GUI work per tick under 8 ms (label `budget`).

## Amendments (2026-12-24)

Decided by the lead after a measurement: on an SSD, files that were never opened took about 11 ms each, because the virus scanner looks at them first. 3,000 photos fresh from a card would have taken over half a minute.

1. The 4 s limit holds on every kind of storage, SSDs included.
2. A partial order is completed in the background and published exactly once more. The 20,000-file limit counts for the first order only.
3. A step inside a folder never waits. Only landing in another folder may, at most 4 s, and a key press ends it.
4. `requestAllMetadata` reads the whole folder in the background. `metadataPartial` is left for files that can't be read and for the cache's bound.
5. The grid says "Sorting by date taken…" when that takes longer than half a second, once.
6. **An explicit refresh (F5) reads the folder again.** A photo's revision is its path, size and modified time, so a tool that changes the date taken and restores both isn't noticed otherwise. F5 sets aside what is known of the folder's files. An order that shows stays until all are read again, and is then replaced once. A change that the watcher reports, or a visit to the folder, doesn't do this.
7. **Files whose content isn't on this computer are never read**, neither for an order nor for the rows on screen nor by `requestAllMetadata`, because that could download them. On Windows these are the files marked `OFFLINE` or `RECALL_ON_DATA_ACCESS`; `RECALL_ON_OPEN` has the same bit as extended attributes, so it isn't asked for. `FileMeta` has `bool remote{}` for it, appended last, which every listing fills from the attributes it already has. They are looked at once more just before a file is opened.
   - Such a photo counts as "date unknown": last, by natural name. Its `metaState` is `unavailable`. It is no error, and neither `sortPartial` nor `metadataPartial` is set because of it.
   - Once its content is here, the next listing has it read. What was read before the content went away stays valid, also after F5.
   - `remote` isn't part of a file's revision or of the cache key. A file that changes only this hasn't changed.
   - Elsewhere than on Windows `remote` is always false: there is no common mark for such files, so they are read like any other.
8. **Role values live only in `MetadataKeyCache`**, not in the model as well. So a row can return to `unrequested` without a signal, when the cache is cleared or its bound pushes the row out. Whoever clears the cache refreshes the grid, and a feature that needs every row calls `requestAllMetadata` again after a new listing.
9. `setSort` and `setIncludeHidden` don't stop the window's reads. Results are found by path and revision, so an old one can't land on a wrong row. Leaving the folder, hiding the grid and a newer window do stop them.
10. **A hung read** gives its scheduler slot back after 2 s. A drive with two such reads gets no more until one returns; other drives go on.

Added on 2026-12-25, after the second review:

11. **Headers are read in natural name order**, whoever lists the folder and however the file system orders it. So the photos that a partial order knows are the first by name, in the grid and in traversal alike.
12. **The GUI thread never waits for a listing.** What it says to a folder's record (a lease, F5, a key press) goes past the lock under which 100,000 photos are gone through, and large records are freed on a worker.
## Not covered

- Writing ratings, labels or picks (C1, C2), and sidecar parsing rules (C1 implements the overlay).
- Grouping, header rows and collapse (A3); chips and their counts (A4).
- Incremental listing and batched arrival (A1). This contract assumes A1's "definitive order published once" and adds only the key pass.
- HUD metadata (`MetadataModel`, `MetadataParser::parse`); its bit depth and colour space stay as they are (see CAPABILITY).
- Persisting metadata to disk; folder order (always natural, NAV-02); filters on metadata values.
