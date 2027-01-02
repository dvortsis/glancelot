#pragma once
// Private to src and tests, header only. The one rule for "is the file with this name still the one the person saw".
//
// What the system says about a file, and what it is worth:
//  * Volume and number (NTFS and ReFS: file index, elsewhere: inode). NTFS never gives a number out again. Linux does, at once.
//    FAT and exFAT have none: there it is the place of the entry in its folder, and such a volume reports no change time. Some
//    drives make the numbers up and change them while nothing happens to the file (FUSE, FAT under Linux, network shares).
//  * Creation time. Shares can make it up as well. On Windows a file that takes a name given up in the last 15 seconds gets the
//    creation time of the file that had the name, also when it is renamed to it. So it never proves anything there without the number.
//    Elsewhere it belongs to the file.
//  * Change time. Every write and every rename moves it, except on FAT under Linux, which gives the modified time for it. 0: the volume
//    has none.
//  * Size and modified time. A hint, no proof.
//
// So: the number decides where it is worth something, and an edited photo is then still the same photo. Where it is worth nothing,
// another creation time still means another file on FAT. Else size and modified time decide, and edited can't be told from replaced.
// A folder's listing gives nothing but these two, so they decide for a row that shows no picture. Without anything to compare, the
// command goes on as before.
#include "glancelot/file_operations.hpp"
#include "link_policy.hpp"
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
// Places: made up as well, but the creation time belongs to the file (FAT under Linux). Unsure: a file can have another number the next
// time, and another creation time too.
enum class Numbers { Lasting, Places, Unsure };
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
        return Numbers::Places;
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
// A link whose own time nobody has read (modified 0) has nothing to compare.
inline bool sameContents(const SeenFile& a, const SeenFile& b) { return a.link ? a.modified == 0 || a.modified == b.modified : a.modified == b.modified && a.bytes == b.bytes; }
// The same number and creation time prove the same file only where the numbers last. Elsewhere the contents have to be the same as well.
template <class Lasting> bool numberProves(bool alike, Lasting&& lasting) { return alike || lasting(); }
// `numbers` is asked only when it matters, and returns Numbers. `bornTravels` is for tests of the other system's rule. `onlyMarked`:
// one of the two counts as a link, but it holds its contents itself.
template <class Ask> SeenMatch matchSeen(const SeenFile& then, const SeenFile& now, Ask&& numbers, bool bornTravels = kBornTravels, bool onlyMarked = false) {
    if (!then.known || !now.known) return SeenMatch::Same;
    if (then.link != now.link) { // a sync program marks its files, and the mark can come and go while nothing happens to the file
        if (onlyMarked && then.folder == now.folder && then.identity.file == 0) return then.folder || then.modified == now.modified ? SeenMatch::Same : SeenMatch::Changed;
        return onlyMarked && then.folder == now.folder && then.identity.file != 0 && then.identity == now.identity && then.born != 0
            && then.born == now.born && numbers() == Numbers::Lasting ? SeenMatch::Same : SeenMatch::Other;
    }
    if (!then.link && then.folder != now.folder) return SeenMatch::Other;
    const bool contents = sameContents(then, now), timed = then.changed != 0 && now.changed != 0;
    const bool otherBorn = then.born != 0 && now.born != 0 && then.born != now.born;
    if (timed && then.identity.file != 0 && now.identity.file != 0) {
        // A drive that was plugged in again can have another volume number under Linux. Nothing has happened to the file then.
        const bool moved = then.identity.file == now.identity.file && then.born == now.born && then.changed == now.changed && contents;
        if (then.identity != now.identity) {
            if (!moved) {
                const Numbers worth = numbers();
                if (worth == Numbers::Lasting || (worth == Numbers::Places && otherBorn && !bornTravels)) return SeenMatch::Other;
            }
        } else if (otherBorn) {
            // Elsewhere than on Windows the number was given to a new file. A share can make the creation time up, though.
            if (!bornTravels && numbers() != Numbers::Unsure) return SeenMatch::Other;
        } else if (then.born != 0 && now.born != 0 && numberProves(contents, [&] { return numbers() == Numbers::Lasting; })) {
            return SeenMatch::Same;
        }
    } else if (!timed && otherBorn) {
        return SeenMatch::Other; // FAT: nothing but a new file has another creation time
    }
    if (then.folder && !then.link) return SeenMatch::Same; // its times follow what is in it, so they say nothing
    return contents ? SeenMatch::Same : SeenMatch::Changed;
}
inline SeenMatch matchSeen(const SeenFile& then, const MutationTarget& now) {
#ifdef _WIN32
    const bool onlyMarked = then.link != now.link && !(now.link && leadsElsewhere(now.path));
#else
    constexpr bool onlyMarked = false;
#endif
    return matchSeen(then, seenOf(now), [&] { return numbersOf(now.path); }, kBornTravels, onlyMarked);
}
}
