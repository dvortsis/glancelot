#include "glancelot/platform_integration.hpp"
#include "name_guard.hpp"
#include "system_programs.hpp"
#include "terminal_launch.hpp"
#include <QFileInfo>
#include <QDir>
#include <QProcess>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shlobj.h>
#endif

namespace glancelot {

bool PlatformIntegration::revealInFileManager(const QString& path) {
    if (path.isEmpty() || name_guard::ambiguous({path})) return false; // Explorer would show the neighbour
    const QFileInfo fi(path);
    if (!fi.exists()) return false;

#ifdef Q_OS_WIN
    const QString native = QDir::toNativeSeparators(fi.absoluteFilePath());
    const QString explorer = detail::explorerProgram();
    if (fi.isDir()) {
        return !explorer.isEmpty() && QProcess::startDetached(explorer, {native});
    }
    // Try SHOpenFolderAndSelectItems via shell API
    const HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool comInitialized = (hrCo == S_OK || hrCo == S_FALSE);
    PIDLIST_ABSOLUTE pidlFile = ILCreateFromPathW(reinterpret_cast<LPCWSTR>(native.utf16()));
    if (pidlFile) {
        PIDLIST_ABSOLUTE pidlFolder = ILClone(pidlFile);
        ILRemoveLastID(pidlFolder);
        PCUITEMID_CHILD pidlChild = ILFindLastID(pidlFile);
        HRESULT hr = SHOpenFolderAndSelectItems(pidlFolder, 1, &pidlChild, 0);
        ILFree(pidlFolder);
        ILFree(pidlFile);
        if (comInitialized) CoUninitialize();
        if (SUCCEEDED(hr)) return true;
    } else if (comInitialized) {
        CoUninitialize();
    }
    // Fallback to explorer.exe /select,"path"
    return !explorer.isEmpty() && QProcess::startDetached(explorer, {"/select,", native});
#else
    // On Linux/X11, if it's a file, open its parent folder
    const QString targetDir = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
    const QString opener = detail::findInstalledProgram(QStringLiteral("xdg-open"));
    return !opener.isEmpty() && QProcess::startDetached(opener, {targetDir});
#endif
}

bool PlatformIntegration::openTerminal(const QString& directoryPath) {
    if (directoryPath.isEmpty() || name_guard::ambiguous({directoryPath})) return false;
    const QFileInfo fi(directoryPath);
    if (!fi.exists()) return false;
    const QString targetDir = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
    if (!QDir(targetDir).exists()) return false;

#ifdef Q_OS_WIN
    const auto launches = detail::windowsTerminalLaunches(QDir::toNativeSeparators(targetDir),
                                                          detail::findInstalledProgram(QStringLiteral("wt.exe")),
                                                          detail::powershellProgram());
#else
    QStringList found;
    for (const QString& candidate : {"x-terminal-emulator", "gnome-terminal", "konsole", "xfce4-terminal", "xterm"}) {
        const QString exec = detail::findInstalledProgram(candidate);
        if (!exec.isEmpty()) found.append(exec);
    }
    const auto launches = detail::unixTerminalLaunches(targetDir, detail::findInstalledProgram(qEnvironmentVariable("TERMINAL")), found);
#endif
    for (const auto& launch : launches) {
        if (QProcess::startDetached(launch.program, launch.arguments, launch.workingDirectory)) return true;
    }
    return false;
}

} // namespace glancelot
