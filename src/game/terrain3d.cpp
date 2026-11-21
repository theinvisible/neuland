#include "game/terrain3d.h"

#include "sim/roads.h"

#include <algorithm>
#include <cmath>

namespace anno::terrain3d {

namespace {

using sim::Terrain;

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

constexpr u32 kBase[sim::kTerrainCount] = {
    kSeaFloorColor,            // DeepWater
    gfx::rgb3(204, 194, 148),  // Water: heller Sandboden, die Tiefe faerbt ihn im Shader (mesh.frag)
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

struct Corner {
    f32 h;
    u32 color;
    u32 mat; // Gewichte der Gelaende-Schichten (gfx::matSplat)
};

// Welche der vier Gelaende-Schichten eine Kachel traegt: 0 Gras, 1 Sand, 2 Fels, 3 Waldboden.
int splatLayer(Terrain t) {
    switch (t) {
    case Terrain::Grass: return 0;
    case Terrain::Mountain: return 2;
    case Terrain::Forest: return 3;
    default: return 1; // Strand, Flussbett, Meeresboden
    }
}
u32 splatOf(const int n[4]) { // n = Kacheln je Schicht an einer Ecke (zusammen 4) bzw. {.., 4, ..} fuer die Mitte
    auto w = [](int k) { return static_cast<u32>(std::min(255, k * 64)); };
    return gfx::matSplat(w(n[1]), w(n[2]), w(n[3]));
}

// Ecke (cx, cy) ist die gemeinsame Ecke der Kacheln (cx-1, cy-1), (cx, cy-1), (cx-1, cy), (cx, cy).
Corner cornerAt(const sim::World& w, i32 cx, i32 cy) {
    int deep = 0, shallow = 0, river = 0, mountain = 0;
    int layers[4] = {0, 0, 0, 0};
    u32 r = 0, g = 0, b = 0;
    for (int k = 0; k < 4; ++k) {
        const i32 x = cx - 1 + (k & 1), y = cy - 1 + (k >> 1);
        const Terrain t = terrainAt(w, x, y);
        deep += t == Terrain::DeepWater;
        shallow += t == Terrain::Water;
        river += t == Terrain::River;
        mountain += t == Terrain::Mountain;
        ++layers[splatLayer(t)];
        const u32 c = baseColor(w, x, y);
        r += c & 0xFF;
        g += (c >> 8) & 0xFF;
        b += (c >> 16) & 0xFF;
    }
    const u32 color = gfx::rgb3(static_cast<u8>(r / 4), static_cast<u8>(g / 4), static_cast<u8>(b / 4));
    const u32 mat = splatOf(layers);
    const int water = deep + shallow + river;
    if (water == 4) return {deep > 0 ? kDeepY : (shallow > 0 ? kShallowY : kRiverY), color, mat};
    if (water > 0) return {kShoreY, color, mat};
    constexpr f32 kFoot[4] = {0.f, 0.12f, 0.30f, 0.55f}; // Vorberge: je mehr Bergkacheln an der Ecke, desto hoeher
    if (mountain == 4) return {0.95f + 0.5f * hash01(cx, cy, 2), color, mat};
    return {kFoot[mountain], color, mat};
}

f32 centerHeight(const sim::World& w, i32 tx, i32 ty, const f32 corner[4]) {
    const f32 avg = (corner[0] + corner[1] + corner[2] + corner[3]) * 0.25f;
    switch (terrainAt(w, tx, ty)) {
    case Terrain::DeepWater: return std::min(avg, kShoreY);
    case Terrain::Water: return std::min(avg, kShoreY);
    // Ein Fluss ist eine Kachel breit: alle vier Ecken sind Ufer, die Rinne entsteht erst in der Mitte.
    case Terrain::River: return std::min(avg, kRiverY);
    case Terrain::Mountain: {
        const f32 base = (std::max(corner[0], 0.f) + std::max(corner[1], 0.f) + std::max(corner[2], 0.f) + std::max(corner[3], 0.f)) * 0.25f;
        return base + 0.45f + 0.6f * hash01(tx, ty, 3);
    }
    default: return std::max(avg, kDryY);
    }
}

} // namespace

TileShape tileShape(const sim::World& w, i32 tx, i32 ty) {
    TileShape s;
    s.corner[0] = cornerAt(w, tx, ty).h;
    s.corner[1] = cornerAt(w, tx + 1, ty).h;
    s.corner[2] = cornerAt(w, tx + 1, ty + 1).h;
    s.corner[3] = cornerAt(w, tx, ty + 1).h;
    s.center = centerHeight(w, tx, ty, s.corner);
    return s;
}

f32 heightAt(const TileShape& s, f32 lx, f32 lz) {
    const f32 dx = lx - 0.5f, dz = lz - 0.5f;
    const f32 ax = std::abs(dx), az = std::abs(dz);
    // u = Anteil des Wegs Mitte -> Kante, t = Lage entlang der Kante zwischen deren beiden Ecken a und b.
    f32 u, t, a, b;
    if (ax >= az) {
        u = ax * 2.f;
        t = u > 1e-6f ? dz / u + 0.5f : 0.5f;
        if (dx >= 0) { a = s.corner[1]; b = s.corner[2]; } // Kante x = 1: (1,0) -> (1,1)
        else         { a = s.corner[0]; b = s.corner[3]; } // Kante x = 0: (0,0) -> (0,1)
    } else {
        u = az * 2.f;
        t = dx / u + 0.5f;
        if (dz >= 0) { a = s.corner[3]; b = s.corner[2]; } // Kante z = 1: (0,1) -> (1,1)
        else         { a = s.corner[0]; b = s.corner[1]; } // Kante z = 0: (0,0) -> (1,0)
    }
    return s.center + (a + (b - a) * t - s.center) * u;
}

f32 groundHeight(const sim::World& w, Vec2 tile) {
    const i32 tx = static_cast<i32>(std::floor(tile.x)), ty = static_cast<i32>(std::floor(tile.y));
    if (!w.inBounds(tx, ty)) return kDeepY;
    return heightAt(tileShape(w, tx, ty), tile.x - static_cast<f32>(tx), tile.y - static_cast<f32>(ty));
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
            const TileShape s = tileShape(w, tx, tz);
            const f32 fx = static_cast<f32>(tx), fz = static_cast<f32>(tz);
            const gfx::Vec3 c{fx + 0.5f, s.center, fz + 0.5f};
            const gfx::Vec3 k[4] = {{fx, s.corner[0], fz}, {fx + 1.f, s.corner[1], fz}, {fx + 1.f, s.corner[2], fz + 1.f}, {fx, s.corner[3], fz + 1.f}};
            f32 best = t1;
            bool hit = false;
            for (int e = 0; e < 4; ++e) {
                f32 t = 0.f;
                if (gfx::rayTriangle(o, d, k[e], k[(e + 1) & 3], c, t) && t >= t0 && t <= best) {
                    best = t;
                    hit = true;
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
    for (i32 y = cy * kChunk - 1; y <= (cy + 1) * kChunk; ++y)
        for (i32 x = cx * kChunk - 1; x <= (cx + 1) * kChunk; ++x) {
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

    // Ecken einmal je Chunk: (kChunk + 1)^2 statt vier je Kachel.
    const i32 cw = x1 - x0 + 1, ch = y1 - y0 + 1;
    std::vector<Corner> corners(static_cast<usize>(cw) * static_cast<usize>(ch));
    for (i32 y = 0; y < ch; ++y)
        for (i32 x = 0; x < cw; ++x) corners[static_cast<usize>(y) * cw + x] = cornerAt(w, x0 + x, y0 + y);
    auto corner = [&](i32 x, i32 y) -> const Corner& { return corners[static_cast<usize>(y - y0) * cw + (x - x0)]; };

    constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (i32 ty = y0; ty < y1; ++ty)
        for (i32 tx = x0; tx < x1; ++tx) {
            const sim::Tile& tile = w.at(tx, ty);
            const Terrain t = tile.terrain;
            const Corner c[4] = {corner(tx, ty), corner(tx + 1, ty), corner(tx + 1, ty + 1), corner(tx, ty + 1)};
            TileShape s;
            for (int k = 0; k < 4; ++k) s.corner[k] = c[k].h;
            s.center = centerHeight(w, tx, ty, s.corner);
            const f32 fx = static_cast<f32>(tx), fz = static_cast<f32>(ty);

            // Reine Tiefsee: die Bodenebene deckt sie, kein Netz.
            const bool allDeep = t == Terrain::DeepWater && c[0].h == kDeepY && c[1].h == kDeepY && c[2].h == kDeepY && c[3].h == kDeepY;
            if (!allDeep) {
                u32 mid = baseColor(w, tx, ty);
                if (t == Terrain::Mountain) mid = gfx::mixRgb(mid, kSnowColor, std::clamp((s.center - 1.45f) / 0.7f, 0.f, 1.f));
                // Jede Ecke mit den Gewichten ihrer vier Kacheln, die Mitte ganz mit der eigenen Schicht.
                out.mat = c[0].mat;
                const u32 i = out.v({fx, c[0].h, fz}, c[0].color);
                out.mat = c[1].mat;
                out.v({fx + 1.f, c[1].h, fz}, c[1].color);
                out.mat = c[2].mat;
                out.v({fx + 1.f, c[2].h, fz + 1.f}, c[2].color);
                out.mat = c[3].mat;
                out.v({fx, c[3].h, fz + 1.f}, c[3].color);
                int own[4] = {0, 0, 0, 0};
                own[splatLayer(t)] = 4;
                out.mat = splatOf(own);
                out.v({fx + 0.5f, s.center, fz + 0.5f}, mid);
                out.mat = 0;
                out.tri(i, i + 1, i + 4);
                out.tri(i + 1, i + 2, i + 4);
                out.tri(i + 2, i + 3, i + 4);
                out.tri(i + 3, i, i + 4);
            }

            if (t == Terrain::Forest && tile.roadOwner == 0) {
                // Zwei bis drei Tannen je Kachel; Stellung, Groesse und Gruenton aus dem Koordinaten-Hash.
                const int n = 2 + (hash01(tx, ty, 10) > 0.5f ? 1 : 0);
                for (int k = 0; k < n; ++k) {
                    const u32 salt = 20u + static_cast<u32>(k) * 8u;
                    const f32 lx = 0.18f + 0.64f * hash01(tx, ty, salt), lz = 0.18f + 0.64f * hash01(tx, ty, salt + 1);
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
                    // Strasse folgt dem Gelaende knapp darueber, die Bruecke liegt als flaches Deck ueber dem Fluss.
                    auto p = [&](f32 lx, f32 lz) { return gfx::Vec3{fx + lx, bridge ? 0.05f : heightAt(s, lx, lz) + 0.03f, fz + lz}; };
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

} // namespace anno::terrain3d
