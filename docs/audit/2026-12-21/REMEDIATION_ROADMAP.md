# Remediation and development roadmap, amended: shortest path to Glancelot 1.0

Audit GLANCELOT-AUDIT-2026-12-21, baseline `main` @ `aba84eb`. **This roadmap amends the December 17 roadmap, [`docs/audit/2026-12-17/REMEDIATION_ROADMAP.md`](../2026-12-17/REMEDIATION_ROADMAP.md), which stays where it is.** It rewrites the waves for today's state under the same headings, so the two can be compared side by side; where it is silent, the December 17 text stands. Row IDs are those of [`docs/WORK-QUEUE.yaml`](../../WORK-QUEUE.yaml) once the rows drafted with this roadmap (`QUEUE-ROWS.yaml`) are added to it.

Finding IDs F-001 to F-034 are the December 17 audit's; F-101 to F-134 are this audit's. This audit's finding details and specialist reports (A to D) are cited by name only; they are not yet published. For F-101, F-119 and part of F-120 the detail is withheld until SAFETY-02 merges.

Effort uses the same relative points (S=1, M=2, L=3, XL=5), not dates. Points are the December 17 roadmap's, or a specialist's where one was given; anything else is marked as an estimate.

## Decisions (the lead, December 21 and 22, 2026)

| Decision | Date |
| --- | --- |
| Batch 1 is PRs 31, 32, 33 and 35. No gate before PR 35 is reviewed | Dec 21 |
| Wave 0 gains a hermetic gate and a lock-folder transition step; its exit is the row WAVE0-EXIT. The local tester's gate on PR 34 decides that merge and does not stand in for the first green `lead-windows-gate` run | Dec 21 |
| New packet SAFETY-02; the fuzz corpus and `fuzz-smoke` job as a separate lead-owned change | Dec 21 |
| B1's current round must sync before a cross-volume move removes the source, and keeps modified time and attributes if that is small. B1-FOLLOWUP after B1; FILE-SAFETY-02 behind it, with one small `.lnk` test first | Dec 21 |
| D1B's acceptance additions; OPEN-FILTER-STRINGS; step latency is measured before any optimising | Dec 21 |
| Batches follow file overlap; Wave 4 has hot-file owners; B1 and PR 7 land in whichever order they are approved; D1A may start stacked on EN-12, with its wire format waiting for the colour decision; no change to which jobs run on draft PRs | Dec 21 |
| **B2-slim is Option 1 (slim)**, in two packets, B2-SLIM-A and B2-SLIM-B: [`docs/decisions/2026-12-21-b2-slim.md`](../../decisions/2026-12-21-b2-slim.md). Overwrite and asset-scope rename are 1.1 by the lead's recommendation, user to confirm (U-12, U-13) | Dec 21 |
| **A1 stop rule.** If review round 5 does not approve, PR 7 lands with its remaining defect as a recorded limit, on three conditions: the round-5 reviewer confirms it cannot select or act on the wrong file; the limit is on the capability page; and the fix is a 1.0 row, A1-DRIFT-FIX, that must be `done` before release. The rule moves the fix; it does not waive it | Dec 21 |
| **DEP-16 and the libjpeg-turbo experiment move to 1.1.** No 1.0 packet adds a third-party library; only DEP-01 gates C1 | Dec 21 |
| The three partial PR 31 fixes are part of GATE-HERMETIC and are WAVE0-EXIT checks 7 to 9 | Dec 21 |
| PR 26 is CHANGES REQUIRED: the reviewer reproduced the stuck pressure level (6 of 10 ledgers at the default cooldown). The same round fixes N1 of `docs/verification/E1-REVIEW.md` on `claude/review-e1` | Dec 21 |
| PR 24 lands after FUZZ-SMOKE. PR 16 goes to `main` with a `Large PR:` line, closing PRs 13 and 14 by ancestry; the lead does that at integration | Dec 21 |
| `image_canvas.cpp` order VIEW-05-07, D3, D4, C3; C1 split into C1A and C1B; the rating overlay installed by C2; C3 depends on D1A | Dec 21 |
| One lead PR adds the `OPTIONAL` test includes and the empty command blocks (LEAD-ANCHORS) | Dec 21 |
| The queue gains the state `planned`. The lead adds it to `pr_guard.py` together with the `lead-merge.ps1` waiver check, in the same PR as the new rows (LEAD-TOOLING, PR 37) | Dec 21 |

**Added after the draft (Dec 21, visual audit):** FAILED-OPEN-CLEAR, then INFO-PANE-FIX, in Wave 1 after SAFETY-02. FAILED-OPEN-CLEAR must land before C2: today a file that cannot be read can leave the previous photo on screen under the new file's name.

**Added on Dec 22 (visual audit, complete):** eight 1.0 rows. TAB-FILE-NAME joins Wave 1, DIALOG-FRAME Wave 2, and GRID-HEADER-STATES, COMMAND-LIST-ENTER, FOLDER-PANEL-OVERLAY, SETTINGS-SEARCH-FEEDBACK, CONTRAST-AFTER-E6 and CHEATSHEET-LABELS join Wave 4 and its exit. Nine polish rows are 1.1. All of them repair features already in the app. Their edges are in the queue's `depends`, which is authoritative where the list under "Critical path" is older. The "Order with the visual rows" table replaces the hot-file order for the files it names.

