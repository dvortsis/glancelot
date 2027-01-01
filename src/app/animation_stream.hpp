#pragma once
// ANIMATION-STREAM: has the pictures of an animation, or the pages of a document, read by a decoder process and keeps those
// around the one that is shown, up to a limit in bytes and in number. Qt's GIF and WebP readers only go forward, so an earlier picture
// that isn't kept any more means reading from the start again.
#include "name_guard.hpp"
#include "opened_online.hpp"
#include "transfer_segment.hpp"
#include "../worker/decode_protocol.hpp"
#include <QColorSpace>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QProcess>
#include <QStringList>
#include <QThreadPool>
#include <algorithm>
#include <atomic>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace glancelot::detail {

// For tests. Change them only while no animation is open.
struct AnimationTestHooks {
    static inline std::atomic<qint64> memoryLimit{0};      // in place of the PC's own figures, if not 0
    static inline std::atomic<qint64> wholeLimit{0};       // with memoryLimit, for an animation that fits as a whole
    static inline std::atomic<qint64> keptBytes{0};        // by all animations together, also closed ones until they are freed
    static inline std::atomic<qint64> mostBytes{0};        // the most that keptBytes has been
    static inline std::atomic<int> patience{1000};         // ms, for a read to end before its thread is left behind
    static inline std::atomic<qint64> mostHeld{0};         // in place of AnimationThread::kMostHeld, if not 0
    static inline std::atomic<int> opened{0};              // how many files the controllers were given
    static inline std::atomic<qint64> looked{0};           // how often a picture was looked up or dropped
    static inline std::function<void(int)> beforeRead;     // on the worker, with the number of the picture; -1: before counting; -4: some more were counted
    static inline QString program;                         // in place of glancelot-decoder, with these in front of its arguments
    static inline QStringList arguments;
    static inline std::atomic<int> deadline{15000};        // ms, for one answer of the decoder process: as long as a photo may take
    static inline std::atomic<int> processes{0};           // that run now
    static inline std::atomic<int> started{0};             // all of them
    static inline std::atomic<bool> noRoom{false};         // there is no memory for the segment of a picture
    static inline std::atomic<bool> noCopy{false};         // nor for the viewer's own copy
    static inline std::atomic<int> checks{0};              // how often a process that waits was looked at
};

// What the pictures of one animation may take, in bytes.
struct AnimationMemory {
    qint64 window; // for those around the shown one: 256 MB, which is 32 of 1920 x 1080 pixels
    qint64 whole;  // for an animation that fits in it as a whole, so that it is read only once
};

// Less on a PC with less than 8 GB of memory or with little of it free, but at least 64 MB. A whole animation gets 512 MB
// on a PC with 16 GB, of which the system reports a little less. Each window is a program of its own, so each can take that
// much. Available is 0 if it isn't known.
inline AnimationMemory animationMemory(quint64 physical, quint64 available) {
    constexpr quint64 MB = quint64(1) << 20;
    const quint64 room = (std::min)(physical / 32, available ? available / 4 : physical);
    const qint64 window = qint64(std::clamp(room, 64 * MB, 256 * MB));
    const bool large = physical >= 15 * 1024 * MB && (!available || available / 4 >= 512 * MB);
    return {window, large ? qint64(512 * MB) : window};
}

// The limit in a file of Linux's control groups; 0 if it has none.
inline quint64 memoryLimitIn(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(32).trimmed().toULongLong() : 0; // "max" isn't a number
}

inline AnimationMemory animationMemory() {
    if (const qint64 limit = AnimationTestHooks::memoryLimit) return {limit, (std::max)(limit, qint64(AnimationTestHooks::wholeLimit))};
#ifdef Q_OS_WIN
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status)) return animationMemory(status.ullTotalPhys, status.ullAvailPhys);
#else
    if (const long pages = sysconf(_SC_PHYS_PAGES), size = sysconf(_SC_PAGESIZE); pages > 0 && size > 0) {
        quint64 physical = quint64(pages) * quint64(size);
        for (const char* limit : {"/sys/fs/cgroup/memory.max", "/sys/fs/cgroup/memory/memory.limit_in_bytes"}) // a container's
            if (const quint64 most = memoryLimitIn(QString::fromLatin1(limit))) physical = (std::min)(physical, most);
        return animationMemory(physical, 0);
    }
