#include "gfx/sprite_library.h"

#include "core/hash.h"
#include "core/log.h"
#include "platform/paths.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>

namespace fs = std::filesystem;

namespace anno::gfx {

namespace {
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

bool SpriteLibrary::init(SDL_GPUDevice* dev, RasterWorker* worker, const std::string& svgRoot) {
    dev_ = dev;
    worker_ = worker;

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
    if (Level* l = levelByKey(key)) {
        lastLevel_ = static_cast<usize>(l - levels_.data());
        return *l;
    }
    Level& l = levels_.emplace_back();
    l.key = key;
    l.scale = static_cast<f32>(key) / 256.f;
    // Padding 4 statt der Vorgabe 2: die Auswahl-Kontur (gfx/sprite_batch.h kFlagOutline) tastet bis
    // kOutlineRadius Texel *ausserhalb* der Region ab. Zwischen zwei Sprites liegen 2*padding Texel, die
    // Bedingung ist also padding >= kOutlineRadius — 4 laesst Luft, ohne dass die Seite spuerbar voller wird.
    l.atlas.init(dev_, 4096, 4);
    l.regions.resize(names_.size());
    l.state.assign(names_.size(), kMissing);
    lastLevel_ = levels_.size() - 1;
    stats_.levels = static_cast<u32>(levels_.size());
    log::info("sprites: neue Scale-Stufe {:.4f}", l.scale);
    return l;
}

SpriteLibrary::Level* SpriteLibrary::levelByKey(u32 key) {
    for (Level& l : levels_)
        if (l.key == key) return &l;
    return nullptr;
}

std::string SpriteLibrary::cacheFile(SpriteId id, u32 key) const {
    return paths::cache(std::format("atlas/{:016x}_{}.bin", fileHash_[id], key));
}

void SpriteLibrary::request(Level& l, SpriteId id, bool urgent) {
    if (l.regions[id].valid() || l.state[id] != kMissing || !worker_) return;
    l.state[id] = kRequested;
    worker_->submit(RasterJob{id, l.key, l.scale, files_[id], cacheFile(id, l.key), urgent});
}

const SpriteRegion& SpriteLibrary::get(SpriteId id, f32 scale) {
    if (id >= names_.size()) return invalid_;
    Level& l = level(scale);
    SpriteRegion& r = l.regions[id];
    if (r.valid()) return r;
    request(l, id, true); // sichtbar gebraucht: vor allen Hintergrund-Jobs
    return invalid_;
}

void SpriteLibrary::integrate() {
    if (!worker_) return;
    inbox_.clear();
    worker_->drain(inbox_);
    for (RasterResult& res : inbox_) {
        Level* l = levelByKey(res.key);
        if (!l || res.id >= l->regions.size()) continue; // Stufen werden nie entfernt; nur zur Sicherheit
        if (l->regions[res.id].valid()) continue;         // Duplikat (kann per state nicht vorkommen)
        if (!res.ok || !l->atlas.add(res.bmp, l->regions[res.id])) {
            l->state[res.id] = kFailed; // nicht jeden Frame erneut versuchen
            ++stats_.failed;
            log::warn("sprites: {} @ {:.4f} nicht gerastert", names_[res.id], l->scale);
            continue;
        }
        l->state[res.id] = kMissing; // Region ist jetzt gueltig, der Zustand ist damit ohne Belang
        if (res.fromCache) ++stats_.cacheHits;
        else ++stats_.rasterized;
    }
}

void SpriteLibrary::flush(SDL_GPUCommandBuffer* cmd) {
    for (Level& l : levels_) l.atlas.flush(cmd);
}

void SpriteLibrary::prewarm(f32 scale) {
    Level& l = level(scale);
    if (l.prewarmQueued) return;
    for (SpriteId id = 0; id < names_.size(); ++id) request(l, id, false);
    l.prewarmQueued = true; // Regionen werden nur gueltig, nie ungueltig: einmal einreihen reicht
}

void SpriteLibrary::warmBlocking(f32 scale) {
    Level& l = level(scale);
    for (SpriteId id = 0; id < names_.size(); ++id) request(l, id, true);
    l.prewarmQueued = true;
    if (worker_) worker_->waitIdle();
    integrate();
}

u8 SpriteLibrary::alphaAt(SpriteId id, f32 scale, u32 px, u32 py) {
    if (id >= names_.size()) return 0;
    Level& l = level(scale);
    return l.atlas.alphaAt(l.regions[id], px, py);
}

u32 SpriteLibrary::atlasPageSize(f32 scale) { return level(scale).atlas.pageSize(); }

u32 SpriteLibrary::pageCount(f32 scale) { return level(scale).atlas.pageCount(); }

bool SpriteLibrary::dumpAtlas(f32 scale, u32 page, const std::string& pngPath) {
    return level(scale).atlas.dumpPage(page, pngPath);
}

} // namespace anno::gfx
