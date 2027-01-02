#include "glancelot/mutation_service.hpp"
#include <QStringList>

// In a file of its own, because the decoder needs it for sidecar names: beside the service it would bring the service, the
// journal and the performance trace along (see theDecoderStaysSmall in tests/diagnostics_tests.cpp).
namespace glancelot {
namespace {
bool isWindowsReservedStem(const QString& stem) {
    static const QStringList reserved = {
        QStringLiteral("CON"),  QStringLiteral("PRN"),  QStringLiteral("AUX"),  QStringLiteral("NUL"),
        QStringLiteral("COM1"), QStringLiteral("COM2"), QStringLiteral("COM3"), QStringLiteral("COM4"),
        QStringLiteral("COM5"), QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"), QStringLiteral("COM9"),
        QStringLiteral("LPT1"), QStringLiteral("LPT2"), QStringLiteral("LPT3"), QStringLiteral("LPT4"),
        QStringLiteral("LPT5"), QStringLiteral("LPT6"), QStringLiteral("LPT7"), QStringLiteral("LPT8"), QStringLiteral("LPT9")
    };
    return reserved.contains(stem.toUpper());
}
}

bool MutationService::isValidFileName(const QString& name, QString* error) {
    if (name.trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("Name cannot be empty.");
        return false;
    }

    if (name.length() > 255) {
        if (error) *error = QStringLiteral("Name cannot exceed 255 characters.");
        return false;
    }

    // ASCII control characters (< 32 or 127)
    for (const QChar& ch : name) {
        const ushort code = ch.unicode();
        if (code < 32 || code == 127) {
            if (error) *error = QStringLiteral("Name contains invalid control characters.");
            return false;
        }
    }

    // Forbidden filesystem characters: \ / : * ? " < > |
    static const QString forbidden = QStringLiteral("\\/:*?\"<>|");
    for (const QChar& ch : name) {
        if (forbidden.contains(ch)) {
            if (error) *error = QStringLiteral("Name cannot contain any of the following characters: \\ / : * ? \" < > |");
            return false;
        }
    }

    // Trailing period or space (invalid on Windows and causes issues in portable filesystems)
    if (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' '))) {
        if (error) *error = QStringLiteral("Name cannot end with a period or space.");
        return false;
    }

    // Windows reserved device names (e.g. CON, PRN, AUX, NUL, COM1-9, LPT1-9, or con.txt, aux.png)
    const int dotIndex = name.indexOf(QLatin1Char('.'));
    const QString baseStem = (dotIndex >= 0) ? name.left(dotIndex) : name;
    if (isWindowsReservedStem(baseStem)) {
        if (error) *error = QStringLiteral("\"%1\" is a reserved system device name.").arg(baseStem);
        return false;
    }

    return true;
}
}
