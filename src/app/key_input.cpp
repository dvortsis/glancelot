#include "key_input.hpp"
#include "binding_validation.hpp"
#include "key_rules.hpp"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <algorithm>
#include <utility>
#include <private/qkeymapper_p.h> // possibleKeys(): what the shortcut lookup tries for a press. No public function tells it.

namespace glancelot::keys {
namespace {
// The last key press that came to a window, by value. Only the GUI thread has key events.
Press& lastPress() { static Press press; return press; }
void remember(const QKeyEvent& event) {
    lastPress() = {event.key(), event.modifiers(), event.nativeModifiers(), event.text(), QKeyMapper::possibleKeys(&event)};
    pressedScanCode = event.nativeScanCode();
}
// Alone they are no shortcut. Key_unknown is among them: switching the keyboard layout sends it.
bool isModifier(int key) {
    return (key >= Qt::Key_Shift && key <= Qt::Key_ScrollLock) || key == Qt::Key_Super_L || key == Qt::Key_Super_R || key == Qt::Key_Hyper_L
        || key == Qt::Key_Hyper_R || key == Qt::Key_AltGr || key == Qt::Key_unknown;
}
// QML hands over the numbers of an event. They belong to the last press, or the call comes from a test or another source.
Press pressOf(int key, Qt::KeyboardModifiers modifiers) {
    const auto& last = lastPress();
    if (last.key == key && (last.modifiers & kShortcutModifiers) == (modifiers & kShortcutModifiers)) return last;
    return {key, modifiers, 0, {}, {}};
}
QString shown(QKeyCombination combination) { // the Windows key has its own name on each system
    QString name = text(combination);
    return name.replace(QLatin1String("Meta+"), kThisSystem == System::Windows ? QLatin1String("Win+") : QLatin1String("Super+"));
}
QString reasonAgainst(const Press& press, QKeyCombination combination) {
    const auto raw = QKeyCombination(press.modifiers & kShortcutModifiers, Qt::Key(press.key));
    if (isDead(press.key) || press.key == 0) // 0: a dead key that Windows had no character for
        return QCoreApplication::translate("Status", "That key only adds an accent to the next letter. Press another key.");
    if (takenBySystem(raw) || takenBySystem(combination)) {
        const QString name = shown(takenBySystem(raw) ? raw : combination);
        return (kThisSystem == System::Windows ? QCoreApplication::translate("Status", "Windows uses %1 itself. Press another key.")
                                               : QCoreApplication::translate("Status", "The desktop uses %1 itself. Press another key.")).arg(name);
    }
    if (takenByTheWindow(combination)
        || std::any_of(press.possible.begin(), press.possible.end(), [](QKeyCombination one) { return takenByTheWindow(QKeyCombination(one.keyboardModifiers() & kShortcutModifiers, one.key())); }))
        return QCoreApplication::translate("Status", "%1 opens the list of shortcuts. Press another key.").arg(QStringLiteral("?"));
    // Shift makes no other character there, so the press has no name that it could be found by.
    if ((press.modifiers & Qt::KeypadModifier) && (press.modifiers & Qt::ShiftModifier) && isCharacter(press.key))
        return QCoreApplication::translate("Status", "Shift does nothing with a key of the number pad. Press the key alone.");
    return {};
}
bool composing(const QObject* field) { return field && field->property("inputMethodComposing").toBool(); }
// Enter keeps what was composed and Escape drops it. An input method that didn't take the key itself is told, and if it does nothing
// (or there is none) the field is.
void endComposition(QObject* field, bool keep) {
    const QPointer<QObject> alive(field);
    const QString text = field->property("preeditText").toString();
    if (keep) QGuiApplication::inputMethod()->commit(); else QGuiApplication::inputMethod()->reset();
    if (!alive || !composing(alive)) return;
    QInputMethodEvent event;
    if (keep) event.setCommitString(text);
    QCoreApplication::sendEvent(alive, &event);
}
}

QString stepFor(int key, Qt::KeyboardModifiers modifiers) { return text(meaning(pressOf(key, modifiers))); }

KeyInput::KeyInput(const QObject* commands, QObject* parent) : QObject(parent), commands_(commands) {
    qApp->installEventFilter(this);
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, &KeyInput::release); // the release goes to the other window
}

void KeyInput::hold() { held_ = Held{lastPress().key, pressedScanCode, lastPress().modifiers & kShortcutModifiers}; }
void KeyInput::release() { if (std::exchange(held_, std::nullopt)) emit released(); }

