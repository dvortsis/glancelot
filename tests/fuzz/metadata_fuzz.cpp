// SAFETY-01: libFuzzer target for the metadata header parser (EXIF/TIFF IFDs, JPEG segments,
// PNG and WebP chunks, XMP, IPTC). Built only with -DGLANCELOT_FUZZ=ON and clang, never part of
// the normal build or ctest; see cmake/SafetyTests.cmake. Run, for example:
//   metadata_fuzz -max_len=65536 -max_total_time=600 corpus/
#include "glancelot/metadata_model.hpp"
#include "metadata_payload.hpp"
#include <QBuffer>
#include <QByteArray>
#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    // A deep copy keeps the buffer exactly `size` bytes long, so ASan sees any read past it.
    const QByteArray bytes(reinterpret_cast<const char*>(data), static_cast<qsizetype>(size));
    glancelot::MetadataRecord record;
    glancelot::detail::parseMetadataHeader(bytes, record);
    // Touch the results so the parse cannot be optimised away.
    volatile qsizetype sink = record.items.size() + record.cameraMake.size() + record.iptcTitle.size() + record.rawTags.size();
    (void)sink;
    // META-01-FULL: the same bytes as a file that is longer than one read.
    QByteArray copy(bytes);
    QBuffer file(&copy);
    file.open(QIODevice::ReadOnly);
    glancelot::MetadataRecord later;
    glancelot::detail::FileRest rest;
    const QByteArray head = glancelot::detail::readMetadataBytes(file, 64, rest, later.leftOut);
    glancelot::detail::parseMetadataHeader(head, later, rest);
    sink = later.items.size();
    return 0;
}
