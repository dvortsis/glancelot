#pragma once
#include "glancelot/recovery_checkpoint.hpp"
#include <memory>

namespace glancelot::recovery {
// Private controller worker. Jobs own this state and the immutable claim; no
// worker holds a QObject, controller pointer, or borrowed startup lifetime.
class Session {
public:
    struct Snapshot {
        bool beginFinished{},begun{},busy{},closing{},closed{};
        BeginResult beginning;
        std::optional<ResumeState> readOnlyResume; // validated on the worker after a failed begin; never authorizes writes
        CheckpointResult lastAttempt;
        quint64 acceptedSequence{},persistedSequence{};
        Status finalStatus;
    };
    explicit Session(WindowClaim);
    ~Session();
    Session(const Session&)=delete;
    Session& operator=(const Session&)=delete;
    bool accept(CheckpointInput); // replace only the latest pending value
    Snapshot snapshot() const;
    bool waitForIdle(int timeoutMs) const;
    // How long the last window's save may take after the window is gone. Three writes can be due: the one that
    // runs, the last position, and the mark of a normal close; each flushes two files. A wait ends with the last
    // write, so only a disk that hangs takes all of it.
    static constexpr int FinalCloseMs=10000;
    // Stop accepting navigation and request a final save/clean. A timeout is
    // never clean success; the still-running value-owned job remains safe.
    bool close(int timeoutMs,bool allowClean=true);
    // The two halves of close(), for work that can go on meanwhile. Until withinMs is over, the worker goes on
    // trying while another window writes, and tries a position again that could not be saved before.
    void beginClose(int withinMs,bool allowClean=true);
    bool waitClosed() const;
private:
    struct State;
    std::shared_ptr<State> state_;
    static void start(const std::shared_ptr<State>&);
    static void run(const std::shared_ptr<State>&);
};
}
