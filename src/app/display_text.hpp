#pragma once
// Text that comes from a file or its name, made safe to show and to copy (META-01-FULL). Show it as plain text.
#include <QString>
#include <QStringView>

namespace glancelot::detail {

inline constexpr qsizetype kMaxDisplayText = 4096; // characters of one value; the rest becomes "…"
inline constexpr int kMaxDisplayLines = 64;        // line breaks in one value; the later ones become spaces

// Always shown as plain text. A control character, and one that turns the direction of the text around it, becomes the replacement
// character, so nothing hides in a name or an address. Marks that only say which way their own words run are dropped.
inline QString displayText(QStringView text) {
    const bool cut = text.size() > kMaxDisplayText;
    if (cut) text = text.first(kMaxDisplayText);
    if (cut && text.back().isHighSurrogate()) text.chop(1);
    QString shown;
    shown.reserve(text.size() + 1);
    int lines = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const char16_t c = text[i].unicode();
        if (c == u'\r' && i + 1 < text.size() && text[i + 1] == u'\n') continue;
        if (c == u'\n' || c == u'\r' || c == 0x2028 || c == 0x2029) shown += ++lines <= kMaxDisplayLines ? u'\n' : u' ';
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

} // namespace glancelot::detail
