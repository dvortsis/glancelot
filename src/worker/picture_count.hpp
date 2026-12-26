#pragma once
// How many pictures a file has, and whether it is one at all, from its headers. For the decoder process.
#include "../app/image_formats.hpp"
#include <QByteArray>
#include <QIODevice>
#include <QImageReader>
#include <QtEndian>
#include <algorithm>
#include <limits>

namespace glancelot::detail {

// Whether these first bytes stand for one of the formats with a signature. If such a file can't be read, it is damaged. An
// icon, a TGA or a WBMP file can't be told from something that isn't a picture.
inline bool hasSignature(const QByteArray& first) {
    const QByteArray format = formatsByFirstBytes(first).value(0);
    return !format.isEmpty() && format != "ico" && format != "tga" && format != "wbmp";
}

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

// Whether a TIFF file has a second page. Counting them all takes one read for each, which is slow on a network share.
inline bool hasSecondPage(QIODevice& source) {
    const qint64 position = source.pos();
    const QByteArray header = bytesAt(source, 0, 16);
    bool second = false;
    if (header.size() == 16) {
        const bool big = header.startsWith("MM"), wide = header[big ? 3 : 2] == 43; // BigTIFF
        const auto number = [big](const QByteArray& bytes, int count) {
            quint64 value = 0;
            for (int i = 0; i < count && i < bytes.size(); ++i) value |= quint64(uchar(bytes[i])) << 8 * (big ? count - 1 - i : i);
            return value;
        };
        const int offset = wide ? 8 : 4, entry = wide ? 20 : 12, count = wide ? 8 : 2; // bytes
        const qint64 first = qint64(number(header.mid(offset), offset));
        const quint64 entries = number(bytesAt(source, first, count), count);
        if (entries > 0 && entries <= 4096) second = number(bytesAt(source, first + count + qint64(entries) * entry, offset), offset) != 0;
    }
    source.seek(position);
    return second;
}

// 1, or 2 for two or more, for a reader that selectFormat set up for this source. It takes little more than the first
// picture's part of the file. The other pictures of an icon are the same one in other sizes, and Qt reads one of an APNG.
inline int oneOrSeveral(const QImageReader& reader, QIODevice& source) {
    const QByteArray format = reader.format();
    if (format == "gif") {
        GifPictureCount pictures;
        while (!pictures.done() && pictures.count() < 2) pictures.step(source, 2);
        return pictures.count() > 1 ? 2 : 1;
    }
    if (format == "tiff") return hasSecondPage(source) ? 2 : 1;
    return format == "webp" && reader.imageCount() > 1 ? 2 : 1;
}

} // namespace glancelot::detail
