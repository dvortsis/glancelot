pragma Singleton
import QtQuick

// The one source of UI design tokens. Colors are the active catalog family from ThemeManager (the `theme`
// context property); geometry, spacing, type and motion are fixed here so every surface shares them.
// The photo canvas background is deliberately not a theme token.
QtObject {
    // Color roles (project-defined; never hard-code product colors in components)
    readonly property bool dark: theme.dark
    // F053 high contrast: pure black/white text and surfaces, text-coloured borders and focus ring, no dimmed role. Every pair below
    // is checked at WCAG AAA (7:1 text, 3:1 borders) in both modes by input_ui_tests.
    // F052/F053 (E6): it follows the operating system (Windows high contrast; GNOME's high-contrast setting or a HighContrast GTK
    // theme) while the app runs, and Settings > Appearance > Palette can keep it on regardless (viewer.highContrast).
    readonly property bool systemHighContrast: theme.colors.systemHighContrast === true
    readonly property bool highContrastAlways: (typeof viewer !== "undefined" && viewer) ? viewer.highContrast === true : false
    property bool highContrast: highContrastAlways || systemHighContrast
    property bool largeTargets: (typeof viewer !== "undefined" && viewer && viewer.largeTargets) ? viewer.largeTargets : false
    readonly property color background: highContrast ? (dark ? "#000000" : "#ffffff") : theme.colors.background
    readonly property color surface: highContrast ? (dark ? "#0d0d0d" : "#ffffff") : theme.colors.surface
    readonly property color text: highContrast ? (dark ? "#ffffff" : "#000000") : theme.colors.text
    readonly property color muted: highContrast ? (dark ? "#e6e6e6" : "#1a1a1a") : theme.colors.muted
    readonly property color primary: highContrast ? (dark ? "#ffd400" : "#0030b0") : theme.colors.primary
    readonly property color textOnPrimary: highContrast ? (dark ? "#000000" : "#ffffff") : theme.colors.onPrimary // "on…" names would read as signal handlers
    readonly property color accent: highContrast ? primary : theme.colors.accent
    readonly property color border: highContrast ? (dark ? "#ffffff" : "#000000") : theme.colors.border // separators and quiet outlines
    // E6: the boundary of a field, button or card, 3:1 against background and surface in every family (WCAG 1.4.11).
    readonly property color controlBorder: highContrast ? border : (theme.colors.controlBorder || theme.colors.border)
    // Hover and pressed fills, and the preview placeholder tile, are mixed from the family's own surface and text (theme_contrast.hpp).
    readonly property color hover: highContrast ? (dark ? "#333333" : "#d9d9d9") : (theme.colors.familyHover || theme.colors.hover)
    readonly property color placeholder: highContrast ? hover : (theme.colors.placeholder || theme.colors.hover)
    readonly property color danger: highContrast ? (dark ? "#ff8a8a" : "#a00018") : theme.colors.danger
    // Derived roles
    readonly property color pressed: Qt.tint(hover, Qt.alpha(text, 0.08))
    readonly property color selection: Qt.alpha(primary, 0.18)
    readonly property color focusRing: text // distinct from primary, which marks selection and the current item
    readonly property color scrim: Qt.rgba(0, 0, 0, dark ? 0.6 : 0.4)
    readonly property real disabledOpacity: 0.4

    // Spacing ramp (4px base)
    readonly property int gapXxs: 2
    readonly property int gapXs: 4
    readonly property int gapSm: 8
    readonly property int gapMd: 12
    readonly property int gapLg: 16
    readonly property int gapXl: 24
    readonly property int gapXxl: 32

    // Geometry
    readonly property int radiusSmall: 4    // tags, swatches, thumbnails inside a cell
    readonly property int radiusControl: 8  // buttons, fields, rows, menus
    readonly property int radiusCard: 12    // cards, toasts
    readonly property int radiusLarge: 16   // dialogs
    readonly property int borderWidth: highContrast ? 2 : 1
    readonly property int focusWidth: highContrast ? 3 : 2
    // F053 large targets: controls and rows reach the 44 px touch minimum. E6: above 150 % text a line needs more than that, and they grow.
    readonly property int controlHeight: Math.max(largeTargets ? 44 : 32, Math.round(textBody * 1.6))
    readonly property int rowHeight: Math.max(largeTargets ? 44 : 28, Math.round(textBody * 1.4))
    readonly property int buttonWidth: largeTargets ? 44 : 32 // of a button with only an icon: it doesn't grow, so the bars hold as many as before
    readonly property int barHeight: largeTargets ? 60 : 48
    readonly property int iconSize: 16
    readonly property int glyphSize: Math.round(iconSize * (1 + Math.max(0, textScale - 1) / 2)) // an icon in a button grows half as much as the text

    // Typography & Accessibility (UI-SETTINGS-01 / UX-11)
    property real textScale: (typeof viewer !== "undefined" && viewer && viewer.textScale) ? viewer.textScale : 1.0
    property bool reducedMotion: (typeof viewer !== "undefined" && viewer && viewer.reducedMotion) ? viewer.reducedMotion : false

    // Type: one sans family for UI, one mono family for shortcuts; five sizes plus a display size
    readonly property string fontFamily: pick(["Geist", "SF Pro Display", "Helvetica Neue", "Switzer", "Segoe UI Variable Text", "Segoe UI", "Noto Sans"])
    readonly property string monoFamily: pick(["Geist Mono", "SF Mono", "JetBrains Mono", "Cascadia Mono", "Consolas", "DejaVu Sans Mono", "Noto Sans Mono"])
    readonly property int textCaption: Math.round(11 * textScale)
    readonly property int textSmall: Math.round(12 * textScale)
    readonly property int textBody: Math.round(13 * textScale)
    readonly property int textTitle: Math.round(15 * textScale)
    readonly property int textHeading: Math.round(20 * textScale)
    readonly property int textDisplay: Math.round(36 * textScale)

    // Motion: routine state changes only; reducedMotion zeroes animations
    readonly property int durationFast: reducedMotion ? 0 : 150
    readonly property int durationNormal: reducedMotion ? 0 : 200

    function pick(candidates) {
        const installed = Qt.fontFamilies()
        for (const name of candidates) if (installed.indexOf(name) >= 0) return name
        return Qt.application.font.family
    }
}
