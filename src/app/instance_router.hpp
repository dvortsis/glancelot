#pragma once
// B8A (F068, UX-08): a photo that is opened from the file manager while the app runs goes to the window that was used last. Each window
// is a process of its own, so each has an endpoint of its own; there is no process in the middle that could fail.
//
// The new process asks before it loads anything. What it may say is a list of paths and nothing else. It ends only when the other one's
// interface has taken them. Whatever goes wrong before that (nobody there, no answer in time, a question on screen, the other one
// ends) means that it opens the photos itself. In doubt a photo opens twice, never not at all. What belongs to an opening that is on
// screen already isn't opened any more, but the window gets to know of it (Arrivals::more) and names what nobody can step to.
//
// A process that is still starting says so, and is given longer: that is how several files, for which the file manager starts one
// process each, end up in one window.
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>
#include <optional>

namespace glancelot {
class InstanceRouter {
public:
    struct Options {
        QString settingsDirectory; // processes with other settings never meet
        int answerMs = 300;        // for a window that runs
        int startMs = 10000;       // for one that is still starting
        int togetherMs = 700;       // files that follow each other faster than this belong to one opening...
        int mostTogetherMs = 15000; // ...for at most this long; a slow machine needs some seconds to start a hundred processes
        int messageMs = 1000;      // for a sender that has connected; its message is ready then
        int lockMs = 2000;         // nobody waits for a window while holding the lock, but a hundred processes can stand in line for it
#ifdef GLANCELOT_INSTANCE_TESTING
        std::function<void(int)> waits; // before each wait for an answer, with its time
#endif
    };
    explicit InstanceRouter(Options options);
    ~InstanceRouter();
    InstanceRouter(const InstanceRouter&) = delete;
    InstanceRouter& operator=(const InstanceRouter&) = delete;

    // For a start with files: true when a window has taken them, and this process has nothing left to do. Otherwise this process is
    // reachable from now on. With `newWindow` only a window that is starting right now counts, so that files opened together stay together.
    bool handOver(const QStringList& paths, bool newWindow);
    // For every other start that others may reach. `ownFiles`: it opens files itself, and what follows at once belongs to them.
    // `newWindow`: this window takes nothing else.
    void listen(bool ownFiles, bool newWindow = false);
    // The interface is there. `arrived` is called on another thread whenever there is something to take, now too if there is.
    void started(std::function<void()> arrived);
    // `open`: the files of a new opening. `more`: those that belong to it, or to the one on screen; their senders have ended.
    struct Arrivals { QStringList open, more; };
    Arrivals take(bool accept); // without `accept` the senders keep their files
    void used(); // this window has the focus
    void stop(); // no more; whoever still waits keeps the files

    static constexpr int kVersion = 1;
    static constexpr qsizetype kMostBytes = 256 * 1024;
    static constexpr int kMostWaiting = 256;
    static QByteArray messageFor(const QStringList& paths); // as many as there is room for; handOver() sends all of them or none
    static std::optional<QStringList> pathsIn(const QByteArray& message);
private:
    struct Private;
    std::unique_ptr<Private> d;
};
}
