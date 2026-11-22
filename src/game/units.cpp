#include "game/units.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace neuland {

namespace {
Vec2 footprintCenter(IVec2 origin, IVec2 fp) {
    return {static_cast<f32>(origin.x) + static_cast<f32>(fp.x) * 0.5f, static_cast<f32>(origin.y) + static_cast<f32>(fp.y) * 0.5f};
}
Vec2 tileCenter(IVec2 t) { return {static_cast<f32>(t.x) + 0.5f, static_cast<f32>(t.y) + 0.5f}; }
} // namespace

bool cartPose(const sim::World& w, sim::BuildingDefs defs, const sim::Cart& c, f32 alpha, CartPose& out) {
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
    // Bogenlaenge in Tiles: treibt die Raeder (game/anim.h distancePhase) und faellt hier ohnehin an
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

Vec2 shipPosition(const sim::Ship& s, sim::ShipDefs defs, f32 alpha) {
    Vec2 p{static_cast<f32>(s.pos.x) / sim::kPosScale, static_cast<f32>(s.pos.y) / sim::kPosScale};
    if (s.state != sim::ShipState::Moving || s.def >= defs.size() || s.pathIdx >= s.path.size()) return p;
    // Zwischen zwei Ticks in Richtung des naechsten Wegpunkts weiterschieben, nie darueber hinaus
    const IVec2 wq = sim::tileCenterQ(s.path[s.pathIdx]);
    const Vec2 wp{static_cast<f32>(wq.x) / sim::kPosScale, static_cast<f32>(wq.y) / sim::kPosScale};
    const Vec2 d = wp - p;
    const f32 dist = length(d);
    if (dist <= 0.f) return p;
    const f32 step = std::min(dist, std::clamp(alpha, 0.f, 1.f) * static_cast<f32>(defs[s.def].speedQ) / sim::kPosScale);
    return p + d * (step / dist);
}

} // namespace neuland
