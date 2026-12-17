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
// PowerShell, which starts in its working directory without any -Command.
inline QList<TerminalLaunch> windowsTerminalLaunches(const QString& nativeDirectory, const QString& windowsTerminal) {
    QList<TerminalLaunch> launches;
    if (!windowsTerminal.isEmpty())
        launches.append({windowsTerminal, {QStringLiteral("-d"), QStringLiteral(".")}, nativeDirectory});
    launches.append({QStringLiteral("powershell.exe"), {QStringLiteral("-NoExit")}, nativeDirectory});
    return launches;
}

// Linux and other Unix: $TERMINAL when set, then each terminal emulator found on PATH, in order.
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
