#pragma once
// B1 (ASSET-GROUP, "Plan cost and cancel"): the one place a "name (n)" is made, and the set of names a destination folder
// already holds. Private to src/app and its tests. CopyMoveService's plan reads the destination once into a NameSet, so a
// collision check is a lookup, not a stat; execution uses occupiedOnDisk, which never follows a link.
#include "asset_group_internal.hpp"
#include <QSet>
#include <QString>
#include <filesystem>
#include <functional>
#include <stop_token>

namespace glancelot::assets::detail {

// {IMG, .CR2} and 2 -> "IMG (2).CR2".
QString numberedName(const AssetName& parts, int n);
// How one item is numbered on its own: a file splits before its last suffix ("a.tar.gz" -> "a.tar (2).gz"), a name whose only
// dot leads it stays whole (".profile (2)"), and a folder is never split ("Trip.2024 (2)"). An asset's members split with
// splitAssetName instead, so a FullName sidecar keeps naming its file.
AssetName nameParts(const QString& name, bool folder);

// Numbers tried run from 2 up to, but not including, this limit.
inline constexpr int kNumberLimit = 10000;
// The first n from 2 for which `isFree(n)` holds. 0 when none below the limit does (or below the test limit), or when
// `cancel` stops the search.
int firstFreeNumber(const std::function<bool(int)>& isFree, std::stop_token cancel = {});
// Tests only: a lower limit, so an exhausted search needs a handful of files. 0 restores kNumberLimit.
void setNumberLimitForTests(int limit);

// Whether anything stands at `path`: a file, a folder, or a link whether or not its target exists. Never follows a link.
bool occupiedOnDisk(const QString& path);

// File names compared by a volume's case rule: case-folded where the volume matches names insensitively, exact elsewhere.
// Names only, never stems: "IMG.jpg" and "IMG.JPG" are one name on NTFS and two on ext4.
class NameSet {
public:
    // One read of `directory` through the same backend and case probe as expand(), with every entry included: hidden and
    // system files, folders, and links whether or not they resolve. When the folder can't be listed, contains() falls back
    // to a no-follow stat of the name in it. Check `cancel` after the call: a cancelled read is incomplete.
    // `also` sees each entry of that read.
    static NameSet read(const std::filesystem::path& directory, std::stop_token cancel = {}, const std::function<void(const ListingInput&)>& also = {});
    // An empty set with the given rule, nothing on disk behind it.
    explicit NameSet(bool caseSensitive);

    bool caseSensitive() const { return caseSensitive_; }
    bool listed() const { return listed_; }
    void insert(const QString& name);
    bool contains(const QString& name) const;

private:
    NameSet() = default;
    QString key(const QString& name) const { return caseSensitive_ ? name : name.toCaseFolded(); }
    QSet<QString> names_;
    QString unlistedDirectory_; // set when the read failed: contains() then also asks the disk
    bool caseSensitive_{};
    bool listed_{};
};

} // namespace glancelot::assets::detail
