#pragma once
// D2: how the capability model finds its facts. The decoder is asked through its own process, and a folder's drive on a thread of its
// own. Neither blocks the interface, and neither can hang it. Contract: docs/contracts/CAPABILITY.md.
#include "glancelot/io_scheduler.hpp"
#include <QByteArray>
#include <QMetaObject>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <functional>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

namespace glancelot::detail {

// Work that may never come back, such as a question to a drive that is gone. The owner can go at any time: an answer that comes later
// is dropped, and a thread that hangs is left behind with its pool.
class DetachedWork {
public:
    explicit DetachedWork(QObject* owner) : m_box(std::make_shared<Box>()) { m_box->owner = owner; m_pool->setMaxThreadCount(kThreads); }
    ~DetachedWork() {
        { const QMutexLocker lock(&m_box->mutex); m_box->owner = nullptr; }
        if (m_pool->waitForDone(200)) delete m_pool;
    }
    DetachedWork(const DetachedWork&) = delete;
    DetachedWork& operator=(const DetachedWork&) = delete;

    // `work` runs on a thread and holds only copies. `done` gets its result on the owner's thread. False: too many threads hang already.
    template <class Work, class Done> bool run(Work work, Done done) {
        if (m_pool->activeThreadCount() >= kThreads) return false;
        m_pool->start([box = m_box, work = std::move(work), done = std::move(done)] {
            auto answer = std::make_shared<const std::invoke_result_t<const Work&>>(work());
            const QMutexLocker lock(&box->mutex);
            if (box->owner) QMetaObject::invokeMethod(box->owner, [done, answer] { done(*answer); }, Qt::QueuedConnection);
        });
        return true;
    }
private:
    static constexpr int kThreads = 4;
    struct Box { QMutex mutex; QObject* owner{}; };
    std::shared_ptr<Box> m_box;
    QThreadPool* m_pool = new QThreadPool; // on the heap, so that it can be left behind
};

// What `glancelot-decoder --capabilities` said.
struct DecoderFacts {
    QStringList formats; // it opens these
    QStringList missing; // it would, but this installation has no reader for them
    QString qt;          // the version of its Qt
};
enum class DecoderFailure { NotStarted, TimedOut, Unusable };
// Nothing for an answer that isn't exactly what the decoder of this build says.
std::optional<DecoderFacts> decoderFacts(const QByteArray& output);

// Asks the decoder once. The process is killed at the deadline, and when this object goes.
class DecoderProbe {
public:
    using Done = std::function<void(const std::optional<DecoderFacts>&, DecoderFailure)>;
    DecoderProbe(QObject* owner, Done done);
    ~DecoderProbe();
    void start(const QString& program, int deadlineMs);
private:
    void finish(const std::optional<DecoderFacts>& facts, DecoderFailure failure);
    QObject* m_owner;
    Done m_done;
    QPointer<QProcess> m_process;
    QByteArray m_output;
    QTimer m_deadline;
};

// What a look at a folder and its drive found. The defaults mean "couldn't tell".
struct SourceFacts {
    enum class Reach { Unknown, Here, Gone };
    Reach reach{Reach::Unknown};
    std::optional<bool> readOnly;                       // the whole drive, as src/core/file_operations.cpp decides it
    StorageDeviceType storage{StorageDeviceType::Unknown};
    bool storageIsSetting{};                            // the person chose the kind of drive in the settings
};
// Reads the drive, so only on a thread that may hang. Keeps the kind of drive for the 64 drives seen last.
SourceFacts lookAtSource(const QString& directory);
}
