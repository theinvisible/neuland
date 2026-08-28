#include "game/carts.h"

#include "gfx/footprint_draw.h"

#include <algorithm>
#include <cmath>

namespace anno {

namespace {
constexpr f32 kTilesPerSecond = 2.f;

Vec2 footprintCenter(IVec2 origin, IVec2 fp) {
    return {static_cast<f32>(origin.x) + static_cast<f32>(fp.x) * 0.5f, static_cast<f32>(origin.y) + static_cast<f32>(fp.y) * 0.5f};
}
Vec2 tileCenter(IVec2 t) { return {static_cast<f32>(t.x) + 0.5f, static_cast<f32>(t.y) + 0.5f}; }
} // namespace

bool CartSystem::hasCart(u16 building) const {
    return std::any_of(carts_.begin(), carts_.end(), [&](const Cart& c) { return c.building == building; });
}

void CartSystem::onTick(const sim::World& w, sim::BuildingDefs defs) {
    // Karren toter Gebaeude entfernen (sonst blockiert hasCart einen wiederverwendeten Handle)
    std::erase_if(carts_, [&](const Cart& c) { return w.building(c.building) == nullptr; });

    if (prev_.size() < w.buildings.size()) prev_.resize(w.buildings.size());
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        Track& tr = prev_[i];
        if (!b.alive || b.def >= defs.size() || !defs[b.def].production.active()) {
            tr.valid = false;
            continue;
        }
        const bool wrapped = tr.valid && tr.origin == b.origin && b.progress < tr.progress; // Handle-Reuse abgefangen
        tr = {b.progress, b.origin, true};
        if (!wrapped || b.status != sim::WorkStatus::Working || hasCart(static_cast<u16>(i))) continue;

        const sim::BuildingDef& d = defs[b.def];
        u16 hub = 0;
        if (!sim::roadPathToHub(w, defs, b.origin, d.footprint, b.island, roads_, path_, &hub) || hub == 0) continue;
        const sim::Building* h = w.building(hub);
        if (!h) continue;

        Cart c;
        c.building = static_cast<u16>(i);
        c.pts.reserve(path_.size() + 2);
        c.pts.push_back(footprintCenter(b.origin, d.footprint));
        for (const IVec2 t : path_) c.pts.push_back(tileCenter(t));
        c.pts.push_back(footprintCenter(h->origin, defs[h->def].footprint));
        c.cum.resize(c.pts.size());
        c.cum[0] = 0.f;
        for (usize k = 1; k < c.pts.size(); ++k) c.cum[k] = c.cum[k - 1] + length(c.pts[k] - c.pts[k - 1]);
        c.dist = 0.f;
        c.back = false;
        carts_.push_back(std::move(c));
    }
}

void CartSystem::update(f32 dt) {
    for (Cart& c : carts_) {
        c.dist += dt * kTilesPerSecond;
        const f32 total = c.cum.back();
        if (c.dist >= total) {
            if (c.back) { c.dist = total * 2.f + 1.f; continue; } // fertig -> markieren
            c.back = true;
            c.dist = 0.f;
        }
    }
    std::erase_if(carts_, [](const Cart& c) { return c.back && c.dist > c.cum.back(); });
}

Vec2 CartSystem::position(const Cart& c) const {
    const f32 total = c.cum.back();
    const f32 s = c.back ? std::max(0.f, total - c.dist) : std::min(c.dist, total);
    usize k = 1;
    while (k + 1 < c.cum.size() && c.cum[k] < s) ++k;
    const f32 segLen = c.cum[k] - c.cum[k - 1];
    const f32 t = segLen > 0.f ? (s - c.cum[k - 1]) / segLen : 0.f;
    return lerp(c.pts[k - 1], c.pts[k], std::clamp(t, 0.f, 1.f));
}

void CartSystem::draw(gfx::SpriteBatch& batch, gfx::SpriteLibrary& lib, gfx::SpriteId sprite, const gfx::Camera& cam,
                      Vec2 org) const {
    if (sprite == gfx::kInvalidSprite) return;
    const f32 s = cam.scale();
    const gfx::SpriteRegion& r = lib.get(sprite, s);
    if (!r.valid()) return;
    for (const Cart& c : carts_) {
        const Vec2 pos = position(c);
        // Fuss = Bodenpunkt der Position; 1x1-Konvention wie drawTileSprite (Rautenmitte des Sprites auf dem Fuss)
        const Vec2 foot = cam.worldToScreen(gfx::tileToWorld(pos.x, pos.y), org);
        const f32 x = foot.x - static_cast<f32>(gfx::kTileW / 2) * s;
        const f32 y = foot.y + static_cast<f32>(gfx::kTileH / 2) * s - static_cast<f32>(r.h);
        batch.draw(r, x, y, gfx::kWhite, gfx::entityDepth(pos));
    }
}

} // namespace anno
