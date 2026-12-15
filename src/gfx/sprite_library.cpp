#include "gfx/sprite_library.h"

#include "core/log.h"
#include "gfx/svg_raster.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <numeric>

namespace fs = std::filesystem;

namespace neuland::gfx {

namespace {
// Holds every HUD graphic up to a scale of about 4; beyond that SpriteAtlas opens another page.
constexpr u32 kPageSize = 1024;
} // namespace

bool SpriteLibrary::init(SDL_GPUDevice* dev, const std::string& svgRoot) {
    dev_ = dev;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(svgRoot, ec), end; it != end && !ec; it.increment(ec)) {
        if (!it->is_regular_file() || it->path().extension() != ".svg") continue;
        const std::string rel = fs::relative(it->path(), svgRoot, ec).replace_extension().generic_string();
        byName_[rel] = static_cast<SpriteId>(names_.size());
        names_.push_back(rel);
        files_.push_back(it->path().generic_string());
    }
    regions_.resize(names_.size());
    log::info("sprites: {} SVGs in {}", names_.size(), svgRoot);
    return !names_.empty();
}

void SpriteLibrary::shutdown() {
    atlas_.shutdown();
    regions_.assign(names_.size(), SpriteRegion{});
    scale_ = 0.f;
}

SpriteId SpriteLibrary::find(std::string_view name) const {
    const auto it = byName_.find(std::string(name));
    return it == byName_.end() ? kInvalidSprite : it->second;
}

void SpriteLibrary::setScale(f32 scale) {
    if (scale == scale_) return;
    const auto t0 = std::chrono::steady_clock::now();
    // SDL_GPU keeps a released texture alive until the submitted command buffers that use it are done.
    atlas_.shutdown();
    regions_.assign(names_.size(), SpriteRegion{});
    scale_ = scale; // also if something fails below: do not try again every frame
    if (!atlas_.init(dev_, kPageSize)) {
        log::error("sprites: no atlas page for scale {:.2f} - HUD without graphics", scale);
        return;
    }
    std::vector<Bitmap> bitmaps(names_.size());
    for (usize i = 0; i < names_.size(); ++i)
        if (!rasterizeSvg(files_[i], scale, bitmaps[i])) bitmaps[i] = {};
    // Tallest first: the shelf packer takes the height of a shelf from its first sprite.
    std::vector<usize> order(names_.size());
    std::iota(order.begin(), order.end(), usize{0});
    std::stable_sort(order.begin(), order.end(), [&](usize a, usize b) { return bitmaps[a].height > bitmaps[b].height; });
    for (const usize i : order)
        if (bitmaps[i].pixels.empty() || !atlas_.add(bitmaps[i], regions_[i])) log::warn("sprites: {} @ {:.2f} not rasterized", names_[i], scale);
    log::info("sprites: scale {:.2f}, {} page(s) of {} px, {:.1f} ms", scale, atlas_.pageCount(), kPageSize,
              std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count());
}

} // namespace neuland::gfx
