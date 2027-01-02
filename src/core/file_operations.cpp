#include "glancelot/file_operations.hpp"
#include "system_path.hpp"
#include "read_target.hpp"
#include "plan_probe.hpp"
#include "link_policy.hpp"
#include "revalidation.hpp"
#include "same_file.hpp"
#include <algorithm>
#include <cwctype>
#include <exception>
#include <string_view>
#include <unordered_set>
#include <utility>
#ifdef _WIN32
#include <vector>
#else
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#endif

// DELETE-01 core: snapshot, planning and revalidated execution of user-initiated moves to the Trash/Recycle Bin.
// Every filesystem read here is no-follow: the leaf is opened as itself (FILE_FLAG_OPEN_REPARSE_POINT / lstat) and
// every ancestor must be link-free (detail::safePath), so a request can never reach a link's target. This file has
// no mutation of its own: the only mutation is TrashBackend::moveToTrash, called by executeDeletion after the
// target has just been revalidated.
namespace glancelot {
namespace {
namespace fs = std::filesystem;

// Snapshot plus the facts only planning needs.
struct Probe {
    MutationTarget target;
    bool special{};          // device, socket, FIFO, console name ...
    bool root{};             // the item is itself the root of a volume or share
    bool readOnlyVolume{};
};

// Absolute, lexically normal, no trailing separator except on a bare root, preferred separators.
fs::path normal(const fs::path& path) {
    auto p = path.lexically_normal();
    p.make_preferred();
    while (!p.has_filename() && p.has_relative_path()) p = p.parent_path();
    return p;
}
#ifdef _WIN32
std::wstring fold(const fs::path& path) {
    std::wstring key = path.native();
    for (auto& c : key) c = wchar_t(std::towlower(c));
    return key;
}
#else
std::string fold(const fs::path& path) { return path.native(); }
#endif
// Folded normal() paths, which can be asked for a part of one.
using Key = fs::path::string_type;
using KeyView = std::basic_string_view<fs::path::value_type>;
struct KeyHash {
    using is_transparent = void;
    std::size_t operator()(KeyView key) const { return std::hash<KeyView>{}(key); }
};
using Keys = std::unordered_set<Key, KeyHash, std::equal_to<>>;
struct IdentityHash {
    std::size_t operator()(const FileIdentity& id) const { return std::hash<std::uint64_t>{}(id.file * 31 + id.volume); }
};
// Lexical roots: "/", "C:\", "\\server\share". Also device-namespace paths, which are never targets.
bool lexicalRoot(const fs::path& p) {
    if (!p.has_relative_path()) return true;
#ifdef _WIN32
    const std::wstring name = p.root_name().native();
    if (name.size() > 2 && (name[0] == L'\\' || name[0] == L'/') && (name[1] == L'\\' || name[1] == L'/')) {
        // \\server\share: the share component is the root of that filesystem.
        const fs::path relative = p.relative_path();
        return std::distance(relative.begin(), relative.end()) <= 1;
    }
#endif
    return false;
}
bool deviceNamespace(const fs::path& p) {
#ifdef _WIN32
    const auto& n = p.native();
    return n.size() >= 4 && (n[0] == L'\\' || n[0] == L'/') && (n[1] == L'\\' || n[1] == L'/') && (n[2] == L'?' || n[2] == L'.')
        && (n[3] == L'\\' || n[3] == L'/');
#else
    (void)p; return false;
#endif
}

#ifdef _WIN32
bool missingError(DWORD error) {
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND || error == ERROR_INVALID_NAME
        || error == ERROR_BAD_NETPATH || error == ERROR_BAD_NET_NAME || error == ERROR_INVALID_DRIVE;
}
// Reads the item itself (never a reparse target). nullopt + clear error: the path does not exist.
std::optional<Probe> probe(const fs::path& path, std::error_code& error, bool volumeFacts, bool veryLong = false) {
    error.clear();
    HANDLE handle = CreateFileW((veryLong ? detail::systemPath(path) : detail::commandPath(path)).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        const DWORD last = GetLastError();
        if (!missingError(last)) error = std::error_code(int(last), std::system_category());
        return std::nullopt;
    }
    Probe result;
    BY_HANDLE_FILE_INFORMATION info{};
    const bool disk = GetFileType(handle) == FILE_TYPE_DISK;
    const bool ok = disk && GetFileInformationByHandle(handle, &info);
    const DWORD last = GetLastError();
    FILE_BASIC_INFO basic{};
    if (ok && !GetFileInformationByHandleEx(handle, FileBasicInfo, &basic, sizeof(basic))) basic = {};
    const bool link = ok && detail::leadsElsewhere(handle, info.dwFileAttributes);
    CloseHandle(handle);
    if (!disk) { result.special = true; result.target.path = path; return result; }
    if (!ok) { error = std::error_code(int(last), std::system_category()); return std::nullopt; }
    auto& t = result.target;
    t.path = path;
    t.kind = (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? TargetKind::Folder : TargetKind::File;
    t.link = link;
    t.identity = {info.dwVolumeSerialNumber, (std::uint64_t(info.nFileIndexHigh) << 32) | info.nFileIndexLow};
    if (const auto none = detail::noFileIndexForTesting.load(); none && none(path)) t.identity.file = 0;
    // FILETIME ticks are file_clock ticks on MSVC (the same unit directory_listing publishes).
    t.modified = std::int64_t((std::uint64_t(info.ftLastWriteTime.dwHighDateTime) << 32) | info.ftLastWriteTime.dwLowDateTime);
    t.bytes = t.kind == TargetKind::File ? ((std::uintmax_t(info.nFileSizeHigh) << 32) | info.nFileSizeLow) : 0;
    t.born = (std::uint64_t(info.ftCreationTime.dwHighDateTime) << 32) | info.ftCreationTime.dwLowDateTime;
    t.changed = std::uint64_t(basic.ChangeTime.QuadPart);
    result.special = (info.dwFileAttributes & FILE_ATTRIBUTE_DEVICE) != 0;
    if (volumeFacts) {
        // The volume (or mounted folder) that holds the item. An item that is its own volume path is a root.
        std::vector<wchar_t> volume(32768);
        if (GetVolumePathNameW(path.c_str(), volume.data(), DWORD(volume.size()))) {
            const fs::path volumePath = normal(fs::path(volume.data()));
            result.root = fold(volumePath) == fold(path);
            std::wstring root = volume.data();
            if (root.empty() || root.back() != L'\\') root += L'\\';
            DWORD flags = 0;
            if (GetVolumeInformationW(root.c_str(), nullptr, 0, nullptr, nullptr, &flags, nullptr, 0))
                result.readOnlyVolume = (flags & FILE_READ_ONLY_VOLUME) != 0;
        }
    }
    return result;
}
#else
std::int64_t ticks(const struct stat& st) {
#ifdef __APPLE__
    return std::int64_t(st.st_mtimespec.tv_sec) * 1000000000 + st.st_mtimespec.tv_nsec;
#else
    return std::int64_t(st.st_mtim.tv_sec) * 1000000000 + st.st_mtim.tv_nsec;
#endif
}
// Creation and change time, as in fs_watch::Revision.
void addTimes(MutationTarget& target, [[maybe_unused]] const struct stat& st) {
#ifndef __APPLE__
    target.changed = std::uint64_t(st.st_ctim.tv_sec) * 1000000000ULL + std::uint64_t(st.st_ctim.tv_nsec);
#endif
#ifdef __linux__
    struct statx extended{};
    if (::statx(AT_FDCWD, target.path.c_str(), AT_SYMLINK_NOFOLLOW, STATX_BTIME | STATX_INO, &extended) == 0
        && (extended.stx_mask & STATX_BTIME) && extended.stx_ino == st.st_ino) // not of a file that took the name in between
        target.born = std::uint64_t(extended.stx_btime.tv_sec) * 1000000000ULL + std::uint64_t(extended.stx_btime.tv_nsec);
#endif
}
std::optional<Probe> probe(const fs::path& path, std::error_code& error, bool volumeFacts, bool = false) {
    error.clear();
    struct stat st{};
    if (::lstat(path.c_str(), &st) != 0) {
        const int e = errno;
        if (e != ENOENT && e != ENOTDIR) error = std::error_code(e, std::generic_category());
        return std::nullopt;
    }
    Probe result;
    auto& t = result.target;
    t.path = path;
    t.link = S_ISLNK(st.st_mode);
    t.identity = {std::uint64_t(st.st_dev), std::uint64_t(st.st_ino)};
    if (const auto none = detail::noFileIndexForTesting.load(); none && none(path)) t.identity.file = 0;
    t.modified = ticks(st);
    addTimes(t, st);
    if (t.link) {
        // Classify a link by what it names, for wording only; its contents are never read or counted.
        struct stat target{};
        t.kind = ::stat(path.c_str(), &target) == 0 && S_ISDIR(target.st_mode) ? TargetKind::Folder : TargetKind::File;
        t.bytes = t.kind == TargetKind::File ? std::uintmax_t(st.st_size) : 0;
    } else if (S_ISDIR(st.st_mode)) {
        t.kind = TargetKind::Folder;
    } else if (S_ISREG(st.st_mode)) {
        t.kind = TargetKind::File; t.bytes = std::uintmax_t(st.st_size);
    } else {
        result.special = true;
    }
    if (volumeFacts) {
        const auto parent = path.parent_path();
        struct stat up{};
        // A mount point lives on another device than its parent; "/" is its own parent.
        if (!t.link && S_ISDIR(st.st_mode) && ::lstat(parent.c_str(), &up) == 0)
            result.root = up.st_dev != st.st_dev || (up.st_ino == st.st_ino && up.st_dev == st.st_dev);
        struct statvfs volume{};
        if (::statvfs(parent.c_str(), &volume) == 0) result.readOnlyVolume = (volume.f_flag & ST_RDONLY) != 0;
    }
    return result;
}
#endif

// What a look at a target and at everything in it found, before it may go to the trash.
enum class Look { Fine, Cancelled, TooLong, TooLongInside, OnlineInside, NotChecked };

#ifdef _WIN32
// `path` with every short 8.3 name in it replaced by the real one. Empty if that can't be told.
fs::path realName(const fs::path& path) {
    std::vector<wchar_t> found(32768);
    const DWORD length = GetLongPathNameW(path.c_str(), found.data(), DWORD(found.size()));
    if (length > 0 && length < found.size()) return fs::path(std::wstring(found.data(), length));
    // Every folder above has to be listed for the answer, which not everyone may do. Without a "~" there is nothing to replace.
    return path.native().find(L'~') == std::wstring::npos ? path : fs::path();
}
// No-follow look at everything under a folder: counts up to `limit` entries, and looks at the length of all of them. Links count as
// one file and are never entered. What can't be read is no reason to go on. It keeps one open listing per level, and a path that is
// too long ends it, so its memory stays small however much the folder holds.
Look lookInside(MutationTarget& target, const fs::path& real, std::uint64_t limit, std::stop_token cancel, fs::path& item, bool going) {
    struct Level {
        HANDLE find{INVALID_HANDLE_VALUE};
        fs::path directory;
        Level(HANDLE handle, fs::path path) : find(handle), directory(std::move(path)) {}
        Level(Level&& other) noexcept : find(std::exchange(other.find, INVALID_HANDLE_VALUE)), directory(std::move(other.directory)) {}
        Level& operator=(Level&&) = delete;
        ~Level() { if (find != INVALID_HANDLE_VALUE) FindClose(find); }
    };
    std::vector<Level> levels;
    WIN32_FIND_DATAW data{};
    bool have = false; // `data` holds the next entry of the innermost folder
    const auto enter = [&](fs::path directory) {
        if (const auto hook = detail::folderHookForTesting.load(); hook && hook(directory)) return false;
        const HANDLE find = FindFirstFileExW(detail::systemPath(directory / L"*").c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (find == INVALID_HANDLE_VALUE) { have = false; return GetLastError() == ERROR_FILE_NOT_FOUND; } // nothing in it at all
        levels.emplace_back(find, std::move(directory));
        return have = true;
    };
    if (!enter(real)) return Look::NotChecked;
    while (!levels.empty()) {
        if (cancel.stop_requested()) return Look::Cancelled;
        if (!have) {
            if (FindNextFileW(levels.back().find, &data)) have = true;
            else if (GetLastError() != ERROR_NO_MORE_FILES) return Look::NotChecked;
            else { levels.pop_back(); continue; }
        }
        have = false;
        const std::wstring_view name(data.cFileName);
        if (name == L"." || name == L"..") continue;
        item = levels.back().directory / data.cFileName;
        if (detail::tooLongForCommands(item)) return Look::TooLongInside;
        // The Recycle Bin takes no file whose content is elsewhere, and the shell would be asked for the whole folder at once.
        if (going && !(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && detail::contentIsRemote(data.dwFileAttributes)) return Look::OnlineInside;
        const bool folder = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !detail::leadsElsewhere(data);
        if (target.contentFiles + target.contentFolders >= limit) target.contentCountComplete = false;
        else ++(folder ? target.contentFolders : target.contentFiles);
        if (folder && !enter(item)) return Look::NotChecked;
    }
    return Look::Fine;
}
// Runs when the user asks and again right before the item goes (`going`), which is when everything in a folder has to be on this
// computer. `item` is what was found in the folder. Only a file with a "~" in its path is asked for its real name.
Look lookAt(MutationTarget& target, std::uint64_t limit, std::stop_token cancel, fs::path& item, bool going = false) {
    // A folder that can't be read counts as none that leads elsewhere, and the look into it says what is wrong.
    const bool folder = target.kind == TargetKind::Folder && !(target.link && detail::leadsElsewhere(target.path));
    const fs::path real = folder || target.path.native().find(L'~') != std::wstring::npos ? realName(target.path) : target.path;
    if (real.empty()) return Look::NotChecked;
    if (detail::tooLongForCommands(real)) return Look::TooLong;
    if (!folder) return Look::Fine;
    const Look found = lookInside(target, real, limit, cancel, item, going);
    if (found == Look::TooLongInside || found == Look::OnlineInside) item = item.lexically_relative(real);
    return found;
}
#else
// Bounded, no-follow count of everything under a folder target. Links inside count as one file and are never entered; an
// unreadable subfolder or the limit marks the count incomplete ("at least"). No path is too long for the Trash here.
Look lookAt(MutationTarget& target, std::uint64_t budget, std::stop_token cancel, fs::path&) {
    if (target.kind != TargetKind::Folder || target.link) return Look::Fine;
    std::vector<fs::path> pending{target.path};
    while (!pending.empty()) {
        if (cancel.stop_requested()) return Look::Cancelled;
        const fs::path directory = std::move(pending.back());
        pending.pop_back();
        std::error_code ec;
        fs::directory_iterator it(directory, ec), end;
        if (ec) { target.contentCountComplete = false; continue; }
        for (; it != end; it.increment(ec)) {
            if (cancel.stop_requested()) return Look::Cancelled;
            if (budget == 0) { target.contentCountComplete = false; return Look::Fine; }
            --budget;
            std::error_code statusError;
            const auto own = it->symlink_status(statusError);
            if (!statusError && fs::is_directory(own)) { ++target.contentFolders; pending.push_back(it->path()); }
            else ++target.contentFiles;
        }
        if (ec) target.contentCountComplete = false;
    }
    return Look::Fine;
}
#endif
// Right before the item goes: a longer path may have been made in it since the plan.
Look lookAgain([[maybe_unused]] const MutationTarget& planned, [[maybe_unused]] std::stop_token cancel, [[maybe_unused]] fs::path& item) {
#ifdef _WIN32
    MutationTarget again = planned;
    return lookAt(again, 0, cancel, item, true);
#else
    return Look::Fine;
#endif
}
DeleteResult result(const fs::path& path, DeleteOutcome outcome, std::string message = {}) { return {path, outcome, std::move(message)}; }
}

std::optional<MutationTarget> snapshotTarget(const fs::path& path, std::error_code& error) {
    auto found = probe(normal(path), error, false);
    if (!found) return std::nullopt;
    return found->target;
}
std::optional<MutationTarget> detail::readTarget(const fs::path& path, std::error_code& error) {
    auto found = probe(normal(path), error, false, true);
    if (!found) return std::nullopt;
    return found->target;
}

DeletionPlan planDeletion(const std::vector<fs::path>& requested, std::stop_token cancel, std::uint64_t contentLimit,
                          const std::vector<SeenFile>& seen) {
    return detail::planDeletion(requested, std::move(cancel), contentLimit, seen, nullptr);
}
// One pass over what was asked for, and one over what is left of it. Each looks at `cancel` for every item.
DeletionPlan detail::planDeletion(const std::vector<fs::path>& requested, std::stop_token cancel, std::uint64_t contentLimit,
                                  const std::vector<SeenFile>& seen, const PlanProbe* generated) {
    DeletionPlan plan;
    const auto step = [&] { if (generated && generated->step) generated->step(); };
    const auto cancelled = [&] { plan = DeletionPlan{}; plan.cancelled = true; return plan; };
    struct Candidate { MutationTarget target; Key key; };
    std::vector<Candidate> accepted;
    Keys folders; // those that take along what is in them
    const auto reject = [&](const fs::path& path, PlanRejection reason, std::string message) {
        plan.rejected.push_back({path, reason, std::move(message)});
    };
    for (std::size_t i = 0; i < requested.size(); ++i) {
        if (cancel.stop_requested()) return cancelled();
        step();
        const fs::path& raw = requested[i];
        if (deviceNamespace(raw)) { reject(raw, PlanRejection::Special, "device paths are not supported"); continue; }
        if (raw.empty() || !raw.is_absolute()) { reject(raw, PlanRejection::Inaccessible, "not an absolute path"); continue; }
        const fs::path path = normal(raw);
        if (lexicalRoot(path)) { reject(path, PlanRejection::Root, "filesystem roots cannot be moved to the trash"); continue; }
        if (detail::ambiguousName(path)) { reject(path, PlanRejection::UnsupportedPath, "a name in its path ends in a dot or a space"); continue; }
        if (detail::tooLongForCommands(path)) { reject(path, PlanRejection::UnsupportedPath, detail::kPathTooLong); continue; }
        // Never through a link: every ancestor must be the real folder it names.
        if (!generated && !detail::safePath(path.parent_path(), cancel)) {
            if (cancel.stop_requested()) return cancelled();
            std::error_code parentError;
            if (!fs::exists(fs::symlink_status(path.parent_path(), parentError))) reject(path, PlanRejection::Missing, "its folder no longer exists");
            else reject(path, PlanRejection::Inaccessible, "it is reached through a link or an unreadable folder");
            continue;
        }
        std::error_code error;
        std::optional<Probe> found;
        if (!generated) found = probe(path, error, true);
        else if (auto item = generated->item(path)) found.emplace().target = std::move(*item);
        if (!found) {
            if (error) reject(path, PlanRejection::Inaccessible, error.message());
            else reject(path, PlanRejection::Missing, "it no longer exists");
            continue;
        }
        if (found->special) { reject(path, PlanRejection::Special, "special files cannot be moved to the trash"); continue; }
        if (found->root) { reject(path, PlanRejection::Root, "filesystem roots cannot be moved to the trash"); continue; }
        if (found->readOnlyVolume) { reject(path, PlanRejection::ReadOnlyVolume, "the drive is read-only"); continue; }
        switch (i < seen.size() ? detail::matchSeen(seen[i], found->target) : detail::SeenMatch::Same) {
        case detail::SeenMatch::Other:
            reject(path, PlanRejection::AnotherFile, found->target.kind == TargetKind::Folder ? detail::kAnotherFolder : "it is another file than the one that was shown");
            continue;
        case detail::SeenMatch::Changed: reject(path, PlanRejection::ChangedSinceSeen, "it changed after it was shown"); continue;
        case detail::SeenMatch::Same: break;
        }
        accepted.push_back({found->target, fold(path)});
        if (found->target.kind == TargetKind::Folder && !found->target.link) folders.insert(accepted.back().key);
    }
    // Duplicates: the same item again (same spelling or same identity, where the volume has one), or an item inside a folder that was
    // asked for too. Each item is looked up, never compared with all the others. A folder that is a duplicate itself counts as well,
    // because what is in it goes with the one that it repeats.
    const auto inAFolder = [&](const Key& key) {
        if (folders.empty()) return false;
        for (auto end = key.find(fs::path::preferred_separator, 1); end != Key::npos; end = key.find(fs::path::preferred_separator, end + 1)) {
            step();
            if (folders.contains(KeyView(key).substr(0, end))) return true;
        }
        return false;
    };
    Keys names;
    std::unordered_set<FileIdentity, IdentityHash> identities;
    std::vector<bool> drop(accepted.size());
    for (std::size_t i = 0; i < accepted.size(); ++i) {
        if (cancel.stop_requested()) return cancelled();
        step();
        const auto& [target, key] = accepted[i];
        const char* why = names.contains(key) ? detail::kListedTwice : inAFolder(key) ? "it is already included"
            : target.identity.file == 0 || !identities.contains(target.identity) ? nullptr
            : target.kind == TargetKind::Folder ? detail::kListedTwice : detail::kAnotherName; // a folder has one name, which can be written in several ways
        drop[i] = why != nullptr;
        if (why) { reject(target.path, PlanRejection::Duplicate, why); continue; }
        names.insert(key); // only of what stays: another name of a file in a folder that goes is asked for on its own
        identities.insert(target.identity);
    }
    for (std::size_t i = 0; i < accepted.size(); ++i) {
        if (cancel.stop_requested()) return cancelled();
        if (drop[i]) continue;
        step();
        auto target = accepted[i].target;
        fs::path tooLong;
        const Look found = generated ? Look::Fine : lookAt(target, contentLimit, cancel, tooLong);
        if (found == Look::Cancelled) return cancelled();
        if (found == Look::Fine) { plan.targets.push_back(std::move(target)); continue; }
        const auto inside = tooLong.u8string(); // the message then, for the confirmation to name it
        reject(target.path, PlanRejection::UnsupportedPath, found == Look::TooLongInside ? std::string(inside.begin(), inside.end())
            : found == Look::TooLong ? detail::kPathTooLong : detail::kNotChecked);
    }
    if (cancel.stop_requested()) return cancelled();
    return plan;
}

std::vector<DeleteResult> executeDeletion(const DeletionPlan& plan, TrashBackend& backend, std::stop_token cancel,
                                          const std::function<void(std::size_t, std::size_t)>& progress) {
    std::vector<DeleteResult> results;
    results.reserve(plan.targets.size());
    const std::size_t total = plan.targets.size();
    for (const auto& planned : plan.targets) {
        if (cancel.stop_requested() || plan.cancelled) { results.push_back(result(planned.path, DeleteOutcome::Cancelled)); continue; }
        // Revalidate immediately before the mutation: the folder chain, then the item's own identity and metadata.
        std::error_code error;
        std::optional<MutationTarget> now;
        fs::path inside;
        if (detail::ambiguousName(planned.path)) {
            results.push_back(result(planned.path, DeleteOutcome::Failed, "a name in its path ends in a dot or a space"));
        } else if (detail::tooLongForCommands(planned.path)) {
            results.push_back(result(planned.path, DeleteOutcome::Failed, detail::kPathTooLong));
        } else if (!detail::safePath(planned.path.parent_path())) {
            std::error_code parentError;
            if (!fs::exists(fs::symlink_status(planned.path.parent_path(), parentError)))
                results.push_back(result(planned.path, DeleteOutcome::Missing, "its folder no longer exists"));
            else results.push_back(result(planned.path, DeleteOutcome::Changed, "its folder is now reached through a link"));
        } else if (!(now = snapshotTarget(planned.path, error))) {
            results.push_back(error ? result(planned.path, DeleteOutcome::Failed, error.message())
                                    : result(planned.path, DeleteOutcome::Missing, "it no longer exists"));
        } else if (!detail::stillTheSame(planned, *now)) {
            const bool modified = detail::provenSame(now->identity, planned.identity) && now->kind == planned.kind && now->link == planned.link;
            results.push_back(result(planned.path, DeleteOutcome::Changed, modified ? "it was modified" : "it was replaced by a different item"));
        } else if (const Look found = lookAgain(planned, cancel, inside); found != Look::Fine) {
            const auto name = inside.u8string();
            results.push_back(found == Look::Cancelled ? result(planned.path, DeleteOutcome::Cancelled)
                : found == Look::OnlineInside ? result(planned.path, DeleteOutcome::Failed, detail::kOnlineInside + std::string(name.begin(), name.end()))
                : result(planned.path, DeleteOutcome::Failed, found == Look::TooLong ? detail::kPathTooLong
                    : found == Look::TooLongInside ? "the path of something in it is too long" : detail::kNotChecked));
        } else {
            try {
                auto moved = backend.moveToTrash(planned);
                moved.path = planned.path;
                results.push_back(std::move(moved));
            } catch (const std::exception& failure) {
                results.push_back(result(planned.path, DeleteOutcome::Failed, failure.what()));
            } catch (...) {
                results.push_back(result(planned.path, DeleteOutcome::Failed, "unexpected error"));
            }
        }
        if (progress) progress(results.size(), total);
    }
    return results;
}
}
