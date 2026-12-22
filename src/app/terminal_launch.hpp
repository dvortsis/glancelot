#pragma once
#include <QList>
#include <QString>
#include <QStringList>

namespace glancelot::detail {

// One way to start a terminal: a program, a fixed argument list and the folder to start in.
struct TerminalLaunch {
    QString program;
    QStringList arguments;
    QString workingDirectory;
};

// The launches "Open terminal here" tries, in order, until one starts (SAFETY-01).
// The folder is only ever the working directory: it is never part of an argument, so no
// character in a folder name can reach a command parser (PowerShell, wt.exe's own
// subcommand syntax, or a shell). Pure functions, so tests can check every platform's plan.

// Windows: Windows Terminal when found (`-d .` opens it in its working directory), then
// PowerShell; both by full path (system_programs.hpp), and one that was not found is left out.
// Windows PowerShell 5.1 ignores a working directory whose path contains a bracket
// pair such as [a] and starts in its install folder, so a constant command, which holds no part
// of the path, moves it to the process's real working directory.
inline QList<TerminalLaunch> windowsTerminalLaunches(const QString& nativeDirectory, const QString& windowsTerminal,
                                                     const QString& powershell) {
    QList<TerminalLaunch> launches;
    if (!windowsTerminal.isEmpty())
        launches.append({windowsTerminal, {QStringLiteral("-d"), QStringLiteral(".")}, nativeDirectory});
    if (!powershell.isEmpty())
        launches.append({powershell, {QStringLiteral("-NoExit"), QStringLiteral("-Command"),
                      QStringLiteral("Set-Location -LiteralPath ([Environment]::CurrentDirectory)")}, nativeDirectory});
    return launches;
}

// Linux and other Unix: $TERMINAL when set and found, then each terminal emulator found on PATH, in order.
// $TERMINAL is a program, started directly with no arguments: it never goes through `sh -c`.
inline QList<TerminalLaunch> unixTerminalLaunches(const QString& directory, const QString& terminalOverride,
                                                  const QStringList& foundTerminals) {
    QList<TerminalLaunch> launches;
    if (!terminalOverride.isEmpty()) launches.append({terminalOverride, {}, directory});
    for (const QString& terminal : foundTerminals)
        if (!terminal.isEmpty()) launches.append({terminal, {}, directory});
    return launches;
}

} // namespace glancelot::detail
