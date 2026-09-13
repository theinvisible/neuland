#include "game/carts.h"

#include "game/anim.h"
#include "gfx/footprint_draw.h"
#include "sim/pathfind.h"

#include <algorithm>
#include <cmath>

namespace anno {

namespace {
Vec2 footprintCenter(IVec2 origin, IVec2 fp) {
    return {static_cast<f32>(origin.x) + static_cast<f32>(fp.x) * 0.5f, static_cast<f32>(origin.y) + static_cast<f32>(fp.y) * 0.5f};
}
Vec2 tileCenter(IVec2 t) { return {static_cast<f32>(t.x) + 0.5f, static_cast<f32>(t.y) + 0.5f}; }

// Welt-Richtung -> 4-Richtungsindex (kDir8-Index / 2). Karren laufen auf 4-verbundenen Strassen, die
// Segmentrichtung ist also achsenparallel; nur das erste und letzte Stueck (Gebaeudemitte -> Strassenmitte)
// kann schraeg sein, dort entscheidet die dominante Achse.
int dir4Of(Vec2 d) {
    const i32 sx = std::abs(d.x) >= std::abs(d.y) ? (d.x > 0.f) - (d.x < 0.f) : 0;
    const i32 sy = sx != 0 ? 0 : (d.y > 0.f) - (d.y < 0.f);
    return sim::dirIndex(sx, sy) / 2;
}
} // namespace

bool CartRenderer::position(const sim::World& w, sim::BuildingDefs defs, const sim::Cart& c, f32 alpha, Pose& out) {
    out = {};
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
    // Bogenlaenge in Tiles: treibt die Bildfolge (game/anim.h distancePhase) und faellt hier ohnehin an
    out.travelled = frac * total;
    f32 s = out.travelled;
    for (usize k = 1; k < pts.size(); ++k) {
        const f32 seg = length(pts[k] - pts[k - 1]);
        if (s <= seg || k + 1 == pts.size()) {
            out.pos = lerp(pts[k - 1], pts[k], seg > 0.f ? std::clamp(s / seg, 0.f, 1.f) : 1.f);
            out.dir = pts[k] - pts[k - 1];
            return true;
        }
        s -= seg;
    }
    out.pos = pts.back();
    if (pts.size() >= 2) out.dir = pts.back() - pts[pts.size() - 2];
    return true;
}

void CartRenderer::draw(gfx::SpriteBatch& batch, gfx::SpriteLibrary& lib, const Sprites& sp, const gfx::Camera& cam, Vec2 org,
                        gfx::ViewRot view, const sim::World& w, sim::BuildingDefs defs, f32 alpha, IRect visible) const {
    if (!sp.cart.valid()) return;
    const f32 s = cam.scale();
    // Alle Bilder beider Bildfolgen einmal je Frame anfordern — nicht je Karren. get() reiht ein fehlendes
    // Bild dringend ein; so ist nach einem Zoomwechsel die ganze Folge in einem Rutsch bestellt, statt nach
    // und nach, wenn zufaellig ein Karren die passende Phase erreicht. 32 Aufrufe statt einer je Karren.
    for (const Clips* cl : {&sp.cart, &sp.walker})
        if (cl->valid())
            for (const gfx::AnimClip& clip : cl->dir)
                for (u32 f = 0; f < clip.count(); ++f) lib.get(clip.at(f).id[0], s);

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
        Pose pose;
        if (!position(w, defs, c, alpha, pose)) continue;
        const Clips& clips = defs[home->def].residence && sp.walker.valid() ? sp.walker : sp.cart;
        // Blickrichtung: Welt-Richtung des aktiven Segments, in die gedrehte Ansicht gebracht. Die Bildfolge
        // laeuft ueber die zurueckgelegte Strecke, ist also von Geschwindigkeit und Bildrate unabhaengig.
        const gfx::AnimClip& clip = clips.dir[view.heading4(dir4Of(pose.dir)) & 3];
        const u32 frame = gfx::animFrameAt(clip.count(), distancePhase(pose.travelled, clips.tilesPerCycle));
        const gfx::SpriteRegion& r = gfx::clipRegion(lib, clip, 0, s, frame);
        if (!r.valid()) continue;
        // Fuss = Bodenpunkt der Position; 1x1-Konvention wie drawTileSprite (Rautenmitte des Sprites auf dem Fuss).
        // Projektion und Tiefe in View-Tiles (Kartendrehung); die Drehung steckt bereits im Richtungsindex.
        const Vec2 vp = view.toViewF(pose.pos);
        const Vec2 foot = cam.worldToScreen(gfx::tileToWorld(vp.x, vp.y), org);
        const f32 x = foot.x - static_cast<f32>(gfx::kTileW / 2) * s;
        const f32 y = foot.y + static_cast<f32>(gfx::kTileH / 2) * s - static_cast<f32>(r.h);
        batch.draw(r, x, y, gfx::kWhite, gfx::entityDepth(vp));
    }
}

} // namespace anno
