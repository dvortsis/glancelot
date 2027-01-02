#pragma once
// How many lists and objects of a settings file may lie in each other, the outermost one included. The deepest that the app writes is a
// saved workspace with 10 (monitorCustomization, slots, a slot, presets, a preset, snapshot, dock, panes, a pane). The limit leaves
// plenty of room for a later version. What is deeper isn't used, and isn't changed either.
#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <optional>

namespace glancelot::settings_detail {
inline constexpr int kMostLevels = 32;
// For text that the JSON reader has accepted. Brackets inside a string don't count.
inline bool nestedTooDeeply(const QByteArray& json) {
    int level = 0;
    bool quoted = false;
    for (qsizetype i = 0; i < json.size(); ++i) {
        const char c = json.at(i);
        if (quoted) {
            if (c == '\\') ++i;
            else if (c == '"') quoted = false;
        } else if (c == '"') quoted = true;
        else if (c == '{' || c == '[') {
            if (++level > kMostLevels) return true;
        } else if (c == '}' || c == ']') --level;
    }
    return false;
}
// The text of a settings file as the app writes it, or nothing if it would be larger than `mostBytes` or too deep to be read again.
// The short form is never larger than the indented one, so it is looked at first.
inline std::optional<QByteArray> fileText(const QJsonObject& root, qint64 mostBytes) {
    const QJsonDocument document(root);
    const auto shortForm = document.toJson(QJsonDocument::Compact);
    if (shortForm.size() > mostBytes || nestedTooDeeply(shortForm)) return std::nullopt;
    auto indented = document.toJson(QJsonDocument::Indented);
    if (indented.size() > mostBytes) return std::nullopt;
    return indented;
}
}
