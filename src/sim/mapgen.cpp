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

constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

// Fluesse (Devlog 029). Kein Hoehenfeld, keine Hydrologie: ein Fluss ist ein deterministischer Abstieg vom Berg nach
// aussen. Quelle ist ein Berg-Tile der Insel (Fluss 0: hoechstes Relief — dasselbe Rauschen, das die Berge gesetzt hat;
// weitere: moeglichst weit weg von den bisherigen Quellen). Der Lauf waehlt in jedem Schritt unter den vier Nachbarn, deren
// radialer Abstand zum Inselzentrum strikt waechst (davon gibt es immer mindestens einen — Terminierung), den mit dem
// kleinsten Maeander-Rauschwert, und endet am Wasser (Muendung), an einem bestehenden Fluss (Zufluss) oder am Inselrand.
// Der fuehrende Berg-Abschnitt bleibt Berg (die Quelle), alles danach wird River; die untere Haelfte des Laufs wird um
// ein Tile zur festen Flussseite verbreitert (Fluss k gerade: links, ungerade: rechts). Alles ueber lattice-hash, kein
// RNG — derselbe Seed liefert dieselben Fluesse. Hat die Insel keinen Berg, entsteht an der reliefhoechsten Innenstelle
// ein 3x3-Massiv als Quelle ("Fluesse entspringen einem Berg").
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
        // Quelle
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
                if (dist > bestDist || (dist == bestDist && r > bestRelief)) { // Tie: Zeilenordnung (erstes gewinnt)
                    src = p;
                    bestDist = dist;
                    bestRelief = r;
                }
            }
        if (src.x >= 0 && k > 0 && bestDist < 3) { // nur ein Berg: zweiter Fluss faende dieselbe Quelle
            log::info("mapgen: Insel {} '{}' — kein zweiter Berg fuer Fluss {}", id, def.name, k);
            break;
        }
        if (src.x < 0) {
            // Kein Berg: reliefhoechste Innenstelle wird ein kleines Massiv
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

        // Lauf
        path.assign(1, src);
        IVec2 cur = src;
        f32 curR = radial(cur);
        bool mouth = false;
        IVec2 end = src;
        const u32 mseed = iseed + 1300u + static_cast<u32>(k) * 31u;
        for (i32 step = 0; step < w.size.x + w.size.y; ++step) {
            IVec2 next{-1, -1};
            f32 bestM = 2.f;
            for (const IVec2 d : kN4) {
                const IVec2 p = cur + d;
                if (!w.inBounds(p.x, p.y) || radial(p) <= curR) continue;
                if (std::find(path.begin(), path.end(), p) != path.end()) continue;
                const f32 m = fbm(static_cast<f32>(p.x) * 0.11f, static_cast<f32>(p.y) * 0.11f, mseed, 2);
                if (m < bestM) {
                    bestM = m;
                    next = p;
                }
            }
            if (next.x < 0) break;
            const Tile& t = w.at(next.x, next.y);
            if (isWater(t.terrain) || t.terrain == Terrain::River) { // Muendung oder Zufluss
                mouth = true;
                end = next;
                break;
            }
            if (t.island != id) break; // Inselrand (andere Insel grenzt an)
            path.push_back(next);
            cur = next;
            curR = radial(cur);
        }

        // Eintragen: fuehrender Berg-Abschnitt bleibt Quelle
        usize first = 0;
        while (first < path.size() && w.at(path[first].x, path[first].y).terrain == Terrain::Mountain) ++first;
        const usize n = path.size() - first;
        if (n == 0) {
            log::warn("mapgen: Insel {} '{}' — Fluss {} findet kein Land unter dem Berg", id, def.name, k);
            continue;
        }
        u32 tiles = 0;
        for (usize i = first; i < path.size(); ++i) {
            w.at(path[i].x, path[i].y).terrain = Terrain::River;
            ++tiles;
            if (i - first >= n / 2 && i > 0) { // Unterlauf: ein Tile breiter, feste Seite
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
        isl.fertilityMask = def.fertilityMask; // das Startlager vergibt seit M20 setupMatch (sim/match.h) je Partei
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
        carveRivers(w, def, id, iseed, cx, cy, IRect{x0, y0, x1 - x0 + 1, y1 - y0 + 1}); // Fluesse (Devlog 029)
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

} // namespace neuland::sim
