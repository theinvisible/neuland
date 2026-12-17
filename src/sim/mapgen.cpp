#include "sim/mapgen.h"

#include "core/log.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <queue>
#include <vector>

namespace neuland::sim {

namespace {

// Lattice-Hash -> [0,1)
f32 hash01(i32 x, i32 y, u32 seed) {
    u32 h = static_cast<u32>(x) * 374761393u + static_cast<u32>(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return static_cast<f32>(h & 0xFFFFFF) / static_cast<f32>(0x1000000);
}

f32 smootherstep(f32 t) { return t * t * (3.f - 2.f * t); }

// Value noise with bilinear interpolation
f32 valueNoise(f32 x, f32 y, u32 seed) {
    const i32 x0 = static_cast<i32>(std::floor(x)), y0 = static_cast<i32>(std::floor(y));
    const f32 fx = smootherstep(x - static_cast<f32>(x0));
    const f32 fy = smootherstep(y - static_cast<f32>(y0));
    const f32 v00 = hash01(x0, y0, seed), v10 = hash01(x0 + 1, y0, seed);
    const f32 v01 = hash01(x0, y0 + 1, seed), v11 = hash01(x0 + 1, y0 + 1, seed);
    return lerp(lerp(v00, v10, fx), lerp(v01, v11, fx), fy);
}

// Fractal noise, result roughly [0,1]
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

// The mountain range of an island (Devlog 076): a winding ridge through its middle with a few spurs branching off, wide in
// places and tapering towards its ends. One range instead of scattered patches: it leaves the plains whole, and its foot is
// long enough to build mines along it. A tile belongs to it if it is closer to the ridge than the range is wide there.
// Everything comes from the lattice hash (no RNG) and from + - * / sqrt alone: sin/cos may differ between platforms.
class MountainRange {
public:
    MountainRange(const MapGenConfig& cfg, const IslandGenDef& def, u32 iseed, Vec2 center) : seed_(iseed + 2100u) {
        if (cfg.rangeLength <= 0.f || cfg.rangeWidth <= 0.f) return;
        const f32 r = def.radius;
        // Direction: the first random point that lies well inside the unit circle
        Vec2 dir{1.f, 0.f};
        for (i32 k = 0; k < 16; ++k) {
            const Vec2 v{hash01(k, 0, seed_) * 2.f - 1.f, hash01(k, 1, seed_) * 2.f - 1.f};
            const f32 l = std::sqrt(v.x * v.x + v.y * v.y);
            if (l < 0.3f || l > 1.f) continue;
            dir = {v.x / l, v.y / l};
            break;
        }
        const Vec2 across{-dir.y, dir.x};
        const f32 half = 0.5f * cfg.rangeLength * r, width = cfg.rangeWidth * r;
        const i32 n = std::max(4, static_cast<i32>(half * 4.f)); // two samples per tile
        auto bend = [&](f32 s) { return r * 0.62f * (fbm(s * 1.3f + 8.f, 0.5f, seed_ + 11u, 2) - 0.5f); };
        // Off the centre, towards one side: so one large plain remains, instead of two halves that are both too small for a town.
        const f32 aside = (hash01(1, 2, seed_) < 0.5f ? -1.f : 1.f) * cfg.rangeAside * r;
        auto ridge = [&](f32 s) { return center + dir * (s * half) + across * (aside + bend(s)); };
        for (i32 i = 0; i <= n; ++i) {
            const f32 s = static_cast<f32>(i) / static_cast<f32>(n) * 2.f - 1.f;
            const f32 taper = std::sqrt(1.f - 0.9f * s * s);
            add(ridge(s), std::max(kThinnest, width * taper * (0.55f + 0.9f * valueNoise(s * 3.f + 20.f, 0.5f, seed_ + 23u))));
        }
        // Spurs: to alternating sides, leaning towards the near end of the range
        const i32 spurs = std::max(2, static_cast<i32>(r * 0.1f));
        const f32 firstSide = hash01(2, 2, seed_) < 0.5f ? -1.f : 1.f;
        for (i32 k = 0; k < spurs; ++k) {
            const f32 s = -0.7f + 1.4f * (static_cast<f32>(k) + 0.2f + 0.6f * hash01(k, 3, seed_)) / static_cast<f32>(spurs);
            const Vec2 from = ridge(s), to = across * ((k & 1) ? -firstSide : firstSide) + dir * (s * 1.2f);
            const f32 len = r * (0.24f + 0.16f * hash01(k, 4, seed_));
            const i32 m = std::max(2, static_cast<i32>(len * 2.f));
            for (i32 i = 1; i <= m; ++i) {
                const f32 t = static_cast<f32>(i) / static_cast<f32>(m);
                add(from + to * (t * len), std::max(kThinnest, width * (0.7f - 0.4f * t)));
            }
        }
    }
    bool contains(f32 x, f32 y) const {
        const f32 ragged = 1.8f * (fbm(x * 0.33f, y * 0.33f, seed_ + 37u, 2) - 0.5f); // the foot strays by up to a tile
        for (const Sample& s : samples_) {
            const f32 dx = x - s.at.x, dy = y - s.at.y, w = std::max(s.width + ragged, kThinnest);
            if (dx * dx + dy * dy < w * w) return true;
        }
        return false;
    }

private:
    static constexpr f32 kThinnest = 1.2f; // half width: with it the range never tears apart
    struct Sample {
        Vec2 at;
        f32 width;
    };
    void add(Vec2 at, f32 width) { samples_.push_back({at, width}); }
    u32 seed_;
    std::vector<Sample> samples_;
};

constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

// Rivers (Devlog 029). No height field, no hydrology: a river is a deterministic descent from the mountains outwards. Its
// source is a mountain tile of the island (river 0: the highest relief noise; further ones: as far as possible from the sources
// so far). At each step the course picks, among the four neighbours whose radial distance to the middle of the island strictly
// grows (there is always at least one — it terminates), the one with the smallest meander noise, and ends at the water (mouth), at
// an existing river (tributary) or at the edge of the island. Everything up to the last mountain tile of the course stays as
// it is (the source), all after it becomes River; the lower half is widened by one tile to a fixed side (river k even: left,
// odd: right). All from the lattice hash, no RNG — the same seed gives the same rivers. If the island has no mountain, a 3x3
// massif appears at the inner place with the highest relief ("rivers spring from a mountain").
void carveRivers(World& w, const IslandGenDef& def, u8 id, u32 iseed, f32 cx, f32 cy, IRect box) {
    if (def.rivers <= 0) return;
    auto relief = [&](IVec2 p) { return fbm(static_cast<f32>(p.x) * 0.16f, static_cast<f32>(p.y) * 0.16f, iseed + 500u, 2); };
    auto radial = [&](IVec2 p) {
        const f32 dx = static_cast<f32>(p.x) + 0.5f - cx, dy = static_cast<f32>(p.y) + 0.5f - cy;
        return std::sqrt(dx * dx + dy * dy) / def.radius;
    };
    auto ownLand = [&](IVec2 p) { return w.inBounds(p.x, p.y) && w.at(p.x, p.y).island == id && isLand(w.at(p.x, p.y).terrain); };
    std::vector<IVec2> sources;
    std::vector<IVec2> path;
    for (i32 k = 0; k < def.rivers; ++k) {
        // Source
        IVec2 src{-1, -1};
        f32 bestRelief = -1.f;
        i32 bestDist = -1;
        for (i32 y = box.y; y < box.bottom(); ++y)
            for (i32 x = box.x; x < box.right(); ++x) {
                const IVec2 p{x, y};
                if (w.at(x, y).island != id || w.at(x, y).terrain != Terrain::Mountain) continue;
                i32 dist = 0;
                if (k > 0) {
                    dist = 1 << 20;
                    for (const IVec2 s : sources) dist = std::min(dist, std::max(std::abs(p.x - s.x), std::abs(p.y - s.y)));
                }
                const f32 r = relief(p);
                if (dist > bestDist || (dist == bestDist && r > bestRelief)) { // tie: row order (the first one wins)
                    src = p;
                    bestDist = dist;
                    bestRelief = r;
                }
            }
        if (src.x >= 0 && k > 0 && bestDist < 3) { // only one mountain: the second river would find the same source
            log::info("mapgen: Insel {} '{}' — kein zweiter Berg fuer Fluss {}", id, def.name, k);
            break;
        }
        if (src.x < 0) {
            // No mountain: the inner place with the highest relief becomes a small massif
            for (i32 y = box.y; y < box.bottom(); ++y)
                for (i32 x = box.x; x < box.right(); ++x) {
                    const IVec2 p{x, y};
                    const Tile& t = w.at(x, y);
                    if (t.island != id || (t.terrain != Terrain::Grass && t.terrain != Terrain::Forest) || radial(p) >= 0.45f) continue;
                    const f32 r = relief(p);
                    if (r > bestRelief) {
                        src = p;
                        bestRelief = r;
                    }
                }
            if (src.x < 0) {
                log::warn("mapgen: Insel {} '{}' — kein Platz fuer eine Flussquelle", id, def.name);
                return;
            }
            for (i32 dy = -1; dy <= 1; ++dy)
                for (i32 dx = -1; dx <= 1; ++dx) {
                    const IVec2 q{src.x + dx, src.y + dy};
                    if (!ownLand(q)) continue;
                    Tile& t = w.at(q.x, q.y);
                    if (t.terrain == Terrain::Grass || t.terrain == Terrain::Forest) t.terrain = Terrain::Mountain;
                }
        }
        sources.push_back(src);

        // Course
        path.assign(1, src);
        IVec2 cur = src;
        f32 curR = radial(cur);
        bool mouth = false, down = false; // down = the path has left the mountains
        IVec2 end = src;
        const u32 mseed = iseed + 1300u + static_cast<u32>(k) * 31u;
        for (i32 step = 0; step < w.size.x + w.size.y; ++step) {
            IVec2 next{-1, -1};
            f32 bestM = 3.f;
            for (const IVec2 d : kN4) {
                const IVec2 p = cur + d;
                if (!w.inBounds(p.x, p.y) || radial(p) <= curR) continue;
                if (std::find(path.begin(), path.end(), p) != path.end()) continue;
                // Once down, a river keeps away from the mountains if it can: that makes it long.
                const f32 m = fbm(static_cast<f32>(p.x) * 0.11f, static_cast<f32>(p.y) * 0.11f, mseed, 2) +
                              (down && w.at(p.x, p.y).terrain == Terrain::Mountain ? 1.f : 0.f);
                if (m < bestM) {
                    bestM = m;
                    next = p;
                }
            }
            if (next.x < 0) break;
            const Tile& t = w.at(next.x, next.y);
            if (isWater(t.terrain) || t.terrain == Terrain::River) { // mouth or tributary
                mouth = true;
                end = next;
                break;
            }
            if (t.island != id) break; // edge of the island (another one borders on it)
            path.push_back(next);
            down |= t.terrain != Terrain::Mountain;
            cur = next;
            curR = radial(cur);
        }

        // The river springs where its course leaves the mountains for good: it never cuts a range in two (Devlog 076).
        usize first = path.size();
        while (first > 0 && w.at(path[first - 1].x, path[first - 1].y).terrain != Terrain::Mountain) --first;
        const usize n = path.size() - first;
        if (n == 0) {
            log::warn("mapgen: Insel {} '{}' — Fluss {} findet kein Land unter dem Berg", id, def.name, k);
            continue;
        }
        u32 tiles = 0;
        for (usize i = first; i < path.size(); ++i) {
            w.at(path[i].x, path[i].y).terrain = Terrain::River;
            ++tiles;
            if (i - first >= n / 2 && i > 0) { // lower course: one tile wider, fixed side
                const IVec2 dir = path[i] - path[i - 1];
                const IVec2 side = (k % 2 == 0) ? IVec2{-dir.y, dir.x} : IVec2{dir.y, -dir.x};
                const IVec2 q = path[i] + side;
                if (ownLand(q)) {
                    Tile& t = w.at(q.x, q.y);
                    if (t.terrain != Terrain::Mountain && t.terrain != Terrain::River) {
                        t.terrain = Terrain::River;
                        ++tiles;
                    }
                }
            }
        }
        log::info("mapgen: Fluss {} auf '{}' — {} Tiles, Quelle {}/{}, {} {}/{}", k, def.name, tiles, src.x, src.y,
                  mouth ? "Muendung" : "Ende", end.x, end.y);
    }
}

} // namespace

void generateWorld(World& w, const MapGenConfig& cfg) {
    w.size = cfg.size;
    w.tiles.assign(static_cast<usize>(cfg.size.x) * cfg.size.y, Tile{});
    w.islands.clear();
    w.deposits.clear();
    w.buildings.assign(1, Building{}); // slot 0 is reserved
    // Carts and ships belong to the old world: their handles would point into the *new* list of buildings and meet living
    // ones there. generateWorld delivers a fresh world, not half of one.
    w.carts.clear();
    w.ships.clear();
    w.freeHead = 0;
    w.tick = 0;
    // Single-player default: party 1 is the human. Multiplayer worlds add further parties afterwards (M14).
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
        isl.fertilityMask = def.fertilityMask; // since M20 setupMatch (sim/match.h) gives each party its starting stock
        i32 minX = cfg.size.x, minY = cfg.size.y, maxX = -1, maxY = -1;

        const MountainRange range(cfg, def, iseed, {cx, cy});
        const i32 reach = static_cast<i32>(def.radius * 1.6f) + 2;
        const i32 x0 = std::max(1, static_cast<i32>(cx) - reach), x1 = std::min(cfg.size.x - 2, static_cast<i32>(cx) + reach);
        const i32 y0 = std::max(1, static_cast<i32>(cy) - reach), y1 = std::min(cfg.size.y - 2, static_cast<i32>(cy) + reach);
        for (i32 y = y0; y <= y1; ++y) {
            for (i32 x = x0; x <= x1; ++x) {
                Tile& tile = w.at(x, y);
                if (isLand(tile.terrain)) continue; // the earlier island wins

                const f32 dx = static_cast<f32>(x) + 0.5f - cx;
                const f32 dy = static_cast<f32>(y) + 0.5f - cy;
                const f32 dist = std::sqrt(dx * dx + dy * dy);
                // Shape of the coast: the radius dented by coarse noise
                const f32 coast = fbm(static_cast<f32>(x) * 0.07f, static_cast<f32>(y) * 0.07f, iseed, 3);
                const f32 d = dist / def.radius + (coast - 0.5f) * 0.55f;
                if (d > 1.f) continue;

                Terrain t = Terrain::Grass;
                if (d > 0.86f) {
                    t = Terrain::Beach;
                } else {
                    const f32 growth = fbm(static_cast<f32>(x) * 0.13f, static_cast<f32>(y) * 0.13f, iseed + 900u, 2);
                    if (d < 0.76f && range.contains(static_cast<f32>(x) + 0.5f, static_cast<f32>(y) + 0.5f)) t = Terrain::Mountain;
                    else if (growth > cfg.forestThreshold) t = Terrain::Forest;
                }
                tile.terrain = t;
                tile.island = id;
                ++isl.landTiles;
                minX = std::min(minX, x); maxX = std::max(maxX, x);
                minY = std::min(minY, y); maxY = std::max(maxY, y);
            }
        }
        carveRivers(w, def, id, iseed, cx, cy, IRect{x0, y0, x1 - x0 + 1, y1 - y0 + 1}); // rivers (Devlog 029)
        isl.bbox = IRect{minX, minY, maxX >= minX ? maxX - minX + 1 : 0, maxY >= minY ? maxY - minY + 1 : 0};
        w.islands.push_back(std::move(isl));
        log::info("mapgen: Insel {} '{}' — {} Land-Tiles, bbox {}x{}", id, def.name, w.islands.back().landTiles,
                  w.islands.back().bbox.w, w.islands.back().bbox.h);
    }

    // Shallow water: up to 3 tiles from land (multi-source BFS)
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

    placeDeposits(w, cfg.deposits); // last: it reads the finished terrain and changes none of it
}

} // namespace neuland::sim
