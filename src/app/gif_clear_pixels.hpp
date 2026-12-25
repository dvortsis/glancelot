#pragma once
// The parts of a GIF that no frame has drawn: fully transparent pixels get one defined colour value, 0, and the area that a
// small first frame leaves free on an opaque canvas has one defined colour, the background colour of the file.
#include <QByteArray>
#include <QIODevice>
#include <QImage>
#include <QImageReader>
#include <QSize>
#include <algorithm>
#include <cstring>
#include <optional>

namespace glancelot::detail {

// Use it on every picture of a GIF that a reader gave, before anything else is done with it. Pictures of other formats,
// ones without transparency and ones in a premultiplied format, as a scaled read gives, come back as they are.
inline QImage withPlainClearPixels(const QImageReader& reader, QImage image) {
    if (image.format() != QImage::Format_ARGB32 || reader.format() != "gif") return image;
    const int width = image.width(), height = image.height();
    // Look first: the reader keeps the picture for its next frame, so writing makes a copy. The loops have no branches, so
    // that the compiler can do several pixels at a time.
    const auto needsIt = [&image, width](int y) {
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        QRgb coloured = 0;
        for (int x = 0; x < width; ++x) coloured |= line[x] >> 24 ? 0 : line[x];
        return coloured != 0;
    };
    int y = 0;
    while (y < height && !needsIt(y)) ++y;
    for (; y < height; ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < width; ++x) line[x] = line[x] >> 24 ? line[x] : 0;
    }
    return image;
}

// Qt's reader fills the canvas with the background colour before it draws a small first frame, except where that frame
// has its own colour table: it looks the colour up there. This is the same file with one more frame in front, at the same
// place, without pixels and without a table of its own, so that the canvas is filled as for other files. All frames then
// build on it, and none costs more to read. readPage passes over the frame in front, and pictureCount doesn't count it.
class FilledCanvasGif final : public QIODevice {
public:
    // Where the frame in front belongs, and what it is; nothing if the file isn't one of these or its header is cut off.
    // Refused: a damaged file for which nobody can say, so that it must not be read.
    struct Front {
        qint64 at = 0;
        QByteArray bytes;
        bool refused = false;
    };
    static std::optional<Front> front(QIODevice& source) {
        const qint64 position = source.pos();
        auto found = search(source);
        source.seek(position);
        return found;
    }
    // Lives as long as the source, and is read in place of it.
    FilledCanvasGif(QIODevice& source, Front front) : QIODevice(&source), m_source(source), m_front(std::move(front)) { open(QIODevice::ReadOnly); }
    qint64 size() const override { return m_source.size() + m_front.bytes.size(); }
    bool seek(qint64 position) override {
        m_position = position;
        return QIODevice::seek(position);
    }

protected:
    qint64 readData(char* data, qint64 most) override {
        const qint64 end = m_front.at + m_front.bytes.size();
        qint64 done = 0;
        while (done < most) { // a short answer would mean the end of the file
            qint64 count = most - done;
            if (m_position >= m_front.at && m_position < end) {
                count = (std::min)(count, end - m_position);
                std::memcpy(data + done, m_front.bytes.constData() + (m_position - m_front.at), size_t(count));
            } else {
                const bool before = m_position < m_front.at;
                if (before) count = (std::min)(count, m_front.at - m_position);
                count = m_source.seek(before ? m_position : m_position - m_front.bytes.size()) ? m_source.read(data + done, count) : -1;
            }
            if (count <= 0) return done > 0 ? done : count;
            m_position += count;
            done += count;
        }
        return done;
    }
    qint64 writeData(const char*, qint64) override { return -1; }

private:
    static std::optional<Front> search(QIODevice& source) {
        QByteArray piece; // of the file, from pieceAt on: a read for each block would take longer
        qint64 pieceAt = 0;
        const qint64 size = source.size(); // once, for it asks the system each time
        const auto holds = [&](qint64 at, qint64 count) { // whether the file has these bytes; the piece then has them too
            if (at + count > size) return false;
            if (at < pieceAt || at + count > pieceAt + piece.size()) {
                piece = source.seek(at) ? source.read(at == 0 ? 4096 : 65536) : QByteArray(); // the first is enough for most files
                pieceAt = at;
            }
            return count <= pieceAt + piece.size() - at;
        };
        const auto byte = [&](qint64 at) { return int(uchar(piece[at - pieceAt])); };
        const auto number = [&](qint64 at) { return byte(at) | byte(at + 1) << 8; };

        if (!holds(0, 13) || !(byte(10) & 0x80)) return std::nullopt; // no table, no background colour: the canvas is black
        const int width = number(6), height = number(8);
        const qint64 start = 13 + 3 * (qint64(2) << (byte(10) & 7));
        qint64 at = start;
        bool transparent = false;
        while (holds(at, 2) && byte(at) == '!') { // extensions, in blocks up to one of length 0; at only grows
            const bool control = byte(at + 1) == 0xF9, application = byte(at + 1) == 0xFF;
            at += 2;
            for (bool first = true;; first = false) {
                if (!holds(at, 1)) return std::nullopt;
                const int length = byte(at);
                // These two have a first block of a fixed length. The reader takes an empty one for something else.
                if ((control || application) && first && length == 0) return Front{0, {}, true};
                // The last one says it for the first frame, however long it is.
                if (control && first) {
                    if (!holds(at + 1, 1)) return std::nullopt;
                    transparent = byte(at + 1) & 1;
                }
                at += 1 + length;
                if (length == 0) break;
            }
        }
        if (transparent || !holds(at, 10) || byte(at) != ',' || !(byte(at + 9) & 0x80)) return std::nullopt;
        if (number(at + 1) == 0 && number(at + 3) == 0 && number(at + 5) >= width && number(at + 7) >= height) return std::nullopt;
        // The place of the first frame, no table, and of the pixels, of 8 bits each, only the codes for start and end.
        return Front{start, piece.mid(at - pieceAt, 9) + QByteArray("\0\x08\x03\0\x03\x02\0", 7)};
    }

    QIODevice& m_source;
    const Front m_front;
    qint64 m_position = 0;
};

// How many pictures the file has. Use it in place of QImageReader::imageCount.
inline int pictureCount(const QImageReader& reader) {
    const int count = reader.imageCount();
    return count > 0 && dynamic_cast<const FilledCanvasGif*>(reader.device()) ? count - 1 : count;
}

// Before a read: passes over the frame in front, if there is one. The canvas stays with the reader.
inline void passFrontFrame(QImageReader& reader) {
    if (reader.currentImageNumber() >= 0 || !dynamic_cast<const FilledCanvasGif*>(reader.device())) return;
    const QSize scaled = reader.scaledSize();
    reader.setScaledSize({});
    reader.read();
    reader.setScaledSize(scaled);
}

} // namespace glancelot::detail
