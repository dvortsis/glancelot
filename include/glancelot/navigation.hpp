#pragma once
#include "contracts.hpp"
#include <functional>
#include <memory>
#include <optional>
#include <system_error>
#include <stop_token>
#include <utility>

namespace glancelot {
bool naturalLess(const std::filesystem::path& a, const std::filesystem::path& b);
bool isSupportedImage(const std::filesystem::path& path);
enum class ImageFormatCategory { Raster, Animated, Raw, Unsupported };
ImageFormatCategory imageCategory(const std::filesystem::path& path);
std::vector<std::filesystem::path> imageFiles(const std::filesystem::path& directory, std::stop_token cancel = {});
// File order inside one folder. Folder order and explicit folder-jump landing stay natural (NAV-02/NAV-06).
// Stepping across a boundary starts at the target folder's visible sorted endpoint to avoid skipping images.
// Ties break by natural name; entries whose metadata cannot be read sort last in both directions. Shuffle is a
// deterministic permutation of (file name, seed): it does not change when files are added or removed elsewhere.
// META-ROLES (docs/contracts/META-ROLES.md). Captured: EXIF capture time as a wall-clock value, ignoring any offset. Dimensions:
// display-oriented pixel area, then width. Missing values are last in both directions and ties break by natural name. Without
// a reader (setDefaultSortKeyReader) every value is missing, so both give natural order. Append only.
enum class SortKey { Name, Modified, Size, Shuffle, Captured, Dimensions };
struct SortSpec {
    SortKey key{SortKey::Name};
    bool descending{false};
    std::uint64_t seed{1};
    bool operator==(const SortSpec&) const = default;
};
// `known` means the stat succeeded. The extended keys carry their own flags so "missing last" applies per key; they are
// appended with defaults so positional FileMeta{modified, size, known} stays valid.
struct FileMeta {
    std::int64_t modified{}; std::uintmax_t size{}; bool known{};
    std::int64_t captured{};                     // wall-clock milliseconds on a fixed epoch
    std::uint32_t pixelWidth{}, pixelHeight{};   // display-oriented
    bool capturedKnown{}, dimensionsKnown{};
    bool remote{};                               // the content isn't on this computer: reading it could start a download
};
// META-ROLES order path. Fills the extended keys for `files` (same length as `meta`) on the calling worker thread. It honours
// `cancel`, reads a bounded header per file under IoScheduler Metadata admission, and leaves a *Known flag false for any file
// it could not or would not read. Returns false when the folder budget ended the pass early (the result is then partial).
using SortKeyReader = std::function<bool(const std::vector<std::filesystem::path>& files,
                                         std::vector<FileMeta>& meta, std::stop_token cancel)>;
// Process-wide, installed once by the app before the first worker runs (core stays Qt-free). Every Navigator, sortedImageFiles and
// listDirectory reads it, so no construction site can miss it. Empty: Captured/Dimensions treat every key as missing, which gives
// natural-name order, deterministic and identical across traversal, filmstrip and grid. Thread-safe to read.
void setDefaultSortKeyReader(SortKeyReader reader);
// UX-17 (A7A). Whether listings include hidden items: names that begin with a dot, and the hidden attribute on Windows. Process-wide
// and off at first; the app sets it from the setting. Each listing below asks once, when it begins. A folder that is named itself is
// listed whether it is hidden or not. Glancelot's own working files are never listed. Any thread.
void setHiddenItemsListed(bool listed);
bool hiddenItemsListed();
// The file order itself (exposed so ordering properties, e.g. unreadable metadata last, are testable).
bool fileSortBefore(const SortSpec& sort, const std::filesystem::path& a, const FileMeta& metaA,
                    const std::filesystem::path& b, const FileMeta& metaB);
// `meta`, when given, receives one entry per returned file (same order); Name and Shuffle read no real metadata.
// `partial`, when given, is true if the reader's folder budget ended first: the files it did not read are then last.
std::vector<std::filesystem::path> sortedImageFiles(const std::filesystem::path& directory, const SortSpec& sort,
    std::stop_token cancel = {}, std::vector<FileMeta>* meta = nullptr, bool* partial = nullptr);
// Immediate child directories for the folder tree, in the same natural order and with the same link/volume
// policy as traversal. `accessible` is false when the directory cannot be listed (denied, missing, or reached
// through a link); `cancelled` results carry no folders. Only one directory level is read.
// The folder browser may explicitly include mount points; automatic traversal retains its volume boundary.
// `truncated` means more than `limit` folders exist; the returned folders are then an unordered-source subset
// (still naturally sorted) so a huge directory cannot make the worker allocate without bound.
struct FolderListing { std::vector<std::filesystem::path> folders; bool accessible{true}, cancelled{false}, truncated{false}; };
FolderListing childFolders(const std::filesystem::path& directory, std::stop_token cancel = {}, std::size_t limit = 20000, bool includeMountedFolders = false);
// First eligible image in `directory` or, failing that, in its subfolders in traversal (preorder, natural) order,
// looking at no more than `maxFolders` directories. `exhausted` means the budget ended the search; `accessible`
// is false when `directory` itself cannot be read; a cancelled search returns nothing. `hidden`: without an image, whether a
// hidden photo or folder was left out.
struct SubtreeImage { std::optional<std::filesystem::path> image; bool exhausted{false}, accessible{true}, hidden{false}; };
SubtreeImage firstImageInSubtree(const std::filesystem::path& directory, std::stop_token cancel = {}, std::size_t maxFolders = 500);
// Lazy traversal searches directories under root; never follows directory links.
// Cancellation is cooperative; a blocked operating-system filesystem call cannot be interrupted.
std::optional<std::filesystem::path> adjacentFolderImage(
    const std::filesystem::path& root, const std::filesystem::path& directory, int direction,
    std::stop_token cancel = {});
// One listing of one folder in one order. Whoever shows or steps through the folder shares it; it never changes.
struct FolderOrder {
    std::filesystem::path directory;
    SortSpec sort;
    SharedFiles files;
    std::vector<FileMeta> meta;   // parallel to files
    std::uint64_t stamp{};        // folderStamp() before the listing began; 0 if the folder couldn't be asked
    std::uint64_t serial{};       // counts up over all orders, by when their listing began: a higher one knows more
    bool partial{};               // as in sortedImageFiles
    bool failed{};                // the folder couldn't be read, or not to its end: another listing is due
    bool recent{};                // the folder had changed just before the listing, so one more change may leave `stamp` as it is
    bool amended{};               // changed since by what a step found: another listing is due
    bool hiddenListed{};          // what hiddenItemsListed() said when it was listed
    bool leftOut{};               // that listing left out a hidden photo
    std::filesystem::path guest;  // the one hidden photo in `files` all the same, because it is the current one; it goes when it is left
};
// How many ms to wait before a folder is listed again, after a listing that took `took` ms and `failures` failed ones in a row.
// A listing that succeeded is followed by a rest as long as itself, up to a minute. So listing a large folder that is being filled
// takes at most half of the time, unless one listing takes over a minute. A folder that couldn't be read is tried again within 10 s.
std::int64_t relistPause(int failures, std::int64_t took);
// When the folder's entries last changed, in the unit of the file system (0: it can't be read). Not every file system says.
std::uint64_t folderStamp(const std::filesystem::path& directory);
// Null if cancelled.
std::shared_ptr<const FolderOrder> listFolder(const std::filesystem::path& directory, const SortSpec& sort, std::stop_token cancel = {});
class Navigator {
public:
    bool open(const std::filesystem::path& file, std::error_code& error);
    // Exact folder visit, including empty folders; worker-only, failure preserves the snapshot.
    bool openDirectory(const std::filesystem::path& directory, std::error_code& error);
    bool setRoot(const std::filesystem::path& root);
    void setBoundary(BoundaryMode mode);
    // Re-lists the current folder in the new order; the current image stays current.
    void setSort(const SortSpec& sort);
    const SortSpec& sort() const { return sort_; }
    bool sortPartial() const { return order_ && order_->partial; }
    void setCancellation(std::stop_token cancel) { cancel_ = cancel; }
    std::optional<std::filesystem::path> step(int direction);
    // The same step through the order that is known, without listing the folder. Only the photos it would land on are looked at:
    // one that is gone is dropped from the order and passed over, one that belongs elsewhere now (it was written to, in an order
    // by date or size) is moved there. It lists the folder when many are gone, when the folder can't be reached, and at the end
    // of a folder that has changed or wasn't read to its end. A folder that can't be read is listed there only once, and once
    // more by each step that would leave it.
    // `accept` limits it to the files of a filter; if `current` is none of them, it goes to the first or last one, and past the end to
    // the neighbouring folder's natural first or last photo (NAV-05).
    using Accept = std::function<bool(const std::filesystem::path&)>;
    std::optional<std::filesystem::path> stepKnown(int direction, const Accept& accept = {});
    // Makes a file of the current folder the current one without listing, also one that has just come. False if that takes
    // open(): the file is in another folder, can't be found, or its place is not known.
    bool openKnown(const std::filesystem::path& file);
    // Takes `current` out of the order if its file is gone. Its place is kept, so a step goes on from there.
    void dropMissingCurrent();
    // Takes a listing made elsewhere. False if it is not of this folder and order, failed, or is older than what is known.
    bool adopt(const std::shared_ptr<const FolderOrder>& order);
    const std::shared_ptr<const FolderOrder>& order() const { return order_; }
    // Another listing is due: the last stepKnown() or openKnown() saw that the folder has changed since it was listed, or the
    // listing broke off, or hidden items have been switched on or off since.
    bool orderStale() const { return stale_ || (order_ && (order_->amended || order_->failed || order_->hiddenListed != hiddenItemsListed())); }
    // The folder's new time of change, if that is what it saw; 0 if that is the one of the order.
    std::uint64_t stampSeen() const { return stampSeen_; }
    // Explicit folder jump: lands on the natural first/last image of the target folder (NAV-02).
    std::optional<std::filesystem::path> folder(int direction);
    void refresh();
    const NavigationSnapshot& snapshot() const { return state_; }
private:
    std::optional<std::filesystem::path> enterFolder(int direction, bool sortedLanding);
    void take(std::shared_ptr<const FolderOrder> order, int row);
    int place(const std::filesystem::path& file, const FileMeta& meta) const;
    bool takeWith(const std::shared_ptr<const FolderOrder>& order, const std::filesystem::path& file, bool wasOpened = false);
    std::shared_ptr<const FolderOrder> withGuest(const std::shared_ptr<const FolderOrder>& order, const std::filesystem::path& file) const;
    void amend(std::vector<int> gone, const std::optional<std::pair<std::filesystem::path, FileMeta>>& added = {});
    NavigationSnapshot state_;     // its files are those of order_
    SortSpec sort_;
    std::shared_ptr<const FolderOrder> order_;
    FileMeta anchor_;              // sort key of `current`, kept so a deleted current still has an order position
    std::stop_token cancel_;
    bool stale_{};
    std::uint64_t stampSeen_{};
    bool endTried_{};              // a step has listed the folder already, in vain; the next try is the background's
};
}
