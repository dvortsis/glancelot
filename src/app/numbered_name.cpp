#include "numbered_name.hpp"
#include <QDir>
#include <atomic>
#include <system_error>

namespace glancelot::assets::detail {
namespace fs = std::filesystem;
namespace {
std::atomic<int> numberLimitForTests{0};
}

QString numberedName(const AssetName& parts, int n) {
    return QStringLiteral("%1 (%2)%3").arg(parts.stem).arg(n).arg(parts.suffix);
}

AssetName nameParts(const QString& name, bool folder) {
    if (folder) return {name, {}};
    return splitAssetName(name, SidecarStyle::None);
}

int firstFreeNumber(const std::function<bool(int)>& isFree, std::stop_token cancel) {
    const int forTests = numberLimitForTests.load();
    const int limit = forTests > 0 ? forTests : kNumberLimit;
    for (int n = 2; n < limit; ++n) {
        if (cancel.stop_requested()) return 0;
        if (isFree(n)) return n;
    }
    return 0;
}

void setNumberLimitForTests(int limit) { numberLimitForTests.store(limit); }

bool occupiedOnDisk(const QString& path) {
    std::error_code error;
    fs::path native = nativePath(path);
#ifdef Q_OS_WIN
    // Without the prefix, a path over MAX_PATH reads as "not found", and a taken name would look free.
    const std::wstring& text = native.native();
    if (text.size() >= 240 && !text.starts_with(L"\\\\?\\")) {
        native = text.starts_with(L"\\\\") ? fs::path(L"\\\\?\\UNC\\" + text.substr(2)) : fs::path(L"\\\\?\\" + text);
    }
#endif
    const fs::file_status status = fs::symlink_status(native, error);
    if (status.type() == fs::file_type::not_found) return false;
    return error ? true : fs::exists(status); // a stat that fails for another reason can't prove the name is free
}

NameSet::NameSet(bool caseSensitive) : caseSensitive_(caseSensitive) {}

NameSet NameSet::read(const fs::path& directory, std::stop_token cancel) {
    LookupBackend& lookup = activeLookupBackend();
    std::vector<QString> names;
    fs::path sample;
    bool stopped = false;
    const bool readable = lookup.readDirectory(directory, [&](const ListingInput& entry) {
        if (cancel.stop_requested()) { stopped = true; return false; }
        if (sample.empty()) sample = entry.path.filename();
        names.push_back(displayPath(entry.path.filename()));
        return true;
    });
    NameSet set;
    // An empty folder has no sample, so the platform's usual rule applies to the names this plan gives out.
    set.caseSensitive_ = lookup.caseSensitive(directory, sample.empty() ? fs::path(".") : sample);
    set.listed_ = readable && !stopped;
    if (!set.listed_) set.unlistedDirectory_ = displayPath(directory);
    for (const QString& name : names) set.names_.insert(set.key(name));
    return set;
}

void NameSet::insert(const QString& name) { names_.insert(key(name)); }

bool NameSet::contains(const QString& name) const {
    if (names_.contains(key(name))) return true;
    return !unlistedDirectory_.isEmpty() && occupiedOnDisk(QDir(unlistedDirectory_).filePath(name));
}

} // namespace glancelot::assets::detail
