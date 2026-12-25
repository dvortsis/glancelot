#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace glancelot {
struct AssetId { std::filesystem::path path; };
struct SourceRevision { std::uintmax_t bytes{}; std::filesystem::file_time_type modified{}; std::uint64_t generation{}; };
enum class BoundaryMode { Stop, LoopFolder, ContinueTree };
// The photos of one folder in their order. Copies share one list, so handing it on costs nothing, however large the folder is.
// A list that is shared never changes, and may be read from several threads. Only the calls that say so change one, and they
// take a list of their own first. The last owner of a large list has it freed on another thread, because that takes longer than
// a frame.
class SharedFiles {
public:
    using List = std::vector<std::filesystem::path>;
    using value_type = List::value_type;
    using const_iterator = List::const_iterator;
    SharedFiles() = default;
    SharedFiles(List files) : list_(files.empty() ? nullptr : own(std::move(files))) {}
    SharedFiles(std::initializer_list<std::filesystem::path> files) : SharedFiles(List(files)) {}
    const List& list() const { static const List none; return list_ ? *list_ : none; }
    operator const List&() const { return list(); }
    const_iterator begin() const { return list().begin(); }
    const_iterator end() const { return list().end(); }
    std::size_t size() const { return list_ ? list_->size() : 0; }
    bool empty() const { return size() == 0; }
    const std::filesystem::path& operator[](std::size_t at) const { return (*list_)[at]; }
    const std::filesystem::path& front() const { return list_->front(); }
    const std::filesystem::path& back() const { return list_->back(); }
    // Whether both are the same list, which is known without looking at the files.
    bool same(const SharedFiles& other) const { return list_ == other.list_; }
    friend bool operator==(const SharedFiles& a, const SharedFiles& b) { return a.same(b) || a.list() == b.list(); }
    friend bool operator==(const SharedFiles& a, const List& b) { return a.list() == b; }
    // These change the list, for whoever puts one together. Read a shared one through a const reference.
    std::filesystem::path& operator[](std::size_t at) { return changeable()[at]; }
    void push_back(std::filesystem::path file) { changeable().push_back(std::move(file)); }
private:
    static constexpr std::size_t kLarge = 4096;
    static void release(const List* files) noexcept {
        if (files->size() >= kLarge) {
            try { std::thread([files] { delete files; }).detach(); return; } catch (...) {} // no thread to be had: free it here
        }
        delete files;
    }
    static std::shared_ptr<List> own(List files) { return {new List(std::move(files)), release}; }
    List& changeable() {
        if (!list_ || list_.use_count() > 1) list_ = own(list());
        return *list_;
    }
    std::shared_ptr<List> list_;
};
struct NavigationSnapshot {
    std::filesystem::path root, directory, current;
    SharedFiles files;
    BoundaryMode boundary{BoundaryMode::ContinueTree};
    std::uint64_t generation{};
    int row{-1};    // where `current` is in `files`; -1 if it isn't there, or if nobody has said
};
// DECODE-TIER (docs/contracts/DECODE-TIER.md). Preview < Fit < Full is one whole-image fidelity ladder. Tile is outside it (rank 0)
// and never replaces a base image. The names are the worker wire and QML spelling.
enum class DecodeTier : std::uint8_t { Preview, Fit, Full, Tile };
constexpr int tierRank(DecodeTier tier) {
    return tier == DecodeTier::Preview ? 1 : tier == DecodeTier::Fit ? 2 : tier == DecodeTier::Full ? 3 : 0;
}
constexpr std::string_view decodeTierName(DecodeTier tier) {
    return tier == DecodeTier::Preview ? "preview" : tier == DecodeTier::Fit ? "fit" : tier == DecodeTier::Full ? "full" : "tile";
}
constexpr std::optional<DecodeTier> parseDecodeTier(std::string_view name) {
    if (name == "preview") return DecodeTier::Preview;
    if (name == "fit") return DecodeTier::Fit;
    if (name == "full") return DecodeTier::Full;
    if (name == "tile") return DecodeTier::Tile;
    return std::nullopt;
}
inline constexpr int kFitBucketMinEdge = 512, kFitBucketMaxEdge = 8192; // powers of two; a bucket is a long edge in physical pixels
// Region in Full-resolution, display-oriented source pixels. Tile only; empty otherwise.
struct DecodeRegion {
    int x{}, y{}, width{}, height{};
    constexpr bool empty() const { return width <= 0 || height <= 0; }
};
struct DecodeRequest {
    AssetId asset; SourceRevision revision; std::size_t memoryLimit{256U*1024U*1024U};
    DecodeTier tier{DecodeTier::Full};   // the default is the behaviour before tiers
    int sizeBucket{};                    // Fit: bucket long edge in physical pixels; 0 otherwise
    DecodeRegion region;                 // Tile only
    std::uint64_t generation{};          // the selection (or pane) generation that owns the request
    bool refresh{};                      // the shown pixels aren't proven current: the result may replace an equal tier
};
enum class PixelFormat { Rgba8, Rgba16Float };
struct PixelBufferDescriptor {
    int width{}, height{}, stride{}; PixelFormat format{PixelFormat::Rgba8}; std::string colorSpace{"sRGB"}; std::uint64_t generation{};
    DecodeTier tier{DecodeTier::Full};
    int sourceWidth{}, sourceHeight{};   // display-oriented full source size; 0 = unknown (some Preview results)
    bool finalTier{true};                // no higher tier will follow (a RAW without a sensor decoder, a refused Full)
    std::string sourceToken;             // verified revision token; empty = unverified, so never cached
};
struct ViewportState { double physicalScale{1.0}, centerX{0.5}, centerY{0.5}; int quarterTurns{}; };
// INPUT-02: scope is "global" | "workspace" | "canvas" | "grid" | "tree" | "compare" (reserved for packet C3); a hold command activates on press and restores
// on release, focus loss, pointer cancel or image change. Defaults keep existing positional initializers valid.
struct Command { std::string id, label, defaultBinding; bool repeat{};
                 std::string scope{"global"};
                 bool hold{}; };
}
