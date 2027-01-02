# E6 review: high contrast follows the desktop, theme contrast minors, `--window-size` clamp (PR 25)

- **Verdict: CHANGES REQUIRED** (2 blocking findings, 8 non-blocking)
- **Reviewer:** fresh-context Opus reviewer on the user's Windows PC. This reviewer did not implement E6.
- **Reviewed head:** `ed6eb4e33b905c0bd7be09394cce9817653bcd4b` (`origin/claude/e6-contrast`, pinned after `git fetch` on December 17, 2026)
- **Base:** `bdef861e4c33f90d9e5de6496ea49ac088236506` (`git merge-base origin/main <head>`)
- **Diff reviewed:** `git diff bdef861 ed6eb4e` (23 files, +1190/-10), in a detached read-only worktree `.worktrees/review-e6`
- **`main` at review time:** `aba84eb3d82b094ea78ea6cea0f52b8b4cfd68b7`
- **ui-design-skills:** available. `application-interface-design`, `component-geometry`, `typography-ui` and `design-review` were loaded and applied (see "UI review").

## Summary

The detection code is careful and correct as far as it can be checked without a physical desktop.

- **Windows:** `SPI_GETHIGHCONTRAST`/`HCF_HIGHCONTRASTON`, polarity from `COLOR_WINDOW` luminance.
  - Live changes come through a native filter on `WM_SETTINGCHANGE`+`SPI_SETHIGHCONTRAST`, `WM_SYSCOLORCHANGE` and `WM_THEMECHANGED`, coalesced by a zero-interval timer.
- **Linux:** `GTK_THEME`, GNOME 42+ `a11y.interface high-contrast`, then `gtk-theme`.
  - GIO is resolved at run time, and every lookup goes through the schema source, so a missing schema or key can't abort.
- **Fallback:** offscreen, minimal, no GIO or no schema all mean "not high contrast". A `colorSchemeChanged` re-read happens everywhere. Watch lifetime is tied to the `ThemeManager`.

The contrast arithmetic reproduces exactly; my independent computation is below. Grants are respected, `guard` passes, the merge with `main` is clean, and hosted CI (including the Windows `viewer` full suite) is green on the head.

What blocks:
- The handoff was never finished: five placeholders, no fail-before evidence and no `ctest` output.
- The new high-contrast control shows which choice is selected only visually. The packet's own RUNBOOK (W8, L5) promises that a screen reader announces it, which the code can't deliver.

Two scope points the lead should not mark done (non-blocking here):
- The UX audit's finding 18, the light-theme control borders, is not yet visible in any shared control.
- The new setting can't be found through Settings search.

## Findings

### Blocking

**B1. The handoff is incomplete: the pre-handoff checklist items are placeholders.** `docs/handoff/E6-HANDOFF.md` on the branch:
- line 5: `BASE_PLACEHOLDER`
- `SAMPLES_PLACEHOLDER` (after the contrast table)
- `GRANT_PLACEHOLDER` ("Files changed (grant check)")
- `FAILBEFORE_PLACEHOLDER` and `CTEST_PLACEHOLDER` ("Tests")

AGENTS.md requires actual output for each of them. `guard` doesn't detect this.

*Fix:* fill them in with actual output:
- base `bdef861e4c33f90d9e5de6496ea49ac088236506`;
- `git diff --name-only bdef861..<tip>` against the cycle grants (the list matches; see "Grants" below);
- fail-before evidence for each new assertion. The reviewer's evidence below can be cited, but the implementer must show its own for the derived-role and live-follow checks;
- the `theme_contrast` and `high_contrast_ui` `ctest` output;
- the samples, or delete that line.

Also note the following:
- `malformedWindowSizeIsRefused` passes on the base, because it tests B8's existing parser. It is regression cover, not fail-before evidence for this packet.

**B2. The High contrast segment does not expose which choice is selected to screen readers.**
- Where: `ui/ThemePicker.qml:45-58`, together with `ui/UiButton.qml:40`, which maps only `checked` to `Accessible.checked`.
- The two `UiButton`s use `selected`, which is drawn as a fill and a primary underline but never reaches the accessibility tree.
- So Narrator or Orca reads "High contrast: follow system, button" and "High contrast: always on, button", with no state.
- This blocks on three grounds:
  - The new control signals its selected state only visually. The application-interface-design rule is that state is not conveyed by colour alone, and WCAG 4.1.2 requires that state is exposed.
  - The packet's own RUNBOOK promises "the selected one as selected or pressed" (W8, L5), which the code can't deliver.
  - The fix is small and inside the grant.