#endif
    return animationMemory(0, 0);
}

struct AnimationPicture {
    QImage image; // none if the file has this picture, but it is damaged
    int delay = 100; // ms
};
using AnimationPictures = std::map<int, AnimationPicture>;

// What a picture takes: its pixels, and about what is needed to keep track of it.
constexpr qint64 kPictureCost = 1024;
constexpr int kMostDelay = 655350; // ms, the longest that a GIF can ask for; a WebP file can ask for hours
inline qint64 costOf(const AnimationPicture& picture) { return picture.image.sizeInBytes() + kPictureCost; }

// Why there are no more pictures.
enum class AnimationProblem {
    None,
    File,   // it can't be read, or isn't the same one any more
    Decoder, // the decoder process stopped, took too long, or gave an answer that makes no sense
    Memory   // there isn't enough for the picture
};

// What the decoder process answers.
struct AnimationOpened {
    bool several = false; // else a still picture
    bool pages = false;
    int count = 0; // 0: not known yet
    qint64 held = 0; // about what the process takes
};
struct AnimationCounted {
    int count = 0;
    bool done = false;
};
struct AnimationRead {
    bool left = false; // nobody waits for it any more, and it wasn't found yet
    bool end = false; // there is no such picture
    int count = 0;    // how many there are, then
    std::optional<qint64> held;
    AnimationPicture picture;
};

// The decoder process that reads one file (src/worker/animation_reader.hpp), for as long as its animation is open. It is
// started, used and ended on one thread, which waits for each answer. Once the animation is closed, that takes some
// milliseconds at most. Nothing that the process says is taken on trust.
class AnimationDecoder {
public:
    AnimationDecoder(const QString& path, const std::atomic<bool>& stop) : m_program(program()), m_path(name_guard::absolutePath(path)), m_stop(stop) {}
    ~AnimationDecoder() { end(); }
    AnimationDecoder(const AnimationDecoder&) = delete;
    AnimationDecoder& operator=(const AnimationDecoder&) = delete;

