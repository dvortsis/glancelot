#pragma once
// ANIMATION-STREAM: reads the pictures of an animation, or the pages of a document, on a worker thread and keeps those
// around the one that is shown, up to a limit in bytes and in number. Qt's GIF and WebP readers only go forward, so an earlier picture
// that isn't kept any more means reading from the start again.
#include "image_formats.hpp"
#include "shared_file_read.hpp"
#include <QDateTime>
#include <QElapsedTimer>
#include <QMutex>
#include <QMutexLocker>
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
#ifndef Q_OS_WIN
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
    static inline std::atomic<qint64> looked{0};           // how often a picture was looked up or dropped
    static inline std::function<void(int)> beforeRead;     // on the worker, with the number of the picture; -1: before counting; -2: a file was opened; -3: its pictures were counted, or the first two of a GIF; -4: some more of a GIF were counted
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

// The file for the reader. Every read fails once the animation is closed, which ends a long one early. Between reads the
// file can be closed, so that other programs can replace it; if they did, reads fail too.
class AnimationFile final : public QIODevice {
public:
    struct Identity {
        qint64 size = 0;
        QDateTime changed;
        bool operator==(const Identity&) const = default;
    };
    AnimationFile(const QString& path, const std::atomic<bool>& stop) : m_path(path), m_stop(stop) {}
    // False if the file can't be read, or isn't the expected one any more.
    bool start(std::optional<Identity>& expected) {
        m_identity = expected;
        if (!openFile()) return false;
        expected = m_identity;
        return open(QIODevice::ReadOnly);
    }
    void release() { m_file.close(); } // until the next read
    bool failed() const { return m_failed; } // else a missing picture means that the file has no more
    qint64 size() const override { return m_identity ? m_identity->size : 0; }
    bool seek(qint64 position) override {
        m_position = position;
        return QIODevice::seek(position);
    }

protected:
    qint64 readData(char* data, qint64 most) override {
        qint64 count = -1;
        if (!m_stop && (m_file.isOpen() || openFile()) && m_file.seek(m_position)) count = m_file.read(data, most);
        if (count < 0 || (count < most && m_position + count < size())) { // also a part, if the file has become shorter
            m_failed = true;
            return -1;
        }
        m_position += count;
        return count;
    }
    qint64 writeData(const char*, qint64) override { return -1; }

private:
    bool openFile() {
        if (!openSharedRead(m_file, m_path)) return false; // never blocks delete or rename-away (EN-11)
        const Identity found{m_file.size(), m_file.fileTime(QFileDevice::FileModificationTime)};
        if (!m_identity) m_identity = found;
        if (*m_identity == found) return true;
        m_file.close();
        return false;
    }

    const QString m_path;
    const std::atomic<bool>& m_stop;
    QFile m_file;
    std::optional<Identity> m_identity;
    qint64 m_position = 0;
    bool m_failed = false;
};

// Counts the pictures of a GIF from its block headers, in small parts, so that reading pictures can go on in between.
// QImageReader::imageCount goes through the whole file at once.
class GifPictureCount {
public:
    int count() const { return m_count; }
    bool done() const { return m_done; }
    // Goes on for up to 256 KB, or until it has found enough pictures. The place of the source stays as it is.
    void step(QIODevice& source, int enough = (std::numeric_limits<int>::max)()) {
        const qint64 position = source.pos(), start = m_at;
        const QByteArray part = bytesAt(source, start, (std::min)(source.size() - start, qint64(1) << 18));
        source.seek(position);
        const auto holds = [&](qint64 bytes) { return m_at + bytes <= start + part.size(); };
        const auto byte = [&](qint64 at) { return uchar(part[m_at - start + at]); };
        const auto table = [](uchar flags) { return flags & 0x80 ? 3 * (qint64(2) << (flags & 7)) : 0; };
        while (m_count < enough) {
            if (m_place == Place::CodeSize) {
                if (!holds(1)) break;
                m_done = byte(0) > 12; // the reader stops at such a picture
                if (m_done) return;
                ++m_at;
                m_place = Place::Data;
            } else if (m_place == Place::Data) { // parts, each with its length in front; the last has none
                while (holds(1) && byte(0) != 0) m_at += 1 + byte(0);
                if (!holds(1)) break;
                ++m_at;
                m_place = Place::Block;
            } else if (m_at == 0) {
                if (!holds(13)) break;
                m_at = 13 + table(byte(10));
            } else if (!holds(1)) {
                break;
            } else if (byte(0) == '!') {
                if (!holds(2)) break;
                m_at += 2;
                m_place = Place::Data;
            } else if (byte(0) == ',') {
                if (!holds(10)) break;
                ++m_count;
                m_at += 10 + table(byte(9));
                m_place = Place::CodeSize;
            } else { // the end, or something unknown, where the reader stops too
                m_done = true;
                return;
            }
        }
        if (m_count < enough && (part.isEmpty() || start + part.size() >= source.size())) m_done = true;
    }

private:
    enum class Place { Block, CodeSize, Data } m_place = Place::Block;
    qint64 m_at = 0;
    int m_count = 0;
    bool m_done = false;
};

