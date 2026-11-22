#include "game/terrain3d.h"

#include "sim/roads.h"

#include <algorithm>
#include <cmath>

namespace neuland::terrain3d {

namespace {

using sim::Terrain;

constexpr i32 kN = kFine;
constexpr f32 kInvN = 1.f / static_cast<f32>(kFine);
static_assert(kFine >= 2 && kFine % 2 == 0, "die Kachelmitte muss ein Knoten des feinen Rasters sein");

// Deterministischer Hash einer Tile-Koordinate -> [0, 1). Nur Darstellung (Farbrauschen, Baumstellung, Gipfelhoehe);
// mit dem Sim-RNG hat das nichts zu tun.
f32 hash01(i32 x, i32 y, u32 salt) {
    u32 h = static_cast<u32>(x) * 0x9E3779B1u ^ static_cast<u32>(y) * 0x85EBCA77u ^ salt * 0xC2B2AE3Du;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return static_cast<f32>(h >> 8) * (1.f / 16777216.f);
}

Terrain terrainAt(const sim::World& w, i32 x, i32 y) { return w.inBounds(x, y) ? w.at(x, y).terrain : Terrain::DeepWater; }

// Was fuer die Form zaehlt: Land oder eine der drei Arten Wasser.
enum class Kind : u8 { Land, Shallow, Deep, River };
Kind kindOf(Terrain t) {
    switch (t) {
    case Terrain::DeepWater: return Kind::Deep;
    case Terrain::Water: return Kind::Shallow;
    case Terrain::River: return Kind::River;
    default: return Kind::Land;
    }
}
Kind kindAt(const sim::World& w, i32 x, i32 y) { return kindOf(terrainAt(w, x, y)); }
// Bodentiefe, auf die das Profil unter einer Kachelmitte zulaeuft. Land zaehlt als flaches Wasser: der Boden vor
// einer Kueste ist flach, auch wenn dahinter gleich Tiefsee liegt.
f32 floorOf(Kind k) { return k == Kind::Deep ? kDeepY : (k == Kind::River ? kRiverY : kShallowY); }

// Fein vernetzt wird, wo in der 3x3-Umgebung mehr als eine Art vorkommt — dort ist das Feld nicht eben.
bool fineTile(const sim::World& w, i32 tx, i32 ty) {
    const Kind k = kindAt(w, tx, ty);
    for (i32 dy = -1; dy <= 1; ++dy)
        for (i32 dx = -1; dx <= 1; ++dx)
            if (kindAt(w, tx + dx, ty + dy) != k) return true;
    return false;
}

constexpr u32 kBase[sim::kTerrainCount] = {
    kSeaFloorColor,            // DeepWater: derselbe Sandboden wie im Flachen, die Tiefe faerbt ihn im Shader (mesh.frag)
    kSeaFloorColor,            // Water
    gfx::rgb3(226, 208, 150),  // Beach
    gfx::rgb3(104, 158, 72),   // Grass
    gfx::rgb3(70, 118, 58),    // Forest (Boden)
    gfx::rgb3(138, 132, 124),  // Mountain
    gfx::rgb3(160, 156, 124),  // River (Bett)
};
constexpr u32 kRoadColor = gfx::rgb3(176, 152, 112);
constexpr u32 kBridgeColor = gfx::rgb3(146, 108, 70);
constexpr u32 kSnowColor = gfx::rgb3(236, 236, 240);

u32 baseColor(const sim::World& w, i32 x, i32 y) {
    const Terrain t = terrainAt(w, x, y);
    const u32 c = kBase[static_cast<usize>(t)];
    // Leichtes Helligkeitsrauschen je Kachel bricht die Flaechen auf; Wasserboden bleibt ruhig.
    if (t == Terrain::Grass || t == Terrain::Forest || t == Terrain::Mountain) return gfx::scaleRgb(c, 0.94f + 0.12f * hash01(x, y, 1));
    return c;
}

// Welche der vier Gelaende-Schichten eine Kachel traegt: 0 Gras, 1 Sand, 2 Fels, 3 Waldboden.
int splatLayer(Terrain t) {
    switch (t) {
    case Terrain::Grass: return 0;
    case Terrain::Mountain: return 2;
    case Terrain::Forest: return 3;
    default: return 1; // Strand, Flussbett, Meeresboden
    }
}

// --- Relief: Vorberge und Berge ueber dem ebenen Land -------------------------------------------------------------
// Ecke (cx, cy) ist die gemeinsame Ecke der Kacheln (cx-1, cy-1), (cx, cy-1), (cx-1, cy), (cx, cy). Beruehrt sie
// Wasser, bleibt sie unten — die Form der Kueste macht das Profil, nicht das Relief.
f32 cornerRelief(const sim::World& w, i32 cx, i32 cy) {
    int mountain = 0;
    for (int k = 0; k < 4; ++k) {
        const Terrain t = terrainAt(w, cx - 1 + (k & 1), cy - 1 + (k >> 1));
        if (kindOf(t) != Kind::Land) return 0.f;
        mountain += t == Terrain::Mountain;
    }
    constexpr f32 kFoot[4] = {0.f, 0.12f, 0.30f, 0.55f}; // Vorberge: je mehr Bergkacheln an der Ecke, desto hoeher
    if (mountain == 4) return 0.95f + 0.5f * hash01(cx, cy, 2);
    return kFoot[mountain];
}

struct Fan { // vier Ecken (0,0), (1,0), (1,1), (0,1) und die Mitte
    f32 corner[4];
    f32 center;
};
Fan reliefFan(const sim::World& w, i32 tx, i32 ty) {
    Fan f;
    f.corner[0] = cornerRelief(w, tx, ty);
    f.corner[1] = cornerRelief(w, tx + 1, ty);
    f.corner[2] = cornerRelief(w, tx + 1, ty + 1);
    f.corner[3] = cornerRelief(w, tx, ty + 1);
    f.center = (f.corner[0] + f.corner[1] + f.corner[2] + f.corner[3]) * 0.25f;
    if (terrainAt(w, tx, ty) == Terrain::Mountain) f.center += 0.45f + 0.6f * hash01(tx, ty, 3); // der Gipfel
    return f;
}
// Hoehe im Faecher an der lokalen Stelle (lx, lz) in [0, 1]^2.
f32 fanAt(const f32 corner[4], f32 center, f32 lx, f32 lz) {
    const f32 dx = lx - 0.5f, dz = lz - 0.5f;
    const f32 ax = std::abs(dx), az = std::abs(dz);
    // u = Anteil des Wegs Mitte -> Kante, t = Lage entlang der Kante zwischen deren beiden Ecken a und b.
    f32 u, t, a, b;
    if (ax >= az) {
        u = ax * 2.f;
        t = u > 1e-6f ? dz / u + 0.5f : 0.5f;
        if (dx >= 0) { a = corner[1]; b = corner[2]; } // Kante x = 1: (1,0) -> (1,1)
        else         { a = corner[0]; b = corner[3]; } // Kante x = 0: (0,0) -> (0,1)
    } else {
        u = az * 2.f;
        t = dx / u + 0.5f;
        if (dz >= 0) { a = corner[3]; b = corner[2]; } // Kante z = 1: (0,1) -> (1,1)
        else         { a = corner[0]; b = corner[1]; } // Kante z = 0: (0,0) -> (1,0)
    }
    // Als gewichtete Summe statt "Mitte + Differenz": an Ecke und Kante kommt so exakt der Eckwert heraus.
    return (1.f - u) * center + u * ((1.f - t) * a + t * b);
}

// --- Das Feld: Landanteil und Bodentiefe, bilinear zwischen den Kachelmitten --------------------------------------
// Die vier Kacheln, zwischen deren Mitten der Punkt liegt, und seine Lage dazwischen.
struct Cell {
    i32 x0, y0;
    f32 fx, fz;
};
Cell cellAt(f32 x, f32 z) {
    const f32 u = x - 0.5f, v = z - 0.5f;
    const f32 fu = std::floor(u), fv = std::floor(v);
    return {static_cast<i32>(fu), static_cast<i32>(fv), u - fu, v - fv};
}
f32 bilerp(f32 v00, f32 v10, f32 v01, f32 v11, f32 fx, f32 fz) {
    const f32 a = v00 + (v10 - v00) * fx, b = v01 + (v11 - v01) * fx;
    return a + (b - a) * fz;
}

// Hoehe aus Landanteil, Bodentiefe und Relief. Bei Landanteil 1 kommt exakt das Relief heraus, bei 0 exakt die
// Bodentiefe — darauf verlassen sich die einfachen Kacheln (sie rechnen dieses Profil nur an Ecken und Mitte).
f32 profile(f32 land, f32 floor, f32 relief) {
    if (land >= 0.5f) {
        const f32 t = std::min((land - 0.5f) / (kPlateau - 0.5f), 1.f);
        const f32 s = t * t * (3.f - 2.f * t);
        return kWaterY + (0.f - kWaterY) * s + relief * s; // Strand: von der Wasserlinie hinauf aufs ebene Land
    }
    return floor + (kWaterY - floor) * (land * 2.f); // Meeresboden: von der Tiefe der Wasserkacheln hinauf zur Wasserlinie
}

// --- Knoten des weltweiten feinen Rasters (kFine je Kachel). Alles haengt nur am Knoten: wer denselben Punkt von
// zwei Kacheln aus fragt, bekommt dieselben Bits. ------------------------------------------------------------------
i32 floorDiv(i32 a, i32 b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

f32 nodeRelief(const sim::World& w, i32 gi, i32 gj) {
    const i32 tx = floorDiv(gi, kN), ty = floorDiv(gj, kN);
    const i32 i = gi - tx * kN, j = gj - ty * kN;
    if (i == 0 && j == 0) return cornerRelief(w, tx, ty);
    // Auf einer Kachelkante: zwischen ihren beiden Ecken, immer von der kleineren Koordinate aus gerechnet.
    if (i == 0) {
        const f32 a = cornerRelief(w, tx, ty), b = cornerRelief(w, tx, ty + 1);
        return a + (b - a) * (static_cast<f32>(j) * kInvN);
    }
    if (j == 0) {
        const f32 a = cornerRelief(w, tx, ty), b = cornerRelief(w, tx + 1, ty);
        return a + (b - a) * (static_cast<f32>(i) * kInvN);
    }
    const Fan f = reliefFan(w, tx, ty);
    return fanAt(f.corner, f.center, static_cast<f32>(i) * kInvN, static_cast<f32>(j) * kInvN);
}

f32 nodeHeight(const sim::World& w, i32 gi, i32 gj) {
    const Cell c = cellAt(static_cast<f32>(gi) * kInvN, static_cast<f32>(gj) * kInvN);
    const Kind k00 = kindAt(w, c.x0, c.y0), k10 = kindAt(w, c.x0 + 1, c.y0), k01 = kindAt(w, c.x0, c.y0 + 1), k11 = kindAt(w, c.x0 + 1, c.y0 + 1);
    auto land = [](Kind k) { return k == Kind::Land ? 1.f : 0.f; };
    const f32 l = bilerp(land(k00), land(k10), land(k01), land(k11), c.fx, c.fz);
    const f32 fl = bilerp(floorOf(k00), floorOf(k10), floorOf(k01), floorOf(k11), c.fx, c.fz);
    // Das Relief nur holen, wo es zaehlt (unter der Uferlinie traegt es nichts bei).
    return profile(l, fl, l > 0.5f ? nodeRelief(w, gi, gj) : 0.f);
}

// Farbe und Gewichte der Gelaende-Schichten an einem Knoten: dieselbe Interpolation zwischen den Kachelmitten wie
// der Landanteil. An einer Kachelecke ist das das Mittel der vier Kacheln, in der Mitte die Kachel selbst.
struct Look {
    u32 color;
    u32 mat;
};
Look nodeLook(const sim::World& w, i32 gi, i32 gj) {
    const Cell c = cellAt(static_cast<f32>(gi) * kInvN, static_cast<f32>(gj) * kInvN);
    const f32 wt[4] = {(1.f - c.fx) * (1.f - c.fz), c.fx * (1.f - c.fz), (1.f - c.fx) * c.fz, c.fx * c.fz};
    f32 r = 0.f, g = 0.f, b = 0.f, layer[4] = {0.f, 0.f, 0.f, 0.f};
    for (int k = 0; k < 4; ++k) {
        if (wt[k] <= 0.f) continue;
        const i32 x = c.x0 + (k & 1), y = c.y0 + (k >> 1);
        const u32 col = baseColor(w, x, y);
        r += wt[k] * static_cast<f32>(col & 0xFF);
        g += wt[k] * static_cast<f32>((col >> 8) & 0xFF);
        b += wt[k] * static_cast<f32>((col >> 16) & 0xFF);
        layer[splatLayer(terrainAt(w, x, y))] += wt[k];
    }
    auto byte = [](f32 v) { return static_cast<u32>(std::clamp(v + 0.5f, 0.f, 255.f)); };
    return {gfx::rgb3(static_cast<u8>(byte(r)), static_cast<u8>(byte(g)), static_cast<u8>(byte(b))),
            gfx::matSplat(byte(layer[1] * 255.f), byte(layer[2] * 255.f), byte(layer[3] * 255.f))};
}

// Die beiden Dreiecke eines Felds des feinen Rasters, in der Reihenfolge der Ecken 00, 10, 11, 01 (Index 0..3).
struct CellTris {
    int a[3], b[3];
};
constexpr CellTris cellTris(f32 h00, f32 h10, f32 h11, f32 h01) {
    return splitsMainDiagonal(h00, h10, h11, h01) ? CellTris{{0, 1, 2}, {0, 2, 3}} : CellTris{{0, 1, 3}, {1, 2, 3}};
}

} // namespace

TileSurface tileSurface(const sim::World& w, i32 tx, i32 ty) {
    TileSurface s;
    s.fine = fineTile(w, tx, ty);
    const i32 gx = tx * kN, gy = ty * kN;
    s.corner[0] = nodeHeight(w, gx, gy);
    s.corner[1] = nodeHeight(w, gx + kN, gy);
    s.corner[2] = nodeHeight(w, gx + kN, gy + kN);
    s.corner[3] = nodeHeight(w, gx, gy + kN);
    if (!s.fine) {
        s.center = nodeHeight(w, gx + kN / 2, gy + kN / 2);
        return s;
    }
    for (i32 j = 0; j <= kN; ++j)
        for (i32 i = 0; i <= kN; ++i) s.grid[j * (kN + 1) + i] = nodeHeight(w, gx + i, gy + j);
    s.center = s.grid[(kN / 2) * (kN + 1) + kN / 2];
    return s;
}

f32 heightAt(const TileSurface& s, f32 lx, f32 lz) {
    if (!s.fine) return fanAt(s.corner, s.center, lx, lz);
    const f32 gx = std::clamp(lx, 0.f, 1.f) * static_cast<f32>(kN), gz = std::clamp(lz, 0.f, 1.f) * static_cast<f32>(kN);
    const i32 i = std::min(static_cast<i32>(gx), kN - 1), j = std::min(static_cast<i32>(gz), kN - 1);
    const f32 u = gx - static_cast<f32>(i), v = gz - static_cast<f32>(j);
    const f32 h00 = s.grid[j * (kN + 1) + i], h10 = s.grid[j * (kN + 1) + i + 1];
    const f32 h01 = s.grid[(j + 1) * (kN + 1) + i], h11 = s.grid[(j + 1) * (kN + 1) + i + 1];
    // Gewichte der drei Ecken des Dreiecks (an einem Knoten genau 1 und 0: dort kommt bitgenau der Knotenwert heraus).
    if (splitsMainDiagonal(h00, h10, h11, h01)) // Dreiecke 00-10-11 (u >= v) und 00-11-01
        return u >= v ? (1.f - u) * h00 + (u - v) * h10 + v * h11 : (1.f - v) * h00 + (v - u) * h01 + u * h11;
    // Dreiecke 00-10-01 (u + v <= 1) und 10-11-01
    return u + v <= 1.f ? (1.f - u - v) * h00 + u * h10 + v * h01 : (u + v - 1.f) * h11 + (1.f - v) * h10 + (1.f - u) * h01;
}

f32 groundHeight(const sim::World& w, Vec2 tile) {
    const i32 tx = static_cast<i32>(std::floor(tile.x)), ty = static_cast<i32>(std::floor(tile.y));
    if (!w.inBounds(tx, ty)) return kDeepY;
    return heightAt(tileSurface(w, tx, ty), tile.x - static_cast<f32>(tx), tile.y - static_cast<f32>(ty));
}

f32 walkHeight(const sim::World& w, Vec2 tile) {
    const i32 tx = static_cast<i32>(std::floor(tile.x)), ty = static_cast<i32>(std::floor(tile.y));
    const f32 ground = groundHeight(w, tile);
    if (!w.inBounds(tx, ty) || w.at(tx, ty).roadOwner == 0) return ground + kRoadLift;
    if (sim::isRiver(w.at(tx, ty).terrain)) return kBridgeY + kRoadLift; // auf dem Deck, nicht im Flussbett darunter
    return std::max(ground, 0.f) + kRoadLift;
}

bool rayHit(const sim::World& w, gfx::Vec3 o, gfx::Vec3 d, Vec2& out) {
    if (!(d.y < -1e-6f)) return false;
    // Zwischen der Oberkante alles Gelaendes und der Wasserlinie kann der Strahl Land treffen; faellt er durch,
    // trifft er das Wasser. Er faellt monoton, also ist der erste Dreieckstreffer entlang des Wegs der naechste.
    const f32 t0 = std::max(0.f, (kMaxY - o.y) / d.y), t1 = (kWaterY - o.y) / d.y;
    const gfx::Vec3 end = o + d * t1;
    out = {end.x, end.z};
    if (t1 <= t0) return true; // Auge unter der Wasserlinie: kommt mit den Kameragrenzen nicht vor
    const gfx::Vec3 start = o + d * t0;
    // Gitterdurchlauf (Amanatides/Woo) ueber die Kacheln unter dem Strahlstueck [t0, t1], s = Anteil daran.
    const f32 dx = end.x - start.x, dz = end.z - start.z;
    i32 tx = static_cast<i32>(std::floor(start.x)), tz = static_cast<i32>(std::floor(start.z));
    const i32 ex = static_cast<i32>(std::floor(end.x)), ez = static_cast<i32>(std::floor(end.z));
    const i32 stepX = dx > 0 ? 1 : -1, stepZ = dz > 0 ? 1 : -1;
    const f32 invX = std::abs(dx) > 1e-9f ? 1.f / std::abs(dx) : 1e30f, invZ = std::abs(dz) > 1e-9f ? 1.f / std::abs(dz) : 1e30f;
    f32 sx = (dx > 0 ? static_cast<f32>(tx + 1) - start.x : start.x - static_cast<f32>(tx)) * invX;
    f32 sz = (dz > 0 ? static_cast<f32>(tz + 1) - start.z : start.z - static_cast<f32>(tz)) * invZ;
    for (int guard = 0; guard < 4096; ++guard) {
        if (w.inBounds(tx, tz)) {
            const TileSurface s = tileSurface(w, tx, tz);
            const f32 fx = static_cast<f32>(tx), fz = static_cast<f32>(tz);
            f32 best = t1;
            bool hit = false;
            auto test = [&](gfx::Vec3 a, gfx::Vec3 b, gfx::Vec3 c) {
                f32 t = 0.f;
                if (gfx::rayTriangle(o, d, a, b, c, t) && t >= t0 && t <= best) {
                    best = t;
                    hit = true;
                }
            };
            if (!s.fine) {
                const gfx::Vec3 c{fx + 0.5f, s.center, fz + 0.5f};
                const gfx::Vec3 k[4] = {{fx, s.corner[0], fz}, {fx + 1.f, s.corner[1], fz}, {fx + 1.f, s.corner[2], fz + 1.f}, {fx, s.corner[3], fz + 1.f}};
                for (int e = 0; e < 4; ++e) test(k[e], k[(e + 1) & 3], c);
            } else {
                for (i32 j = 0; j < kN; ++j)
                    for (i32 i = 0; i < kN; ++i) {
                        const f32 x0 = fx + static_cast<f32>(i) * kInvN, x1 = fx + static_cast<f32>(i + 1) * kInvN;
                        const f32 z0 = fz + static_cast<f32>(j) * kInvN, z1 = fz + static_cast<f32>(j + 1) * kInvN;
                        const f32 h00 = s.grid[j * (kN + 1) + i], h10 = s.grid[j * (kN + 1) + i + 1];
                        const f32 h01 = s.grid[(j + 1) * (kN + 1) + i], h11 = s.grid[(j + 1) * (kN + 1) + i + 1];
                        if (std::max(std::max(h00, h10), std::max(h01, h11)) <= kWaterY) continue; // ganz unter Wasser: die Wasserflaeche gewinnt
                        const gfx::Vec3 p[4] = {{x0, h00, z0}, {x1, h10, z0}, {x1, h11, z1}, {x0, h01, z1}};
                        const CellTris tr = cellTris(h00, h10, h11, h01);
                        test(p[tr.a[0]], p[tr.a[1]], p[tr.a[2]]);
                        test(p[tr.b[0]], p[tr.b[1]], p[tr.b[2]]);
                    }
            }
            if (hit) {
                const gfx::Vec3 p = o + d * best;
                out = {p.x, p.z};
                return true;
            }
        }
        if (tx == ex && tz == ez) break;
        if (sx < sz) {
            tx += stepX;
            sx += invX;
        } else {
            tz += stepZ;
            sz += invZ;
        }
    }
    return true; // kein Land im Weg: Wasserflaeche (oder offenes Meer ausserhalb der Karte)
}

u64 chunkHash(const sim::World& w, i32 cx, i32 cy) {
    u64 h = 1469598103934665603ull; // FNV-1a
    constexpr i32 kRim = 2;
    for (i32 y = cy * kChunk - kRim; y < (cy + 1) * kChunk + kRim; ++y)
        for (i32 x = cx * kChunk - kRim; x < (cx + 1) * kChunk + kRim; ++x) {
            u8 v = 0xFF;
            if (w.inBounds(x, y)) {
                const sim::Tile& t = w.at(x, y);
                v = static_cast<u8>(static_cast<u8>(t.terrain) | (t.roadOwner != 0 ? 0x80 : 0));
            }
            h = (h ^ v) * 1099511628211ull;
        }
    return h;
}

void buildChunk(const sim::World& w, i32 cx, i32 cy, gfx::MeshBuilder& out, std::span<const gfx::MeshBuilder> trees, ChunkTextures tex) {
    const i32 x0 = cx * kChunk, y0 = cy * kChunk;
    const i32 x1 = std::min(x0 + kChunk, w.size.x), y1 = std::min(y0 + kChunk, w.size.y);
    if (x0 >= x1 || y0 >= y1 || x0 < 0 || y0 < 0) return;

    // Ein Knoten des feinen Rasters als Vertex.
    auto node = [&](i32 gi, i32 gj, f32 h) {
        const Look l = nodeLook(w, gi, gj);
        out.mat = l.mat;
        return out.v({static_cast<f32>(gi) * kInvN, h, static_cast<f32>(gj) * kInvN}, l.color);
    };

    constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (i32 ty = y0; ty < y1; ++ty)
        for (i32 tx = x0; tx < x1; ++tx) {
            const sim::Tile& tile = w.at(tx, ty);
            const Terrain t = tile.terrain;
            const TileSurface s = tileSurface(w, tx, ty);
            const f32 fx = static_cast<f32>(tx), fz = static_cast<f32>(ty);
            const i32 gx = tx * kN, gy = ty * kN;

            if (s.fine) {
                // Raster aus kFine x kFine Feldern; jedes Feld entlang der flacheren Diagonale geteilt.
                const u32 first = static_cast<u32>(out.verts.size());
                for (i32 j = 0; j <= kN; ++j)
                    for (i32 i = 0; i <= kN; ++i) {
                        const f32 h = s.grid[j * (kN + 1) + i];
                        const u32 v = node(gx + i, gy + j, h);
                        // Schnee nur auf Knoten im Inneren: die am Rand teilt sich die Kachel mit ihren Nachbarn.
                        if (t == Terrain::Mountain && i > 0 && j > 0 && i < kN && j < kN)
                            out.verts[v].color = gfx::mixRgb(out.verts[v].color, kSnowColor, std::clamp((h - 1.45f) / 0.7f, 0.f, 1.f));
                    }
                for (i32 j = 0; j < kN; ++j)
                    for (i32 i = 0; i < kN; ++i) {
                        const u32 q[4] = {first + static_cast<u32>(j * (kN + 1) + i), first + static_cast<u32>(j * (kN + 1) + i + 1),
                                          first + static_cast<u32>((j + 1) * (kN + 1) + i + 1), first + static_cast<u32>((j + 1) * (kN + 1) + i)};
                        const CellTris tr = cellTris(out.verts[q[0]].y, out.verts[q[1]].y, out.verts[q[2]].y, out.verts[q[3]].y);
                        out.tri(q[tr.a[0]], q[tr.a[1]], q[tr.a[2]]);
                        out.tri(q[tr.b[0]], q[tr.b[1]], q[tr.b[2]]);
                    }
            } else if (kindOf(t) != Kind::Deep) { // Tiefsee ohne Kueste in der Naehe: die Bodenebene deckt sie, kein Netz
                // Faecher um die Mitte. Wo der Nachbar fein vernetzt ist, bekommt die gemeinsame Kante dessen Knoten —
                // sonst stiesse eine lange Kante auf drei kurze (T-Stoss) und beim Rastern blitzten Luecken auf.
                u32 mid = baseColor(w, tx, ty);
                if (t == Terrain::Mountain) mid = gfx::mixRgb(mid, kSnowColor, std::clamp((s.center - 1.45f) / 0.7f, 0.f, 1.f));
                int own[4] = {0, 0, 0, 0};
                own[splatLayer(t)] = 255;
                out.mat = gfx::matSplat(static_cast<u32>(own[1]), static_cast<u32>(own[2]), static_cast<u32>(own[3]));
                const u32 center = out.v({fx + 0.5f, s.center, fz + 0.5f}, mid);
                // Ecken (0,0), (1,0), (1,1), (0,1) als Knoten; Kanten in dieser Umlaufrichtung: z = 0, x = 1, z = 1, x = 0.
                constexpr struct {
                    i32 si, sj, di, dj, nx, ny; // Start-Knoten, Schritt entlang der Kante, Nachbar gegenueber
                } kEdges[4] = {{0, 0, 1, 0, 0, -1}, {kN, 0, 0, 1, 1, 0}, {kN, kN, -1, 0, 0, 1}, {0, kN, 0, -1, -1, 0}};
                u32 cornerV[4];
                for (int e = 0; e < 4; ++e) cornerV[e] = node(gx + kEdges[e].si, gy + kEdges[e].sj, s.corner[e]);
                for (int e = 0; e < 4; ++e) {
                    const auto& ed = kEdges[e];
                    u32 prev = cornerV[e];
                    if (fineTile(w, tx + ed.nx, ty + ed.ny))
                        for (i32 k = 1; k < kN; ++k) {
                            const i32 gi = gx + ed.si + ed.di * k, gj = gy + ed.sj + ed.dj * k;
                            const u32 v = node(gi, gj, nodeHeight(w, gi, gj));
                            out.tri(prev, v, center);
                            prev = v;
                        }
                    out.tri(prev, cornerV[(e + 1) & 3], center);
                }
            }
            out.mat = 0;

            if (t == Terrain::Forest && tile.roadOwner == 0) {
                // Zwei bis drei Tannen je Kachel; Stellung, Groesse und Gruenton aus dem Koordinaten-Hash.
                const int n = 2 + (hash01(tx, ty, 10) > 0.5f ? 1 : 0);
                for (int k = 0; k < n; ++k) {
                    const u32 salt = 20u + static_cast<u32>(k) * 8u;
                    f32 lx = 0.18f + 0.64f * hash01(tx, ty, salt), lz = 0.18f + 0.64f * hash01(tx, ty, salt + 1);
                    // An der Kueste ist die Spitze einer Kachel abgeschnitten: wer dort im Wasser stuende, rueckt zur Mitte.
                    for (int pull = 0; pull < 3 && heightAt(s, lx, lz) < kWaterY + 0.05f; ++pull) {
                        lx = 0.5f + (lx - 0.5f) * 0.5f;
                        lz = 0.5f + (lz - 0.5f) * 0.5f;
                    }
                    const f32 r = hash01(tx, ty, salt + 2);
                    const f32 shade = 0.85f + 0.35f * hash01(tx, ty, salt + 3);
                    const gfx::Vec3 foot{fx + lx, heightAt(s, lx, lz) - 0.02f, fz + lz};
                    if (trees.empty()) {
                        out.cone(foot, 0.19f + 0.07f * r, 0.f, 0.55f + 0.4f * r, 6, gfx::scaleRgb(gfx::rgb3(46, 104, 52), shade));
                        continue;
                    }
                    // Variante, Drehung und Groesse aus dem Hash: derselbe Wald sieht bei jedem Neubau gleich aus.
                    const gfx::MeshBuilder& tree = trees[static_cast<usize>(hash01(tx, ty, salt + 4) * static_cast<f32>(trees.size())) % trees.size()];
                    const f32 ang = hash01(tx, ty, salt + 5) * (2.f * gfx::kPi), scale = 0.8f + 0.45f * r;
                    const f32 ca = std::cos(ang) * scale, sa = std::sin(ang) * scale;
                    const u32 base = static_cast<u32>(out.verts.size());
                    // Die Textur eines Baums haengt hier an Weltkoordinaten: entlang der Achsen statt in der Flaeche (kMatBox).
                    for (const gfx::MeshVertex& v : tree.verts)
                        out.verts.push_back({foot.x + v.x * ca - v.z * sa, foot.y + v.y * scale, foot.z + v.x * sa + v.z * ca,
                                             gfx::scaleRgb(v.color | 0xFF000000u, shade), gfx::matLayer(v.mat & 0xFFu, gfx::kMatBox)});
                    for (const u32 idx : tree.indices) out.indices.push_back(base + idx);
                }
            }

            if (tile.roadOwner != 0) {
                const bool bridge = sim::isRiver(t);
                const u32 color = bridge ? kBridgeColor : kRoadColor;
                // Pflaster liegt in der Bodenebene und schliesst von Kachel zu Kachel an; die Bohlen einer Bruecke
                // liegen quer zur Fahrtrichtung.
                const bool alongX = sim::isRoadAt(w, tx + 1, ty) || sim::isRoadAt(w, tx - 1, ty);
                out.setMaterial(bridge ? gfx::matLayer(tex.bridge, gfx::kMatPlanar, alongX) : gfx::matLayer(tex.road, gfx::kMatPlanar));
                constexpr f32 a = 0.26f, b = 0.74f; // Fahrbahn: mittleres Quadrat, Arme zu jedem Strassen-Nachbarn
                auto piece = [&](f32 lx0, f32 lz0, f32 lx1, f32 lz1) {
                    // Die Strasse folgt dem Gelaende knapp darueber, sinkt aber nie unter Null: zum Ufer hin faellt der
                    // Strand ab, die Strasse laeuft eben weiter bis an die Bruecke. Die liegt als flaches Deck ueber dem Fluss.
                    auto p = [&](f32 lx, f32 lz) { return gfx::Vec3{fx + lx, bridge ? kBridgeY : std::max(heightAt(s, lx, lz), 0.f) + kRoadLift, fz + lz}; };
                    out.quad(p(lx0, lz0), p(lx0, lz1), p(lx1, lz1), p(lx1, lz0), color);
                };
                piece(a, a, b, b);
                for (const IVec2 d : kN4) {
                    if (!sim::isRoadAt(w, tx + d.x, ty + d.y)) continue;
                    if (d.x > 0) piece(b, a, 1.f, b);
                    else if (d.x < 0) piece(0.f, a, a, b);
                    else if (d.y > 0) piece(a, b, b, 1.f);
                    else piece(a, 0.f, b, a);
                }
                out.setMaterial(0);
            }
        }
}

} // namespace neuland::terrain3d
