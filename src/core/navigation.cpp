#include <optional>
#include "glancelot/perf_trace.hpp"
#include "glancelot/navigation.hpp"
#include "hidden_items.hpp"
#include "link_policy.hpp"
#include "photo_extensions.hpp"
#include "sort_keys.hpp"
#include <algorithm>
#include <atomic>
#include <fstream>
#include <memory>
#include <mutex>
#include <numeric>
#include <string_view>
#include <unordered_map>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <sys/stat.h>
#include <time.h>
#endif

namespace glancelot {
namespace {
namespace fs = std::filesystem;
using Native = fs::path::string_type;
using Unit = fs::path::value_type;
Unit fold(Unit c) { return c >= Unit('A') && c <= Unit('Z') ? Unit(c + ('a' - 'A')) : c; }
bool digit(Unit c) { return c >= Unit('0') && c <= Unit('9'); }
// Pinned portable policy: fold ASCII only; all other native units retain ordinal order.
// Numeric runs have unlimited precision; leading-zero/case ties use raw names last.
int compareNames(const Native& a, const Native& b) {
    std::size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (digit(a[i]) && digit(b[j])) {
            auto ae = i, be = j;
            while (ae < a.size() && digit(a[ae])) ++ae;
            while (be < b.size() && digit(b[be])) ++be;
            auto az = i, bz = j;
            while (az < ae && a[az] == Unit('0')) ++az;
            while (bz < be && b[bz] == Unit('0')) ++bz;
            if (ae - az != be - bz) return ae - az < be - bz ? -1 : 1;
            for (; az < ae; ++az, ++bz) {
                if (a[az] != b[bz]) return a[az] < b[bz] ? -1 : 1;
            }
            i = ae; j = be;
        } else {
            const auto ac = fold(a[i]), bc = fold(b[j]);
            if (ac != bc) return ac < bc ? -1 : 1;
            ++i; ++j;
        }
    }
    if (i != a.size() || j != b.size()) return i == a.size() ? -1 : 1;
    return 0;
}
bool sameComponent(const fs::path& a, const fs::path& b) {
#ifdef _WIN32
    const auto& x = a.native();
    const auto& y = b.native();
    return CompareStringOrdinal(x.data(), static_cast<int>(x.size()),
        y.data(), static_cast<int>(y.size()), TRUE) == CSTR_EQUAL;
#else
    return a == b;
#endif
}
bool inside(const fs::path& root, const fs::path& path) {
    auto r = root.begin(), p = path.begin();
    for (; r != root.end(); ++r, ++p)
        if (p == path.end() || !sameComponent(*r, *p)) return false;
    return true;
}
fs::path absolutePath(const fs::path& p, std::error_code& ec) {
    if (p.empty()) { ec = std::make_error_code(std::errc::invalid_argument); return {}; }
    if (p.is_absolute()) { ec.clear(); return p.lexically_normal(); } // Windows would drop a dot or a space at the end
    return fs::absolute(p, ec).lexically_normal();
}
// Junctions and volume mounts are also excluded (src/core/link_policy.hpp).
bool link(const fs::path& p, bool* remote = nullptr, bool* hidden = nullptr) { return detail::isLink(p, remote, hidden); }
using detail::safePath;
struct ScanCancelled {};
using MetaMap = std::unordered_map<fs::path::string_type, FileMeta>;
std::atomic_bool listsHidden{false};
// The hidden items of one listing: whether it has them, and the one photo that it has in any case.
struct Hidden { bool listed{}; const fs::path* keep{}; fs::path kept; bool leftOut{}; }; // leftOut: it left out a photo or folder
std::vector<fs::path> entries(const fs::path& directory, bool directories, std::stop_token cancel,
                              std::size_t limit = static_cast<std::size_t>(-1), bool* truncated = nullptr, MetaMap* meta = nullptr, bool includeMountedFolders = false, bool* failed = nullptr, Hidden* hiddenItems = nullptr) {
    std::optional<perf::ScopedSpan> enumeration(std::in_place,perf::Stage::Enumerate);
    std::vector<fs::path> result;
    if (cancel.stop_requested() || !safePath(directory, cancel)) {
        enumeration->setFlags(cancel.stop_requested() ? perf::Cancelled : perf::Failed);
        if (failed) *failed = true;
        return result;
    }
    std::error_code ec;
    const bool withHidden = hiddenItems ? hiddenItems->listed : hiddenItemsListed();
    const auto isKept = [&](const fs::path& path) { return hiddenItems && hiddenItems->keep && sameComponent(path.filename(), hiddenItems->keep->filename()); };
    const bool otherForm = detail::needsOtherForm(directory);
    // Whoever asks for `failed` wants to tell a folder that can't be read from an empty one.
    fs::directory_iterator it(detail::systemPath(directory), failed ? fs::directory_options::none : fs::directory_options::skip_permission_denied, ec), end;
    while (!ec && it != end) {
        if (cancel.stop_requested()) { enumeration->setFlags(perf::Cancelled); return {}; }
        // By the name alone first: what is left out isn't looked at.
        const auto name = detail::nameOf(it->path());
        const bool dot = !withHidden && detail::isDotName(name);
        bool left = dot && isKept(it->path()); // a hidden photo that stays in the list
        if (dot && !left) {
            std::error_code unknown;
            if (hiddenItems && !hiddenItems->leftOut) hiddenItems->leftOut = directories ? fs::is_directory(it->symlink_status(unknown)) : isSupportedImage(it->path());
            it.increment(ec); continue;
        }
        const auto path = otherForm ? directory / it->path().filename() : it->path(); // never the form the system was given
        const auto status = it->symlink_status(ec);
        bool sameVolume = true;
#ifndef _WIN32
        if (directories && !includeMountedFolders && !ec && fs::is_directory(status)) {
            struct stat parentDevice {}, childDevice {};
            sameVolume = ::stat(directory.c_str(), &parentDevice) == 0
                && ::stat(path.c_str(), &childDevice) == 0 && parentDevice.st_dev == childDevice.st_dev;
        }
#endif
        bool remote = false, attribute = false;
        const bool usable = !ec && sameVolume && !link(path, &remote, &attribute);
        if (attribute && !withHidden && !left) left = isKept(path);
        const bool wanted = usable && (directories ? fs::is_directory(status) : (fs::is_regular_file(status) && isSupportedImage(path)));
        if (wanted && attribute && !withHidden && !left) {
            if (hiddenItems) hiddenItems->leftOut = true;
        } else if (wanted) {
            if (result.size() >= limit) { if (truncated) *truncated = true; break; }
            result.push_back(path);
            if (left) hiddenItems->kept = path;
            if (meta && !directories) {
                // Directory iteration usually carries these already (Windows), so this is not a second pass of stats.
                std::error_code sizeError, timeError;
                const auto size = it->file_size(sizeError);
                const auto time = it->last_write_time(timeError);
                auto& listed = (*meta)[path.native()] = FileMeta{sizeError || timeError ? 0 : std::int64_t(time.time_since_epoch().count()),
                                                                 sizeError ? 0 : size, !sizeError && !timeError};
                listed.remote = remote;
            }
        }
        ec.clear();
        it.increment(ec);
    }
    if (cancel.stop_requested()) { enumeration->setFlags(perf::Cancelled); return {}; }
    if (ec) { enumeration->setFlags(perf::Failed); if (failed) *failed = true; }
    enumeration->setBytes(result.size()); enumeration.reset();
    perf::ScopedSpan timing(perf::Stage::Sort);
    timing.setBytes(result.size());
    try {
        std::sort(result.begin(), result.end(), [cancel](const fs::path& a, const fs::path& b) {
            if (cancel.stop_requested()) throw ScanCancelled{};
            return naturalLess(a, b);
        });
    } catch (const ScanCancelled&) { timing.setFlags(perf::Cancelled); return {}; }
    if (cancel.stop_requested()) { timing.setFlags(perf::Cancelled); return {}; }
    return result;
}
std::optional<fs::path> adjacentDirectory(const fs::path& root, fs::path current, int direction, std::stop_token cancel) {
    if (cancel.stop_requested()) return std::nullopt;
    if (direction > 0) {
        const auto children = entries(current, true, cancel);
        if (cancel.stop_requested()) return std::nullopt;
        if (!children.empty()) return children.front();
        while (!inside(current, root)) {
            if (cancel.stop_requested()) return std::nullopt;
            const auto parent = current.parent_path();
            const auto siblings = entries(parent, true, cancel);
            if (cancel.stop_requested()) return std::nullopt;
            const auto next = std::upper_bound(siblings.begin(), siblings.end(), current, naturalLess);
            if (next != siblings.end()) return *next;
            if (parent == current || !inside(root, parent)) break;
            current = parent;
        }
    } else if (!inside(current, root)) {
        const auto parent = current.parent_path();
        const auto siblings = entries(parent, true, cancel);
        if (cancel.stop_requested()) return std::nullopt;
        auto previous = std::lower_bound(siblings.begin(), siblings.end(), current, naturalLess);
        if (previous == siblings.begin()) return parent;
        current = *--previous;
        for (;;) {
            if (cancel.stop_requested()) return std::nullopt;
            const auto children = entries(current, true, cancel);
            if (cancel.stop_requested()) return std::nullopt;
            if (children.empty()) return current;
            current = children.back();
        }
    }
    return std::nullopt;
}
}

