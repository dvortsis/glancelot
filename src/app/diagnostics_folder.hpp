#pragma once
// DIAG-OPEN-FOLDER: opens the folder with the local log and crash files for the "Open diagnostics folder" command. The
// result is shown by ui/ShortcutCheatSheet.qml. Registered as a QML singleton by its own translation unit, so an
// executable that does not compile it can still load ui/Main.qml. The folder is never created here.
#include <QObject>
#include <QString>
#include <functional>

class DiagnosticsFolder final : public QObject {
    Q_OBJECT
public:
    using Opener = std::function<bool(const QString&)>; // runs on a worker; false when nothing could be started

    explicit DiagnosticsFolder(QObject* parent = nullptr);
    // Test seams. The defaults are the folder of this process's diagnostics session and the system's file manager.
    void setDirectory(const QString& directory) { this->directory = directory; }
    void setOpener(Opener opener) { this->opener = std::move(opener); }

    // Looks at the folder and opens it on a worker, then emits one of the signals. Ignored while an earlier call runs.
    Q_INVOKABLE void open();
signals:
    void opened();
    void nothingRecorded();                // no folder, or no log or crash file in it
    void openFailed(const QString& path);  // the folder in the system's notation, to open by hand
private:
    QString directory;
    Opener opener;
    bool running = false;
};
