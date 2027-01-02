# Shortcuts on any keyboard layout (IN-01)

Decided on December 31, 2026, in packet E5-REQ. The rule is in `src/app/key_rules.hpp`. Recording a shortcut, running one, `keyStep()` and the loading of saved shortcuts all use it.

## The rule

1. **A key is named by the character that it types.** Shift stays in the name only when the character doesn't use it up: with a letter that has capitals (`Shift+S`) and with a key that types nothing (`Shift+F5`). So Shift+1 is `!` on a US keyboard, and the same press is `1` on a French one.
2. **A character typed with AltGr is that character.** Windows reports AltGr as Ctrl+Alt. AltGr+Q on a German keyboard is `@`, and left Ctrl with left Alt and Q stays `Ctrl+Alt+Q`. Where AltGr types nothing, as with C there, the press stays `Ctrl+Alt+C` too.
3. **A letter that isn't Latin has the name of the Latin letter on the same key**, if the system offers one. The К key of a Russian keyboard is `R`. The shortcut then goes on working when the layout is switched, and two commands can't get the same key under two names.

Why: Qt compares a shortcut with a list of names for the pressed key. For US Shift+1 that list is `Shift+1` and `!`. The recorder used to save `Shift+!`, which is never on the list, so the shortcut never ran. The rule picks a name that is on the list.

## What works and what falls back

| Keyboard | Works | Falls back or doesn't work |
| --- | --- | --- |
| US and other QWERTY | everything | |
| French, Czech (digits with Shift) | the key alone is its symbol (`&`), with Shift the digit (`1`) | the default shortcuts on digits need Shift there, as typing a digit does |
| German, Polish and others with AltGr | characters with AltGr can be shortcuts, and typing them runs no Ctrl+Alt command | if `@` and `Ctrl+Alt+Q` both have a command, AltGr+Q runs neither. The recorder asks before that can happen |
| Russian, Greek and others with a Latin letter on each key | the default shortcuts work without switching the layout, on Windows always | on Linux only if a Latin layout is set up too; otherwise the key is recorded as its own letter |
| Keys without a Latin letter (Б on the comma key) | recorded as their own letter | that shortcut works only while this layout is on |
| Dead keys (´, ^ on many layouts) | | can't be a shortcut. On Linux the recorder refuses them with a reason: the key only adds an accent to the next letter. On Windows Qt drops the press, so the recorder sees nothing and goes on waiting |
| Shift with a key of the number pad | | refused with a reason: Shift changes nothing there, so the press has no name of its own |

A capital letter stands for the key, as before: the French é key is shown as `É`.

## Saved shortcuts

An older `Shift+!` is read as `!`. The file isn't rewritten for that, and its text stays as it is when other settings are saved. If another command has `!` already, the old text stays, because the user must not lose a shortcut that works. `Shift+1` is left alone too: written by hand, it works on a US keyboard. Someone who recorded it on a French keyboard has to record it again.

Other symbols written by hand with Shift, such as `Shift+/` or `Ctrl+Shift+=`, did work on a US keyboard. They are read as `/` and `Ctrl+=`, which is another press. The file doesn't say on which keyboard it was written, and the recorder wrote the broken form far more often than somebody typed the other one.

## The key that the window has itself

`?` opens the list of shortcuts in both windows and isn't a command. If a command had it too, neither would run. So the recorder refuses it with a reason, an old `Shift+?` is left as it is, and a `?` in the file counts as no shortcut.

## Commands that last while a key is down

"Actual size while held" ends when the same physical key goes up. The release can report another character than the shortcut, as on a Russian keyboard or when Shift goes up first. Where the system gives no scan code, the key code decides, as before. Until then that key runs nothing else: when Shift goes up first, Windows repeats a held `!` as a new press of `1`. Losing the window's focus, a dialog or another photo ends the hold too. It is the only command of this kind.

A key that is still down runs no command at all until it has been up, also after the hold ended in one of those ways, and also when it held nothing: after Ctrl+1, the 1 that Windows repeats once Ctrl is up gives no star. `isLeftover()` of the culling controller knows which physical keys are down, and `pressKey()` and `beginChord()` in `ui/Main.qml` ask it for every shortcut. When the keyboard goes to another window, all of this is forgotten, because the release goes there, so a key that is held until the window is back counts as a new press. `?` and Escape belong to the window and aren't asked about.

## Text that is still being composed

While an input method composes text in a field, no shortcut runs. Enter keeps the composed text and Escape drops it, and neither reaches the field or its dialog. Most input methods take these keys themselves; the app does it for those that pass them on. A few (Korean on Windows) end the composition and then send Enter again on purpose. That Enter counts as a normal one.

## Combinations that the system keeps

The recorder refuses these with a reason, and goes on recording. They are refused only there; a saved one is left alone.

- Everywhere: the Windows or Super key with anything, Print Screen, Alt+Tab, Ctrl+Alt+Tab, Alt+Esc, Alt+F4, Alt+Space, Ctrl+Alt+Del.
- Windows: Ctrl+Esc, Ctrl+Shift+Esc.
- Linux: Alt+F1, Alt+F2, and Ctrl+Alt with F1 to F12, an arrow key, Backspace or L. Desktops differ, so these are the common ones.

Most of them never reach an app. When the window loses the keyboard while Alt or the Windows key is down, the recorder says that the system used the combination.

## Alternatives

- **Naming keys by their position**: the label would be wrong on every layout but one.
- **Recording the name that Qt tries first** (`Shift+1`): it isn't printed on any key, and differs from what the cheat sheet can explain.
- **Only public Qt functions**: none tells which names Qt tries. The Windows key code would give the Latin letter on Windows only. `QKeyMapper::possibleKeys()` is private, but it is what the lookup itself uses, and the app links Qt's private GUI headers already.
