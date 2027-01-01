# Glancelot requirements and acceptance matrix

Baseline: October 17, 2026. Rows describe target acceptance, not blanket implementation claims; consult the work queue and verification records for actual delivered evidence. The phase is the intended first complete delivery; prototypes may appear earlier. M0-M6, including the approved M2.1 priority milestone, form the proposed v1; E1-E3 are expansion milestones defined in [the build plan](BUILD-PLAN.md). “Conditional” means a dependency/platform/format feasibility gate must pass before the feature can be promised. Approved amendment: core folder tree moves from M3 to the next milestone M2.1; UX-12 adds persistent numbered-window browsing locations. There are now 96 requirement rows including the workspace amendment below.

Approved workspace amendment, October 17, 2026: add UX-13 through UX-18 and FS-01/FS-02, bringing the target inventory to 96 rows. These eight new requirements take priority within M3 per WORK-QUEUE.yaml. Advance only explicit file/folder deletion and its safety gates from the M4 file-operation scope; tagged copy/move, XMP and other culling remain M4. Existing acceptance criteria remain in force; this amendment is planning, not delivery evidence.

Approved scope amendment, December 17, 2026 ([decision](decisions/2026-12-17-v1-scope.md)): release 1.0 is the viewer and culler, M0-M4 plus the M5 items already delivered, qualified for release. Rows whose phase reads "1.x" are outside 1.0 and follow it; their acceptance criteria are unchanged. PERF-02 is a measured report in 1.0, not a release gate. E1-E3 are unchanged. Moving a 1.x row back into 1.0 needs a new decision file approved by the user.

Approved amendment, December 22, 2026 ([open 1.0 decisions](decisions/2026-12-22-open-1.0-decisions.md); [Overwrite and pair rename](decisions/2026-12-22-overwrite-and-pair-rename-1.1.md)). The decision files give the reason for each line. A clause marked "1.1" or "1.x" in a phase is outside 1.0, as in the December 17 amendment, and its acceptance criteria are unchanged. The number of rows stays at 96.

- **Moved to 1.x:** the "full" part of COLOR-02. 1.0 works in sRGB.
- **Moved to 1.1:** Overwrite, and renaming a RAW and JPEG pair together (META-07); both depend on the operation journal and undo. External tools (META-10): several tagged files since December 22, and the whole requirement since [December 25, 2026](decisions/2026-12-25-scope-and-build-rules.md). Opening a photo that is too large for the memory at a smaller size (part of PERF-06, also December 25). Settings preview with revert (UX-17). "Show more" past 100,000 files in a folder (UX-16).
- **Moved to 1.1 because no work was planned for them:** mouse-button remapping, pinch and touch gestures (IN-01); showing skipped folders (NAV-04); an image-sized window (UX-01); filter controls in the photo view (UX-02); pixel coordinates and the scanning state (UX-05); per-edge triggers and their delay (UX-06); a saved custom background (UX-07); loupe levels other than 100% (VIEW-03). By a lead decision of December 23, 2026, the corner rule of UX-06 moves with the triggers, because it only decides between them.
- **Kept in 1.0 and made exact:** IN-06, PERF-05, UX-07, UX-11, COLOR-02, META-05, META-06, META-07, META-09, FMT-06, SYS-01, SYS-04 and SYS-05. UX-07 is a lead decision of December 23, 2026: the chosen background preset survives a restart in 1.0.

Each implementation issue should reference these IDs and record the exact tests, platform coverage, screenshots/traces where useful, and remaining limitations. Preserve the [original input](original-feature-specification.txt) when requirements change; record amendments explicitly.

The broader [feature opportunity inventory](FEATURE-OPPORTUNITIES.md) and [platform performance strategy](PERFORMANCE-STRATEGY.md) are planning companions. Their proposals do not add requirement rows, change acceptance, or claim completed capabilities until promoted through the change-control process below.

## 1. Inputs and traversal

