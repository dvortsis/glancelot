#pragma once
// When a photo is decoded at the size of the window first and in full after that (docs/contracts/DECODE-TIER.md).
#include "decode_client.hpp"
#include "../worker/decode_protocol.hpp"
#include <algorithm>

namespace glancelot::detail {

struct DecodeLadder {
    // Off: every photo is decoded in full at once, as before tiers.
    bool enabled{};
    // The longest side of the view in physical pixels. 0 asks the open windows; tests set it.
    int viewEdge{};

    // Tests: the memory a decode may use, in bytes, so that the PC they run on does not matter. 0 asks the system.
    quint64 memoryLimit{};
    quint64 allowance(quint64 system) const { return memoryLimit ? memoryLimit : system; }

    static DecodeLadder& instance() { static DecodeLadder ladder; return ladder; }

    // A Fit decode pays only if the whole photo has at least this many times its pixels, and only if the codec scales while
    // it decodes: the others decode the whole photo first, so the ladder would do that twice.
    static constexpr int kMinPixelRatio = 2;
    static bool pays(const DecodeClient::Probe& photo) {
        const auto pixels = [](const QSize& size) { return qint64(size.width()) * size.height(); };
        return photo.scales && pixels(photo.sourceSize) >= kMinPixelRatio * pixels(photo.size);
    }
    static constexpr int bucketFor(int edge) {
        int bucket = kFitBucketMinEdge;
        while (bucket < edge && bucket < kFitBucketMaxEdge) bucket *= 2;
        return bucket;
    }
};
static_assert(isFitBucket(DecodeLadder::bucketFor(1)) && isFitBucket(DecodeLadder::bucketFor(100000)));

} // namespace glancelot::detail
