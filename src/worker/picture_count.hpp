#pragma once
// How many pictures a file has, and whether it is one at all, from its headers. For the decoder process.
#include "picture_reader.hpp"
#include <QByteArray>
#include <QIODevice>
#include <QImageReader>
#include <QSet>
#include <algorithm>
#include <limits>
#include <vector>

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
    // The file ends in the data of its first picture, or before it. Parts of it hold 255 bytes, the last one fewer: behind that nothing
    // is missing.
    bool endsInFirst() const { return m_cut; }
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
                while (holds(1) && byte(0) != 0) { m_last = byte(0); m_at += 1 + m_last; }
                if (!holds(1)) break;
                ++m_at;
                m_place = Place::Block;
                m_inPicture = false;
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
                m_inPicture = true;
                m_last = 255;
                m_at += 10 + table(byte(9));
                m_place = Place::CodeSize;
            } else { // the end, or something unknown, where the reader stops too
                m_done = true;
                return;
            }
        }
        if (m_count < enough && (part.isEmpty() || start + part.size() >= source.size())) {
            m_done = true;
            m_cut = m_count == 0 || (m_count == 1 && m_inPicture && (m_last == 255 || m_at > source.size()));
        }
    }

private:
    enum class Place { Block, CodeSize, Data } m_place = Place::Block;
    qint64 m_at = 0;
    int m_count = 0;
    int m_last = 255; // bytes in the newest part
    bool m_done = false, m_inPicture = false, m_cut = false;
};

// Finds the pages of a TIFF file, one with each step: two small reads. QImageReader::imageCount, and every jump to a page,
// go through all of them at once, which takes long for a long document on a slow drive.
class TiffPages {
public:
    static constexpr int kMost = 65535; // more aren't shown
    int count() const { return int(m_at.size()); }
    bool done() const { return m_done; }
    qint64 at(int page) const { return m_at[size_t(page)]; } // where its directory is
    // The place of the source stays as it is.
    void step(QIODevice& source) {
        const qint64 position = source.pos();
        look(source);
        source.seek(position);
    }
    // For the header of a file that starts with this page.
    QByteArray headerFor(int page) const {
        QByteArray out(offsetSize(), '\0');
        for (int i = 0; i < out.size(); ++i) out[m_big ? out.size() - 1 - i : i] = char(quint64(at(page)) >> 8 * i);
        return out;
    }
    int offsetSize() const { return m_wide ? 8 : 4; } // also its place in the header

private:
    quint64 number(const QByteArray& bytes) const {
        quint64 value = 0;
        for (int i = 0; i < bytes.size(); ++i) value |= quint64(uchar(bytes[i])) << 8 * (m_big ? bytes.size() - 1 - i : i);
        return value;
    }
    void look(QIODevice& source) {
        if (m_done) return;
        if (m_at.empty()) {
            const QByteArray header = bytesAt(source, 0, 16);
            m_big = header.startsWith("MM");
            m_wide = header.size() == 16 && header[m_big ? 3 : 2] == 43; // BigTIFF
            m_next = qint64(number(header.mid(offsetSize(), offsetSize())));
        }
        const quint64 entries = m_next > 0 && !m_seen.contains(m_next) && count() < kMost ? number(bytesAt(source, m_next, m_wide ? 8 : 2)) : 0;
        if (entries == 0 || entries > 4096) { // libtiff refuses more
            m_done = true;
            return;
        }
        m_at.push_back(m_next);
        m_seen.insert(m_next); // some files lead back to an earlier page
        m_next = qint64(number(bytesAt(source, m_next + (m_wide ? 8 : 2) + qint64(entries) * (m_wide ? 20 : 12), offsetSize())));
        m_done = m_next <= 0;
    }

    std::vector<qint64> m_at;
    QSet<qint64> m_seen;
    qint64 m_next = 0;
    bool m_big = false, m_wide = false, m_done = false;
};

// 1, or 2 for two or more, for a reader that selectFormat set up for this source. It takes little more than the first
// picture's part of the file. The other pictures of an icon are the same one in other sizes, and Qt reads one of an APNG.
inline int oneOrSeveral(const QImageReader& reader, QIODevice& source) {
    const QByteArray format = reader.format();
    if (format == "gif") {
        GifPictureCount pictures;
        while (!pictures.done() && pictures.count() < 2) pictures.step(source, 2);
        return pictures.count() > 1 ? 2 : 1;
    }
    if (format == "tiff") {
        TiffPages pages;
        while (!pages.done() && pages.count() < 2) pages.step(source);
        return pages.count() > 1 ? 2 : 1;
    }
    return format == "webp" && reader.imageCount() > 1 ? 2 : 1;
}

} // namespace glancelot::detail
