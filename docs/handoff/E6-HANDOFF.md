# E6 handoff: high contrast follows the desktop, theme contrast minors, `--window-size` clamp

Slice E6 (first part), Phase 3 cycle 1 (`docs/handoff/PHASE3-CYCLE1-2026-11-12.md`). Branch `claude/e6-contrast`, one PR.

- **Base:** `bdef861e4c33f90d9e5de6496ea49ac088236506` (round 1, November 12, 2026). Round 2 merged `origin/main` at `aba84eb3d82b094ea78ea6cea0f52b8b4cfd68b7` in `14f7f5c` (no conflicts), so the merge base is now `aba84eb`. Not stacked.
- **Reviewed head:** `ed6eb4e` (`docs/verification/E6-REVIEW.md` on `claude/review-e6`, CHANGES REQUIRED). Round 2 is the fix diff `git diff 14f7f5c <tip>`.
- **Tip:** the PR head (this document is in the tip commit; the reviewer pins the SHA from the PR).
- **Round 2 (December 21, 2026)** was done by a local takeover session on the user's Windows PC (MSVC 2022, Qt 6.8.3 `msvc2022_64`), because the cloud session that wrote round 1 has ended.
- **ui-design-skills:** available. Round 2 loaded component-geometry (one 1 px border from one shared token), application-interface-design (state not by colour alone, semantics for assistive technology) and design-review (applied to the six regenerated `theme-picker-*.png`; result under "Screenshots"). Round 1 applied: application-interface-design (hierarchy, one choice per decision area, status not by colour alone, keyboard and screen-reader names), plus component-geometry and layout-spacing for the new row (existing `SettingRow`, `UiButton` segment and spacing tokens, no new geometry). Reviewed against the offscreen screenshots below at 1180x820 and 540x360.

## What changed

**F052/F053, native high-contrast detection (`src/app/system_contrast.hpp`, new, header-only).** Qt 6.8.3 has no contrast hint (checked: nothing in `QStyleHints`, `qnamespace.h` or `qpa/qplatformtheme.h`; `Qt::ContrastPreference` arrives in a later Qt), so the desktop is read natively:
- **Windows:** `SystemParametersInfoW(SPI_GETHIGHCONTRAST)` with `HCF_HIGHCONTRASTON`; the polarity of the active contrast theme from `GetSysColor(COLOR_WINDOW)` (Night sky, Aquatic, Dusk dark; Desert light). Live changes through a `QAbstractNativeEventFilter` on `WM_SETTINGCHANGE`+`SPI_SETHIGHCONTRAST`, `WM_SYSCOLORCHANGE` and `WM_THEMECHANGED`, coalesced by a zero-interval single-shot timer.
- **Linux/freedesktop:** `GTK_THEME` (`HighContrast`, `HighContrastInverse`, `…:dark`), GNOME's `org.gnome.desktop.a11y.interface high-contrast` (GNOME 42+) and the older `org.gnome.desktop.interface gtk-theme`. GSettings is resolved from `libgio-2.0.so.0` at run time with `QLibrary`, so nothing new is linked; every lookup goes through the schema source first (GSettings aborts on an unknown schema or key). Live changes through GSettings `changed::<key>` signals, which Qt's GLib event loop delivers on the GUI thread.
- **Everywhere:** a re-read on `QStyleHints::colorSchemeChanged`. The offscreen and minimal platforms report "no desktop" (deterministic tests on any developer machine); tests install a probe through `setSystemContrastProbeForTesting`.
- Reading is a system call or a few in-memory GSettings reads on the GUI thread; no decode, directory scan or network.

**Wiring without a header change (`src/app/theme_manager.cpp`).** `ThemeManager` owns a `SystemContrastWatch` child and emits `changed()` when the reading changes. `colors()` gains one non-colour key, `systemHighContrast`. `dark()` takes the Windows contrast theme's polarity while Mode is "Follow system"; an explicit Dark or Light wins; with no stated polarity (GNOME) the colour scheme decides as before. `include/glancelot/theme_manager.hpp` is unchanged (see the open questions).

**Override in the theme picker (`ui/ThemePicker.qml`).** A "High contrast" row leads the palette gallery: **Follow system** (default) or **Always on**, as a two-button segment like Text size. It writes the existing persisted `viewer.highContrast`, so "Reset appearance" and "Restore all" already clear it. The description says whether the desktop's setting is on, and while high contrast is on a note explains that the palette applies when it is off. Each button has an accessible name; the desktop state is in the first button's accessible description.

**Tokens (`ui/Theme.qml`).** No token renamed. `highContrast` = `highContrastAlways` (viewer) or `systemHighContrast` (desktop), both new read-only tokens. The existing AAA high-contrast set is unchanged and now applies in both cases.