- This is not a claim that the NVDA and Orca trials are in scope: the queue row defers those to Phase 4.

*Fix, inside E6's grant (`ThemePicker.qml`):*
- On both buttons, add `Accessible.role: Accessible.RadioButton`, `Accessible.checkable: true` and `Accessible.checked: selected`.
- On `contrastChoice`, add `Accessible.role: Accessible.Grouping` and `Accessible.name: qsTr("High contrast")`.
- Add an assertion to `high_contrast_ui_tests` that `QAccessible::queryAccessibleInterface(always)->state().checked` follows the choice. Offscreen, `QAccessible::setActive(true)` may be needed first.
- Regenerate `glancelot_en_XA.ts` if a string is added.

The same gap exists in the pre-existing Text size segment (`SettingsDialog.qml`). That is outside this grant; the lead may want it fixed in the shared `UiButton` instead, by mapping `selected` to `Accessible.checked`. Changing `UiButton` would also satisfy this finding if the lead grants it.

### Non-blocking

**N1. Audit finding 18 is not closed for any shared control.**
- `controlBorder` reaches 3:1 in all 80 variants, but only the palette cards and swatches draw it (`ThemePicker.qml:119,149`).
- Text fields, combo boxes, outline buttons and dialogs still draw `Theme.border`, at 1.18–1.30:1 in light themes:
  - `ui/UiTextField.qml:27`;
  - `ui/UiComboBox.qml:33` and `:83`;
  - `ui/UiButton.qml:76`;
  - `ui/UiDialog.qml:50`;
  - `ui/PhotoGrid.qml:378`.
- The handoff is open about this (open question 2), and those files are outside E6's grant.
- *Lead:* do not record the queue row's "light-theme border … contrast" outcome as delivered. Either grant the six one-token edits in this PR or open a follow-up slice.

**N2. `Theme.placeholder` is defined but drawn nowhere** (`ui/Theme.qml:30`).
- The preview tiles still draw `Theme.hover` (`PhotoGrid.qml:784`, `Filmstrip.qml:123`).
  - So the placeholder figures in the handoff's table (1.70:1 dark, 1.23–1.43 light) describe a token that is not on screen.
  - What changed on screen is that the tile now follows the family (finding 19 is fixed), at 1.23–1.27:1 against the surface in light themes (was 1.18) and 1.45–1.50 in dark themes (was 1.44–1.68).
- A hovered grid cell and its loading tile still share one colour.
- *Fix:* either have the lead grant the two `PhotoGrid`/`Filmstrip` token changes (open question 2), or drop the token until it is used.

**N3. Settings search hides the new control.**
- `ui/SettingsDialog.qml:337` shows `ThemePicker` only when `rowMatches("Palette", "Themes and color palettes")`. The appearance-section matcher (`:113-116`) has no "High contrast" entry.
- So searching Settings for "contrast" or "high contrast" shows no results, and the only high-contrast control in the app is hidden.
- The fix is outside E6's grant (cycle rule: `SettingsDialog.qml` takes page registration lines only). *Lead:* add `|| rowMatches("High contrast", "Follow system Always on desktop")` to the appearance matcher, and the same term to the `ThemePicker` and `SectionLabel` `visible:` expressions.

**N4. Muted text on `Theme.pressed` changes across the 4.5:1 line, and no test guards it.**
- `pressed = Qt.tint(hover, alpha(text, 0.08))`. `tintedFill` guards muted text on the hover fill (≥5.04 light) but not on the pressed tint.
- Light themes fall from 4.65–4.72 (all 40 pass) to 4.34–4.54 (39 of 40 below 4.5).
- Dark themes rise from 4.46 (all 40 below 4.5) to passing in 39 of 40.
- No muted *text* is drawn on `pressed` today:
  - `UiButton`'s label uses `Theme.text`;
  - `UiComboBox`'s muted item is the chevron icon, a graphic that needs 3:1 and gets 4.34.