bool naturalLess(const fs::path& a, const fs::path& b) {
    const auto an = a.filename().native(), bn = b.filename().native();
    const auto comparison = compareNames(an, bn);
    if (comparison != 0) return comparison < 0;
    if (an != bn) return an < bn;
    return a.native() < b.native();
}
namespace {
using enum ImageFormatCategory;
constexpr detail::PhotoExtension kPhotoExtensions[] = {
    // Common pictures (FMT-02) and animated ones (FMT-02, FMT-03)
    {".jpg", "JPEG", Raster}, {".jpeg", "JPEG", Raster},
    {".png", "PNG", Raster}, {".apng", "PNG", Animated},
    {".gif", "GIF", Animated},
    {".webp", "WebP", Animated},
    {".tif", "TIFF", Raster}, {".tiff", "TIFF", Raster},
    {".bmp", "BMP", Raster},
    {".tga", "TGA", Raster},
    {".ico", "ICO", Raster}, // its largest picture (FMT-11)
    // Camera RAW files, shown through their embedded preview (FMT-06)
    {".dng", "", Raw}, {".cr2", "", Raw}, {".cr3", "", Raw}, {".nef", "", Raw}, {".nrw", "", Raw}, {".arw", "", Raw},
    {".sr2", "", Raw}, {".raf", "", Raw}, {".orf", "", Raw}, {".rw2", "", Raw}, {".pef", "", Raw}, {".iiq", "", Raw},
};
}
std::span<const detail::PhotoExtension> detail::photoExtensions() { return kPhotoExtensions; }

ImageFormatCategory imageCategory(const fs::path& path) {
    const auto extension = path.extension();
    const auto& units = extension.native();
    for (const auto& known : kPhotoExtensions)
        if (std::equal(units.begin(), units.end(), known.extension.begin(), known.extension.end(),
                       [](Unit c, char k) { return fold(c) == Unit(k); })) return known.category;
    return ImageFormatCategory::Unsupported;
}