    // Each of these gives nothing if it fails, and then problem() says why.
    std::optional<AnimationOpened> open() {
        QJsonObject request{{"do", "open"}};
        if (m_size >= 0) {
            request["size"] = m_size;
            request["changed"] = m_changed;
        }
        if (!running()) start();
        const QJsonObject answer = ask(std::move(request));
        if (answer.isEmpty()) return std::nullopt;
        const QString kind = answer.value("kind").toString();
        const AnimationOpened opened{kind == "animation" || kind == "pages", kind == "pages", answer.value("count").toInt(), heldIn(answer)};
        const qint64 size = answer.value("size").toInteger(-1);
        const bool known = kind == "still" || (opened.several && size >= 0 && (opened.count == 0 || opened.count > 1));
        if (answer.value("phase").toString() != "opened" || !known) return lost();
        if (opened.several && m_size < 0) {
            m_size = size;
            m_changed = answer.value("changed").toInteger();
        }
        return opened;
    }
    std::optional<AnimationCounted> count() {
        const QJsonObject answer = ask({{"do", "count"}});
        if (answer.isEmpty()) return std::nullopt;
        const AnimationCounted counted{answer.value("count").toInt(-1), answer.value("done").toBool()};
        if (answer.value("phase").toString() != "count" || counted.count < (counted.done ? 1 : 0)) return lost();
        return counted;
    }
    // Keep: with its pixels. A picture without them is damaged, or wasn't to be kept. Wanted: asked while the process looks for
    // the page, which can take long in a large document on a slow drive.
    std::optional<AnimationRead> read(int number, bool keep, const std::function<bool()>& wanted) {
        const QJsonObject request{{"do", "read"}, {"number", number}, {"keep", keep}};
        QJsonObject answer = ask(request);
        // The process still looks for this page. Each answer comes within the deadline and has found more of them.
        for (int found = 0; answer.value("phase").toString() == "wait"; answer = ask(request)) {
            const int count = answer.value("count").toInt();
            if (count <= found || count > number) return lost();
            found = count;
            if (!wanted()) {
                AnimationRead left;
                left.left = true;
                return left;
            }
        }
        if (answer.value("phase").toString() == "room") {
            const qint64 bytes = answer.value("bytes").toInteger();
            m_segment.reset(); // the process has let go of it
            if (!keep || bytes <= 0 || bytes > kMaxPictureBytes) return lost();
            m_segment = std::make_unique<TransferSegment>(newTransferKey());
            if (AnimationTestHooks::noRoom || !m_segment->create(bytes)) return lost(AnimationProblem::Memory);
            answer = ask({{"do", "room"}, {"key", m_segment->key()}});
        }
        if (answer.isEmpty()) return std::nullopt;
        AnimationRead read;
        read.end = answer.value("phase").toString() == "end";
        if (read.end) {
            read.count = answer.value("count").toInt(number);
            return read.count >= 0 && read.count <= number ? std::optional(read) : lost();
        }
        if (answer.value("phase").toString() != "picture" || answer.value("number").toInt(-1) != number) return lost();
        if (answer.contains("held")) read.held = heldIn(answer);
        if (const int delay = answer.value("delay").toInt(); delay > 0) read.picture.delay = (std::min)(delay, kMostDelay);
        if (!keep || answer.value("damaged").toBool()) return read;
        const int width = answer.value("width").toInt(), height = answer.value("height").toInt();
        if (!m_segment || width <= 0 || height <= 0 || width > kMaxPictureSide || height > kMaxPictureSide || qint64(width) * height * 4 > (std::min)(m_segment->size(), kMaxPictureBytes)) return lost();
        if (!AnimationTestHooks::noCopy) read.picture.image = QImage(static_cast<const uchar*>(m_segment->constData()), width, height, qsizetype(width) * 4, QImage::Format_RGBA8888).copy();
        if (read.picture.image.isNull()) return lost(AnimationProblem::Memory); // the picture itself is good
        read.picture.image.setColorSpace(QColorSpace::SRgb);
        return read;
    }
    // Closes the file until the next read. False if the process has ended.
    bool release() { return !ask({{"do", "release"}}).isEmpty() || running(); }
    AnimationProblem problem() const { return m_problem; }
    // Between two requests: whether the process that opened the file is still there, and quiet. It may have ended, or have
    // written something that nobody asked for.
    bool running() {
        return m_process && m_process->state() != QProcess::NotRunning && !m_process->waitForFinished(0) && m_process->bytesAvailable() == 0;
    }
    void end() {
        if (m_process) {
            if (m_process->state() != QProcess::NotRunning) {
                m_process->kill();
                m_process->waitForFinished(-1); // a segment that the process still has would stay behind, except on Windows
            }
            m_process.reset();
            --AnimationTestHooks::processes;
        }
        m_segment.reset();
    }

private:
    static QString program() {
        if (!AnimationTestHooks::program.isEmpty()) return AnimationTestHooks::program;
#ifdef Q_OS_WIN
        return QCoreApplication::applicationDirPath() + "/glancelot-decoder.exe";
#else
        return QCoreApplication::applicationDirPath() + "/glancelot-decoder";
#endif
    }
    static qint64 heldIn(const QJsonObject& answer) { return std::clamp(answer.value("held").toInteger(), qint64(0), qint64(1) << 40); }
    void start() {
        end();
        m_process = std::make_unique<QProcess>();
        m_process->setStandardErrorFile(QProcess::nullDevice()); // a codec can write a lot there
        ++AnimationTestHooks::processes;
        ++AnimationTestHooks::started;
        const QString opened = OpenedOnline::version(m_path);
        m_process->start(m_program, AnimationTestHooks::arguments + (opened.isEmpty() ? QStringList{} : QStringList{"--opened", opened}) + QStringList{"--animation", m_path});
    }
    // The answer to this request, or an empty one if there is none or the file can't be read.
    QJsonObject ask(QJsonObject request) {
        m_problem = AnimationProblem::None;
        if (!m_process) {
            lost();
            return {};
        }
        request["id"] = ++m_id;
        m_process->write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
        const QDeadlineTimer deadline(AnimationTestHooks::deadline.load());
        while (!m_stop && !deadline.hasExpired() && m_process->bytesAvailable() <= kMaxControlBytes) {
            if (!m_process->canReadLine()) {
                // In short waits, to see soon that the animation was closed.
                if (!m_process->waitForReadyRead(10) && m_process->state() == QProcess::NotRunning && !m_process->canReadLine()) break;
                continue;
            }
            QJsonParseError error;
            const QJsonObject answer = QJsonDocument::fromJson(m_process->readLine(), &error).object();
            if (error.error != QJsonParseError::NoError || answer.value("protocol").toInt() != kDecodeProtocolVersion) break;
            if (answer.value("id").toInteger() != m_id) continue; // to no question of now
            if (answer.value("phase").toString() != "failed") return answer;
            m_problem = AnimationProblem::File;
            return {};
        }
        lost();
        return {};
    }
    std::nullopt_t lost(AnimationProblem why = AnimationProblem::Decoder) {
        end();
        m_problem = m_stop ? AnimationProblem::None : why;
        return std::nullopt;
    }

