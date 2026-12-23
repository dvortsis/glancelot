#pragma once
// What the viewer and the decoder process must agree on. Both sides include this file; nothing else does.
#include "../../include/glancelot/contracts.hpp"

namespace glancelot::detail {

// The version of the photo protocol (probe, reply, decoded, revision, error). Every message of the worker carries it as
// "protocol", errors too, so a viewer paired with a worker of another version can say so. Workers up to December 2026 sent
// none. Raise it with every change to the arguments, to a message or to the reply. The thumbnail server is separate.
inline constexpr int kDecodeProtocolVersion = 1;

// The long edges a Fit decode may ask for: the powers of two from kFitBucketMinEdge to kFitBucketMaxEdge.
constexpr bool isFitBucket(int edge) {
    return edge >= kFitBucketMinEdge && edge <= kFitBucketMaxEdge && (edge & (edge - 1)) == 0;
}

} // namespace glancelot::detail