| ID | Requirement | Phase | Acceptance evidence |
| --- | --- | --- | --- |
| IN-01 | Unified action registry; keyboard, modifiers, mouse buttons, click variants, wheel and gestures | M2 basic; M3 complete; 1.1 mouse-button remapping, pinch and touch gestures | Every user-facing command is discoverable/remappable; equivalent input paths produce the same state transitions; unavailable OS inputs are explained. |
| IN-02 | Fullscreen, windowed canvas, grid and comparison contexts | M3; compare M4 | Same key resolves correctly in each scope; text fields and modals take precedence; no context leaks. |
| IN-03 | Wheel navigation/zoom/pan matrix and modifier overrides | M3 | Mouse detents and high-resolution trackpad deltas behave predictably; cursor-centered zoom and horizontal pan verified. |
| IN-04 | Fuzzy command palette with active bindings and remapping access | M2 | Keyboard-only discovery/execution/remap; disabled actions explain prerequisites; current binding remains in sync. |
| IN-05 | Two-step chords and spring-loaded holds | M3 | Timeout/cancel/conflict cases tested; hold restores state on release, focus loss, pointer cancel and image change. |
| IN-06 | Portable human-readable preferences, layouts and bindings | M1 schema; M3 UI | One versioned JSON survives Windows/Linux round trip; OS-specific entries, migrations, corrupt config, and safe reset tested. A test loads a settings file written on one system on the other. |
| NAV-01 | Strict depth-first folder traversal | M2 | Property tests and fixture trees prove preorder directory sequence and reverse equivalence; deterministic natural comparator documented. |
| NAV-02 | Forward-first/backward-last folder landing | M2 | Explicit folder jumps land at correct eligible endpoints, independent of current file sort. |
| NAV-03 | Stop, current-folder loop and auto-advance boundaries | M2 | All three modes tested forward/backward, one-file/empty folders and end-of-root; root wrapping is separate. |
| NAV-04 | Empty, excluded, unsupported and permission-denied folder bypass | M2; 1.1 showing skipped folders | No stall/infinite loop; cancellation works; diagnostics expose skipped locations without interrupting ordinary traversal. |
| NAV-05 | Clear temporary filters on successful directory crossing | M2 | Candidate search excludes temporary filter, commit clears it; failure preserves original state; persistent filters and tags survive. |
| NAV-06 | Folder order independent of file sorting | M2 name; M3 all sorts | Name, modified/capture date, size, dimensions and seeded shuffle leave folder order unchanged; ties/missing metadata stable. |
| NAV-07 | Cross-folder asynchronous lookahead | M3 | Trigger by final three eligible images; first target preview ready when workload permits; reversal/filter changes discard stale work. |
| NAV-08 | Traversal root, links, volume boundaries and filesystem changes | M2-M3 | No unexpected drive-wide scan; symlink/junction cycles bounded; rename/delete/atomic-save and remote disconnect handled. |

## 2. Rendering and performance

| ID | Requirement | Phase | Acceptance evidence |
| --- | --- | --- | --- |
| PERF-01 | Hardware-accelerated canvas; high-refresh pan/zoom/rotation | M0 proof; M2-M3 | D3D12/Vulkan qualified per platform with explicit fallbacks; frame/presentation distributions meet named hardware budgets. |
| PERF-02 | Fast native startup; <100 ms ambition | M0 baseline; 1.0 measured report; 1.x gate | First correctly displayed image timed from shell launch; cold/warm caches and preview/full detail reported separately; stretch goal not universal guarantee. |
| PERF-03 | RAW embedded-preview-first, optional sensor decode | M3 preview; E2 full | Extraction/read/decode timing separated; absent/low-resolution previews identified; full-decode swap preserves viewport and labels quality. |
| PERF-04 | Bidirectional decoded cache with RAM/VRAM limits | M2; tune M3 | Next/previous hits, pressure eviction and admission tested; includes worker/staging allocations and 4-up cases; no unrestricted full-res texture ring. |
| PERF-05 | Storage-aware I/O concurrency | M3 | SSD/HDD/SMB behavior checked by runbook steps on the hardware the user has, with simulated storage in automated tests; manual override; adaptive metrics and cancellation; no UI blocking or decoder thread oversubscription. |
| PERF-06 | Huge images, GPU loss, resource limits | M3-M6 | Large dimensions and allocation overflow rejected safely; tiled/scaled decode where supported (1.1: a photo that is too large for the free memory opens at a smaller size); device-loss and suspend recovery preserve state. |

## 3. Interface and windows

