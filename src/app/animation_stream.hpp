#pragma once
// ANIMATION-STREAM: reads the pictures of an animation, or the pages of a document, on a worker thread and keeps those
// around the one that is shown, up to a limit in bytes. Qt's GIF and WebP readers only go forward, so an earlier picture
// that isn't kept any more means reading from the start again.
#include "image_formats.hpp"
#include "shared_file_read.hpp"
#include <QDateTime>
#include <QElapsedTimer>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>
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
    static inline std::atomic<qint64> mostBytes{0};        // the most that any animation has kept
    static inline std::function<void(int)> beforeRead;     // on the worker, with the number of the picture; -1: before counting
};

// What the pictures of one animation may take, in bytes.
struct AnimationMemory {
    qint64 window; // for those around the shown one: 256 MB, which is 32 of 1920 x 1080 pixels
    qint64 whole;  // for an animation that fits in it as a whole, so that it is read only once
};

// Less on a PC with less than 8 GB of memory or with little of it free, but at least 64 MB. A whole animation gets 512 MB
// on a PC with 16 GB, of which the system reports a little less. Available is 0 if it isn't known.
inline AnimationMemory animationMemory(quint64 physical, quint64 available) {
    constexpr quint64 MB = quint64(1) << 20;
    const quint64 room = (std::min)(physical / 32, available ? available / 4 : physical);
    const qint64 window = qint64(std::clamp(room, 64 * MB, 256 * MB));
    const bool large = physical >= 15 * 1024 * MB && (!available || available / 4 >= 512 * MB);
    return {window, large ? qint64(512 * MB) : window};
}

inline AnimationMemory animationMemory() {
    if (const qint64 limit = AnimationTestHooks::memoryLimit) return {limit, (std::max)(limit, qint64(AnimationTestHooks::wholeLimit))};
#ifdef Q_OS_WIN
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status)) return animationMemory(status.ullTotalPhys, status.ullAvailPhys);
#else
    if (const long pages = sysconf(_SC_PHYS_PAGES), size = sysconf(_SC_PAGESIZE); pages > 0 && size > 0) return animationMemory(quint64(pages) * quint64(size), 0);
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
        if (count < 0 || (count == 0 && most > 0 && m_position < size())) {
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
    QImage image;
    int delay = 100; // ms
};

// The interface thread says which picture it shows or waits for, and takes finished ones. All reading happens in the
// pool, which must have one thread only and outlive this. notify is called on that thread, once until state() is called.
class AnimationStream final : public std::enable_shared_from_this<AnimationStream> {
public:
    static constexpr int kLast = (std::numeric_limits<int>::max)(); // the last picture, while their number isn't known
    struct State {
        bool still = false;    // no animation and no pages: nothing to show
        bool begun = false;    // the first picture was read
        bool animated = false; // not pages
        bool ready = false;    // enough pictures for playback to start
        bool settled = false;  // there was nothing left to read: all pictures are here, or as many as may be kept
        bool broken = false;   // the file can't be read any more
        int count = 0;         // 0: not known yet
    };

    AnimationStream(QThreadPool& pool, QString path, bool loop, std::function<void()> notify)
        : m_pool(pool), m_path(std::move(path)), m_notify(std::move(notify)), m_loop(loop) {}

    ~AnimationStream() { giveBack(); }

