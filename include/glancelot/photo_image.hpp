#pragma once
#include "contracts.hpp"
#include <QImage>
#include <functional>
#include <QMetaType>
#include <QSize>
#include <QString>

namespace glancelot {

// A photo as a canvas shows it: pixels that may be smaller than the photo, with what is needed to place them and to tell a
// better tier of the same photo from another photo (docs/contracts/DECODE-TIER.md). It travels as one value, so no canvas ever
// sees new pixels with an old size. A plain QImage converts to a photo of its own size that is never "the same" as another.
struct PhotoImage {
    QImage pixels;
    QSize sourceSize;                    // of the whole photo, as displayed; empty: the size of the pixels
    quint64 identity{};                  // the selection it was decoded for; 0: unknown
    quint64 revision{};                  // equal and not 0: the same file contents, so the tiers show the same picture
    DecodeTier tier{DecodeTier::Full};
    QString sourceToken;                 // names the file it was read from and its contents; empty: unknown
    std::function<void()> moreDetail;    // set on a scaled tier: a canvas calls it when it shows more pixels than there are

    PhotoImage() = default;
    PhotoImage(const QImage& image) : pixels(image) {}
    PhotoImage(QImage image, QSize source, quint64 photo, quint64 contents, DecodeTier fidelity)
        : pixels(std::move(image)), sourceSize(source), identity(photo), revision(contents), tier(fidelity) {}

    bool isNull() const { return pixels.isNull(); }
    qint64 cacheKey() const { return pixels.cacheKey(); }
    qint64 sizeInBytes() const { return pixels.sizeInBytes(); }
    // Every position and zoom is in these pixels, whatever the tier.
    QSize size() const { return pixels.isNull() || sourceSize.isEmpty() ? pixels.size() : sourceSize; }
    // The view (zoom, position, rotation) carries over: another tier, or a fresh decode, of the photo already shown.
    bool samePhoto(const PhotoImage& other) const {
        return identity != 0 && identity == other.identity && !isNull() && !other.isNull() && size() == other.size();
    }
    bool refines(const PhotoImage& other) const {
        // A RAW file has two steps of the same tier: its preview scaled, and the whole preview.
        const bool more = tierRank(tier) > tierRank(other.tier) || (tier == other.tier && pixels.width() > other.pixels.width());
        return more && samePhoto(other) && revision != 0 && revision == other.revision;
    }
    bool isScaled() const { return !isNull() && pixels.width() < size().width(); }
    // The same picture with more pixels, also if it was decoded for a later selection.
    bool hasMoreDetailThan(const PhotoImage& other) const {
        const bool contents = !sourceToken.isEmpty() && sourceToken == other.sourceToken;
        return refines(other) || (contents && !isNull() && !other.isNull() && size() == other.size() && pixels.width() > other.pixels.width());
    }
};

} // namespace glancelot
Q_DECLARE_METATYPE(glancelot::PhotoImage)