**Changed on Dec 25 (user decision, [2026-12-25-scope-and-build-rules.md](../../decisions/2026-12-25-scope-and-build-rules.md)):** B8B, TAB-STRIP-REST, SETTINGS-SEARCH-FEEDBACK and LARGE-PHOTO-MEMORY are 1.1. B8B and SETTINGS-SEARCH-FEEDBACK leave Wave 4, its exit and the dependencies of F7.

**Changed on Jan 1 (user decision, [2027-01-01-scope-and-open-source.md](../../decisions/2027-01-01-scope-and-open-source.md)):** eleven small rows are 1.1: UX-17-REST, TYPE-SEARCH-LETTERS, RESTART-REPORT-LONG-RESULT, A2-FOLLOWUP, ACTION-TARGET-REST, DETACHED-KEYS, CLEARED-GRID-KEYS, COPY-TIMES, IMPORT-MESSAGES, B3-FOLLOWUPS and LEAD-ANCHORS. B3-FOLLOWUPS leaves Wave 4 and its exit, LEAD-ANCHORS leaves Wave 2 and its exit.

**Still open with the lead:** four small riders (lookahead on its own thread pool in E1B; a deadline for a stalled metadata read in META-01-FULL; the empty-folder state in E4; the rename dialog's file-or-folder guess in B1-FOLLOWUP); a Dependabot configuration for actions and the single-identity question (F-122); whether TAB-LIST-EXTRACT is 1.0: PR 27's review advises, and adding it to 1.0 needs the user's approval.

## Decision gate 0: user decisions

None of these is decided here. Each affected row carries `blocked_on_user`.

| # | Decision | What it holds up | Finding |
| --- | --- | --- | --- |
| U-1 | Default keys for ratings and picks (1 to 5 and Space already have canvas bindings) | C2 cannot start | F-104 |
| U-2 | The nine requirement clauses with no packet: (1) META-06 tagged-only filter; (2) META-07 tagged batch operations and META-10 tagged arguments; (3) COLOR-02 "M4 full"; (4) UX-17 folders-first, toolbar actions, live preview with revert; (5) FMT-06 camera matrix; (6) PERF-05 physical storage fixtures; (7) SYS-01 "no background outbound requests" as a check; (8) SYS-04 upgrade and the Linux package; (9) IN-06 Windows and Linux round trip. Also the row wordings that are inaccurate: UX-09, VIEW-05, VIEW-07, FMT-02, and `REQUIREMENTS.md` lines 3 and 168 | The scope of C2 (1, 2), B8B (2), D4 (3), E5-REQ (4, 9), FMT-FIXTURES (5), F5A (6), F6 (7, 8); release-gate line 3 for all of them | F-105 |
| U-3 | PR 12 (A1 load-more) to 1.1 | What the A1 batch contains; the A1 row | F-134 |
| U-4 | Sample sidecars and camera RAW files from the user's own tools, or fixtures hand-written to the published schema and labelled so | C1A's fixture matrix (META-05); FMT-FIXTURES (FMT-06); the editor probe that says what C2 may promise | F-106 |
| U-5 | The hardware list for runbooks (second display, trackpad, colorimeter, hard disk or share, Linux desktop) | The hardware steps of F5A; F5B; release-gate line 6 | F-106 |
| U-6 | Code signing, or an explicit decision not to sign | F6 | F-131 |
| U-7 | The 1.0 working colour space | COLOUR-SPACE-DECISION, then D1A's wire format and D4 | F-129 |
| U-8 | Default clipboard keys and the stale-cut rule | CLIPBOARD-FIX | F-009 |
| U-9 | English-only 1.0 or not | LOCALE; whether the delete dialog and grid strings join the translation coverage test | F-029, F-128 |
| U-10 | The artwork licence | F6 notices | F-023 |
| U-11 | Docker LAN exposure posture | F6 and `docs/DOCKER.md` | F-028 |
| U-12 | **To confirm:** 1.0 offers no Overwrite; a name collision offers Skip and Keep both only. The lead recommends 1.1 | The scope of B2-SLIM-B. B2-SLIM-A does not wait | F-103 |
| U-13 | **To confirm:** 1.0 cannot rename a RAW and JPEG pair together (asset-scope rename). The lead recommends 1.1 | The scope of B2-SLIM-B. B2-SLIM-A does not wait | F-103 |

Already decided on December 17 and unchanged: D-1 (Option B, [`docs/decisions/2026-12-17-v1-scope.md`](../../decisions/2026-12-17-v1-scope.md)) and D-2 (process rules). D-3 (check the cloud environments for unpushed work) is not known to this roadmap to be closed.

## Wave 0: restore the environment and the gate (lead and user)

Done since December 17: the checkout and Qt are back; branch protection requires `ci-ok`, `fresh-review` and `local-gate`; the `gate/**` ruleset is live.

1. **Batch 1 is PRs 31, 32, 33 and 35.** PR 35 (`claude/fix-folder-tree-local`, FOLDER-TREE-LOCAL) joins PR 34's batch: without it `main` fails seven tests on this PC (F-102). **No gate runs before PR 35 is reviewed.** The local tester gates the batch head; that gate decides the merge.
2. **LEAD-TOOLING (F-122).** One CI-tooling PR: `guard` accepts the state `planned`, and the merge script refuses a "not applicable" `local-gate` on a code PR. It needs no gate and is in PR 37, together with the queue rows.
3. **Lock-folder transition (F-109).** After PR 31 merges, every branch with a local worktree merges `main` before its next local build, and the main checkout's git directory holds no `glancelot-*` lock file before each gate. Check 4 of WAVE0-EXIT.
4. **GATE-HERMETIC (F-108, F-110).** A new temporary folder per gate run and a per-test settings folder; and the three partial fixes of PR 31: a self-test for `budget_assert.hpp`, required opt-in tests that skipped are reported and fail the gate, and a retry keeps the first attempt's result file. Before the first gate that is used as evidence after batch 1.
5. **The runner.** Start the PC's gate runner and record one green `lead-windows-gate` run on `main`. This is still the first time the CI gate passes.
6. **After PR 31:** turn on `sha_pinning_required` (check 3).
7. **Bookkeeping PR (F-104, F-022).** The new queue rows and row corrections, in PR 37 with LEAD-TOOLING.

**Exit.** `WAVE0-EXIT` is `done`, which needs `EN-01` (PR 31), `FOLDER-TREE-LOCAL`, `GATE-HERMETIC` and `LEAD-TOOLING` `done`. Evidence: `docs/verification/WAVE0-EXIT.md` with the nine checks, each a run URL or command output. The tester's gate on PR 34 does not stand in for check 1, so **Wave 0 stays open until the runner is green**; later batches merge on the tester's gate meanwhile, as [AGENTS.md](../../../AGENTS.md) "Gate" allows when the lead is local.

## Wave 1: safety fixes on `main` (parallel with Wave 2)

| Item | Row | Fix | Acceptance |
| --- | --- | --- | --- |
| F-004, F-025 | SAFETY-01 (PR 32, batch 1) | As December 17 | In the row |
| F-101, F-119, the caps part of F-120 (detail withheld until SAFETY-02 merges) | **SAFETY-02** (in progress on `claude/safety-02`, stacked on the batch 1 head; priority 1) | Plain-text rendering of all file-derived and user-derived text; a second barrier so the QML engine cannot load anything from the network; full system paths for helper programs; parser item and string caps if they stay small | A test that fails if an element is missed, with a fail-before run; a network-refusal test; a launch-plan test; cap tests |
| F-121 | **FUZZ-SMOKE** (lead-owned, a separate row) | Committed corpus and a hosted `fuzz-smoke` job | With the bounds check reverted on a throwaway branch, the job fails from the corpus |
| F-007 | inside B1 (PR 16) | As December 17: folded into the B1 redo | B1's tests |

SAFETY-02 lands before the other UI packets of Wave 4. Each of them then merges `main` and must pass its window-wide test, which is how a later packet that adds an unprotected element is caught. Until it merges, its brief, PR text and commits stay at the level of the row.

**Exit.** `SAFETY-01`, `SAFETY-02`, `FUZZ-SMOKE`, `FAILED-OPEN-CLEAR`, `INFO-PANE-FIX` and `TAB-FILE-NAME` `done`. Evidence: the gate summaries under `docs/verification/`, and the two `fuzz-smoke` run URLs (red on the reverted branch, green on `main`).

## Wave 2: land the work that survived (about 9 points, plus about 2 for B1-FOLLOWUP, estimate)

Integration order: batches by file overlap, two to four PRs per gate.

| Batch | PRs | Why together, and conditions |
| --- | --- | --- |
| 1 | 31, 32, 33, **35** (as PR 34) | Overlap only in `CMakeLists.txt`. Not gated before PR 35 is reviewed |
| Next after 1 (placement proposed) | SAFETY-02, with FUZZ-SMOKE and LEAD-ANCHORS if they are ready | SAFETY-02 is priority 1 and is stacked on batch 1's head. LEAD-ANCHORS removes the include-line conflict from every later batch |
| B1 | 16 alone | Root of the data chain; three hot files. The round must include **F-111** (sync before the source is removed on a cross-volume move), and **F-112** (keep modified time and attributes) if small. The lead retargets PR 16 to `main` with a `Large PR:` line; PRs 13 and 14 close by ancestry. Review scope stays `0324e94..tip`: round 2 plus `b316ced..tip` |
| A1 | 7, then 12 | Both edit `ui/PhotoGrid.qml` and `directory_entry_model.*`. PR 12 only if U-3 keeps it. The stop rule applies after round 5 |
| Drafts 1 | 25, 28, and 24 | 25 edits `PhotoGrid.qml`, so after the A1 batch. 28 after its F-026 fix is green. **24 only after FUZZ-SMOKE has merged** (F-121) |
| Drafts 2 | 27, 26 | Both edit `viewer_controller.cpp`, so after EN-12. 27: its review says whether the tab list blocks other work (TAB-LIST-EXTRACT). **26 is CHANGES REQUIRED** (F-124): it joins after its fix round is re-reviewed |

- **The B1 and A1 batches land in whichever order they are approved.** The second one merges `main` and gets a fresh review of the resolution.
- **B1-FOLLOWUP** (F-113, F-114, F-116) starts when PR 16 merges. **FILE-SAFETY-02** (F-117, F-118, F-125, F-127) is queued behind it, with one small `.lnk` behaviour test first; it is counted in Wave 4's exit.
- Keep batches at two or three PRs until two consecutive gates are green on this PC.

**Exit.** No open PR from before the pause (PR 12 merged, or moved by a U-3 decision file). Rows `A1`, `B1`, `E1` (part a), `E6` (part 1), `F3`, `B9`, `REL-01`, `LEAD-ANCHORS`, `B1-FOLLOWUP` and `DIALOG-FRAME` are `done`, each with a gate summary under `docs/verification/` and its `local-gate` status on the merged head.

## Wave 3: restart the lost foundations (about 12 points; starts now, beside Wave 2)

- **EN-12 (M).** In batch 1.
- **D1A (part of XL 5).** May start now, stacked on EN-12's approved head; the lead names the parent commit. Its wire format waits for COLOUR-SPACE-DECISION (U-7). First commit: `DecodeClient::start` safe with a live session; `probe` carries a protocol version (F-130).
- **D1B.** The three UX-audit majors (F-011), plus: playback past frame 64, load cancellation, a byte budget for frames, frames and TIFF pages from the worker, and no image reader in the viewer process for a single-frame file (F-120).
- **D2 (M).** After D1A. The queue row said it was ready (F-104).
- **E1B (L).** After PR 26.
- **DEP-01-DECISION (lead, docs).** The XMP engine and the Qt line; it also records that DEP-16 and the libjpeg-turbo experiment are 1.1. Only DEP-01 gates C1.
- **COLOUR-SPACE-DECISION (user, U-7).**
- **Contract anchors (docs, F-130).** When PRs 34 and 16 have merged, one docs PR re-anchors DECODE-TIER, COMPARE-PANES and OPERATION-JOURNAL on symbols and a current SHA. No interface changes.

**Exit.** `EN-12`, `D1A`, `D1B`, `D2`, `E1B`, `DEP-01-DECISION` and `COLOUR-SPACE-DECISION` are `done`. Evidence: gate summaries for the five code rows; the two decision files under `docs/decisions/`; and the seven `F5A` runbook files exist under `docs/runbooks/` (`git ls-files`).

## Wave 4: complete the 1.0 scope (Option B, about 40 points on December 17; about 5 more here, or 7 if U-2 keeps clauses 1 and 2; estimate)

| Track | Packets, in dependency order | Points |
| --- | --- | --- |
| Browse | A2 (after A1) → RATING-BADGE; A7A (after A1); A1-DRIFT-FIX if the stop rule is used | 5 |
| Data safety → culling (critical path) | **B2-SLIM-A** (starts now) → **B2-SLIM-B** (after B1-FOLLOWUP) → **C1B** → **C2**. **C1A** runs beside them from DEP-01-DECISION. FILE-SAFETY-02 behind B1-FOLLOWUP | 12 (B2-slim 4 by its decision's estimate, not 3), plus FILE-SAFETY-02 about 3 (estimate), plus about 2 for C2 if U-2 keeps clauses 1 and 2 |
| Compare and colour | C3 (needs E1, E1B **and D1A**); D4 (needs D2 and U-7) | 8 |
| View quality | **VIEW-05-07**: experiment now, no D1 dependency → D3 (needs E1) | 5 |
| System and workspace | B8A (after SAFETY-02); E4 (after D2); E6-PART2; E5-REQ; META-01-FULL (after SAFETY-02 and D2); CLIPBOARD-FIX (U-8); B3-FOLLOWUPS; OPEN-FILTER-STRINGS; FMT-ICO; TAB-LIST-EXTRACT only if PR 27's review makes it 1.0 | 13 (counted with B8B, now 1.1), plus about 1 for OPEN-FILTER-STRINGS |

C1 is two packets. C1A is the engine to bytes, as a library with no worker entry; C1B adds the worker modes and the journaled write after D1A, because [`docs/DEP-DECISIONS.md`](../../DEP-DECISIONS.md) runs both the reader and the rewriter in a worker mode. C2 installs the rating overlay, because A2 adds the function it installs into.

### Hot files in Wave 4: owner and order

The order is for the edit to the file. A packet starts on its own files and takes its region when the packet before it has merged; only what a packet cannot be reviewed without is in `depends`. A change of order is the lead's, per integration cycle ([AGENTS.md](../../../AGENTS.md) "Hot files"). This table replaces `docs/handoff/PHASE3-CYCLE1-2026-11-12.md` for Wave 4.

| File | Order | Rule |
| --- | --- | --- |
| `ui/Main.qml` | SAFETY-02 (plain-text rendering) → FAILED-OPEN-CLEAR → INFO-PANE-FIX (both small; they swap with B1 if it is ready first) → B1 (PR 16) → B1-FOLLOWUP (`onClosing`, the action-target helper) → OPEN-FILTER-STRINGS (Open dialog, drop hint) → E4 (the `emptyState` region). One `Loader` or component line each, in any order, for B2-SLIM-B, C2, C3 and META-01-FULL | Region edits are serial; one-line call sites are resolved by the lead at integration |
| `ui/PhotoGrid.qml` | A1 (PR 7, then 12) → E6 (PR 25) → B3-FOLLOWUPS and OPEN-FILTER-STRINGS (two strings) → A1-DRIFT-FIX if it exists → RATING-BADGE → CLIPBOARD-FIX (cut mark) | SAFETY-02's lines do not wait for PR 7; PR 7 merges `main` after it |
| `src/app/viewer_controller.{cpp,hpp}` | EN-12 → FAILED-OPEN-CLEAR → INFO-PANE-FIX → B9 and E1 (PRs 27, 26) → D1A (decode region) → D1B → D2 (one property) → C3 (pane decode path) | E1B touches admission only. One member and one forwarder each for B2-SLIM-B, C1B, C2, E4, B8A, OPEN-FILTER-STRINGS |
| `src/app/copy_move_service.cpp` | B1 with F-111 → B1-FOLLOWUP → FILE-SAFETY-02 part (a) → B2-SLIM-B → CLIPBOARD-FIX | FILE-SAFETY-02 yields the slot if B2-SLIM-B is ready first |
| `src/render/image_canvas.cpp` | VIEW-05-07 → D3 → D4 → C3 | D3 and D4 feed F5B and the user's runbooks; D3 is unblocked first (it needs only PR 26) and C3 last |
| `src/app/command_registry.cpp` | Per-task blocks: VIEW-05-07, C2, C3, CLIPBOARD-FIX; B8B in 1.1 | LEAD-ANCHORS adds the empty marked blocks once, so no two packets touch adjacent lines |
| Root `CMakeLists.txt` | One `include(cmake/<Feature>Tests.cmake OPTIONAL)` line per planned test file | LEAD-ANCHORS adds them all, in alphabetical order. Packets opened afterwards do not edit the file |
| `src/worker/main.cpp` | D1A → D1B → C1B (one mode-dispatch block) | C1B may go before D1B if D1B has not opened |
| `app/main.cpp` | SAFETY-02 (engine set-up) → DIAG (two lines) → B8A (owner for the rest of the wave) | — |
| `ui/SettingsDialog.qml`, `ui/MetadataHud.qml` | One registration line each for D2 and E5-REQ, and for B8B in 1.1; HUD rows: D2, then F3's action row, then META-01-FULL's entry point | — |

### Order with the visual rows (December 22)

| File | Order |
| --- | --- |
| `ui/Main.qml` | SAFETY-02 → FAILED-OPEN-CLEAR (now also the status pill and the notice call) → INFO-PANE-FIX (now also the Info button and the docked pane's anchor) → TAB-FILE-NAME (title and tab strip) → B1 (PR 16) → B1-FOLLOWUP (now also the destructive rows of the canvas and grid menus) → OPEN-FILTER-STRINGS → E4. FOLDER-PANEL-OVERLAY (the panel's dock rule) and COMMAND-LIST-ENTER (the match helper) edit regions no other row holds and take any free slot. E6-PART2 adds the view switch's focus policy with its other layout edits. |
| `ui/PhotoGrid.qml` | A1 (PR 7, then 12) → E6 (PR 25) → B1-FOLLOWUP (the right-click target, one handler) → B3-FOLLOWUPS and OPEN-FILTER-STRINGS (two strings) → A1-DRIFT-FIX if it exists → GRID-HEADER-STATES (header and folder states) → CONTRAST-AFTER-E6 (the filter pin, one line) → RATING-BADGE → CLIPBOARD-FIX |
| `ui/UiDialog.qml and the dialog files (DeleteFlow, RenameFlow, TransferFlow, ExportDialog, MonitorSettings, the alias dialog in FolderTree)` | SAFETY-02 → E6 (PR 25, UiDialog.qml only) → B1 (PR 16: DeleteFlow, RenameFlow, TransferFlow) → B1-FOLLOWUP → DIALOG-FRAME → C2, E4 and B8A build their dialogs on the frame; SETTINGS-SEARCH-FEEDBACK (button variants in dialog bodies) follows in 1.1 |
| `ui/SettingsDialog.qml` | SAFETY-02 → E6 (PR 25) and F3 (PR 24) → COMMAND-LIST-ENTER (the command list) → DIALOG-FRAME (reset-all confirmation and the five reset buttons) → E5-REQ (reset handlers); SETTINGS-SEARCH-FEEDBACK (search, section list, variants) follows in 1.1. One registration line each for D2 and E5-REQ, and for B8B in 1.1, the existing control for A7A and the Early alpha section for OPEN-FILTER-STRINGS, at any time |
| `ui/FolderTree.qml` | SAFETY-02 → B1-FOLLOWUP (the folder-row menu) → DIALOG-FRAME (the alias dialog) |
| `ui/UiButton.qml` | SAFETY-02 → E6 (PR 25) → CONTRAST-AFTER-E6 (the focus ring) |
| `ui/Theme.qml` | E6 (PR 25) → CONTRAST-AFTER-E6 (only if a token is needed) |
| `ui/Filmstrip.qml, ui/MetadataHud.qml, ui/ShortcutCheatSheet.qml, ui/CommandMenuItem.qml` | Each after SAFETY-02. Filmstrip: E6 (PR 25) → E6-PART2. MetadataHud: INFO-PANE-FIX's wrap mode is one property and takes any slot beside D2, F3 (PR 24) and META-01-FULL. ShortcutCheatSheet: CHEATSHEET-LABELS. CommandMenuItem: B1-FOLLOWUP |
| `CMakeLists.txt` | LEAD-ANCHORS's optional includes gain: TabFileNameTests, DialogFrameTests, GridHeaderTests, CommandListTests, FolderPanelTests, ContrastUiTests; and for after 1.0: SettingsSearchTests, ContextMenuTests, ViewStatusTests, SettingsPagesTests |

**Option A** and **Option C** of December 17 are unchanged and stay for the record only.

**Exit.** These rows are `done`, each with a gate summary and its handoff: `A2`, `RATING-BADGE`, `A7A`, `B2-SLIM-A`, `B2-SLIM-B`, `C1A`, `C1B`, `C2A`, `C2B` (the two halves of `C2`), `C3`, `D4`, `VIEW-05-07`, `D3`, `B8A`, `E4`, `E6-PART2`, `E5-REQ`, `META-01-FULL`, `CLIPBOARD-FIX`, `B3-FOLLOWUPS`, `OPEN-FILTER-STRINGS`, `FMT-ICO`, `FILE-SAFETY-02`, `GRID-HEADER-STATES`, `COMMAND-LIST-ENTER`, `FOLDER-PANEL-OVERLAY`, `CONTRAST-AFTER-E6`, `CHEATSHEET-LABELS`; `A1-DRIFT-FIX` if the stop rule was used; `TAB-LIST-EXTRACT` if PR 27's review made it 1.0. A row blocked on a user decision leaves the exit only by a decision file that moves it to 1.x.

## Wave 5: release hardening and qualification (about 11 points; F5A and MILESTONES start now)

1. **F5A: runbooks for what is built.** Docs-only, **starts now**. The user runs them during Waves 2 and 3 (U-5 for the hardware steps).
2. **MILESTONES.** M2.1 and M3 records now; M4 and the 1.0 record at their exits.
3. **F4 (L): soak and fuzz.** Sanitizer builds start when D1A merges. Its thresholds are proposals that F4's first measured runs confirm or change.
4. **PERF-QUAL (M).** Part (a), step latency at 1,000, 10,000 and 100,000 files, is a measurement before any optimising (F-123) and can run whenever the gate lock is free. Part (b), the full set and the PERF-02 report, after D1B and E1B.
5. **FMT-FIXTURES (S), DIAG (S), LOCALE (S, U-9).** FMT-FIXTURES and DIAG have no dependency.
6. **F5B (L).** Matrix scripts and the runbooks that need D3 and D4.
7. **F6 (L): release packaging** (U-6, U-10, U-11). `SECURITY.md` and private vulnerability reporting do not wait for it (F-133).
8. **F7 (M): final UX retest.**
9. **Release.** The user approves `1.0.0`. The lead bumps `CMakeLists.txt`, tags it, and builds it with REL-01 provenance.

**Exit.** `F4`, `PERF-QUAL`, `FMT-FIXTURES`, `DIAG`, `LOCALE`, `F5A`, `F5B`, `F6`, `F7` and `MILESTONES` are `done`, and every line of the release gate below passes.

**Release gate (all must pass).** Each line names an artefact, a threshold and an owner. File names that do not exist yet are proposals.

| # | Artefact | Threshold | Owner |
| --- | --- | --- | --- |
| 1 | The `lead-windows-gate` run URL on the release commit, and its `local-gate` status | Every suite passes, Windows and Docker; no test passed only on a retry without a filed flake; required opt-in tests ran with none skipped; the release commit contains B1 (F-115) | Lead; the tester or the runner runs it |
| 2 | `docs/audit/FINDINGS-REGISTER.md`: every finding of both audits with status and owner | No P1 or P2 inside the 1.0 scope is open; each closed one cites a merged PR or a decision file. `A1-DRIFT-FIX`, if it exists, is `done` | Lead |
| 3 | `docs/milestones/MILESTONE-1.0.md`, with the platforms that count for 1.0 | Every `REQUIREMENTS.md` row whose phase is not 1.x or E1 to E3 is verified with an evidence path, or has a decision file deferring it; the check script of the MILESTONES row prints nothing | Lead |
| 4 | `docs/verification/F4/README.md` | The thresholds F4 confirmed by measurement. Proposed until then: each fuzz target 30 minutes with zero sanitizer reports; soak 30 minutes, working-set slope over the last 20 minutes at most 1 MiB per 10 minutes, peak within the ledger's limit plus the recorded overhead, every source hash unchanged | Lead; the tester runs it |
| 5 | `docs/verification/PERF-QUAL/README.md` | Every metric of the row present with p50, p95, p99 and the machine; each budgeted metric met, or its miss is a finding that line 2 covers; PERF-02 present as a report | Tester measures; lead dispositions |
| 6 | The result tables in `docs/runbooks/` for the release candidate, or for a named earlier SHA with no later change to that feature's files | Every step is pass, or "not runnable" against the U-5 hardware list, or carries a finding ID that line 2 covers. "Recorded" is not enough | User runs; lead records |
| 7 | `docs/runbooks/INSTALL.md` result on a clean Windows 11 VM; `SHA256SUMS` | Install, open a photo offline, uninstall leaving nothing outside the settings folder; upgrade over 0.x keeps settings, unless U-2 clause 8 re-phases it; the checksums verify | User runs; lead |
| 8 | The notices check on the packaged artefact; the artwork licence file | Exit 0: every shipped binary has an entry, and the GPL-3.0 and LGPL-3.0 texts are inside; U-10 recorded | Lead |
| 9 | `docs/runbooks/F7-UX-RETEST.md` | Complete for the release candidate; five workflows, keyboard-only, 200 percent text, Docker browser; no open P1 or P2 from it | User runs; lead |
| 10 | `docs/SUPPORTED-CAPABILITIES.md` at the release commit | FMT-FIXTURES' test passes against the page; the OPEN-FILTER-STRINGS grep finds nothing; no recorded A1 limit remains on the page | Lead |
| 11 | SAFETY-02's test in the gate; the `fuzz-smoke` long run URL; `SECURITY.md`; the repository's private vulnerability reporting setting | Test present and passing; long run clean; file present; setting enabled | Lead |
| 12 | The persisted-format fixtures and `tests/persisted_format_tests.cpp` | Fixtures written by the release build are committed and load in the test | Lead |
| 13 | The decision file approving `1.0.0` | The user's approval, after lines 1 to 12 | User |

## Critical path (Option B)

Each line reads "everything on the left must be done before each row on the right". A name in brackets is the open PR of that row.

```
Wave 0
  EN-01 [PR 31] -> GATE-HERMETIC
  EN-01, FOLDER-TREE-LOCAL [PR 35], GATE-HERMETIC, LEAD-TOOLING -> WAVE0-EXIT
  EN-01, EN-12, SAFETY-01, FOLDER-TREE-LOCAL -> LEAD-ANCHORS
Safety
  SAFETY-01 [PR 32] -> SAFETY-02, FUZZ-SMOKE
  SAFETY-02 -> B8A, META-01-FULL
  EN-12, SAFETY-02 -> FAILED-OPEN-CLEAR
  FAILED-OPEN-CLEAR -> INFO-PANE-FIX
  FUZZ-SMOKE -> F3 [PR 24]
  FUZZ-SMOKE, D1A -> F4
Decode chain (ends in the user's time)
  EN-12 [PR 33], COLOUR-SPACE-DECISION -> D1A
  D1A -> D1B, D2
  D2 -> E4, META-01-FULL
  D2, COLOUR-SPACE-DECISION -> D4
  E1 [PR 26] -> E1B
  E1, E1B, D1A -> C3
  E1, VIEW-05-07 -> D3
  F5A, D3, D4 -> F5B
  D1B, E1B, A1 -> PERF-QUAL
Data chain
  B1 [PR 16] -> B1-FOLLOWUP
  B1-FOLLOWUP -> FILE-SAFETY-02
  B2-SLIM-A, B1, B1-FOLLOWUP -> B2-SLIM-B
  DEP-01-DECISION -> C1A
  C1A, B2-SLIM-B, D1A -> C1B
  B1, B2-SLIM-B -> CLIPBOARD-FIX
  B2-SLIM-B -> B2-UNDO
Browse chain
  A1 [PR 7] -> A2, A7A, A1-DRIFT-FIX
  A2 -> RATING-BADGE
Join
  C1B, A2, FAILED-OPEN-CLEAR -> C2A
  C2A -> C2B
Release
  E6 [PR 25] -> E6-PART2
  REL-01 [PR 28], B8A -> F6
  B9 [PR 27] -> TAB-LIST-EXTRACT
  C2A, C2B, C3, D4, E4, E6-PART2, META-01-FULL, CLIPBOARD-FIX, A1-DRIFT-FIX, INFO-PANE-FIX, F5B, F6 -> F7
```

These are exactly the `depends` entries of the new rows and row corrections that point at a row not yet `done` (checked by script). Not listed: dependencies on rows already done (EN-05, EN-07, PHASE2-CONTRACTS). No unmet dependency: LEAD-TOOLING, FOLDER-TREE-LOCAL, B2-SLIM-A, VIEW-05-07, F5A, MILESTONES, DEP-01-DECISION, COLOUR-SPACE-DECISION, OPEN-FILTER-STRINGS, FMT-ICO, FMT-FIXTURES, DIAG, LOCALE, E5-REQ. B2-UNDO is 1.1; TAB-LIST-EXTRACT is 1.1 unless PR 27's review says otherwise. After F7 come the release gate and 1.0.

- **There are two long chains of similar length, not one.** Decode: EN-12 2 + D1 5 + D2 2 + D4 3 = 12 points, then F5B 3 and the user's time for the runbooks. Data: B1 2 + B1-FOLLOWUP about 2 + B2-SLIM-B about 2 + C1B about 2 + C2 3 = about 11, with B2-SLIM-A (about 2) and C1A (about 3) beside it. Both start now.
- **DEP-01 decision, then C1.** C1 is now C1A, then C1B. The decision is recorded in [`2026-12-22-xmp-engine-and-qt-line.md`](../../decisions/2026-12-22-xmp-engine-and-qt-line.md). DEP-16 does not gate it.
- **C2 has two parents.** It waits for C1B and for A1 → A2. A1 has failed four reviews, which is why its stop rule matters to the critical path.
- **D1A is on both chains:** C1B needs it for the worker.
- **What limits the plan** is review rounds on A1 and B1, the user's decisions and runbook time, and gates that fail for reasons of this PC (F-102, F-108). At two to four packets a gate, the serial gate is 12 to 20 runs.

## Work that needs no gate and can start now

- No gate: LEAD-TOOLING (CI tooling). Docs-only: the queue rows and corrections after it (F-104); DEP-01-DECISION; F5A; MILESTONES M2.1 and M3; the F6 brief; `SECURITY.md` and private vulnerability reporting; the list U-1 to U-13 to the user.
- Can start in a cloud session with no gate first: B2-SLIM-A; D1A (stacked on EN-12, not its wire format); the VIEW-05-07 experiment; C1A's round-trip experiment once DEP-01 is recorded; OPEN-FILTER-STRINGS, FMT-ICO, FMT-FIXTURES, DIAG and E5-REQ, which have no unmet dependency.
- Needs the gate lock, not a merge: PERF-QUAL part (a).

## Capacity rules for this plan

Unchanged from December 17 (slots, review tiers, push after every commit, evidence), with these additions:

- **Stacking.** A long packet may start on an approved, green, unmerged parent at an exact commit the lead names (D1A on EN-12; SAFETY-02 on the batch 1 head).
- **Batches.** The batch plan above is recorded in the queue or a cycle note. Batches stay at two or three PRs until two consecutive gates are green on this PC.
- **Draft PRs.** No change to which jobs run on draft PRs.

## Retain unchanged

As December 17, with one qualification: "the out-of-process decoder with generation fencing" holds for the first frame only until D1B lands (F-120). The seven contracts stay frozen; three of them now differ from the plan in sequencing, not in interface:

- OPERATION-JOURNAL has B2 build the operation center, the Overwrite prompt and asset-scope rename "in the same packet"; the scope decision and the B2-slim decision move those to 1.1.
- COMPARE-PANES says "C3 does not wait for D1"; this plan makes C3 depend on D1A, so that 4-up can show ordinary camera files (F-107).
- META-ROLES gives the rating overlay to C1; here C2 installs it.

## Changed from December 17

| Change | Finding |
| --- | --- |
| Batch 1 is PRs 31, 32, 33 **and 35**; no gate before PR 35 is reviewed | F-102 |
| Wave 0 gains GATE-HERMETIC, which also finishes three partial PR 31 fixes, and a lock-folder transition step | F-108, F-109, F-110 |
| Wave 0's exit is a row, WAVE0-EXIT, with nine recorded checks; the tester's gate on PR 34 does not close it | F-106, F-122, F-132 |
| LEAD-TOOLING: the merge script refuses a "not applicable" `local-gate` on a code PR, and `guard` accepts the state `planned` | F-122, F-104 |
| New packet SAFETY-02 in Wave 1 | F-101, F-119, F-120 (detail withheld until SAFETY-02 merges) |
| New lead-owned change FUZZ-SMOKE; PR 24 lands after it | F-121 |
| B1's round must sync before a cross-volume move removes the source; modified time and attributes if small. PR 16 is retargeted to `main` | F-111, F-112 |
| New packet B1-FOLLOWUP after B1; FILE-SAFETY-02 queued behind it, with a `.lnk` test first | F-113, F-114, F-116; F-117, F-118, F-125, F-127 |
| Batches follow file overlap; B1 and PR 7 land in whichever order they are approved; LEAD-ANCHORS ends the shared include-line conflict | F-107 |
| PR 26 is CHANGES REQUIRED, with a specific defect to fix, in place of "investigate the retry" | F-124 |
| B2-slim has a decision file classifying every part of the contract, and three rows (B2-SLIM-A, B2-SLIM-B, B2-UNDO); its size is 4, not 3 (estimate) | F-103 |
| C1 is split into C1A and C1B; only DEP-01 gates it. DEP-16 and the libjpeg-turbo experiment leave Wave 3 for 1.1 | F-107 |
| C3 depends on D1A as well as E1 | F-107 |
| VIEW-05-07 has no D1 dependency and starts with an experiment | F-107 |
| D2 depends on D1A; E4 depends on D2, as LEAD-PLAN says | F-104, F-107 |
| D1A may start stacked on EN-12; its wire format waits for the colour decision | F-107, F-129 |
| D1B's acceptance gains playback past frame 64, load cancellation, a frame byte budget and no in-process probe | F-120 |
| A hot-file owner and order table for Wave 4 | F-107 |
| A stop rule for A1 after round 5, with A1-DRIFT-FIX as a 1.0 row | F-107 |
| Every 1.0 work item has a row with `requirements`, `depends`, `wave` and an acceptance that can fail; six rows split (D1, E1, E6, B2, B8, E5); seven stale rows corrected; the tab-list extraction (F-013b) has a row | F-104 |
| Waves 3 and 4 have exits; every release-gate line names an artefact, a threshold and an owner | F-106 |
| F5 is split: F5A (runbooks for built features) starts now; F5B follows D3 and D4 | F-106, F-107 |
| OPEN-FILTER-STRINGS: the Open dialog and five strings | F-126 |
| Step latency is measured before any optimising; PERF-QUAL names its metrics and budgets | F-123, F-106 |
| F6 has a brief with persisted-format fixtures at the tag | F-131 |
| The critical path shows two chains and the A1 → A2 → C2 join | F-107 |
| The user-decision list grows from four to thirteen | F-103, F-105, F-106, F-129, F-131, F-134 |
| Not taken: changing which jobs run on draft PRs | F-132 |
