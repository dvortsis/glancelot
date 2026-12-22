# E6 re-review, round 2: high-contrast choice and control borders (PR 25)

- **Verdict: APPROVED** (0 blocking, 6 non-blocking). The hosted `viewer` job had not finished when this was written; see "Still open".
- **Reviewer:** fresh-context Opus reviewer on the user's Windows PC. This reviewer neither implemented E6 nor reviewed round 1.
- **Reviewed in round 1:** `ed6eb4e33b905c0bd7be09394cce9817653bcd4b`
- **Reviewed head:** `a37c08a7c1c1dc49b7c70587af476a9f92126cbc` on `claude/e6-contrast`
- **Diff:** `git diff ed6eb4e a37c08a`. The merge `14f7f5c` has exactly the tree that `git merge-tree` produces for `ed6eb4e` and `aba84eb` (`7f156b6`), so it holds no hand edits. It brought in only `docs/`, `AGENTS.md` and `README.md`.
- **ui-design-skills:** `design-review`, `component-geometry` and `application-interface-design` were available and applied.

## Still open

- **Hosted `viewer` on `a37c08a` was still building** (run 50965378282, job 157340327005, last checked December 22, 2026, 04:15 UTC). `guard` and both `core` jobs pass. The `viewer` jobs of the previous three heads were cancelled by newer pushes, so no hosted UI run has covered the round 2 QML yet.
- **`ui/PhotoGrid.qml:378` and `:784` are therefore verified by reading only.**
  - Each is a one-token change to a token that is tested elsewhere. No existing test pins the old colour of either item.
  - A green `viewer` job does not settle it: `folder_grid` and `input_ui` carry the `budget` label, and that job runs budget tests with `continue-on-error`. Read those two lines in its log, or rely on the full gate.
- No finding below depends on a local run that is still open.

## Round 1 findings

| Finding | Status | Evidence |
| --- | --- | --- |
| B1 handoff placeholders | Fixed | No placeholder is left. Base, samples, grants, fail-before and `ctest` output are filled in. |
| B2 selected state for screen readers | Fixed | Measured through `QAccessible`: a "High contrast" grouping with two checkable radio buttons, and `checked` follows the choice. It also holds when accessibility is switched on after the window exists, which the committed test does not cover. |
| N1 control borders | Fixed at the granted sites | Measured on the five shared controls. The grid filter field was read only. Finding 18 stays open for the other sites (handoff question 9). |
| N2 placeholder token | Fixed, except one variant | See R2-1. The filmstrip was measured, the grid tile read only. |
| N3 Settings search | Fixed | Measured: "contrast", "High contrast" and "follow system" show the control. |
| N4 muted text on `pressed` | Open, by choice | Nothing muted is drawn there as text. |
| N5 `--window-size` edge cases | Documented | `docs/STARTUP-WINDOW-01-PLAN.md:25` states (a) to (c). `--help` is unchanged. |
| N6 native change entry points untested | Open | Handoff question 7. |
| N7 watch lookup by name | Open | No change was requested. |
| N8 no large-targets control | Open | Handoff question 8, outside E6. |

## Blocking findings

None.

## Non-blocking findings

**R2-1. In the light `olive` family the loading tile still has the hover colour** (`src/app/theme_contrast.hpp`, `tintedFill`).
- The 3:1 guard for the primary marker stops both fills at the same mix, so `placeholder` equals `familyHover`. This is the only one of the 80 variants where that happens. High contrast sets them equal by design (`ui/Theme.qml`).
- *Scenario:* with light olive, pointing at a grid cell that is still loading makes the tile disappear into the cell. The label stays readable.
- The handoff says they "no longer share one colour", and `previewTilesDrawThePlaceholderFill` checks only `slate-ice`.
- *Fix:* correct the sentence, or let the placeholder skip the primary guard, since no primary marker is drawn on it.