**Theme contrast minors, through tokens (`src/app/theme_contrast.hpp`, new, header-only).** `ThemeManager::preview()` and `colors()` return the catalog roles byte-identical (branding; `themes` still checks slate-ice against `assets/brand/palette.json`) plus three derived roles:
- `controlBorder`: the catalog border mixed toward the family's text colour, in 1% sRGB steps, to the first mix that reaches 3:1 against both background and surface (WCAG 2.2 SC 1.4.11). Exposed as the new `Theme.controlBorder`. `Theme.border` keeps the brand value, because it draws decorative separators (which 1.4.11 exempts, as `theme_tests` already notes) and `grid_ui_tests` pins the top-bar edge and divider to it.
- `familyHover`: mixed from the family's own surface and text. It replaces the value of `Theme.hover` (same name), so hover, pressed and the grid and filmstrip "Loading preview"/"Preview unavailable" tiles follow the family. The catalog `hover` is one fixed blue-grey for all 40 families (UX audit finding 19).
- `placeholder`: a step stronger than `familyHover`, as the new `Theme.placeholder`.
- Neither fill lets text or muted text fall below 4.5:1, or the primary marker below 3:1.

The palette cards and their swatches draw `controlBorder`.

**`--window-size` (`app/main.cpp:296` only).** The value is validated, clamped to the window's screen `availableGeometry()` and the 540x360 minimum, and a clamp is reported on stderr (`Glancelot: --window-size 99999x99999 is outside the 540x360 minimum or the 800x800 screen area; using 800x800`). Malformed values never reach that line: B8's early parser (`app/startup_intent.cpp`) already refuses them with exit 2 and its `ArgumentError` record. The line keeps a backstop that prints to stderr and leaves the size alone. 99999x99999 now starts and quits in 1.4 s offscreen, where the audit measured more than 25 s.

## Round 2: review fixes

`docs/verification/E6-REVIEW.md` found two blocking items; the lead asked for four of the non-blocking ones in the same round and granted the files for exactly those edits.

- **B2, the high-contrast choice is exposed to screen readers (`ui/ThemePicker.qml`).** Both buttons are `Accessible.RadioButton`, `checkable`, with `Accessible.checked` bound to `selected`. Their row is an `Accessible.Grouping` named "High contrast". Narrator and Orca can now say which choice is selected. The existing "High contrast" source string is reused, so no new translatable string.
- **N1, control boundaries at 3:1 in the granted shared controls (audit finding 18).** One token per line, `Theme.border` to `Theme.controlBorder`, at the six granted sites:
  - `ui/UiTextField.qml` (rest state; hover keeps `Theme.muted`, focus keeps the focus ring);
  - `ui/UiComboBox.qml`, the field and its popup;
  - `ui/UiButton.qml`, the outline variant (the only variant that draws a border);
  - `ui/UiDialog.qml`;
  - the grid's filter field, `ui/PhotoGrid.qml:378` (an active filter keeps `Theme.primary`).

  Dark families change too, because their catalog border is 1.53–2.01:1, below 3:1. In high contrast `controlBorder` is `border`, so nothing changes there. Decorative separators keep `Theme.border`. Other `Theme.border` outlines outside the grant remain; see open question 9 before closing finding 18.
- **N2, `Theme.placeholder` is drawn.** The grid tile (`ui/PhotoGrid.qml:784`, also the folder and file tile) and the filmstrip tile (`ui/Filmstrip.qml:123`) draw `Theme.placeholder` instead of `Theme.hover`. A hovered grid or filmstrip cell and its loading tile no longer share one colour, and the muted "Loading preview…", "Preview unavailable" and extension labels keep 4.5:1 on it (guaranteed by `tintedFill`).
- **N3, Settings search finds the control (`ui/SettingsDialog.qml`).** The appearance matcher gains `rowMatches("High contrast", "Follow system Always on desktop")`, and the Palette heading and `ThemePicker` are shown for either match. Searching "contrast", "high contrast" or "follow system" now shows the control.
- **N5 (`docs/STARTUP-WINDOW-01-PLAN.md:25`).** The plan now states the clamp's actual behaviour and leaves two documented limitations:
  - several monitors: the clamp uses the window's screen at creation, normally the primary one;
  - frame size: the client size is clamped, not the outer frame.
- **Not changed:** N4 (muted on `pressed`; no muted text is drawn there), N6 (native message entry points), N7 and N8. See the open questions.

## Measured contrast, before and after (all 40 families)

From `theme_contrast_tests::derivedRolesMeetContrastInEveryVariant` (qInfo in the results file); minimum over the families unless a range is given.

