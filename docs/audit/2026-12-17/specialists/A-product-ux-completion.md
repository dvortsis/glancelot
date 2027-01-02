# Specialist A: product, UX and completion

Audit GLANCELOT-AUDIT-2026-12-17. Specialist A, product, UX and completion. Read-only.

## 0. Baseline, mode, scope

- **Baseline:** `main` at `15a8fe8`. Read from the read-only clone named in `BASELINE.md`. In-flight branches were read with `git show origin/<branch>:<path>` and `git diff`.
- **Execution mode:** in-development, unfinished build, in Phase 3 of `docs/handoff/LEAD-PLAN-2026-10-22.md`. No release has been made.
- **Assigned IDs:** 01, 02, 03, 11, 12, 13, 14, 15, 16, 17, 43, 50, 51, 56, 58.
- **Inspected:**
  - `docs/REQUIREMENTS.md` (all 96 rows);
  - `docs/WORK-QUEUE.yaml` (99 rows);
  - LEAD-PLAN §2–§10;
  - `docs/handoff/PHASE3-CYCLE1-2026-11-12.md`;
  - `docs/BUILD-PLAN.md` §1 and §13;
  - `docs/SUPPORTED-CAPABILITIES.md`;
  - `docs/FEATURE-OPPORTUNITIES.md` (F001–F080, §14);
  - `docs/verification/AUDIT-UX-6cc87ee.md`, `ACCEPTANCE.md` and `UI-SETTINGS-01.md`;
  - `docs/contracts/DECODE-TIER.md`.
- **Code read:**
  - `ui/Theme.qml`, `DeleteFlow.qml`, `TransferHud.qml`, `PhotoGrid.qml`, `Main.qml` (targeted), `SettingsDialog.qml` (targeted) and `ShortcutCheatSheet.qml`;
  - `src/app/command_registry.cpp` and `src/app/copy_move_service.cpp` (paste, verify and move);
  - `src/render/image_canvas.cpp`, `src/render/image.frag` and `src/worker/main.cpp`;
  - `src/core/navigation.cpp` (comparator).
- **In-flight PRs read:**
  - PR 7 and PR 12 (anchor handler);
  - PRs 13, 14 and 16 (B1-REVIEW on `claude/review-b1`, plus `ui/TransferFlow.qml` and the `Main.qml` paste path on `claude/b1-asset-ui`);
  - A1-REVIEW-R3 on `claude/review-a1`;
  - PR 24 (`ui/GpsMapActions.qml`);
  - PR 27 (`ui/WorkspaceRestore.qml` and its registry block);
  - PRs 25, 26 and 28 (diff stats only).
- **Exclusions and limits:**
  - No build, run or screenshot. All UX statements come from code and the repository's own captures and reviews.
  - The physical a11y checks (NVDA/Orca, contrast on screen), pixel-quality viewing and timing are **E5**, unavailable here.
  - PR 25 (E6) and PR 26 (E1) were not reviewed line by line. They belong to C, and partly to D.
- **Commands:** only `git -C <clone> show/diff/grep/log`, `grep`/`sed`/`awk` over the clone, and one `gh pr list --json`. No test was executed.
- **Evidence labels:**
  - **E2:** my own reads of the code.
  - **E3:** claims taken from B1-REVIEW, A1-REVIEW-R3 and AUDIT-UX.
  - **E4:** competitive notes.

## 1. Summary

**The product.** Glancelot is a credible, carefully engineered viewer and file-manager. The approved M2.1 milestone and the M3 workspace priorities are delivered with automated evidence: UX-13..16, UX-18 and FS-02 are verified on Windows and the Docker offscreen build. UX-17 and FS-01 are partial: the hidden-items toggle waits on A7, and the paired-file policy waits on B1. The delete flow, the overwrite safety and the confirmation design (B1) are above the industry norm.

**What stands between the project and a "final version":**

1. **Nobody has said what "final" means.**
   - REQUIREMENTS calls M0–M6 "the proposed v1".
   - BUILD-PLAN §1 sets a narrower first-stable boundary (viewer plus culling).
   - LEAD-PLAN schedules about 19 packets or packet parts that implement only F-proposals, which have no requirement rows. They come to about 50 of roughly 151 remaining points.
   - Choosing a scope is the biggest single lever on time to release (§5).
2. **The v1 critical path runs through work that was lost.**
   - D1 carries the three UX-audit "major" defects that are still on `main` (A-10).
   - D2, B8, E5 and B1 round 2 have to be redone.
3. **Some requirement rows have no plan at all.**
   - VIEW-05 (high-quality downsampling, M3) has no packet. The canvas minifies full-resolution images with one bilinear tap and no mipmaps (A-03). For a culling viewer that is a visible quality gap, since judging sharpness at fit is the core task.
   - Ten M5 rows also have no packet (A-04).
4. **Data-safety UX defects that the reviews missed:**
   - copy and move failures are invisible on `main`, and PR 16 still reports "moved, but the source was kept" as a clean success (A-01);
   - the cut/copy/paste model is inconsistent with the OS and with itself, so Ctrl+V can move an invisible, stale cut set without asking (A-02).

**Requirement status counts** (96 rows; rubric in §3):

| Status | Count |
| --- | --- |
| Verified (automated) | 25 |
| Implemented, unverified | 8 |
| Partial | 28 |
| In-flight PR | 1 |
| Planned packet | 9 |
| Not planned (an M0–M6 row with no packet) | 9 |
| Deferred to E1–E3 | 16 |

No row is verified on physical hardware or native Linux.

## 2. Per-area coverage

| ID | Applicability | Implementation maturity | Disposition | Evidence | Findings |
| --- | --- | --- | --- | --- | --- |
| 01 Product requirements | Applicable | Requirements approved, 96 rows; acceptance criteria exist; three overlapping v1 definitions | Reviewed, findings recorded | REQUIREMENTS.md:3–5,166; BUILD-PLAN §1, §13; LEAD-PLAN §1, §6 | A-07, A-08 |
| 02 Feature necessity, scope | Applicable | About 19 F-only packets or packet parts in the plan; F-proposals already shipped without rows (TABS-01, DETAILS-VIEW-01, I18N-01 carry `requirements: []`) | Reviewed, findings recorded | WORK-QUEUE.yaml:999–1102; FEATURE-OPPORTUNITIES §14; LEAD-PLAN §6 | A-07, §5 |
| 03 Competitive analysis | Applicable (desktop viewer and culler) | n/a | Partially reviewed (E4, no external fetch) | §6 | Informs §5 |
| 11 Human-centric UX | Applicable | Mature design system; several open UX-audit majors | Reviewed, findings recorded | AUDIT-UX-6cc87ee.md; Theme.qml; DeleteFlow.qml; TransferFlow.qml (PR 16) | A-01, A-02, A-03, A-10 |
| 12 Accessibility | Applicable (UX-11, M6 gate) | Names in tests, high-contrast palette, reduced-motion tokens; no AT trial | Partially reviewed (static only; AT and physical contrast E5) | Theme.qml:10–64; SUPPORTED-CAPABILITIES:154; E6 cycle row | A-12 |
| 13 Interoperability, consistency | Applicable | EN-06/EN-07 fixed double routing; clipboard semantics conflict | Reviewed, findings recorded | command_registry.cpp:25–27,65–67; copy_move_service.cpp:695–712; ShortcutCheatSheet.qml:77 | A-02, A-09 |
| 14 Business logic | Applicable (traversal, grouping, collisions, anchors) | Navigation oracle tested; asset grouping reviewed; anchor bug open | Reviewed, findings recorded (relies on B1/A1 reviews, E3) | ACCEPTANCE.md; B1-REVIEW I-1..I-3; A1-REVIEW-R3 | A-09; B1 I-3 confirmed as owned by B1 |
| 15 Automation, defaults | Applicable (paste-through, resume, auto-advance, slideshow) | Safe defaults: file-only scope per operation, restore never automatic | Reviewed, findings recorded | B1-REVIEW decision (a); WorkspaceRestore.qml (PR 27) | A-02 (paste-through with a stale cut) |
| 16 User control, error prevention | Applicable, high risk | Delete is strong; transfer feedback is weak; no undo (B2 planned) | Reviewed, findings recorded | DeleteFlow.qml:8–9; copy_move_service.cpp:1011–1043; TransferFlow.qml:139–147 (PR 16) | A-01, A-02 |
| 17 i18n, localization | Applicable (F054 exists; no requirement row) | Pseudo-locale and RTL only; some hard-coded formats | Reviewed, findings recorded | PhotoGrid.qml:82,919; TransferHud.qml:59–61; navigation.cpp:21–23 | A-11 |
| 43 Requirements traceability | Applicable | Queue `requirements:` sparse; no milestone exit records | Reviewed, findings recorded | §3; `ls docs/verification` (no MILESTONE-M*) | A-05, A-06 |
| 50 Feature utilization | Applicable, design level only; production use unverified (no release) | n/a | Partially reviewed (intended value only) | §5 | A-07 |
| 51 Completeness, gaps | Applicable | 25 of 96 verified; 9 v1 rows unplanned | Reviewed, findings recorded | §3 | A-03, A-04, A-10, A-13 |
| 56 Requirement-to-implementation | Applicable | Several `done` rows with unmet acceptance clauses | Reviewed, findings recorded | UI-SETTINGS-01 row :207–223; GRID-BADGES-01; REFERENCE-WINDOW-01 versus UX-09 | A-06 |
| 58 Roadmap optimization | Applicable | Plan exists; scope undefined; lost work | Reviewed, findings recorded | §5 | A-08, §5 |