    void start() {
        QMutexLocker lock(&m_mutex);
        wake();
    }
    // Ends reading soon, and frees everything on the worker.
    void cancel() {
        m_stop = true;
        m_pool.start([self = shared_from_this()] {
            self->m_reading.reset();
            QMutexLocker lock(&self->m_mutex);
            auto gone = std::exchange(self->m_pictures, {});
            lock.unlock();
            gone.clear();
            self->giveBack();
        });
    }
    State state() {
        QMutexLocker lock(&m_mutex);
        m_notified = false;
        return {m_still, m_begun, m_animated, m_begun && (!m_running || enoughAhead()), m_settled, m_broken, m_counted ? m_count : 0};
    }
    std::optional<AnimationPicture> picture(int number) const {
        QMutexLocker lock(&m_mutex);
        const auto found = m_pictures.find(number);
        return found == m_pictures.end() ? std::nullopt : std::optional(found->second);
    }
    // The file has this picture, but it is damaged.
    bool unreadable(int number) const {
        QMutexLocker lock(&m_mutex);
        return m_unreadable.contains(number);
    }
    // The picture that is shown or waited for. The step is -1 while the user goes back. Retry: try a broken file again.
    void focus(int number, int step, bool loop, bool retry) {
        QMutexLocker lock(&m_mutex);
        m_focus = number;
        m_back = step < 0;
        m_loop = loop;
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
        if (m_running || m_stop || next().first == Job::None) return;
        m_running = true;
        m_pool.start([self = shared_from_this()] { self->run(); });
    }
    bool has(int number) const { return m_pictures.contains(number) || m_unreadable.contains(number); }
    bool wraps() const { return m_loop && m_counted; }
    // The number of the picture so far from the focus, or -1 if there is none.
    int numberAt(int distance) const {
        const qint64 number = qint64(m_focus) + distance;
        if (number >= 0 && (!m_counted || number < m_count)) return int(number);
        return wraps() && qAbs(distance) < m_count ? int((number + m_count) % m_count) : -1;
    }
    // How many pictures may be kept: at least the one shown and, in an animation, the next two.
    qint64 room() const { return (std::max)(qint64(m_animated ? 3 : 1), m_memory.window / (std::max)(qint64(1), m_largest)); }
    // More than the window, for an animation that then never has to be read again. While the number of pictures isn't
    // known, those read so far count. Only one animation at a time gets it, so that several windows don't add up.
    void chooseWhole() {
        const qint64 needed = m_largest * (m_counted ? m_count : qint64(m_pictures.size()) + 1);
        const void* nobody = nullptr;
        m_whole = m_animated && needed > m_memory.window && needed <= m_memory.whole && (s_whole == this || s_whole.compare_exchange_strong(nobody, this));
        if (!m_whole) giveBack();
    }
    void giveBack() {
        const void* self = this;
        s_whole.compare_exchange_strong(self, nullptr);
    }
    bool allFit() const { return m_counted && room() >= m_count; }
    int around() const { return int((std::min)(room() - 1, qint64(1) << 20)); }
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
    // Whether the pictures from the shown one on last long enough for something else to be done first.
    bool enoughAhead() const {
        int time = 0;
        for (int distance = 0, end = ahead(); distance <= end; ++distance) {
            const int number = numberAt(distance);
            if (number < 0) return true;
            const auto found = m_pictures.find(number);
            if (found == m_pictures.end()) {
                if (m_unreadable.contains(number)) continue;
                return distance > 1 && time >= 250;
            }
            time += found->second.delay;
        }
        return true;
    }
    // What to do now, and for which picture. Reading ahead waits until a few pictures are missing, then goes on until none is.
    std::pair<Job, int> next() {
        if (m_still || m_broken) return {Job::None, 0};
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
        for (int distance = 1, end = ahead(); distance <= end; ++distance) {
            const int number = numberAt(distance);
            if (number < 0) break;
            if (has(number)) continue;
            if (!m_filling && !allFit() && distance > end - end / 4) break;
            m_filling = true;
            return {Job::Read, number};
        }
        m_filling = false;
        return m_counted ? std::pair{Job::None, 0} : std::pair{Job::Count, 0};
    }
    void tell(QMutexLocker<QMutex>& lock) {
        const bool first = !std::exchange(m_notified, true);
        lock.unlock();
        if (first && !m_stop) m_notify();
    }