| ID | Requirement | Phase | Acceptance evidence |
| --- | --- | --- | --- |
| UX-01 | Frameless zero-chrome launch, optional image-sized window | M2; 1.1 image-sized window | Window can always be moved, resized and closed; decorated mode available; work-area bounds and fractional DPI tested. |
| UX-02 | Top HUD: filmstrip, filters, sort | M3; 1.1 filter controls in the photo view | Virtualized large-folder strip; active item visible; controls operate by keyboard; preview generation does not stall canvas. |
| UX-03 | Collapsible left HUD: live directory tree and favorites | M2.1 NEXT: core tree; M3: favorites | Expand/collapse, lazy cancellable child loading, active-folder indication and selection, keyboard navigation, remappable show/hide and pin/auto-hide; no eager recursive scan. Validate dark/light themes and narrow widths using ui-design-skills. Favorites follow in M3 without delaying the tree. |
| UX-04 | Right HUD: EXIF, histogram and ICC status | M3 metadata; 1.x histogram | Clear preview/source/color status; expensive calculations async; no metadata wait on initial display. |
| UX-05 | Bottom HUD: zoom, size, pixel coordinates, index, actions | M3; 1.1 pixel coordinates and the scanning state | Physical zoom accurate; orientation-aware coordinates; unknown count shows scanning; menu/exit routes remain available. |
| UX-06 | Four edge triggers with configurable delay and pinning | M3; 1.1 per-edge triggers, their delay and the corner rule (lead decision, December 23, 2026) | Dwell, corner arbitration, focus persistence, active-drag suppression and reduced-motion behavior pass usability tests. |
| UX-07 | Black/dark gray/middle gray/white/custom/ambient/checker backgrounds | M3 presets; 1.1 saved custom background; 1.x ambient | Single command cycles chosen presets; checker alpha correct; ambient bounded and optional; hex values persisted. In 1.0 the chosen preset survives a restart. |
| UX-08 | Single-instance reuse versus independent windows | M3 | Shell-open races, IPC startup, failed recipient recovery, per-window state and shared-config writes tested. |
| UX-09 | Always-on-top reference, 20-100% opacity and click-through | 1.x conditional per platform; 1.0 keeps the always-on-top reference as built | Actual capability detected; reliable recovery outside click-through canvas; unsupported controls disabled with reasons. |
| UX-10 | Controller plus clean second-monitor presentation | M5 | Controller UI never appears on output; output-specific color/scale; monitor unplug and focus changes recover. Explicit display choice, mirror/pinned-reference/comparison routing, clean fullscreen/windowed output, linked or independent viewports, backgrounds/overlays/cursor customization, named presets, per-slot persistence and always-reachable recovery; missing display identities never restore the only controls offscreen. Qualify mixed DPI/refresh, low memory, stale results, output close, suspend and GPU loss per SECOND-MONITOR-PLAN.md; Docker/browser multi-output remains conditional. |
| UX-11 | Modern minimal visual system and accessibility | M0 designs; M6 gate | Cohesive controls/icons/text, screen-reader names, keyboard routes, text scaling/contrast, five-workflow usability record. 1.0 is in English only; dates, times and sizes follow the system's locale. |
| UX-12 | Persist last folder/image independently for each window-opening-order slot | M2.1 | First/second/etc windows retain stable slots; close order does not change ownership. After complete app exit, reopen windows one by one and restore each slot's own folder/image. Retain unopened slots; save atomically during browsing and on close/exit; coordinate independent processes. Explicit file opens take precedence. Test sort changes, missing image/folder, inaccessible/empty sources and write interruption without cross-slot or theme/binding data loss. |

### Priority workspace additions (October 17, 2026)