**R2-2. The 3:1 claim holds for the outer edge, not against a control's own hover or pressed fill** (`ui/UiComboBox.qml:31-33`, `ui/UiButton.qml:72-76`).
- `controlBorder` against the hover fill is 2.55–2.65 light and 2.01–2.10 dark; against pressed it is 2.21–2.28 and 1.61–1.69.
- The outer edge stays at 3.00 or better, so the control remains identifiable and this does not fail WCAG 1.4.11.
- *Fix:* say "against background and surface" wherever 3:1 is claimed.

**R2-3. The radio buttons have no arrow-key movement** (`ui/ThemePicker.qml:48-68`).
- Measured: Right on "Follow system" leaves focus there; Tab reaches "Always on". Space works.
- *Scenario:* a screen reader announces a radio button, the user presses an arrow key as usual, and nothing happens.
- The view switch at `ui/Main.qml:1705` uses the same pattern, so fix both together in a shared segment (handoff question 5).

**R2-4. Two committed screenshots show a mid-transition frame, and the handoff explains it wrongly.**
- In both `theme-picker-always-high-contrast-*.png`, "Follow system" has a fill and the selected "Always on" has none. The handoff blames a leftover pointer hover.
- It is the 150 ms colour fade in `UiButton`. After it settles, "Always on" is `#D1DAF1` (light) or `#39310B` (dark), and "Follow system" has no fill. The product is correct.
- *Fix:* let the fade finish before the grab, and regenerate the two images.

**R2-5. No committed image shows the new borders in the application.** `app-themes-*.png` are from round 1, as the handoff says. This review rendered the shared controls instead (below). Regenerate them with the next UI evidence.

**R2-6. The choice does not reach other running Glancelot processes.**
- *From reading:* it is saved to `settings.json` (`src/app/viewer_controller.cpp:2023`) and applies at once to every window of that process, because they share the `Theme` singleton. Settings are read at startup and no watcher was found, so a second running process keeps its old setting until it restarts.
- Theme mode and palette are loaded the same way, so this predates E6. The desktop's own setting is followed by each process separately.

## Contrast, computed independently from `assets/themes/catalog.json`

This reviewer's own script, minimum–maximum over the 40 families.

| State and pair | Light | Dark |
| --- | --- | --- |
| Rest: `controlBorder` / surface | 3.20–3.36 | 3.00–3.09 |
| Rest: `controlBorder` / background | 3.00–3.08 | 3.34–3.64 |
| Before: `border` / surface | 1.27–1.43 | 1.53–2.01 |
| Hover, text field: `muted` / background | 5.85–6.03 | 9.60–10.33 |
| Hover, combo box and outline button: `controlBorder` / own fill | 2.55–2.65 | 2.01–2.10 |
| Pressed: `controlBorder` / own fill | 2.21–2.28 | 1.61–1.69 |
| Focus ring / surface | 12.99–16.63 | 13.19–14.77 |
| Focus ring / background | 12.09–15.16 | 15.79–16.36 |
| Focus ring / hover fill | 10.20–13.10 | 9.02–9.92 |
| Focus ring / selection fill | 10.23–12.05 | 8.52–10.56 |
| Selected marker: `primary` / selection fill | 3.06–8.04 | 5.15–6.88 |
| Active grid filter: `primary` / surface | 3.73–11.21 | 7.27–11.09 |
| `muted` / `placeholder` | 4.51–5.23 | 4.69–5.37 |
| Disabled (40% opacity): `controlBorder` / surface | 1.50–1.52 | 1.50–1.55 |

- **Disabled controls** are below 3:1. WCAG 1.4.11 exempts inactive controls.
- **High contrast:** the border and focus colour is 21.0 (light) and 19.4 (dark) against surface, 14.9 and 12.6 against hover, 12.6 and 9.9 against pressed, and 15.0 and 13.0 against selection. The selected marker is 7.3 and 9.1 against its fill.
- **Dialog edge against the scrimmed window:** the light border is only 1.06–1.18, but the light surface itself is 2.85–3.10 there. In dark themes the border is 3.46–4.08. The dialog stays distinct either way.
- **Palette cards** (round 1 code, outside this diff): a dark card's border can fall to 2.59 against another family's surface, in 619 of 1600 combinations. It keeps 3:1 against the card's own fill.

