#include "game/workers.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace neuland {

namespace {

u32 mix(u32 x) { // kleiner Integer-Hash (lowbias32): Ziel-Tile und Versatz aus Handle und Zyklus
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

f32 unit01(u32 h) { return static_cast<f32>(h & 0xFFFFu) / 65535.f; }

// Naechster Punkt des Rechtecks [lo, hi] zu p.
Vec2 nearestOnRect(Vec2 lo, Vec2 hi, Vec2 p) { return {std::clamp(p.x, lo.x, hi.x), std::clamp(p.y, lo.y, hi.y)}; }

f32 len(Vec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

} // namespace

u32 workerCycle(u32 tick, const sim::Building& b) {
    const u32 eff = std::max<u32>(1, b.efficiency);
    return tick - b.progress / eff;
}

bool workerTrip(const sim::World& w, sim::BuildingDefs defs, const sim::Building& b, sim::BuildingHandle h, std::vector<IVec2>& scratch,
                WorkerTrip& out) {
    if (b.def >= defs.size() || !defs[b.def].resource.active()) return false;
    sim::claimedResourceTileList(w, defs, b.def, b.origin, b.owner, h, scratch, b.rot);
    if (scratch.empty()) return false;
    const u32 key = mix(static_cast<u32>(h) * 0x9e3779b9U ^ workerCycle(static_cast<u32>(w.tick), b));
    const IVec2 t = scratch[key % scratch.size()];
    const IVec2 fp = sim::footprintOf(defs, b);
    const Vec2 lo{static_cast<f32>(b.origin.x), static_cast<f32>(b.origin.y)};
    const Vec2 hi{lo.x + static_cast<f32>(fp.x), lo.y + static_cast<f32>(fp.y)};
    // Ein wenig neben der Mitte, damit nicht jeder Baum auf demselben Punkt seines Tiles faellt.
    out.spot = {static_cast<f32>(t.x) + 0.5f + 0.4f * (unit01(mix(key)) - 0.5f), static_cast<f32>(t.y) + 0.5f + 0.4f * (unit01(mix(key + 1)) - 0.5f)};
    out.water = w.inBounds(t.x, t.y) && sim::isWater(w.at(t.x, t.y).terrain);
    if (!out.water) {
        out.home = nearestOnRect(lo, hi, out.spot); // aus der Wand, die dem Baum am naechsten ist
        return true;
    }
    // Das Boot liegt am Wasser-Tile, das dem Haus am naechsten ist (bei gleichem Abstand das erste der Liste).
    f32 best = std::numeric_limits<f32>::max();
    for (const IVec2 c : scratch) {
        const Vec2 m{static_cast<f32>(c.x) + 0.5f, static_cast<f32>(c.y) + 0.5f};
        const Vec2 n = nearestOnRect(lo, hi, m);
        const f32 d = len({m.x - n.x, m.y - n.y});
        if (d < best) {
            best = d;
            out.home = m;
        }
    }
    return true;
}

WorkerPose workerPose(const WorkerTrip& t, f32 phase, f32 out, f32 back, f32 reach, f32 stridePeriod) {
    WorkerPose p;
    const Vec2 d{t.spot.x - t.home.x, t.spot.y - t.home.y};
    const f32 l = len(d);
    p.dir = l > 1e-4f ? Vec2{d.x / l, d.y / l} : Vec2{1.f, 0.f};
    const f32 walk = std::max(0.f, l - reach); // so weit geht er wirklich: er bleibt vor dem Spot stehen
    const Vec2 arrive{t.home.x + p.dir.x * walk, t.home.y + p.dir.y * walk};
    // Ganz viele Schritte je Weg: die Beine stehen beim Losgehen und beim Ankommen in der Ruhelage.
    const f32 steps = stridePeriod > 0.f ? std::max(1.f, std::round(walk / stridePeriod)) : 0.f;
    auto stride = [&](f32 s) {
        const f32 v = s * steps;
        return v - std::floor(v);
    };
    phase = std::clamp(phase, 0.f, 1.f);
    out = std::clamp(out, 1e-3f, 1.f);
    back = std::clamp(back, out, 1.f - 1e-3f);
    if (phase < out) {
        const f32 s = phase / out;
        p.pos = {t.home.x + (arrive.x - t.home.x) * s, t.home.y + (arrive.y - t.home.y) * s};
        p.stride = stride(s);
    } else if (phase < back) {
        p.pos = arrive;
        p.atSpot = true;
    } else {
        const f32 s = (phase - back) / (1.f - back);
        p.pos = {arrive.x + (t.home.x - arrive.x) * s, arrive.y + (t.home.y - arrive.y) * s};
        p.dir = {-p.dir.x, -p.dir.y};
        p.stride = stride(s);
    }
    return p;
}

} // namespace neuland
