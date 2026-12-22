// SAFETY-01: libFuzzer target for the metadata header parser (EXIF/TIFF IFDs, JPEG segments,
// PNG and WebP chunks, XMP, IPTC). Built only with -DGLANCELOT_FUZZ=ON and clang, never part of
// the normal build or ctest; see cmake/SafetyTests.cmake. Run, for example:
//   metadata_fuzz -max_len=65536 -max_total_time=600 corpus/
#include "glancelot/metadata_model.hpp"
#include "metadata_payload.hpp"
#include <QByteArray>
#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    // A deep copy keeps the buffer exactly `size` bytes long, so ASan sees any read past it.
    const QByteArray bytes(reinterpret_cast<const char*>(data), static_cast<qsizetype>(size));
    glancelot::MetadataRecord record;
    glancelot::detail::parseMetadataHeader(bytes, record);
    // Touch the results so the parse cannot be optimised away.
    volatile qsizetype sink = record.items.size() + record.cameraMake.size() + record.iptcTitle.size();
    (void)sink;
    return 0;
}