| Pair | Light before | Light after | Dark before | Dark after |
| --- | --- | --- | --- | --- |
| Control boundary vs background and surface (`border`, then `controlBorder`) | 1.18 | 3.00–3.08 | 1.53 | 3.00–3.09 |
| Hover fill vs surface (`hover`) | 1.18 (one fixed colour) | 1.23 (per family) | 1.44 (one fixed colour) | 1.45 (per family) |
| Placeholder tile vs surface (`hover`, then `placeholder`) | 1.18 | 1.23 | 1.44 | 1.70 |
| Muted label on placeholder tile ("Loading preview") | 5.44 | 4.51 | 5.56 | 4.69 |
| Text on hover / placeholder | ≥10.2 | ≥4.5 asserted | ≥8.8 | ≥4.5 asserted |

Samples, computed from `assets/themes/catalog.json` with the same arithmetic as `theme_contrast.hpp` (8-bit sRGB mix in 1% steps, WCAG 2.2 luminance). Ratios are against the surface unless two are given (background / surface):

| Variant | `border` (separators) | `controlBorder` (fields, buttons, dialogs, cards) | `familyHover` (hover) | `placeholder` (preview tile) |
| --- | --- | --- | --- | --- |
| slate-ice light | `#DFE5ED` 1.27 | `#858F9D` 3.05 / 3.27 | `#E2E4E7` 1.27 | `#D7DADE` 1.40, muted 4.58 |
| slate-ice dark | `#33465A` 1.53 | `#637384` 3.64 / 3.04 | `#364350` 1.46 | `#404D5A` 1.71, muted 4.69 |
| graphite light | `#DEDEDE` 1.35 | `#8E8E8E` 3.03 / 3.28 | `#E5E5E5` 1.26 | `#D8D8D8` 1.43, muted 4.51 |
| graphite dark | `#474747` 1.75 | `#6A6A6A` 3.44 / 3.01 | `#3B3B3B` 1.45 | `#484848` 1.78, muted 4.95 |

All 80 variants are asserted by `theme_contrast_tests::derivedRolesMeetContrastInEveryVariant` (tokens) and by `high_contrast_ui_tests::sharedControlBordersReachThreeToOne` (borders as drawn).

In light themes, the placeholder can't be stronger than about 1.23–1.43:1 without taking the shared muted text below 4.5:1, because `muted` is one fixed colour across the catalog. The tile is identified by its label, so 1.4.11 doesn't require 3:1 for the fill.

## Screenshots (offscreen, generated)

In `docs/verification/E6/`:
- `app-themes-light.png`, `app-themes-dark.png`, `app-themes-high-contrast-light.png` and `app-themes-high-contrast-dark.png` come from the app. Run with `glancelot --no-resume --show-themes --theme-mode <mode> --window-size 1180x820 --screenshot …` on `QT_QPA_PLATFORM=offscreen:configfile=` with a 1600x1000 screen; high contrast is `{"schema":1,"highContrast":true}` in a disposable `GLANCELOT_CONFIG_DIR`.
- `theme-picker-*.png` come from `GLANCELOT_E6_UI_EVIDENCE=<dir> high_contrast_ui_tests`. That covers light, dark, "Always on" high contrast in both modes, and the *faked* desktop high contrast in both modes. Round 2 regenerated all six on this PC (Windows, software Quick backend), so the palette search field shows the `controlBorder` edge. Design review (design-review skill, all six images):
  - **Blocking or important:** none.
  - **Contrast:** the field edge is `controlBorder`, at 3:1 or better against surface and background in light and dark. In high contrast it is the 2 px text-colour edge, and the note text is legible.
  - **Consistency:** the field edge, the palette cards and the swatches now share one boundary token, and the radii are unchanged (field and buttons 8, cards 12, swatches 4).
  - **Hierarchy:** focus (text colour, 2–3 px) and the selected card (primary) still stand above the 1 px boundary, so the boundary does not outweigh the content.
  - **Polish, test-only:** in `theme-picker-always-high-contrast-light.png`, "Follow system" shows the hover fill. That is where an earlier test left the offscreen pointer, not a product state.
- `app-themes-*.png` are round-1 images. They were not regenerated in round 2, so the app's own fields still show the older `Theme.border` edge there.

Physical high contrast is **unverified**: Windows contrast themes, GNOME High Contrast, Narrator and Orca can't run in the cloud. `docs/E6-HIGH-CONTRAST-RUNBOOK.md` is the packet for the user, with a results table.

## Files changed (grant check)

Whole packet, `git diff --name-only aba84eb..HEAD` (`aba84eb` is the merge base after the round-2 merge of `main`):

