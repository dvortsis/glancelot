#pragma once
// When a photo is decoded at the size of the window first and in full after that (docs/contracts/DECODE-TIER.md).
#include "decode_client.hpp"
#include "resource_limit_probe.hpp"
#include "../worker/decode_protocol.hpp"
#include <algorithm>

namespace glancelot::detail {

struct DecodeLadder {
    // Off: every photo is decoded in full at once, as before tiers.
    bool enabled{true};
    // The longest side of the view in physical pixels. 0 asks the open windows; tests set it.
    int viewEdge{};

    // Decode the whole photo beside its Fit, not after it, when memory allows (numbers: docs/handoff/D1A-HANDOFF.md).
    bool beside{true};
    // The whole photo waits until its photo has been the current one for this long, so quick steps decode Fits only.
    int settleMs{150};

    // Tests: the memory a decode may use, in bytes. 0 asks the system.
    quint64 memoryLimit{};
    // A container ends a program that takes more than it has, so the whole photo and a decode beside one respect that limit.
    // It may leave an opened photo at a smaller step, but never refuses the one that puts it on screen.
    quint64 allowance(quint64 system, bool firstStep = false) const {
        if (memoryLimit) return memoryLimit;
        const qint64 container = resource::containerBytes;
        return firstStep || container < 0 ? system : std::min(system, quint64(container));
    }
    // After full detail was refused for memory: how often to look whether there is enough now. Doubles up to a minute.
    int memoryRetryMs{2000};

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