| ID | Requirement | Phase | Acceptance evidence |
| --- | --- | --- | --- |
| UX-13 | View, copy, edit and paste a folder path above the tree | M3 priority | Full path selectable/copyable; Enter navigates a typed/pasted path, Escape cancels; validation preserves prior location on failure; tree/grid synchronize; Unicode, long, drive/UNC/Linux paths and stale/cancelled navigation tested without UI-thread scans. |
| UX-14 | Resize, move and freeze all primary UI panes | M3 priority | Tree, preview, grid, filmstrip and HUD regions resize and re-dock within the window; extensible to future metadata panes. Per-pane freeze and global lock preserve size/position while content stays usable; distinguish lock from pin/auto-hide. Keyboard controls, minimum sizes, reset, per-slot persistence, DPI and compact layouts tested. Detached floating windows are a separate extension. |
| UX-15 | Show grid and preview together | M3 priority | Grid-only, preview-only and combined horizontal/vertical split modes; selection updates preview while keeping grid visible; selection set, focus and opened image remain distinct. Explicit folder/unsupported-item preview states, correct scoped commands, fit/physical zoom on resize, bounded resources and stale-result rejection. Depends on UX-14. |
| UX-16 | File-manager-style grid with files, folders and multiselection | M3 priority; 1.1 "Show more" past 100,000 files in a folder | Folder tiles, supported-image thumbnails and generic other-file icons; folder activation navigates; unsupported files never execute automatically. Ctrl/Shift, ranges, keyboard select-all/clear, stable identity across sort/filter changes, selection count, parent navigation and path/tree synchronization. Large/empty/inaccessible mixed folders and external changes tested; image traversal remains image-only. 1.0 opens the first 100,000. |
| UX-17 | Advanced UI customization and settings | M3 priority; 1.1 live preview with revert | Searchable pane/layout/preset controls, freeze/pin/auto-hide, thumbnail size/density/labels, folders-first/hidden items, preview placement, toolbar actions, text scale, themes/backgrounds, reduced motion and shortcuts. Live preview with revert, section/full UI reset, validated portable import/export, global/per-window scopes and atomic migration preserving unknown fields; native keyboard/theme/compact design review. Depends on UX-14/15/16 and FS-02. |
| UX-18 | Theme-matched top toolbar and application-controlled title bar | M3 priority | Existing semantic tokens update live across surfaces, labels, icons, borders and interactive states; supplied branding preserved. All built-in variants checked for token/contrast coverage; native dark/light compact/wide and active/inactive checks. Window controls and drag/resize remain usable; OS-decoration limits recorded. |

## 4. Zoom, pan and resampling

| ID | Requirement | Phase | Acceptance evidence |
| --- | --- | --- | --- |
| VIEW-01 | Shrink-only, fit, fill, fit-width and fit-height modes | M2 | Orientation-corrected formula tests for landscape/portrait/small images and changing viewports. |
| VIEW-02 | Zoom and normalized pan lock across image changes | M4 | Different dimensions/aspect ratios and rotations use documented anchor/clamp behavior; no accumulated drift. |
| VIEW-03 | Hold loupe at 100/200/400% and configurable values | M2-M3 at 100%; 1.1 other levels | Cursor anchor stable; exact prior view restored on all release/cancel paths; click/double-click conflicts resolved. |
| VIEW-04 | 100% means one image pixel per physical display pixel | M0 proof; M2 | Checkerboard/pixel-grid verification at 100/125/150/175/200% OS scale and mixed-DPI transitions. |
| VIEW-05 | Lanczos3, bicubic, Mitchell and area downsampling | M3 default; M5 alternatives | CPU-reference comparisons, large minification anti-aliasing, transparency/fringe tests and performance measurements. |
| VIEW-06 | Optional post-resize sharpening | 1.x | Disabled by default in exact inspection; no metadata/source mutation; excessive halos prevented by bounded controls. |
| VIEW-07 | Nearest/bicubic/Lanczos upscaling hotkey | M3 nearest/bicubic; M5 Lanczos | Instant switch without re-decode; pixel-art nearest output exact; persistent selection matches settings. |

## 5. Advanced viewing and diagnostics

