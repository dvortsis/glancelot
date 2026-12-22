#pragma once
// The image formats Glancelot reads, for the decoder process and the viewer's own readers (metadata, animation frames).
#include "glancelot/raw_preview.hpp"
#include <QByteArray>
#include <QImageReader>
#include <QString>
#include <algorithm>
#include <iterator>

namespace glancelot::detail {

inline constexpr const char* kImageFormats[] = {"jpeg", "jpg", "png", "gif", "webp", "tiff", "tif", "bmp", "tga", "wbmp", "ico"};

inline bool isListedFormat(const QByteArray& format) {
    const QByteArray name = format.toLower();
    return std::any_of(std::begin(kImageFormats), std::end(kImageFormats), [&](const char* listed) { return name == listed; });
}

// Picks the reader's format from the content, not the name. False: not a listed format, so read nothing else from it.
inline bool selectListedFormat(QImageReader& reader) {
    reader.setDecideFormatFromContent(true);
    return isListedFormat(reader.format());
}

// Camera RAW files are known by name. They are shown through their embedded preview and never opened with QImageReader.
inline bool isRawFile(const QString& path) { return RawPreviewExtractor::isRawExtension(path); }

} // namespace glancelot::detail
