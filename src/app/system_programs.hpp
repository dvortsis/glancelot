#pragma once
// SAFETY-02: programs Glancelot starts are always named by full path. A bare name makes the system look in the
// current directory (on Windows before the system folders), and that can be a folder of photos.
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace glancelot::detail {

// The folders of a PATH value that do not depend on the current directory (or, on Windows, the current drive).
inline QStringList absoluteSearchFolders(const QString& path) {
    QStringList folders;
    for (const QString& entry : path.split(QDir::listSeparator(), Qt::SkipEmptyParts)) {
        const QString folder = QDir::fromNativeSeparators(entry);
#ifdef Q_OS_WIN
        const bool absolute = folder.startsWith(QLatin1String("//"))
            || (folder.size() > 2 && folder.at(0).isLetter() && folder.at(1) == QLatin1Char(':') && folder.at(2) == QLatin1Char('/'));
#else
        const bool absolute = folder.startsWith(QLatin1Char('/'));
#endif
        if (absolute) folders.append(folder);
    }
    return folders;
}

// The full path of a program on PATH, or an empty string. An absolute name is only checked for existence.
inline QString findInstalledProgram(const QString& name) {
    const QStringList folders = absoluteSearchFolders(qEnvironmentVariable("PATH"));
    // An empty folder list would make Qt search PATH itself, relative entries included.
    if (name.isEmpty() || (folders.isEmpty() && !QFileInfo(name).isAbsolute())) return {};
    return QStandardPaths::findExecutable(name, folders);
}

#ifdef Q_OS_WIN
// The folders come from the Windows API: environment variables can be changed by whatever started Glancelot.
inline QString windowsProgram(UINT(WINAPI* folder)(LPWSTR, UINT), const QString& relativePath) {
    wchar_t buffer[MAX_PATH + 1]{};
    const UINT length = folder(buffer, MAX_PATH + 1);
    if (length == 0 || length > MAX_PATH) return {};
    const QString program = QDir(QString::fromWCharArray(buffer, int(length))).filePath(relativePath);
    return QFileInfo(program).isFile() ? QDir::toNativeSeparators(program) : QString();
}
inline QString explorerProgram() { return windowsProgram(&GetSystemWindowsDirectoryW, QStringLiteral("explorer.exe")); }
inline QString powershellProgram() {
    return windowsProgram(&GetSystemDirectoryW, QStringLiteral("WindowsPowerShell/v1.0/powershell.exe"));
}
#endif

} // namespace glancelot::detail
