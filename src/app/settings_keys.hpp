#pragma once
// The one list of what settings.json holds at its top level. Exporting and importing settings carries the preferences and nothing else:
// the rest describes this computer and its windows. A new setting goes in here; portable_settings_tests fails for a key that isn't.
// `schema` is the version of the file, not a setting. A preference has one type, and an import doesn't take a value of another one.
#include <QIODevice>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <algorithm>
#include <iterator>

namespace glancelot {
namespace settings_keys {
struct Key { const char* name; bool preference; QJsonValue::Type type = QJsonValue::Undefined; };
inline constexpr Key kKeys[] = {
    {"appearance", true, QJsonValue::Object}, {"textScale", true, QJsonValue::Double}, {"reducedMotion", true, QJsonValue::Bool},
    {"highContrast", true, QJsonValue::Bool}, {"largeTargets", true, QJsonValue::Bool},
    {"boundary", true, QJsonValue::String}, {"wheel", true, QJsonValue::String}, {"wheelModifiers", true, QJsonValue::Object},
    {"nearest", true, QJsonValue::Bool}, {"backdrop", true, QJsonValue::String},
    {"filmstrip", true, QJsonValue::Bool}, {"tree", true, QJsonValue::Bool}, {"treePinned", true, QJsonValue::Bool},
    {"hiddenItems", true, QJsonValue::Bool}, {"cullingAdvance", true, QJsonValue::Bool}, {"openInNewWindow", true, QJsonValue::Bool},
    {"sort", true, QJsonValue::Object}, {"storageProfile", true, QJsonValue::String}, {"bindings", true, QJsonValue::Object},
    {"layouts", true, QJsonValue::Object}, {"layoutPresets", true, QJsonValue::Object},
    {"windows", false},   // the folder, photo and tabs of each window
    {"recovery", false},  // which window saved them last
    {"favorites", false}, // folders of this computer
    {"monitorCustomization", false}, // names the displays of this computer
    {"mapWithoutAsking", false}, // F3: a person agreed here that a map website gets a position; nobody agrees by importing a file
};
static_assert(std::ranges::all_of(kKeys, [](const Key& key) { return !key.preference || key.type != QJsonValue::Undefined; }), "Say which type the preference has.");
inline const Key* find(const QString& name) {
    const auto key = std::find_if(std::begin(kKeys), std::end(kKeys), [&](const Key& known) { return name == QLatin1String(known.name); });
    return key == std::end(kKeys) ? nullptr : key;
}
// Takes away what isn't a preference, also what this version doesn't know. Returns how many entries that were.
inline int keepPreferences(QJsonObject& root) {
    int others = 0;
    for (auto it = root.begin(); it != root.end();) {
        const Key* key = find(it.key());
        if (it.key() == QLatin1String("schema") || (key && key->preference)) { ++it; continue; }
        it = root.erase(it);
        ++others;
    }
    return others;
}
}
namespace settings_detail {
// What an import left out, and what it did with the pane layouts.
struct Imported {
    int leftOut{};           // entries that aren't preferences
    bool wrongType{};        // a preference that holds something else than it can
    int layouts{};           // taken over
    int keptLayouts{};       // not taken over, because the one here is of a newer version
    int unreadableLayouts{}; // of another version, or no layouts at all
    QString presetsFile;     // where the layout presets from before went, because they couldn't be read; empty: they could
};
bool importSettings(const QString& sourceFilePath, QString* error, Imported& imported); // glancelot::importSettings() with the details
// PRESETS-UNREADABLE: the saved layout presets in the settings are something else than a list of presets. They go into a file of their own
// beside the settings, and the list starts again without them. Without room for that file, they stay where they are.
struct PresetsAside {
    bool unreadable{};
    QString file; // where they are now; empty: still in the settings
};
PresetsAside putPresetsAside(QJsonObject& settings); // within an edit. If that fails afterwards, the file has to go again
PresetsAside putPresetsAside();                      // in an edit of its own, which only happens if there is something to do
QString presetsAsideText(const QString& file);       // what the person is told
// What an import reads of a file: at most one byte more than settings can have, so that a file that is too large is known by it.
QByteArray importBytes(QIODevice& file);
// Set while ViewerController::configurationReloaded tells of an import. The panes of an open window stay as they are then: an imported
// layout counts for the next window.
inline thread_local bool importAnnounced{};
}
}