| ID | Requirement | Phase | Acceptance evidence |
| --- | --- | --- | --- |
| ADV-01 | 2-up/4-up synchronized comparison | M4 | Pan/zoom link modes, active candidate swaps and removal; memory budgets include every pane; removing pane never deletes file. |
| ADV-02 | Archives behave as virtual folders without disk extraction | E1 | ZIP/CBZ first then qualified families; deterministic traversal, entry cancellation, bounded decompression, no archive payload temp files. |
| ADV-03 | RGB/alpha channel isolation, invert and luminance grayscale | 1.x | Reference pixel outputs; color-domain labels; alpha/opaque-image behavior and view-only persistence tested. |
| ADV-04 | Highlight/shadow warnings with optional blinking | 1.x | Bit-depth-aware thresholds, any/all-channel policy, HDR-domain distinction, reduced-motion/non-blinking alternative. |
| ADV-05 | Full-image and visible-region RGBA/luminance histograms | 1.x whole; E2 region | Exact oracle counts for known fixtures; approximate mode labeled; crop/orientation/alpha and async freshness correct. |
| ADV-06 | GIF/WebP/APNG playback and TIFF page navigation | M5 | Correct frame durations/disposal/blending/loop policy, bounded cache; TIFF pages not assigned invented timing. |
| ADV-07 | Animation timeline, 0.1-4x speed, loop, forward/back step and extraction | E2 | Seeking/checkpoint replay correct; speed uses monotonic time; export color/orientation and overwrite rules tested. |
| ADV-08 | Animated AVIF/JXL variants | E2 conditional by decoder | Sequence fixtures prove actual decode/timing support; still-only support never advertised as animation support. |
| ADV-09 | Apple Live Photos and Android motion photos | E2 | Paired-asset and embedded-payload fixtures, missing partner behavior, user-triggered playback, audited video codec build. |
| ADV-10 | Continuous vertical strip | E1 | Virtualized image/layout working set; padding control, 10,000-item scrolling, tall-image and cancellation tests. |
| ADV-11 | Dual-page spreads, LTR/RTL and cover offset | E1 | Odd/even counts, cover toggles, direction changes and folder/archive boundaries preserve correct ordering. |
| ADV-12 | On-canvas hex/RGB/float/CMYK/HSL/Lab sampling | 1.x RGB/hex; E2 full | Source versus displayed sample explicit; profile/white point supplied; alpha and HDR out-of-range values not silently clipped. |
| ADV-13 | Thirds/golden-ratio/crosshair/custom pixel guides | 1.x | Viewport versus image anchoring defined; correct transforms at rotation/zoom; no alteration to copied original/source. |

## 6. Color and HDR

| ID | Requirement | Phase | Acceptance evidence |
| --- | --- | --- | --- |
| COLOR-01 | Current-monitor ICC awareness and transition handling | M0 proof; M4 | SDR reference patches on tested displays; spanning-window ownership, profile updates and dual-output behavior; fallback labeled. |
| COLOR-02 | Embedded sRGB/AdobeRGB/P3/ProPhoto and untagged fallback | M2 baseline; 1.x full | CPU color oracle and invalid-profile fixtures; no double compositor transform. Baseline, in 1.0: embedded profiles are converted to 8-bit sRGB, an untagged photo counts as sRGB, and colors outside sRGB are shown within it. Full: wider colors are kept, with no mandatory 8-bit intermediate. |
| COLOR-03 | Proof in sRGB command | 1.x | Explicit gamut/proof semantics and rendering intent; reversible view transform; does not falsely imply print soft-proofing. |
| COLOR-04 | Integer/float input precision and native HDR output | M0 capability proof; E3 | Source precision preserved, actual negotiated surface format documented; calibrated output measurements; SDR fallback and UI white correct. |
| COLOR-05 | ISO 21496-1 gain maps and Ultra HDR JPEG | E3 | Independently labeled variants and conformance fixtures; gain/headroom sweeps and SDR base-layer fallback. |
| COLOR-06 | Apple Adaptive HDR HEIC | E3 conditional | Actual exported-file variants decoded and compared on qualified displays; not inferred from ordinary HEIC support. |
| COLOR-07 | EXR/Radiance SDR exposure/highlight compression preview | E3 | Float/negative/nonfinite sample policy, reversible tone map, channel selection limitations and numeric tests. |

## 7. Metadata, culling and handoff

