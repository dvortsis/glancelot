#pragma once
// IN-01: what the shortcut recorder asks about a key press, and the two moments when a key press must not run a command:
// while an input method composes text, and while AltGr types a character. The rule about names is in key_rules.hpp.
#include <QObject>
#include <QPointer>
#include <QVariant>
#include <optional>

class QKeyEvent;

namespace glancelot::keys {
// The shortcut step of a key press that is being handled, as QML sees it (event.key, event.modifiers).
QString stepFor(int key, Qt::KeyboardModifiers modifiers);

// One per QML engine; "keyInput" in QML. It works for every window of the app, because it looks at the window that gets the key.
class KeyInput final : public QObject {
    Q_OBJECT
public:
    // `commands` has the list of commands as its property "commands" (the viewer controller).
    KeyInput(const QObject* commands, QObject* parent);
    // For the press that is being handled: {step, reason, others}. The step is empty for Shift, Ctrl and the like. A reason means that it can't be (part of) a shortcut, and why.
    // `others` are further names of the same press, which another command may have.
    Q_INVOKABLE QVariantMap press(int key, int modifiers) const;
    // The commands that the shortcut made of these presses would take it from, as rows of "commands". Empty too when the shortcut is
    // wrong for another reason: bindingProblem() of the viewer says that one.
    Q_INVOKABLE QVariantList owners(const QString& id, const QVariantList& presses) const;
    // KEY-REPEAT-PAN: the key whose press is being handled is followed from here on. repeated() comes each time the keyboard repeats it, and
    // released() once: when it goes up, when another key or Shift, Ctrl and the like goes down or up, and when the window loses the keyboard.
    Q_INVOKABLE void hold();
    Q_INVOKABLE void release();
    bool eventFilter(QObject* watched, QEvent* event) override;
signals:
    void repeated();
    void released();
private:
    struct Held { int key; quint32 scanCode; Qt::KeyboardModifiers modifiers; };
    void follow(const QKeyEvent& event);
    std::optional<Held> held_;
    QPointer<const QObject> commands_;
};
}
