#pragma once
#include "glancelot/metadata_model.hpp"
#include <QByteArray>

namespace glancelot::detail {

// Reads the metadata blocks (EXIF/TIFF IFDs, XMP, IPTC, PNG text, WebP chunks) found in a
// file's leading bytes into record. MetadataParser::parse calls it after its bounded read;
// tests and the fuzz target call it directly. Safe for any input bytes: every offset and
// length taken from the data is checked in 64-bit arithmetic before it is used (SAFETY-01).
void parseMetadataHeader(const QByteArray& headerBytes, MetadataRecord& record);

} // namespace glancelot::detail