| ID | Requirement | Phase | Acceptance evidence |
| --- | --- | --- | --- |
| META-01 | Categorized EXIF/IPTC/XMP inspection | M3 basic; M4 full | Lazy bounded parsing, orientation/profile distinction, raw tag access, malformed/large metadata handling. |
| META-02 | Stable Diffusion/ComfyUI/other AI metadata and prompt/workflow copy | E2 | Versioned PNG tEXt/iTXt and WebP fixtures; size/nesting limits; schema fallback; payload never executed. |
| META-03 | GPS map-provider handoff | M4 | Valid coordinates and explicit browser invocation; malformed/missing GPS handled; no automatic external request. |
| META-04 | Non-exclusive file access and hot reload | M3 | External overwrite/rename/delete during viewing on Windows/Linux; validated replacement swap; local reaction target measured. |
| META-05 | 1-5 stars, pick/reject and color labels via `.xmp` sidecars | M4 | Per-property Lightroom/Capture One/darktable fixture matrix, sidecar naming collisions, preserved unknown XML, save conflicts and errors. Default keys: 1 to 5 set stars, 0 clears them, P picks, X rejects, U removes the mark, 6 to 9 set color labels; actual size moves from 1 to Ctrl+1; all can be changed in Settings. The fixtures are made up from the published formats, plus a few real files from the user before release; real files never enter the repository. |
| META-06 | Temporary tagging and tagged-only filter | M4 | Space/Insert remappable, cross-directory tags stable, temporary filter reset follows NAV-05, selection distinct from ratings. 1.0 has a session tag and a filter by tag, pick, reject or rating. |
| META-07 | Tagged batch copy/move/delete/path copy | M3 explicit deletion subset via FS-01; remainder M4; 1.1 Overwrite and renaming a RAW and JPEG pair together | Stable target snapshot, paired-file policy, collisions, cross-volume verify, trash fallback confirmation, cancellation/partial-failure recovery. Delete, copy, move and copy path act on the filtered set, with a count and the existing confirmation. In 1.0 a name collision offers Skip and Keep both, and files are renamed one at a time; copy, move and delete still handle pairs. |
| META-08 | Lossless JPEG rotation/flips | 1.x | Separate from view rotation; EXIF and perfect MCU cases, edge dimensions, orientation normalization, metadata preservation and recovery tested. |
| META-09 | Bitmap/file-object/path/Base64 clipboard choices | M4 bitmap/file/path; 1.x Base64 | Native Windows and Linux transfer formats; encoded/rendered color semantics documented; resource limits/cancellation tested. Default keys: Ctrl+C copies the file, Ctrl+Shift+C its path. Pasting a cut set older than the current folder visit asks first and names the files and both folders. |
| META-10 | Nine external-tool slots, single/tagged arguments | 1.x, planned for 1.1 | Argument arrays, Unicode/spaces/metacharacters, missing tools, working directory and command-length limits; no shell interpolation. |

### Priority file and folder deletion (October 17, 2026)

| ID | Requirement | Phase | Acceptance evidence |
| --- | --- | --- | --- |
| FS-01 | Delete selected files/folders from the grid and folders from the tree | M3 priority | Depends on UX-16. Shared asynchronous Trash/Recycle Bin service with explicit target/contents confirmation, identity/revision revalidation, ancestor/descendant deduplication, link-safe targeting, root protection and paired-file policy. No silent permanent-delete fallback. Test disposable fixtures for read-only/locked/missing/replaced targets, unavailable trash, cancellation, disconnect and partial success; reconcile navigation, preview, caches and sessions across windows. Viewing never writes sources. |
| FS-02 | Shortcuts to delete current file and current folder | M3 priority | Depends on FS-01. Separate discoverable/remappable selection, current-opened-file and current-browsing-folder commands; target snapshot shown before mutation. Proposed Delete, Ctrl+Delete and Ctrl+Shift+Delete bindings checked for conflicts and focus scope. Text/modals take precedence; tree selection cannot silently change current-folder target; held-key repeats cannot cause a deletion cascade. |

## 8. Complete requested extension inventory

Each row is a target inventory, not a support claim. The package's generated capability page must show shipped decoder version and proven subfeatures. Native libraries are bundled or locally linked; no paid OS codec dependency is assumed.

