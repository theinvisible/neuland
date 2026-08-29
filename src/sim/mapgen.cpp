#include "sim/mapgen.h"

#include "core/log.h"

#include <algorithm>
#include <cmath>
#include <queue>

namespace anno::sim {

namespace {

// Lattice-Hash -> [0,1)
f32 hash01(i32 x, i32 y, u32 seed) {
    u32 h = static_cast<u32>(x) * 374761393u + static_cast<u32>(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return static_cast<f32>(h & 0xFFFFFF) / static_cast<f32>(0x1000000);
}

f32 smootherstep(f32 t) { return t * t * (3.f - 2.f * t); }

// Value-Noise mit bilinearer Interpolation
f32 valueNoise(f32 x, f32 y, u32 seed) {
    const i32 x0 = static_cast<i32>(std::floor(x)), y0 = static_cast<i32>(std::floor(y));
    const f32 fx = smootherstep(x - static_cast<f32>(x0));
    const f32 fy = smootherstep(y - static_cast<f32>(y0));
    const f32 v00 = hash01(x0, y0, seed), v10 = hash01(x0 + 1, y0, seed);
    const f32 v01 = hash01(x0, y0 + 1, seed), v11 = hash01(x0 + 1, y0 + 1, seed);
    return lerp(lerp(v00, v10, fx), lerp(v01, v11, fx), fy);
}

// Fraktales Rauschen, Ergebnis grob [0,1]
f32 fbm(f32 x, f32 y, u32 seed, int octaves) {
    f32 sum = 0.f, amp = 0.5f, freq = 1.f, norm = 0.f;
    for (int i = 0; i < octaves; ++i) {
        sum += valueNoise(x * freq, y * freq, seed + static_cast<u32>(i) * 101u) * amp;
        norm += amp;
        amp *= 0.5f;
        freq *= 2.f;
    }
    return sum / norm;
}

} // namespace

void generateWorld(World& w, const MapGenConfig& cfg) {
    w.size = cfg.size;
    w.tiles.assign(static_cast<usize>(cfg.size.x) * cfg.size.y, Tile{});
    w.islands.clear();
    w.buildings.assign(1, Building{}); // Slot 0 reserviert
    // Karren und Schiffe gehoeren zur alten Welt: ihre Handles wuerden sonst in die *neue* buildings-Liste
    // zeigen und dort auf lebende Gebaeude treffen. generateWorld liefert eine frische Welt, keine halbe.
    w.carts.clear();
    w.ships.clear();
    w.freeHead = 0;
    w.tick = 0;
    // Einspieler-Default: Partei 1 ist der Mensch. Mehrspieler-Welten setzen weitere Parteien danach (M14).
    w.players = {};
    w.ai = {};
    w.player(1).kind = PlayerKind::Human;

    const u32 seed = static_cast<u32>(cfg.seed ^ (cfg.seed >> 32));

    for (usize i = 0; i < cfg.islands.size(); ++i) {
        const IslandGenDef& def = cfg.islands[i];
        const u8 id = static_cast<u8>(i + 1);
        const u32 iseed = seed + static_cast<u32>(i) * 7919u;
        const f32 cx = def.center.x * static_cast<f32>(cfg.size.x);
        const f32 cy = def.center.y * static_cast<f32>(cfg.size.y);

        Island isl;
        isl.id = id;
        isl.name = def.name;
        isl.fertilityMask = def.fertilityMask;
        // Startlager gehoert Partei 1 (die Insel-Defs kennen keine Parteien).
        for (const auto& [good, amount] : def.startStock)
            if (good >= 0 && static_cast<usize>(good) < kMaxGoods) isl.city(1).stock[static_cast<usize>(good)] = amount;
        i32 minX = cfg.size.x, minY = cfg.size.y, maxX = -1, maxY = -1;

        const i32 reach = static_cast<i32>(def.radius * 1.6f) + 2;
        const i32 x0 = std::max(1, static_cast<i32>(cx) - reach), x1 = std::min(cfg.size.x - 2, static_cast<i32>(cx) + reach);
        const i32 y0 = std::max(1, static_cast<i32>(cy) - reach), y1 = std::min(cfg.size.y - 2, static_cast<i32>(cy) + reach);
        for (i32 y = y0; y <= y1; ++y) {
            for (i32 x = x0; x <= x1; ++x) {
                Tile& tile = w.at(x, y);
                if (isLand(tile.terrain)) continue; // fruehere Insel gewinnt

                const f32 dx = static_cast<f32>(x) + 0.5f - cx;
                const f32 dy = static_cast<f32>(y) + 0.5f - cy;
                const f32 dist = std::sqrt(dx * dx + dy * dy);
                // Kuestenform: Radius durch grobes Rauschen verbeult
                const f32 coast = fbm(static_cast<f32>(x) * 0.07f, static_cast<f32>(y) * 0.07f, iseed, 3);
                const f32 d = dist / def.radius + (coast - 0.5f) * 0.55f;
                if (d > 1.f) continue;

                Terrain t = Terrain::Grass;
                if (d > 0.86f) {
                    t = Terrain::Beach;
                } else {
                    const f32 relief = fbm(static_cast<f32>(x) * 0.16f, static_cast<f32>(y) * 0.16f, iseed + 500u, 2);
                    const f32 growth = fbm(static_cast<f32>(x) * 0.13f, static_cast<f32>(y) * 0.13f, iseed + 900u, 2);
                    if (d < 0.45f && relief > cfg.mountainThreshold) t = Terrain::Mountain;
                    else if (growth > cfg.forestThreshold) t = Terrain::Forest;
                }
                tile.terrain = t;
                tile.island = id;
                ++isl.landTiles;
                minX = std::min(minX, x); maxX = std::max(maxX, x);
                minY = std::min(minY, y); maxY = std::max(maxY, y);
            }
        }
        isl.bbox = IRect{minX, minY, maxX >= minX ? maxX - minX + 1 : 0, maxY >= minY ? maxY - minY + 1 : 0};
        w.islands.push_back(std::move(isl));
        log::info("mapgen: Insel {} '{}' — {} Land-Tiles, bbox {}x{}", id, def.name, w.islands.back().landTiles,
                  w.islands.back().bbox.w, w.islands.back().bbox.h);
    }

    // Flachwasser: bis zu 3 Tiles von Land entfernt (Multi-Source-BFS)
    std::queue<IVec2> frontier;
    std::vector<u8> depth(w.tiles.size(), 255);
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x)
            if (isLand(w.at(x, y).terrain)) {
                depth[static_cast<usize>(y) * w.size.x + x] = 0;
                frontier.push({x, y});
            }
    while (!frontier.empty()) {
        const IVec2 p = frontier.front();
        frontier.pop();
        const u8 d = depth[static_cast<usize>(p.y) * w.size.x + p.x];
        if (d >= 3) continue;
        const IVec2 neighbors[4] = {{p.x + 1, p.y}, {p.x - 1, p.y}, {p.x, p.y + 1}, {p.x, p.y - 1}};
        for (const IVec2 n : neighbors) {
            if (!w.inBounds(n.x, n.y)) continue;
            u8& nd = depth[static_cast<usize>(n.y) * w.size.x + n.x];
            if (nd != 255) continue;
            nd = d + 1;
            Tile& t = w.at(n.x, n.y);
            if (t.terrain == Terrain::DeepWater) t.terrain = Terrain::Water;
            frontier.push(n);
        }
    }
}

} // namespace anno::sim
