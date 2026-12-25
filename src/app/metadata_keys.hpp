#pragma once
// META-ROLES (docs/contracts/META-ROLES.md): the few facts per photo that the grid, the filmstrip and next/previous share.
// Private to the app. The core never sees it: it calls readSortKeys() through the installed SortKeyReader.
#include "glancelot/navigation.hpp"
#include <QString>
#include <cstdint>
#include <functional>
#include <optional>
#include <stop_token>

namespace glancelot {
enum class MetaState : std::uint8_t { Unrequested, Pending, Ready, Unavailable, Failed };
// Lightweight per-file keys, not the HUD's MetadataRecord. Parsed from at most kMaxReadBytes of the file header
// with a direct header reader. No QImageReader, no pixel decode, never on the GUI thread.
struct MetaKeys {
    static constexpr qint64 kMaxReadBytes = 64 * 1024;
    // EXIF DateTimeOriginal (+SubSecTimeOriginal) as wall-clock ms on a fixed epoch, ignoring OffsetTimeOriginal
    // for ordering. No fallback to file modified time.
    std::optional<std::int64_t> captureTime;
    std::optional<std::int16_t> captureOffsetMinutes;   // display only, when OffsetTimeOriginal exists
    std::uint32_t pixelWidth{}, pixelHeight{};          // display-oriented (EXIF orientation applied); 0 = unknown
    // -1 = rejected, 0 = explicitly unrated, 1..5 stars; nullopt = no rating found. The embedded XMP packet's xmp:Rating,
    // else embedded EXIF 0x4746.
    std::optional<std::int8_t> rating;
    MetaState state{MetaState::Unrequested};
    bool operator==(const MetaKeys&) const = default;
};

// Thread-safe (internal mutex), bounded LRU keyed by (path key, size, modified). A stale revision is a miss.
// Memory only, never written to disk. `modified` is the raw FileMeta value, in file clock ticks.
class MetadataKeyCache {
public:
    static constexpr std::size_t kMaxEntries = 100000; // the listing cap
    static MetadataKeyCache& instance();
    std::optional<MetaKeys> find(const QString& pathKey, std::uintmax_t size, std::int64_t modified) const;
    void store(const QString& pathKey, std::uintmax_t size, std::int64_t modified, const MetaKeys& keys);
    void invalidate(const QString& pathKey);
    void clear();
    std::size_t size() const;
private:
    MetadataKeyCache();
    struct Private;
    Private* d; // never destroyed: a worker stuck in the system can outlive static objects
};

// Reads one file's header on a worker thread. Admission and the cache are the caller's.
MetaKeys readMetaKeys(const QString& path, std::stop_token cancel);

// The order path. The files of one folder, for the grid's listing worker and the navigation worker alike: the first to ask
// reads the folder within its budget, the other waits and gets the same answer, also when that is partial.
// Only the lead may change the two budgets.
inline constexpr int kFolderKeyFiles = 20000;     // headers read in one pass
inline constexpr int kSlowFolderKeyMs = 4000;     // one pass on storage that isn't known to be an SSD, waiting included
bool readSortKeys(const std::vector<std::filesystem::path>& files, std::vector<FileMeta>& meta, std::stop_token cancel);
// What a pass left unread stays last, in every listing, until this says that the user came back to the folder or asked for
// the order again. Then the next listing goes on from there with a new budget. A step to the next photo never does.
void resumeSortKeys(const QString& folder);
// Installs readSortKeys. Call it on the GUI thread, which IoScheduler needs to belong to, before the first worker runs.
void installSortKeyReader();

namespace detail {
// For tests. Set it only while no worker reads.
struct MetaReadSeam {
    std::function<void(const QString& path)> beforeRead; // on the worker, before a file is opened
    int folderFiles{kFolderKeyFiles}, slowFolderMs{kSlowFolderKeyMs};
    int overdueMs{2000}; // a read that takes this long doesn't hold up the others
    std::function<QString(const QString& path)> drive; // instead of the drive that the path names
};
void setMetaReadSeam(MetaReadSeam seam);
void forgetSortKeys(); // every folder's record
int listingsWaiting(); // listings that wait for another one's pass
}
}
