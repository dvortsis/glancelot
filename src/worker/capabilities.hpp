#pragma once
// D2: the answer to `glancelot-decoder --capabilities`. Opens no file.
#include "../app/image_formats.hpp"
#include <QImageReader>
#include <QJsonArray>
#include <QJsonObject>
#include <algorithm>

namespace glancelot::detail {

// The formats that the decoder allows. Nothing here lists them: the rule that every photo goes through (formatsByFirstBytes) is asked
// with the first bytes of a file of each kind. A format added there without a line here is missing from the answer, so the viewer
// says "unknown" for it, and tests/capability_tests.cpp fails.
inline QList<QByteArray> allowedFormats() {
    const QByteArray starts[] = {
        QByteArray("\xFF\xD8\xFF", 3), QByteArray("\x89PNG\r\n\x1A\n", 8), QByteArray("GIF89a", 6), QByteArray("RIFF\0\0\0\0WEBP", 12),
        QByteArray("II*\0", 4), QByteArray("BM", 2), QByteArray("\0\0\1\0\1\0", 6),      // ..., an icon file with one picture
        QByteArray("\0\0\2\0\0\0\0\0\0\0\0\0\1\0\1\0\x18\0", 18),                         // a TGA file in true colour
        QByteArray("\0\0\x81\0", 4)};                                                     // a WBMP file, 128 pixels wide
    QList<QByteArray> formats;
    for (const QByteArray& start : starts)
        for (const QByteArray& format : formatsByFirstBytes(start)) if (!formats.contains(format)) formats.append(format);
    std::sort(formats.begin(), formats.end());
    return formats;
}

// "formats": allowed, and there is a reader for it. "missing": allowed, but this installation has no reader.
inline QJsonObject capabilities() {
    const QList<QByteArray> readers = QImageReader::supportedImageFormats();
    QJsonArray formats, missing;
    for (const QByteArray& format : allowedFormats()) (readers.contains(format) ? formats : missing).append(QString::fromLatin1(format));
    return {{"phase", "capabilities"}, {"formats", formats}, {"missing", missing}, {"qt", QString::fromLatin1(qVersion())}};
}
}
