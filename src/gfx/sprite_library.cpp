#include "gfx/sprite_library.h"

#include "core/hash.h"
#include "core/log.h"
#include "platform/paths.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>

namespace fs = std::filesystem;

namespace anno::gfx {

namespace {
constexpr u32 kCacheMagic = 0x53564741; // "AGVS"
struct CacheHeader {
    u32 magic;
    u32 width;
    u32 height;
    u32 reserved;
};

bool readAll(const std::string& path, std::vector<u8>& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    const auto size = f.tellg();
    out.resize(static_cast<usize>(size));
    f.seekg(0);
    f.read(reinterpret_cast<char*>(out.data()), size);
    return f.good();
}
} // namespace

bool SpriteLibrary::init(SDL_GPUDevice* dev, ISvgRasterizer* raster, const std::string& svgRoot) {
    dev_ = dev;
    raster_ = raster;

    std::error_code ec;
    for (fs::recursive_directory_iterator it(svgRoot, ec), end; it != end && !ec; it.increment(ec)) {
        if (!it->is_regular_file() || it->path().extension() != ".svg") continue;
        const std::string rel = fs::relative(it->path(), svgRoot, ec).replace_extension().generic_string();
        std::vector<u8> bytes;
        if (!readAll(it->path().string(), bytes)) continue;
        const auto id = static_cast<SpriteId>(names_.size());
        names_.push_back(rel);
        files_.push_back(it->path().generic_string());
        fileHash_.push_back(fnv1a(bytes.data(), bytes.size()));
        byName_[rel] = id;
    }
    stats_.sprites = static_cast<u32>(names_.size());
    log::info("sprites: {} SVGs unter {}", names_.size(), svgRoot);
    return !names_.empty();
}

void SpriteLibrary::shutdown() {
    for (Level& l : levels_) l.atlas.shutdown();
    levels_.clear();
    lastLevel_ = 0;
}

SpriteId SpriteLibrary::find(std::string_view name) const {
    const auto it = byName_.find(std::string(name));
    return it == byName_.end() ? kInvalidSprite : it->second;
}

RotatedSprite SpriteLibrary::findRotated(std::string_view name) const {
    RotatedSprite out;
    out.id[0] = find(name);
    if (!out.valid()) return out;
    for (int k = 1; k < 4; ++k) {
        const SpriteId v = find(std::string(name) + "_r" + std::to_string(k));
        if (v != kInvalidSprite) {
            out.id[k] = v;
        } else { // Rueckfall: 180 Grad = Basis, 90/270 Grad = Basis gespiegelt (iso.h, Konventionsblock)
            out.id[k] = out.id[0];
            out.mirror[k] = (k & 1) != 0;
        }
    }
    return out;
}

SpriteLibrary::Level& SpriteLibrary::level(f32 scale) {
    const u32 key = static_cast<u32>(std::lround(scale * 256.f));
    // Merker auf die zuletzt getroffene Stufe: get() wird je Frame zehntausendfach mit demselben scale
    // gerufen, und die Linearsuche laeuft ueber grosse Level-Objekte (Atlas + Regionenliste) — also
    // ueber lauter Cache-Misses. Index, nicht Zeiger: emplace_back kann levels_ umziehen.
    if (lastLevel_ < levels_.size() && levels_[lastLevel_].key == key) return levels_[lastLevel_];
    for (usize i = 0; i < levels_.size(); ++i)
        if (levels_[i].key == key) {
            lastLevel_ = i;
            return levels_[i];
        }
    Level& l = levels_.emplace_back();
    l.key = key;
    l.scale = static_cast<f32>(key) / 256.f;
    l.atlas.init(dev_);
    l.regions.resize(names_.size());
    lastLevel_ = levels_.size() - 1;
    stats_.levels = static_cast<u32>(levels_.size());
    log::info("sprites: neue Scale-Stufe {:.4f}", l.scale);
    return l;
}

std::string SpriteLibrary::cacheFile(SpriteId id, u32 key) const {
    return paths::cache(std::format("atlas/{:016x}_{}.bin", fileHash_[id], key));
}

bool SpriteLibrary::loadCached(SpriteId id, u32 key, Bitmap& bmp) const {
    std::vector<u8> bytes;
    if (!readAll(cacheFile(id, key), bytes) || bytes.size() < sizeof(CacheHeader)) return false;
    CacheHeader h{};
    std::memcpy(&h, bytes.data(), sizeof h);
    if (h.magic != kCacheMagic) return false;
    const usize expect = static_cast<usize>(h.width) * h.height * 4;
    if (bytes.size() != sizeof(CacheHeader) + expect) return false;
    bmp.width = h.width;
    bmp.height = h.height;
    bmp.pixels.assign(bytes.begin() + sizeof(CacheHeader), bytes.end());
    return true;
}

void SpriteLibrary::storeCached(SpriteId id, u32 key, const Bitmap& bmp) const {
    std::ofstream f(cacheFile(id, key), std::ios::binary | std::ios::trunc);
    if (!f) return;
    const CacheHeader h{kCacheMagic, bmp.width, bmp.height, 0};
    f.write(reinterpret_cast<const char*>(&h), sizeof h);
    f.write(reinterpret_cast<const char*>(bmp.pixels.data()), static_cast<std::streamsize>(bmp.pixels.size()));
}

const SpriteRegion& SpriteLibrary::get(SpriteId id, f32 scale) {
    if (id >= names_.size()) return invalid_;
    Level& l = level(scale);
    SpriteRegion& r = l.regions[id];
    if (r.valid()) return r;

    Bitmap bmp;
    if (loadCached(id, l.key, bmp)) {
        ++stats_.cacheHits;
    } else {
        if (!raster_->rasterize(files_[id], l.scale, bmp)) return invalid_;
        ++stats_.rasterized;
        storeCached(id, l.key, bmp);
    }
    if (!l.atlas.add(bmp, r)) return invalid_;
    return r;
}

void SpriteLibrary::flush(SDL_GPUCommandBuffer* cmd) {
    for (Level& l : levels_) l.atlas.flush(cmd);
}

bool SpriteLibrary::prewarmStep(f32 scale) {
    const Level& l = level(scale);
    for (SpriteId id = 0; id < names_.size(); ++id) {
        if (l.regions[id].valid()) continue;
        get(id, scale); // rastert (oder laedt aus dem Cache) genau diesen Sprite
        return true;
    }
    return false;
}

u32 SpriteLibrary::pageCount(f32 scale) { return level(scale).atlas.pageCount(); }

bool SpriteLibrary::dumpAtlas(f32 scale, u32 page, const std::string& pngPath) {
    return level(scale).atlas.dumpPage(page, pngPath);
}

} // namespace anno::gfx
