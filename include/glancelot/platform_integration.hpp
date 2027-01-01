#pragma once
#include <QFuture>
#include <QString>
#include <chrono>
#include <functional>

namespace glancelot {

class PlatformIntegration {
public:
    // Shows `path` in the system's file manager: a folder is opened; a file is selected in its folder (Linux: the folder is
    // opened). A file is never opened or started, and nothing but the item that was asked for is shown. Windows: a folder that the
    // shell calls a link or something else than a plain folder is selected in the folder above it, and an item that the shell
    // takes for another one, or whose folder would show something else, is refused. From about 260 characters on the shell takes no path. Linux: a link to a folder is opened.
    // Returns at once and doesn't touch the disk: a worker of its own does the rest, and the answer is false if the item is gone
    // or the system refuses. A path with a name that Windows can mix up is refused at once. A newer request takes the place of
    // one that still waits, whose future is then cancelled. A request that hangs, on a drive that is away, holds the next one up
    // for kPatience at most, and never holds up the end of the program.
    static QFuture<bool> revealInFileManager(const QString& path);
    // The same on the calling thread, which may have to wait for the disk and the system. Never on the UI thread.
    static bool revealInFileManagerAndWait(const QString& path);

    static constexpr std::chrono::milliseconds kPatience{10000};
    // Test seam: what the worker does with a path, and its patience. An empty function brings back the real one.
    using Revealer = std::function<bool(const QString&)>;
    static void setRevealer(Revealer revealer, std::chrono::milliseconds patience = kPatience);

    // Opens the platform's default terminal in the specified directory.
    // Windows: Windows Terminal (wt.exe) or PowerShell without shell string interpolation.
    // Linux: $TERMINAL / desktop terminal emulator.
    // Returns true if the terminal was initiated successfully.
    static bool openTerminal(const QString& directoryPath);
};

} // namespace glancelot
