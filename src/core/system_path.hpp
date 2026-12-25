#pragma once
// Private helper (not a public contract): how a path is given to a Windows file call. Windows drops a dot or a space at the end
// of a name in an ordinary path, so "trip." and "trip" become one folder, and it doesn't find an ordinary path of 260 characters or
// more. The \\?\ form keeps the names apart and has no such limit. Use systemPath() only in the call itself: its result is never
// kept, shown, compared, or given to Qt (which strips the prefix again) or to the shell (which refuses it).
#include <filesystem>
#include <string>
#include <string_view>

namespace glancelot::detail {
inline constexpr bool isSeparator(wchar_t c) { return c == L'\\' || c == L'/'; }
inline constexpr bool isDrive(std::wstring_view p) {
    return p.size() >= 3 && ((p[0] >= L'A' && p[0] <= L'Z') || (p[0] >= L'a' && p[0] <= L'z')) && p[1] == L':' && isSeparator(p[2]);
}
// \\?\ and \\.\ paths, which Windows takes as they are.
inline constexpr bool isVerbatim(std::wstring_view p) {
    return p.size() >= 4 && isSeparator(p[0]) && isSeparator(p[1]) && (p[2] == L'?' || p[2] == L'.') && isSeparator(p[3]);
}
// A part of the path ends in a dot or a space ("." and ".." aside).
inline constexpr bool hasAmbiguousPart(std::wstring_view p) {
    for (std::size_t from = 0; from < p.size();) {
        std::size_t to = from;
        while (to < p.size() && !isSeparator(p[to])) ++to;
        const auto part = p.substr(from, to - from);
        if (!part.empty() && part != L"." && part != L".." && (part.back() == L'.' || part.back() == L' ')) return true;
        from = to + 1;
    }
    return false;
}
// Where the \\?\ form begins. Ordinary calls stop at 260 characters and making a folder stops at 248; a pattern may still be added.
inline constexpr std::size_t kLongPath = 240;
// Whether an ordinary call may not find `p`, or may find another item.
inline constexpr bool needsVerbatim(std::wstring_view p) { return !isVerbatim(p) && (p.size() >= kLongPath || hasAmbiguousPart(p)); }
// The \\?\ form of an absolute path that needs it. Every other path comes back unchanged. Windows takes the form literally, so
// "." and ".." and forward slashes are resolved here. Pure text, so network paths can be tested without a network.
inline std::wstring verbatimForm(const std::wstring& p) {
    const bool share = p.size() > 2 && isSeparator(p[0]) && isSeparator(p[1]) && !isSeparator(p[2]);
    if (!needsVerbatim(p) || !(isDrive(p) || share)) return p;
    std::wstring out = share ? L"\\\\?\\UNC" : L"\\\\?";
    const std::size_t rootParts = share ? 2 : 1;         // ".." stops at the drive, or at the share
    std::size_t parts = 0;
    for (std::size_t from = share ? 2 : 0; from < p.size();) {
        std::size_t to = from;
        while (to < p.size() && !isSeparator(p[to])) ++to;
        const auto part = std::wstring_view(p).substr(from, to - from);
        if (part == L"..") {
            if (parts > rootParts) { out.erase(out.rfind(L'\\')); --parts; }
        } else if (!part.empty() && part != L".") {
            (out += L'\\') += part;
            ++parts;
        }
        from = to + 1;
    }
    if (parts <= rootParts || isSeparator(p.back())) out += L'\\';
    return out;
}

#ifdef _WIN32
inline std::filesystem::path systemPath(const std::filesystem::path& path) { return verbatimForm(path.native()); }
inline bool needsOtherForm(const std::filesystem::path& path) { return needsVerbatim(path.native()); }
// Whether an ordinary call, Qt or the shell may reach another file than the one `path` names.
inline bool ambiguousName(const std::filesystem::path& path) { return hasAmbiguousPart(path.native()); }
// The same without a copy of an ordinary path: `path` itself, or the other form in `made`.
inline const std::filesystem::path& systemPath(const std::filesystem::path& path, std::filesystem::path& made) {
    return needsOtherForm(path) ? made = systemPath(path) : path;
}
// needsOtherForm() for an entry of a folder whose own path was looked at already: only the entry's name and the length are new.
inline bool entryNeedsOtherForm(const std::filesystem::path& path) {
    const auto& text = path.native();
    return !text.empty() && (text.back() == L'.' || text.back() == L' ' || (text.size() >= kLongPath && !isVerbatim(text)));
}
// For the commands that change files, which don't take very long paths: such a path stays as it is, and isn't found.
inline std::filesystem::path commandPath(const std::filesystem::path& path) { return ambiguousName(path) ? systemPath(path) : path; }
// From this length on the commands that change files refuse a path. Ordinary calls and the shell do not handle it reliably.
inline bool tooLongForCommands(const std::filesystem::path& path) { return path.native().size() >= 260; }
#else
inline const std::filesystem::path& systemPath(const std::filesystem::path& path) { return path; }
inline const std::filesystem::path& systemPath(const std::filesystem::path& path, std::filesystem::path&) { return path; }
inline bool ambiguousName(const std::filesystem::path&) { return false; }
inline bool needsOtherForm(const std::filesystem::path&) { return false; }
inline bool entryNeedsOtherForm(const std::filesystem::path&) { return false; }
inline const std::filesystem::path& commandPath(const std::filesystem::path& path) { return path; }
inline bool tooLongForCommands(const std::filesystem::path&) { return false; }
#endif
}