## 3. Requirements traceability (43, 51, 56)

**Rubric:**

- **V, verified (automated):** the acceptance needs no physical hardware, and a `done` queue row has integrated gate evidence on Windows and the Docker build.
- **IU, implemented, unverified:** built, but the acceptance needs physical, native-Linux or usability evidence that doesn't exist, or the queue row is still `integration`.
- **P, partial:** some acceptance clauses are delivered and others are open; the remainder is named.
- **IF, in-flight PR:** the only delivery path is an open PR.
- **PP, planned packet:** a named LEAD-PLAN packet, not started, or **lost** (work never pushed).
- **NP, not planned:** an M0–M6 row with no queue row and no packet.
- **D, deferred:** the row's phase is E1–E3.

**Where the mapping comes from.** The queue's `requirements:` field is sparse: FMT-01, COLOR-02, PERF-02, PERF-06, VIEW-05..07 and SYS-01 appear in no row. So I mapped through LEAD-PLAN §6 F-numbers and the packet text as well.

### 3.1 Inputs and traversal (14 rows): V 8, IU 1, P 5

| ID | Status | Evidence and remainder |
| --- | --- | --- |
| IN-01 | P | INPUT-02, SHORTCUT-RECORDER-01, SHORTCUTS-HELP-01 done. IME and keyboard-layout tests and the OS-reserved explanation were carved out to E5 (STACK-CONFIRM lead_decisions). E5 was lost. |
| IN-02 | P | INPUT-02, GRID-01. The compare scope (M4) waits for C3. |
| IN-03 | IU | INPUT-02. High-resolution trackpad deltas are physically unverified (SUPPORTED-CAPABILITIES:154). |
| IN-04 | V | SHORTCUTS-HELP-01 (Ctrl+Shift+P palette, remap). |
| IN-05 | V | INPUT-02, SHORTCUT-RECORDER-01. |
| IN-06 | P | UI-SETTINGS-01 and SAFE-MODE-01, with import/export (UI-SETTINGS-01.md:27–51). The Windows/Linux round trip is proven only through Docker. The F051 conflict view and import/export UI are in E5 (lost). |
| NAV-01..04 | V | NAV-CORE, FOLDER-JUMP-01, ACCEPTANCE.md (40-directory preorder oracle). |
| NAV-05 | V | FILTER-01, TYPE-CHIPS-01. |
| NAV-06 | P | Name, modified, size and shuffle are done. Capture-date and dimension sorts are **not delivered** (SUPPORTED-CAPABILITIES:57). They are A2 (PP, waits for A1, PR 7). |
| NAV-07 | V | CACHE-01 (cross-folder lookahead). |
| NAV-08 | P | FS-WATCH-01, NAV-CORE. Remote disconnect is still open: the UNC startup stall (AUDIT-UX #17) is E4 (PP). |

### 3.2 Rendering and performance (6 rows): V 1, IU 2, P 2, NP 1

| ID | Status | Evidence and remainder |
| --- | --- | --- |
| PERF-01 | IU | CANVAS-UI is `integration`. Physical runbook pending. D3 (PP), F5 (PP). |
| PERF-02 | NP | No queue row or packet names it. D1 measures launch, but the M6 "<100 ms ambition" gate has no owner. |
| PERF-03 | V (M3) | FORMAT-02 (embedded RAW preview). The E2 full decode is deferred. |
| PERF-04 | IU | CACHE-01 done. DECODE-01 is `integration`. E1 (PR 26, IF) unifies the budgets. |
| PERF-05 | P | IO-01, PERF-MEASURE-01. The SSD/HDD/SMB fixtures are not physical (SUPPORTED-CAPABILITIES:155). |
| PERF-06 | P | Over 256 MiB is refused, honestly. The scaled fallback is D1 (lost), device loss is D3 (PP). I read "tiled/scaled decode where supported" as met by D1's scaled fallback, so D5 tiling counts as F-only (A-07). |

### 3.3 Interface and windows (18 rows): V 9, IU 3, P 6

| ID | Status | Evidence and remainder |
| --- | --- | --- |
| UX-01 | IU | TOPBAR-THEME-01. CANVAS-UI is `integration`. Fractional DPI is physical-only. |
| UX-02 | V | GRID-01, BROWSE-01, SORT-01, FILTER-01. |
| UX-03 | V | TREE-01, FAVORITES-01 (approved M2.1 priority). |
| UX-04 | P | EXIF/IPTC/XMP done (META-HUD-01). ICC/colour status is D2 (lost). The histogram is D6 (PP). |
| UX-05 | V | META-HUD-01. |
| UX-06 | IU | PANES-01, UI-SETTINGS-01. The acceptance needs "pass usability tests", and no usability record exists. That is F7 (PP). |
| UX-07 | P | Presets and checker done. The M5 ambient background is **NP**. |
| UX-08 | P | WINDOW-SLOTS-01 done. Single-instance reuse and IPC are B8/F068 (lost, never pushed). |
| UX-09 | P | Reference window only (REFERENCE-WINDOW-01, `done`). There is no always-on-top, no 20–100% opacity and no click-through: a grep of `src` `app` `ui` for `WindowStaysOnTopHint`, `WindowTransparentForInput` or `setOpacity` finds nothing. The capability check is assigned to D2 (lost). Opacity and click-through are **NP**. |
| UX-10 | IU | MONITOR-OUTPUT-01 and MONITOR-CUSTOM-01 done. MONITOR-VERIFY-01 is `ready` (user-run). |
| UX-11 | P | A11Y-AUDIT-01 and CONTRAST-TARGETS-01 done. E6 part 1 is PR 25 (IF). NVDA/Orca and the five-workflow record are F7 and E6 Phase 4 (PP). |
| UX-12 | V | WINDOW-RESUME-01, WINDOW-SLOTS-01, STARTUP-WINDOW-01 (approved M2.1). |
| UX-13 | V | PATH-BAR-01, PATH-COMPLETE-01 (approved priority). |
| UX-14 | V | PANES-01, LAYOUT-PRESETS-01 (approved priority). |
| UX-15 | V | GRID-PREVIEW-01 (approved priority). |
| UX-16 | V | FILE-GRID-01, GRID-SEARCH-01, GRID-DENSITY-01 (approved priority). A1 (PR 7) improves folders over 10k. |
| UX-17 | P | UI-SETTINGS-01 is `done`, but "hidden items" visibility is **not implemented**: nothing in `ui/SettingsDialog.qml` or `src` handles it. A7 (PP) owns it (A-06). |
| UX-18 | V | TOPBAR-THEME-01 (approved priority). |

### 3.4 Zoom, pan, resampling (7 rows): V 3, IU 1, P 1, NP 2

| ID | Status | Evidence and remainder |
| --- | --- | --- |
| VIEW-01 | V | `tests/canvas_tests.cpp`. The acceptance is the formula tests. |
| VIEW-02 | V | Delivered early (M4) by VIEW-POLISH-01, F037 zoom lock. |
| VIEW-03 | V | VIEW-POLISH-01 (hold loupe and presets). |
| VIEW-04 | IU | Formula tested. Physical checkerboard pending (MONITOR-VERIFY-01). |
| VIEW-05 | **NP** | M3 default. No packet or contract mentions Lanczos, Mitchell or area filtering. The canvas uses one bilinear tap with no mipmaps (A-03). |
| VIEW-06 | NP | M5 sharpening; no packet. |
| VIEW-07 | P | Nearest is only a Settings checkbox (`SettingsDialog.qml:396`). There is no hotkey command in `command_registry.cpp`, no bicubic, and no packet. |

### 3.5 Advanced viewing (13 rows): P 1, PP 5, NP 1, D 6

| ID | Status | Evidence and remainder |
| --- | --- | --- |
| ADV-01 | PP | C3 (XL). Needs E1. |
| ADV-02 | D | E1. F039 slice B is GO (EN-09). |
| ADV-03 | NP | M5 channel isolation. D6's scope (F038) names sampling, guides, clipping and histogram, not channels. |
| ADV-04, ADV-05 (whole), ADV-12 (RGB/hex), ADV-13 | PP | D6 (L), M5. |
| ADV-06 | P | GIF playback tested (ANIM-01). WebP and APNG animation are unverified. Decoding runs on the GUI thread with no byte cap; the fix is in D1 (lost). |
| ADV-07..ADV-11 | D | E1/E2. ADV-07 speed, loop and step are already shipped early in ANIM-01. |

### 3.6 Colour (7 rows): P 2, NP 1, D 4

| ID | Status | Evidence and remainder |
| --- | --- | --- |
| COLOR-01 | P | The second-display output LUT exists. The main canvas is SDR without the monitor ICC (SUPPORTED-CAPABILITIES:62). D4 (PP). |
| COLOR-02 | P | M2 baseline implemented: embedded ICC to sRGB in the worker (`worker/main.cpp`), and an acceptance test with a tagged sRGB PNG. No queue row; the M4 "CPU oracle, no 8-bit intermediate" is not planned. Pixels are 8-bit sRGB throughout. |
| COLOR-03 | NP | M5 proof in sRGB; no packet. |
| COLOR-04..07 | D | E3 (COLOR-04 had an M0 proof only). |

### 3.7 Metadata, culling, file operations (12 rows): V 2, P 4, IF 1, PP 4, D 1

| ID | Status | Evidence and remainder |
| --- | --- | --- |
| META-01 | P | M3 basic done (META-HUD-01). The M4 full and raw-tag work, and F041 search, are in E5c (lost). |
| META-02 | D | E2. D8 schedules F045 inside M5, which is ahead of phase. |
| META-03 | IF | PR 24 (F3), draft, green, not reviewed. |
| META-04 | V | FS-WATCH-01 (DECODE-01 `integration` for the decode side). |
| META-05 | PP | C1 (XL) and C2 (L). GRID-BADGES-01 cites META-05, but rating badges are not delivered (A-06). |
| META-06 | PP | C2 (ephemeral marks). |
| META-07 | P | Delete (DELETE-01), copy/move (COPY-MOVE-01) and atomic Overwrite (COPY-SAFETY-01) are done. The paired-file policy is B1 (PRs 13/14/16, IF; round 2 lost). Tagged batches need META-06. The journal is B2 (PP). |
| META-08 | PP | D7 (M5). Needs a DEP decision and B2. |
| META-09 | P | CLIPBOARD-OPS-01 delivers bitmap, file and path. The M5 Base64 part has no explicit packet (E5c F067 leftovers, lost). |
| META-10 | PP (lost) | B8/F066. The queue says `implementing`, but no branch exists. |
| FS-01 | P | DELETE-01 done. The paired-file clause of the acceptance waits for B1 (IF). |
| FS-02 | V | DELETE-KEYS-01. The auto-repeat guard is in `DeleteFlow.qml:8–9`. |

### 3.8 Formats (13 rows): V 1, P 3, NP 4, D 5

| ID | Status | Evidence and remainder |
| --- | --- | --- |
| FMT-01 | V | ACCEPTANCE.md (orientation, ICC, truncation). No queue row cites it. CMYK JPEG is not evidenced. |
| FMT-02 | P | BMP, GIF and multipage TIFF are tested. TGA has no decode test. High-precision TIFF is M5 and needs a non-8-bit path (NP). |
| FMT-03 | P | WebP has no decode test, and APNG animation is unverified (SUPPORTED-CAPABILITIES:35–36). BUILD-PLAN §1 puts both in v1. |
| FMT-04 | NP | AVIF, JXL and QOI stills (M5). DEP-DECISIONS lists optional libavif/libjxl, but there is no packet. |
| FMT-05 | NP | HEIF, M5 conditional. No feasibility document and no packet. |
| FMT-06 | P | Preview-only, on synthetic fixtures. The per-camera matrix is open. |
| FMT-07 | NP (TIFF M5) / D | 16/32-bit TIFF; the rest is E3. |
| FMT-08..10, 12, 13 | D | E1–E3. |
| FMT-11 | NP (ICO M5) / D (ICNS) | The decoder accepts ICO, but `.ico` is not on the navigation allowlist (SUPPORTED-CAPABILITIES:40). |

### 3.9 Cross-cutting (6 rows): V 1, IU 1, P 4

| ID | Status | Evidence and remainder |
| --- | --- | --- |
| SYS-01 | IU | Offline by design. No test asserts "no outbound requests". F3 opens the browser only when the user asks. D owns the verification. |
| SYS-02 | P | Bounded worker and IPC. AUDIT-UX ran a 555-input ad hoc fuzz. The fuzz corpus is F4 (PP). |
| SYS-03 | V | SAFE-MODE-01, UI-SETTINGS-01. |
| SYS-04 | P | Portable ZIP and Docker exist. REL-01 is PR 28 (IF, viewer job red). The installer is F6 (PP). Associations are B8/F068 (lost). |
| SYS-05 | P | Per-gate CI evidence exists. The 30-minute soak is F4 (PP) and physical validation is F5 (PP). |
| SYS-06 | P | The M3 deletion gate is V. M4–M6 mutations need B2 (PP): the journal and honest recovery limits. |

**Totals:**

| Status | Count |
| --- | --- |
| V | 25 |
| IU | 8 |
| P | 28 |
| IF | 1 |
| PP | 9 |
| NP | 9 |
| D | 16 |
| **Total** | **96** |

Several P rows also have an IF component: META-07 and FS-01 (B1), UX-11 (PR 25), SYS-04 (PR 28) and PERF-04 (PR 26).

### 3.10 Contradictions between the documents and the code (detail in A-06)

1. **The queue has no A1 or B1 row**, although A2 `depends: [A1]` and B2 `depends: [B1]`. These are the two largest open PR sets. B1-REVIEW L-1 says the same.
2. **D1, D2, B8 and E5 read `implementing`**, but none of them ever pushed a branch (BASELINE "Work lost"). They are lost planned packets, not in-flight.
3. **UI-SETTINGS-01 is `done`, but its acceptance (WORK-QUEUE.yaml:220) includes "hidden-file visibility".** That is not implemented. LEAD-PLAN A7 acknowledges it as "the UI-SETTINGS-01 discrepancy".
4. **GRID-BADGES-01 maps META-05**, but SUPPORTED-CAPABILITIES:76 says rating badges are not delivered.
5. **REFERENCE-WINDOW-01 (`done`) maps UX-09**, but opacity, click-through and always-on-top are absent.
6. **`docs/SUPPORTED-CAPABILITIES.md` was last checked at `f325ef6` (October 22).**
   - It still says "Known issue, COPY-SAFETY-01 (open, `ready`) … until it lands, Overwrite is unsafe" (lines 99–103), although COPY-SAFETY-01 is `done` at `dab3c74`.
   - It lists the stack corrections as outstanding (lines 64–82), although they are `done` at `7c0da34`.
   - It says paste has no Overwrite UI, which is still true.
7. **REQUIREMENTS.md:166 says UX-03 and UX-12 "remain planned pending implementation and evidence"**, although both are `done`.
8. **DETAILS-VIEW-01, I18N-01 and TABS-01 have `requirements: []`.** They are F-proposals that shipped without promotion through the REQUIREMENTS change-control rule (A-07).
9. **No `docs/verification/MILESTONE-M<n>.md` exists**, although LEAD-PLAN §10 requires one per phase and BUILD-PLAN §13 requires a "recorded go/no-go" per milestone (A-05).

## 4. Findings

### A-01: Copy and move failures are invisible on `main`, and PR 16 reports "the source was kept" as a clean success

- **Primary audit ID / related IDs:** 16; related 11, 13, 56 (META-07, SYS-06).
- **Type / severity / confidence / evidence class:** Defect / P2 / high / E2.
- **Affected requirements, components, platforms, maturity:**
  - META-07 and SYS-06 ("honest recovery limits").
  - `CopyMoveService`, `ui/TransferHud.qml` (`main`), `ui/TransferFlow.qml` (PR 16).
  - All platforms. Shipped on `main`; PR 16 is in-flight.
- **Observed condition:**
  - **On `main`:** nothing outside the tests consumes `CopyMoveService::itemFinished` or `batchFinished`. A grep of `src` `app` `ui` for these names, excluding `emit`, matches only `tests/*`.
    - A paste whose items fail disappears with the HUD: verification failed, destination not replaceable, or "Source and destination are the same file" (`copy_move_service.cpp:990–1031`).
    - The user gets no message.
  - **On PR 16:** `TransferFlow.onItemFinished` (lines 139–142 on `claude/b1-asset-ui`) adds `success == false` items to `failures` and opens a results dialog. That fixes the main case.
    - But success-with-warning items count as transferred, and their message is dropped:
      - "Copied successfully, but could not delete original source." (`copy_move_service.cpp:1036–1040`);
      - "…the original source was kept because it could not be confirmed as a separate file." (`:1033–1035`).
    - After such a "move", the user is told everything moved, but duplicates remain in the source folder.
- **Expected condition and source:**
  - META-07: "cancellation/partial-failure recovery".
  - SYS-06: "every mutation has explicit targets, conflict handling and honest recovery limits".
  - BUILD-PLAN §1: "safe file operations".
- **Evidence and reproduction:**
  - Static: grep as above.
  - To reproduce once a build exists: cut a file on a share where the source can't be deleted (read-only source), paste to a local folder, and observe no notice (`main`) or a clean finish (PR 16).
- **Impact, likelihood, preconditions:**
  - Moderate likelihood on network shares and read-only media.
  - Not data loss, because the source is always kept. But the user's model of where their files are becomes wrong, and a later manual cleanup may delete the only good copy.
- **Root cause:** the transfer HUD predates per-item reporting. B1's results dialog keys only on `success`.
- **Simplest remedy:** in the B1 round-2 redo, treat a non-empty `error` with `success == true` as a warning row in the results dialog ("Copied; the original is still in X"), and count it separately. Until PR 16 lands, `main` keeps the gap: don't ship a release from `main` without B1.
- **Alternatives:** B2's operation center (F062) would subsume this. Don't wait for it.
- **Dependencies, effort:** S. Belongs to B1 round 2 (it touches the same file as P-1/P-5).
- **Acceptance and verification:** a UI test with a fake `CopyMoveService` emitting `itemFinished(src, dst, true, "Copied successfully, but could not delete original source.")`. The results dialog must list it as a warning. A failing item must still list as a failure.
- **Recommended disposition:** fix before dependency (in B1 round 2, before merge).
- **Limitations:** not reproduced at runtime (E5).

### A-02: The cut/copy/paste model conflicts with the OS clipboard and itself, so Ctrl+V can move an invisible, stale cut set without asking

- **Primary audit ID / related IDs:** 13; related 16, 15, 11, 03 (UX-16, IN-01, META-09).
- **Type / severity / confidence / evidence class:** Design risk / P2 / high on the mechanism, medium on the user impact / E2 (mechanism), E4 (impact).
- **Affected requirements, components, maturity:**
  - UX-16 ("file-manager-style grid"), IN-01 ("equivalent input paths produce the same state transitions").
  - `command_registry.cpp:25–27,65–67`, `copy_move_service.cpp:678–721`, `PhotoGrid.qml:1114–1125`, `ShortcutCheatSheet.qml:77`, and the `Main.qml` paste handler on PR 16 (lines 914–921).
  - Shipped on `main`; carried into PR 16.
- **Observed condition:** there are three clipboards with different keys.
  - Ctrl+C is `copy-path`: text.
  - Ctrl+Shift+C is `copy-file`: the OS clipboard file object.
  - `copy-selection` marks for an internal paste but **has no default key**.
  - Ctrl+X marks an internal cut.
  - Ctrl+V reads **only** the internal mark (`pasteTo` reads `d->clipboardTargets`, :695–712) and ignores the OS clipboard.
  - The cut mark persists across navigation, and no grid cell shows it: `clipboardMode`, `isCut` and similar don't appear in `ui/*.qml` on `main` or PR 16.
  - On `main`, paste runs immediately with no confirmation (SUPPORTED-CAPABILITIES:89). On PR 16, the paste-through rule (B1 decision 20) also runs without a dialog when nothing collides.
  - **The scenario:**
    1. Ctrl+X on A.
    2. Later, Ctrl+Shift+C on B, expecting OS-style copy.
    3. Ctrl+V in folder C.
    4. Result: **A is moved** to C, silently, with no undo (B2 is not built).
  - Also, Ctrl+C then Ctrl+V does nothing to B in a "file-manager-style" grid, and files copied in Explorer or Nautilus can't be pasted.
  - The cheat sheet hard-codes the label "Copy file URL" (`ShortcutCheatSheet.qml:77`), while the registry says "Copy file".
- **Expected condition and source:**
  - UX-16 promises file-manager behaviour.
  - FS-02 states the principle that "the target snapshot is shown before mutation" and "tree selection cannot silently change the target" for deletes. The analogous principle should hold for moves.
  - Every mature file manager and viewer (Explorer, Nautilus, XnView MP, FastStone) dims cut items and pastes from the system clipboard (E4).
- **Evidence:** the file and line references above; B1-REVIEW decision (a) and P-1 (E3).
- **Impact, likelihood, preconditions:**
  - Moderate likelihood for any file-manager user.
  - The impact is an unexpected move. It is reversible by hand, and RenameBoth never overwrites. But with no undo and no visible cut state, the user may not notice where the files went.
- **Root cause:** CLIPBOARD-OPS-01 (path, file and bitmap to the OS) and COPY-MOVE-01 (internal queue) were built as separate features. No contract reconciles them.
- **Simplest remedy (decision required on the bindings):**
  1. Show the cut state: dim the cut cells, and add a status chip "N items cut. Esc clears."
  2. Make Ctrl+X, `copy-selection` and Ctrl+Shift+C all write the OS clipboard (with the cut flag `Preferred DropEffect` on Windows and `x-special/gnome-copied-files` on Linux), and make Ctrl+V read the OS clipboard, so there is one source of truth.
  3. In grid scope, bind Ctrl+C to copying files and move "copy path" to Ctrl+Shift+C or Ctrl+Alt+P. This changes the IN-01 defaults, so it is the user's decision.
  4. Exempt a paste whose clipboard is older than N minutes, or that came from a different window, from paste-through, and show the destination.
- **Alternatives:** keep the internal clipboard but clear the cut after navigation, or on any other copy command. That is cheaper, but stays non-standard.
- **Dependencies, effort:**
  - M. It touches B1-owned TransferFlow and Track A's `PhotoGrid.qml`. Sequence it after B1 merges.
  - F076 (clipboard bridge) for Docker interacts with it.
- **Acceptance and verification:**
  - UI tests: a Ctrl+X mark is visible in the grid; Ctrl+Shift+C after Ctrl+X makes Ctrl+V copy B, not move A; Ctrl+V with OS-clipboard files copies them; Escape clears the cut.
  - A keyboard-only run of the "organize a mixed selection" workflow (FEATURE-OPPORTUNITIES §14).
- **Recommended disposition:** decision required (the default bindings), then fix before release.
- **Limitations:** I did not check how the Docker/noVNC clipboard behaves (D/F area).

### A-03: High-quality downsampling (VIEW-05, M3 default) is neither implemented nor planned, and fit-to-window minification is aliased

- **Primary audit ID / related IDs:** 51; related 14, 56, 03 (VIEW-05, VIEW-07).
- **Type / severity / confidence / evidence class:**
  - Unexpected gap / P2.
  - Confidence: high on the mechanism, medium on visibility.
  - Evidence: E2 for the mechanism, E4 for the visual impact (no build to view).
- **Affected requirements, components, platforms, maturity:**
  - VIEW-05 ("M3 default", and "large minification anti-aliasing"); VIEW-07 (bicubic, hotkey).
  - `src/render/image_canvas.cpp:136–137`, `src/render/image.frag`. All platforms. Shipped.
- **Observed condition:**
  - The canvas sampler is `QRhiSampler::Linear`/`Linear` with mipmap mode `None` (`image_canvas.cpp:136–137`).
  - The fragment shader takes one `texture()` tap (`image.frag:15`).
  - The full-resolution image is uploaded as-is. Worker downscaling with `SmoothTransformation` exists only for thumbnails and RAW previews (`worker/main.cpp:83–117`).
  - Fitting a 24–45 MP photo to a 1–2k pane minifies it 3–8x with one bilinear sample, which aliases and shows moiré on fine texture.
  - DECODE-TIER's Fit tier (`docs/contracts/DECODE-TIER.md:39`) decodes at a power-of-two bucket at or above the viewport's long edge. That bounds the minification to at most 2x **only while Fit is shown**. Once Full replaces it, the aliasing returns.
  - No packet, contract or plan names Lanczos, Mitchell, area filtering or VIEW-05. Grepping `docs/` finds VIEW-05 only in REQUIREMENTS, BUILD-PLAN, F071-FEASIBILITY and EN-09-HANDOFF.
  - VIEW-07 has only a Settings checkbox for nearest (`SettingsDialog.qml:396`). It has no command, no hotkey and no bicubic option.
- **Expected condition and source:** REQUIREMENTS VIEW-05 (M3 default) and VIEW-07 (M3 nearest/bicubic hotkey). BUILD-PLAN §7.
- **Evidence:** the code lines above; the grep over `docs/`.
- **Impact, likelihood, preconditions:**
  - Every user, every fit-to-window view of a large photo.
  - For a culler, judging sharpness at fit is the core task. Aliasing can make soft images look crisp, or crisp images look noisy (E4).
  - FastStone, XnView MP and IrfanView all offer high-quality resampling at fit (E4).
- **Root cause:** the row was never decomposed into a packet when the LEAD-PLAN replaced the waves.
- **Simplest remedy:** a new M-sized packet, owned by Track D after D1:
  - generate a mip chain on upload (`QRhiTexture::MipMapped | UsedWithGenerateMips` and `generateMips`), with trilinear sampling, as the cheap default;
  - or show the Fit tier until the zoom exceeds its resolution;
  - add a worker-side Lanczos3/area "display tier" for exact inspection;
  - add `interpolation-nearest`/`-bicubic` registry commands for VIEW-07.
- **Alternatives:** a multi-tap shader (bicubic or Lanczos in GLSL). That is more GPU cost per frame, but needs no extra texture memory. Mip generation adds about 33% texture memory, which must go through the E1 ledger.
- **Dependencies, effort:** M. Lands after D1 (it touches the tier selection) and E1 (memory accounting).
- **Acceptance and verification:**
  - VIEW-05's own: CPU-reference comparisons and a minification fixture (zone plate or fine checker) with bounded aliasing energy at 0.25x.
  - VIEW-07: switch without a re-decode, and an exact nearest-neighbour pixel-art output.
  - A native screenshot comparison on the gate.
- **Recommended disposition:** before release (all scope options keep M3).
- **Limitations:** not viewed on screen (E5). Native Qt may enable mip generation elsewhere; I found no such call.

### A-04: Nine M0–M6 requirement rows have no packet, and nearly all are M5 breadth

- **Primary audit ID / related IDs:** 51; related 58, 43.
- **Type / severity / confidence / evidence class:** Unexpected gap (planning) / P2 / high / E2 (document reads).
- **Affected rows:**
  - PERF-02 (M6 gate);
  - VIEW-05 (A-03);
  - VIEW-06;
  - ADV-03;
  - COLOR-03;
  - FMT-04 (AVIF, JXL, QOI);
  - FMT-05 (HEIF, conditional);
  - FMT-07 (16/32-bit TIFF);
  - FMT-11 (ICO);
  - also the M5 parts of P rows: UX-07 ambient, UX-09 opacity and click-through, META-09 Base64.
- **Observed condition:**
  - LEAD-PLAN §6 Track D has D1–D8. None of them is a codec-breadth packet. "D5 codecs" appears only as a dependency edge. DEP-DECISIONS lists optional libraries.
  - The M6 startup gate (PERF-02) has no owner.
- **Expected:** REQUIREMENTS lists these rows as part of "the proposed v1". Under change control, a row moves only "with an updated row, a reason and its dependencies".
- **Impact:** a "complete per REQUIREMENTS" v1 is under-planned by about 20 points (§5, Option C). Otherwise these rows slip silently.
- **Simplest remedy:** decide per row.
  - Either add packets: a codec packet (L) for FMT-04 and FMT-11, a FMT-05 feasibility doc (M), a high-precision path (L), a COLOR-03/VIEW-06/ADV-03 inspection packet (M), UX-09 completion (M), and a PERF-02 gate in F5.
  - Or move them to v1.x with an amended row and a reason.
  - FMT-11's ICO is nearly free: the decoder already accepts it, so it's an allowlist line plus a test.
- **Effort:** S per row to re-phase. L+L+M+M+M+S+S if built.
- **Acceptance:** each row is either in a packet with its REQUIREMENTS acceptance text, or amended with a reason.
- **Recommended disposition:** decision required (tied to A-08).

### A-05: No milestone has an exit record, so "how close are we" can only be reconstructed

- **Primary audit ID / related IDs:** 43; related 58, 51.
- **Type / severity / confidence / evidence class:** Validation gap / P2 / high / E2.
- **Observed condition:**
  - `docs/verification/` holds 158 entries and no `MILESTONE-M*.md`.
  - LEAD-PLAN §10 requires "`docs/verification/MILESTONE-M<n>.md` listing rows verified, partial and unverified" per phase.
  - BUILD-PLAN §13 requires every milestone to end "with an installable artifact and a recorded go/no-go".
  - M2, M2.1 and M3 work is largely delivered, but none has a go/no-go.
  - SUPPORTED-CAPABILITIES is the only status surface, and it is stale (A-06).
- **Impact:**
  - Requirement status lives in 99 queue rows with sparse `requirements:` fields.
  - This audit had to reconstruct status for 96 rows. Any future "are we done?" question costs the same.
- **Remedy:**
  - Adopt §3 of this report as the seed of `docs/verification/MILESTONE-M3.md`, and keep one per milestone.
  - Make the guard require a requirement ID on every new queue row.
- **Effort:** S.
- **Acceptance:** M2, M2.1 and M3 exit records with per-row status and evidence links, reviewed fresh.
- **Recommended disposition:** fix now (cheap, and it unblocks the scope decision).

### A-06: Completion claims and status documents contradict the code

- **Primary audit ID / related IDs:** 56; related 43.
- **Type / severity / confidence / evidence class:** Validation gap / P3 / high / E2.
- **Observed condition:** items 1–8 of §3.10.
  - The ones that mislead users are SUPPORTED-CAPABILITIES:99–103 (says Overwrite is unsafe; it's fixed) and :64–82.
  - The ones that mislead planning are:
    - the missing A1 and B1 rows;
    - D1, D2, B8 and E5 marked `implementing` with no branch;
    - UI-SETTINGS-01, GRID-BADGES-01 and REFERENCE-WINDOW-01 marked `done` against requirement clauses they don't meet.
- **Remedy:**
  - Add the A1 and B1 rows.
  - Reset D1, D2, B8 and E5 to `ready`, with a `lost_work` note.
  - Annotate the three `done` rows with the unmet clauses and their owning packets (A7, A4/C2, D2 plus an UX-09 packet).
  - Refresh SUPPORTED-CAPABILITIES against `15a8fe8`, owned with B.
  - Fix REQUIREMENTS:166.
- **Effort:** S.
- **Recommended disposition:** fix now (docs only).

### A-07: The approved plan schedules about 50 points of F-proposal work that no requirement row asks for

- **Primary audit ID / related IDs:** 02; related 50, 58, 01.
- **Type / severity / confidence / evidence class:** Optimization (scope) / P2 / medium (classification is mine) / E2.
- **Observed condition:**
  - REQUIREMENTS.md:9 says the F-proposals "do not add requirement rows, change acceptance, or claim completed capabilities until promoted through the change-control process".
  - FEATURE-OPPORTUNITIES §14 defines promotion.
  - LEAD-PLAN §6, approved October 22, nevertheless schedules these packets, whose scope is entirely or mainly F-items with no requirement row:

    | Packet | Scope |
    | --- | --- |
    | A3 | F013 |
    | A6 | F009 columns, F011, F003 recents |
    | B4 | F019 |
    | B5 | F012, F030 |
    | B6 | F021 |
    | B7 | F005, F006, F023 |
    | C4 | F027 |
    | C5 | F028 |
    | D5 | F034 tiling |
    | D8 | F046, F032, F045 (META-02 is E2) |
    | E2 | F060, F058 |
    | E3 | F059 |
    | F1 | F079, Docker profiles |
    | F2 | F073, F075 |
    | B8 | F069 CLI part |
    | E5 | F050 and F055 parts |
    | A5 | PERF-THUMB (performance strategy; no requirement row; optional unless measured) |
    | A4 (remainder) | F042 chips and F014 badges beyond the rating badge |

  - D5 is counted here because D1's scaled fallback meets PERF-06's "tiled/scaled" clause. If the user reads PERF-06 as requiring tiling, move D5's 5 points into Option C.
  - Shipped precedent: TABS-01, DETAILS-VIEW-01 and I18N-01 have `requirements: []`.
  - The user approved the plan, so this is approved work. But it is not required for the requirement set the user also approved.
- **Impact:** about 50 of about 151 remaining points (§5), roughly a third of the remaining effort, sit on no v1 requirement.
- **Remedy:** move these packets to a v1.x backlog by decision (Option B, §5). Keep the F-items already delivered; they cost nothing more.
- **Recommended disposition:** decision required (user).
- **Limitations:**
  - The point sizes come from LEAD-PLAN's S/M/L/XL. The conversion is mine: S=1, M=2, L=3, XL=5.
  - Some packets are mixed. A7's hidden toggle is UX-17. E4 is NAV-08 plus UX-audit #7. B8's F068 is UX-08 and SYS-04. These are kept in every option.

### A-08: "Final version" is undefined, and three documents give different v1 boundaries

- **Primary audit ID / related IDs:** 58; related 01, 02.
- **Type / severity / confidence / evidence class:** Blocker (roadmap) / P1 for planning, not a product defect / high / E2.
- **Observed condition:**
  - REQUIREMENTS:3: "M0–M6 … form the proposed v1".
  - BUILD-PLAN §1, "First stable release boundary": an everyday viewer plus culling companion, including 2-up/4-up, session tagging, tested XMP ratings, safe file operations, external handoff, and basic GIF/WebP/APNG and TIFF pages.
  - WORK-QUEUE `lead_takeover_2026_10_22`: "scope is stack correction then v1 M3–M6, conditional items feasibility-first".
  - LEAD-PLAN §6: all tracks, including the F-only packets.
  - No document names a release version or a cut line. CMakeLists says `0.1.0`, and there are no tags.
- **Impact:** without a cut line, the shortest path can't be computed. Every packet looks mandatory.
- **Remedy:** the user picks a scope option (§5). Then the lead amends the REQUIREMENTS phases under change control, writes the milestone exit criteria (A-05), and re-sequences the queue.
- **Effort:** S (a decision plus documents).
- **Recommended disposition:** decision required, first.

### A-09: R3-B1 confirmed, and refined: the deferred restore is in PR 12 too, and `main` shares the handler

- **Primary audit ID / related IDs:** 13; related 14, 11 (UX-16, A1/F016).
- **Type / severity / confidence / evidence class:** Defect (in-flight) / P2 (the reviewer's "medium") / high / E2 (line check) and E3 (the 397-line measurement from A1-REVIEW-R3).
- **Observed condition:**
  - `function onModelReset() { Qt.callLater(panel.restoreViewport, panel.resetViewport) }` appears at `ui/PhotoGrid.qml:310` on PR 7 (`5018b8f`), at :328 on PR 12 (`7258906`), and at :277 on `main`.
  - Under a text or kind filter, A1 publishes the definitive order as a model reset, so the first frame lands 397 rows off (A1-REVIEW-R3).
- **Refinement:**
  - PR 12 inherits the defect and needs the same fix after it rebases on the fixed PR 7.
  - The reviewer suggests making the restore immediate "in every case". The `main` refresh reset (F5, the FS-watch refresh) goes through the same handler, so that change also alters refresh behaviour. `folder_grid` must pass, and a refresh test with a filter on should be added.
  - R3-I1 (1 run in 4, one line off) suggests a product race, not only a flaky test.
- **Remedy:** as R3-B1, plus a filtered-refresh test.
- **Effort:** S–M.
- **Recommended disposition:** fix before dependency (PR 7 merge; A2 waits on it).

### A-10: The UX-audit "major" defects are still on `main`, and their fix packet (D1) was lost

- **Primary audit ID / related IDs:** 11; related 51, 16 (PERF-06, FMT-01..03, ADV-06).
- **Type / severity / confidence / evidence class:** Planned work, lost and on the critical path / P2 / high / E3 (AUDIT-UX) and E2 (code still matches).
- **Observed condition:** AUDIT-UX-6cc87ee lists these, all assigned to D1 (LEAD-PLAN §6, §8):
  - Major 1: animation decoding on the GUI thread with no byte cap.
  - Major 2: corrupt files reported as "This alpha supports JPEG, PNG…".
  - Major 3: images over 64 MP cannot be viewed.
  - Moderate 7: a failed open leaves a blank canvas, and only a toast; the fix is E4.
  - Moderate 6: the "display profile not yet managed" toast noise; the fix is D2.
  - SUPPORTED-CAPABILITIES:43–47 still lists the first three. D1 and D2 never pushed a branch.
- **Impact:**
  - A user opening a damaged file is told the format isn't supported.
  - A 100 MP medium-format or stitched file can't be opened.
  - A large animated WebP can stall the UI.
  - These are first-impression defects for any release.
- **Remedy:** restart D1 first in the next cycle, as two stacked PRs per the cycle document, then D2 and E4. The "alpha" wording in the error string should also go before any release.
- **Effort:** XL (D1), M (D2), M (E4).
- **Recommended disposition:** before release (all options).

### A-11: Localization is pseudo-locale only; some formats are hard-coded, and no requirement row covers i18n

- **Primary audit ID / related IDs:** 17.
- **Type / severity / confidence / evidence class:** Validation gap plus a minor defect / P3 / high / E2.
- **Observed condition:**
  - Sizes: `PhotoGrid.qml:82` `sizeText()` builds "KB/MB/GB" with `toFixed`, untranslated and not locale-formatted.
  - Dates: `PhotoGrid.qml:919` uses `Qt.formatDateTime(cell.modified, "yyyy-MM-dd HH:mm")`, ignoring the locale.
  - `TransferHud.qml:59–61` uses `toFixed` inside `qsTr`.
  - Elsewhere: `DeleteFlow` and `ExportDialog` do use `toLocaleString`.
  - Sorting: `navigation.cpp:21–23` folds ASCII only by documented policy, so "Émile" sorts after "z", unlike Explorer. That is a deliberate determinism trade-off under NAV-01.
  - `translations/` holds only `glancelot_en_XA.ts`.
  - F054 (localization) has no requirement row.
- **Impact:** low for an English v1. The ASCII-only order will surprise non-English users.
- **Remedy:**
  - State "v1 is English-only, with locale-aware number and date display" in the release scope.
  - Fix the three formatters to `Qt.locale().formattedDataSize` and `toLocaleString`.
  - Record the collation decision in SUPPORTED-CAPABILITIES.
- **Effort:** S.
- **Recommended disposition:** before release (formatters); accept risk (collation, documented).

### A-12: Accessibility rests on automated checks; the assistive-technology and text-scale gates are unmet

- **Primary audit ID / related IDs:** 12; related 11 (UX-11, M6 gate).
- **Type / severity / confidence / evidence class:** Validation gap / P2 / medium / E2 and E3. AT behaviour is E5.
- **Observed condition:**
  - Positives: accessible names are asserted in tests (A11Y-AUDIT-01), there is a WCAG AAA high-contrast palette (`Theme.qml:10–25`), large targets of 44 px, and reduced motion zeroes every animation. Every QML file that animates uses `Theme.durationFast/Normal` (`Theme.qml:63–64`).
  - Gaps:
    - No NVDA or Orca trial (SUPPORTED-CAPABILITIES:154).
    - Text scale changes fonts but not control heights (`controlHeight` is fixed at 32 px unless large targets are on), so 1.5–2.0x truncates the top bar (AUDIT-UX #14).
    - Light-theme borders are 1.18–1.3:1 (AUDIT-UX #18; PR 25 addresses this, not reviewed here).
    - `ui/TransferHud.qml` and `UiTextField.qml` set no `Accessible.*` themselves; they rely on `UiButton` and Qt defaults.
  - The B9 banner (PR 27) correctly uses `Accessible.AlertMessage`. Whether screen readers announce it is unverified.
- **Remedy:**
  - Keep E6 part 2 (NVDA/Orca RUNBOOK, 540x360, plurals) and F7 in every scope option.
  - Make `controlHeight` and `rowHeight` follow `textScale`, at least up to 1.5x.
- **Effort:** M (E6 part 2) plus a user-run RUNBOOK.
- **Recommended disposition:** before release.

### A-13: The v1 format promise is ahead of the tests

- **Primary audit ID / related IDs:** 51; related 14 (FMT-02, FMT-03, ADV-06).
- **Type / severity / confidence / evidence class:** Validation gap / P3 / high / E2 and E3.
- **Observed condition:**
  - BUILD-PLAN §1 puts "basic animated GIF/WebP/APNG playback" in v1.
  - WebP still and animated have no decode test, APNG animation is unverified, and TGA has no test (SUPPORTED-CAPABILITIES:35–38).
  - ICO and WBMP decode but are not listed (:40).
- **Remedy:** one S packet with generated fixtures for WebP (still and animated), APNG (multi-frame) and TGA, plus the ICO allowlist decision. It folds into D1's animation work.
- **Recommended disposition:** before release.

### Other notes (not material on their own)

- **Cross-volume move verifies size only** before it removes the source permanently (`copy_move_service.cpp:1011–1012`, `QFile::remove(src)` at :1039). It is documented (SUPPORTED-CAPABILITIES:95) and matches OS file managers. A content hash on cross-volume moves would make META-07's "cross-volume verify" stronger. Owner: C (reliability). P3.
- **Paste destination** prefers `viewer.directory` over `fileGrid.directory`. The grid follows the viewer (`app/main.cpp:245`, `file_grid_wiring::followViewer`), so they agree. No issue.
- **B1-REVIEW I-3** (unrelated same-stem files treated as one asset under asset scope) is a business-logic defect, already owned by B1 round 2. Confirmed in scope; not re-reported.
- **PR 27 (B9)** adds Ctrl+Shift+R. There is no default conflict on `main`. Verify against B8's and E5's unpushed bindings when those are redone.

## 5. Scope proposal (02, 50, 58): options for v1.0

**Units.** LEAD-PLAN sizes converted to points: S=1, M=2, L=3, XL=5. The values are relative, not time.

**Assumptions.** "Remaining" includes the redo of lost work and the rework of in-flight PRs. Commitments the user approved are preserved in every option: UX-13..18, FS-01/FS-02 and M2.1 are already delivered and stay.

**Prerequisite for every option (owner D, not sized here).** Restore an authoritative gate. The runner is offline, and `windows-gate.yml:81` points `MAIN_CHECKOUT` at the deleted checkout. Nothing can be marked done until this is fixed.

### Common core: required in every option (about 49 points)

| Group | Packets | Points | Why |
| --- | --- | --- | --- |
| Finish in-flight | A1 (PR 7 R3-B1/I1/I2, then PR 12 review) 2; B1 round 2 redo with A-01, 2; B9 (PR 27) 1; E6 part 1 (PR 25) 1; F3 (PR 24) 1; REL-01 (PR 28, red) 1; E1a (PR 26) 1 | 9 | Mostly built; requirement-backed (UX-16, META-07, FS-01, META-03, SYS-04, UX-11, PERF-04) |
| Redo lost | D1 (XL) 5; D2 (M) 2 | 7 | UX-audit majors (A-10); UX-04, UX-09 capability honesty |
| Required new | A2 3 (NAV-06); A7a hidden toggle 1 (UX-17); D3 3 (PERF-01, device loss); E4 2 (NAV-08, failed-open state); E6 part 2 2 (UX-11); **new VIEW-05/07 packet 2 (A-03)**; format tests 1 (A-13); B3-FOLLOWUPS 1; B8a F068 single instance and associations 3 (UX-08, SYS-04); clipboard fix 2 (A-02) | 20 | M2–M3 rows that are not yet met |
| Requirement leftovers from lost E5 | E5-req: IN-01 IME and keyboard-layout tests, OS-reserved-shortcut explanation; IN-06 F051 conflict view | 2 | M3 rows otherwise left without a packet |
| Release hardening | F4 soak and fuzz 3; F5 matrix and runbooks 3; F6 release packaging 3; F7 UX retest 2 | 11 | SYS-02, SYS-05, SYS-04, UX-11 M6 gates |
| Docs | A-05 milestone records, A-06 fixes, capability refresh | (S, lead) | Traceability |

### Option A: "Glancelot 1.0, viewer and organizer" (M0–M3 plus safe file operations), about 49 points

- **Scope:** the common core only.
- **Moves to 1.1:** all M4 rows (ADV-01, META-05, META-06, META-10, COLOR-01 main canvas, IN-02 compare), all M5 rows, and every F-only packet.
- **Change of approved scope:** this is narrower than BUILD-PLAN §1, which includes culling. It needs the user's explicit decision and amended REQUIREMENTS phases for about 20 rows.
- **Positioning:** a fast viewer and file organizer, not a culler. qView, nomacs and IrfanView compete here (E4).
- **Risk:** the "culler" promise in the product statement is deferred. If XMP ratings are the main reason users pick it, that hurts adoption.

### Option B (recommended): "Glancelot 1.0, viewer and culler", the BUILD-PLAN §1 boundary (M0–M4, plus M5 items already built), about 76 points

- **Scope:** the core, plus:
  - E1b, 3 (needed by C3);
  - **B2-slim**, 3: the journal and restart reconciliation only. Undo UI and the operation center (F017/F062) go to 1.1. The journal is needed before XMP writes (LEAD-PLAN §7 data-safety order);
  - C1 XMP engine, 5;
  - C2 ratings, picks, labels and next-unreviewed, 3;
  - C3 2-up/4-up compare, 5;
  - D4 per-monitor ICC on the main canvas, 3;
  - B8b tool slots, META-10, 2;
  - META-01 M4 full inspector and raw-tag access (the F041 part of E5c that a requirement needs), 2;
  - a rating badge on thumbnails, 1, the slice of A4 needed so ratings show in the grid.
- **Moves to 1.x (with change-control rows):**
  - the M5 rows: FMT-04, FMT-05, FMT-07, FMT-11 except the cheap ICO allowlist, ADV-03/04/05/12/13 (D6), META-08 (D7), COLOR-03, VIEW-06, UX-07 ambient, UX-09 opacity and click-through, META-09 Base64, PERF-02 (the M6 startup gate becomes a measured report, not a gate);
  - all F-only packets.
- **Why:**
  - It matches the release boundary the user already approved in BUILD-PLAN §1.
  - It delivers the product promise, "photographers culling before an external editor".
  - Its additions over A are all requirement-backed M4 rows.
  - Ratings, picks, XMP and compare are table stakes for every culler (Photo Mechanic, FastRawViewer, XnView MP, digiKam; E4). A culler without them is not credible, while M5 codec breadth can follow in 1.x without hurting the core promise.
  - Cost is about 1.55x Option A.
- **Critical path:** gate, then B1 merge, then B2-slim, then C1, then C2. In parallel: A1, then A2; D1, then D2 and D3, then D4; E1, then C3. Then F4–F7.

### Option C: "Full M0–M6 per REQUIREMENTS", about 101 points (about 151 with the F-only packets)

- **Scope:** Option B, plus:
  - D6, 3;
  - D7, 2;
  - a new codec packet for FMT-04 and FMT-11, 3;
  - a FMT-05 feasibility and conditional packet, 2;
  - a high-precision TIFF path, 3;
  - VIEW-06, 1;
  - COLOR-03, 2;
  - UX-09 completion, 2;
  - UX-07 ambient, 1;
  - META-09 Base64, 1;
  - a PERF-02 gate, 2;
  - ADV-03, 1;
  - full B2 (undo and operation center), +2.
- **This is the literal approved v1.** The current LEAD-PLAN goes further: it adds about 50 points of F-only packets (A-07). Even in Option C those can move to 1.x without breaking any requirement.

| Option | Points (relative) | Versus A | Approved-scope change needed |
| --- | --- | --- | --- |
| A, viewer and organizer 1.0 | about 49 | 1.0x | Yes: M4 rows moved to 1.1 |
| **B, viewer and culler 1.0** | **about 76** | **1.55x** | Minor: M5 rows moved to 1.x (BUILD-PLAN §1 already excludes most of them) |
| C, full M0–M6 | about 101 | 2.1x | None |
| Current plan (C plus F-only packets) | about 151 | 3.1x | None, but exceeds the requirements |

**Recommendation.** Option B, for three reasons:

- It needs the least approved-scope change for the most user value.
- It keeps the safety ordering (B1, then B2, then C1).
- It removes roughly half of the remaining work: F-only work plus M5 breadth.

Prefer Option A only if the user wants a public release soonest and accepts positioning 1.0 as a viewer. In that case, keep B2-slim out too, because without XMP writes there is no new mutation that needs a journal.

**Throughput note.** Before deciding, re-estimate against observed agent throughput. The queue went from 51 `done` rows at `c4e0829` (October 22, LEAD-PLAN §2) to 82 at `15a8fe8` (November 12), about 31 rows in three weeks, but real progress is bounded by serial gate runs, about 30–35 minutes each (LEAD-PLAN §3), and by user-run RUNBOOKs.

## 6. Competitive note (03), only where it affects priority (E4, from general product knowledge, no browsing)

- **Culling table stakes:**
  - Photo Mechanic, FastRawViewer, XnView MP and digiKam all provide star, pick and colour-label ratings written to XMP sidecars, and side-by-side compare.
  - Photo Mechanic and FastRawViewer win on embedded-preview speed. Glancelot already has that (FORMAT-02).
  - So, culling is C1, C2 and C3; that supports Option B.
- **Viewer quality:** FastStone, IrfanView and XnView MP resample with high quality at fit ("smooth" or Lanczos). Minification quality is a visible differentiator; that supports A-03.
- **File-manager parity:** Explorer, Nautilus, XnView MP and FastStone use the system clipboard for files and visually mark cut items. That supports A-02. Undo for moves is common in OS file managers, but not essential in viewers, where the Recycle Bin is the norm. That supports deferring the B2 undo UI.
- **Low priority in mature viewers' core loops:**
  - batch rename (B4), duplicate finder (B7) and contact sheets (D8) exist in XnView and IrfanView, but they are secondary;
  - archives and comics are E1 already;
  - power profiles (E3) and remote presets (F2) have no analogue in the viewers named.
  - All of this supports deferring them under A-07.
- **Minimal viewers** (qView, nomacs) show that a viewer-only 1.0 is a viable product category. That makes Option A credible if it is positioned that way.

## 7. Positive assurances (retain)

- **Delete flow** (`ui/DeleteFlow.qml:1–10`, DELETE-01, DELETE-KEYS-01):
  - the target snapshot is fixed at the request;
  - Cancel has the initial focus, and the destructive button ignores auto-repeat;
  - Recycle Bin or Trash only, with any item that would be deleted permanently refused;
  - separate selection, current-file and current-folder commands.
  - This meets FS-01/FS-02 and exceeds typical viewers.
- **COPY-SAFETY-01:** Overwrite goes through a temporary file and an atomic replace, and the original is byte-identical on failure (`copy_move_service.cpp:990–1003`). No UI exposes Overwrite.
- **B1 confirmation design (E3, B1-REVIEW):**
  - file-only is the default per operation, never remembered;
  - every companion is listed, with a reason;
  - one primary action;
  - states are words, not colour alone;
  - keyboard roving focus is tested;
  - all plan I/O runs off the GUI thread.
- **Theme system:** one token source (`ui/Theme.qml`), 80 palettes with text contrast verified (AUDIT-UX), a high-contrast override, large targets, and reduced motion honoured everywhere.
- **F3 GPS handoff (PR 24):** only when the user asks, with a "Copy coordinates" alternative that needs no network. It gives a reason for every refusal (null island, range, reference, template) and is screen-reader readable.
- **B9 restore banner (PR 27):**
  - it is non-modal and never steals focus;
  - an explicit open wins;
  - SAFE and reset never restore anything;
  - the wording is honest ("What you opened stays open; restoring adds those tabs beside it").
- **Privacy and offline posture:** the BUILD-PLAN boundaries are kept: no catalog, no telemetry, and viewing never writes.

## 8. Cross-domain dependencies

| Owner | Dependency |
| --- | --- |
| **B (architecture, docs)** | SUPPORTED-CAPABILITIES refresh and the queue-row fixes (A-06); the hot-file ownership needed for A-02 (`PhotoGrid.qml` is Track A, TransferFlow is B1) |
| **C (performance, reliability)** | Texture memory for mipmaps under E1 (A-03); content verification on cross-volume moves; A1 R3-I1 race; budget-test flakiness affecting gate throughput |
| **D (delivery, governance)** | The broken gate (runner offline, `MAIN_CHECKOUT` path) blocks every "done"; PR 28 red; the missing A1 and B1 rows and the slice grants (B1-REVIEW L-1); SYS-01 "no outbound request" test |
| **User** | The scope choice (A-08, §5); the default clipboard bindings (A-02); English-only v1 (A-11); user-run RUNBOOKs (NVDA/Orca, monitors, clean machine) |

## 9. Blockers and missing evidence

- **No runtime evidence (E5).** The visual quality of minification, screen-reader behaviour, clipboard behaviour on a real OS, and text-scale clipping were not observed.
- **Lost work.** The content of D1, D2, B8 and E5 is unknown. If they turn up unpushed in cloud environments, the "redo" points in §5 shrink. Ask the user before re-planning.
- **Not reviewed in depth:** PR 25's contrast changes, PR 26's ledger semantics (C) and PR 28's provenance (D).

## 10. Evidence index

| ID | Source |
| --- | --- |
| E-A01 | `src/app/copy_move_service.cpp:695–721,990–1043` at `15a8fe8`; grep for `itemFinished\|batchFinished` consumers (tests only) |
| E-A02 | `ui/TransferFlow.qml:139–147` and `ui/Main.qml:914–921` at `0324e94` (PR 16) |
| E-A03 | `src/app/command_registry.cpp:25–27,65–67`; `ui/PhotoGrid.qml:1114–1125`; `ui/ShortcutCheatSheet.qml:77` |
| E-A04 | `src/render/image_canvas.cpp:136–137`; `src/render/image.frag:15`; `src/worker/main.cpp:83–117`; `docs/contracts/DECODE-TIER.md:39` |
| E-A05 | `ui/SettingsDialog.qml:396` (nearest toggle only); no interpolation command in the registry |
| E-A06 | `ui/PhotoGrid.qml:310` at `5018b8f`, `:328` at `7258906`, `:277` on `main`; A1-REVIEW-R3 on `claude/review-a1` `9b8ec0f` |
| E-A07 | B1-REVIEW on `claude/review-b1` `e1a4859` |
| E-A08 | `docs/verification/AUDIT-UX-6cc87ee.md` (majors 1–3, moderates 6–7) |
| E-A09 | `docs/WORK-QUEUE.yaml` rows UI-SETTINGS-01 (:207–223), GRID-BADGES-01, REFERENCE-WINDOW-01, D1/D2/B8/E5, A2 and B2 `depends` |
| E-A10 | `docs/SUPPORTED-CAPABILITIES.md:5,40,57,62,64–82,99–103,154–155` |
| E-A11 | `docs/REQUIREMENTS.md:3,9,166`; `docs/BUILD-PLAN.md` §1 and §13; LEAD-PLAN §6, §9, §10 |
| E-A12 | `ui/Theme.qml:10–64`; `ui/PhotoGrid.qml:82,919`; `ui/TransferHud.qml:59–61`; `src/core/navigation.cpp:21–23` |
| E-A13 | `ui/GpsMapActions.qml` (PR 24 `3373fd4`); `ui/WorkspaceRestore.qml` and `command_registry.cpp` diff (PR 27 `ec46f01`) |
