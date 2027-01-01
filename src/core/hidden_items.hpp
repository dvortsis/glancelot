#pragma once
// A7A: which names a listing leaves out. Private to the app and the core; pure text, no question to the drive.
#include <filesystem>
#include <string_view>

namespace glancelot::detail {
using NameView = std::basic_string_view<std::filesystem::path::value_type>;
// The last part of a path, without a copy of it.
inline NameView nameOf(const std::filesystem::path& path) {
    const NameView text(path.native());
#ifdef _WIN32
    const auto cut = text.find_last_of(L"\\/");
#else
    const auto cut = text.rfind('/');
#endif
    return cut == NameView::npos ? text : text.substr(cut + 1);
}
inline bool isDotName(NameView name) { return !name.empty() && name.front() == '.'; }
// The names of Glancelot's own working files: ".~gl<8 hex>.tmp" (a copy being written), ".~gb<8 hex>.tmp" (an original that is
// held) and ".tmp_rename_<hex>" (in the middle of a change of capitals). No view lists them, whatever the hidden-items switch
// says: only the journal may act on them. The same pattern as ownName() in operation_journal_reconcile.cpp, so a file of the
// user's that merely looks alike is listed; hidden_items_ui compares the two.
inline bool isOwnWorkingName(NameView name) {
    const auto startsWith = [&](std::string_view start) {
        if (name.size() < start.size()) return false;
        for (std::size_t i = 0; i < start.size(); ++i) if (name[i] != std::filesystem::path::value_type(start[i])) return false;
        name.remove_prefix(start.size());
        return true;
    };
    const auto hex = [](NameView text) {
        for (const auto c : text) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        return !text.empty();
    };
    if (!isDotName(name)) return false;
    if (startsWith(".tmp_rename_")) return hex(name);
    if (!startsWith(".~gl") && !startsWith(".~gb")) return false;
    if (name.size() != 12 || !hex(name.substr(0, 8))) return false;
    name.remove_prefix(8);
    return startsWith(".tmp") && name.empty();
}
}