// Before anyone else sees the event. Each press asks for shortcuts first, so the repeats of a key that is one are seen there.
void KeyInput::follow(const QKeyEvent& event) {
    if (!held_ || event.type() == QEvent::KeyPress) return;
    const bool repeat = event.isAutoRepeat();
    if (isModifier(event.key())) { if (!repeat) release(); return; }
    const bool same = held_->scanCode && event.nativeScanCode() ? held_->scanCode == event.nativeScanCode() : held_->key == event.key();
    if (event.type() == QEvent::KeyRelease) { if (!repeat && (same || !event.nativeScanCode())) release(); } // without a scan code "!" comes up as "1"
    else if (!repeat || !same || (event.modifiers() & kShortcutModifiers) != held_->modifiers) release();
    else emit repeated();
}

QVariantMap KeyInput::press(int key, int modifiers) const {
    if (isModifier(key)) return {{"step", QString()}, {"reason", QString()}, {"others", QStringList()}};
    const auto press = pressOf(key, Qt::KeyboardModifiers(modifiers));
    const auto combination = meaning(press);
    const QString step = text(combination);
    QStringList others;
    for (const auto& possible : press.possible) {
        const QString other = text(QKeyCombination(possible.keyboardModifiers() & kShortcutModifiers, possible.key()));
        if (other != step && !other.isEmpty() && !others.contains(other)) others << other;
    }
    return {{"step", step}, {"reason", reasonAgainst(press, combination)}, {"others", others}};
}

QVariantList KeyInput::owners(const QString& id, const QVariantList& presses) const {
    QVariantList found;
    if (!commands_ || presses.isEmpty()) return found;
    const auto rows = commands_->property("commands").toList();
    // The shortcut itself, and every other way in which the lookup reads the same presses.
    QStringList readings{QString()};
    for (const auto& value : presses) {
        const auto press = value.toMap();
        QStringList steps = press.value("others").toStringList(), longer;
        steps.prepend(press.value("step").toString());
        for (const auto& start : readings)
            for (const auto& step : steps)
                longer << (start.isEmpty() ? step : start + QLatin1String(", ") + step);
        readings = longer;
    }
    QString scope;
    for (const auto& value : rows) {
        const auto row = value.toMap();
        if (row.value("id").toString() != id) continue;
        scope = row.value("scope").toString();
        if (row.value("hold").toBool() && presses.size() > 1) return found;
    }
    for (const auto& value : rows) {
        const auto row = value.toMap();
        if (row.value("id").toString() == id || !bindings::scopesOverlap(scope, row.value("scope").toString())) continue;
        const auto taken = QKeySequence::fromString(row.value("binding").toString(), QKeySequence::PortableText);
        for (const auto& reading : readings)
            if (bindings::shortcutOverlap(QKeySequence::fromString(reading, QKeySequence::PortableText), taken)) { found << row; break; }
    }
    return found;
}

bool KeyInput::eventFilter(QObject* watched, QEvent* event) {
    const auto type = event->type();
    if (type != QEvent::KeyPress && type != QEvent::ShortcutOverride && type != QEvent::KeyRelease) return false; // this sees every mouse move too
    if (!watched->isWindowType()) return false; // Qt Quick sends the same event on to the focused item
    auto& key = static_cast<QKeyEvent&>(*event);
    follow(key);
    if (type == QEvent::KeyRelease || isModifier(key.key())) return false;
    remember(key);
    // Qt asks first whether the focused item wants the key for itself (ShortcutOverride). "Yes" keeps every shortcut quiet, and the key
    // itself still comes. It is answered here in full, because the item would answer again and could say no.
    if (QObject* field = QGuiApplication::focusObject(); composing(field)) {
        if (type == QEvent::ShortcutOverride) { key.accept(); return true; }
        const bool enter = key.key() == Qt::Key_Return || key.key() == Qt::Key_Enter;
        if (!enter && key.key() != Qt::Key_Escape) return false; // the field's own
        // The only key presses that are swallowed: they end the composition and nothing else, so the field and its dialog don't see them.
        endComposition(field, enter);
        key.accept();
        return true;
    }
    if (type != QEvent::ShortcutOverride || !typedWithAltGr(lastPress(), kThisSystem) || !commands_) return false;
    // AltGr typed a character, and Windows reports Ctrl+Alt with it. Only a shortcut with that very character may run.
    const QString typed = text(meaning(lastPress()));
    const auto rows = commands_->property("commands").toList();
    for (const auto& row : rows) if (row.toMap().value("steps").toStringList().contains(typed)) return false;
    key.accept();
    return true;
}
}
