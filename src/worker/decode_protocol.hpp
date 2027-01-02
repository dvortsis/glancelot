#pragma once
// What the viewer and the decoder process must agree on. Both sides include this file; nothing else does.
#include "../../include/glancelot/contracts.hpp"
#include <QtGlobal>

namespace glancelot::detail {

// The version of the photo protocol (probe, reply, decoded, revision, error). Every message of the worker carries it as
// "protocol", errors too, so a viewer paired with a worker of another version can say so. Workers up to December 2026 sent
// none. Raise it with every change to the arguments, to a message or to the reply. The thumbnail server is separate.
inline constexpr int kDecodeProtocolVersion = 8;

// What the worker answers, for a photo and for a thumbnail, about a file whose content is only online: reading it would download
// it. `--fetch path` reads such a file to its end and keeps nothing of it: "fetching" with "bytes" of "total" now and then, and
// "fetched", or "error" with a "reason" (fetchReasonText in the viewer). If the file still has its mark then, "fetched" has its
// version as "kept" (fs_watch::contentVersion). With `--opened version` before the other arguments, or as "opened" in a request for a
// thumbnail, that version of the file is read like any other.
inline constexpr char kOnlineOnly[] = "The content of this file is only online.";

// A decoder that is started ahead of time gets this argument alone. It takes one line, {"arguments": [...]}, with the arguments of a
// scaled decode (`--opened version` can come before them here too), and goes on as if it had been started with them.
inline constexpr char kAheadArgument[] = "--ahead";

// The limits that both sides check for themselves: a picture, as RGBA pixels, and the text that one side has to keep.
inline constexpr int kMaxPictureSide = 32768;
inline constexpr qint64 kMaxPictureBytes = 256LL * 1024 * 1024;
inline constexpr qsizetype kMaxControlBytes = 65536;
// What a codec may keep of a file beside the pictures: the coefficients of a whole JPEG file (jpegHeld in main.cpp).
inline constexpr qint64 kMaxHeldBytes = 5 * kMaxPictureBytes;

// "color" in the worker's "decoded" message for a photo in CMYK that has no usable profile. The viewer tells the person then; the
// other texts say what is usual.
inline constexpr char kPlainInk[] = "CMYK without a colour profile; colours may differ";

// The same for a JPEG file without a profile whose EXIF data names Adobe RGB (1998). The information panel says it.
inline constexpr char kAdobeRgbByExif[] = "Adobe RGB by the EXIF data, converted to sRGB";

// The ends of two errors that the viewer has a sentence of its own for.
inline constexpr char kEndsEarly[] = "the file ends before the picture does.";
inline constexpr char kNoValidSize[] = "it has no valid size.";

// The long edges a Fit decode may ask for: the powers of two from kFitBucketMinEdge to kFitBucketMaxEdge.
constexpr bool isFitBucket(int edge) {
    return edge >= kFitBucketMinEdge && edge <= kFitBucketMaxEdge && (edge & (edge - 1)) == 0;
}

} // namespace glancelot::detail