| ID | Extensions / assets | Target phase | Qualification required |
| --- | --- | --- | --- |
| FMT-01 | `.jpg`, `.jpeg`, `.png` | M2 | Grayscale/RGB/CMYK where relevant, EXIF orientation, ICC, transparency, bit depth and malformed fixtures. |
| FMT-02 | `.bmp`, `.tga`, `.tif`, `.tiff`, `.gif` | M3-M5 | Raster variants, TIFF multiple pages/high precision, GIF animation/disposal; publish unsupported compression/variants. |
| FMT-03 | `.webp`, `.apng` | M3-M5 | Still and animated capability tracked separately, including alpha and timing. |
| FMT-04 | `.avif`, `.jxl`, `.qoi` | 1.x stills; E2 sequences | Bit depth/alpha/ICC/orientation validated; AVIF/JXL animation conditional on adapter support. |
| FMT-05 | `.heic`, `.heif` | 1.x conditional SDR; E3 HDR | Codec/backend/license qualification, auxiliary images and transforms; gain maps not assumed. |
| FMT-06 | `.dng`, `.cr2`, `.cr3`, `.nef`, `.nrw`, `.arw`, `.sr2`, `.raf`, `.orf`, `.rw2`, `.pef`, `.iiq` | M3 previews; E2 full | Previews: made-up files for each extension, and a few real ones from the user before release that never enter the repository; the capability page names the camera models tested with real files and says that others may work. Full decoding (E2): camera model/variant fixture matrix. Both: preview dimensions and profile, missing-preview fallback. Extension alone insufficient. |
| FMT-07 | `.exr`, `.hdr`, Ultra HDR `.jpg`, gain-map `.heic`, 16/32-bit `.tiff` | 16/32-bit TIFF 1.x; others E3 | Numeric precision and SDR rendering separate from HDR output; EXR deep/multipart/channel limitations explicit. |
| FMT-08 | `.svg`, `.svgz` | E3 | Bounded rasterization, text/font policy, no scripts/remote resource fetching, compressed-input limits. |
| FMT-09 | `.psd`, `.psb`, `.kra`, `.clip` | E3; CLIP conditional | Flattened/merged-preview extraction; absent composite is reported; no full editor/layer rendering promise. |
| FMT-10 | `.dds`, `.ktx2` | E3 | Compression/transcode, mip levels, array/cube/volume slices qualified individually. |
| FMT-11 | `.ico`, `.icns` | ICO M5 (in 1.0); ICNS E3 | Multiple resolutions and embedded codec variants, selection of displayed size. |
| FMT-12 | `.zip`, `.cbz`, `.rar`, `.cbr`, `.7z`, `.tar` | E1 | Encryption/solid archives/seek behavior and limits; no extraction to disk; archive revision invalidates cached entries. |
| FMT-13 | Apple Live Photos, Android motion photos; “Motion JPEG” wording in input | E2 | Distinguish paired media, embedded MP4/video and actual MJPEG streams; publish exactly which assets/codecs work. |

## 9. Cross-cutting gates

| ID | Requirement | Phase | Acceptance evidence |
| --- | --- | --- | --- |
| SYS-01 | Offline, no telemetry/cloud/catalog | M1-M6 | Clean install opens files without network; no background outbound requests; delete cache and rebuild without losing user metadata. Background requests are checked by a runbook step beside the automated test that the interface cannot load from the network. |
| SYS-02 | Robust resource and parser boundaries | M1-M6 | Bounded IPC/allocations, worker crash/deadline recovery, fuzz corpus, sandbox enforcement capability documented. |
| SYS-03 | Portable configuration without destructive migration | M1-M6 | Atomic save, schema migration/future schema fallback, last-good backup, multi-instance conflicts and safe-mode recovery. |
| SYS-04 | Windows/Linux packaging and contributor build | M1 skeleton; M6 release | Fresh-machine install/open/upgrade/uninstall, desktop associations, local codecs, documented reproducible build inputs and notices. In 1.0 an upgrade keeps settings; the Linux package is tested in CI, and on a desktop only if the user has one. 1.0 is not code-signed: checksums are published, and the install page explains the Windows warning. |
| SYS-05 | Regression and performance evidence | M0-M6 | Exact benchmark hardware/workloads, p50/p95/p99 results, CI coverage, 30-minute memory soak, physical display validation. Physical checks have runbooks for all hardware; a step for hardware the user does not have is recorded as "not runnable". |
| SYS-06 | Source-file and metadata safety | M3 deletion gate; M4-M6 remaining mutations | No implicit writes while viewing; every mutation has explicit targets, conflict handling and honest recovery limits. |

## Change-control rule

A feature may move between milestones only with an updated row, a reason, and its dependencies. A conditional feature may remain unsupported; the documentation must say so. A requirement becomes verified only when evidence exists on the declared platform/format combinations. UX-03 was moved earlier and UX-12 added by explicit user approval on October 17, 2026; both remain planned pending implementation and evidence.
