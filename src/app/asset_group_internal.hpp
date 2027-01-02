#pragma once
// Private to src/app and tests/asset_group_tests.cpp: helpers the three mutation services share, and the seam that lets
// tests count, slow down and fake the filesystem reads behind assets::expand (whose signature is frozen).
#include "glancelot/asset_group.hpp"
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <array>
#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace glancelot::assets::detail {
// The reads expand() may perform. Worker thread only.
struct LookupBackend {
    virtual ~LookupBackend() = default;
    // One directory read. `visit` returns false to stop early. False when the directory can't be read.
    virtual bool readDirectory(const std::filesystem::path& directory, const std::function<bool(const ListingInput&)>& visit) = 0;
    // One no-follow stat; nullopt when the path is gone or can't be read.
    virtual std::optional<MutationTarget> snapshot(const std::filesystem::path& path) = 0;
    // Volume semantics of `directory`, judged from `sample`, a file name expected to be inside it.
    virtual bool caseSensitive(const std::filesystem::path& directory, const std::filesystem::path& sample) = 0;
    virtual std::chrono::steady_clock::time_point now() = 0;
};
// Tests only: nullptr restores the real filesystem. Not synchronised, so set it while no expansion is running.
void setLookupBackendForTests(LookupBackend* backend);
// The backend in use: the real filesystem unless a test set one. Worker thread only.
LookupBackend& activeLookupBackend();

// expand(), plus the asset each `included` entry belongs to, for keep both and skip (contract, "What counts as one asset"):
// assetKeys[i] is the key of included[i]. Members of one group share a key, in either scope. A Derived file left out beside a
// Raw or Rendered member is a group of its own with its FullName sidecar, so the pair shares a key apart from that group.
// Anything ungrouped (role Other, a folder, a link, a lone file, or a file whose folder couldn't be read in time) is keyed by
// its own path, or with its sidecars if it has any. Same reads, budget and cancel as expand(); on cancel the keys are empty.
struct KeyedExpansion {
    Expansion expansion;
    std::vector<std::string> assetKeys;
};
KeyedExpansion expandWithAssetKeys(const std::vector<std::filesystem::path>& requested, Scope scope, Operation operation,
                                   const GroupingSnapshot* hint, std::stop_token cancel = {});

// A snapshot is only a hint while it describes the current listing. Older generations are dropped, never merged.
inline const GroupingSnapshot* hintIfCurrent(const GroupingSnapshot* snapshot, std::uint64_t currentListingGeneration) {
    return snapshot && snapshot->listingGeneration == currentListingGeneration ? snapshot : nullptr;
}

// "file" and anything unknown is FileOnly, so a typo can never widen an operation.
Scope scopeFromName(const QString& name);
QString scopeName(Scope scope);

QString displayPath(const std::filesystem::path& path);
std::filesystem::path nativePath(const QString& path);

// A file name split where an asset rename would split it: IMG.CR2 -> IMG + .CR2, and the FullName sidecar IMG.CR2.xmp ->
// IMG + .CR2.xmp. A name with no extension (or only a leading dot) has an empty suffix.
struct AssetName { QString stem, suffix; };
AssetName splitAssetName(const QString& fileName, SidecarStyle sidecar);

// A sidecar belongs to its photo by name: if that is the photo that was seen, the sidecar goes along, also when another program has
// written it since. Every other companion has something to show, so it has to be the file that was seen itself.
inline bool goesByName(const Planned& planned) { return planned.companion && planned.member.role == Role::Sidecar; }
// The plan scope "sidecars", which every delete, copy, move and rename starts with: of the companions only the .xmp files go, and of these only
// those of a file that was asked for. Every other one is left out as NotApplicable. `assetKeys`, if given, loses the same entries. One
// that was asked for itself brings nothing along.
inline constexpr char kSidecarsScope[] = "sidecars";
void onlyOwnSidecars(Expansion& expansion, std::vector<std::string>* assetKeys = nullptr);
// The same for a sidecar that was asked for itself: a mark writes it, and the grid doesn't list the folder again for that, so what it
// says of the file may be older. `seen` is what was seen under the name of `now`. Only a file that holds its contents itself goes by
// its name, not a link or a folder. Worker only: it may look at the file.
bool requestedByName(const SeenFile& seen, const MutationTarget& now);
bool namedAsSidecar(const std::filesystem::path& path); // by the name alone; no look at the file
bool namedAsPhoto(const std::filesystem::path& path);   // the same, for the photos that a set can have. The app shows some others too
bool namedAsVideo(const std::filesystem::path& path);   // and for the video of a Live Photo
// A file that another program keeps beside a photo, and that never has a sidecar of its own. By the name alone.
bool neverHasSidecar(const std::filesystem::path& path);
// What can name a photo's sidecars, in any case: the folder with the photo's whole name, and with its stem. And which of these a sidecar
// has: IMG.CR2.xmp the first of IMG.CR2, and IMG.xmp the second of every IMG.
std::array<std::string, 2> sidecarKeysOf(const std::filesystem::path& photo);
std::string sidecarKeyOf(const std::filesystem::path& sidecar);

// The summary keys every scoped plan shares: companions [{path, name, role, requestedBy, included, exclusion}] (included
// ones first, at most kMaxExcludedListed), companionsNotListed, companionsIncomplete. `exclusion` is empty on an included
// companion. An empty scope name leaves the scope key out.
void addCompanionSummary(QVariantMap& summary, const Expansion& expansion, Scope scope);

// The sidecars that a delete or a move leaves in place: one stays when any file that it may belong to stays. IMG.xmp may belong to
// every file called IMG, and IMG.CR2.xmp to IMG.CR2. Case never tells them apart, so in doubt a sidecar stays. That is so for one that
// was asked for itself too: who selects everything means the photo with all that belongs to it. Which files those are is up to the
// caller: what the command refuses, and when it takes whole sets also what its folders still have.
class LeftInPlace {
public:
    // It stays. Without `anyFormat`, anything but a photo or a motion video is ignored. `ownNameOnly`: of IMG.mov, only IMG.mov.xmp.
    void photo(const std::filesystem::path& path, bool anyFormat = false, bool ownNameOnly = false);
    bool sidecar(const std::filesystem::path& path); // whether it stays; if so, it is named with the photo from then on
    QString neededBy(const std::filesystem::path& sidecar) const; // the path of the file that it stays for, or empty
    std::size_t sidecars() const { return sidecars_.size(); }    // so many stay
    // Each row of `rejected` gets `sidecars`, the names of those that stay with it in one text. No companion that stays is `included`.
    void describe(QVariantMap& summary) const;
private:
    std::unordered_map<std::string, QString> photos_; // the photo's path, by folder and what its sidecars are called
    std::map<QString, QStringList> names_;            // of the sidecars, by the photo's path
    std::set<QString> sidecars_;                      // their paths
};

enum class SnapshotState { Same, Changed, Missing, Unknown }; // Changed was read and differs; Unknown couldn't be read
// Revalidation for transfers and renames: identity where the volume has one, plus size and modified time for files.
SnapshotState compareToSnapshot(const MutationTarget& snapshot);
}
