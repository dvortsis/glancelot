#pragma once
// META-ROLES (docs/contracts/META-ROLES.md): the few facts per photo that the grid, the filmstrip and next/previous share.
// Private to the app. The core never sees it: it calls readSortKeys() through the installed SortKeyReader.
#include "glancelot/navigation.hpp"
#include <QString>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>

namespace glancelot {
enum class MetaState : std::uint8_t { Unrequested, Pending, Ready, Unavailable, Failed };
// Unreadable: something in the file points to a rating that can't be read, its metadata goes on past the part that is read, or the file is
// damaged or can't be read. NotSearched: nobody looks for stars in this format, such as CR3, RAF, ORF and RW2.
enum class OwnStars : std::uint8_t { None, Some, Unreadable, NotSearched };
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
    // else embedded EXIF 0x4746. An overlay that has an answer replaces it, and nothing tells afterwards that it did.
    std::optional<std::int8_t> rating;
    // What the file itself says, in the same numbers. A sidecar never has a say in it, so it stays right when the sidecar changes or goes (C2B).
    std::optional<std::int8_t> ownRating;
    // What the file itself says about its rating is known: the XMP packet has one, or every place that can hold one was read to its end.
    // False for a format that isn't searched for one, past the read limit, and where something looks like a rating that can't be read.
    // `state` doesn't tell: a photo can be Ready without this. Whoever writes a rating needs it, because "none found" may hide one.
    bool ratingKnown{};
    // What the file itself says about stars, also behind a rejection of its own, and when a sidecar has the say in `rating` (C2B).
    OwnStars ownStars{OwnStars::None};
    MetaState state{MetaState::Unrequested};
    std::uint32_t overlay{};                            // the rating overlay that has been asked; 0 for none
    bool operator==(const MetaKeys&) const = default;
};

// Thread-safe (internal mutex), bounded LRU keyed by (path key, size, modified). A stale revision is a miss.
// Memory only, never written to disk. `modified` is the raw FileMeta value, in file clock ticks.
class MetadataKeyCache {
public:
    static constexpr std::size_t kMaxEntries = 100000; // the listing cap
    static MetadataKeyCache& instance();
    // `remote`: the file can't be read again now, so what forgetFolder() set aside still counts.
    std::optional<MetaKeys> find(const QString& pathKey, std::uintmax_t size, std::int64_t modified, bool remote = false) const;
    void store(const QString& pathKey, std::uintmax_t size, std::int64_t modified, const MetaKeys& keys);
    // For what an invalidate() may overtake, such as a sidecar's rating: note stamp() before reading. False, with nothing stored, when
    // the photo was invalidated since, so what was read may be the state before the change.
    std::uint64_t stamp() const;
    bool store(const QString& pathKey, std::uintmax_t size, std::int64_t modified, const MetaKeys& keys, std::uint64_t readSince);
    void forgetFolder(const QString& folderKey); // every file directly in it, at once and without a walk; for an explicit refresh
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

// Sidecar rating (C1). Installed once at startup, called on the reading worker only when ratings are wanted (the display path
// and requestAllMetadata, not a captured or dimensions sort), because it does sidecar I/O outside the per-file bound. nullopt
// keeps the embedded value. After a sidecar changed, invalidate the photo in the cache and request its row again.
using RatingOverlay = std::function<std::optional<std::int8_t>(const QString& imagePath)>;
void setRatingOverlay(RatingOverlay overlay);

// The display path and the key pass. `key` is the path key; the other two are the listed revision.
struct MetaFile { QString path, key; std::uintmax_t size{}; std::int64_t modified{}; };
// What is known without I/O: capture date and size, and the rating too if hasRating() says so. Any thread.
std::optional<MetaKeys> knownMetaKeys(const QString& key, std::uintmax_t size, std::int64_t modified, bool remote = false);
bool hasRating(const MetaKeys& keys); // false: an installed overlay has not been asked for this file yet
enum class MetaPass { Window, Folder }; // the rows on screen, ahead of everything else, or a whole folder, behind everything else
// Worker thread. Makes each file known in turn and calls `done` with its key, also for a file that has changed meanwhile and so
// stays unknown. For a folder, false if a file could not be read or its keys have left the bounded cache again.
bool loadMetaKeys(const std::vector<MetaFile>& files, MetaPass pass, std::stop_token cancel, const std::function<void(const QString& key)>& done);

// The order path. The files of one folder, for the grid's listing worker and the navigation worker alike. One reader per folder
// reads them on its own thread; whoever lists waits until the keys are in or the budget ends, and all get the same answer, also
// when that is partial. Then unread files stay last until the whole folder is read: the order changes once more, never in between.
// Only the lead may change the budget.
inline constexpr int kFolderKeyFiles = 20000;     // headers read before the first order shows
inline constexpr int kFolderKeyMs = 4000;         // and the time that takes at most, waiting included, on any storage
inline constexpr int kNewFileKeyMs = 50;          // what a listing waits for a file that joins a folder whose order shows already
bool readSortKeys(const std::vector<std::filesystem::path>& files, std::vector<FileMeta>& meta, std::stop_token cancel);
// GUI thread. Whoever shows a folder in such an order holds one. While there is one, what a partial order left out is read in the
// background, behind everything else; `complete` is called once, when the whole order is in. Without one the reading stops.
class SortKeyLease {
public:
    SortKeyLease(const QString& folder, std::function<void()> complete);
    ~SortKeyLease();
    SortKeyLease(const SortKeyLease&) = delete;
    SortKeyLease& operator=(const SortKeyLease&) = delete;
    const QString& folder() const { return folder_; } // its path key
private:
    friend struct SortKeyLeases;
    QString folder_;
    std::function<void()> complete_;
    std::shared_ptr<struct FolderPass> pass_;
};
// On the navigation worker, around one job. A listing of `stepIn` neither waits nor reads: it takes the order that shows. Landing
// in any other folder may wait for its budget, and endSortKeyWait() ends that wait with what is known by then.
class SortKeyScope {
public:
    explicit SortKeyScope(const QString& stepIn = {});
    ~SortKeyScope();
    SortKeyScope(const SortKeyScope&) = delete;
    SortKeyScope& operator=(const SortKeyScope&) = delete;
};
// GUI thread, for an explicit refresh: what is known of the folder's files is read again when they are listed next. An order that
// shows stays until that is through, and no listing waits for it.
void refreshSortKeys(const QString& folder);
void endSortKeyWait();                         // any thread; a key was pressed, or the user wants to move on
bool sortKeysShown(const QString& folder);     // whether listing the folder can take the order that shows
// Installs readSortKeys, and lets any key press end a wait for a landing. Call it on the GUI thread, which IoScheduler needs to
// belong to, before the first worker runs.
void installSortKeyReader();

namespace detail {
// For tests. Set it only while no worker reads.
struct MetaReadSeam {
    std::function<void(const QString& path)> beforeRead; // on the worker, before a file is opened
    int folderFiles{kFolderKeyFiles}, folderMs{kFolderKeyMs};
    int overdueMs{2000}; // a read that takes this long doesn't hold up the others
    int graceMs{150};    // a folder that is read this fast is not cut short by a key
    std::function<QString(const QString& path)> drive{}; // instead of the drive that the path names
};
void setMetaReadSeam(MetaReadSeam seam);
void forgetSortKeys(); // every folder's record
int windowsWaiting();  // windows that wait for their turn to read
int listingsWaiting(); // listings that wait for a folder's reader
}
}