- So there is no visible failure now.
- *Fix (recommended):* include `pressed` in the guard, by checking `mix(candidate, text, 0.08)` against `muted` in `tintedFill`, or at least assert muted/pressed ≥ 3:1 in `contrastTokensReachTheInterfaceInEveryFamily`, so that a future muted label on a pressed row can't regress silently.

**N5. `--window-size` clamp: edge cases** (`app/main.cpp:296`). The clamp is correct for its main purpose: 99999x99999 no longer hangs, a value below the minimum becomes 540x360, and an in-range size is untouched. Edge cases:
- **(a) Multiple monitors.** It clamps to `window->screen()` at creation, normally the primary screen, before `recoverStartupPlacement` and the resume restore run. A size meant for a larger secondary monitor is therefore clamped to the primary screen's work area. This is acceptable for an automation option; it should be documented in `--help` or BUILDING.md.
- **(b) Frame margins.** The *client* size is clamped to `availableGeometry()`, so on a decorated window the outer frame exceeds the work area by the title bar and borders.
  - *Suggested:* after `window->create()`, subtract `window->frameMargins()` from the area before clamping, as `recoverStartupPlacement` already does for its minimum.
- **(c) Superseded plan.** `docs/STARTUP-WINDOW-01-PLAN.md:25` says the requested size "may be clamped only when wholly offscreen". The audit (finding 16) and this queue row supersede that. The lead may want a note in that plan.
- **(d) Unreachable backstop.** The malformed-input branch in `main.cpp` can't be reached, because `app/startup_intent.cpp:129-132` exits 2 first, and it is untested. That's fine as a backstop.
- **(e) 800x800 offscreen default.** The offscreen platform's default screen is 800x800, so any offscreen launch with a width or height over 800 is now clamped and prints a stderr line. I checked every `--window-size` caller on the head and on `origin/main`; none is size-dependent:
  - `tests/recovery_startup_tests.cpp` tests only the parser;
  - `scripts/verify-folder-grid.py` uses 1180x780, but asserts no size-dependent value and runs by hand;
  - `tools/perf/replay.py` and `tools/platform/package_smoke.py` run on native platforms (`windows`/`xcb`);
  - `docker/start.py` sizes the window inside its own Xvfb desktop.

**N6. The live-change entry points themselves are untested.**
- The tests drive changes through `setSystemContrastProbeForTesting`. Neither of these is exercised:
  - the message selection in `SystemContrastWatch::nativeEventFilter` (`system_contrast.hpp:215-227`);
  - the GSettings `changed::` callback.
- *Suggested:* a Windows-only case that installs a fake probe, calls `watch.nativeEventFilter("windows_generic_MSG", &msg, nullptr)` with a `WM_SETTINGCHANGE`/`SPI_SETHIGHCONTRAST` `MSG`, and `QTRY_VERIFY_WITH_TIMEOUT`s the change callback. A second case would check that an unrelated `WM_SETTINGCHANGE` (another `wParam`) schedules nothing.
- Physical Windows contrast themes, GNOME, Narrator and Orca remain **unverified**: `docs/E6-HIGH-CONTRAST-RUNBOOK.md`. This reviewer did not toggle the PC's contrast setting.

**N7. `systemContrastOf()` finds the watch by object name on every `dark()`/`colors()` call** (`system_contrast.hpp:267-272`).
- It is correct (direct children only, `dynamic_cast` checked) and cheap at the current call rate.
- A member pointer would be clearer once the header delta in open question 1 is approved. No change needed now.

**N8. Large targets still have no control.**
- `docs/F053-PLAN.md` says high contrast and large targets were "switches in Settings → Appearance", but neither existed at the base (they appear to have been lost in an earlier integration).
- E6 restores a control for high contrast only; `viewer.largeTargets` remains reachable only by editing `settings.json`.
- This is out of E6's scope. Recorded for the lead's F053 follow-up.

## Correctness notes (checked, no finding)

- **Windows detection:** `HIGHCONTRASTW` is initialised with `cbSize`, and `HCF_HIGHCONTRASTON` is tested.
  - Polarity uses the WCAG relative luminance of `COLOR_WINDOW` with a 0.18 cut, which is correct for Night sky, Aquatic and Dusk (dark) and for Desert (light).
  - `<windows.h>` is included last with `NOMINMAX`/`WIN32_LEAN_AND_MEAN`, and the hosted MSVC build compiles it.
  - The filter type is `windows_generic_MSG`, which is what Qt's window procedure passes, and it returns `false`, so it never swallows a message.
