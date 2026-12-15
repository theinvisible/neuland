#pragma once
#include "core/types.h"
#include "gfx/atlas.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace neuland::gfx {

using SpriteId = u16;
constexpr SpriteId kInvalidSprite = 0xFFFF;

// All SVG graphics of the HUD (assets/svg): name -> region in one atlas, rasterized at the current HUD scale.
// Names are paths relative to assets/svg without the extension, e.g. "ui/panel".
//
// There is exactly one scale at a time. Changing it rasterizes everything again on the spot: a few dozen graphics of
// at most 48 px take a few milliseconds. Until devlog 070 this class still had the machinery of the old iso renderer
// (one 4096 page per zoom level, thread pool, disk cache, prewarming).
class SpriteLibrary {
public:
    bool init(SDL_GPUDevice* dev, const std::string& svgRoot);
    void shutdown();

    // Rasterizes all sprites for this scale; does nothing if it is the current one. Releases the previous atlas, so
    // call it only between frames: before SpriteBatch::begin(), never while regions of the frame are in use.
    void setScale(f32 scale);

    SpriteId find(std::string_view name) const;
    // Region at the current scale. Invalid (and then skipped by the batch) if the SVG could not be rasterized.
    const SpriteRegion& get(SpriteId id) const { return id < regions_.size() ? regions_[id] : invalid_; }

    // Uploads new pixels — before the render pass.
    void flush(SDL_GPUCommandBuffer* cmd) { atlas_.flush(cmd); }

    u32 count() const { return static_cast<u32>(names_.size()); }
    u32 pageCount() const { return atlas_.pageCount(); }
    usize gpuBytes() const { return static_cast<usize>(atlas_.pageCount()) * atlas_.gpuBytesPerPage(); }
    bool dumpAtlas(u32 page, const std::string& pngPath) { return atlas_.dumpPage(page, pngPath); }

private:
    SDL_GPUDevice* dev_ = nullptr;
    f32 scale_ = 0.f; // 0 = nothing rasterized yet
    SpriteAtlas atlas_;
    std::vector<std::string> names_; // index = SpriteId, as for files_ and regions_
    std::vector<std::string> files_;
    std::vector<SpriteRegion> regions_;
    std::unordered_map<std::string, SpriteId> byName_;
    SpriteRegion invalid_{};
};

} // namespace neuland::gfx
