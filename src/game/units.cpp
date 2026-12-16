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

bool cartPose(const sim::World& w, sim::BuildingDefs defs, const sim::RoadSpeeds& speeds, const sim::Cart& c, f32 alpha, CartPose& out) {
    out = {};
    if (c.state == sim::CartState::Idle) return false;
    const sim::Building* home = w.building(c.home);
    if (!home || home->def >= defs.size()) return false;
    // Push ahead between two ticks (the sim changes progress only 10x a second), by the step the sim will take
    const f32 progress = static_cast<f32>(c.progress) + std::clamp(alpha, 0.f, 1.f) * static_cast<f32>(sim::cartStep(w, speeds, c, defs[home->def].cartSpeed));
    // Polyline home -> roads -> target (target already demolished: middle of the remembered origin).
    // The buffer is reused: otherwise this would be an allocation per cart and frame.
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
    // Arc length in tiles: drives the wheels (game/anim.h distancePhase) and is at hand here anyway
    out.travelled = frac * total;
    f32 s = out.travelled;
    for (usize k = 1; k < pts.size(); ++k) {
        const Vec2 a = pts[k - 1], b = pts[k];
        const f32 seg = length(b - a);
        if (s > seg && k + 1 < pts.size()) {
            s -= seg;
            continue;
        }
        s = std::min(s, seg);
        const f32 t = seg > 0.f ? s / seg : 1.f;
        out.pos = lerp(a, b, t);
        out.dir = b - a;
        // Within half a tile of a corner between two road tiles: a curve from tile edge to tile edge (quadratic Bezier with
        // the middle of the tile as control point). Straight on it is the same line. The corners at the ends of the polyline
        // are buildings, nothing to round there.
        constexpr f32 kCut = 0.5f;
        auto round = [&](Vec2 from, Vec2 corner, Vec2 to, f32 u) { // u: 0 = kCut before the corner, 1 = kCut after it
            const f32 lf = length(corner - from), lt = length(to - corner);
            if (lf < kCut || lt < kCut) return;
            const Vec2 p0 = corner + (from - corner) * (kCut / lf), p2 = corner + (to - corner) * (kCut / lt);
            const Vec2 q0 = lerp(p0, corner, u), q1 = lerp(corner, p2, u);
            out.pos = lerp(q0, q1, u);
            out.dir = q1 - q0;
        };
        if (s < kCut && k >= 2) round(pts[k - 2], a, b, 0.5f + s / (2.f * kCut));
        else if (seg - s < kCut && k + 1 < pts.size()) round(a, b, pts[k + 1], 0.5f - (seg - s) / (2.f * kCut));
        return true;
    }
    return true;
}

Vec2 shipPosition(const sim::Ship& s, sim::ShipDefs defs, f32 alpha) {
    Vec2 p{static_cast<f32>(s.pos.x) / sim::kPosScale, static_cast<f32>(s.pos.y) / sim::kPosScale};
    if (s.state != sim::ShipState::Moving || s.def >= defs.size() || s.pathIdx >= s.path.size()) return p;
    // Push ahead towards the next waypoint between two ticks, never beyond it
    const IVec2 wq = sim::tileCenterQ(s.path[s.pathIdx]);
    const Vec2 wp{static_cast<f32>(wq.x) / sim::kPosScale, static_cast<f32>(wq.y) / sim::kPosScale};
    const Vec2 d = wp - p;
    const f32 dist = length(d);
    if (dist <= 0.f) return p;
    const f32 step = std::min(dist, std::clamp(alpha, 0.f, 1.f) * static_cast<f32>(defs[s.def].speedQ) / sim::kPosScale);
    return p + d * (step / dist);
}

} // namespace neuland
