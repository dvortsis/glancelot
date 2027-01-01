#include "instance_router.hpp"
#include "file_lock.hpp"
#include "instance_router_line.hpp"
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <QtEndian>
#include <atomic>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace glancelot {
using namespace instance;
namespace {
constexpr char kStarting = 's', kRunning = 'r', kTaken = 't', kDeclined = 'n';
constexpr int kByteMs = 50;     // one byte for a line that is otherwise empty
constexpr qsizetype kLongestPath = 32768; // as on the command line (app/startup_intent.cpp)

// As name_guard::absolutePath() makes them. On Windows Qt also calls "C:a.png" and "/a.png" absolute, which depend on the process.
bool isWhole(const QString& path) {
#ifdef Q_OS_WIN
    return path.startsWith(QLatin1String("//")) || (path.size() > 2 && path[0].isLetter() && path[1] == QLatin1Char(':') && path[2] == QLatin1Char('/'));
#else
    return path.startsWith(QLatin1Char('/'));
#endif
}
}

struct InstanceRouter::Private {
    struct Waiting { Line line; QStringList paths; quint64 opening{}; };
    Options options;
    QString folder = instance::folder(options.settingsDirectory);
    Listener listener;
    std::thread thread;
    std::atomic_bool stopping{}, focused{};

    std::mutex mutex; // for what follows
    std::function<void()> arrived;
    std::vector<Waiting> waiting;
    QElapsedTimer since, last; // since this opening began, and since its last file
    quint64 opening{}, opened{};

    explicit Private(Options given) : options(std::move(given)) {}

    void serve() {
        for (;;) {
            Line line;
            const auto event = listener.wait(line);
            if (stopping) return;
            if (focused.exchange(false)) listener.used();
            if (event == Listener::Event::Failed) { failed(); return; }
            if (event == Listener::Event::Connected) receive(std::move(line));
        }
    }
    void failed() { // others find this entry, get no answer and open their photos themselves
        const std::lock_guard lock(mutex);
        waiting.clear();
    }
    void receive(Line line) {
        if (!line.trusted()) return;
        bool running = false;
        {
            const std::lock_guard lock(mutex);
            running = bool(arrived);
        }
        const QDeadlineTimer until(options.messageMs);
        if (!line.write(QByteArray(1, running ? kRunning : kStarting), until)) return;
        const QByteArray size = line.read(sizeof(quint32), until);
        if (size.isEmpty()) return;
        const auto bytes = qFromLittleEndian<quint32>(size.constData());
        if (bytes == 0 || bytes > quint32(kMostBytes)) return;
        const auto paths = pathsIn(line.read(qsizetype(bytes), until));
        if (!paths) return;
        std::function<void()> tell;
        {
            const std::lock_guard lock(mutex);
            if (waiting.size() >= std::size_t(kMostWaiting)) return;
            if (!last.isValid() || last.hasExpired(options.togetherMs) || since.hasExpired(options.mostTogetherMs)) { ++opening; since.start(); }
            last.start();
            waiting.push_back({std::move(line), *paths, opening});
            tell = arrived;
        }
        if (tell) tell();
    }
    enum class Answer { Taken, No, Unasked }; // Unasked: it has no time, or isn't one of those that count
    Answer ask(Line line, const QString& name, const QStringList& paths, bool newWindow) {
        const auto wait = [this](int ms) {
#ifdef GLANCELOT_INSTANCE_TESTING
            if (options.waits) options.waits(ms);
#endif
            return QDeadlineTimer(ms);
        };
        const QDeadlineTimer until = wait(options.answerMs);
        bool dead = false;
        if (!line) line = connectTo(folder, name, until, &dead);
        if (!line || !line.trusted()) return Answer::Unasked;
        const QByteArray state = line.read(1, until);
        if (state.isEmpty()) return Answer::Unasked;
        const bool starting = state[0] == kStarting;
        if (newWindow && !starting) return Answer::Unasked;
        line.letComeToFront();
        const QByteArray message = messageFor(paths);
        QByteArray size(sizeof(quint32), Qt::Uninitialized);
        qToLittleEndian(quint32(message.size()), size.data());
        if (!line.write(size + message, until)) return Answer::No;
        const QByteArray answer = line.read(1, starting ? wait(options.startMs) : until);
        return !answer.isEmpty() && answer[0] == kTaken ? Answer::Taken : Answer::No;
    }
};

InstanceRouter::InstanceRouter(Options options) : d(std::make_unique<Private>(std::move(options))) {}
InstanceRouter::~InstanceRouter() { stop(); }