struct AnimationPicture {
    QImage image; // none if the file has this picture, but it is damaged
    int delay = 100; // ms
};
using AnimationPictures = std::map<int, AnimationPicture>;

// What a picture takes: its pixels, and about what is needed to keep track of it.
constexpr qint64 kPictureCost = 1024;
inline qint64 costOf(const AnimationPicture& picture) { return picture.image.sizeInBytes() + kPictureCost; }

// The most that a picture of this size takes. The reader refuses larger ones than its limit, if it has one.
inline qint64 mostBytesOf(QSize size, int perPixel = 4) {
    const qint64 limit = qint64(QImageReader::allocationLimit()) << 20, most = limit > 0 ? limit : qint64(1) << 40;
    const qint64 pixels = qint64(size.width()) * size.height();
    return size.isEmpty() || pixels > most / perPixel ? most : pixels * perPixel;
}

// About the most that a reader holds, from the first bytes and the size of its file: the canvas and the picture that it
// reads, and all of a WebP file, twice if it is read again as one with alpha. Pages can differ in size, so not for these.
inline qint64 mostHeldFor(const QByteArray& first, qint64 fileSize) {
    const auto number = [&](qsizetype at, int bytes) {
        int value = 0;
        while (bytes-- > 0) value = value << 8 | uchar(first[at + bytes]);
        return value;
    };
    const QByteArray format = formatsByFirstBytes(first).value(0);
    if (format == "gif" && first.size() >= 10) return 2 * mostBytesOf({number(6, 2), number(8, 2)});
    if (format == "webp" && first.size() >= 30 && first.mid(12, 4) == "VP8X" && (first[20] & 2))
        return 2 * fileSize + 2 * mostBytesOf({number(24, 3) + 1, number(27, 3) + 1});
    return format == "webp" || format == "ico" ? fileSize : 0;
}

// The same for a page: the page, its strips, and these as they are in the file.
inline qint64 mostHeldForPage(QSize size, int perPixel, qint64 fileSize) {
    const qint64 page = mostBytesOf(size, perPixel);
    return 2 * page + (std::min)(page, fileSize);
}

// One thread, and about how much the reader that works in it holds.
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

