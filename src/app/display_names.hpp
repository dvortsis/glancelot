#pragma once
// CLEAN-TEXT: names and paths as QML shows them, in the one way that display_text.hpp has for the whole app.
#include "display_text.hpp"
#include <QObject>

namespace glancelot {
// "displayNames" in QML: `text: displayNames.of(name)`. Only for a text or what a screen reader says; what opens, compares or copies takes
// the name itself.
class DisplayNames final : public QObject {
    Q_OBJECT
public:
    explicit DisplayNames(QObject* parent) : QObject(parent) {}
    Q_INVOKABLE QString of(const QString& name) const { return detail::displayName(name); }
};
}