bool InstanceRouter::handOver(const QStringList& paths, bool newWindow) {
    if (d->folder.isEmpty() || paths.isEmpty()) { listen(true); return false; }
    // Twice at most. The second time only windows count that have come since: of several files that are opened while the last window
    // hangs, the first gets a new one, and the others follow it there.
    QStringList asked;
    for (int turn = 0; turn < 2; ++turn) {
        Line line; // to the first one that is there
        QStringList there;
        {
            // Whether there is a window is asked and answered under the lock, so that of two first starts only one finds none. No wait
            // for an answer happens in here.
            FileLock lock(d->folder + "/lock");
            if (!lock.acquire(d->options.answerMs)) break;
            for (const Entry& entry : entries(d->folder)) {
                if (asked.contains(entry.name)) continue;
                bool dead = false;
                if (there.isEmpty()) line = connectTo(d->folder, entry.name, QDeadlineTimer(0), &dead);
                if (dead) forget(d->folder, entry.name);
                else there.append(entry.name);
            }
            if (there.isEmpty()) { listen(true); return false; }
        }
        // Only the one that was used last; but with `newWindow` the one that is starting can stand behind others.
        const QDeadlineTimer until(d->options.answerMs);
        for (const QString& name : there) {
            const auto answer = d->ask(std::exchange(line, Line()), name, paths, newWindow);
            if (answer == Private::Answer::Taken) return true;
            if (answer == Private::Answer::No || !newWindow || until.hasExpired()) break;
        }
        asked += there;
    }
    listen(true);
    return false;
}

void InstanceRouter::listen(bool ownFiles) {
    if (d->thread.joinable() || d->stopping || !d->listener.open(d->folder)) return;
    if (ownFiles) {
        const std::lock_guard lock(d->mutex);
        d->opening = d->opened = 1;
        d->since.start();
        d->last.start();
    }
    QThread::currentThread(); // Qt takes the first thread that it meets for the main one, and there may be no application object yet
    d->thread = std::thread([state = d.get()] { state->serve(); });
}

void InstanceRouter::started(std::function<void()> arrived) {
    bool something = false;
    {
        const std::lock_guard lock(d->mutex);
        d->arrived = arrived;
        something = !d->waiting.empty();
    }
    if (something && arrived) arrived();
}

QStringList InstanceRouter::take(bool accept) {
    std::vector<Private::Waiting> waiting;
    quint64 opened = 0;
    {
        const std::lock_guard lock(d->mutex);
        waiting.swap(d->waiting);
        opened = d->opened;
    }
    QStringList open;
    for (auto& one : waiting) {
        // A sender that has left has opened its files itself.
        if (one.line.gone() || !one.line.write(QByteArray(1, accept ? kTaken : kDeclined), QDeadlineTimer(kByteMs)) || !accept) continue;
        if (one.opening == opened) continue;
        opened = one.opening;
        open = one.paths;
    }
    const std::lock_guard lock(d->mutex);
    d->opened = opened;
    return open;
}

void InstanceRouter::used() {
    d->focused = true;
    d->listener.wake();
}

void InstanceRouter::stop() {
    d->stopping = true;
    if (d->thread.joinable()) {
        d->listener.wake();
        d->thread.join();
    }
    d->listener.close();
    const std::lock_guard lock(d->mutex);
    d->arrived = nullptr;
    d->waiting.clear();
}

QByteArray InstanceRouter::messageFor(const QStringList& paths) {
    QJsonArray list;
    qsizetype room = kMostBytes - 64; // for what stands around them
    for (const QString& path : paths) {
        room -= QJsonDocument(QJsonArray{path}).toJson(QJsonDocument::Compact).size();
        if (room < 0) break;
        list.append(path);
    }
    return QJsonDocument(QJsonObject{{"version", kVersion}, {"paths", list}}).toJson(QJsonDocument::Compact);
}

std::optional<QStringList> InstanceRouter::pathsIn(const QByteArray& message) {
    if (message.isEmpty() || message.size() > kMostBytes) return std::nullopt;
    const QJsonObject root = QJsonDocument::fromJson(message).object();
    if (root.value("version") != QJsonValue(kVersion) || !root.value("paths").isArray()) return std::nullopt;
    QStringList paths;
    const QJsonArray list = root.value("paths").toArray();
    for (const QJsonValue& value : list) {
        const QString path = value.toString();
        // What the command line allows. The sender has made it absolute, because "here" is another folder in this process.
        if (path.isEmpty() || path.contains(QChar(0)) || path.size() > kLongestPath || !isWhole(path)) return std::nullopt;
        paths.append(path);
    }
    if (paths.isEmpty()) return std::nullopt;
    return paths;
}
}
