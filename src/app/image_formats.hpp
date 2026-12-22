#pragma once
// The image formats Glancelot reads, for the decoder process and the viewer's own readers (metadata, animation frames).
#include "glancelot/raw_preview.hpp"
#include <QByteArray>
#include <QImageReader>
#include <QIODevice>
#include <QList>
#include <QString>

namespace glancelot::detail {

// The formats a file's first bytes allow, in the order to try them; empty if it is in no supported format. A signature
// gives one format. TGA, WBMP and ICO have none, so their headers only narrow the choice and the reader confirms it.
inline QList<QByteArray> formatsByFirstBytes(const QByteArray& first) {
    const auto starts = [&](const char* bytes, qsizetype size) { return first.startsWith(QByteArrayView(bytes, size)); };
    if (starts("\xFF\xD8", 2)) return {"jpeg"};
    if (starts("\x89PNG\r\n\x1A\n", 8)) return {"png"};
    if (starts("GIF87a", 6) || starts("GIF89a", 6)) return {"gif"};
    if (starts("RIFF", 4) && first.mid(8, 4) == "WEBP") return {"webp"};
    if (starts("II*\0", 4) || starts("MM\0*", 4) || starts("II+\0", 4) || starts("MM\0+", 4)) return {"tiff"}; // + is BigTIFF
    if (starts("BM", 2)) return {"bmp"};

    QList<QByteArray> formats;
    const auto byte = [&](qsizetype i) { return i < first.size() ? uchar(first[i]) : uchar(0); };
    // Icon or cursor: zero, the kind, and at least one picture, all 16-bit little-endian.
    if (first.size() >= 6 && byte(0) == 0 && byte(1) == 0 && (byte(2) == 1 || byte(2) == 2) && byte(3) == 0 && (byte(4) || byte(5))) formats << "ico";
    // Uncompressed true colour, the one kind of TGA the reader supports, with its bits per pixel.
    if (first.size() >= 18 && byte(2) == 2 && (byte(16) == 16 || byte(16) == 24 || byte(16) == 32)) formats << "tga";
    // Type 0 and a fixed header of 0, then the width.
    if (first.size() >= 4 && byte(0) == 0 && byte(1) == 0 && byte(2) != 0) formats << "wbmp";
    return formats;
}

// Sets the reader up for the source, with the format its first bytes give, so that no other format's reader sees the
// file. The name plays no part. False: no supported format, so read nothing from it.
inline bool selectFormat(QImageReader& reader, QIODevice& source) {
    if (!source.isOpen()) return false;
    const auto formats = formatsByFirstBytes(source.peek(32));
    reader.setAutoDetectImageFormat(false);
    for (const QByteArray& format : formats) {
        reader.setDevice(&source); // also forgets the format tried before
        reader.setFormat(format);
        if (reader.canRead()) return true;
        source.seek(0);
    }
    reader.setDevice(nullptr);
    return false;
}

// Camera RAW files are known by name. They are shown through their embedded preview and never opened with QImageReader.
inline bool isRawFile(const QString& path) { return RawPreviewExtractor::isRawExtension(path); }

} // namespace glancelot::detail
