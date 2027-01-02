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
// decoder through the environment. A decoder that no app started writes nothing. Debug and information messages reach the
// log only from the categories above.
class Session {
public:
    explicit Session(Process process, const QString& configDirectory = {});
    ~Session(); // waits at most 300 ms for messages that are still queued
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
};

// Where this app's session keeps its log and crash files, whether or not the folder exists. Empty in a decoder and without
// a session.
QString folder();

// The privacy rule: in doubt, too much is removed. The text ends at the first path, address or file name in it, and nothing
// is left where it is unclear how that starts. Files built into the program (qrc:/...) stay.
QString reducePaths(const QString& text);
QString forLog(const QString& path); // "<path jpg>", with the type only for photos the app opens

// A log: <name>.log, then <name>.1.log. Any number of processes may write to it. The app writes "glancelot", the decoder
// "decoder", with less room.
struct LogLimits {
    qint64 fileBytes = 1024 * 1024;
    int files = 2;
};
class LogFile {
public:
    explicit LogFile(const QString& directory, LogLimits limits = {}, const QString& name = QStringLiteral("glancelot"));
    virtual ~LogFile() = default;
    // Blocks, so only the log's own thread calls it. False when the lines could not be written.
    bool append(const QList<QByteArray>& lines);
protected:
    virtual bool write(const QByteArray& bytes);
private:
    bool rotate();
    QString filePath(int index) const;
    QString directory, name;
    LogLimits limits;
};

inline constexpr int kAppCrashFiles = 5;
inline constexpr int kDecoderCrashFiles = 3;
inline constexpr qint64 kMaxCrashFileBytes = 2 * 1024 * 1024;

namespace detail {
// The rule for one system. Windows allows no ":" and "\\" in a name, so what follows them there is a path. Elsewhere they
// can be anywhere in one.
QString reducePaths(const QString& text, bool windowsNames);
// How many lines a process may write: a burst, then a steady rate. Time in milliseconds, from any start.
class LineLimit {
public:
    static constexpr double kBurst = 100, kPerSecond = 10;
    bool take(qint64 now);
private:
    double allowance = kBurst;
    qint64 last = 0;
};
bool flush(int milliseconds);
// Test seams: replace the step that writes the crash file, and crash on purpose. `kind` is access, abort, fatal, throw
// or overflow, and the call returns only for an unknown kind.
void setCrashWriterForTest(void (*writer)());
void crash(const QByteArray& kind);
}
}
