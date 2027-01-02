#pragma once
// INCOMPLETE-PHOTO: whether the data of a picture ends early. For the decoder process, which asks only about the photo on the canvas.
// What the codecs say themselves comes first; the rest is where the file's own numbers say that it ends. Nothing is guessed from the
// pixels, and nothing is decoded again. An icon, a TGA or WBMP file and a run-length BMP file don't say it.
#include "decode_protocol.hpp"
#include "picture_count.hpp"
#include "picture_reader.hpp"
#include <QByteArray>
#include <QIODevice>
#include <QString>
#include <QtEndian>
#include <QtGlobal>
#include <cstdlib>
#include <cstring>

namespace glancelot::detail {

// Hears what libjpeg and libtiff say, which Qt hands on as messages, for as long as it lives. One at a time, on one thread. The
// messages go on to whoever had them before. Only the first one of libjpeg for a picture comes through; that is enough here, as
// it goes on with grey from there.
class CodecMessages {
public:
    CodecMessages() { s_ends = false; s_before = qInstallMessageHandler(hear); }
    ~CodecMessages() { qInstallMessageHandler(s_before); }
    CodecMessages(const CodecMessages&) = delete;
    CodecMessages& operator=(const CodecMessages&) = delete;
    bool sayItEndsEarly() const { return s_ends; }

private:
    static void hear(QtMsgType type, const QMessageLogContext& context, const QString& text) {
        const auto from = [&](const char* category) { return context.category && std::strcmp(context.category, category) == 0; };
        // In a file with restart marks the end comes in place of one: 0xd9 is the mark that Qt's reader puts behind the last byte.
        if (from("qt.gui.imageio.jpeg")) s_ends = s_ends || text.contains(QLatin1String("premature end of data segment")) || text.contains(QLatin1String("found marker 0xd9 instead of RST"));
        else if (from("qt.imageformats.tiff")) s_ends = s_ends || text.contains(QLatin1String("Read error"));
        if (s_before) s_before(type, context, text);
    }
    static inline bool s_ends = false;
    static inline QtMessageHandler s_before = nullptr;
};

// Whether a BMP file lacks some of its rows, which are left empty then.
inline bool bmpEndsEarly(QIODevice& source) {
    const QByteArray head = bytesAt(source, 0, 34);
    if (!head.startsWith("BM")) return false;
    const auto number = [&](int at) { return qint64(qFromLittleEndian<quint32>(head.constData() + at)); };
    const auto half = [&](int at) { return qint64(qFromLittleEndian<quint16>(head.constData() + at)); };
    const bool old = number(14) == 12;
    const qint64 width = old ? half(18) : qint64(qint32(number(18))), height = old ? half(20) : std::abs(qint64(qint32(number(22))));
    const qint64 bits = old ? half(24) : half(28), packing = old ? 0 : number(30);
    if (width <= 0 || height <= 0 || width > kMaxPictureSide || height > kMaxPictureSide) return false; // not the sides of a photo
    if (bits > 32 || packing == 1 || packing == 2) return false;
    return number(10) + (width * bits + 31) / 32 * 4 * (height - 1) + (width * bits + 7) / 8 > source.size(); // some leave out what fills up the last row
}

// Whether a GIF file ends before its first picture does. The reader shows what there is of it and says nothing.
inline bool gifEndsEarly(QIODevice& source) {
    GifPictureCount pictures;
    while (!pictures.done() && pictures.count() < 2) pictures.step(source, 2);
    return pictures.endsInFirst();
}

// Whether a file that can't be read ends before its picture does, for the formats that say how long they are.
inline bool fileEndsEarly(const QByteArray& format, QIODevice& source) {
    const qint64 size = source.size();
    if (format == "png") { // parts, each with its length in front; the last is IEND
        qint64 at = 8;
        for (int part = 0; part < 1 << 17; ++part) {
            if (at > size) return true;
            const QByteArray head = bytesAt(source, at, 8);
            if (head.isEmpty()) return size - at < 8;
            if (head.endsWith("IEND")) return false;
            for (int letter = 4; letter < 8; ++letter) if ((head[letter] | 0x20) < 'a' || (head[letter] | 0x20) > 'z') return false; // damaged
            at += 12 + qint64(qFromBigEndian<quint32>(head.constData()));
        }
        return false;
    }
    if (format == "webp") {
        const QByteArray head = bytesAt(source, 0, 8);
        return !head.isEmpty() && qint64(qFromLittleEndian<quint32>(head.constData() + 4)) + 8 > size;
    }
    if (format == "tiff") { // the list of what is in it is often at the end
        const QByteArray head = bytesAt(source, 0, 8);
        if (head.isEmpty()) return true;
        const bool big = head.startsWith("MM");
        return head[big ? 3 : 2] == 42 && qint64(big ? qFromBigEndian<quint32>(head.constData() + 4) : qFromLittleEndian<quint32>(head.constData() + 4)) + 2 > size;
    }
    return format == "gif" ? gifEndsEarly(source) : format == "bmp" && bmpEndsEarly(source);
}

} // namespace glancelot::detail
