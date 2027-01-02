#pragma once
// Which sidecars a delete, a move or a rename leaves in place. Worker thread only. Private to the three services (ASSET-GROUP, "Which sidecars a
// delete takes").
#include "asset_group_internal.hpp"
#include "glancelot/navigation.hpp"
#include <algorithm>
#include <array>
#include <compare>
#include <filesystem>
#include <functional>
#include <map>
#include <stop_token>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace glancelot::assets::detail {
inline bool isSidecar(const MutationTarget& target) { return target.kind == TargetKind::File && namedAsSidecar(target.path); }
// A sidecar goes only when no file is left that it may belong to, whatever the format of that file and whatever the reason that it stays.
// look() finds these files. It is asked for the plan, so that the question and its number are true, and again right before the sidecars
// of a folder go. Both times it reads the folder itself, once, because no list of formats has every file that can have a sidecar.
class SidecarRule {
public:
    // `wholeFolder`: the command takes what belongs with its files, so every file in the folder counts. Else the person named each file,
    // and a sidecar stays only for one of these. `mine`: the sidecars that this is about, if not all of them.
    SidecarRule(const std::vector<MutationTarget>& targets, bool wholeFolder, const std::function<bool(const MutationTarget&)>& mine = {}) : wholeFolder_(wholeFolder) {
        for (const auto& target : targets) if (isSidecar(target) && (!mine || mine(target))) {
            wanted_[sidecarKeyOf(target.path)];
            folders_.try_emplace(target.path.parent_path(), target.path.filename());
        }
        if (!empty()) for (const auto& target : targets) if (target.kind == TargetKind::File && !isSidecar(target)) asked(target.path, true);
    }
    bool empty() const { return wanted_.empty(); }
    const std::map<std::filesystem::path, std::filesystem::path>& folders() const { return folders_; } // that have sidecars of the command, with one of them
    // A file of this command. False when it needs none of the sidecars.
    bool asked(const std::filesystem::path& file, bool goes) {
        if (neverHasSidecar(file)) return false;
        const auto keys = sidecarKeysOf(file);
        bool needs = false;
        for (const std::string& key : keys) if (const auto one = wanted_.find(key); one != wanted_.end()) {
            needs = one->second.asked = true;
            one->second.photo = one->second.photo || (goes && (namedAsPhoto(file) || isSupportedImage(file)));
        }
        if (needs) asked_.insert(keys[0]);
        if (needs && goes) going_.insert(file.native());
        return needs;
    }
    bool hasAsked(const std::filesystem::path& sidecar) const { const auto one = wanted_.find(sidecarKeyOf(sidecar)); return one != wanted_.end() && one->second.asked; }
    // A file that the plan leaves out. The same file under the same name may be in the plan all the same, when it was asked for twice.
    void leftOut(const std::filesystem::path& file, LeftInPlace& left) const {
        const auto keys = sidecarKeysOf(file);
        if ((wanted_.contains(keys[0]) || wanted_.contains(keys[1])) && !goes(file, keys[0]) && !isFolder(file)) left.photo(file, true);
    }
    // One listing. Every file in the folder that needs one of the sidecars is noted in `left`; for the plan, without those that go. False
    // when the folder couldn't be read to its end.
    bool look(const std::filesystem::path& folder, bool forPlan, LeftInPlace& left, const std::stop_token& cancel) {
        const bool read = activeLookupBackend().readDirectory(folder, [&](const ListingInput& entry) {
            if (cancel.stop_requested()) return false;
            if (namedAsSidecar(entry.path)) {
                if (const auto one = wanted_.find(sidecarKeyOf(entry.path)); one != wanted_.end()) one->second.listed = true;
                return true;
            }
            if (neverHasSidecar(entry.path)) return true;
            const auto keys = sidecarKeysOf(entry.path);
            const auto stem = wanted_.find(keys[1]);
            if (stem == wanted_.end() && !wanted_.contains(keys[0])) return true;
            const bool own = asked_.contains(keys[0]);
            if (forPlan ? goes(entry.path, keys[0]) : !wholeFolder_ && !own) return true;
            if (!entry.regularFile && isFolder(entry.path)) return true;
            // IMG.xmp is the photo's. A video beside it that the command doesn't take has only IMG.mov.xmp.
            left.photo(entry.path, true, !own && stem != wanted_.end() && stem->second.photo && namedAsVideo(entry.path));
            return true;
        });
        return read && !cancel.stop_requested();
    }
    // Whether the last look saw the sidecar itself. A folder that may not be read can look like an empty one.
    bool listed(const std::filesystem::path& sidecar) const { const auto one = wanted_.find(sidecarKeyOf(sidecar)); return one != wanted_.end() && one->second.listed; }
private:
    static bool isFolder(const std::filesystem::path& path) { const auto now = activeLookupBackend().snapshot(path); return now && now->kind == TargetKind::Folder; }
    bool goes(const std::filesystem::path& file, const std::string& key) const {
        if (going_.contains(file.native())) return true;
        if (!asked_.contains(key)) return false;             // and here it is called that in another case: the same file, or another one
        const auto folder = folders_.find(file.parent_path());
        return folder != folders_.end() && !activeLookupBackend().caseSensitive(folder->first, folder->second);
    }
    struct Wanted { bool asked{}, photo{}, listed{}; };      // whether a file of the command has it, and whether that is a photo that goes
    bool wholeFolder_;
    std::unordered_map<std::string, Wanted> wanted_;         // the sidecars of the command, by what they are called
    std::map<std::filesystem::path, std::filesystem::path> folders_;
    std::unordered_set<std::string> asked_;                  // the files of the command that have one of them, in any case
    std::unordered_set<std::filesystem::path::string_type> going_;        // and as they are written
};
// Each sidecar right after the last file that has one of its names, so that it is known by then what became of these files. `targetOf` gives
// the MutationTarget of an item, and `namesOf` the names of a target: a sidecar has the first one.
template <class Item, class TargetOf, class NamesOf>
void putInOrder(std::vector<Item>& items, const TargetOf& targetOf, const NamesOf& namesOf) {
    if (std::none_of(items.begin(), items.end(), [&](const Item& item) { return isSidecar(targetOf(item)); })) return;
    using Name = typename std::invoke_result_t<NamesOf, const MutationTarget&>::value_type;
    std::unordered_map<Name, std::size_t> last;
    for (std::size_t i = 0; i < items.size(); ++i)
        if (const MutationTarget& target = targetOf(items[i]); !isSidecar(target)) for (const Name& name : namesOf(target)) last[name] = i;
    struct Place { std::size_t after; bool sidecar; std::size_t was; auto operator<=>(const Place&) const = default; };
    std::vector<Place> places;
    places.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        const MutationTarget& target = targetOf(items[i]);
        const bool sidecar = isSidecar(target);
        const auto file = sidecar ? last.find(namesOf(target)[0]) : last.end();
        places.push_back({file == last.end() ? i : file->second, sidecar, i});
    }
    std::sort(places.begin(), places.end());
    std::vector<Item> ordered;
    ordered.reserve(items.size());
    for (const Place& place : places) ordered.push_back(std::move(items[place.was]));
    items = std::move(ordered);
}
}