    // On the worker, without the mutex, from here on.
    void run() {
        for (;;) {
            QMutexLocker lock(&m_mutex);
            const auto [job, number] = m_stop ? std::pair{Job::None, 0} : next();
            if (job == Job::None) {
                m_running = false;
                m_settled = true;
                const bool complete = m_still || (m_counted && qsizetype(m_pictures.size()) + m_unreadable.size() >= m_count);
                tell(lock);
                if (complete) m_reading.reset();
                else if (m_reading) m_reading->file.release();
                return;
            }
            lock.unlock();
            if (job == Job::Begin) begin();
            else if (job == Job::Count) count();
            else read(number);
        }
    }
    bool open() {
        m_reading.reset(); // the old file is closed first
        auto reading = std::make_unique<Reading>(m_path, m_stop);
        if (!reading->file.start(m_identity) || !selectFormat(reading->reader, reading->file)) return false;
        m_reading = std::move(reading);
        return true;
    }
    void begin() {
        // A RAW file or one in an unlisted format is a still image here.
        bool several = !isRawFile(m_path) && open(), counted = false;
        int count = 0;
        bool pages = false;
        if (several) {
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
        QElapsedTimer time;
        time.start();
        do m_gif.step(m_reading->file);
        while (!m_gif.done() && time.elapsed() < 5);
        QMutexLocker lock(&m_mutex);
        m_countNext = false;
        if (m_reading->file.failed()) m_broken = true;
        else if (m_gif.done()) {
            m_count = (std::max)(m_gif.count(), m_reading->next);
            m_counted = true;
            tell(lock);
        }
    }
    void read(int wanted) {
        const bool again = !m_reading || m_reading->file.failed() || (!m_pages && m_reading->next > wanted);
        if (again && !open()) return stopReading();
        Reading& reading = *m_reading;
        QImageReader& reader = reading.reader;
        const int number = m_pages ? wanted : reading.next;
        if (AnimationTestHooks::beforeRead) AnimationTestHooks::beforeRead(number);
        AnimationPicture picture;
        if (!m_pages || reader.jumpToImage(number)) {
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
            if (!picture.image.isNull() && (!kept(number) || has(number))) return; // on the way to a later one
        }
        if (!picture.image.isNull()) {
            picture.image = withPlainClearPixels(reader, std::move(picture.image));
            if (!picture.image.colorSpace().isValid()) picture.image.setColorSpace(QColorSpace::SRgb);
        }
        std::vector<AnimationPicture> gone; // freed after the mutex
        QMutexLocker lock(&m_mutex);
        if (picture.image.isNull()) m_unreadable.insert(number);
        else {
            m_largest = (std::max)(m_largest, qint64(picture.image.sizeInBytes()));
            m_pictures.insert_or_assign(number, std::move(picture));
        }
        chooseWhole();
        qint64 bytes = 0;
        for (auto at = m_pictures.begin(); at != m_pictures.end();) {
            if (kept(at->first)) {
                bytes += at->second.image.sizeInBytes();
                ++at;
            } else {
                gone.push_back(std::move(at->second));
                at = m_pictures.erase(at);
            }
        }
        if (bytes > AnimationTestHooks::mostBytes) AnimationTestHooks::mostBytes = bytes;
        m_begun = m_countNext = true;
        tell(lock);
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
        tell(lock);
    }

    static inline std::atomic<const void*> s_whole{nullptr}; // the animation that has more than its window

    QThreadPool& m_pool;
    const QString m_path;
    const std::function<void()> m_notify;
    std::atomic<bool> m_stop{false};

    // The worker's own
    std::unique_ptr<Reading> m_reading;
    std::optional<AnimationFile::Identity> m_identity;
    GifPictureCount m_gif;

    mutable QMutex m_mutex; // for all below; the worker alone writes m_pages, and may read it without
    std::map<int, AnimationPicture> m_pictures;
    QSet<int> m_unreadable;
    int m_focus = 0, m_count = 0;
    AnimationMemory m_memory{};
    qint64 m_largest = 0;
    bool m_whole = false, m_loop, m_back = false, m_pages = false, m_animated = false, m_counted = false;
    bool m_running = false, m_filling = true, m_opened = false, m_begun = false, m_still = false, m_broken = false, m_settled = false, m_notified = false, m_countNext = false;
};

} // namespace glancelot::detail