// The thread that reads, one file at a time. A read of a network share that has gone away can take minutes, and nothing
// ends it. Such a thread is left behind: its jobs own all they use, and it ends when the read returns. For the interface
// thread only.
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
        pool->setExpiryTimeout(-1); // the reader's objects stay with their thread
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
        bool broken = false;   // the file can't be read any more
        int count = 0;         // 0: not known yet
    };

    AnimationStream(AnimationPool& pool, std::shared_ptr<AnimationLeftovers> leftovers, QString path, bool loop, bool watched, std::function<void()> notify)
        : m_path(std::move(path)), m_leftovers(std::move(leftovers)), m_pool(&pool), m_notify(std::move(notify)), m_loop(loop), m_watched(watched) {}

    void start() {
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
    // While nobody sees the animation, nothing is read.
    void watch(bool watched) {
        QMutexLocker lock(&m_mutex);
        m_watched = watched;
        wake();
    }
    State state() {
        QMutexLocker lock(&m_mutex);
        m_notified = false;
        return {m_still, m_begun, m_animated, m_begun && (!m_running || enoughAhead()), m_settled, m_broken, m_counted ? m_count : 0};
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
        if (retry) m_broken = false;
        wake();
    }

private:
    struct Reading { // the reader ends first
        AnimationFile file;
        QBuffer copy;
        QImageReader reader;
        int next = 0; // the picture that a reader which only goes forward comes to
        Reading(const QString& path, const std::atomic<bool>& stop) : file(path, stop) {}
    };
    enum class Job { None, Begin, Read, Count };

    // With the mutex held, from here on.
    void wake() {
        if (m_running || m_stop) return;
        if (next().first != Job::None) {
            m_running = true;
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
                if (complete) close();
                else if (m_reading) m_reading->file.release();
                return;
            }
            lock.unlock();
            if (job == Job::Begin) begin();
            else if (job == Job::Count) count();
            else read(number);
        }
    }
    void close() {
        m_reading.reset();
        m_pool->held = 0;
    }
    bool open() {
        close(); // the old file first
        auto reading = std::make_unique<Reading>(m_path, m_stop);
        if (!reading->file.start(m_identity)) return false;
        m_pool->held = mostHeldFor(reading->file.peek(32), reading->file.size());
        if (!selectFormat(reading->reader, reading->file)) return false;
        m_reading = std::move(reading);
        return true;
    }
    void begin() {
        // A RAW file or one in an unlisted format is a still image here.
        bool several = !isRawFile(m_path) && open(), counted = false;
        int count = 0;
        bool pages = false;
        if (several) {
            if (AnimationTestHooks::beforeRead) AnimationTestHooks::beforeRead(-2);
            const QByteArray format = m_reading->reader.format();
            pages = format == "tiff";
            if (format == "gif") { // the whole number comes later
                while (!m_gif.done() && m_gif.count() < 2) m_gif.step(m_reading->file, 2);
                several = m_gif.count() > 1;
            } else {
                count = pictureCount(m_reading->reader);
                several = count > 1;
                counted = true;
            }
            if (AnimationTestHooks::beforeRead) AnimationTestHooks::beforeRead(-3);
            if (m_reading->file.failed()) several = false; // the number can be too small
        }
        const AnimationMemory memory = animationMemory();
        QMutexLocker lock(&m_mutex);
        m_opened = true;
        m_still = !several;
        m_pages = pages;
        m_animated = !pages;
        m_counted = counted;
        m_count = count;
        m_memory = memory;
    }
    void count() {
        if ((!m_reading || m_reading->file.failed()) && !open()) return stopReading();
        if (AnimationTestHooks::beforeRead) AnimationTestHooks::beforeRead(-1);
        const GifPictureCount before = m_gif;
        QElapsedTimer time;
        time.start();
        do m_gif.step(m_reading->file);
        while (!m_gif.done() && time.elapsed() < 5);
        if (AnimationTestHooks::beforeRead) AnimationTestHooks::beforeRead(-4);
        QMutexLocker lock(&m_mutex);
        m_countNext = false;
        if (m_reading->file.failed()) {
            m_gif = before; // it takes a failed read for the end of the file
            m_broken = true;
        } else if (m_gif.done()) {
            m_count = (std::max)(m_gif.count(), m_reading->next);
            m_counted = true;
            tell();
        }
    }
    void read(int wanted) {
        const bool again = !m_reading || m_reading->file.failed() || (!m_pages && m_reading->next > wanted);
        if (again && !open()) return stopReading();
        dropPictures(); // before there is one more
        Reading& reading = *m_reading;
        QImageReader& reader = reading.reader;
        const int number = m_pages ? wanted : reading.next;
        const bool there = !m_pages || reader.jumpToImage(number);
        if (m_pages && there) m_pool->held = mostHeldForPage(reader.size(), (std::max)(4, QImage::toPixelFormat(reader.imageFormat()).bitsPerPixel() / 8), reading.file.size());
        if (AnimationTestHooks::beforeRead) AnimationTestHooks::beforeRead(number);
        AnimationPicture picture;
        if (there) {
            picture.delay = reader.nextImageDelay();
            picture.image = number == 0 ? readFirstPicture(reader, reading.copy) : readPage(reader);
        }
        if (reading.file.failed() || !reader.device()) return stopReading();
        if (picture.image.isNull() && reader.format() == "gif") return endAt(number);
        if (const int delay = reader.nextImageDelay(); delay > 0) picture.delay = delay;
        if (picture.delay <= 0) picture.delay = 100;
        reading.next = number + 1;
        {
            QMutexLocker lock(&m_mutex);
            if (!kept(number) || has(number)) return; // on the way to a later one
        }
        if (!picture.image.isNull()) {
            picture.image = withPlainClearPixels(reader, std::move(picture.image));
            if (!picture.image.colorSpace().isValid()) picture.image.setColorSpace(QColorSpace::SRgb);
        }
        {
            QMutexLocker lock(&m_mutex);
            if (m_stop) return; // cancel() has taken the others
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
        QMutexLocker lock(&m_mutex);
        (m_begun ? m_broken : m_still) = true;
    }
    // The file has fewer pictures than its headers say, or the number wasn't known yet.
    void endAt(int number) {
        QMutexLocker lock(&m_mutex);
        if (number == 0) (m_begun ? m_broken : m_still) = true;
        m_reading->next = kLast; // the next picture needs a new reader
        if (number == 0) return;
        m_count = number;
        m_counted = true;
        tell();
    }

    const QString m_path;
    const std::shared_ptr<AnimationLeftovers> m_leftovers;
    std::atomic<bool> m_stop{false};

    // The worker's own
    std::unique_ptr<Reading> m_reading;
    std::optional<AnimationFile::Identity> m_identity;
    GifPictureCount m_gif;

    mutable QMutex m_mutex; // for all below; the worker alone writes m_pages, and may read it without
    AnimationPool* m_pool; // stays the same once the worker has begun, which may then read it without, too
    std::function<void()> m_notify;
    AnimationPictures m_pictures;
    qint64 m_bytes = 0;
    int m_run = 0; // so many pictures behind the focus are here without a gap
    int m_focus = 0, m_count = 0, m_turn = 0;
    AnimationMemory m_memory{};
    qint64 m_largest = 0;
    bool m_whole = false, m_loop, m_watched, m_entered = false, m_back = false, m_pages = false, m_animated = false, m_counted = false;
    bool m_running = false, m_filling = true, m_opened = false, m_begun = false, m_still = false, m_broken = false, m_settled = false, m_notified = false, m_countNext = false;
};

} // namespace glancelot::detail
