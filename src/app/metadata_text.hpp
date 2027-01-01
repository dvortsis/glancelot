#pragma once
// META-01-FULL: text from a photo's metadata, as the panel shows and copies it.
#include <QByteArrayView>
#include <QString>
#include <QStringConverter>
#include <QStringView>
#include <cmath>

namespace glancelot::detail {

inline constexpr qsizetype kMaxMetadataText = 4096; // characters of one value; the rest becomes "…"
inline constexpr int kMaxMetadataLines = 64;        // line breaks in one value; the later ones become spaces

// Always shown as plain text. A control character, and one that turns the direction of the text around it, becomes the replacement
// character, so nothing hides in a name or an address. Marks that only say which way their own words run are dropped.
inline QString displayText(QStringView text) {
    const bool cut = text.size() > kMaxMetadataText;
    if (cut) text = text.first(kMaxMetadataText);
    if (cut && text.back().isHighSurrogate()) text.chop(1);
    QString shown;
    shown.reserve(text.size() + 1);
    int lines = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const char16_t c = text[i].unicode();
        if (c == u'\r' && i + 1 < text.size() && text[i + 1] == u'\n') continue;
        if (c == u'\n' || c == u'\r' || c == 0x2028 || c == 0x2029) shown += ++lines <= kMaxMetadataLines ? u'\n' : u' ';
        else if (c == u'\t') shown += u' ';
        else if (c == 0x061C || c == 0x200E || c == 0x200F || c == 0xFEFF) continue;
        else if (c < 0x20 || (c >= 0x7F && c < 0xA0) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069)) shown += QChar(QChar::ReplacementCharacter);
        else shown += text[i];
    }
    shown = shown.trimmed();
    if (cut) shown += u'…';
    return shown;
}
// The same on one line, for names.
inline QString displayLine(QStringView text) { return displayText(text).replace(u'\n', u' '); }

// Bytes of a text field. They should be UTF-8 or ASCII, but older cameras and programs write Latin-1. `cut`: the field goes on.
inline QString fileText(QByteArrayView bytes, bool cut = false) {
    if (cut) { // not in the middle of a character
        while (!bytes.isEmpty() && (uchar(bytes.back()) & 0xC0) == 0x80) bytes.chop(1);
        if (!bytes.isEmpty() && uchar(bytes.back()) >= 0xC0) bytes.chop(1);
    }
    QStringDecoder decode(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = decode(bytes);
    const bool unfinished = text.endsWith(QChar(QChar::ReplacementCharacter)) && !bytes.endsWith("\xEF\xBF\xBD");
    return decode.hasError() || unfinished ? QString::fromLatin1(bytes) : text;
}

// As on a camera: "1/250 s", "0.6 s", "30 s"; "f/2.8", "f/8"; "35 mm".
inline QString decimal(double value) {
    const QString text = QString::number(value, 'f', 1);
    return text.endsWith(QLatin1StringView(".0")) ? text.chopped(2) : text;
}
inline QString exposureText(double seconds) {
    // Rounded as a double: 1/seconds from the file can exceed int (SAFETY-01).
    return seconds < 0.3 ? QStringLiteral("1/%1 s").arg(QString::number(std::round(1.0 / seconds), 'f', 0)) : decimal(seconds) + QStringLiteral(" s");
}

} // namespace glancelot::detail
