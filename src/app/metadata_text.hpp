#pragma once
// META-01-FULL: text from a photo's metadata, as the panel shows and copies it.
#include "display_text.hpp"
#include <QByteArrayView>
#include <QString>
#include <QStringConverter>
#include <cmath>

namespace glancelot::detail {

// Windows-1252, which is Latin-1 with quotes, dashes and a few letters in the place of 32 control characters.
inline QString westernText(QByteArrayView bytes) {
    constexpr char16_t extra[] = {0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D, 0x017D, 0x8F,
        0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D, 0x017E, 0x0178};
    QString text = QString::fromLatin1(bytes);
    for (QChar& c : text) if (c.unicode() >= 0x80 && c.unicode() < 0xA0) c = QChar(extra[c.unicode() - 0x80]);
    return text;
}
// Bytes of a text field. They should be UTF-8 or ASCII, but older cameras and programs write Latin-1 or Windows-1252. `cut`: the field goes on.
inline QString fileText(QByteArrayView bytes, bool cut = false) {
    if (cut) { // not in the middle of a character
        while (!bytes.isEmpty() && (uchar(bytes.back()) & 0xC0) == 0x80) bytes.chop(1);
        if (!bytes.isEmpty() && uchar(bytes.back()) >= 0xC0) bytes.chop(1);
    }
    QStringDecoder decode(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = decode(bytes);
    const bool unfinished = text.endsWith(QChar(QChar::ReplacementCharacter)) && !bytes.endsWith("\xEF\xBF\xBD");
    return decode.hasError() || unfinished ? westernText(bytes) : text;
}

// As on a camera: "1/250 s", "0.6 s", "30 s"; "f/2.8", "f/8"; "35 mm".
inline QString decimal(double value, int places = 1) {
    QString text = QString::number(value, 'f', places);
    while (text.endsWith(u'0')) text.chop(1);
    if (text.endsWith(u'.')) text.chop(1);
    return text;
}
inline QString exposureText(double seconds) {
    // Rounded as a double: 1/seconds from the file can exceed int (SAFETY-01).
    return seconds < 0.3 ? QStringLiteral("1/%1 s").arg(QString::number(std::round(1.0 / seconds), 'f', 0)) : decimal(seconds) + QStringLiteral(" s");
}

} // namespace glancelot::detail
