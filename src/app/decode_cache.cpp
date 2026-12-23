#include "decode_cache.hpp"
#include <array>
#include <utility>

namespace glancelot::detail {
namespace {
// Every key a source can have, best first: Full, Fit from the largest bucket down, the whole Preview, scaled Previews.
constexpr auto ladder=[] {
    std::array<std::pair<DecodeTier,int>,12> steps{};
    std::size_t at=0;
    steps[at++]={DecodeTier::Full,0};
    for(int edge=kFitBucketMaxEdge;edge>=kFitBucketMinEdge;edge/=2)steps[at++]={DecodeTier::Fit,edge};
    steps[at++]={DecodeTier::Preview,0};
    for(int edge=kFitBucketMaxEdge;edge>=kFitBucketMinEdge;edge/=2)steps[at++]={DecodeTier::Preview,edge};
    return steps;
}();
static_assert(ladder.front().first==DecodeTier::Full&&ladder.back()==std::pair{DecodeTier::Preview,kFitBucketMinEdge});
bool meets(const std::pair<DecodeTier,int>& step,const DecodeCacheKey& wanted) {
    if(tierRank(step.first)!=tierRank(wanted.tier))return tierRank(step.first)>tierRank(wanted.tier);
    return step.second==0||(wanted.sizeBucket>0&&step.second>=wanted.sizeBucket);
}
}
QString DecodeCacheKey::encoded() const {
    if(tier==DecodeTier::Full)return source;
    return source+QChar(0x1f)+QLatin1String(decodeTierName(tier).data())+QLatin1Char(':')+QString::number(sizeBucket);
}
bool DecodeCache::contains(const DecodeCacheKey& key) const {
    for(const auto& step:ladder)
        if(meets(step,key)&&cache.contains(DecodeCacheKey{key.source,step.first,step.second}.encoded()))return true;
    return false;
}
QImage DecodeCache::reuse(const DecodeCacheKey& key,const QString& sourceToken,DecodeCacheKey* hit,DecodeFacts* facts) const {
    if(sourceToken.isEmpty())return {};
    for(const auto& step:ladder) {
        if(!meets(step,key))continue;
        const DecodeCacheKey candidate{key.source,step.first,step.second};
        const auto* cached=cache.object(candidate.encoded());
        if(!cached||cached->sourceToken!=sourceToken)continue;
        if(hit)*hit=candidate;
        if(facts)*facts=cached->facts;
        return cached->pixels;
    }
    return {};
}
bool DecodeCache::insert(const DecodeCacheKey& key,QImage pixels,const QString& sourceToken,DecodeFacts facts) {
    if(sourceToken.isEmpty()||key.tier==DecodeTier::Tile)return false;
    bool higher=false;
    for(const auto& step:ladder) {
        const auto other=DecodeCacheKey{key.source,step.first,step.second}.encoded();
        const auto* cached=cache.object(other);
        if(!cached)continue;
        if(cached->sourceToken!=sourceToken)cache.remove(other);
        else if(tierRank(step.first)>tierRank(key.tier)||(step.first==key.tier&&step.second==0&&key.sizeBucket>0))higher=true;
    }
    const int cost=costKiB(pixels);
    if(higher||cost>cache.maxCost())return false;
    removeSource(key.source);
    return cache.insert(key.encoded(),new CachedImage{std::move(pixels),sourceToken,std::move(facts)},cost);
}
int DecodeCache::removeSource(const QString& source) {
    int removed=0;
    for(const auto& step:ladder)removed+=cache.remove(DecodeCacheKey{source,step.first,step.second}.encoded());
    return removed;
}
}