- **Polarity:** the contrast theme's own polarity decides in "Follow system" mode, and an explicit Dark or Light still wins (`systemHighContrastPolarityAppliesInFollowSystemModeOnly`).
  - What Qt 6.8.3's `colorScheme()` reports while Windows high contrast is on was not checked here (unverified). With a stated polarity it no longer matters in "Follow system" mode.
- **Native title bar:** it already falls back to system colours under `SPI_GETHIGHCONTRAST` (`native_title_bar.hpp:70`). It re-applies on `ThemeManager::changed` (`native_title_bar.hpp:93`), which E6 now emits on a live toggle.
- **Linux:** the `changed` callback signature matches GSettings' `(GSettings*, gchar*, gpointer)`. The handler is disconnected and the object unreferenced in the destructor. The `QLibrary` is never unloaded, so the resolved pointers stay valid.
- **Stale results:** every reading is synchronous on the GUI thread, and `refresh()` notifies only on a changed reading. There is no async result to order, so the generation rule does not apply.
- **Settings:** following the desktop writes nothing (`systemHighContrastIsFollowedLive` and the UI test check `settings.json`). "Always on" persists through the existing `viewer.highContrast`, which "Reset appearance" and "Restore all" already clear (`settings_file.cpp:469,491`).
- **`colors()` gains a non-colour key** (`systemHighContrast`). The only C++ consumer, `titleBarColors`, reads named roles, and no QML or C++ code iterates the map (checked on the head and on `origin/main`).
- **Catalog roles** are returned byte-identical, and `themes`/branding checks still hold. The derived roles are added beside them.
- **No fixed sleeps:**
  - Every wait in the new tests is `QTRY_*_WITH_TIMEOUT(…, 10000)` or `QProcess::waitForFinished(60000)`.
  - There is no `qWait` or `sleep`, and `guard` passes.
  - The one zero-interval `QTimer` in `SystemContrastWatch` is production coalescing, not a test wait.

## Contrast, computed independently from `assets/themes/catalog.json`

The reviewer's own script reproduces `theme_contrast.hpp`: 8-bit sRGB mix, 1% steps, WCAG 2.2 relative luminance. Minimum–maximum over the 40 families:

| Pair | Light | Dark | Requirement |
| --- | --- | --- | --- |
| `border` vs background/surface (base) | 1.18–1.30 | 1.53–2.01 | 3:1 for a control boundary (1.4.11) |
| `controlBorder` vs background and surface | 3.00–3.08 | 3.00–3.09 | 3:1, met |
| text / `familyHover` | 10.20–13.10 | 9.02–9.92 | 4.5:1, met |
| muted / `familyHover` | 5.04–5.23 | 5.48–6.27 | 4.5:1, met |
| muted / `placeholder` | 4.51–5.23 | 4.69–5.37 | 4.5:1, met (token not drawn, N2) |
| primary / `familyHover` | 3.04–8.83 | 4.89–7.51 | 3:1, met |
| danger / `familyHover` | 6.14–6.37 | 5.96–6.82 | 4.5:1, met |
| text / `pressed` | 8.91–11.24 | 7.24–7.99 | 4.5:1, met |
| muted / `pressed` | 4.34–4.54 (base 4.65–4.72) | 4.40–5.04 (base 4.46–4.47) | no muted text drawn there (N4) |
| `familyHover` / surface | 1.23–1.27 (base 1.18) | 1.45–1.50 (base 1.44–1.68) | none (state fill) |
| muted / surface (picker description and note) | 6.42 | 8.02–9.33 | 4.5:1, met |

High-contrast set (unchanged): the existing AAA pairs and the new ones checked by `checkHighContrastPairs` hold. `controlBorder` = `border` (7:1+), and `placeholder` = `hover`, with muted at 4.5:1 or better.

## UI review (application-interface-design, component geometry, typography)

Screenshots reviewed: `docs/verification/E6/theme-picker-light.png` and `theme-picker-system-high-contrast-dark.png`.