## Effect on people who do not use high contrast

- Border widths are unchanged: 1 px at rest, 2 px for focus. Only the colour changed, so nothing moves.
- This reviewer rendered the text field, combo box and popup, outline button and filmstrip in light, dark and both high-contrast modes, at rest, hovered and focused (hover shots of the combo box and button kept the focus ring). No focus ring is clipped, and focus stays clearly heavier than the resting edge.
- The light edge is visibly darker than before (`#DFE5ED` to `#858F9D` in slate-ice). That is the intended fix and does not dominate the page.

## Tests

- **Build:** targeted, in a build slot, MSVC 2022 and Qt 6.8.3.
- **`ctest`** on `a37c08a`. A first run reported `translation_coverage_ui` as Not Run, because this reviewer's script had not built it. Second run:

```
1/5 Test #18: themes ...........................   Passed    0.71 sec
2/5 Test #22: ui_settings ......................   Passed    1.85 sec
3/5 Test #48: translation_coverage_ui ..........   Passed   29.36 sec
4/5 Test #55: theme_contrast ...................   Passed    9.16 sec
5/5 Test #56: high_contrast_ui .................   Passed   11.25 sec
100% tests passed out of 5
```

- **The test file really runs.** `high_contrast_ui_tests -functions` lists all nine functions, so moc sees the class.
- **Each fix reverted by this reviewer** makes its test fail. Files were restored afterwards and `git status` was clean:

```
B2, only the two Accessible.checked lines  FAIL 'accessibleState(follow).checked' returned FALSE
B2, only the grouping role                 FAIL Actual: Client, Expected: Grouping
N1, UiTextField / UiComboBox / UiButton / UiDialog, one at a time   FAIL (draws #dfe5ed, not controlBorder #858f9d)
N1, only the combo popup                   FAIL (same)
N2, Filmstrip                              FAIL Actual: 0, Expected: 2
N3, all three search terms                 FAIL 'choice->isVisible()' returned FALSE. (contrast)
N3, only the ThemePicker visible line      FAIL (same)
```

- **No fixed sleeps** in the added tests: every wait is a condition with a 10 s deadline. `pr_guard.py`: 0 errors.
- **Late accessibility activation** (temporary probe, not committed): "Follow system" reported checked at first, "Always on" after the click, and again after accessibility was switched off and on.

## File grant

- The `ui/` diff matches the handoff's list line for line: one token per site, plus the search matcher and two `visible:` expressions in `ui/SettingsDialog.qml`.
- The round 2 grant itself is recorded only in the implementer's handoff. The cycle document still limits `SettingsDialog.qml` to page registration lines and gives E6 none. **The lead should confirm the grant.**
- `git merge-tree` finds no conflict with `claude/a1-perf-enum`, `claude/a1-load-more`, `claude/safety-02`, `claude/rel-01-provenance` or `claude/b1-asset-ui`. `claude/f3-gps-handoff` conflicts in `CMakeLists.txt` only.

## Suggested answers to the open questions

1. **Tri-state choice:** not in this PR. Two choices cover 1.0; revisit if users ask for "Off".
2. Resolved.
3. **The user's own Windows contrast colours:** a later slice, with physical checks per theme.
4. **Readable `--window-size` error:** yes, one line on stderr, in B8.
5. **Text size segment:** yes, as a shared radio segment that also covers R2-3 and the view switch.
6. **Muted on pressed:** take the one-line guard in that same follow-up.
7. **Native message test:** yes, a small Windows-only follow-up.
8. **Large targets control:** a separate F053 follow-up.
9. **Remaining outlines:** grant the first group later, and keep finding 18 open until then.

## Not verified

- Hosted `viewer`, `folder_grid` and `input_ui` on this head, and so the two `PhotoGrid.qml` lines at run time.
- What Narrator, NVDA or Orca actually say. Only the `QAccessible` tree was checked, on the offscreen platform.
- Physical Windows contrast themes and GNOME high contrast (RUNBOOK).
- The full suite and the Docker build, which belong to the gate.
