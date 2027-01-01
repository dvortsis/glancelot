#pragma once
#include "glancelot/metadata_model.hpp"
#include "picture_facts.hpp"
#include <QByteArray>
#include <QIODevice>
#include <QSize>
#include <atomic>
#include <stop_token>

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
// META-01-FULL: tags of one block (EXIF, IPTC, XMP, PNG text) in the list of raw tags. The others are only counted.
inline constexpr int kMaxRawTags = 512;
// One budget for all blocks of a file, whatever its directories say: the bytes of each block, and of each value in it, every time it is
// read. The largest sound file has about three quarters of it. The entries of IPTC, Photoshop and PNG text count with kMaxTiffEntries.
inline constexpr qint64 kMaxMetadataWork = 1024 * 1024;
inline constexpr int kMaxWebpChunks = 64;
// Headers that are read on the way to what lies behind the picture. Most programs split it into chunks of 8 KiB, so this is 32 MiB.
inline constexpr int kMaxPngChunks = 4096;
inline constexpr qint64 kMetadataReadBytes = 256 * 1024;
// What is known of the file beside its leading bytes.
struct FileRest {
    qint64 fileSize = 0;  // 0: no more than the leading bytes
    QByteArray late;      // another part of it, from lateAt on, which isn't before the end of the leading bytes
    qint64 lateAt = 0;
};
void parseMetadataHeader(const QByteArray& headerBytes, MetadataRecord& record, const FileRest& rest = {}, std::stop_token stop = {});
// The leading bytes of a file, at most `limit`. Three formats can have their details behind the picture, and then there are more reads of
// at most `limit` bytes together: of a WebP or PNG file the result is its details alone, and of a TIFF file the other part is in `rest`.
QByteArray readMetadataBytes(QIODevice& file, qint64 limit, FileRest& rest, bool& leftOut, std::stop_token stop = {});
// The stored size of the photo in a TIFF-based RAW file, from its leading bytes; invalid if they don't give it.
QSize rawPhotoSize(const QByteArray& header);

// All that the information panel shows about a file: what the decoder process said about it, and the metadata in up to
// maxReadBytes of the file, which are read here. MetadataParser::parse is the same without the decoder's part, so the
// format is missing then, and the size of any photo but a RAW file. A stop ends it soon; the record is of no use then.
MetadataRecord readMetadata(const QString& filePath, const PictureFacts& facts, quint64 generation = 0, qint64 maxReadBytes = kMetadataReadBytes,
    std::stop_token stop = {});
inline std::atomic<int> stoppedMetadataReads{}; // for tests: reads that were over before they began

} // namespace glancelot::detail