```
CMakeLists.txt
app/main.cpp
cmake/E6Tests.cmake
docs/E6-HIGH-CONTRAST-RUNBOOK.md
docs/STARTUP-WINDOW-01-PLAN.md
docs/handoff/E6-HANDOFF.md
docs/verification/E6/app-themes-dark.png
docs/verification/E6/app-themes-high-contrast-dark.png
docs/verification/E6/app-themes-high-contrast-light.png
docs/verification/E6/app-themes-light.png
docs/verification/E6/theme-picker-always-high-contrast-dark.png
docs/verification/E6/theme-picker-always-high-contrast-light.png
docs/verification/E6/theme-picker-dark.png
docs/verification/E6/theme-picker-light.png
docs/verification/E6/theme-picker-system-high-contrast-dark.png
docs/verification/E6/theme-picker-system-high-contrast-light.png
src/app/system_contrast.hpp
src/app/theme_contrast.hpp
src/app/theme_manager.cpp
tests/high_contrast_ui_tests.cpp
tests/theme_contrast_tests.cpp
translations/glancelot_en_XA.ts
ui/Filmstrip.qml
ui/PhotoGrid.qml
ui/SettingsDialog.qml
ui/Theme.qml
ui/ThemePicker.qml
ui/UiButton.qml
ui/UiComboBox.qml
ui/UiDialog.qml
ui/UiTextField.qml
```

| Files | Grant | Status |
| --- | --- | --- |
| `ui/Theme.qml`, `ui/ThemePicker.qml`, `src/app/theme_manager.cpp` | E6 owns them (`docs/handoff/PHASE3-CYCLE1-2026-11-12.md`) | ok |
| `src/app/system_contrast.hpp`, `src/app/theme_contrast.hpp` | new header-only library files under `src/app/` | ok |
| `app/main.cpp` | only the `--window-size` line (`main.cpp:296`) | ok, one line |
| `CMakeLists.txt` | one `include(cmake/E6Tests.cmake)` line | ok |
| `cmake/E6Tests.cmake`, `tests/theme_contrast_tests.cpp`, `tests/high_contrast_ui_tests.cpp` | the packet's own test targets and files | ok; round 2 adds functions only, no CMake change |
| `translations/glancelot_en_XA.ts` | regenerate if strings change | ok (round 1; round 2 adds no source string) |
| `ui/UiTextField.qml`, `ui/UiComboBox.qml`, `ui/UiButton.qml`, `ui/UiDialog.qml`, `ui/PhotoGrid.qml:378` | lead's round-2 grant, N1: one token each | ok, `Theme.border` to `Theme.controlBorder` only |
| `ui/PhotoGrid.qml:784`, `ui/Filmstrip.qml:123` | lead's round-2 grant, N2 | ok, `Theme.hover` to `Theme.placeholder` only |
| `ui/SettingsDialog.qml` | lead's round-2 grant, N3: the search keyword | ok, matcher and the two `visible:` expressions |
| `docs/STARTUP-WINDOW-01-PLAN.md` | lead's round-2 grant, N5: line 25 | ok, one line |
| `docs/handoff/E6-HANDOFF.md`, `docs/E6-HIGH-CONTRAST-RUNBOOK.md`, `docs/verification/E6/*.png` | packet docs and evidence | ok |

Round 2 alone, `git diff --name-only 14f7f5c..HEAD`: the round-2 rows above plus `tests/high_contrast_ui_tests.cpp`, this handoff and the regenerated `docs/verification/E6/theme-picker-*.png`. Not touched: `include/glancelot/*`, `src/app/viewer_controller.*`, `ui/Main.qml`, `docs/WORK-QUEUE.yaml`, `.github/*`, `scripts/ci/*`, `scripts/lead-*`.

## Tests

New targets in `cmake/E6Tests.cmake` (one `include` line in the root `CMakeLists.txt`):
- `theme_contrast` (label `process`), 10 functions:
  - derived roles in all 80 variants, with catalog roles unchanged;
  - family-following hover;
  - the step search, and an incomplete palette;
  - live follow with no notification on an unchanged reading and no settings write;
  - polarity only in Follow-system mode;
  - watches end with their manager;
  - GTK theme names;
  - the native reading is safe here;
  - `--window-size` clamp to the screen and to 540x360, and an in-range size untouched;
  - malformed sizes refused (exit 2, no report).