What works:
- **Geometry:** the new row reuses `SettingRow` and the same quiet `UiButton` segment as Text size (same spacing token `gapXs`, control height, selection fill plus primary underline). It adds no geometry.
- **Hierarchy and typography:** label, then description, then the two choices. The conditional note uses `textSmall` in muted, with 6.42:1 or better against the surface.
- **Discoverability of the default:** the default "Follow system" is first, and the description states the desktop's current setting in words, not by colour.
- **Note placement:** the note explains why palette choices have no effect while high contrast is on. That is the right call, rather than disabling 40 cards.
- **Cards and swatches:** they now meet 3:1 in every family.

What needs work:
- **Selected state:** missing from the accessibility tree (B2).
- **Discoverability through search:** the control is hidden by Settings search (N3).
- **Placement:** placing a contrast control under the "Palette" heading is defensible (decision 3), but a future accessibility section would be a more natural home. No change requested.

Checked with nothing to report:
- **Component geometry:** controls and radii come from shared tokens (control 8, card 12, swatch 4) via the canonical `UiButton`, `SettingRow` and card. There is no one-off geometry, and control heights match the neighbouring Text size row.
- **Typography:** Geist Sans; label and description in the existing `SettingRow` styles; the note in `textSmall`, wrapping and unclipped at 640 px.
- **Layout at 540x360:** not reviewed, because the queue row defers it to Phase 4.

## Grants and hot files

`git diff --name-only bdef861..ed6eb4e` against `docs/handoff/PHASE3-CYCLE1-2026-11-12.md`:

| File | Grant | Status |
| --- | --- | --- |
| `ui/Theme.qml`, `ui/ThemePicker.qml`, `src/app/theme_manager.cpp` | E6 owns them | ok |
| `src/app/system_contrast.hpp`, `src/app/theme_contrast.hpp` | new library files under `src/app/` | ok. Header-only, so nothing is added to the source lists |
| `app/main.cpp` | "E6 changes only the `--window-size` line (`main.cpp:296`)" | ok, one line |
| `CMakeLists.txt` | one `include(cmake/E6Tests.cmake)` line | ok |
| `cmake/E6Tests.cmake`, `tests/theme_contrast_tests.cpp`, `tests/high_contrast_ui_tests.cpp` | new per-feature test files and targets | ok |
| `translations/glancelot_en_XA.ts` | regenerate if strings change | ok (10 new sources) |
| `docs/handoff/E6-HANDOFF.md`, `docs/E6-HIGH-CONTRAST-RUNBOOK.md`, `docs/verification/E6/*.png` | packet docs | ok |

Untouched, as required:
- `ui/Main.qml`;
- `src/app/viewer_controller.*`;
- `include/glancelot/*` (the header delta is correctly raised as open question 1 instead);
- `docs/WORK-QUEUE.yaml`;
- `.github/*` and `scripts/ci/*`.

`python scripts/ci/pr_guard.py --base bdef861 --head-ref HEAD`: `pr_guard: code=True, 0 error(s)`.

## Merge with `main`

`git merge-tree --write-tree origin/main ed6eb4e`: exit 0, tree `7f156b6adab177e34e13ee37c238fc66140a0c48`, **no conflicts**.
- `main` has not changed any of the packet's files since the base: `Theme.qml`, `ThemePicker.qml`, `theme_manager.cpp`, `main.cpp`, `SettingsDialog.qml`, `glancelot_en_XA.ts` and `theme_tests.cpp` all show an empty `git diff --stat bdef861 origin/main`.
- `main` has no assignment to `Theme.highContrast` and no iteration over `theme.colors`, so the new OR binding and the extra key are safe there too.

## Fail-before evidence (reviewer's deliberate local reverts)

In the review worktree I reverted each piece of the change, ran the packet's tests, and restored the files afterwards. The worktree ended clean at `ed6eb4e`.

