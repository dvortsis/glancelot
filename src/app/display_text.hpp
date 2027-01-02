#pragma once
// Text that comes from a file or its name, made safe to show and to copy (META-01-FULL). Show it as plain text.
#include <QList>
#include <QString>
#include <QStringView>

namespace glancelot::detail {

inline constexpr qsizetype kMaxDisplayText = 4096; // characters of one value; the rest becomes "…"
inline constexpr int kMaxDisplayLines = 64;        // line breaks in one value; the later ones become spaces

// Characters without a picture of their own that no word needs, so they could hide in it.
constexpr bool unseenCharacter(char32_t c) {
    return c == 0xAD || c == 0x034F || c == 0x061C || c == 0x180E || c == 0x200B || c == 0x200E || c == 0x200F || (c >= 0x2060 && c <= 0x2064)
        || (c >= 0x206A && c <= 0x206F) || c == 0xFEFF || (c >= 0xFFF9 && c <= 0xFFFB);
}

// Always shown as plain text, and only shown: marks are dropped and long text is cut, so the result is never the name of a file to open,
// rename or compare.
// - A control character, half of a pair, and a character that turns the text around it against its own direction become the replacement
//   character.
// - Arabic and Hebrew text may hold parts with a direction of their own. Their marks stay in pairs on one line; one alone is shown.
// - Characters that can't be seen are dropped. The joiners stay behind a letter of a script that needs them, and in an emoji, and so do
//   the letters that make the flag of a region.
inline QString displayText(QStringView text) {
    const bool cut = text.size() > kMaxDisplayText;
    if (cut) text = text.first(kMaxDisplayText);
    if (cut && text.back().isHighSurrogate()) text.chop(1);
    QString shown;
    shown.reserve(text.size() + 1);
    const auto isolate = [](char16_t c) { return c >= 0x2066 && c <= 0x2068; };
    QList<qsizetype> open; // the marks in `shown` that begin a part, and wait for their end
    const auto lineEnds = [&] {
        for (const qsizetype at : open) shown[at] = QChar(QChar::ReplacementCharacter);
        open.clear();
    };
    int lines = 0;
    bool flag = false; // behind the black flag and the letters of its region
    for (qsizetype i = 0; i < text.size(); ++i) {
        const char16_t c = text[i].unicode();
        if (text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate()) {
            const char32_t both = QChar::surrogateToUcs4(text[i], text[i + 1]);
            const bool letter = both >= 0xE0000 && both <= 0xE007F;
            if (!letter || flag) shown += text.sliced(i, 2);
            flag = both == 0x1F3F4 || (flag && letter && both != 0xE007F);
            ++i;
            continue;
        }
        flag = false;
        if (c == u'\r' && i + 1 < text.size() && text[i + 1] == u'\n') continue;
        if (c == u'\n' || c == u'\r' || c == 0x2028 || c == 0x2029) {
            lineEnds();
            shown += ++lines <= kMaxDisplayLines ? u'\n' : u' ';
        } else if (c == u'\t') {
            shown += u' ';
        } else if (c == 0x200C || c == 0x200D) {
            if (!shown.isEmpty() && shown.back().unicode() >= 0x0300 && shown.back() != QChar(0x200C) && shown.back() != QChar(0x200D)) shown += text[i];
        } else if (c == 0x202A || c == 0x202B || isolate(c)) {
            open.append(shown.size());
            shown += text[i];
        } else if (!open.isEmpty() && c == (isolate(shown[open.last()].unicode()) ? 0x2069 : 0x202C)) {
            open.removeLast();
            shown += text[i];
        } else if (c < 0x20 || (c >= 0x7F && c < 0xA0) || (c >= 0x202A && c <= 0x202E) || c == 0x2069 || text[i].isSurrogate()) {
            shown += QChar(QChar::ReplacementCharacter);
        } else if (!unseenCharacter(c)) {
            shown += text[i];
        }
    }
    lineEnds();
    shown = shown.trimmed();
    if (cut) shown += u'…';
    return shown;
}
// The same on one line, for names.
inline QString displayLine(QStringView text) { return displayText(text).replace(u'\n', u' '); }

// ---- Names of files and folders, and their paths (CLEAN-TEXT)

// Whether a joiner or a non-joiner behind this character belongs to the writing: in Arabic, in the scripts of India, in an emoji.
inline bool takesJoiner(char32_t c) {
    switch (QChar::script(c)) {
    case QChar::Script_Latin: case QChar::Script_Greek: case QChar::Script_Cyrillic: case QChar::Script_Armenian: case QChar::Script_Georgian:
    case QChar::Script_Hebrew: case QChar::Script_Han: case QChar::Script_Hiragana: case QChar::Script_Katakana: case QChar::Script_Hangul: return false;
    case QChar::Script_Common: return c >= 0x2190 && c != QChar::ReplacementCharacter;
    case QChar::Script_Inherited: return c >= 0x0610 && c != 0x200C && c != 0x200D; // the accents of Latin letters come before
    default: return true;
    }
}
constexpr bool variationSelector(char32_t c) { return (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0xE0100 && c <= 0xE01EF); }
// Whether `c` can belong to a name as it is read. `before` is the character in front of it, 0 for none.
inline bool readableInName(char32_t c, char32_t before, bool rightToLeft, bool flag) {
    if (c < 0x20 || (c >= 0x7F && c < 0xA0)) return false;
    if (c < 0xA0) return true;
    if (c == 0x200C || c == 0x200D) return takesJoiner(before);
    if (c == 0x200E || c == 0x200F || c == 0x061C) return rightToLeft; // such a name needs them beside its digits and dots
    if (variationSelector(c)) return !variationSelector(before) && (before >= 0x0300 || (before >= '0' && before <= '9') || before == '#' || before == '*' || before == 0xA9 || before == 0xAE);
    if (c >= 0xE0000 && c <= 0xE007F) return flag;
    return !(unseenCharacter(c) || (c >= 0x2028 && c <= 0x202E) || (c >= 0x2065 && c <= 0x206F) || c == 0x3164 || c == 0xFFA0 || (c >= 0x1BCA0 && c <= 0x1BCA3)
        || (c >= 0x1D173 && c <= 0x1D17A) || QChar::isSurrogate(c));
}
// A name or a path as it is shown, on one line: an unusual character, one without a picture of its own, is shown as the replacement
// character. Nothing is left out or cut, and what the writing of a name needs stays. Only for showing: the program works with the true name,
// and copies that. A name without such a character comes back as it is, without a copy.
inline QString displayName(const QString& name) {
    const auto at = [&name](qsizetype i) -> char32_t {
        return name[i].isHighSurrogate() && i + 1 < name.size() && name[i + 1].isLowSurrogate() ? QChar::surrogateToUcs4(name[i], name[i + 1]) : char32_t(name[i].unicode());
    };
    bool plain = true, rightToLeft = false;
    for (qsizetype i = 0; i < name.size() && plain; ++i) plain = name[i].unicode() >= 0x20 && name[i].unicode() < 0x7F;
    if (plain) return name;
    for (qsizetype i = 0; i < name.size() && !rightToLeft; i += QChar::requiresSurrogates(at(i)) ? 2 : 1) {
        const QChar::Direction direction = QChar::direction(at(i));
        rightToLeft = QChar::isLetter(at(i)) && (direction == QChar::DirR || direction == QChar::DirAL);
    }
    QString shown;
    char32_t before = 0;
    bool flag = false; // behind the black flag and the letters of its region
    for (qsizetype i = 0; i < name.size();) {
        const char32_t c = at(i);
        const qsizetype size = QChar::requiresSurrogates(c) ? 2 : 1;
        const bool stays = readableInName(c, before, rightToLeft, flag);
        flag = c == 0x1F3F4 || (flag && stays && c >= 0xE0020 && c < 0xE007F);
        if (!stays && shown.isNull()) { shown.reserve(name.size()); shown += QStringView(name).first(i); }
        if (!stays) shown += QChar(QChar::ReplacementCharacter);
        else if (!shown.isNull()) shown += QStringView(name).sliced(i, size);
        before = stays ? c : char32_t(QChar::ReplacementCharacter);
        i += size;
    }
    return shown.isNull() ? name : shown;
}

} // namespace glancelot::detail
