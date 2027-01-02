#pragma once
// Private core helper (not a public contract): the one link/reparse-point policy shared by traversal
// (navigation.cpp) and the mixed directory listing (directory_listing.cpp).
#include "system_path.hpp"
#include <cstdint>
#include <filesystem>
#include <stop_token>
#include <system_error>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace glancelot::detail {
// Whether the tag of a marked file or folder (a Windows reparse point) says that it is only a name for something elsewhere, as a
// symbolic link, a junction or a mounted folder is. What a cloud service keeps is marked too, but holds its contents itself.
// Most such tags have a bit for it. Three don't: a folder of a DFS namespace, which is a share of another server, has DFS or DFSR, and
// NFS marks the links (also pipes and devices, which hold nothing) that its clients make. So none of them is ever entered.
constexpr bool tagOfServer(std::uint32_t tag) { return tag == 0x8000000Au || tag == 0x80000012u || tag == 0x80000014u; } // those three
constexpr bool tagLeadsElsewhere(std::uint32_t tag) { return (tag & 0x20000000u) != 0 || tagOfServer(tag); }
// What a folder turns out to be. Unknown: it couldn't be looked up.
enum class Leads { Nowhere, Elsewhere, ToServer, Unknown };
#ifdef _WIN32
static_assert(tagLeadsElsewhere(IO_REPARSE_TAG_DFS) && tagLeadsElsewhere(IO_REPARSE_TAG_DFSR) && tagLeadsElsewhere(IO_REPARSE_TAG_NFS));
static_assert(tagLeadsElsewhere(IO_REPARSE_TAG_SYMLINK) && tagLeadsElsewhere(IO_REPARSE_TAG_MOUNT_POINT) && !tagLeadsElsewhere(IO_REPARSE_TAG_CLOUD));
inline bool leadsElsewhere(const WIN32_FIND_DATAW& entry) {
    return (entry.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && tagLeadsElsewhere(entry.dwReserved0);
}
inline Leads whereItLeads(const std::filesystem::path& path) {
    WIN32_FIND_DATAW data{};
    const HANDLE find = FindFirstFileExW(systemPath(path).c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, 0);
    if (find == INVALID_HANDLE_VALUE) return Leads::Unknown;
    FindClose(find);
    return !leadsElsewhere(data) ? Leads::Nowhere : tagOfServer(data.dwReserved0) ? Leads::ToServer : Leads::Elsewhere;
}
// False too when it can't be read.
inline bool leadsElsewhere(const std::filesystem::path& path) {
    const Leads leads = whereItLeads(path);
    return leads == Leads::Elsewhere || leads == Leads::ToServer;
}
// The content isn't on this computer, as sync programs and archives mark it: reading the file, or opening it, may fetch it.
inline bool contentIsRemote(DWORD attributes) {
    return (attributes & (FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS)) != 0;
}
#endif
// True for symlinks and, on Windows, every reparse point (junctions, volume mounts, cloud placeholders).
// An unreadable entry is treated as a link, so automatic traversal never follows what it cannot classify.
// `remote`, when given, is set if the content isn't on this computer (Windows), and `hidden` if it has the hidden attribute there.
inline bool isLink(const std::filesystem::path& p, [[maybe_unused]] bool* remote = nullptr, [[maybe_unused]] bool* hidden = nullptr) {
    std::error_code ec;
    std::filesystem::path made;
    const auto& exact = systemPath(p, made);
    const auto status = std::filesystem::symlink_status(exact, ec);
    if (ec || std::filesystem::is_symlink(status)) return true;
#ifdef _WIN32
    const auto attributes = GetFileAttributesW(exact.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return true;
    if (remote) *remote = contentIsRemote(attributes);
    if (hidden) *hidden = (attributes & FILE_ATTRIBUTE_HIDDEN) != 0;
#endif
    return false;
}
// No component of `p` (after the root/share) is a link.
inline bool safePath(const std::filesystem::path& p, std::stop_token cancel = {}) {
    std::filesystem::path prefix;
    for (const auto& part : p) {
        if (cancel.stop_requested()) return false;
        prefix /= part;
        // A UNC server root (\\server\) is not a listable share. Validate from the
        // complete share component onward, rather than rejecting all UNC paths here.
        if (prefix == p.root_name() || (p.has_root_name() && prefix == p.root_path())) continue;
        if (isLink(prefix)) return false;
    }
    return true;
}
}
