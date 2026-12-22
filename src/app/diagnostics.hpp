#pragma once
// DIAG: log categories, a size-capped local log and a small local crash file. Rules and limits: docs/DIAGNOSTICS.md.
// Nothing is created until there is a warning or a crash to write, and nothing leaves the computer.
#include <QByteArray>
#include <QList>
#include <QLoggingCategory>
#include <QString>

// One category per subsystem, for new code: qCWarning(lcDecoder) << "...". Warnings and worse are on by default; for more,
// set QT_LOGGING_RULES="glancelot.*=true". Never log photo content or metadata values, and pass a path through forLog().
Q_DECLARE_LOGGING_CATEGORY(lcViewer)     // glancelot.viewer: opening, stepping, window state
Q_DECLARE_LOGGING_CATEGORY(lcDecoder)    // glancelot.decoder: decoder sessions and the decoder process
Q_DECLARE_LOGGING_CATEGORY(lcThumbnails) // glancelot.thumbnails
Q_DECLARE_LOGGING_CATEGORY(lcFolders)    // glancelot.folders: listing and watching folders
Q_DECLARE_LOGGING_CATEGORY(lcFiles)      // glancelot.files: delete, copy, move, rename, export
Q_DECLARE_LOGGING_CATEGORY(lcMetadata)   // glancelot.metadata
Q_DECLARE_LOGGING_CATEGORY(lcSettings)   // glancelot.settings: preferences and recovery
Q_DECLARE_LOGGING_CATEGORY(lcRender)     // glancelot.render: canvas, display output, graphics device

namespace glancelot::diagnostics {

enum class Process { App, Decoder };

// One per process, at the top of main(). It adds the log to Qt's message handler (what the console prints stays the same) and
// installs the crash handler. The app keeps its files in <configDirectory>/diagnostics and passes that folder to the
// decoder through the environment. A decoder that no app started writes nothing.
class Session {
public:
    explicit Session(Process process, const QString& configDirectory = {});
    ~Session(); // waits at most 300 ms for messages that are still queued
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
};

// The privacy rule. Folders and names are removed from any path or photo name in the text; only a known photo extension
// stays. When it is unclear where a path ends, the rest of the line goes too. Files of the app itself keep their place.
QString reducePaths(const QString& text, const QString& appDirectory);
QString forLog(const QString& path); // "<path .jpg>"

// The log: glancelot.log, then glancelot.1.log and glancelot.2.log. Any number of processes may write to it.
struct LogLimits {
    qint64 fileBytes = 1024 * 1024;
    int files = 3;
};
class LogFile {
public:
    explicit LogFile(const QString& directory, LogLimits limits = {});
    virtual ~LogFile() = default;
    // Blocks, so only the log's own thread calls it. False when the lines could not be written.
    bool append(const QList<QByteArray>& lines);
protected:
    virtual bool write(const QByteArray& bytes);
private:
    bool rotate();
    QString filePath(int index) const;
    QString directory;
    LogLimits limits;
};

inline constexpr int kAppCrashFiles = 5;
inline constexpr int kDecoderCrashFiles = 3;
inline constexpr qint64 kMaxCrashFileBytes = 2 * 1024 * 1024;

namespace detail {
bool flush(int milliseconds);
// Test seams: replace the step that writes the crash file, and crash on purpose. `kind` is access, abort, fatal, throw
// or overflow, and the call returns only for an unknown kind.
void setCrashWriterForTest(void (*writer)());
void crash(const QByteArray& kind);
}
}
