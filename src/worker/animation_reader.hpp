#pragma once
// The pictures of an animation, or the pages of a document, one after the other. For the decoder process, which lives as
// long as the viewer has the file open. Qt's GIF and WebP readers only go forward: for an earlier picture the viewer opens
// the file again.
#include "../app/shared_file_read.hpp"
#include "../app/transfer_segment.hpp"
#include "decode_protocol.hpp"
#include "picture_count.hpp"
#include "picture_reader.hpp"
#include "srgb_pixels.hpp"
#include <QBuffer>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QImageReader>
#include <QJsonObject>
#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace glancelot::detail {

// The file for the reader. Between reads it can be closed, so that other programs can replace it; if they did, reads fail.
class AnimationFile final : public QIODevice {
public:
    struct Identity {
        qint64 size = 0;
        qint64 changed = 0; // ms since 1970
        bool operator==(const Identity&) const = default;
    };
    explicit AnimationFile(const QString& path) : m_path(path) {}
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
        if ((m_file.isOpen() || openFile()) && m_file.seek(m_position)) count = m_file.read(data, most);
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
        const Identity found{m_file.size(), m_file.fileTime(QFileDevice::FileModificationTime).toMSecsSinceEpoch()};
        if (!m_identity) m_identity = found;
        if (*m_identity == found) return true;
        m_file.close();
        return false;
    }

    const QString m_path;
    QFile m_file;
    std::optional<Identity> m_identity;
    qint64 m_position = 0;
    bool m_failed = false;
};