    const QString m_program, m_path;
    const std::atomic<bool>& m_stop;
    std::unique_ptr<QProcess> m_process;
    std::unique_ptr<TransferSegment> m_segment; // for one picture at a time
    qint64 m_id = 0;
    qint64 m_size = -1, m_changed = 0; // of the file, once it was opened
    AnimationProblem m_problem = AnimationProblem::None;
};

// One thread, and about how much the decoder process that it waits for holds.
struct AnimationPool final : QThreadPool {
    std::atomic<qint64> held{0};
};

// Pictures of closed animations. The interface thread only hands them over; the next worker frees them before it reads.
class AnimationLeftovers {
public:
    void add(AnimationPictures&& pictures) {
        QMutexLocker lock(&m_mutex);
        m_pictures.push_back(std::move(pictures));
    }
    void free() {
        QMutexLocker lock(&m_mutex);
        auto gone = std::exchange(m_pictures, {});
        lock.unlock();
        for (AnimationPictures& pictures : gone) {
            qint64 bytes = 0;
            for (const auto& [number, picture] : pictures) bytes += costOf(picture);
            pictures.clear();
            AnimationTestHooks::keptBytes -= bytes;
        }
    }

private:
    QMutex m_mutex;
    std::vector<AnimationPictures> m_pictures;
};

// The thread that waits for the decoder process, one file at a time. A process that reads from a network share which has
// gone away can take minutes to end, also when it is stopped. Such a thread is left behind: its jobs own all they use, and
// it ends when the process does. For the interface thread only.
class AnimationThread {
public:
    // Further files wait until one of these returns.
    static constexpr int kMostLeft = 4;
    static constexpr qint64 kMostHeld = qint64(512) << 20; // by all of them together

    AnimationThread() = default;
    AnimationThread(const AnimationThread&) = delete;
    AnimationThread& operator=(const AnimationThread&) = delete;
    ~AnimationThread() {
        if (m_pool->waitForDone(AnimationTestHooks::patience)) delete m_pool;
        else leave(m_pool);
    }
    AnimationPool& pool() { return *m_pool; }
    // Whether this one may be left behind, too.
    bool mayBeLeft() const {
        if (left() >= kMostLeft) return false;
        const qint64 most = AnimationTestHooks::mostHeld;
        qint64 held = m_pool->held;
        for (const AnimationPool* pool : s_left) held += pool->held;
        return held <= (most ? most : kMostHeld);
    }
    void replaceWith(AnimationPool* pool) { leave(std::exchange(m_pool, pool)); }
    static AnimationPool* create() {
        auto* pool = new AnimationPool;
        pool->setMaxThreadCount(1);
        pool->setExpiryTimeout(-1); // the process object stays with its thread
        return pool;
    }
    // How many haven't returned yet.
    static int left() {
        std::erase_if(s_left, [](AnimationPool* pool) {
            if (!pool->waitForDone(0)) return false;
            delete pool;
            return true;
        });
        return int(s_left.size());
    }

private:
    static void leave(AnimationPool* pool) {
        pool->setExpiryTimeout(0);
        s_left.push_back(pool);
    }
    static inline std::vector<AnimationPool*> s_left;
    AnimationPool* m_pool = create();
};

