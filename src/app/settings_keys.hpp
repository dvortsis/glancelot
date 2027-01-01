#pragma once
// The one list of what settings.json holds at its top level. Exporting and importing settings carries the preferences and nothing else:
// the rest describes this computer and its windows. A new setting goes in here; portable_settings_tests fails for a key that isn't.
// `schema` is the version of the file, not a setting.
#include <QJsonObject>
#include <QString>
#include <algorithm>
#include <iterator>

namespace glancelot {
namespace settings_keys {
struct Key { const char* name; bool preference; };
inline constexpr Key kKeys[] = {
    {"appearance", true}, {"textScale", true}, {"reducedMotion", true}, {"highContrast", true}, {"largeTargets", true},
    {"boundary", true}, {"wheel", true}, {"wheelModifiers", true}, {"nearest", true}, {"backdrop", true},
    {"filmstrip", true}, {"tree", true}, {"treePinned", true}, {"sort", true}, {"storageProfile", true},
    {"bindings", true}, {"layouts", true}, {"layoutPresets", true},
    {"windows", false},   // the folder, photo and tabs of each window
    {"recovery", false},  // which window saved them last
    {"favorites", false}, // folders of this computer
    {"monitorCustomization", false}, // names the displays of this computer
};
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
// glancelot::importSettings(), and how many entries of the file were left out.
bool importSettings(const QString& sourceFilePath, QString* error, int& leftOut);
// Set while ViewerController::configurationReloaded tells of an import. The panes of an open window stay as they are then: an imported
// layout counts for the next window.
inline thread_local bool importAnnounced{};
}
}
