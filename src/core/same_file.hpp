#pragma once
// Private to src and tests, header only. The one rule for "is the file with this name still the one the person saw".
//
// What the system says about a file, and what it is worth:
//  * Volume and number (NTFS and ReFS: file index, elsewhere: inode). NTFS never gives a number out again. Linux does, at once.
//    FAT and exFAT have none: there it is the place of the entry in its folder, and such a volume reports no change time. Some
//    drives make the numbers up and change them while nothing happens to the file (FUSE, FAT under Linux, network shares).
//  * Creation time. On Windows a file that takes a name given up in the last 15 seconds gets the creation time of the file that had
//    the name, also when it is renamed to it. So it never proves anything there without the number. Elsewhere it belongs to the file.
//  * Change time. Every write and every rename moves it. 0: the volume has none.
//  * Size and modified time. Two photos of a burst can share both.
//
// So: the number decides where it is worth something, and an edited photo is then still the same photo. Where it is worth nothing,
// size and modified time decide, and edited can't be told from replaced. Without anything to compare, the command goes on as before.
#include "glancelot/file_operations.hpp"
#include "system_path.hpp"
#include <atomic>
#include <filesystem>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <sys/vfs.h>
#endif

namespace glancelot::detail {
enum class Numbers { Lasting, Unsure }; // Unsure: a file can have another number the next time
// Test-only: what a volume's numbers are worth, by path.
using NumbersHook = Numbers (*)(const std::filesystem::path& path);
inline std::atomic<NumbersHook> numbersForTesting{nullptr};
// Asks the system about the volume of `path`. Worker only. Needed only for a file whose number isn't the one that was seen.
inline Numbers numbersOf(const std::filesystem::path& path) {
    if (const auto hook = numbersForTesting.load()) return hook(path);
#ifdef _WIN32
    const HANDLE handle = CreateFileW(systemPath(path).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return Numbers::Unsure;
    DWORD flags = 0;
    const bool told = GetVolumeInformationByHandleW(handle, nullptr, 0, nullptr, nullptr, &flags, nullptr, 0) != 0;
    CloseHandle(handle);
    return told && (flags & FILE_SUPPORTS_OPEN_BY_FILE_ID) ? Numbers::Lasting : Numbers::Unsure;
#elif defined(__linux__)
    struct statfs volume{};
    if (::statfs(path.parent_path().c_str(), &volume) != 0) return Numbers::Unsure;
    switch (std::uint32_t(volume.f_type)) {
    case 0x4D44:     // FAT
    case 0x2011BAB0: // exFAT
    case 0x65735546: // FUSE
    case 0x517B: case 0xFF534D42: case 0xFE534D42: // SMB
    case 0x01021997: // 9p
        return Numbers::Unsure;
    default: return Numbers::Lasting;
    }
#else
    return Numbers::Lasting;
#endif
}

inline constexpr bool kBornTravels =
#ifdef _WIN32
    true;  // the creation time goes to the next file with the name
#else
    false;
#endif

// What a snapshot says, in the form that is compared.
inline SeenFile seenOf(const MutationTarget& target) {
    return {target.identity, target.born, target.changed, target.modified, target.bytes, target.kind == TargetKind::Folder, target.link, true};
}
enum class SeenMatch {
    Same,    // the file that was seen, edited or not; or nothing to tell by
    Other,   // proven to be another file
    Changed, // size or modified time differ where only they can tell: edited, or another file
};
inline bool sameContents(const SeenFile& a, const SeenFile& b) { return a.modified == b.modified && (a.link || a.bytes == b.bytes); }
// `numbers` is asked only when it matters, and returns Numbers. `bornTravels` is for tests of the other system's rule.
template <class Ask> SeenMatch matchSeen(const SeenFile& then, const SeenFile& now, Ask&& numbers, bool bornTravels = kBornTravels) {
    if (!then.known || !now.known) return SeenMatch::Same;
    if (then.link != now.link || (!then.link && then.folder != now.folder)) return SeenMatch::Other;
    const bool contents = sameContents(then, now), timed = then.changed != 0 && now.changed != 0;
    if (timed && then.identity.file != 0 && now.identity.file != 0) {
        // A drive that was plugged in again can have another volume number under Linux. Nothing has happened to the file then.
        const bool moved = then.identity.file == now.identity.file && then.born == now.born && then.changed == now.changed && contents;
        if (then.identity != now.identity) {
            if (!moved && numbers() == Numbers::Lasting) return SeenMatch::Other;
        } else if (then.born != 0 && now.born != 0) {
            if (then.born == now.born) return SeenMatch::Same;
            // Elsewhere than on Windows the number was given to a new file. A share can make the creation time up, though.
            if (!bornTravels && numbers() == Numbers::Lasting) return SeenMatch::Other;
        }
    } else if (!timed && then.born != 0 && now.born != 0 && then.born != now.born) {
        return SeenMatch::Other; // FAT: nothing but a new file has another creation time
    }
    if (then.folder && !then.link) return SeenMatch::Same; // its times follow what is in it, so they say nothing
    return contents ? SeenMatch::Same : SeenMatch::Changed;
}
inline SeenMatch matchSeen(const SeenFile& then, const MutationTarget& now) {
    return matchSeen(then, seenOf(now), [&] { return numbersOf(now.path); });
}
}