// The interface thread says which picture it shows or waits for, and takes finished ones. All reading happens in the
// pool, which must have one thread only. notify is called on that thread, once until state() is called, and never after
// cancel().
class AnimationStream final : public std::enable_shared_from_this<AnimationStream> {
public:
    static constexpr int kLast = (std::numeric_limits<int>::max)(); // the last picture, while their number isn't known
    static constexpr int kMostPictures = 1024; // that are kept, however small
    struct State {
        bool still = false;    // no animation and no pages: nothing to show
        bool begun = false;    // the first picture was read
        bool animated = false; // not pages
        bool ready = false;    // enough pictures for playback to start
        bool settled = false;  // there was nothing left to read: all pictures are here, or as many as may be kept
        bool broken = false;   // no more pictures can be read
        bool waiting = false;  // the process has nothing to do now, and is there for the next picture
        int count = 0;         // 0: not known yet
        AnimationProblem problem = AnimationProblem::None; // if it is broken, or still because of it
    };

    AnimationStream(AnimationPool& pool, std::shared_ptr<AnimationLeftovers> leftovers, QString path, bool loop, bool watched, std::function<void()> notify)
        : m_decoder(path, m_stop), m_leftovers(std::move(leftovers)), m_pool(&pool), m_notify(std::move(notify)), m_loop(loop), m_watched(watched) {}

    void start() {
        ++AnimationTestHooks::opened;
        QMutexLocker lock(&m_mutex);
        wake();
    }
    // Ends reading soon. What it returns becomes true when the thread has come to the end of this animation.
    std::shared_ptr<const std::atomic<bool>> cancel() {
        m_stop = true;
        QMutexLocker lock(&m_mutex);
        m_notify = nullptr;
        m_leftovers->add(std::exchange(m_pictures, {}));
        auto passed = std::make_shared<std::atomic<bool>>(false);
        m_pool->start([self = shared_from_this(), passed] {
            self->close();
            self->m_leftovers->free();
            *passed = true;
        });
        return passed;
    }
    // Reads with this pool, because the other one's thread doesn't come back. False if it has just done so.
    bool moveTo(AnimationPool& pool) {
        QMutexLocker lock(&m_mutex);
        if (m_entered) return false;
        m_pool = &pool;
        ++m_turn; // what waits in the other pool does nothing
        if (m_running) post();
        return true;
    }
    // Ends the process if it has stopped, or writes, while nothing is read. The next read starts another one. False if none
    // waits now: state() says when there is one again.
    bool check() {
        QMutexLocker lock(&m_mutex);
        if (!m_waiting || m_stop) return false;
        ++AnimationTestHooks::checks;
        m_pool->start([self = shared_from_this()] {
            if (self->m_open && !self->m_decoder.running()) self->close();
        });
        return true;
    }
    // While nobody sees the animation, nothing is read.
    void watch(bool watched) {
        QMutexLocker lock(&m_mutex);
        m_watched = watched;
        wake();
    }
    State state() {
        QMutexLocker lock(&m_mutex);
        m_notified = false;
        return {m_still, m_begun, m_animated, m_begun && (!m_running || enoughAhead()), m_settled, m_broken, m_waiting, m_counted ? m_count : 0, m_problem};
    }
    std::optional<AnimationPicture> picture(int number) const {
        QMutexLocker lock(&m_mutex);
        const AnimationPicture* found = find(number);
        return found && !found->image.isNull() ? std::optional(*found) : std::nullopt;
    }
    // The file has this picture, but it is damaged.
    bool unreadable(int number) const {
        QMutexLocker lock(&m_mutex);
        const AnimationPicture* found = find(number);
        return found && found->image.isNull();
    }
    // The picture that is shown or waited for. The step is -1 while the user goes back. Retry: try a broken file again.
    void focus(int number, int step, bool loop, bool retry) {
        QMutexLocker lock(&m_mutex);
        if (std::exchange(m_loop, loop) != loop) m_run = 0;
        qint64 moved = qint64(number) - m_focus;
        if (moved == -1) {
            m_run = has(m_focus) ? m_run + 1 : 0;
        } else {
            if (moved < 0 && wraps()) moved += m_count;
            m_run = moved >= 0 && moved <= m_run ? m_run - int(moved) : 0;
        }
        m_focus = number;
        m_back = step < 0;
        if (retry) {
            m_broken = false;
            m_problem = AnimationProblem::None;
        }
        wake();
    }

private:
    enum class Job { None, Begin, Read, Count };

