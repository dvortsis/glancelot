#pragma once
// E4: one question to a drive, away from the GUI thread. A drive that is gone can hold a call for a minute, and nothing can end that
// call. So each question has a thread of its own that owns only copies. It is left behind when nobody waits for it any more, also
// when the app ends. The callers see to it that there are only a few.
#include <QObject>
#include <QString>
#include <QThread>
#include <functional>
#include <memory>
#include <utility>

namespace glancelot::drive_look {
#ifdef GLANCELOT_FS_WATCH_TESTING
// Called on the thread that asks, right before it does. A test holds or records it there. Set it while nothing asks.
inline std::function<void(const QString&)> testHook;
inline int testStuckMs{}; // until a folder job that hangs is passed; 0: as in the app
inline int testPatienceMs{}; // until Back goes on without an answer, and until the view says that it waits; 0: as in the app
#endif
inline void before([[maybe_unused]] const QString& path) {
#ifdef GLANCELOT_FS_WATCH_TESTING
    if (const auto hook = testHook) hook(path); // a copy: the test may be over before it returns
#endif
}
// Runs `question` on its own thread and gives what it found to `answer` on the thread of `receiver`, if that still exists then.
inline void ask(QObject* receiver, std::function<int()> question, std::function<void(int)> answer) {
    const auto found = std::make_shared<int>(0);
    auto* thread = QThread::create([found, question = std::move(question)] { *found = question(); });
    QObject::connect(thread, &QThread::finished, receiver, [found, answer = std::move(answer)] { answer(*found); });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}
}