// The most that a picture of this size takes. The reader refuses larger ones than the limit.
inline qint64 mostBytesOf(QSize size, int perPixel = 4) {
    const qint64 pixels = qint64(size.width()) * size.height();
    return size.isEmpty() || pixels > kMaxPictureBytes / perPixel ? kMaxPictureBytes : pixels * perPixel;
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

// Answers the viewer's requests about one file, in turn. The requests ("do"), and the answers ("phase"):
//   open {size, changed}      opened {kind, count, held, size, changed}. The size and time of change are what an earlier answer
//                             said: another file isn't opened then. The kind is "still", "animation" or "pages". The count is
//                             0 while it isn't known, and it and the kind are only looked for the first time.
//   count {}                  count {count, done}: goes on counting for a few milliseconds, or for one page
//   read {number, keep}       picture {number, delay, held, width, height}, with its pixels in the segment if it is to be kept
//                             and isn't "damaged". Or end {count}: there are no more; the count is only given for pages.
//                             Or wait {count}: this page isn't found yet, so ask again; the count grows each time. Or room
//                             {bytes}: the segment is too small.
//   room {key}                the answer to the read before, with this segment
//   release {}                released: the file is closed until something is read
// Any of them can be answered with failed: the file can't be read, or isn't the same one any more.
class AnimationReader {
public:
    // For tests: called before the next page is looked for, with the number of those that were found.
    static inline std::function<void(int)> beforeStep;
    static inline int countAtOnce = 50; // ms, to have the number of nearly all documents when they open
    explicit AnimationReader(QString path) : m_path(std::move(path)) {}

    QJsonObject answer(const QJsonObject& request) {
        const QString what = request.value("do").toString();
        if (what == "room") return room(request.value("key").toString());
        m_image = {}; // nobody waits for it now
        if (what == "open") {
            std::optional<AnimationFile::Identity> expected;
            if (request.contains("size")) expected = AnimationFile::Identity{request.value("size").toInteger(), request.value("changed").toInteger()};
            return open(expected);
        }
        if (!m_reading) return failed();
        if (what == "count") return count();
        if (what == "read") return read(request.value("number").toInt(-1), request.value("keep").toBool());
        if (what != "release") return failed();
        m_reading->file.release();
        return {{"phase", "released"}};
    }

private:
    struct Reading { // the reader ends first
        AnimationFile file;
        QBuffer copy;
        std::unique_ptr<PatchedSource> page; // the file as one that starts with the page to read
        QImageReader reader;
        int next = 0; // the picture that a reader which only goes forward comes to
        explicit Reading(const QString& path) : file(path) { reader.setAutoTransform(true); } // as for a photo
    };
    static QJsonObject failed() { return {{"phase", "failed"}}; }
    static bool hasPages(const QImageReader& reader) { return reader.format() == "tiff"; }
    // What the reader takes for the page that it has come to.
    static qint64 heldForPage(const Reading& reading) {
        return mostHeldForPage(reading.reader.size(), (std::max)(4, QImage::toPixelFormat(reading.reader.imageFormat()).bitsPerPixel() / 8), reading.file.size());
    }

    void lookForPage(Reading& reading) {
        if (beforeStep) beforeStep(m_pages.count());
        m_pages.step(reading.file);
    }
    void showPage(Reading& reading, int number) {
        auto page = std::make_unique<PatchedSource>(reading.file, m_pages.offsetSize(), m_pages.headerFor(number));
        reading.reader.setDevice(page.get());
        reading.reader.setFormat("tiff");
        reading.page = std::move(page);
    }

    QJsonObject open(std::optional<AnimationFile::Identity> expected) {
        m_reading.reset(); // the old file first
        const bool again = expected.has_value();
        // A RAW file or one in an unlisted format is a still image here.
        bool several = !isRawFile(m_path);
        int count = 0;
        qint64 held = 0;
        std::unique_ptr<Reading> reading;
        if (several) {
            reading = std::make_unique<Reading>(m_path);
            if (!reading->file.start(expected)) return failed();
            held = mostHeldFor(reading->file.peek(32), reading->file.size());
            several = selectFormat(reading->reader, reading->file);
            if (again && !several) return failed();
            if (several && !again) {
                m_gif = {};
                m_pages = {};
                if (reading->reader.format() == "gif") { // the whole number comes later
                    while (!m_gif.done() && m_gif.count() < 2) m_gif.step(reading->file, 2);
                    several = m_gif.count() > 1;
                } else if (hasPages(reading->reader)) { // that of a long document, too
                    QElapsedTimer time;
                    time.start();
                    while (!m_pages.done() && (m_pages.count() < 2 || time.elapsed() < countAtOnce)) lookForPage(*reading);
                    several = m_pages.count() > 1;
                    if (m_pages.done()) count = m_pages.count();
                } else {
                    count = pictureCount(reading->reader);
                    several = count > 1;
                }
            }
            if (reading->file.failed()) return failed(); // also because the number can be too small then
        }
        if (!several) return {{"phase", "opened"}, {"kind", "still"}};
        const bool pages = hasPages(reading->reader);
        if (pages) {
            if (m_pages.count() == 0) lookForPage(*reading); // this process hasn't seen the file before
            if (m_pages.count() == 0) return failed();
            showPage(*reading, 0);
            held = heldForPage(*reading);
        }
        m_reading = std::move(reading);
        return {{"phase", "opened"}, {"kind", pages ? "pages" : "animation"}, {"count", count}, {"held", held}, {"size", expected->size}, {"changed", expected->changed}};
    }
    QJsonObject count() {
        const GifPictureCount before = m_gif;
        QElapsedTimer time;
        time.start();
        const bool pages = hasPages(m_reading->reader);
        const auto done = [&] { return pages ? m_pages.done() : m_gif.done(); };
        do {
            if (pages) lookForPage(*m_reading);
            else m_gif.step(m_reading->file);
        } while (!done() && time.elapsed() < 5);
        if (m_reading->file.failed()) {
            m_gif = before; // both take a failed read for the end of the file
            m_pages = {};
            return failed();
        }
        return {{"phase", "count"}, {"count", pages ? m_pages.count() : (std::max)(m_gif.count(), m_reading->next)}, {"done", done()}};
    }
    QJsonObject read(int number, bool keep) {
        Reading& reading = *m_reading;
        QImageReader& reader = reading.reader;
        const bool pages = hasPages(reader);
        if (number < 0 || (!pages && number != reading.next)) return failed();
        QJsonObject answer{{"phase", "picture"}, {"number", number}};
        if (pages) {
            QElapsedTimer time;
            time.start();
            while (m_pages.count() <= number && !m_pages.done()) {
                lookForPage(reading);
                if (time.elapsed() >= 500) break;
            }
            if (reading.file.failed()) {
                m_pages = {};
                return failed();
            }
            if (m_pages.count() <= number) return {{"phase", m_pages.done() ? "end" : "wait"}, {"count", m_pages.count()}};
            showPage(reading, number);
            answer["held"] = heldForPage(reading);
        }
        int delay = reader.nextImageDelay();
        QImage image = number == 0 ? readFirstPicture(reader, reading.copy) : readPage(reader);
        if (reading.file.failed() || !reader.device()) return failed();
        if (image.isNull() && reader.format() == "gif") return {{"phase", "end"}};
        if (const int later = reader.nextImageDelay(); later > 0) delay = later;
        answer["delay"] = delay > 0 ? delay : 100;
        reading.next = number + 1;
        if (!keep) return answer;
        if (image.isNull() || image.width() > kMaxPictureSide || image.height() > kMaxPictureSide || bytesOf(image) > kMaxPictureBytes) {
            answer["damaged"] = true;
            return answer;
        }
        answer["width"] = image.width();
        answer["height"] = image.height();
        m_image = std::move(image);
        m_answer = answer;
        return handOver();
    }
    QJsonObject room(const QString& key) {
        if (m_image.isNull()) return failed();
        m_segment = std::make_unique<TransferSegment>(key);
        if (m_segment->attach() && m_segment->size() >= bytesOf(m_image)) return handOver();
        m_segment.reset();
        m_image = {};
        return failed();
    }
    QJsonObject handOver() {
        const qint64 bytes = bytesOf(m_image);
        if (!m_segment || m_segment->size() < bytes) {
            m_segment.reset(); // the viewer makes another one
            return {{"phase", "room"}, {"bytes", bytes}};
        }
        // The viewer reads the segment only after this answer, and asks for nothing before it has done so.
        if (!writeSrgb(std::exchange(m_image, {}), m_reading->reader.format() == "gif", static_cast<uchar*>(m_segment->data()))) m_answer["damaged"] = true;
        return m_answer;
    }
    static qint64 bytesOf(const QImage& image) { return qint64(image.width()) * image.height() * 4; } // as it is handed over

    const QString m_path;
    std::unique_ptr<Reading> m_reading;
    GifPictureCount m_gif;
    TiffPages m_pages;
    std::unique_ptr<TransferSegment> m_segment;
    QImage m_image; // waits for a segment
    QJsonObject m_answer;
};

} // namespace glancelot::detail