1. **`ui/Theme.qml:16` back to the base binding** (`viewer.highContrast` only). `Theme.qml` is loaded from the source tree, so no rebuild was needed. `high_contrast_ui_tests.exe`:
   ```
   FAIL!  : HighContrastUiTests::systemHighContrastIsFollowedWhileRunning() 'h.tokens->property("highContrast").toBool()' returned FALSE. ()
   FAIL!  : HighContrastUiTests::systemHighContrastPolarityPicksTheTokenSet() Compared values are not the same
   FAIL!  : HighContrastUiTests::pickerAlwaysOnOverridesAndFollowSystemReturns() 'h.tokens->property("highContrast").toBool()' returned FALSE. ()
   PASS   : HighContrastUiTests::contrastTokensReachTheInterfaceInEveryFamily()
   PASS   : HighContrastUiTests::paletteCardsUseTheFamilysControlBorder()
   Totals: 4 passed, 3 failed, 0 skipped, 0 blacklisted, 114944ms
   ```
2. **`Theme.hover` back to `theme.colors.hover`.** `high_contrast_ui_tests.exe contrastTokensReachTheInterfaceInEveryFamily`:
   ```
   FAIL!  : HighContrastUiTests::contrastTokensReachTheInterfaceInEveryFamily() 'h.token("hover")==colorOf(palette, "familyHover")' returned FALSE. (slate-ice light)
   Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 369ms
   ```
3. **`app/main.cpp` and `src/app/theme_manager.cpp` back to the base `bdef861`.** I rebuilt only `glancelot` and `theme_contrast_tests` (15 steps), then ran `theme_contrast_tests.exe`:
   ```
   FAIL!  : ThemeContrastTests::derivedRolesMeetContrastInEveryVariant() 'border.isValid() && hover.isValid() && placeholder.isValid()' returned FALSE. (slate-ice light missing derived role)
   FAIL!  : ThemeContrastTests::hoverFollowsTheFamily() 'slate.value("familyHover")!=graphite.value("familyHover")' returned FALSE. ()
   PASS   : ThemeContrastTests::raiseToContrastStopsAtTheFirstPassingMix()
   FAIL!  : ThemeContrastTests::systemHighContrastIsFollowedLive() Compared values are not the same
   FAIL!  : ThemeContrastTests::systemHighContrastPolarityAppliesInFollowSystemModeOnly() '!manager.dark()' returned FALSE. ()
   FAIL!  : ThemeContrastTests::watchesEndWithTheirManager() Compared values are not the same
   PASS   : ThemeContrastTests::gtkThemeNamesAreRecognised()
   PASS   : ThemeContrastTests::nativeReadingIsSafeHere()
   FAIL!  : ThemeContrastTests::windowSizeIsClampedToTheScreen() 'huge.finished' returned FALSE. ()
   PASS   : ThemeContrastTests::malformedWindowSizeIsRefused()
   Totals: 6 passed, 6 failed, 0 skipped, 0 blacklisted, 64383ms
   ```
   With the base `main.cpp`, `--window-size 99999x99999` does not finish within the test's 60 s, which reproduces audit finding 16.

What these runs show, and what they leave untested:
- **Passing on the base, as expected.** These test helpers or B8's parser, not E6 behaviour:
  - `raiseToContrastStopsAtTheFirstPassingMix`;
  - `gtkThemeNamesAreRecognised`;
  - `nativeReadingIsSafeHere`;
  - `malformedWindowSizeIsRefused`.
- **Not reverted, because it needs a QML module rebuild:** `paletteCardsUseTheFamilysControlBorder`. Its assertion compares the card border with `preview(...).controlBorder`, a role that does not exist on the base, so it cannot pass there.

## Build and targeted tests (this PC, Windows, MSVC 2022, Qt 6.8.3 msvc2022_64)

- **Build:** `scripts/build-slot.ps1 -Branch review-e6 -Run { scripts/build.ps1 -BuildDir build-review-e6 -QtRoot …\.tools\Qt\6.8.3\msvc2022_64 }` built all 848 steps with exit code 0.
- **Targeted suites:** build slot, `ctest --test-dir build-review-e6 -R "^(theme_contrast|high_contrast_ui|themes|ui_settings|translation_coverage_ui|recovery_startup|startup_window_geometry)$" --output-on-failure`:

