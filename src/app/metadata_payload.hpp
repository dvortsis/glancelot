#pragma once
#include "glancelot/metadata_model.hpp"
#include "picture_facts.hpp"
#include <QByteArray>
#include <QSize>

namespace glancelot::detail {

// Reads the metadata blocks (EXIF/TIFF IFDs, XMP, IPTC, PNG text, WebP chunks) found in a
// file's leading bytes into record. readMetadata calls it after its bounded read;
// tests and the fuzz target call it directly. Safe for any input bytes: every offset and
// length taken from the data is checked in 64-bit arithmetic before it is used (SAFETY-01).
//
// Work per file is capped too (SAFETY-02), well above ordinary files: the parser reads the main, Exif
// and GPS directories and a short page chain. At a cap it keeps what it has read and stops.
inline constexpr int kMaxTiffDirectories = 256;
inline constexpr int kMaxTiffEntries = 16384;
inline constexpr int kMaxMetadataItems = 4096; // rows, and entries read from XMP lists
// XMP is counted before it is parsed, and a packet that passes a limit is skipped whole. Camera Raw writes some
// hundred attributes on one element. The per-file limits count all packets of a file together.
inline constexpr int kMaxXmpElementAttributes = 1024;
inline constexpr int kMaxXmpAttributes = 16384;
inline constexpr int kMaxXmpElementNamespaces = 128;
inline constexpr int kMaxXmpNamespaces = 1024;
inline constexpr int kMaxXmpNamespaceLookups = 1 << 22; // names, each times the declarations before it
void parseMetadataHeader(const QByteArray& headerBytes, MetadataRecord& record);
// The stored size of the photo in a TIFF-based RAW file, from its leading bytes; invalid if they don't give it.
QSize rawPhotoSize(const QByteArray& header);

// All that the information panel shows about a file: what the decoder process said about it, and the metadata in up to
// maxReadBytes of the file, which are read here. MetadataParser::parse is the same without the decoder's part, so the
// format is missing then, and the size of any photo but a RAW file.
MetadataRecord readMetadata(const QString& filePath, const PictureFacts& facts, quint64 generation = 0, qint64 maxReadBytes = 256 * 1024);

} // namespace glancelot::detail