    // With the mutex held, from here on.
    void wake() {
        if (m_running || m_stop) return;
        if (next().first != Job::None) {
            m_running = true;
            m_waiting = false;
            post();
        } else if (m_watched) {
            m_settled = true; // also if the last picture came while nobody saw the animation
        }
    }
    void post() {
        m_pool->start([self = shared_from_this(), turn = m_turn] { self->run(turn); });
    }
    const AnimationPicture* find(int number) const {
        ++AnimationTestHooks::looked;
        const auto found = m_pictures.find(number);
        return found == m_pictures.end() ? nullptr : &found->second;
    }
    bool has(int number) const { return find(number); }
    bool wraps() const { return m_loop && m_counted; }
    // The number of the picture so far from the focus, or -1 if there is none.
    int numberAt(int distance) const {
        const qint64 number = qint64(m_focus) + distance;
        if (number >= 0 && (!m_counted || number < m_count)) return int(number);
        return wraps() && qAbs(distance) < m_count ? int((number + m_count) % m_count) : -1;
    }
    // How many pictures may be kept. One more than the shown one lets playback go on while the next is read, and two more
    // make up for a slow one, so these may take twice the window. If not even two fit in that, each is read when it is due.
    qint64 room() const {
        const qint64 cost = (std::max)(kPictureCost, m_largest), least = m_animated ? std::clamp(2 * m_memory.window / cost, qint64(1), qint64(3)) : 1;
        return std::clamp(m_memory.window / cost, least, qint64(kMostPictures));
    }
    // More than the window, for an animation that then never has to be read again. While the number of pictures isn't
    // known, those read so far count.
    void chooseWhole() {
        const qint64 count = m_counted ? m_count : qint64(m_pictures.size()) + 1;
        m_whole = m_animated && count <= kMostPictures && m_largest * count <= m_memory.whole;
    }
    bool allFit() const { return m_counted && room() >= m_count; }
    int around() const { return int(room() - 1); }
    int behind() const { return (std::max)(around() > 2 ? 1 : 0, around() * (m_back ? 3 : 1) / 4); }
    int ahead() const { return allFit() ? m_count - 1 : around() - behind(); }
    bool kept(int number) const {
        if (m_whole || allFit()) return true;
        const qint64 distance = qint64(number) - m_focus;
        if (distance >= -behind() && distance <= ahead()) return true;
        if (!wraps()) return false;
        const qint64 forward = (distance + m_count) % m_count;
        return forward <= ahead() || m_count - forward <= behind();
    }
    // Takes out what isn't kept: up to two ranges of numbers.
    AnimationPictures dropFar() {
        AnimationPictures gone;
        if (m_whole || allFit()) return gone;
        const auto drop = [&](qint64 from, qint64 end) { // without the end
            if (from >= kLast) return;
            for (auto at = m_pictures.lower_bound(int((std::max)(from, qint64(0)))); at != m_pictures.end() && at->first < end;) {
                ++AnimationTestHooks::looked;
                m_bytes -= costOf(at->second);
                gone.insert(m_pictures.extract(at++));
            }
        };
        const qint64 first = qint64(m_focus) - behind(), last = qint64(m_focus) + ahead();
        if (!wraps()) {
            drop(0, first);
            drop(last + 1, kLast);
        } else if (last - first + 1 < m_count) {
            const qint64 from = (first + m_count) % m_count, to = last % m_count;
            if (from > to) drop(to + 1, from);
            else {
                drop(0, from);
                drop(to + 1, m_count);
            }
        }
        m_run = (std::min)(m_run, ahead());
        return gone;
    }
    // Whether the pictures from the shown one on last long enough for something else to be done first.
    bool enoughAhead() const {
        qint64 time = 0;
        for (int distance = 0, end = (std::min)(ahead(), 100); distance <= end; ++distance) {
            const int number = numberAt(distance);
            if (number < 0) return true;
            const AnimationPicture* found = find(number);
            if (!found) return false;
            if (!found->image.isNull()) time += (std::max)(found->delay, 10); // none is shown for less
            if (distance > 0 && time >= 250) return true;
        }
        return true;
    }
    // What to do now, and for which picture. Reading ahead waits until a few pictures are missing, then goes on until none is.
    std::pair<Job, int> next() {
        if (m_still || m_broken || !m_watched) return {Job::None, 0};
        if (!m_opened) return {Job::Begin, 0};
        if (m_focus == kLast && !m_counted) return {Job::Count, 0};
        if (m_counted && m_focus >= m_count) return {Job::None, 0}; // the interface thread puts that right
        if (!has(m_focus)) return {Job::Read, m_focus};
        if (!m_counted && (m_countNext || enoughAhead())) return {Job::Count, 0}; // a little after each picture
        if (m_back) {
            int nearest = 0, farthest = 0;
            for (int distance = 1; distance <= behind(); ++distance) {
                const int number = numberAt(-distance);
                if (number < 0) break;
                if (has(number)) continue;
                if (!nearest) nearest = distance;
                farthest = distance;
            }
            if (nearest && (m_filling || nearest <= behind() / 2 + 1)) {
                m_filling = true;
                return {Job::Read, numberAt(m_pages ? -nearest : -farthest)};
            }
        }
        for (const int end = ahead(); m_run < end; ++m_run) { // from where the last search ended
            const int number = numberAt(m_run + 1);
            if (number < 0) break;
            if (has(number)) continue;
            if (!m_filling && !allFit() && m_run + 1 > end - end / 4) break;
            m_filling = true;
            return {Job::Read, number};
        }
        m_filling = false;
        return m_counted ? std::pair{Job::None, 0} : std::pair{Job::Count, 0};
    }
    void tell() {
        if (m_notify && !std::exchange(m_notified, true)) m_notify();
    }

