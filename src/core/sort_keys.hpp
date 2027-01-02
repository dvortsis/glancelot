#pragma once
// META-ROLES: how core and the grid's own listing reach the installed SortKeyReader, and how they compare its keys.
#include "glancelot/navigation.hpp"

namespace glancelot::detail {
inline bool needsSortKeys(SortKey key) { return key == SortKey::Captured || key == SortKey::Dimensions; }
// Worker-thread only. Fills the extended keys of `meta`, which already holds each file's size and modified time. False:
// partial. Without a reader nothing is known, and nothing is partial.
bool readSortKeys(const std::vector<std::filesystem::path>& files, std::vector<FileMeta>& meta, std::stop_token cancel);
// Whether a goes before b by a key that needsSortKeys(), or nothing for a tie, which the natural name breaks in both
// directions. Missing is last in both.
inline std::optional<bool> sortKeyBefore(const SortSpec& sort, const FileMeta& a, const FileMeta& b) {
    const auto decide = [&](auto x, auto y) -> std::optional<bool> {
        if (x == y) return std::nullopt;
        return sort.descending ? y < x : x < y;
    };
    if (sort.key == SortKey::Captured) {
        if (a.capturedKnown != b.capturedKnown) return a.capturedKnown;
        return a.capturedKnown ? decide(a.captured, b.captured) : std::nullopt;
    }
    if (a.dimensionsKnown != b.dimensionsKnown) return a.dimensionsKnown;
    if (!a.dimensionsKnown) return std::nullopt;
    const auto byArea = decide(std::uint64_t(a.pixelWidth) * a.pixelHeight, std::uint64_t(b.pixelWidth) * b.pixelHeight);
    return byArea ? byArea : decide(a.pixelWidth, b.pixelWidth);
}
}
