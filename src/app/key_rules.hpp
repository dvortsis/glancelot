#pragma once
// IN-01: which shortcut a key press means, on any keyboard layout. This is the one place for the rule. Recording, keyStep() and saved
// shortcuts use it, and what it answers is always one of the combinations that Qt tries for that press, so the shortcut fires.
// What works, what falls back and why: docs/decisions/2026-12-31-keyboard-layouts.md.
//  1. A key is named by the character that it types. Shift is part of the name only when it isn't used up by the character: with a
//     letter that has capitals, and with keys that type nothing (F5, Right, Space). Shift+1 is "!" on a US keyboard and "1" on a French one.
//  2. AltGr is Ctrl+Alt on Windows. A character typed with it is that character. Left Ctrl with left Alt stays Ctrl+Alt and the key, and so
//     does AltGr with a key on which it types nothing.
//  3. A letter that isn't Latin is named by the Latin letter on the same key if the layout offers one, so a shortcut goes on working when
//     the layout is switched.
// Only public Qt. The caller passes what Qt tries for the press.
#include <QChar>
#include <QKeySequence>
#include <QList>
#include <QString>

namespace glancelot::keys {
enum class System { Windows, Linux };
#ifdef Q_OS_WIN
inline constexpr System kThisSystem = System::Windows;
#else
inline constexpr System kThisSystem = System::Linux;
#endif
inline constexpr Qt::KeyboardModifiers kShortcutModifiers = Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier;
inline constexpr Qt::KeyboardModifiers kCtrlAlt = Qt::ControlModifier | Qt::AltModifier;
// QKeyEvent::nativeModifiers() of Qt's Windows plugin: AltRight of WindowsNativeModifiers in its qwindowskeymapper.h, which isn't installed.
// No offscreen test sees the plugin's own value, so look there again with a new Qt.
inline constexpr quint32 kWindowsAltRight = 0x40;

// The physical key of the last press in any window, or 0 where the system doesn't say. KeyInput writes it before a shortcut can run, and a
// command that lasts while its key is down keeps it: the release can have another key code (Shift up first, or a Russian letter that ran "Z").
// It is here, without key_input.cpp, because the canvas is also built alone. GUI thread only.
inline quint32 pressedScanCode{};

// A key press by value: nothing here can go away.
struct Press {
    int key{};
    Qt::KeyboardModifiers modifiers;
    quint32 nativeModifiers{};
    QString text;
    QList<QKeyCombination> possible; // what Qt's shortcut lookup tries for this press; empty when that isn't known
};

inline bool isCharacter(int key) { return key > Qt::Key_Space && key != 0x7f && key < 0x01000000; } // above are the keys that type nothing
inline bool hasCapitals(int key) { return QChar::toLower(char32_t(key)) != QChar::toUpper(char32_t(key)); }
inline bool isDead(int key) { return (key >= Qt::Key_Dead_Grave && key <= 0x01001293) || key == Qt::Key_Multi_key; }
inline bool isLatinLetter(int key) { return key >= Qt::Key_A && key <= Qt::Key_Z; }
inline bool isOtherLetter(int key) { return isCharacter(key) && key > 0x24f && QChar::isLetter(char32_t(key)); } // beyond the Latin blocks

// Point 1 alone, for a key that is known by its character.
inline QKeyCombination withoutUsedShift(QKeyCombination combination) {
    auto modifiers = combination.keyboardModifiers() & kShortcutModifiers;
    if (isCharacter(combination.key()) && !hasCapitals(combination.key())) modifiers.setFlag(Qt::ShiftModifier, false);
    return QKeyCombination(modifiers, combination.key());
}
// Point 2: the press typed a character with AltGr. Then Qt has used up Ctrl+Alt for it: the key that the press reports is in its list
// without them, and nowhere with them. The text proves nothing, because for AltGr+C on a German keyboard, which types nothing, Qt fills in
// the key's own "C". With Shift there, the key isn't the first one in the list either.
inline bool typedWithAltGr(const Press& press, System system) {
    if (system != System::Windows || (press.modifiers & kCtrlAlt) != kCtrlAlt || !(press.nativeModifiers & kWindowsAltRight) || !isCharacter(press.key)) return false;
    bool usedUp = false;
    for (const auto& possible : press.possible) {
        if (int(possible.key()) != press.key) continue;
        if (possible.keyboardModifiers() & kCtrlAlt) return false;
        usedUp = true;
    }
    return usedUp;
}
inline QKeyCombination meaning(const Press& press, System system = kThisSystem) {
    auto held = press.modifiers & kShortcutModifiers;
    if (typedWithAltGr(press, system)) held = held & ~kCtrlAlt;
    const auto shift = Qt::KeyboardModifiers(Qt::ShiftModifier);
    QList<QKeyCombination> fitting; // the names that follow point 1 and keep Ctrl, Alt and Meta
    for (const auto& possible : press.possible) {
        const auto combination = QKeyCombination(possible.keyboardModifiers() & kShortcutModifiers, possible.key());
        if ((combination.keyboardModifiers() & ~shift) == (held & ~shift) && withoutUsedShift(combination) == combination) fitting << combination;
    }
    if (isOtherLetter(press.key))
        for (const auto& combination : fitting)
            if (isLatinLetter(combination.key()) && combination.keyboardModifiers() == held) return combination;
    // Left Ctrl with left Alt: Windows reports the character that AltGr would type, and the key's own one comes first in the list.
    if ((held & kCtrlAlt) != kCtrlAlt)
        for (const auto& combination : fitting) if (combination.key() == press.key) return combination;
    return fitting.isEmpty() ? withoutUsedShift(QKeyCombination(held, Qt::Key(press.key))) : fitting.first();
}
inline QString text(QKeyCombination combination) { return QKeySequence(combination).toString(QKeySequence::PortableText); }

// A shortcut saved before this rule could hold "Shift+!", which no key press matches. "Shift+1" is left as it is: written by hand, it
// works on a US keyboard.
inline QKeySequence saved(const QKeySequence& sequence) {
    QKeyCombination steps[4] = {QKeyCombination::fromCombined(0), QKeyCombination::fromCombined(0), QKeyCombination::fromCombined(0), QKeyCombination::fromCombined(0)};
    for (int i = 0; i < sequence.count(); ++i)
        steps[i] = sequence[uint(i)].key() >= Qt::Key_0 && sequence[uint(i)].key() <= Qt::Key_9 ? sequence[uint(i)] : withoutUsedShift(sequence[uint(i)]);
    return QKeySequence(steps[0], steps[1], steps[2], steps[3]);
}

// "?" opens the list of shortcuts in both windows (a Shortcut in Main.qml and in DetachedPaneHost.qml, not a command). With a command on
// the same key neither would run, so no step of a shortcut can be this one. Escape, the other fixed key, never gets this far.
inline bool takenByTheWindow(QKeyCombination combination) { return combination == QKeyCombination(Qt::Key_Question); }
inline bool takenByTheWindow(const QKeySequence& sequence) {
    for (int i = 0; i < sequence.count(); ++i) if (takenByTheWindow(sequence[uint(i)])) return true;
    return false;
}

// Combinations that the system or its desktop acts on itself. Checked while recording only: a saved one is left alone.
inline bool takenBySystem(QKeyCombination combination, System system = kThisSystem) {
    const int key = combination.key();
    const auto modifiers = combination.keyboardModifiers() & kShortcutModifiers;
    const auto unshifted = modifiers & ~Qt::KeyboardModifiers(Qt::ShiftModifier);
    const bool alt = unshifted == Qt::KeyboardModifiers(Qt::AltModifier), ctrlAlt = unshifted == kCtrlAlt;
    const bool tab = key == Qt::Key_Tab || key == Qt::Key_Backtab;
    if (modifiers & Qt::MetaModifier) return true; // the Windows or Super key
    if (key == Qt::Key_Print || key == Qt::Key_SysReq) return true;
    if (alt && (tab || key == Qt::Key_Escape || key == Qt::Key_F4 || key == Qt::Key_Space)) return true;
    if (ctrlAlt && (tab || key == Qt::Key_Delete)) return true;
    if (system == System::Windows) return key == Qt::Key_Escape && unshifted == Qt::KeyboardModifiers(Qt::ControlModifier); // Start menu, Task Manager
    if (alt && (key == Qt::Key_F1 || key == Qt::Key_F2)) return true; // the desktop's menu and its command line
    return ctrlAlt && (key == Qt::Key_Backspace || key == Qt::Key_L || (key >= Qt::Key_F1 && key <= Qt::Key_F12) // consoles
                       || key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down); // workspaces
}
}
