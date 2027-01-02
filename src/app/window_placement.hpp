#pragma once
// Whether the app may choose where its windows open. One rule for the display list, the monitor settings and the reference window.
#include <QGuiApplication>
#include <QString>

namespace glancelot::detail {
inline bool canPositionWindows() { return !QGuiApplication::platformName().startsWith(QLatin1String("wayland")); } // there the compositor decides
}
