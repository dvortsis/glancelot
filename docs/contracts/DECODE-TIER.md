# DECODE-TIER contract

Status: **frozen** by PHASE2-CONTRACTS. Code references are at `b1d57cd`. D1 starts after PR 3 (`claude/stack-confirm-fix`) merges, because PR 3 changes the transfer path. Owner: Track D. Implementing packet: D1 (PERF-DECODE, F033). Decisions and their alternatives: [2026-11-05-phase2-contracts.md](../decisions/2026-11-05-phase2-contracts.md). Plan: [LEAD-PLAN-2026-10-22.md](../handoff/LEAD-PLAN-2026-10-22.md) section 6.

## Purpose

Let the viewer show a fast, honestly labelled lower-fidelity image first, then refine it to full detail. Orientation, colour and geometry stay identical across tiers, and a late lower tier can never replace a higher one.

**Amended December 22, 2026 (D1A, approved by the lead):** the amendments are listed in [Amendment 1](#amendment-1-december-22-2026-d1a). They add to the wire protocol and change none of the rules above it. [Amendment 3](#amendment-3-december-25-2026-d1b) adds the animation mode and the limits of very large photos.

## Consumers

| Consumer | Uses |
| --- | --- |
| D1 (PERF-DECODE, F033) | Implements the worker protocol, ladder policy, cache key and fencing; fixes the >64 MP scaled fallback (Fit stays when Full is refused). |
| D2 (F043) | Reads the per-image tier, source dimensions and `imageColour` for the HUD (CAPABILITY covers system facts only). D2 depends on D1. |
| D5 (F034 tiles) | Uses the reserved `Tile` tier and `DecodeRegion`; defines tile semantics. |
| D6 (F038) | Labels "source versus displayed": a histogram on a Fit buffer must say so. |
| A5 (PERF-THUMB) | Keeps its own thumbnail buckets; does not share Fit's. |
| E1, E2 | Ledger adoption for retained tiers; per-tier cache statistics in diagnostics. |
| C3 (compare panes) | Each pane requests its own tier; fencing is per pane generation. |

## Current state the contract extends

- `DecodeRequest` and `PixelBufferDescriptor` in `contracts.hpp` were declared and unused. This contract puts them to use as the in-process description of a request and result. They are not a wire format.
- The real contracts are:
  - **Worker wire protocol** (`src/worker/main.cpp`): argv `[path]`, then JSON lines with `phase` `probe`, the admission key, `decoded`, `ok`. The `--source-revision` and `--thumbnail-server` modes are separate.
  - **`glancelot::detail::DecodeCache`** (`src/app/decode_cache.hpp`, EN-05): the key is the `QString` from `Private::cacheKey(file)` (`viewer_controller.cpp:545`) plus a source token.
  - **`DisplayManager::updateImage(path, image, generation)`** (`display_manager.cpp:597`): rejects only `generation < current` (`:602`), so a later call with an *equal* generation is accepted whatever its fidelity.
  - **Status strings**, such as "Cached · display profile not yet managed" (`viewer_controller.cpp:1001`, `:1047`).
- RAW today decodes the embedded JPEG preview and presents it as the image. Under this contract that result is labelled **Preview, final** (PERF-03).

## Tiers

```
Preview  <  Fit  <  Full          (one whole-image fidelity ladder; rank 1, 2, 3)
Tile                               (region of the Full raster; separate channel, never replaces the base image)
```

- **Preview:** an embedded preview (RAW JPEG, EXIF thumbnail) or any cheap whole-image decode. Its size is whatever the source holds.
- **Fit:** a codec-scaled whole-image decode at a size bucket of at least the viewport's physical long edge. Buckets are powers of two from `kFitBucketMinEdge` (512) to `kFitBucketMaxEdge` (8192) px long edge, so `sizeBucket` is the bucket edge.
- **Full:** the full source resolution (today's raster path).
- **Tile:** a region of Full at full resolution, owned by D5.

**Invariants at every tier of one source revision:**

- (a) pixels are display-oriented, with the EXIF transform applied in the worker exactly as today (`setAutoTransform(true)`; scale in stored orientation, then transform);
- (b) pixels are converted to the same working space by the same code path (today sRGB `RGBA8888`), so `colorSpace` is identical;
- (c) `sourceWidth` and `sourceHeight` (display-oriented full-resolution size) are identical;
- (d) viewport geometry (zoom percentage, pixel coordinates, normalised centre) is defined in **source** pixels, never buffer pixels.

## Frozen interface

### In the tree now: `include/glancelot/contracts.hpp`

`DecodeTier`, `tierRank`, `decodeTierName`, `parseDecodeTier`, `kFitBucketMinEdge`, `kFitBucketMaxEdge`, `DecodeRegion`, and the appended defaulted fields on `DecodeRequest` (including `refresh`) and `PixelBufferDescriptor`. The defaults mean Full, today's behaviour. Nothing outside the compile test uses them until D1.

### Applied by D1 (D1's brief grants these exact diffs)

`include/glancelot/display_manager.hpp`, which closes the equal-generation gap:

```diff
+#include "contracts.hpp"
@@
-    void updateImage(const QString& path, const QImage& image, quint64 generation);
+    // Same generation: rejected only when tierRank(tier) < tierRank(current tier) (a late lower tier). A refresh is never
+    // lower than what's shown, so it needs nothing more here.
+    // An equal tier is accepted: idempotent re-publishes stay valid (the currentImageRequested handler at
+    // viewer_controller.cpp:479-481, timed publishing at display_manager.cpp:138 and :654, the clears at
+    // viewer_controller.cpp:232 and :1097). A newer generation always resets the tier floor. The defaults keep
+    // today's callers unchanged.
+    void updateImage(const QString& path, const QImage& image, quint64 generation,
+                     DecodeTier tier = DecodeTier::Full, QSize sourceSize = {});
```

`IPresentationWindow::setPrimaryImage` stays. D1 adds a source-size setter on the presentation canvas so Fit renders at source geometry. That is a Track D render file, not a shared header.

`include/glancelot/viewer_controller.hpp`:

```diff
+    // "preview" | "fit" | "full"; "" when no image. imageWidth/imageHeight keep meaning source size (equal to the
+    // buffer for Full, so unchanged today); when the source size is unknown (sourceWidth == 0, e.g. a RAW Preview)
+    // they and all viewport geometry fall back to the buffer size. imageFinal is false while a refinement is pending.
+    Q_PROPERTY(QString imageTier READ imageTier NOTIFY imageChanged)
+    Q_PROPERTY(bool imageFinal READ imageFinal NOTIFY imageChanged)
+    // {"tagged":bool, "description":string} for the applied image; empty when none. Set with imageTier under the apply rule.
+    Q_PROPERTY(QVariantMap imageColour READ imageColour NOTIFY imageChanged)
```

`src/app/decode_cache.hpp` (Track D owned, not a shared header):

```diff
+struct DecodeCacheKey {
+    QString source;                               // cacheKey(file), unchanged
+    DecodeTier tier{DecodeTier::Full};
+    int sizeBucket{};                             // Fit only
+    // Full -> source verbatim (byte-identical to today, so `cache` tests are unaffected);
+    // other tiers -> source + '\x1f' + tierName + ':' + bucket.
+    QString encoded() const;
+};
 class DecodeCache {
 public:
-    bool contains(const QString& key) const { return cache.contains(key); }
-    QImage reuse(const QString& key,const QString& sourceToken) const;
-    bool insert(const QString& key,QImage pixels,const QString& sourceToken);
-    bool remove(const QString& key) { return cache.remove(key); }
+    bool contains(const DecodeCacheKey& key) const;
+    // Dominance: returns the highest whole-image tier cached for key.source whose rank >= the requested rank
+    // (and, for Fit, whose bucket >= the requested bucket), with a matching non-empty token. `hit` reports the tier.
+    QImage reuse(const DecodeCacheKey& key, const QString& sourceToken, DecodeTier* hit = nullptr) const;
+    // Rejected when a higher whole-image tier with the same token is already cached (no downgrade).
+    // Storing a whole-image tier removes lower tiers and other Fit buckets of the same source and token, and every entry of
+    // that source under another token. Capacity unchanged (128 MiB).
+    bool insert(const DecodeCacheKey& key, QImage pixels, const QString& sourceToken);
+    int removeSource(const QString& source);       // every tier of one source (revision mismatch, delete)
```

`Tile` entries are not stored by this cache. D5 defines a tile cache under the ledger. The key carries no decoder or colour-pipeline version, because this cache is memory-only and lives for one process. Any future disk cache must add one.

### Worker wire protocol (`src/worker/main.cpp`; Track D)

- **Arguments.** argv `[path]` means Full, unchanged. New forms: `[--tier, fit, --edge, N, path]` and `[--tier, preview, path]`. Any other combination is a protocol error.
- **Messages.** Hand-written JSON fields, as today; `DecodeRequest` and `PixelBufferDescriptor` are not serialised. `probe` and `decoded` add `"tier"`, `"sourceWidth"`, `"sourceHeight"` and `"final"`. The parent validates as follows:
  - the echoed tier must equal the requested tier;
  - for Fit, `max(width, height) <= edge`;
  - the source dimensions must be at most 32768 and, when both tokens are non-empty and equal, identical across tiers (a different or empty token is a new revision or an unproven one, so new dimensions are not an error);
  - the existing byte, stride and 256 MiB checks still apply.

  A mismatch fails the request as an invalid decoder response.
- **Allowlist.** The duplicated format allowlist (`src/worker/main.cpp:103` and `:232`) becomes one function shared by all tiers. CAPABILITY reads that same list.
- **Persistent worker (D1's experiment behind a switch).** Any persistent protocol must carry a per-request id echoed on every message, reset all per-request state between requests, keep the hard deadline and crash isolation (PERFORMANCE-STRATEGY section 7), and obey the same apply rule. A message whose id is not the current request's is dropped. The rest of its shape is D1's.
- **Transfer buffers.** The class is whatever PR 3 lands. The GUI thread never takes a cross-process lock on a transfer buffer and never blocks on one, and each tier has its own buffer. RESOURCE-LEDGER states when its bytes are released.
- **Fit's allocation bound.** A named `kFitMaxSourceBytes` per format class, in the worker. JPEG scales in the codec, so it may exceed 256 MiB of source, with a hard cap set by D1's measurement. PNG, TIFF, WebP and the others decode whole before scaling, so they keep today's 256 MiB source cap and go straight to the refusal text.

## Ownership, threading and bounds

- **GUI thread:** `ViewerController` owns the ladder, `DecodeCache` and the shown tier. Decoding happens only in the worker process. No tier is decoded or scaled on the GUI or render thread. Scaling for Fit happens in the worker.
- **Sequential ladder** (replaced by "Full beside its Fit" in Amendment 2)**:** at most **one** in-flight decode per selection generation. Full starts after Fit is applied or fails, never concurrently (PERFORMANCE-STRATEGY section 7: no doubled memory). Full admission keeps counting the shown Fit image (`image.sizeInBytes()` is already in the allowance, `viewer_controller.cpp:1020`) until E1 replaces it.
- **Apply rule (the core fence):** the controller applies decode result R only when `R.generation == generation` and one of these holds:
  - nothing is shown for this generation;
  - `tierRank(R.tier) > tierRank(shownTier)`. The decodes of one generation run one at a time, so a result is never older than what's shown, and a different token here simply means a fresher revision (Fit under T1, then Full under T2, applies and ends with `imageFinal` true). An empty token, meaning the revision probe was not `known` on a weak or network filesystem, may still refine the display; it is only not cached;
  - R came from a **refresh** request and its rank equals the shown rank.

  Other results are dropped, with the perf flag `Stale`. `DisplayManager::updateImage` adds defence in depth: it rejects only a strictly lower tier at equal generation and accepts equal-tier re-publishes.
- **Refresh (EN-11).** Most source revisions take a new generation through `ViewerController::open` (`viewer_controller.cpp:1702`). EN-11's late baseline deliberately does not: `Private`'s observation handler (`:428`) runs `cancel();cacheReuseAllowed=false;quietDecode=background;decode(path,generation);` in the same generation, because it must not disturb the open's own listing or a newer request. The pixels on screen may then be stale, so that decode is a refresh (`DecodeRequest::refresh`), and its result must replace them.
  - **While a decode still runs (NO-NEEDLESS-RESTART, 2027-01-01).** A late baseline that comes before the first picture doesn't stop that decode. When the decode delivers, or its cached pixels are confirmed, its source token is compared with the revision that the baseline saw: if they are equal, nothing is read twice; if not, the result isn't shown and one fresh decode follows, as for a refresh. It also follows when that decode fails, except after a timeout or for want of memory. Without a provable revision the decode restarts at once, as before.
  - A refresh never starts below what's shown, so the view never drops in quality: with Full shown it requests Full; with Fit shown it requests Fit at the shown bucket, then the ladder continues; with a final Preview it requests Preview. So its results reach `DisplayManager` at an equal or higher tier.
  - It cancels any refinement in flight, under the one-in-flight rule. `imageFinal` is false only while a higher tier is pending.
  - A file being rewritten can't loop: each observation starts at most one refresh, as EN-11 does today, and a ladder ends at its last tier.
- **Priority:** the first tier of a generation runs at `Foreground`, and refinement at `Visible`, so background work competes with a refinement and never with the first paint. In the ledger, every tier of the current image reserves as `Foreground` whatever its job priority, so a Full that today's limits admit can still use the headroom (RESOURCE-LEDGER). Under `Quality` reclaim (RESOURCE-LEDGER) a pending Full doesn't start, which leaves Fit shown with `imageFinal = true` and the honest status; shown pixels are never swapped for lower ones.
- **Viewer state during a ladder:** the first applied tier sets `imageReady = true` and `loading = false`, as a decode does today, with `imageFinal = false` until the last tier. Phase 1 code keeps working unchanged: `currentImageRequested` still publishes, and passes the shown tier and source size (`viewer_controller.cpp:481`), so re-published Fit pixels stay labelled; `DisplayManager` keeps them with its pending frame for the timed paths (`display_manager.cpp:138`, `:654`), `navigating` (PR 3) settles when the destination is handed to `open()` and does not wait for a refinement, and the slideshow's clock runs from the first applied tier. `scheduleLookahead` waits for `imageFinal`, so prefetch never competes with a refinement. The status text keeps naming the tier.
- **Frames held elsewhere:** `pinReference`, `pinCurrentImage` and `setComparisonImage` pin whatever is shown. When Full arrives for the same generation and path, the controller re-offers it to the holder through the same call, so the reference or pinned output refines too. If the budget refuses, the holder keeps its lower tier, labelled. The F040 and pin refusal rules in `DisplayManager` are unchanged.
- **Ladder policy (D1):** use Fit then Full only when the source has at least 2x the pixels of the Fit bucket. Otherwise go straight to Full. RAW is Preview final until a sensor decoder exists. Both are named constants; changing them needs D1's measurements in its handoff.
- **Bounds:** cache 128 MiB (unchanged); at most 3 whole-image tiers per source, and in practice 1, because a higher insert evicts lower; per-tier probe limits as today.

## Failure and cancellation

| Case | Result |
| --- | --- |
| Full fails or is refused after Fit is shown | Fit stays and the status says so ("Scaled preview: <reason>"), with `imageFinal = true` and tier `fit` |
| Fit fails | The ladder falls through to Full |
| Both fail | The usual failure path; nothing unrelated replaces a valid image (F061) |
| Worker killed mid-Full | Fit stays; the status is honest |
| Worker echoes the wrong tier, Fit larger than its bucket, or source dimensions differ between tiers of one non-empty token | Fails as an invalid decoder response |
| Navigation | Kills the in-flight worker as today; no queued Full survives a generation change |
| Worker killed mid-transfer | The buffer is released and the GUI thread does not wait |
| Fit's source exceeds `kFitMaxSourceBytes` | No Fit is attempted; the refusal text, as for Full |

## Every cache reader and writer (migration without behaviour change)

| Site (`viewer_controller.cpp`) | Tier after migration | Behaviour |
| --- | --- | --- |
| Foreground decode, `phase=="decoded"` insert (`:1043`) | Full, bucket 0 | Key `encoded()` equals today's string; identical |
| Revision-only reuse (`:991`) and its remove (`:995`) | Request Full; dominance returns Full only (no other tier is ever stored before D1); remove becomes `removeSource` | Identical |
| `contains` before revision-only (`:946`) | `contains({key, Full})` | Identical |
| Baseline proof after registration (`:425`) | `reuse` at the shown tier and bucket, with the `registered` token, so a late baseline with current Fit pixels starts no refresh | Identical while only Full exists |
| Late baseline refresh (`:428`) | `decode` with `refresh` set; with `cacheReuseAllowed` false it skips the cache and inserts as usual | Identical while only Full exists: the result replaces the shown image, and `controllerLateCoalescedBaselineDecodesOnce` still passes |
| Prefetch insert (`:755`), `contains` before prefetch (`:832`) | Full (D1 may switch prefetch to Fit later) | Identical |
| Allowance (`:727`, `:1020`), `clear` (`:471`, `:891`, `:899`, `:1021`, `:1930`, `:2106`, `:2175`) | All tiers | Identical |
| `isLastDecodeCacheHit` | True when any tier at or above the requested one was reused. Documented on the property | Identical while only Full exists |
| `decodedCacheBytes/Count`, `clearDecodedCache` | All tiers | Identical |
| RAW path | Labelled `preview`, `final=true` | Pixels and status text unchanged; `imageTier` reports `preview` |
| `DisplayManager::updateImage` callers | Default `Full` until the ladder is on. D1 passes the shown tier and size at `:481` and in the controller's own publishes | Identical before the ladder |
| Status text, `decoded.color` (`:1047`) | D1 parses `tagged` and the description into `imageColour`. The status string is unchanged until D2 | Identical |

Before D1 enables the ladder, the only observable change is `imageTier` (`full`, or `preview` for RAW).

## Acceptance tests D1 must pass

Generated media only. Extend `tests/cache_tests.cpp` through the lead's cmake; add `tests/decode_tier_tests.cpp` (worker plus controller, offscreen).

- **Identity across tiers:** a generated 4000x3000 JPEG with EXIF orientation 6 and an embedded Display P3 profile, and the same as untagged PNG. Fit (bucket 1024) is compared with Full downscaled to the same size in the test:
  - same orientation, so the aspect ratio is swapped correctly;
  - mean channel difference at most 2/255, with no hue shift on saturated patches;
  - same `colorSpace` and source dimensions.
- **Fencing:**
  - Full applied, then a late Fit for the same generation, is dropped (controller and `DisplayManager`);
  - Fit for generation N arriving after navigation to N+1 is dropped;
  - a non-refresh equal-tier decode result arriving twice is dropped by the controller, while `DisplayManager` accepts an equal-tier re-publish (opening a presentation after Full still shows the image);
  - Full with an empty token after Fit still refines the display and is not cached;
  - a revision change (new generation) shows a new Fit even though Full of the old revision was shown.
- **Refresh (EN-11):**
  - `tests/fs_watch_tests.cpp` `controllerLateCoalescedBaselineDecodesOnce` passes unchanged, including `fresh-pixels`, with the ladder off and on;
  - a late-baseline refresh replaces an equal tier, with Full shown, and the view never shows a lower tier;
  - the same refresh with Fit shown goes to Fit, then Full, and ends with `imageFinal` true;
  - Fit under T1 and Full under T2 applies Full and ends with `imageFinal` true, with the old token's cache entries gone;
  - a file with new dimensions between tiers is not an invalid response;
  - a file rewritten repeatedly starts at most one refresh per observation;
  - a late baseline with current Fit pixels starts no refresh and leaves the refinement running.
- **Colour:** `imageColour` is set with the applied tier, and a result dropped by the fence changes nothing; a tagged and an untagged image report differently.
- **Phase 1 state:**
  - with the ladder on, `imageReady` turns true at the first tier, `imageFinal` at the last, and `navigating` falls without waiting for refinement;
  - a slideshow step during refinement cancels it and the next photo shows;
  - a reference pinned at Fit refines to Full when it arrives, and keeps Fit, labelled, when the budget refuses.
- **Cancellation:**
  - navigate away during Fit, and again during Full: no worker survives, nothing applied, admission released once;
  - kill the worker mid-Full: Fit stays and the status is honest.
- **Failure:**
  - Full exceeds the 256 MiB or headroom limit: Fit stays, labelled scaled (the >64 MP fix);
  - a generated PNG above the source cap gets no Fit and the refusal text, and a re-published Fit keeps its tier and source size on the presentation;
  - a truncated JPEG makes Fit fail, then Full also fails with the corrupt-versus-unsupported message;
  - a worker echoes the wrong tier: invalid response;
  - Fit result larger than the bucket: rejected;
  - source dimensions differ between tiers of one non-empty token: rejected.
- **Cache:**
  - Full key byte-identical to the current key (regression);
  - dominance: Full cached, Fit request reuses it;
  - no downgrade on insert;
  - higher insert evicts lower, and a Fit insert evicts other Fit buckets of that source;
  - token mismatch misses every tier;
  - capacity accounting covers all tiers.
- **Sequential memory** (one Fit and one Full at most since Amendment 2)**:** a hook asserts that no two decode processes for one generation overlap.

## Amendment 1 (December 22, 2026, D1A)

- **Protocol version.** Every message of the photo protocol carries `"protocol"`, the number `kDecodeProtocolVersion` in `src/worker/decode_protocol.hpp`. The viewer checks it before anything else, and a missing or different number fails the request with a text of its own that names the cause. Any change of the messages or arguments raises the number.
- **Raising a Fit in the reply.** The viewer's reply to `probe` may add `"tier": "full"`, so that a photo for which the ladder does not pay is decoded once, by the process that is already there. The rules:
  - only upwards: it is accepted for a Fit request only, and any other value or any other request is refused with an error;
  - the viewer makes the memory check, the lease and the transfer buffer for the full size before it replies;
  - `decoded` echoes the tier that was admitted, and any other echo is an invalid decoder response.
- **`scales`.** `probe` says whether the codec scales while it decodes. The ladder needs that as well as the 2x rule: the other codecs decode the whole photo before they scale it, so the ladder would do that work twice.
- **`tagged`.** `decoded` says whether the photo carried a colour profile. `imageColour.tagged` comes from it and not from the status text.
- **Adobe RGB without a profile (ADOBE-RGB-EXIF).** A JPEG file without a profile whose first EXIF data has colour space 65535 and the interoperability index `R03` is converted from Adobe RGB (1998), as a photo, a thumbnail and the preview of a RAW file. `tagged` is false, and `"color"` has a text of its own (`kAdobeRgbByExif`). Any profile in the file counts more, also one that can't be read.
- **RAW previews** report 0 by 0 as the size of the source, because the viewer cannot know the size of the sensor image from the preview.
- **Cache.** `reuse` also returns the facts that belong to the pixels (source size and `imageColour`), and `hit` names the whole key, bucket included, because a refresh of a reused Fit starts at its bucket.
- **Priority.** This replaces the sentence of "Ownership, threading and bounds" that runs refinement at `Visible`. Every tier of the photo on screen runs at `Foreground`, because `IoScheduler` has no `Visible` priority, and refuses every priority below `Foreground` while two background jobs run (one on a hard disk). The photo would stay scaled. The conditions:
  - the Fit of a newly opened photo goes before any Full;
  - a step cancels the Full it leaves behind before the new photo asks for admission;
  - at most one Full decode runs per visible canvas;
  - prefetched neighbours keep their present priority.
- **Admission of a refinement.** A Full that the shared decode memory refuses only because other jobs hold it waits for one of them to end. It ends the ladder only when memory is short whatever the other jobs do.

## Amendment 2 (December 22, 2026, D1A)

- **The ladder is on.** `DecodeLadder::enabled` is true. A JPEG whose pixels are at least twice those of the Fit is shown at the size of the window first; everything else is decoded once.
- **Size of a Fit.** Its longest side is exactly the bucket, whatever the codec could do more cheaply, so a Fit has every pixel that a view of that size shows.
- **RAW previews come in two steps too.** `--tier preview --edge N` is the embedded preview scaled, and `final` is false for it; the whole preview follows. Both are `preview`, and neither is ever called `fit` or `full`. The viewer may raise the scaled one in place with `"tier": "preview"`. The size of the source is now that of the preview: it is the largest picture the viewer can show of the file, and the canvas needs one size for both steps. This replaces the bullet on RAW previews in Amendment 1. In the cache, a scaled preview has its bucket in the key, and the whole preview takes its place. The apply rule counts the whole preview as higher than a scaled one.
- **Protocol 2**, for the scaled preview and the source size of RAW files.
- **One value for a canvas.** `PhotoImage` (`include/glancelot/photo_image.hpp`) carries the pixels, the size of the source, the selection, the revision and the tier. `ViewerController::photo` replaces the property `image`, so no canvas can see new pixels with an old size. `IPresentationWindow` gets `setPrimaryPhoto` and `setSecondaryPhoto`; an implementation that has neither shows the pixels alone, as before. COMPARE-PANES builds on these calls and is not changed by them.
- **What the canvas does with a better tier.** Zoom, position, rotation and loupe are in pixels of the source and stay. The canvas keeps drawing the texture it has for as long as that has at least as many pixels as the picture takes on the screen, in physical pixels, at the current zoom. It is checked for every frame, so enlarging the window, moving it to a denser monitor, zooming, turning or the loupe brings in the full pixels in the next frame.
- **Copying waits.** An action that hands out pixels never hands out a scaled photo. It waits for the last tier; if that does not come, or the user moves on, nothing is handed out and the status says so.
- **Full detail refused for memory.** The Fit stays and the status says why. Zooming past the Fit shows the usual message about memory. The viewer looks again after 2 seconds and then less and less often, up to once a minute, and whenever someone zooms past the Fit; it starts a decode only if the memory is there.
- **Full beside its Fit.** This replaces "at most one in-flight decode per selection generation". Once the Fit has its memory and its answer, the whole photo starts beside it, if the decode memory has room for both and the photo is not on a hard disk; otherwise it starts after the Fit, as before. At most these two run for one photo. The result of the Full waits until the Fit has been applied or has failed, so the order of the tiers on screen does not change. If this Full fails, the ladder tries it once more in its normal place, and only that attempt can end the refinement. A step cancels both before the new photo asks for admission. Zooming never starts it again.
- **Settling.** No Full starts, beside its Fit or after it, before its photo has been the current one for `DecodeLadder::settleMs`, 150 ms. Whoever steps faster than that decodes Fits only.
- **Memory for a small photo.** A photo for which the ladder does not pay is still shown scaled if there is memory for that and none for the whole.
- **Pixels leave the transfer buffer on a thread of their own** when they are more than 8 MiB, so the interface does not stop for them. The worker's exit is handled after its picture.
- **A photo that is held after its selection** (December 23, 2026, agreed with the lead). The reference, the pin of the output, a held output and what it is compared with refine to full detail also when the user has gone on to another photo. `DisplayManager::scaledHeld` names those that are still scaled and says whether the image budget has room for all of their pixels; `refineHeld` gives them the pixels and changes nothing else, so zoom, position and rotation stay. `PhotoImage::sourceToken` names the file and its contents: the proven revision or, where the system can't prove one, the size and time of change that `decoded` reports as `fileStamp`. Pixels with another name never take the place of what was pinned. The rules:
  - the photo on screen goes first, the held photo next, prefetched neighbours last;
  - a step stops the decode of a held photo. One that was stopped twice, or whose photo the user has zoomed past its pixels, runs on beside the steps. If the photo on screen can't get its memory because of it, the first tier takes the memory back, and full detail waits;
  - a photo that was zoomed starts at the next pause, before the full detail of the photo on screen has come;
  - when the photo is released, its decode stops;
  - without memory or budget it stays scaled, zooming says so with the usual message, and it is tried again as in "Full detail refused for memory".
- **Persistent worker: not taken up.** A worker never sees two files. A worker that is started ahead of time and serves one photo was measured, and brings the first step 33 to 90 ms sooner; it comes as a packet of its own, DECODER-AHEAD, with a security review (Amendment 3, "Decoder ahead").

## Amendment 3 (December 25, 2026, D1B)

Granted by the lead for D1B. It adds to the protocol and to the limits; the rules of the tiers stay.

- **Protocol version 3.** `probe` adds `"pictures"` and `"held"`. `probe` and `decoded` add `"format"` and `"orientation"`.
  - `"pictures"` is 1, or 2 for two or more. The viewer opens an animation only for 2, or if the number is missing.
  - `"format"` is the format of the file's content, such as `JPEG`. `"orientation"` is 1 to 8, as in EXIF. The information panel shows both, and the size from `"sourceWidth"` and `"sourceHeight"`. They stay with the photo in the cache.
  - `"held"` is what the JPEG codec keeps of the whole file beside the pictures, in bytes: 0, or up to 8 for each pixel of the source if it has to collect the file first. It is the same for Fit and Full. The memory check adds it to the pixels. The viewer refuses less than 0 or more than 1.25 GiB.
- **Admission** (`bookedBytes`). Of the 256 MiB that all reads share, a decode books its pixels and `"held"`, but leaves 16 MiB for small jobs: `min(bytes + held, limit - 16 MiB)`, or `bytes + held` if the limit is 16 MiB or less. So a thumbnail or a read of tags doesn't keep a photo from opening, and two large ones never run together. Reads that run at once can take up to 16 MiB more than they share, and what the codec keeps beyond that, which the check of free memory counts. Only another large job can be in the way of a photo. Then the photo waits up to 5 seconds without a message. It keeps its place meanwhile: no large thumbnail starts, and nothing is read ahead. Full detail starts no decoder before there is room for it, and keeps its place too, without a time limit or a message.
- **Thumbnails** have a protocol of their own. Of a JPEG of which the codec would keep more than 64 MiB, or a photo in another format with more than 128 MiB of pixels, the worker reads the header only and answers `{"id", "phase": "large", "held"}`. The viewer asks again with `"alone": true`, after the other thumbnails: one at a time, with the same booking, and only if the PC has the memory (the rule for reading ahead). Else that thumbnail fails, and can be asked for again. It starts only while no photo is being decoded for the screen, or waits. A photo that is opened later runs beside it if both bookings fit; if not, the thumbnail is stopped and made later. Other photos take no step more.
  - **The opened photo goes first (OPEN-BEFORE-THUMBNAILS).** While a photo is being decoded for the screen, or waits for that, no thumbnail starts; one that runs is finished. If that goes on for two seconds without a pause, one thumbnail at a time is made beside it, so that they still come.
  - Before it reads a file for which the codec holds more than 16 MiB, the worker says `{"id", "phase": "takes", "bytes"}`, once. The viewer counts that in the resource ledger until the worker is done or has ended. It is no part of the booking that decodes share, so it can't keep the opened photo waiting.
- **Reading ahead.** A neighbour that is refused for memory, or can't be decoded, is asked once. No process starts for it again until its size or time has changed, or there is memory for it.
- **The decoder process alone reads pictures.** In the viewer process no image reader opens a photo, an animation or a document. The information panel reads tags in the first 256 KiB of the file with the app's own parser.
- **`kFitMaxSourceBytes`.** A Fit of a JPEG may start from up to 1 GiB of source pixels (268 megapixels), or 512 MiB (134 megapixels) if the codec has to keep the whole file: a progressive one, or one with its colours in separate scans. Other formats stay at 256 MiB. Thumbnails have the same limits. The codec's own scaled picture stays within 256 MiB, so a Fit of a very large photo can be a little smaller than its bucket. No side is longer than 32,768 pixels.
- **A photo that can't be decoded in full** keeps its Fit, with the status "Scaled preview: the photo is too large to be shown in full detail." No Full decode of it is started while it is on screen.
- **Damaged or unknown.** Content that starts like a supported format but can't be read is reported as damaged. Only other content gets the list of supported formats.

### Protocol versions 4, 5 and 8

- **Version 4 (SHOWN-FILE-IDENTITY).** `decoded` adds `"seen"`, the identity of the file that was read. It is an empty object if the file changed while it was read.
- **Version 5 (D2).** The new argument `--capabilities`, alone: the worker opens no file, answers once with `{"phase": "capabilities", "formats", "missing", "qt"}` and ends. In `decoded`, `"color"` has a text of its own for a CMYK photo without a usable profile (`kPlainInk`).

- **Version 8 (CLOUD-FILES and INCOMPLETE-PHOTO).** Both were made as version 7, each without the other, so 7 never stands for one thing.
  - CLOUD-FILES adds the answer `kOnlineOnly` about a file whose content is only online, the argument `--fetch path` with its messages `fetching` and `fetched`, and `--opened version` in front of the other arguments, also in the line of a decoder that was started ahead (`src/worker/decode_protocol.hpp`).
  - INCOMPLETE-PHOTO: `decoded` adds `"incomplete"`: a part of the picture's data isn't in the file, and what there is of it is shown. It comes from what the codecs say (`picture_end.hpp`) or from the file's own numbers, never from the pixels: JPEG, GIF (its first picture) and uncompressed BMP. PNG, WebP and TIFF can't be read then, and the error ends with `kEndsEarly`. One without a readable size ends with `kNoValidSize`. TGA, WBMP, icons and run-length BMP files can't tell. Of a RAW file only the preview is read, so nothing is said about it. Thumbnails don't ask.

### Decoder ahead (DECODER-AHEAD, protocol version 6)

argv `[--ahead]`. 100 milliseconds after the pixels of a photo are there, so that it is drawn first, the viewer starts one decoder for the next one. It loads the codecs and waits for one line, `{"arguments": [...]}`, with the arguments of a scaled decode and an absolute path. Then it goes on as if it had been started with them: probe, reply, decoded, end. It refuses every other request and ends. So no process sees two files, and there is no state to reset and no request id.

- **Who uses it.** Only the first scaled decode of an opened photo. Everything else starts a decoder of its own: full detail, reading ahead, checks of a file's identity, a comparison, a pinned photo. If none waits, or the path can't be written as JSON, a decoder starts as usual.
- **One in the whole app.** Each window is a process, so the one that has a decoder waiting holds `decoder-ahead.lock` in the settings folder. The system frees that lock when the process ends. Only the app that the user works with keeps one: it ends as soon as the window is no longer active, after five minutes without a new photo, and when memory is short.
- **Memory and disk access.** It is counted as 32 MiB of worker memory in the resource ledger, as speculative, which is an estimate. It reads no photo while it waits, so it takes no place in the I/O scheduler. The photo that takes it books its place and its memory like any other.
- **Failures.** One that ends on its own isn't missed: the next photo starts a decoder as usual. If it ends after it was given a photo and before its first answer, the same request goes to a fresh decoder, once. If that one answers, the loss is counted like the others; if it doesn't either, it was the file. After three losses in a row no more are started, and a photo that a waiting one has served begins the count again. If it dies after its first answer, the photo is decoded in full by a new one, as after any failed first step. The limit of 15 seconds starts when the photo is given to it. Without the viewer its input ends, and so does it.

### Animation mode

argv `[--animation, path]`, with an absolute path. One process serves one animation or multipage document for as long as the viewer has it open. Requests and answers are lines of JSON, one request at a time. Each answer has `"protocol"` and the request's `"id"`.

| Request | Answer |
| --- | --- |
| `open`, with `size` and `changed` from an earlier answer to go on with the same file only | `opened`: `kind` (`still`, `animation` or `pages`), `count` (0 until it is known), `held`, `size`, `changed` |
| `count` | `count`: the number so far, and `done`. It goes on for a few milliseconds, or for one page |
| `read`: `number`, and `keep` if its pixels are needed | `picture`: `number`, `delay`, `width`, `height`, or `damaged`. Or `end`, for pages with their `count`. Or `wait`, with the `count` of the pages found so far: this one isn't found yet, so the viewer asks again. Or `room`: the transfer segment is missing or too small, and `bytes` are needed |
| `room`: `key` of a new segment | the answer to the `read` before |
| `release` | `released`: the file is closed until the next read |

- Any request can be answered with `failed`: the file can't be read, or isn't the same one any more.
- Pixels are RGBA8888 in sRGB without gaps, converted by the same function as photos. The viewer copies them out before its next request.
- GIF and WebP pictures come in order from the first. Pages come in any order, the right way up, as the photo does.
- `open` looks for a second page, and goes on for 50 milliseconds at most, so that nearly every document has its number at once. A long one on a slow drive gets it later, while its first pages are shown.
- **Limits:** 15 seconds for an answer, 64 KiB for a message, 256 MiB and 32,768 pixels on a side for a picture. The viewer checks the version, the id, the kind of answer, the number and the size of each picture. The number in a `wait` has to grow. A picture is shown for 655,350 milliseconds at most, as long as a GIF can ask for.
- **Lifetime:** the process ends when the animation is closed, when all pictures are in memory, after a file read error, and when its input ends. The viewer stops it if it breaks a limit, and looks ten times a second whether it says something while nothing was asked, but only while it waits for a request. If the viewer no longer wants a page, it stops asking after the next `wait`. Playback then tries the missing picture once more with a new process; after that only the user does.

## Not covered

- Tile semantics, the tile cache, region decode capability and pan cancellation (D5). Only the enum value and `DecodeRegion` are reserved.
- Higher-precision formats (`Rgba16Float`), HDR, and output or monitor colour (D4, COLOR-04). Tiers do not change the working space.
- Resource ledger accounting (E1); thumbnails, except for the limits in Amendment 3.
- System capability reporting (CAPABILITY). Per-image tier facts live here, in `PixelBufferDescriptor`.
- RAW sensor decode and new codecs (EN-09 dependency decisions).
