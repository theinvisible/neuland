#include "game/carts.h"

#include "gfx/footprint_draw.h"

#include <algorithm>
#include <cmath>

namespace anno {

namespace {
Vec2 footprintCenter(IVec2 origin, IVec2 fp) {
    return {static_cast<f32>(origin.x) + static_cast<f32>(fp.x) * 0.5f, static_cast<f32>(origin.y) + static_cast<f32>(fp.y) * 0.5f};
}
Vec2 tileCenter(IVec2 t) { return {static_cast<f32>(t.x) + 0.5f, static_cast<f32>(t.y) + 0.5f}; }
} // namespace

bool CartRenderer::position(const sim::World& w, sim::BuildingDefs defs, const sim::Cart& c, f32 alpha, Vec2& out) {
    if (c.state == sim::CartState::Idle) return false;
    const sim::Building* home = w.building(c.home);
    if (!home || home->def >= defs.size()) return false;
    // Zwischen zwei Ticks weiterschieben (Sim aendert progress nur 10x pro Sekunde)
    const f32 progress = static_cast<f32>(c.progress) + std::clamp(alpha, 0.f, 1.f) * static_cast<f32>(defs[home->def].cartSpeed);
    // Polyline Home -> Strassen -> Ziel (Ziel evtl. schon abgerissen: dann Mitte des gemerkten Ursprungs).
    // Der Puffer wird wiederverwendet: sonst waere das eine Allokation je Karren und Frame.
    static thread_local std::vector<Vec2> pts;
    pts.clear();
    pts.reserve(c.path.size() + 2);
    pts.push_back(footprintCenter(home->origin, sim::footprintOf(defs, *home)));
    for (const IVec2 t : c.path) pts.push_back(tileCenter(t));
    const sim::Building* src = w.building(c.source);
    if (src && src->origin == c.sourceOrigin && src->def < defs.size()) pts.push_back(footprintCenter(src->origin, sim::footprintOf(defs, *src)));
    else pts.push_back(tileCenter(c.sourceOrigin));
    if (c.state == sim::CartState::ToHome) std::reverse(pts.begin(), pts.end());

    f32 total = 0.f;
    for (usize k = 1; k < pts.size(); ++k) total += length(pts[k] - pts[k - 1]);
    const f32 frac = std::min(1.f, progress / static_cast<f32>(std::max(1u, c.total())));
    f32 s = frac * total;
    for (usize k = 1; k < pts.size(); ++k) {
        const f32 seg = length(pts[k] - pts[k - 1]);
        if (s <= seg || k + 1 == pts.size()) {
            out = lerp(pts[k - 1], pts[k], seg > 0.f ? std::clamp(s / seg, 0.f, 1.f) : 1.f);
            return true;
        }
        s -= seg;
    }
    out = pts.back();
    return true;
}

void CartRenderer::draw(gfx::SpriteBatch& batch, gfx::SpriteLibrary& lib, gfx::SpriteId sprite, gfx::SpriteId walker, const gfx::Camera& cam,
                        Vec2 org, gfx::ViewRot view, const sim::World& w, sim::BuildingDefs defs, f32 alpha, IRect visible) const {
    if (sprite == gfx::kInvalidSprite) return;
    const f32 s = cam.scale();
    const gfx::SpriteRegion& cartRegion = lib.get(sprite, s);
    const gfx::SpriteRegion& walkerRegion = walker != gfx::kInvalidSprite ? lib.get(walker, s) : cartRegion;
    if (!cartRegion.valid()) return;
    for (const sim::Cart& c : w.carts) {
        if (c.state == sim::CartState::Idle) continue;
        const sim::Building* home = w.building(c.home);
        if (!home || home->def >= defs.size()) continue;
        // Culling vor der Bogenlaengen-Rechnung: die Wegkacheln sind 4-adjazent verkettet, also liegt jeder Punkt
        // der Polyline hoechstens path.size() + 2 Tiles (Chebyshev) vom Heimat-Ursprung entfernt. Was ausserhalb
        // des sichtbaren Bereichs bleibt, kostet so nur den Rechteck-Test statt eines Polyline-Durchlaufs.
        const i32 pad = static_cast<i32>(c.path.size()) + 2;
        if (home->origin.x + pad < visible.x || home->origin.x - pad >= visible.right() || home->origin.y + pad < visible.y ||
            home->origin.y - pad >= visible.bottom())
            continue;
        Vec2 pos;
        if (!position(w, defs, c, alpha, pos)) continue;
        const bool isWalker = defs[home->def].residence;
        const gfx::SpriteRegion& r = isWalker && walkerRegion.valid() ? walkerRegion : cartRegion;
        // Fuss = Bodenpunkt der Position; 1x1-Konvention wie drawTileSprite (Rautenmitte des Sprites auf dem Fuss).
        // Projektion und Tiefe in View-Tiles (Kartendrehung), der Karren-Sprite selbst ist richtungslos.
        const Vec2 vp = view.toViewF(pos);
        const Vec2 foot = cam.worldToScreen(gfx::tileToWorld(vp.x, vp.y), org);
        const f32 x = foot.x - static_cast<f32>(gfx::kTileW / 2) * s;
        const f32 y = foot.y + static_cast<f32>(gfx::kTileH / 2) * s - static_cast<f32>(r.h);
        batch.draw(r, x, y, gfx::kWhite, gfx::entityDepth(vp));
    }
}

} // namespace anno
