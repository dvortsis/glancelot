#pragma once
#include "glancelot/contracts.hpp"
#include "glancelot/file_operations.hpp" // SeenFile
#include "picture_facts.hpp"
#include <QCache>
#include <QImage>
#include <QSize>
#include <QString>
#include <QVariantMap>
#include <functional>
#include "glancelot/resource_ledger.hpp"

namespace glancelot::detail {
// One cached picture: which file, at which tier (docs/contracts/DECODE-TIER.md).
struct DecodeCacheKey {
    QString source;                 // fs_watch::key of the file
    DecodeTier tier{DecodeTier::Full};
    int sizeBucket{};               // Fit and a scaled Preview; 0: not scaled
    // Full is the source verbatim. The other tiers add '\x1f' + tier name + ':' + bucket.
    QString encoded() const;
};
// What the viewer needs beside the pixels to show a cached picture as it showed the decoded one.
struct DecodeFacts {
    QSize sourceSize;               // display-oriented size of the whole photo; empty when unknown
    QVariantMap colour;             // ViewerController::imageColour
    PictureFacts file;              // for the information panel
    int pictures{};                 // in the file: 1, or 2 for two or more; 0: not known
    qint64 held{};                  // what its codec keeps while it decodes (DecodeClient::Probe)
    SeenFile seen{};                // which file it was read from; unknown if the worker couldn't say
};
// EN-05: the controller's decoded-image cache. Entries are verified immutable
// RGBA pixels keyed by fs_watch::key and tier, and bound to the worker's source token;
// pixels are reused only when a fresh revision probe returns the same token.
// GUI-thread only; it never touches the filesystem.
// E1B: its pictures count in the process ledger (RetainedCache). When memory runs short, the ledger has them dropped, and
// nothing new is kept until that is over.
class DecodeCache {
public:
    static constexpr int capacityKiB=128*1024;
    static constexpr qint64 kSmallestCharged=256*1024; // smaller ones would use up the ledger's reservations
    explicit DecodeCache(std::function<void()> dropped={}); // called after the ledger has had the pictures dropped
    ~DecodeCache();
    DecodeCache(const DecodeCache&)=delete;
    DecodeCache& operator=(const DecodeCache&)=delete;
    static int costKiB(const QImage& pixels) { return int((pixels.sizeInBytes()+1023)/1024); }
    // Dominance: a request is met by any whole-image tier at or above it (and in the same tier, by an equal or larger bucket or by the whole picture).
    bool contains(const DecodeCacheKey& key) const;
    // The highest tier that meets the request under the same non-empty token, else a null image. `hit` names its tier,
    // bucket included.
    QImage reuse(const DecodeCacheKey& key,const QString& sourceToken,DecodeCacheKey* hit=nullptr,DecodeFacts* facts=nullptr) const;
    // Stores pixels and removes every other entry of the source: lower tiers, other Fit buckets, other tokens. False, and
    // nothing stored, for an empty token, for pixels over the capacity (entries under another token still go), and while a
    // higher tier with the same token is cached.
    bool insert(const DecodeCacheKey& key,QImage pixels,const QString& sourceToken,DecodeFacts facts={});
    int removeSource(const QString& source); // every tier of one file; returns how many entries went
    void clear() { cache.clear(); }
    qint64 bytes() const { return qint64(cache.totalCost())*1024; }
    int count() const { return int(cache.count()); }
private:
    struct CachedImage { QImage pixels; QString sourceToken; DecodeFacts facts; resource::Reservation held{}; };
    resource::OwnerId owner;
    QCache<QString,CachedImage> cache{capacityKiB}; // KiB of verified immutable RGBA pixels.
};
}