- `high_contrast_ui` (label `ui`), 9 functions (5 from round 1, 4 from round 2), on the shipped QML loaded from source:
  - desktop high contrast on and off while running, in both modes, with AAA pairs and no preference written;
  - Windows polarity;
  - "Always on" by pointer, persisted and immune to desktop changes; "Follow system" by keyboard, handing control back;
  - tokens in all 80 variants as drawn;
  - card and swatch boundaries;
  - round 2, B2: the choice is a "High contrast" `Grouping` of two `RadioButton`s, both `checkable`, and `QAccessible` state `checked` follows the choice by pointer and by keyboard. The radio button keeps its accessible press action, and pressing it through `QAccessibleActionInterface` turns high contrast on (regression cover for the role change; it passes on the old role too);
  - round 2, N1: the text field, combo box, combo popup, outline button and dialog draw `controlBorder` at 3:1 or better against background and surface in all 80 variants, and at 7:1 or better in high contrast in both modes;
  - round 2, N2: the filmstrip's loading tiles draw `Theme.placeholder` (never `Theme.hover`) in light and dark, with muted at 4.5:1 or better on it;
  - round 2, N3: Settings search for "contrast", "High contrast" and "follow system" shows the control, and a query that matches nothing hides it.

Not covered by a test: the grid's filter field and grid tile (`PhotoGrid.qml:378`, `:784`). `PhotoGrid` needs the whole viewer harness of `grid_ui_tests`, which new tests may not extend. They are the same one-token changes as the tested `UiTextField` and `Filmstrip` lines.

### Fail-before evidence

Each fix was reverted in this worktree, the named functions were run, and the files were restored. QML is loaded from source, so QML reverts need no rebuild; the C++ revert rebuilt `glancelot` and `theme_contrast_tests`, and rebuilt them again after the restore.

**Round 2, QML reverted to `14f7f5c`** (`high_contrast_ui_tests.exe <function>`):

```
=== B2 ThemePicker.qml reverted to 14f7f5c: ui/ThemePicker.qml
FAIL!  : HighContrastUiTests::highContrastChoiceExposesItsSelectedState() Compared values are not the same
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 463ms
=== N1 Ui* borders reverted to 14f7f5c: ui/UiTextField.qml, ui/UiComboBox.qml, ui/UiButton.qml, ui/UiDialog.qml
FAIL!  : HighContrastUiTests::sharedControlBordersReachThreeToOne() 'border==h.token("controlBorder")' returned FALSE. (slate-ice light text field draws #dfe5ed, not controlBorder #858f9d)
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 600ms
=== ui/UiComboBox.qml reverted to 14f7f5c
FAIL!  : HighContrastUiTests::sharedControlBordersReachThreeToOne() 'border==h.token("controlBorder")' returned FALSE. (slate-ice light combo box draws #dfe5ed, not controlBorder #858f9d)
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 750ms
=== ui/UiButton.qml reverted to 14f7f5c
FAIL!  : HighContrastUiTests::sharedControlBordersReachThreeToOne() 'border==h.token("controlBorder")' returned FALSE. (slate-ice light outline button draws #dfe5ed, not controlBorder #858f9d)
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 567ms
=== ui/UiDialog.qml reverted to 14f7f5c
FAIL!  : HighContrastUiTests::sharedControlBordersReachThreeToOne() 'border==h.token("controlBorder")' returned FALSE. (slate-ice light dialog draws #dfe5ed, not controlBorder #858f9d)
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 594ms
=== N2 Filmstrip.qml tile reverted to 14f7f5c: ui/Filmstrip.qml
FAIL!  : HighContrastUiTests::previewTilesDrawThePlaceholderFill() Compared values are not the same
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 37957ms
=== N3 SettingsDialog.qml search reverted to 14f7f5c: ui/SettingsDialog.qml
FAIL!  : HighContrastUiTests::settingsSearchFindsHighContrast() 'choice->isVisible()' returned FALSE. (contrast)
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 38345ms
```

The whole-file B2 revert stops at the first compare, the group's role. So the selected state, the combo popup and the palette card were also reverted one line at a time (`high_contrast_ui_tests` rebuilt after the press-action check was added; the tip passes 11 of 11):

```
=== B2: only the two "Accessible.checked: selected" lines removed from ui/ThemePicker.qml
FAIL!  : HighContrastUiTests::highContrastChoiceExposesItsSelectedState() 'accessibleState(follow).checked' returned FALSE. ()
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 346ms
=== combo popup: only ui/UiComboBox.qml:83 back to Theme.border
FAIL!  : HighContrastUiTests::sharedControlBordersReachThreeToOne() 'border==h.token("controlBorder")' returned FALSE. (slate-ice light combo popup draws #dfe5ed, not controlBorder #858f9d)
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 359ms
=== palette card: only ui/ThemePicker.qml:128 back to card.preview.border
FAIL!  : HighContrastUiTests::paletteCardsUseTheFamilysControlBorder() Compared values are not the same
   Actual   (border->property("color").value<QColor>()): #ffdedede
   Expected (expected)                                 : #ff8e8e8e
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 360ms
```

