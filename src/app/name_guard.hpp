#pragma once
// The one question every command asks before it changes anything: does each of these paths reach only the file it names? On Windows
// a name that ends in a dot or a space can reach its neighbour without the ending, so such a path is refused, whether the name is the
// item's own or that of a folder above it. The core's delete and export ask detail::ambiguousName themselves.
#include "../core/system_path.hpp"
#include <QCoreApplication>
#include <QString>
#include <initializer_list>

namespace glancelot::name_guard {
inline bool ambiguous([[maybe_unused]] std::initializer_list<QString> paths) {
#ifdef Q_OS_WIN
    for (const QString& path : paths) if (detail::hasAmbiguousPart(path.toStdWString())) return true;
#endif
    return false;
}
inline QString text() {
    return QCoreApplication::translate("Files", "A name in this path ends in a dot or a space, and Windows can mix it up with another one. "
                                                "Rename it with the app or system that made it, then try again.");
}
// Empty when all of them are fine.
inline QString refusal(std::initializer_list<QString> paths) { return ambiguous(paths) ? text() : QString(); }
}
