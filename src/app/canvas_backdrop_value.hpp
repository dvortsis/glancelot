#pragma once
// UX-07: what "backdrop" in settings.json may hold. "checker", or a colour as #rrggbb, so that a colour the person mixes
// (1.1) needs no new format.
#include <QString>

namespace glancelot {
inline const QString defaultBackdrop = QStringLiteral("#191919");
inline bool validBackdrop(const QString& value) {
    if (value == QLatin1String("checker")) return true;
    if (value.size() != 7 || value.front() != QLatin1Char('#')) return false;
    for (const QChar c : value.sliced(1))
        if (!((c >= QLatin1Char('0') && c <= QLatin1Char('9')) || (c >= QLatin1Char('a') && c <= QLatin1Char('f')) || (c >= QLatin1Char('A') && c <= QLatin1Char('F')))) return false;
    return true;
}
}
