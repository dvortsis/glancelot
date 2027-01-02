#pragma once
// The one question every command asks before it changes anything: does each of these paths reach only the file it names? On Windows
// a name that ends in a dot or a space can reach its neighbour without the ending, so such a path is refused, whether the name is the
// item's own or that of a folder above it. The core's delete and export ask detail::ambiguousName themselves.
#include "../core/system_path.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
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
// QFileInfo::absoluteFilePath() for a path from outside. Windows, which Qt asks for it, drops the ending of a name whenever the
// path has something to resolve ("C:/x/./trip./a.png", "C:trip."), and then no later check could see it.
inline QString absolutePath(const QString& path) {
#ifdef Q_OS_WIN
    if (ambiguous({path})) {
        QString full = QDir::fromNativeSeparators(path);
        if (full.startsWith(QLatin1String("//?/UNC/"), Qt::CaseInsensitive)) full = QLatin1String("//") + full.mid(8);
        else if (full.startsWith(QLatin1String("//?/"))) full = full.mid(4);
        const auto separator = [&full](int at) { return full.size() > at && full[at] == QLatin1Char('/'); };
        const bool drive = full.size() > 1 && full[1] == QLatin1Char(':');
        if (drive && !separator(2)) full = QFileInfo(full.left(2) + QLatin1Char('.')).absoluteFilePath() + QLatin1Char('/') + full.mid(2); // that drive's folder
        else if (!drive && !separator(0)) full = QDir::currentPath() + QLatin1Char('/') + full;
        else if (!drive && !separator(1)) full = QFileInfo(QStringLiteral("/")).absoluteFilePath() + full.mid(1);
        QString made = QDir::fromNativeSeparators(QString::fromStdWString(detail::verbatimForm(full.toStdWString())));
        if (made.startsWith(QLatin1String("//?/UNC/"))) return QLatin1String("//") + made.mid(8);
        return made.startsWith(QLatin1String("//?/")) ? made.mid(4) : made;
    }
#endif
    return QFileInfo(path).absoluteFilePath();
}
// Empty when all of them are fine.
inline QString refusal(std::initializer_list<QString> paths) { return ambiguous(paths) ? text() : QString(); }
}