```
1/7 Test  #6: startup_window_geometry ..........   Passed    0.09 sec
2/7 Test #18: themes ...........................   Passed    0.86 sec
3/7 Test #22: ui_settings ......................   Passed    1.75 sec
4/7 Test #41: recovery_startup .................   Passed    0.76 sec
5/7 Test #48: translation_coverage_ui ..........   Passed   24.31 sec
6/7 Test #55: theme_contrast ...................   Passed    5.46 sec
7/7 Test #56: high_contrast_ui .................   Passed    3.89 sec

100% tests passed out of 7
Total Test time (real) =  37.13 sec
```

From `theme_contrast-results.txt`:
```
QINFO  : ThemeContrastTests::derivedRolesMeetContrastInEveryVariant() light: border min 1.18 -> controlBorder 3.00..3.08; hover/surface min 1.18 -> 1.23; placeholder/surface min 1.23; muted/placeholder min 4.51
QINFO  : ThemeContrastTests::derivedRolesMeetContrastInEveryVariant() dark: border min 1.53 -> controlBorder 3.00..3.09; hover/surface min 1.44 -> 1.45; placeholder/surface min 1.70; muted/placeholder min 4.69
QINFO  : ThemeContrastTests::windowSizeIsClampedToTheScreen() 99999x99999 -> 800x800 in 1693 ms
Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 5397ms
```
`high_contrast_ui-results.txt`: `Totals: 7 passed, 0 failed, 0 skipped, 0 blacklisted, 3785ms`.

**Budget suites.** The gate lock was free (`gate-lock.ps1 -Status`: free, 0 build slots held). I ran them under `gate-lock.ps1 -Run`: `ctest -R "^(input_ui|folder_grid)$"`.

```
1/2 Test #12: folder_grid ......................***Failed  364.02 sec
2/2 Test #13: input_ui .........................***Timeout 240.04 sec
```

- **`folder_grid`:** `Totals: 70 passed, 4 failed, 4 skipped`. The failures:
  - `treeRowClickEnterAndChevron` (`grid_ui_tests.cpp:1372`)
  - `mixedTilesFolderEntryAndParentNavigation` (`:1511`)
  - `deleteBrowsingFolderFromTreeVisitsNearestAncestor` (`:2417`)
  - `deleteSelectionKeyResolution` (`:2757`)

  Every one is a folder-tree `currentRow() >= 0` or `treeRow(...) >= 0` check.
- **`input_ui`:**
  - The same signature fails in `treeDeleteKeyMatchesItsMenuOnARoot` (`input_ui_tests.cpp:338`), `treeTrashRowRunsTheDeleteCommandOnTheCursorFolder` (`:362`) and `treeTrashAndDeleteKeyShareBusyEligibility` (`:419`).
  - Each of these waits out its timeout, so the suite hit its 240 s limit after `gridMenuNamesItsTargetAndOpensFromTheKeyboard`.
  - The existing F053 AAA test, `highContrastIsAAAAndLargeTargetsReachFortyFourPixels`, **passed**.
- **Rerun once** (AGENTS.md budget rule), under the gate lock, only the failing functions:
  ```
  input_ui_tests.exe treeDeleteKeyMatchesItsMenuOnARoot treeTrashRowRunsTheDeleteCommandOnTheCursorFolder
    FAIL!  : ... 'h.folders.currentRow() >= 0' returned FALSE.  (both)   Totals: 2 passed, 2 failed
  grid_ui_tests.exe treeRowClickEnterAndChevron deleteSelectionKeyResolution
    FAIL!  : ... currentRow()/treeRow >= 0 returned FALSE.  (both)        Totals: 2 passed, 2 failed
  ```

**Attribution: not E6.** The failures are deterministic on this PC, but E6 does not cause them:
- They are all in the folder-tree model, which E6 doesn't touch.
- The hosted `windows-2022` `viewer` job ran the budget suites on this exact head (run 43327712408, job 131565366856) and passed both:
  ```
  2/7 Test #12: folder_grid ......................   Passed  185.62 sec
  3/7 Test #13: input_ui .........................   Passed   68.34 sec
  100% tests passed, 0 tests failed out of 7
  ```

The cause on this PC is **unverified**: no base build was run here for comparison. The lead should triage it before relying on a local `folder_grid` or `input_ui` result for any packet.

## Hosted CI on the head

Run 43327712408: `guard`, `core (ubuntu-24.04)`, `core (windows-2022)`, `viewer` (36m53s, full suite with MSVC) and `ci-ok` all pass.