bool isSupportedImage(const fs::path& path) {
    return imageCategory(path) != ImageFormatCategory::Unsupported;
}
std::vector<fs::path> imageFiles(const fs::path& directory, std::stop_token cancel) { return entries(directory, false, cancel); }
namespace {
std::uint64_t shuffleHash(const fs::path& path, std::uint64_t seed) {
    std::uint64_t value = 1469598103934665603ULL ^ seed; // FNV-1a over the file name, then a splitmix64 finalizer
    const auto name = path.filename(); // keep the temporary alive for the loop
    for (const auto unit : name.native()) { value ^= std::uint64_t(unit); value *= 1099511628211ULL; }
    value += seed * 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31);
}
bool sortBefore(const SortSpec& sort, const fs::path& a, const FileMeta& ma, const fs::path& b, const FileMeta& mb) {
    if (sort.key == SortKey::Name) return sort.descending ? naturalLess(b, a) : naturalLess(a, b);
    if (detail::needsSortKeys(sort.key)) {
        const auto before = detail::sortKeyBefore(sort, ma, mb);
        return before ? *before : naturalLess(a, b);
    }
    int order = 0;
    if (sort.key == SortKey::Shuffle) {
        const auto ha = shuffleHash(a, sort.seed), hb = shuffleHash(b, sort.seed);
        order = ha < hb ? -1 : ha > hb ? 1 : 0;
    } else {
        if (ma.known != mb.known) return ma.known; // unreadable metadata is last in both directions
        if (ma.known) {
            if (sort.key == SortKey::Modified) order = ma.modified < mb.modified ? -1 : ma.modified > mb.modified ? 1 : 0;
            else order = ma.size < mb.size ? -1 : ma.size > mb.size ? 1 : 0;
        }
    }
    if (order != 0) return sort.descending ? order > 0 : order < 0;
    return naturalLess(a, b);
}
}
bool fileSortBefore(const SortSpec& sort, const fs::path& a, const FileMeta& ma, const fs::path& b, const FileMeta& mb) { return sortBefore(sort, a, ma, b, mb); }
namespace {
struct InstalledReader { std::mutex mutex; std::shared_ptr<const SortKeyReader> reader; };
InstalledReader& installedReader() {
    static auto* installed = new InstalledReader; // never destroyed: a worker stuck in the system can outlive static objects
    return *installed;
}
}
void setHiddenItemsListed(bool listed) { listsHidden = listed; }
bool hiddenItemsListed() { return listsHidden; }
void setDefaultSortKeyReader(SortKeyReader reader) {
    auto next = reader ? std::make_shared<const SortKeyReader>(std::move(reader)) : nullptr;
    const std::scoped_lock lock(installedReader().mutex);
    installedReader().reader = std::move(next);
}
bool detail::readSortKeys(const std::vector<fs::path>& files, std::vector<FileMeta>& meta, std::stop_token cancel) {
    std::shared_ptr<const SortKeyReader> reader;
    { const std::scoped_lock lock(installedReader().mutex); reader = installedReader().reader; }
    return !reader || files.empty() || (*reader)(files, meta, cancel);
}
namespace {
std::vector<fs::path> sortedFiles(const fs::path& directory, const SortSpec& sort, std::stop_token cancel, std::vector<FileMeta>* meta, bool* partial, bool* failed, Hidden* hiddenItems = nullptr) {
    if (partial) *partial = false;
    MetaMap map;
    const bool readKeys = detail::needsSortKeys(sort.key);
    const bool needMeta = sort.key == SortKey::Modified || sort.key == SortKey::Size || readKeys;
    auto files = entries(directory, false, cancel, static_cast<std::size_t>(-1), nullptr, needMeta ? &map : nullptr, false, failed, hiddenItems);
    if (cancel.stop_requested()) return {};
    const auto lookup = [&](const fs::path& path) { const auto found = map.find(path.native()); return found == map.end() ? FileMeta{} : found->second; };
    std::vector<FileMeta> keys; // parallel to files, for the keys a reader supplies
    if (readKeys) {
        keys.reserve(files.size());
        for (const auto& file : files) keys.push_back(lookup(file));
        const bool complete = detail::readSortKeys(files, keys, cancel);
        if (cancel.stop_requested()) return {};
        if (partial) *partial = !complete;
    }
    perf::ScopedSpan timing(perf::Stage::Sort);
    timing.setBytes(files.size());
    if (readKeys) {
        // entries() returned natural order, so a stable sort by the key alone breaks every tie by natural name.
        std::vector<std::uint32_t> order(files.size());
        std::iota(order.begin(), order.end(), 0U);
        std::stable_sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) { return detail::sortKeyBefore(sort, keys[a], keys[b]).value_or(false); });
        std::vector<fs::path> sorted;
        sorted.reserve(files.size());
        if (meta) { meta->clear(); meta->reserve(files.size()); }
        for (const auto at : order) { sorted.push_back(std::move(files[at])); if (meta) meta->push_back(keys[at]); }
        return sorted;
    }
    if (sort.key == SortKey::Name) {
        // entries() already returns natural order, a strict total order, so descending is exactly its reverse.
        if (sort.descending) std::reverse(files.begin(), files.end());
    } else {
        try {
            std::sort(files.begin(), files.end(), [&](const fs::path& a, const fs::path& b) {
                if (cancel.stop_requested()) throw ScanCancelled{};
                return sortBefore(sort, a, lookup(a), b, lookup(b));
            });
        } catch (const ScanCancelled&) { timing.setFlags(perf::Cancelled); return {}; }
    }
    if (cancel.stop_requested()) { timing.setFlags(perf::Cancelled); return {}; }
    if (meta) { meta->clear(); meta->reserve(files.size()); for (const auto& file : files) meta->push_back(lookup(file)); }
    return files;
}
}
std::vector<fs::path> sortedImageFiles(const fs::path& directory, const SortSpec& sort, std::stop_token cancel, std::vector<FileMeta>* meta, bool* partial) {
    return sortedFiles(directory, sort, cancel, meta, partial, nullptr);
}
std::uint64_t folderStamp(const fs::path& directory) {
#ifdef _WIN32
    std::error_code ec;
    const auto time = fs::last_write_time(detail::systemPath(directory), ec); // counts as FILETIME does
    return ec ? 0 : std::uint64_t(time.time_since_epoch().count());
#else
    struct stat info {};
    return ::stat(directory.c_str(), &info) != 0 ? 0 : std::uint64_t(info.st_mtim.tv_sec) * 1000000000ULL + std::uint64_t(info.st_mtim.tv_nsec);
#endif
}
namespace {
std::uint64_t nextSerial() { static std::atomic_uint64_t last{0}; return ++last; }
// Whether the folder changed so shortly ago that its next change could get the same time. File systems keep it in steps of up to
// two seconds. A server's clock may run ahead, hence both directions; one that is further off is not recognised.
bool isRecent(std::uint64_t stamp) {
    if (stamp == 0) return false;
#ifdef _WIN32
    const auto now = std::uint64_t(fs::file_time_type::clock::now().time_since_epoch().count());
    constexpr std::uint64_t second = 10000000ULL;
#else
    struct timespec time {};
    if (::clock_gettime(CLOCK_REALTIME, &time) != 0) return false;
    const auto now = std::uint64_t(time.tv_sec) * 1000000000ULL + std::uint64_t(time.tv_nsec);
    constexpr std::uint64_t second = 1000000000ULL;
#endif
    return (now > stamp ? now - stamp : stamp - now) < 3 * second;
}
}
namespace {
// `keep`: the photo that is in the order also when it is hidden, because it is the current one.
std::shared_ptr<const FolderOrder> listFolderWith(const fs::path& directory, const SortSpec& sort, std::stop_token cancel, const fs::path* keep) {
    auto order = std::make_shared<FolderOrder>();
    order->directory = directory; order->sort = sort;
    order->serial = nextSerial(); order->stamp = folderStamp(directory); // both before the first file is read
    order->recent = isRecent(order->stamp);
    Hidden hidden{hiddenItemsListed(), keep && !keep->empty() ? keep : nullptr, {}, false};
    order->hiddenListed = hidden.listed;
    order->files = sortedFiles(directory, sort, cancel, &order->meta, &order->partial, &order->failed, &hidden);
    if (cancel.stop_requested()) return nullptr;
    order->meta.resize(order->files.size());
    order->guest = std::move(hidden.kept); order->leftOut = hidden.leftOut;
    return order;
}
}
std::shared_ptr<const FolderOrder> listFolder(const fs::path& directory, const SortSpec& sort, std::stop_token cancel) {
    return listFolderWith(directory, sort, cancel, nullptr);
}
std::int64_t relistPause(int failures, std::int64_t took) {
    constexpr std::int64_t afterSuccess = 60000, afterFailure = 10000;
    if (failures <= 0) return std::clamp<std::int64_t>(took, 0, afterSuccess);
    return std::min(afterFailure, std::max<std::int64_t>(std::int64_t{500} << std::min(failures - 1, 5), took));
}
namespace {
// One file as a listing would see it, by the same rules as entries().
enum class Seen { There, Gone, Unknown };
struct Look { Seen seen{Seen::Unknown}; FileMeta meta; bool hidden{}; };
Look lookAt(const fs::path& file) {
    Look look;
    look.hidden = detail::isDotName(detail::nameOf(file));
#ifdef _WIN32
    // The folder's own entry for the file, which is what a listing reads.
    WIN32_FIND_DATAW data{};
    const HANDLE find = FindFirstFileExW(detail::systemPath(file).c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, 0);
    if (find == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) look.seen = Seen::Gone;
        return look;
    }
    FindClose(find);
    if ((data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) || detail::leadsElsewhere(data)) { look.seen = Seen::Gone; return look; }
    look.meta = {std::int64_t((std::uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime),
                 (std::uintmax_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow, true};
    look.meta.remote = detail::contentIsRemote(data.dwFileAttributes);
    look.hidden = look.hidden || (data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN);
#else
    struct stat info {};
    if (::lstat(file.c_str(), &info) != 0) {
        if (errno == ENOENT || errno == ENOTDIR) look.seen = Seen::Gone;
        return look;
    }
    if (!S_ISREG(info.st_mode)) { look.seen = Seen::Gone; return look; }
    std::error_code ec;
    const auto time = fs::last_write_time(file, ec);
    if (!ec) look.meta = {std::int64_t(time.time_since_epoch().count()), std::uintmax_t(info.st_size), true};
#endif
    look.seen = Seen::There;
    return look;
}
// Whether the file's place in the order may be another one now. An order by date taken or dimensions keeps the place of a file
// that was edited until its header has been read again (META-ROLES).
bool movedInOrder(SortKey key, const FileMeta& listed, const FileMeta& now) {
    if (!now.known || (key != SortKey::Modified && key != SortKey::Size)) return false;
    return !listed.known || (key == SortKey::Modified ? listed.modified != now.modified : listed.size != now.size);
}
int indexOf(const std::vector<fs::path>& files, const fs::path& file) {
    const auto at = std::find_if(files.begin(), files.end(), [&](const fs::path& other) { return other.native() == file.native(); });
    return at == files.end() ? -1 : int(at - files.begin());
}
// The same, also if the name is spelled with other capitals there, where those don't make it another file.
int indexOfRenamed(const std::vector<fs::path>& files, const fs::path& file) {
    const int row = indexOf(files, file);
#ifdef _WIN32
    if (row < 0 && !file.empty()) {
        const auto name = file.filename();
        const auto at = std::find_if(files.begin(), files.end(), [&](const fs::path& other) { return sameComponent(other.filename(), name); });
        if (at != files.end()) return int(at - files.begin());
    }
#endif
    return row;
}
// A file's header isn't read here, so the keys that are known still place it.
void keepKeys(FileMeta& now, const FileMeta& known) {
    now.captured = known.captured; now.capturedKnown = known.capturedKnown;
    now.pixelWidth = known.pixelWidth; now.pixelHeight = known.pixelHeight; now.dimensionsKnown = known.dimensionsKnown;
}
constexpr std::size_t kManyGone = 32; // from here on one listing costs less than asking for each file
}
FolderListing childFolders(const fs::path& directory, std::stop_token cancel, std::size_t limit, bool includeMountedFolders) {
    FolderListing listing;
    if (cancel.stop_requested()) { listing.cancelled = true; return listing; }
    std::error_code ec;
    // A separate probe without skip_permission_denied distinguishes "cannot list" from "no subfolders".
    if (!safePath(directory, cancel)) { listing.cancelled = cancel.stop_requested(); listing.accessible = false; return listing; }
    { fs::directory_iterator probe(detail::systemPath(directory), ec); if (ec) { listing.accessible = false; return listing; } }
    listing.folders = entries(directory, true, cancel, limit, &listing.truncated, nullptr, includeMountedFolders);
    if (cancel.stop_requested()) { listing.folders.clear(); listing.cancelled = true; listing.truncated = false; }
    return listing;
}
SubtreeImage firstImageInSubtree(const fs::path& directory, std::stop_token cancel, std::size_t maxFolders) {
    SubtreeImage result;
    if (cancel.stop_requested()) return result;
    std::error_code ec;
    if (!safePath(directory, cancel)) { if (!cancel.stop_requested()) result.accessible = false; return result; }
    { fs::directory_iterator probe(detail::systemPath(directory), ec); if (ec) { result.accessible = false; return result; } }
    std::vector<fs::path> pending{directory};
    std::size_t visited = 0;
    bool budgetPruned=false;
    Hidden hidden{hiddenItemsListed(), nullptr, {}, false};
    while (!pending.empty()) {
        if (cancel.stop_requested()) return SubtreeImage{};
        if (visited++ >= maxFolders) { result.exhausted = true; return result; }
        const auto current = pending.back();
        pending.pop_back();
        const auto files = entries(current, false, cancel, static_cast<std::size_t>(-1), nullptr, nullptr, false, nullptr, &hidden);
        if (cancel.stop_requested()) return SubtreeImage{};
        if (!files.empty()) { result.image = files.front(); return result; }
        const auto children = entries(current, true, cancel, 20000, nullptr, nullptr, false, nullptr, &hidden);
        if (cancel.stop_requested()) return SubtreeImage{};
        result.hidden = hidden.leftOut;
        // Only the remaining DFS prefix can ever be visited under this budget. Keep
        // pending storage bounded too, even in a deeply nested high-fanout tree.
        const auto room=maxFolders-visited;
        const auto take=std::min(children.size(),room);
        budgetPruned=budgetPruned || take<children.size();
        for(auto i=take;i>0;--i)pending.push_back(children[i-1]);
        if(pending.size()>room){
            budgetPruned=true;
            pending.erase(pending.begin(),pending.begin()+(pending.size()-room));
        }
    }
    result.exhausted=budgetPruned;
    return result;
}
std::optional<fs::path> adjacentFolderImage(const fs::path& rootPath, const fs::path& directory, int direction, std::stop_token cancel) {
    if (direction == 0 || cancel.stop_requested()) return std::nullopt;
    std::error_code ec;
    const auto root = absolutePath(rootPath, ec);
    if (ec) return std::nullopt;
    const auto initial = absolutePath(directory, ec);
    if (ec || !inside(root, initial) || !safePath(root, cancel)) return std::nullopt;
    // A deleted current directory is a valid ordering anchor, but a live link is not.
    if (fs::exists(detail::systemPath(initial), ec) && !safePath(initial, cancel)) return std::nullopt;
    auto next = adjacentDirectory(root, initial, direction, cancel);
    while (next) {
        if (cancel.stop_requested()) return std::nullopt;
        const auto files = imageFiles(*next, cancel);
        if (cancel.stop_requested()) return std::nullopt;
        if (!files.empty()) return direction > 0 ? files.front() : files.back();
        next = adjacentDirectory(root, *next, direction, cancel);
    }
    return std::nullopt;
}

bool Navigator::open(const fs::path& file, std::error_code& error) {
    error.clear();
    const auto cancelled = [&] {
        if (!cancel_.stop_requested()) return false;
        error = std::make_error_code(std::errc::operation_canceled);
        return true;
    };
    if (cancelled()) return false;
    const auto path = absolutePath(file, error);
    if (error) return false;
    if (!isSupportedImage(path)) { error = std::make_error_code(std::errc::not_supported); return false; }
    if (!safePath(path, cancel_)) {
        if (cancelled()) return false;
        error = std::make_error_code(std::errc::no_such_file_or_directory); return false; }
    const bool regular = fs::is_regular_file(detail::systemPath(path), error);
    if (cancelled()) return false;
    if (!regular) {
        if (!error) error = std::make_error_code(std::errc::invalid_argument);
        return false;
    }
    // One whose content is only online isn't opened here: even that may fetch it. Any other is closed again at once. Kept open while
    // the folder is listed, it would keep the photo from being renamed or deleted on Windows, and a decoder that starts meanwhile
    // would inherit it.
    const bool readable = detail::isOnlineOnly(path) || std::ifstream(detail::systemPath(path), std::ios::binary).is_open();
    if (cancelled()) return false;
    if (!readable) { error = std::make_error_code(std::errc::permission_denied); return false; }
    auto order = listFolderWith(path.parent_path(), sort_, cancel_, &path); // a hidden photo that is asked for is shown
    if (cancelled() || !order) return false;
    const auto& files = order->files.list();
    const auto selected = std::find_if(files.begin(), files.end(), [&](const fs::path& candidate) {
        return cancel_.stop_requested() || sameComponent(candidate.filename(), path.filename());
    });
    if (cancelled()) return false;
    if (selected == files.end()) {
        // A listing that broke off may not have reached the photo. It is there, so its folder is the one to go on in.
        if (order->failed && takeWith(order, path, true)) { state_.root = path.parent_path(); return true; }
        error = std::make_error_code(std::errc::no_such_file_or_directory); return false;
    }
    if (cancelled()) return false;
    state_.root = path.parent_path();
    const auto row = int(selected - files.begin());
    take(std::move(order), row);
    return true;
}
bool Navigator::openDirectory(const fs::path& directory, std::error_code& error) {
    error.clear();
    const auto cancelled=[&] {
        if(!cancel_.stop_requested())return false;
        error=std::make_error_code(std::errc::operation_canceled); return true;
    };
    if(cancelled())return false;
    const auto path=absolutePath(directory,error);
    if(error)return false;
    if(!safePath(path,cancel_)) {
        if(!cancelled())error=std::make_error_code(std::errc::no_such_file_or_directory);
        return false;
    }
    // Do not use skip_permission_denied: an inaccessible folder must not look empty.
    fs::directory_iterator readable(detail::systemPath(path),error);
    if(error||cancelled())return false;
    auto order=listFolder(path,sort_,cancel_);
    if(cancelled()||!order)return false;
    state_.root=path;
    state_.current.clear(); anchor_={};
    const int row=order->files.empty()?-1:0;
    take(std::move(order),row);
    return true;
}
bool Navigator::setRoot(const fs::path& root) {
    if (state_.directory.empty() || cancel_.stop_requested()) return false;
    std::error_code ec;
    const auto path = absolutePath(root, ec);
    if (ec || !inside(path, state_.root) || !safePath(path, cancel_) || !fs::is_directory(detail::systemPath(path), ec) || ec || cancel_.stop_requested()) return false;
    state_.root = path;
    ++state_.generation;
    return true;
}
void Navigator::setBoundary(BoundaryMode mode) { state_.boundary = mode; }
std::optional<fs::path> Navigator::step(int direction) {
    if (direction == 0 || state_.current.empty() || cancel_.stop_requested()) return std::nullopt;
    refresh();
    if (cancel_.stop_requested()) return std::nullopt;
    const int count = int(state_.files.size());
    // The current image, or, when it was deleted, the position its remembered sort key would have had.
    int at = state_.row >= 0 ? state_.row : place(state_.current, anchor_);
    if (direction < 0) --at; else if (state_.row >= 0) ++at;
    if (at < 0 || at >= count) {
        if (state_.boundary == BoundaryMode::ContinueTree) return enterFolder(direction, true);
        if (state_.boundary != BoundaryMode::LoopFolder || count == 0) return std::nullopt;
        at = direction > 0 ? 0 : count - 1;
    }
    take(order_, at);
    return state_.current;
}
std::optional<fs::path> Navigator::stepKnown(int direction, const Accept& accept) {
    stale_ = false;
    if (direction == 0 || state_.current.empty() || !order_ || cancel_.stop_requested()) return std::nullopt;
    bool listed = false;
    const auto list = [&] { refresh(); listed = true; endTried_ = order_->failed; };
    // At the end: whether a listing may bring more photos. A folder that can't be read is not tried again at every step.
    const auto maybeMore = [&] { return !listed && (order_->failed ? !endTried_ : folderStamp(state_.directory) != order_->stamp); };
    for (int moves = 0;;) {
        if (cancel_.stop_requested()) return std::nullopt;
        const auto order = order_; // held: amend() replaces it
        const auto& files = order->files.list();
        const int count = int(files.size()), here = state_.row, last = direction > 0 ? count - 1 : 0;
        int at = here >= 0 ? here + direction : place(state_.current, anchor_) - (direction < 0 ? 1 : 0);
        const bool outside = accept && here >= 0 && !accept(files[std::size_t(here)]);
        if (outside) at = count - 1 - last;
        bool wrapped = outside, again = false;
        std::vector<int> gone;
        std::optional<fs::path> landing;
        for (int tried = 0; tried < count && !cancel_.stop_requested(); at += direction) {
            if (at < 0 || at >= count) {
                if (wrapped || state_.boundary != BoundaryMode::LoopFolder) break;
                // The first or last photo is only that if the folder is still as it was listed.
                if (maybeMore()) { list(); again = true; break; }
                wrapped = true; at = count - 1 - last;
            }
            ++tried;
            const auto& file = files[std::size_t(at)];
            if (accept && !accept(file)) continue;
            const auto look = lookAt(file);
            // One that was hidden since the folder was listed is passed like one that has gone. The current photo isn't.
            const bool hidden = look.seen == Seen::There && look.hidden && at != here && !hiddenItemsListed();
            if (look.seen == Seen::Gone || hidden) {
                gone.push_back(at);
                if (!listed && !(order->failed && endTried_) && (gone.size() >= kManyGone || (gone.size() == 1 && folderStamp(state_.directory) == 0))) { list(); again = true; break; }
                continue;
            }
            // A file that can't be looked at is still the neighbour: opening it says why.
            if (look.seen == Seen::There && moves < 8 && movedInOrder(sort_.key, order->meta[std::size_t(at)], look.meta)) {
                ++moves; again = true;
                gone.push_back(at);
                amend(gone, std::pair(file, look.meta));
                break;
            }
            landing = file;
            break;
        }
        if (again) continue;
        if (cancel_.stop_requested()) return std::nullopt;
        if (!gone.empty()) amend(gone);
        if (landing) {
            take(order_, order_ == order ? at : indexOf(order_->files.list(), *landing));
            // The one other thing that is asked for: whether the folder has changed since, for where nobody reports it.
            const auto stamp = listed ? order_->stamp : folderStamp(state_.directory);
            stale_ = stamp != 0 && stamp != order_->stamp;
            stampSeen_ = stale_ ? stamp : 0;
            return landing;
        }
        if (maybeMore()) { list(); continue; }
        if (state_.boundary != BoundaryMode::ContinueTree) return std::nullopt;
        // Leaving a folder that wasn't read to its end takes one more try, if the folder answers. The rest may be readable by now.
        if (!listed && order_->failed && folderStamp(state_.directory) != 0) { list(); continue; }
        return enterFolder(direction, !accept);
    }
}
bool Navigator::openKnown(const fs::path& file) {
    std::error_code ec;
    const auto path = absolutePath(file, ec);
    if (ec || !order_ || order_->failed || path.parent_path().native() != state_.directory.native() || !isSupportedImage(path)) return false;
    const auto look = lookAt(path);
    if (look.seen != Seen::There || cancel_.stop_requested()) return false;
    const auto& files = order_->files.list();
    int row = indexOfRenamed(files, path);
    if (row < 0) {
        if (detail::needsSortKeys(sort_.key)) return false; // its header would have to be read first
        std::vector<int> gone;
        if (state_.row >= 0 && lookAt(state_.current).seen == Seen::Gone) gone.push_back(state_.row); // it was renamed
        if (look.hidden && !order_->hiddenListed) {
            if (!gone.empty()) amend(gone);
            order_ = withGuest(order_, path);
        } else amend(gone, std::pair(path, look.meta));
        row = indexOf(order_->files.list(), path);
        if (row < 0) return false; // it has just gone
    } else if (movedInOrder(sort_.key, order_->meta[std::size_t(row)], look.meta)) {
        const auto listed = files[std::size_t(row)]; // amend() replaces the list
        amend({row}, std::pair(listed, look.meta));
        row = indexOf(order_->files.list(), listed);
    }
    take(order_, row);
    const auto stamp = folderStamp(state_.directory);
    stale_ = stamp != order_->stamp;
    stampSeen_ = stale_ ? stamp : 0;
    return true;
}
void Navigator::dropMissingCurrent() {
    if (state_.row >= 0 && lookAt(state_.current).seen == Seen::Gone) amend({state_.row});
}
bool Navigator::adopt(const std::shared_ptr<const FolderOrder>& order) {
    if (!order || !order_ || order->failed || order->serial <= order_->serial || order->sort != sort_ || order->directory.native() != state_.directory.native()) return false;
    auto next = order;
    const auto find = [&] {
        const auto& files = next->files.list();
        const bool stays = state_.row >= 0 && std::size_t(state_.row) < files.size() && files[std::size_t(state_.row)].native() == state_.current.native();
        return stays ? state_.row : indexOfRenamed(files, state_.current);
    };
    int row = find();
    if (row < 0 && !state_.current.empty()) {
        next = withGuest(order, state_.current);
        if (next != order) row = find();
    }
    if (next->files == order_->files && !next->files.same(order_->files)) {
        auto kept = std::make_shared<FolderOrder>(*next); // whoever shows the list sees that nothing has changed
        kept->files = order_->files;
        next = std::move(kept);
    }
    take(std::move(next), row);
    return true;
}
// Shows `order` with the file at `row` as the current one. -1: `current` isn't in it, and keeps the key it had.
// A hidden photo leaves the order with the step that leaves it.
void Navigator::take(std::shared_ptr<const FolderOrder> order, int row) {
    if (!order->guest.empty() && (row < 0 || order->files.list()[std::size_t(row)].native() != order->guest.native())) {
        const int at = indexOf(order->files.list(), order->guest);
        auto next = std::make_shared<FolderOrder>(*order);
        next->guest.clear();
        if (at >= 0) {
            auto files = order->files.list();
            files.erase(files.begin() + at); next->meta.erase(next->meta.begin() + at);
            next->files = std::move(files);
            if (row > at) --row;
        }
        order = std::move(next);
    }
    order_ = std::move(order);
    if (!order_->failed || state_.directory.native() != order_->directory.native()) endTried_ = false;
    state_.directory = order_->directory;
    state_.files = order_->files;
    state_.row = row;
    stale_ = false; stampSeen_ = 0;
    if (row >= 0) { state_.current = order_->files.list()[std::size_t(row)]; anchor_ = order_->meta[std::size_t(row)]; }
    ++state_.generation;
}
// Where `file` belongs in the order: the first place whose file comes after it.
int Navigator::place(const fs::path& file, const FileMeta& meta) const {
    const auto& files = order_->files.list();
    const auto at = std::partition_point(files.begin(), files.end(), [&](const fs::path& other) {
        return sortBefore(sort_, other, order_->meta[std::size_t(&other - files.data())], file, meta);
    });
    return int(at - files.begin());
}
// `order` with the hidden photo `file` at its place, if it was listed without hidden items and the photo is there; else `order`.
std::shared_ptr<const FolderOrder> Navigator::withGuest(const std::shared_ptr<const FolderOrder>& order, const fs::path& file) const {
    if (order->hiddenListed || file.parent_path().native() != order->directory.native()) return order;
    auto look = lookAt(file);
    if (look.seen != Seen::There || !look.hidden) return order;
    if (file.native() == state_.current.native()) keepKeys(look.meta, anchor_);
    auto next = std::make_shared<FolderOrder>(*order);
    auto files = order->files.list();
    if (const int before = order->guest.empty() ? -1 : indexOf(files, order->guest); before >= 0) { // one at a time
        files.erase(files.begin() + before); next->meta.erase(next->meta.begin() + before);
    }
    const auto at = std::partition_point(files.begin(), files.end(), [&](const fs::path& other) {
        return sortBefore(order->sort, other, next->meta[std::size_t(&other - files.data())], file, look.meta);
    }) - files.begin();
    files.insert(files.begin() + at, file); next->meta.insert(next->meta.begin() + at, look.meta);
    next->files = std::move(files); next->guest = file;
    return next;
}
// Corrects the order by what a look at single files has shown, until the next listing.
void Navigator::amend(std::vector<int> gone, const std::optional<std::pair<fs::path, FileMeta>>& added) {
    auto next = std::make_shared<FolderOrder>();
    next->directory = order_->directory; next->sort = order_->sort; next->stamp = order_->stamp;
    next->partial = order_->partial; next->failed = order_->failed; next->recent = order_->recent; next->amended = true; next->serial = nextSerial();
    next->hiddenListed = order_->hiddenListed; next->guest = order_->guest;
    std::sort(gone.begin(), gone.end());
    const auto& files = order_->files.list();
    std::vector<fs::path> kept;
    kept.reserve(files.size() + 1); next->meta.reserve(files.size() + 1);
    auto skip = gone.begin();
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (skip != gone.end() && std::size_t(*skip) == i) { ++skip; if (files[i].native() == next->guest.native() && !(added && added->first.native() == files[i].native())) next->guest.clear(); continue; }
        kept.push_back(files[i]); next->meta.push_back(order_->meta[i]);
    }
    if (added) {
        const auto at = std::partition_point(kept.begin(), kept.end(), [&](const fs::path& other) {
            return sortBefore(sort_, other, next->meta[std::size_t(&other - kept.data())], added->first, added->second);
        }) - kept.begin();
        kept.insert(kept.begin() + at, added->first); next->meta.insert(next->meta.begin() + at, added->second);
    }
    next->files = std::move(kept);
    const int row = indexOf(next->files.list(), state_.current);
    take(std::move(next), row);
}
// Shows an order that broke off before it reached `file`, with the file added as the current one, until a whole listing comes.
// False, and nothing changed, if the file isn't there. If it can't be looked at, that depends on whether it could just be opened.
bool Navigator::takeWith(const std::shared_ptr<const FolderOrder>& order, const fs::path& file, bool wasOpened) {
    auto look = lookAt(file);
    if (look.seen == Seen::Gone || (look.seen == Seen::Unknown && !wasOpened)) return false;
    if (file.native() == state_.current.native()) keepKeys(look.meta, anchor_);
    const auto added = file; // it may be state_.current
    take(order, -1);
    amend({}, std::pair(added, look.meta));
    if (look.hidden && !order_->hiddenListed) { // it is only there because it is the current one, as in withGuest()
        auto marked = std::make_shared<FolderOrder>(*order_);
        marked->guest = added;
        order_ = std::move(marked);
    }
    take(order_, indexOf(order_->files.list(), added));
    return true;
}
std::optional<fs::path> Navigator::folder(int direction) { return enterFolder(direction, false); }
std::optional<fs::path> Navigator::enterFolder(int direction, bool sortedLanding) {
    if (state_.directory.empty() || cancel_.stop_requested()) return std::nullopt;
    const auto destination = adjacentFolderImage(state_.root, state_.directory, direction, cancel_);
    if (!destination) return std::nullopt;
    auto order = listFolder(destination->parent_path(), sort_, cancel_);
    if (cancel_.stop_requested() || !order) return std::nullopt;
    const auto& files = order->files.list();
    // An explicit folder jump lands on the natural endpoint chosen by traversal, whatever the file sort (NAV-02).
    // Crossing a folder boundary while stepping continues the visible order instead, so no image is skipped.
    fs::path landing = *destination;
    if (sortedLanding && !files.empty()) landing = direction > 0 ? files.front() : files.back();
    const auto at = std::find(files.begin(), files.end(), landing);
    // The candidate can disappear between traversal and the final listing. Never
    // publish a current image that is absent from its accompanying snapshot.
    if (at == files.end() || cancel_.stop_requested()) return std::nullopt;
    const auto row = int(at - files.begin());
    take(std::move(order), row);
    return landing;
}
void Navigator::refresh() {
    if (state_.directory.empty() || cancel_.stop_requested()) return;
    auto order = listFolderWith(state_.directory, sort_, cancel_, &state_.current);
    if (cancel_.stop_requested() || !order) return;
    // Of two listings that broke off, the one that got further stays.
    if (order->failed && order_ && order_->failed && order_->sort == sort_ && order_->files.size() >= order->files.size()) return;
    // A deleted current keeps its last known sort key as the anchor for deterministic next/previous.
    const int row = indexOfRenamed(order->files.list(), state_.current);
    if (row < 0 && order->failed && !state_.current.empty() && takeWith(order, state_.current)) return;
    take(std::move(order), row);
}
void Navigator::setSort(const SortSpec& sort) {
    if (sort == sort_) return;
    sort_ = sort;
    refresh();
}
}
