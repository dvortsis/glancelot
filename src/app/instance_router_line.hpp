#pragma once
// B8A: the line between two processes of the app, and nothing above it: what is said on it is in instance_router.cpp. A Unix socket on
// Linux and a named pipe on Windows, both for this user, this session and this level of rights only. Plain system calls, because a
// second process hands its photos over before any Qt application object exists.
#include <QByteArray>
#include <QDeadlineTimer>
#include <QList>
#include <QString>
#include <atomic>
#include <memory>
#include <utility>

namespace glancelot::instance {
// One connection. Every call ends by its deadline.
class Line {
public:
    Line() = default;
    Line(Line&& other) noexcept : m_handle(std::exchange(other.m_handle, kNone)) {}
    Line& operator=(Line&& other) noexcept { if (this != &other) { close(); m_handle = std::exchange(other.m_handle, kNone); } return *this; }
    ~Line() { close(); }
    explicit operator bool() const { return m_handle != kNone; }
    QByteArray read(qsizetype size, QDeadlineTimer until, const std::atomic_bool* stop = nullptr); // exactly `size` bytes, or nothing; ends soon after `stop`
    bool write(const QByteArray& bytes, QDeadlineTimer until);
    bool gone() const;    // the other end has closed it
    bool trusted() const; // the other end is a process of this user, in this session, with the same rights
    void letComeToFront() const; // the other end may now bring its window to the front (Windows asks for this)
    void close();
private:
    friend class Listener;
    friend Line connectTo(const QString&, const QString&, QDeadlineTimer, bool*);
    using Handle = qintptr;
    static constexpr Handle kNone = -1;
    explicit Line(Handle handle) : m_handle(handle) {}
    Handle m_handle = kNone;
};

// The folder that holds one entry for each window's process, newest use first. Empty if this system has no safe place for it: then
// every photo opens in a window of its own.
QString folder(const QString& settingsDirectory);
struct Entry { QString name; qint64 used{}; };
QList<Entry> entries(const QString& folder);
void forget(const QString& folder, const QString& name); // the process behind this entry is gone

// `dead`: nobody is there any more. Without an answer and without `dead`, somebody is there but has no time.
Line connectTo(const QString& folder, const QString& name, QDeadlineTimer until, bool* dead);

// This process's own entry.
class Listener {
public:
    Listener();
    ~Listener();
    bool open(const QString& folder);
    QString name() const;
    enum class Event { Connected, Woken, Failed };
    Event wait(Line& line); // on the listening thread
    void wake();            // from any thread
    void used();            // moves this entry to the front
    void close();           // removes it; only when no thread waits any more
private:
    struct Private;
    std::unique_ptr<Private> d;
};
#ifdef GLANCELOT_INSTANCE_TESTING
inline std::atomic_bool testStranger{}; // the other end counts as another user's process
#endif
}
