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
// The list that an export is writing: ".glancelot_export_<number>_<number>.tmp" (src/core/selection_export.cpp). It never shows,
// whatever the hidden-items switch says. Glancelot's other working files (".~gl", ".~gb" and ".tmp_rename_") can be the only copy
// of a file when something went wrong, so they are hidden items like any other.
inline bool isExportInProgress(NameView name) {
    const auto take = [&](std::string_view text) {
        if (name.size() < text.size()) return false;
        for (std::size_t i = 0; i < text.size(); ++i) if (name[i] != std::filesystem::path::value_type(text[i])) return false;
        name.remove_prefix(text.size());
        return true;
    };
    const auto number = [&] {
        std::size_t digits = 0;
        while (digits < name.size() && name[digits] >= '0' && name[digits] <= '9') ++digits;
        name.remove_prefix(digits);
        return digits > 0;
    };
    return take(".glancelot_export_") && number() && take("_") && number() && take(".tmp") && name.empty();
}
}
