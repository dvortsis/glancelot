#pragma once
// The one list of file types Glancelot opens (src/core/navigation.cpp). The allowlist for folders, the Open dialog's
// filter and the sentences that name the formats all come from it. Three lists stay separate, and a test compares each:
// - rawExts in src/app/raw_preview.cpp: everyListedExtensionHasAFixture in tests/format_fixture_tests.cpp
// - kPhotoTypes in src/app/diagnostics.cpp: everyFormatIsRecognised in tests/diagnostics_tests.cpp
// - kExtensions in src/app/xmp_engine.cpp: everyPhotoFormatOwnsItsFullName in tests/xmp_engine_tests.cpp
#include "glancelot/navigation.hpp"
#include <span>
#include <string_view>

namespace glancelot::detail {
struct PhotoExtension {
    std::string_view extension; // lower case, with the dot
    std::string_view name;      // what people call the format; empty for a camera RAW file
    ImageFormatCategory category;
};
std::span<const PhotoExtension> photoExtensions(); // the best-known formats first
}