The press-action assertion is regression cover. It passes with the old `Button` role as well, and shows that the `RadioButton` role still lets a screen reader activate the choice.

**Round 1, C++ reverted to the base `bdef861`** (`src/app/theme_manager.cpp` and `app/main.cpp`; rebuilt with `scripts/build.ps1`; `theme_contrast_tests.exe`). These are the derived-role and live-follow checks the review asked the implementer to show:

```
=== src/app/theme_manager.cpp and app/main.cpp reverted to bdef861; rebuilt with scripts/build.ps1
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
Totals: 6 passed, 6 failed, 0 skipped, 0 blacklisted, 65059ms
=== restored tip (rebuilt)
Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 6753ms
```

With the base `main.cpp`, `--window-size 99999x99999` does not finish within the test's 60 s (audit finding 16).

**Round 1, `ui/Theme.qml` reverted to `bdef861`** (`high_contrast_ui_tests.exe` with the four round-1 token functions):

```
FAIL!  : HighContrastUiTests::systemHighContrastIsFollowedWhileRunning() 'h.tokens->property("highContrast").toBool()' returned FALSE. ()
FAIL!  : HighContrastUiTests::systemHighContrastPolarityPicksTheTokenSet() Compared values are not the same
FAIL!  : HighContrastUiTests::pickerAlwaysOnOverridesAndFollowSystemReturns() 'h.tokens->property("highContrast").toBool()' returned FALSE. ()
FAIL!  : HighContrastUiTests::contrastTokensReachTheInterfaceInEveryFamily() 'h.token("controlBorder")==colorOf(palette, "controlBorder")' returned FALSE. (slate-ice light)
Totals: 2 passed, 4 failed, 0 skipped, 0 blacklisted, 113860ms
```

Passing on the base, as expected, because they test helpers or B8's parser rather than E6 behaviour: `raiseToContrastStopsAtTheFirstPassingMix`, `gtkThemeNamesAreRecognised`, `nativeReadingIsSafeHere` and `malformedWindowSizeIsRefused` (regression cover only). `paletteCardsUseTheFamilysControlBorder` fails with only the card border reverted (above).

### Targeted `ctest` on the round-2 code (this PC, Windows, MSVC 2022, Qt 6.8.3 `msvc2022_64`)

Build: `scripts/build-slot.ps1 -Branch claude/e6-contrast -Run { scripts/build.ps1 -BuildDir build-claude-e6 -QtRoot …\.tools\Qt\6.8.3\msvc2022_64 }`, exit 0. Then, in a build slot, `ctest --test-dir build-claude-e6 -R '^(theme_contrast|high_contrast_ui|themes|ui_settings|translation_coverage_ui|startup_window_geometry)$' --output-on-failure`:

```
1/6 Test  #6: startup_window_geometry ..........   Passed    0.09 sec
2/6 Test #18: themes ...........................   Passed    1.10 sec
3/6 Test #22: ui_settings ......................   Passed    5.96 sec
4/6 Test #48: translation_coverage_ui ..........   Passed   36.12 sec
5/6 Test #55: theme_contrast ...................   Passed    7.30 sec
6/6 Test #56: high_contrast_ui .................   Passed    5.84 sec
100% tests passed out of 6
Total Test time (real) =  56.73 sec
```

From the results files:

```
theme_contrast: QINFO derivedRolesMeetContrastInEveryVariant() light: border min 1.18 -> controlBorder 3.00..3.08; hover/surface min 1.18 -> 1.23; placeholder/surface min 1.23; muted/placeholder min 4.51
theme_contrast: QINFO derivedRolesMeetContrastInEveryVariant() dark: border min 1.53 -> controlBorder 3.00..3.09; hover/surface min 1.44 -> 1.45; placeholder/surface min 1.70; muted/placeholder min 4.69
theme_contrast: QINFO windowSizeIsClampedToTheScreen() 99999x99999 -> 800x800 in 2428 ms
theme_contrast:   Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 7231ms
high_contrast_ui: Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 5777ms
high_contrast_ui (rebuilt with the press-action check, all functions): Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 6322ms
```

No baseline failures in these six suites. Per the brief, `folder_grid` and `input_ui` were not run here (they fail on this PC for a folder-tree reason unrelated to E6; see the review), and the full suite is left to the PR's hosted `viewer` and Linux jobs.

The first round-2 build failed to link `high_contrast_ui_tests`: moc 6.8.3 printed "No relevant classes found" for the file, because a quoted `"image:` followed by a slash pair inside the raw QML string made it drop the class. The harness now assembles that URL (comment in the test), and moc and the link pass.

