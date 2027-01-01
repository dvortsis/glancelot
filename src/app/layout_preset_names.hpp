#pragma once
// The names of the pane layout presets that people save (F049): which ones are taken, and what an import does with one that is.
// Also which version a saved layout has.
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <cmath>
#include <vector>

namespace glancelot::layout_detail {
inline constexpr int kPresetNameLength = 40;
inline constexpr int kMostImportedPresets = 1000; // far more than anybody saves; keeps the work of a strange file short
// Only an integer version above ours is "newer" and preserved; anything else malformed is replaceable.
inline bool newerVersion(const QJsonObject& layout) {
    const QJsonValue value = layout.value("version");
    return value.isDouble() && std::floor(value.toDouble()) == value.toDouble() && value.toDouble() > 1;
}
inline bool currentVersion(const QJsonObject& layout) { return layout.value("version").isDouble() && layout.value("version").toDouble() == 1; }
inline QStringList builtInPresets() { return {QStringLiteral("Default"), QStringLiteral("Review"), QStringLiteral("Browse")}; }
// The display workspace presets of every window slot. They and the pane layout presets never share a name.
inline QStringList displayPresetNames(const QJsonObject& settings) {
    QStringList names;
    const auto slotRows = settings.value("monitorCustomization").toObject().value("slots").toObject();
    for (auto slot = slotRows.begin(); slot != slotRows.end(); ++slot)
        for (const auto& row : slot.value().toObject().value("presets").toArray()) names << row.toObject().value("name").toString().trimmed();
    return names;
}
// "Trip" and 2 -> "Trip (2)", as copies of files are numbered. A long name is shortened, so that the result is still allowed.
inline QString numberedPreset(const QString& name, int n) {
    const QString number = QStringLiteral(" (") + QString::number(n) + QLatin1Char(')');
    QString start = name.left(kPresetNameLength - number.size());
    if (!start.isEmpty() && start.back().isHighSurrogate()) start.chop(1);
    return start.trimmed() + number;
}
// The presets that are in `settings` with those of an imported file added. None is lost: the same name with the same content is one
// preset, and with other content the one from the file gets a number, also when that makes more than a person can save. Names that
// differ only in case are one name, because the list shows only one of them.
inline QJsonObject mergePresets(const QJsonObject& settings, const QJsonObject& imported) {
    QJsonObject merged = settings.value("layoutPresets").toObject();
    QMultiHash<QString, QJsonValue> taken; // name -> what it stands for
    for (auto it = merged.constBegin(); it != merged.constEnd(); ++it) taken.insert(it.key().toCaseFolded(), it.value());
    for (const auto& name : builtInPresets() + displayPresetNames(settings)) taken.insert(name.toCaseFolded(), QJsonValue(QJsonValue::Undefined));
    const auto add = [&](const QString& name, const QJsonValue& preset) { // false: the name stands for something else
        const QString key = name.toCaseFolded();
        if (taken.contains(key, preset)) return true;
        if (taken.contains(key)) return false;
        taken.insert(key, preset);
        merged[name] = preset;
        return true;
    };
    std::vector<QString> others; // after the rest, so that "Trip" doesn't take the name of a "Trip (2)" that is in the file as well
    for (auto it = imported.constBegin(); it != imported.constEnd(); ++it)
        if (!add(it.key(), it.value())) others.push_back(it.key());
    for (const auto& name : others)
        for (int n = 2; !add(numberedPreset(name, n), imported.value(name)); ++n) {}
    return merged;
}
}