    // On the worker, without the mutex, from here on.
    void run(int turn) {
        {
            QMutexLocker lock(&m_mutex);
            if (turn != m_turn) return;
            m_entered = true;
        }
        m_leftovers->free(); // never the pictures of two animations at once
        if (m_open && !m_decoder.running()) close(); // it ended while nothing was read, so another one goes on
        for (;;) {
            QMutexLocker lock(&m_mutex);
            const auto [job, number] = m_stop ? std::pair{Job::None, 0} : next();
            if (job == Job::None) {
                m_running = false;
                const bool complete = m_still || (m_counted && qint64(m_pictures.size()) >= m_count);
                if (m_watched && !m_stop) {
                    m_settled = true;
                    tell();
                }
                lock.unlock();
                if (complete || (m_open && !m_decoder.release())) close();
                lock.relock();
                if (!m_open || m_running || m_stop) return;
                m_waiting = true; // also while nobody sees the animation
                tell();
                return;
            }
            lock.unlock();
            if (job == Job::Begin) begin();
            else if (job == Job::Count) count();
            else read(number);
        }
    }
    void close() {
        m_open = false;
        m_decoder.end();
        m_pool->held = 0;
        QMutexLocker lock(&m_mutex);
        m_waiting = false;
    }
    // From the first picture on.
    std::optional<AnimationOpened> open() {
        const auto opened = m_decoder.open();
        m_open = opened && opened->several;
        m_next = 0;
        m_pool->held = opened ? opened->held : 0;
        return opened;
    }
    void begin() {
        const auto opened = open();
        const AnimationMemory memory = animationMemory();
        QMutexLocker lock(&m_mutex);
        m_opened = true;
        m_still = !m_open;
        if (!opened) m_problem = m_decoder.problem();
        m_pages = m_open && opened->pages;
        m_animated = !m_pages;
        m_count = m_open ? opened->count : 0;
        m_counted = m_count > 0;
        m_memory = memory;
    }
    void count() {
        if (!m_open && !reopen()) return;
        if (AnimationTestHooks::beforeRead) AnimationTestHooks::beforeRead(-1);
        const auto counted = m_decoder.count();
        if (AnimationTestHooks::beforeRead) AnimationTestHooks::beforeRead(-4);
        QMutexLocker lock(&m_mutex);
        m_countNext = false;
        if (!counted) {
            lock.unlock();
            stopReading();
        } else if (counted->done) {
            m_count = counted->count;
            m_counted = true;
            tell();
        }
    }
    void read(int wanted) {
        if ((!m_open || (!m_pages && m_next > wanted)) && !reopen()) return;
        dropPictures(); // before there is one more
        const int number = m_pages ? wanted : m_next;
        if (AnimationTestHooks::beforeRead) AnimationTestHooks::beforeRead(number);
        bool keep = false; // else it is only on the way to a later one
        int focus = 0;
        {
            QMutexLocker lock(&m_mutex);
            keep = kept(number) && !has(number);
            focus = m_focus;
        }
        auto read = m_decoder.read(number, keep, [&] {
            QMutexLocker lock(&m_mutex);
            return m_focus == focus || m_focus == number;
        });
        if (!read) return stopReading();
        if (read->left) return; // the user went elsewhere, so that comes first
        if (read->end) return endAt(read->count);
        if (read->held) m_pool->held = *read->held;
        m_next = number + 1;
        if (!keep) return;
        AnimationPicture& picture = read->picture;
        {
            QMutexLocker lock(&m_mutex);
            if (m_stop || !kept(number)) return; // cancel() has taken the others, or the focus has moved
            const qint64 cost = costOf(picture);
            m_largest = (std::max)(m_largest, cost);
            m_bytes += cost;
            const qint64 all = AnimationTestHooks::keptBytes += cost;
            if (all > AnimationTestHooks::mostBytes) AnimationTestHooks::mostBytes = all;
            m_pictures.emplace(number, std::move(picture));
            chooseWhole();
            m_begun = m_countNext = true;
        }
        dropPictures(); // if this one is larger than the others
        QMutexLocker lock(&m_mutex);
        tell();
    }
    // The same file once more.
    bool reopen() {
        open();
        if (!m_open) stopReading();
        return m_open;
    }
    void dropPictures() {
        QMutexLocker lock(&m_mutex);
        const qint64 before = m_bytes;
        AnimationPictures gone = dropFar();
        const qint64 freed = before - m_bytes;
        lock.unlock();
        gone.clear();
        AnimationTestHooks::keptBytes -= freed;
    }
    void stopReading() {
        const AnimationProblem problem = m_decoder.problem();
        close(); // else the process could keep the file open
        QMutexLocker lock(&m_mutex);
        (m_begun ? m_broken : m_still) = true;
        m_problem = problem;
    }
    // The file has fewer pictures than its headers say, or the number wasn't known yet.
    void endAt(int number) {
        QMutexLocker lock(&m_mutex);
        if (number == 0) (m_begun ? m_broken : m_still) = true;
        m_next = kLast; // an earlier picture needs the file from its start
        if (number == 0) return;
        m_count = number;
        m_counted = true;
        tell();
    }

    std::atomic<bool> m_stop{false};

    // The worker's own
    AnimationDecoder m_decoder;
    bool m_open = false; // the process has the file and can go on
    int m_next = 0;      // the picture that it comes to next, if these aren't pages

    const std::shared_ptr<AnimationLeftovers> m_leftovers;

    mutable QMutex m_mutex; // for all below; the worker alone writes m_pages, and may read it without
    AnimationPool* m_pool; // stays the same once the worker has begun, which may then read it without, too
    std::function<void()> m_notify;
    AnimationPictures m_pictures;
    qint64 m_bytes = 0;
    int m_run = 0; // so many pictures behind the focus are here without a gap
    int m_focus = 0, m_count = 0, m_turn = 0;
    AnimationMemory m_memory{};
    qint64 m_largest = 0;
    AnimationProblem m_problem = AnimationProblem::None;
    bool m_whole = false, m_loop, m_watched, m_entered = false, m_back = false, m_pages = false, m_animated = false, m_counted = false;
    bool m_running = false, m_filling = true, m_opened = false, m_begun = false, m_still = false, m_broken = false, m_settled = false, m_waiting = false, m_notified = false, m_countNext = false;
};

} // namespace glancelot::detail