## Failure and cancellation cases covered

- No GIO, no schemas, or no key: no high contrast, and no abort (lookups go through the schema source first).
- Offscreen and minimal platforms read no desktop.
- A probe that returns the same state twice does not notify.
- A destroyed `ThemeManager` is never called (its watch leaves the registry in its destructor; `watchesEndWithTheirManager`).
- A burst of Windows messages is coalesced into one reading.
- Malformed and out-of-range `--window-size`.
- An incomplete palette passes through unchanged.
- Async rule: every reading is synchronous on the GUI thread, so there is no stale result to order. A later reading always replaces the earlier one in the same call.

## Decisions taken

1. **No header change; desktop state carried in `colors()` plus a child watch.** The alternative was new `Q_PROPERTY`s on `ThemeManager` (`systemHighContrast`, and a `contrast` preference). That is cleaner, but `include/glancelot/*` changes are an open question for the lead this cycle. A QML singleton registered from `theme_manager.cpp` was rejected: it would need Qt Qml in every target that compiles it, which means root CMake edits.
2. **The override is "Follow system" / "Always on" through the existing `viewer.highContrast`.** A third choice, "Off even when the desktop is on", needs a new persisted value. That means a header or a `viewer_controller` change, neither in this grant (open question 1). On Windows, apps are expected to honour the contrast theme, so the missing case is the rare one.
3. **The override row lives in `ThemePicker.qml`**, the only Settings file this slice owns. It sits under the existing "Palette" heading, because high contrast replaces the palette. A two-button segment rather than a combo box: it shows both choices at once, and `grid_ui_tests::auditEverySettingsPageAndChoiceMenu` counts exactly eight Settings menus.
4. **Linux through GSettings loaded at run time, not the XDG portal over QtDBus.** The portal (`org.freedesktop.appearance contrast`) would need `Qt6::DBus` linked into every target that compiles `theme_manager.cpp` (lead-owned root CMake). GSettings covers GNOME 42+ directly, and older GTK desktops through the theme name. KDE and Xfce have no standard flag: they get "Always on", recorded in the RUNBOOK.
5. **Windows polarity from `COLOR_WINDOW`, with the app's own AAA token set** rather than the contrast theme's exact system colours ("forced colours"). The existing set is checked at 7:1 and keeps the brand geometry. Mapping `COLOR_WINDOWTEXT`, `COLOR_HIGHLIGHT` and the rest is a possible follow-up (open question 3).
6. **`Theme.border` keeps the brand value; the 3:1 boundary is the new `Theme.controlBorder`.** Raising `border` itself was the alternative. It would darken every decorative separator, break `grid_ui_tests`' top-bar checks (pinned to the catalog border), and move away from the supplied palette. In round 1 only the palette cards drew it; round 2 moves the shared controls to it (N1).
7. **`Theme.hover` changes value, not name, to the family-derived fill.** This fixes finding 19 everywhere hover and the preview tiles are drawn, without touching `PhotoGrid.qml` or `Filmstrip.qml`; round 2 then moved their preview tiles to `Theme.placeholder` (N2). The target steps (1.25/1.45 for hover, 1.4/1.7 for the placeholder, light/dark) stay close to the current dark values and visibly above the light ones, within the 4.5:1 text guard.
8. **`--window-size`**: clamping is reported on stderr (useful to automation) and doesn't fail the run. Malformed input stays the early parser's exit 2 (B8's file, unchanged). The main.cpp backstop only prints.
9. **Native reading is skipped on the offscreen and minimal platforms**, so a developer whose desktop has high contrast on still gets deterministic tests; the platform paths are exercised by `nativeReadingIsSafeHere` and the RUNBOOK.
10. **Round 2, B2 in `ThemePicker.qml`, not in `UiButton`.** Mapping `selected` to `Accessible.checked` in the shared `UiButton` would also fix the Text size segment, but a selected button would then still be announced as a button, not as one choice of a group. Radio semantics fit a segment, and `UiButton` is outside the grant. The Text size segment is open question 5.
11. **Round 2, N1 covers dialogs and dark themes too.** The lead named dialogs. Dark catalog borders are 1.53–2.01:1, below 3:1, so the "keep dark unchanged unless it fails" rule moves them as well. Light borders go from a pale `#DFE5ED` to a mid grey `#858F9D` (slate-ice). That reads as a clear field edge without becoming the heaviest line on screen; focus (2 px, text colour) and an active filter (primary) still stand out above it.
12. **Round 2, N2 uses `Theme.placeholder` for every tile without a picture,** including folder and file tiles in the grid, because they share one rectangle. The glyphs on it are `Theme.text` and `Theme.muted`, both at 4.5:1 or better.
13. **Round 2, N3 keywords** are plain strings, like the other `rowMatches` entries, so search works on English terms only (unchanged behaviour); the visible label is the translated `qsTr("High contrast")`.
14. **Test harness:** `Filmstrip.qml` gets a `ListModel` named `filmstrip` from the harness document instead of a real `FilmstripModel`. That avoids adding sources to `cmake/E6Tests.cmake`. The Settings harness stubs `host` with the four helpers it calls. Missing `paneLayout` and `photoCanvas` members log warnings that do not affect search.

## Open questions for the lead

1. **Header delta for a full tri-state override.** Approving this, or moving it to `viewer_controller`, enables a third picker choice "Off" (honour the app's palette even when the desktop is in high contrast) and a non-colour key out of `colors()`. The delta, on `include/glancelot/theme_manager.hpp`:
   - `Q_PROPERTY(bool systemHighContrast READ systemHighContrast NOTIFY changed)`;
   - `Q_PROPERTY(QString contrast READ contrast WRITE setContrast NOTIFY changed)` with `"system" | "high" | "standard"`, persisted as `appearance.contrast` and replacing `viewer.highContrast` with a migration.
2. **Adopt `Theme.controlBorder` in the shared controls:** resolved in round 2 (N1 and N2 above, granted by the lead).
3. **Forced colours on Windows:** should a later slice map the user's own contrast theme colours (`GetSysColor`) instead of the app's black and white set? That is what Windows users of custom contrast themes expect, but it needs a physical check per theme.
4. **Early parser message:** malformed `--window-size` is reported as JSON on stdout with exit 2 (`app/startup_intent.cpp`, B8). Should B8 also print a human sentence on stderr?
5. **Text size segment** (`SettingsDialog.qml`): it has the same missing selected state as B2 had. A `UiButton` change (for example a `role: "radio"` variant mapping `selected` to `Accessible.checked`) would fix every segment; that needs a grant for `ui/UiButton.qml` and a check of its other `selected` users.
6. **N4, muted text on `Theme.pressed`** stays unguarded: 39 of 40 light families fall to 4.34–4.54:1. Nothing muted is drawn on `pressed` today. Adding `pressed` to `tintedFill`'s guard is a one-line follow-up.
7. **N6, native message entry points** (`nativeEventFilter`, the GSettings callback) still have no test; a Windows-only case with a synthetic `WM_SETTINGCHANGE` is described in the review.
8. **N8, large targets** still have no control in Settings (F053 follow-up).
9. **Finding 18 beyond the granted sites.** `Theme.border` still outlines these, all outside the grant:
   - *likely control or menu boundaries* (1.4.11 applies):
     - the folder-tree menus, `FolderTree.qml:816` and `:889`;
     - the `Main.qml` menus at `:1389` and `:1735`, and the content-mode segment outline at `:1686` (a hot file);
     - the metadata chip, `MetadataHud.qml:186`;
   - *containers, banners, badges and HUD panels*, which 1.4.11 does not require:
     - `AnimationBar.qml:29`;
     - `DeleteFlow.qml:242`, `:455`;
     - `Main.qml:1165`, `:1321`, `:2085`;
     - `MetadataHud.qml:88`, `:257`;
     - `PhotoGrid.qml:531`, `:843`, `:874`, `:994`, `:1024`;
     - `ShortcutCheatSheet.qml:250`, `:341`;
     - `TransferHud.qml:54`;
   - *separators* drawn with `color: Theme.border`, which keep the brand value.

   Closing finding 18 fully needs the first group moved to `controlBorder` in a later grant.

## Unverified

- Physical Windows contrast themes, GNOME High Contrast, KDE and Xfce behaviour, Narrator and Orca: see `docs/E6-HIGH-CONTRAST-RUNBOOK.md`. Round 2's radio semantics are checked through `QAccessible` offscreen; what Narrator and Orca actually announce (W8, L5) is still for the RUNBOOK.
- The grid's filter field and grid tile (round 2, `PhotoGrid.qml`) have no automated check (see "Tests").
- `lupdate` is not installed under `.tools/Qt` on this PC, so round 2 did not rerun it. Round 2 adds no source string (the group name reuses `ThemePicker`'s existing "High contrast"), and `translation_coverage_ui` passes.
- The Windows build compiles `system_contrast.hpp` with `<windows.h>`; the hosted `windows-2022` `viewer` job is the compile and test check (see the PR).
- The cloud's Qt is conda-forge's 6.8.3 build, because `download.qt.io` is blocked by this environment's network policy (aqt failed with a proxy 403). It's the same Qt version, but not the aqt archives the bootstrap script installs.
