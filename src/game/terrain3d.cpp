#include "game/terrain3d.h"

#include "sim/deposits.h"
#include "sim/roads.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace neuland::terrain3d {

namespace {

using sim::Terrain;

constexpr i32 kN = kFine;
constexpr f32 kInvN = 1.f / static_cast<f32>(kFine);
static_assert(kFine >= 2 && kFine % 2 == 0, "die Kachelmitte muss ein Knoten des feinen Rasters sein");

// Deterministic hash of a tile coordinate -> [0, 1). Only for looks (colour noise, placing of trees, height of peaks);
// it has nothing to do with the RNG of the sim.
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

// What counts for the shape: land or one of the three kinds of water.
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
// Depth of the ground the profile runs towards below the middle of a tile. Land counts as shallow water: the ground in
// front of a coast is shallow, even if the deep sea begins right behind it.
f32 floorOf(Kind k) { return k == Kind::Deep ? kDeepY : (k == Kind::River ? kRiverY : kShallowY); }

// The fine mesh is used where the 3x3 neighbourhood holds more than one kind or a mountain — there the ground is not level.
bool fineTile(const sim::World& w, i32 tx, i32 ty) {
    const Kind k = kindAt(w, tx, ty);
    for (i32 dy = -1; dy <= 1; ++dy)
        for (i32 dx = -1; dx <= 1; ++dx) {
            const Terrain t = terrainAt(w, tx + dx, ty + dy);
            if (kindOf(t) != k || t == Terrain::Mountain) return true;
        }
    return false;
}

constexpr u32 kBase[sim::kTerrainCount] = {
    kSeaFloorColor,            // DeepWater: the same sandy ground as in the shallows, the depth colours it in the shader (mesh.frag)
    kSeaFloorColor,            // Water
    gfx::rgb3(226, 208, 150),  // Beach
    gfx::rgb3(104, 158, 72),   // Grass
    gfx::rgb3(70, 118, 58),    // Forest (ground)
    gfx::rgb3(104, 158, 72),   // Mountain: the meadow at its foot; rock and snow follow from the height (Devlog 076)
    gfx::rgb3(160, 156, 124),  // River (bed)
};
constexpr u32 kBridgeColor = gfx::rgb3(146, 108, 70);
// Look of a road surface (Devlog 071/072), index = Tile::roadType. Lengths in tiles.
struct RoadLook {
    f32 half;       // half width of the carriageway
    f32 rim;        // width of the rim in which it passes into the ground: narrow, the edge is meant to be seen
    f32 wobble;     // how far the edge strays
    bool ruts;      // wheel ruts and an overgrown strip between them
    u32 color;      // carriageway
    u32 edge;       // ... and at its edge, where the rim begins
    u32 bridge;     // deck of a bridge
};
constexpr RoadLook kRoadLook[sim::kRoadTypes] = {
    {0.25f, 0.035f, 0.040f, true, gfx::rgb3(166, 132, 88), gfx::rgb3(138, 108, 70), kBridgeColor},
    {0.26f, 0.040f, 0.010f, false, gfx::rgb3(172, 164, 148), gfx::rgb3(122, 106, 80), gfx::rgb3(164, 156, 142)},
};
// Ruts: as far apart as the wheels of unit:cart (0.69 m from the middle, 1 tile = 5 m).
constexpr f32 kRutAt = 0.138f, kRutHalf = 0.036f, kRutDepth = 0.016f;
constexpr u32 kRutColor = gfx::rgb3(124, 94, 60);
constexpr f32 kBridgeHalf = 0.26f;
constexpr u32 kSunnyGrass = gfx::rgb3(142, 172, 74), kLushGrass = gfx::rgb3(82, 144, 70);
constexpr u32 kLitter = gfx::rgb3(112, 96, 58); // forest floor without moss
// The warm islands (Devlog 104): straw where it is dry, a last olive green in the hollows, and patches of bare, reddish earth
constexpr u32 kStraw = gfx::rgb3(206, 180, 104), kDryOlive = gfx::rgb3(162, 160, 82), kBareEarth = gfx::rgb3(188, 140, 96);
constexpr u32 kDryLitter = gfx::rgb3(174, 142, 90), kDryMoss = gfx::rgb3(134, 128, 70); // forest floor there
constexpr u32 kSandstoneLow = gfx::rgb3(168, 132, 96), kSandstoneHigh = gfx::rgb3(208, 178, 136);
constexpr u32 kSnowColor = gfx::rgb3(220, 225, 234);
constexpr u32 kRust = gfx::rgb3(156, 84, 52), kRustDark = gfx::rgb3(104, 72, 58); // veins of ore, and the stone between them
constexpr u32 kRockLow = gfx::rgb3(132, 120, 104), kRockHigh = gfx::rgb3(152, 149, 146); // earthy at the foot, pale at the top

f32 bilerp(f32 v00, f32 v10, f32 v01, f32 v11, f32 fx, f32 fz) {
    const f32 a = v00 + (v10 - v00) * fx, b = v01 + (v11 - v01) * fx;
    return a + (b - a) * fz;
}

// Smooth noise in world coordinates, -1..1. Continuous across tiles.
f32 wobble(f32 x, f32 z, f32 freq, u32 salt) {
    const f32 u = x * freq, v = z * freq, fu = std::floor(u), fv = std::floor(v);
    const i32 i = static_cast<i32>(fu), j = static_cast<i32>(fv);
    auto ease = [](f32 t) { return t * t * (3.f - 2.f * t); };
    return bilerp(hash01(i, j, salt), hash01(i + 1, j, salt), hash01(i, j + 1, salt), hash01(i + 1, j + 1, salt), ease(u - fu), ease(v - fv)) * 2.f - 1.f;
}

f32 smooth01(f32 t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

// The climate around the tiles of one chunk (Devlog 104), worked out once per build: which tiles belong to a warm island, how far
// the sea is and how dry the ground. Rivers and coasts never move during a game, so chunkHash need not cover those distances;
// neither does the fertility of an island, which decides over its climate (a new world drops all chunks, Game::resetChunks3d).
class Climate {
public:
    static constexpr i32 kReach = 8; // farther than this from sea or river (tiles) makes no difference

    Climate(const sim::World& w, i32 cx, i32 cy, u32 warmGoods) : world(w), x0(cx * kChunk - kRim), y0(cy * kChunk - kRim) {
        if (warmGoods == 0) return;
        u64 warmIslands = 0; // bit = Island::id
        for (const sim::Island& isl : w.islands)
            if (isl.id < 64 && (isl.fertilityMask & warmGoods) != 0) warmIslands |= 1ull << isl.id;
        auto isWarm = [&](i32 x, i32 y) { return w.inBounds(x, y) && ((warmIslands >> std::min<u8>(w.at(x, y).island, 63)) & 1u) != 0 && w.at(x, y).island != 0; };
        for (i32 y = y0; y < y0 + kSide && !any_; ++y)
            for (i32 x = x0; x < x0 + kSide && !any_; ++x) any_ = isWarm(x, y);
        if (!any_) return;
        // Distances on a grid that is wider by kReach on every side
        constexpr i32 kWide = kSide + 2 * kReach;
        std::vector<f32> toSea(static_cast<usize>(kWide * kWide)), toRiver(toSea.size());
        for (i32 j = 0; j < kWide; ++j)
            for (i32 i = 0; i < kWide; ++i) {
                const Terrain t = terrainAt(w, x0 - kReach + i, y0 - kReach + j);
                const usize at = static_cast<usize>(j * kWide + i);
                toSea[at] = sim::isWater(t) ? 0.f : static_cast<f32>(kReach);
                toRiver[at] = sim::isRiver(t) ? 0.f : static_cast<f32>(kReach);
            }
        distances(toSea, kWide);
        distances(toRiver, kWide);
        cells_.resize(static_cast<usize>(kSide * kSide));
        for (i32 j = 0; j < kSide; ++j)
            for (i32 i = 0; i < kSide; ++i) {
                const usize from = static_cast<usize>((j + kReach) * kWide + i + kReach);
                Cell& c = cells_[static_cast<usize>(j * kSide + i)];
                const i32 x = x0 + i, y = y0 + j;
                c.sea = toSea[from];
                if (!isWarm(x, y)) continue;
                c.warm = true;
                const f32 fx = static_cast<f32>(x), fy = static_cast<f32>(y);
                c.dry = 0.25f + 0.75f * smooth01((toRiver[from] - 0.6f + 0.9f * wobble(fx, fy, 0.6f, 150)) / 3.f);
                c.earth = c.dry * smooth01((wobble(fx, fy, 0.23f, 151) + 0.55f * wobble(fx, fy, 0.61f, 152) - 0.12f) * 1.7f);
            }
    }

    const sim::World& world;
    bool any() const { return any_; }
    bool warm(i32 x, i32 y) const { return at(x, y).warm; }
    f32 dry(i32 x, i32 y) const { return at(x, y).dry; }     // 0 = temperate; on a warm island from 0.25 at a river up to 1
    f32 earth(i32 x, i32 y) const { return at(x, y).earth; } // share of bare earth
    f32 sea(i32 x, i32 y) const { return at(x, y).sea; }     // distance to the sea in tiles, at most kReach

private:
    static constexpr i32 kRim = 2, kSide = kChunk + 2 * kRim; // the look of a tile reaches into its neighbours
    struct Cell {
        f32 dry = 0.f, earth = 0.f, sea = 0.f;
        bool warm = false;
    };
    const Cell& at(i32 x, i32 y) const {
        static constexpr Cell kTemperate{};
        const i32 i = x - x0, j = y - y0;
        return !any_ || i < 0 || j < 0 || i >= kSide || j >= kSide ? kTemperate : cells_[static_cast<usize>(j * kSide + i)];
    }
    // Two passes over the grid: every cell takes the shortest way over its neighbours.
    static void distances(std::vector<f32>& d, i32 n) {
        auto pass = [&](i32 i, i32 j, i32 s) {
            f32& v = d[static_cast<usize>(j * n + i)];
            auto via = [&](i32 di, i32 dj, f32 cost) {
                const i32 a = i + di * s, b = j + dj * s;
                if (a >= 0 && b >= 0 && a < n && b < n) v = std::min(v, d[static_cast<usize>(b * n + a)] + cost);
            };
            via(-1, 0, 1.f), via(0, -1, 1.f), via(-1, -1, 1.4142f), via(1, -1, 1.4142f);
        };
        for (i32 j = 0; j < n; ++j)
            for (i32 i = 0; i < n; ++i) pass(i, j, 1);
        for (i32 j = n - 1; j >= 0; --j)
            for (i32 i = n - 1; i >= 0; --i) pass(i, j, -1);
    }
    i32 x0, y0;
    bool any_ = false;
    std::vector<Cell> cells_;
};

u32 baseColor(const Climate& cl, i32 x, i32 y) {
    const Terrain t = terrainAt(cl.world, x, y);
    const u32 c = kBase[static_cast<usize>(t)];
    const f32 fx = static_cast<f32>(x), fy = static_cast<f32>(y), dry = cl.dry(x, y);
    // A little brightness noise per tile breaks up the surfaces; the ground under water stays calm.
    // Grass also has sunny and lush patches many tiles wide (Devlog 073): they hide that its texture repeats.
    if (t == Terrain::Grass || t == Terrain::Mountain) {
        const f32 patch = wobble(fx, fy, 0.19f, 100) + 0.5f * wobble(fx, fy, 0.43f, 101);
        u32 tinted = patch > 0.f ? gfx::mixRgb(c, kSunnyGrass, std::min(0.42f * patch, 0.5f)) : gfx::mixRgb(c, kLushGrass, std::min(-0.50f * patch, 0.6f));
        if (dry > 0.f) { // the same patches: straw where it was sunny, olive where it was lush
            const u32 parched = gfx::mixRgb(gfx::mixRgb(kDryOlive, kStraw, std::clamp(0.62f + 0.75f * patch, 0.f, 1.f)), kBareEarth, 0.85f * cl.earth(x, y));
            tinted = gfx::mixRgb(tinted, parched, dry);
        }
        return gfx::scaleRgb(tinted, 0.96f + 0.08f * hash01(x, y, 1));
    }
    if (t == Terrain::Forest) { // moss and bare, brown litter by turns
        const f32 litter = 0.5f + 0.5f * wobble(fx, fy, 0.55f, 105);
        u32 floor = gfx::mixRgb(c, kLitter, 0.15f + 0.55f * litter);
        if (dry > 0.f) floor = gfx::mixRgb(floor, gfx::mixRgb(kDryMoss, kDryLitter, 0.25f + 0.75f * litter), dry);
        return gfx::scaleRgb(floor, 0.94f + 0.12f * hash01(x, y, 1));
    }
    return c;
}

// Which of the four terrain layers a tile carries: 0 grass, 1 sand, 2 rock, 3 forest floor. A mountain stands on grass.
int splatLayer(Terrain t) {
    switch (t) {
    case Terrain::Grass:
    case Terrain::Mountain: return 0;
    case Terrain::Forest: return 3;
    default: return 1; // beach, river bed, sea floor
    }
}
// Adds a tile to the weights of the four layers. Bare earth (Devlog 104) wears the crumbs of the forest floor instead of blades of
// grass; sand would draw wind ripples on it.
void addLayers(const Climate& cl, i32 x, i32 y, f32 weight, f32 (&layer)[4]) {
    const int own = splatLayer(terrainAt(cl.world, x, y));
    const f32 crumbs = own == 0 ? 0.8f * cl.earth(x, y) : 0.f;
    layer[own] += weight * (1.f - crumbs);
    layer[3] += weight * crumbs;
}

// The four tiles between whose middles the point lies, and its position in between.
struct Cell {
    i32 x0, y0;
    f32 fx, fz;
};
Cell cellAt(f32 x, f32 z) {
    const f32 u = x - 0.5f, v = z - 0.5f;
    const f32 fu = std::floor(u), fv = std::floor(v);
    return {static_cast<i32>(fu), static_cast<i32>(fv), u - fu, v - fv};
}

// --- Relief: the mountains above the level land (Devlog 076) -----------------------------------------------------------
// A range is one body, not one peak per tile: it rises with the distance to its own rim, so the ridge runs where it is
// widest, and narrow spurs stay low. Noise in world coordinates breaks it into peaks, saddles and gullies. Outside the mountain
// tiles the land stays level (but for filled-in inner corners) — houses and roads can stand right at the foot.
constexpr i32 kRangeReach = 4; // from this distance to the rim on (tiles) a range gains no more height

f32 mountainRelief(const sim::World& w, f32 x, f32 z) {
    // Share of mountain between the middles of the tiles: 0.5 is the rim. It rounds the steps of the tile grid.
    const Cell c = cellAt(x, z);
    auto is = [&](i32 tx, i32 ty) { return terrainAt(w, tx, ty) == Terrain::Mountain; };
    const f32 share = bilerp(is(c.x0, c.y0), is(c.x0 + 1, c.y0), is(c.x0, c.y0 + 1), is(c.x0 + 1, c.y0 + 1), c.fx, c.fz);
    if (share <= 0.5f) return 0.f;
    // Distance to the nearest tile that is no mountain: ring by ring around the own one, until no closer one can follow
    const i32 tx = static_cast<i32>(std::floor(x)), ty = static_cast<i32>(std::floor(z));
    f32 nearest = static_cast<f32>(kRangeReach * kRangeReach);
    auto look = [&](i32 nx, i32 ny) {
        if (is(nx, ny)) return;
        const f32 dx = std::max({static_cast<f32>(nx) - x, x - static_cast<f32>(nx + 1), 0.f});
        const f32 dz = std::max({static_cast<f32>(ny) - z, z - static_cast<f32>(ny + 1), 0.f});
        nearest = std::min(nearest, dx * dx + dz * dz);
    };
    look(tx, ty);
    for (i32 r = 1; r <= kRangeReach && static_cast<f32>((r - 1) * (r - 1)) < nearest; ++r) {
        for (i32 k = -r; k <= r; ++k) look(tx + k, ty - r), look(tx + k, ty + r);
        for (i32 k = -r + 1; k < r; ++k) look(tx - r, ty + k), look(tx + r, ty + k);
    }
    const f32 inside = std::sqrt(nearest), t = (share - 0.5f) * 2.f, foot = t * t * (3.f - 2.f * t);
    // Ridged noise: 1 along winding lines, falling off to both sides. The second octave runs across the first.
    const f32 r1 = 1.f - std::abs(wobble(x + 0.3f * z, z - 0.3f * x, 0.36f, 130));
    const f32 r2 = 1.f - std::abs(wobble(x - 0.6f * z, z + 0.6f * x, 0.75f, 131));
    const f32 crags = wobble(x, z, 1.6f, 132);
    // Gentle at the foot, steep further up: 1 tile from the rim 0.45, 2 -> 1.2, 3 -> 2.1, 4 -> 3.2 (times the noise)
    const f32 rise = 0.45f * inside * std::sqrt(inside) * (1.f - 0.03f * inside);
    const f32 peaks = 1.f + 0.42f * wobble(x, z, 0.21f, 139); // summits and saddles along the ridge
    return foot * (0.20f + 0.06f * crags) + rise * peaks * (0.40f + 0.62f * r1 + 0.22f * r2 + 0.10f * crags);
}

// Height above which the ground is bare rock, and above which snow lies. Both lines stray, and they never touch.
f32 rockLine(f32 x, f32 z) { return 0.34f + 0.24f * wobble(x, z, 0.8f, 133) + 0.07f * wobble(x, z, 2.7f, 134); }
f32 snowLine(f32 x, f32 z) { return 2.20f + 0.34f * wobble(x, z, 0.7f, 135) + 0.26f * wobble(x, z, 2.3f, 136); }

// --- Ore deposits (Devlog 080) -----------------------------------------------------------------------------------------
// Around a deposit the mountain is bare rock with rusty veins, and lumps of ore stick out of it.
constexpr f32 kOreReach = 1.45f; // radius of the bare, rusty patch around the middle of the tile
constexpr int kOreSteps = 5;

// What is left, in steps: 0 = empty, kOreSteps = (nearly) full.
int oreStep(const sim::Deposit& o) { return o.amount <= 0 || o.initial <= 0 ? 0 : static_cast<int>((static_cast<i64>(o.amount) * kOreSteps + o.initial - 1) / o.initial); }

// 0 = no ore around, 1 = in the middle of a deposit. Depends on the place alone, so neighbouring tiles agree.
struct Ore {
    f32 near = 0.f; // of any deposit, also an empty one: the bare rock stays
    f32 rich = 0.f; // of one that still holds something
};
Ore oreAt(const sim::World& w, f32 x, f32 z) {
    Ore r;
    for (const sim::Deposit& o : w.deposits) {
        const f32 dx = x - (static_cast<f32>(o.tile.x) + 0.5f), dz = z - (static_cast<f32>(o.tile.y) + 0.5f);
        if (std::abs(dx) > kOreReach || std::abs(dz) > kOreReach) continue;
        const f32 in = std::clamp((1.f - std::sqrt(dx * dx + dz * dz) / (kOreReach * (0.85f + 0.15f * wobble(x, z, 1.9f, 141)))) * 2.2f, 0.f, 1.f);
        r.near = std::max(r.near, in);
        if (o.amount > 0) r.rich = std::max(r.rich, in);
    }
    return r;
}

// Height in the fan at the local position (lx, lz) in [0, 1]^2.
f32 fanAt(const f32 corner[4], f32 center, f32 lx, f32 lz) {
    const f32 dx = lx - 0.5f, dz = lz - 0.5f;
    const f32 ax = std::abs(dx), az = std::abs(dz);
    // u = share of the way from the middle to the edge, t = position along the edge between its two corners a and b.
    f32 u, t, a, b;
    if (ax >= az) {
        u = ax * 2.f;
        t = u > 1e-6f ? dz / u + 0.5f : 0.5f;
        if (dx >= 0) { a = corner[1]; b = corner[2]; } // edge x = 1: (1,0) -> (1,1)
        else         { a = corner[0]; b = corner[3]; } // edge x = 0: (0,0) -> (0,1)
    } else {
        u = az * 2.f;
        t = dx / u + 0.5f;
        if (dz >= 0) { a = corner[3]; b = corner[2]; } // edge z = 1: (0,1) -> (1,1)
        else         { a = corner[0]; b = corner[1]; } // edge z = 0: (0,0) -> (1,0)
    }
    // As a weighted sum instead of "middle + difference": at a corner or edge exactly the corner value comes out.
    return (1.f - u) * center + u * ((1.f - t) * a + t * b);
}

// --- The field: share of land and depth of the ground, bilinear between the middles of the tiles ---------------------
// Height from share of land, depth of the ground and relief. Share 1 gives exactly the relief, share 0 exactly the depth
// of the ground — the plain tiles rely on that (they compute this profile only at corners and middle).
f32 profile(f32 land, f32 floor, f32 relief) {
    if (land >= 0.5f) {
        const f32 t = std::min((land - 0.5f) / (kPlateau - 0.5f), 1.f);
        const f32 s = t * t * (3.f - 2.f * t);
        return kWaterY + (0.f - kWaterY) * s + relief * s; // beach: from the water line up to the level land
    }
    return floor + (kWaterY - floor) * (land * 2.f); // sea floor: from the depth of the water tiles up to the water line
}

// --- Nodes of the world-wide fine grid (kFine per tile). Everything depends on the node alone: asking for the same point
// from two tiles gives the same bits. -----------------------------------------------------------------------------------
f32 nodeHeight(const sim::World& w, i32 gi, i32 gj) {
    const f32 x = static_cast<f32>(gi) * kInvN, z = static_cast<f32>(gj) * kInvN;
    const Cell c = cellAt(x, z);
    const Kind k00 = kindAt(w, c.x0, c.y0), k10 = kindAt(w, c.x0 + 1, c.y0), k01 = kindAt(w, c.x0, c.y0 + 1), k11 = kindAt(w, c.x0 + 1, c.y0 + 1);
    auto land = [](Kind k) { return k == Kind::Land ? 1.f : 0.f; };
    const f32 l = bilerp(land(k00), land(k10), land(k01), land(k11), c.fx, c.fz);
    const f32 fl = bilerp(floorOf(k00), floorOf(k10), floorOf(k01), floorOf(k11), c.fx, c.fz);
    // Fetch the relief only where it counts (below the shore line it adds nothing).
    return profile(l, fl, l > 0.5f ? mountainRelief(w, x, z) : 0.f);
}

// Colour and weights of the terrain layers at a point: the same interpolation between the middles of the tiles as the
// share of land. At a tile corner that is the mean of the four tiles, in the middle the tile itself.
struct Look {
    u32 color;
    u32 mat;
};
u32 byteOf(f32 v) { return static_cast<u32>(std::clamp(v + 0.5f, 0.f, 255.f)); }
u32 splatOf(const f32 (&layer)[4]) { return gfx::matSplat(byteOf(layer[1] * 255.f), byteOf(layer[2] * 255.f), byteOf(layer[3] * 255.f)); }
Look lookAt(const Climate& cl, f32 px, f32 pz) {
    const Cell c = cellAt(px, pz);
    const f32 wt[4] = {(1.f - c.fx) * (1.f - c.fz), c.fx * (1.f - c.fz), (1.f - c.fx) * c.fz, c.fx * c.fz};
    f32 r = 0.f, g = 0.f, b = 0.f, layer[4] = {0.f, 0.f, 0.f, 0.f};
    for (int k = 0; k < 4; ++k) {
        if (wt[k] <= 0.f) continue;
        const i32 x = c.x0 + (k & 1), y = c.y0 + (k >> 1);
        const u32 col = baseColor(cl, x, y);
        r += wt[k] * static_cast<f32>(col & 0xFF);
        g += wt[k] * static_cast<f32>((col >> 8) & 0xFF);
        b += wt[k] * static_cast<f32>((col >> 16) & 0xFF);
        addLayers(cl, x, y, wt[k], layer);
    }
    return {gfx::rgb3(static_cast<u8>(byteOf(r)), static_cast<u8>(byteOf(g)), static_cast<u8>(byteOf(b))), splatOf(layer)};
}
// The middle of a tile
Look tileLook(const Climate& cl, i32 x, i32 y) {
    f32 layer[4] = {0.f, 0.f, 0.f, 0.f};
    addLayers(cl, x, y, 1.f, layer);
    return {baseColor(cl, x, y), splatOf(layer)};
}
Look nodeLook(const Climate& cl, i32 gi, i32 gj) { return lookAt(cl, static_cast<f32>(gi) * kInvN, static_cast<f32>(gj) * kInvN); }

// The two triangles of a cell of the fine grid, in the order of the corners 00, 10, 11, 01 (index 0..3).
struct CellTris {
    int a[3], b[3];
};
constexpr CellTris cellTris(f32 h00, f32 h10, f32 h11, f32 h01) {
    return splitsMainDiagonal(h00, h10, h11, h01) ? CellTris{{0, 1, 2}, {0, 2, 3}} : CellTris{{0, 1, 3}, {1, 2, 3}};
}

// --- Mesh of the mountains (Devlog 076) ------------------------------------------------------------------------------
// Meadow, rock and snow meet in hard, ragged lines: the triangles of the fine grid are cut where the height crosses the line
// in question. Everything along an edge depends on its two end points alone, so neighbouring tiles cut it at the same point.
bool raised(const TileSurface& s) { return std::any_of(std::begin(s.grid), std::end(s.grid), [](f32 h) { return h > 0.f; }); }

void addMountain(const Climate& cl, i32 tx, i32 ty, const TileSurface& s, gfx::MeshBuilder& out) {
    const sim::World& w = cl.world;
    const bool warm = cl.warm(tx, ty); // sandstone, and never any snow (Devlog 104)
    enum Cover : u32 { Meadow, Rock, Snow };
    struct Point {
        gfx::Vec3 p;
        f32 rock, snow; // height above the two lines
        i32 node;       // index into the grid, -1 = on a cut
    };
    struct Poly {
        Point v[6];
        int n = 0;
        void add(const Point& q) { v[n++] = q; }
    };
    constexpr i32 kRow = kN + 1;
    u32 made[3][kRow * kRow];
    std::fill(&made[0][0], &made[0][0] + 3 * kRow * kRow, ~0u);
    auto away = [](f32 f) { return std::abs(f) < 0.004f ? 0.004f : f; }; // no slivers at the nodes
    auto point = [&](i32 i, i32 j) {
        const f32 x = static_cast<f32>(tx * kN + i) * kInvN, z = static_cast<f32>(ty * kN + j) * kInvN, h = s.grid[j * kRow + i];
        const f32 bare = 1.2f * oreAt(w, x, z).near * std::clamp(h * 10.f, 0.f, 1.f); // not on the level ground in front: that is meadow next door
        return Point{{x, h, z}, away(h - rockLine(x, z) + bare), warm ? -1.f : away(h - snowLine(x, z)), j * kRow + i};
    };
    auto vertex = [&](const Point& q, Cover cover) {
        u32 fresh = 0;
        u32& id = q.node >= 0 ? made[cover][q.node] : fresh;
        if (q.node >= 0 && id != ~0u) return id;
        u32 color;
        if (cover == Meadow) {
            const Look l = lookAt(cl, q.p.x, q.p.z);
            color = l.color;
            out.mat = l.mat;
        } else if (cover == Rock) {
            // Bands of darker and lighter stone, tilted a little
            const f32 band = wobble(q.p.y * 2.6f + 0.25f * q.p.x, 0.17f * q.p.z, 1.f, 137);
            color = gfx::scaleRgb(gfx::mixRgb(warm ? kSandstoneLow : kRockLow, warm ? kSandstoneHigh : kRockHigh, std::clamp(q.p.y * 0.45f, 0.f, 1.f)), 1.f + 0.10f * band);
            if (const Ore ore = oreAt(w, q.p.x, q.p.z); ore.near > 0.f) {
                const f32 vein = 1.f - std::abs(wobble(q.p.x + 0.4f * q.p.z, q.p.z - 0.5f * q.p.x, 1.5f, 142)); // 1 along winding lines
                color = gfx::mixRgb(color, kRustDark, 0.55f * ore.near);
                color = gfx::mixRgb(color, kRust, ore.rich * std::clamp(2.6f * vein - 1.5f, 0.f, 0.85f));
            }
            out.mat = gfx::matSplat(0, 255, 0);
        } else {
            color = kSnowColor;
            out.mat = gfx::matLayer(0, gfx::kMatBox); // no texture: the ground would show rock on steep faces
        }
        return id = out.v(q.p, color);
    };
    auto emit = [&](const Poly& g, Cover cover) {
        for (int k = 2; k < g.n; ++k) {
            const u32 a = vertex(g.v[0], cover), b = vertex(g.v[k - 1], cover), c = vertex(g.v[k], cover);
            out.tri(a, b, c);
        }
    };
    // Cuts a polygon along the zero line of `f` into the part below and the part above it.
    auto split = [](const Poly& g, f32 Point::* f, Poly& below, Poly& above) {
        for (int k = 0; k < g.n; ++k) {
            const Point &a = g.v[k], &b = g.v[(k + 1) % g.n];
            (a.*f < 0.f ? below : above).add(a);
            if ((a.*f < 0.f) == (b.*f < 0.f)) continue;
            const bool order = a.p.x != b.p.x ? a.p.x < b.p.x : a.p.z < b.p.z; // the same way round from both sides of the edge
            const Point &lo = order ? a : b, &hi = order ? b : a;
            const f32 t = (lo.*f) / (lo.*f - hi.*f);
            Point m{lo.p + (hi.p - lo.p) * t, lo.rock + (hi.rock - lo.rock) * t, lo.snow + (hi.snow - lo.snow) * t, -1};
            m.*f = 0.f;
            below.add(m);
            above.add(m);
        }
    };
    auto triangle = [&](const Point& a, const Point& b, const Point& c) {
        Poly g, meadow, bare, rock, snow;
        g.add(a), g.add(b), g.add(c);
        split(g, &Point::rock, meadow, bare);
        split(bare, &Point::snow, rock, snow);
        emit(meadow, Meadow);
        emit(rock, Rock);
        emit(snow, Snow);
    };
    for (i32 j = 0; j < kN; ++j)
        for (i32 i = 0; i < kN; ++i) {
            const Point q[4] = {point(i, j), point(i + 1, j), point(i + 1, j + 1), point(i, j + 1)};
            const CellTris tr = cellTris(q[0].p.y, q[1].p.y, q[2].p.y, q[3].p.y);
            triangle(q[tr.a[0]], q[tr.a[1]], q[tr.a[2]]);
            triangle(q[tr.b[0]], q[tr.b[1]], q[tr.b[2]]);
        }
    out.mat = 0;
}

// --- Roads (Devlog 071) --------------------------------------------------------------------------------------------
// The outline of a road is the zero line of a distance field: negative on the carriageway, 0..1 across the rim, in which
// it fades into the ground. The field is made of simple shapes that melt into each other:
//   * the centre line — straight through, a crossing, or a quarter circle where the road merely turns,
//   * towards a building the road leads to, the centre line simply continues up to its wall,
//   * along a building the road passes, a wide area up to the wall.
// Every tile computes its field from itself and its four neighbours. At an edge two road tiles share, both must get the
// same values, otherwise the outline would jump there: widths meet in the middle, and nothing but the centre line (or an
// area both tiles have) reaches the edge.

constexpr IVec2 kDir4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}}; // k ^ 1 is the opposite direction
constexpr i32 kRoadCells = 8;          // cells of the cutting grid per tile edge: a multiple of kFine, so it follows the ground
static_assert(kRoadCells % kFine == 0);
constexpr f32 kRoadReach = 0.08f;      // a road goes this far into the footprint: the yard of the models starts 0.05 inside
constexpr f32 kRimDip = 0.004f;        // the outer end of the rim lies this far below the ground
constexpr f32 kFrontInset = 0.22f;     // the area along a building ends this far before the tile edge (unless it goes on)
constexpr f32 kMelt = 0.14f;           // radius in which the shapes melt into each other

// Bit k = in direction kDir4[k] there is a building this road serves: one of the same owner. Fields and piers need no road.
// So what looks connected is connected (sim::hasRoadAccess asks for the same neighbourhood).
u32 roadJoins(const sim::World& w, sim::BuildingDefs defs, i32 x, i32 y) {
    const u8 owner = w.inBounds(x, y) ? w.at(x, y).roadOwner : u8{0};
    if (owner == 0) return 0;
    u32 mask = 0;
    for (u32 k = 0; k < 4; ++k) {
        const sim::Building* b = w.inBounds(x + kDir4[k].x, y + kDir4[k].y) ? w.buildingAt(x + kDir4[k].x, y + kDir4[k].y) : nullptr;
        if (!b || b->owner != owner) continue;
        if (b->def < defs.size() && (defs[b->def].field || defs[b->def].pier)) continue;
        mask |= 1u << k;
    }
    return mask;
}

// Smooth minimum: like min(a, b), but rounded where both are similar (closer than k).
f32 melt(f32 a, f32 b, f32 k) {
    const f32 h = std::max(k - std::abs(a - b), 0.f) / k;
    return std::min(a, b) - h * h * k * 0.25f;
}

class RoadShape {
public:
    RoadShape(const sim::World& w, sim::BuildingDefs defs, i32 tx, i32 ty) : fx(static_cast<f32>(tx)), fz(static_cast<f32>(ty)), look(lookOf(w, tx, ty)) {
        joins = roadJoins(w, defs, tx, ty);
        for (u32 k = 0; k < 4; ++k) {
            const i32 nx = tx + kDir4[k].x, ny = ty + kDir4[k].y;
            if (!sim::isRoadAt(w, nx, ny)) continue;
            arms |= 1u << k;
            const bool bridge = sim::isBridgeAt(w, nx, ny);
            const RoadLook& other = lookOf(w, nx, ny);
            dHalf[k] = ((bridge ? kBridgeHalf : other.half) - look.half) * 0.5f;
            dRim[k] = ((bridge ? look.rim * 0.5f : other.rim) - look.rim) * 0.5f;
        }
        for (u32 k = 0; k < 4; ++k) {
            if (!(joins & (1u << k))) continue;
            const u32 side = k < 2 ? 2u : 0u; // the two directions across k: side, side + 1
            if (!(arms & (3u << side))) { // the road leads up to the building
                lead |= 1u << k;
                continue;
            }
            front |= 1u << k; // the road passes it
            for (u32 l = side; l < side + 2; ++l)
                if ((arms & (1u << l)) && !sim::isBridgeAt(w, tx + kDir4[l].x, ty + kDir4[l].y) && (roadJoins(w, defs, tx + kDir4[l].x, ty + kDir4[l].y) & (1u << k))) frontGoesOn[k][l - side] = true;
        }
        const u32 line = arms | lead;
        auto has = [&](u32 k) { return (line & (1u << k)) != 0; };
        // A mere turn between two roads becomes a quarter circle around the tile corner between them.
        turn = lead == 0 && (has(0) != has(1)) && (has(2) != has(3));
        turnX = has(0) ? 1.f : 0.f;
        turnZ = has(2) ? 1.f : 0.f;
        through = turn || (has(0) && has(1) && !has(2) && !has(3)) || (has(2) && has(3) && !has(0) && !has(1));
        alongX = has(0) || has(1);
        alongZ = has(2) || has(3);
        auto end = [&](u32 k, f32 edge, f32 beyond) { return has(k) ? ((lead & (1u << k)) ? beyond : edge) : 0.5f; };
        x1 = end(0, 1.f, 1.5f);
        x0 = end(1, 0.f, -0.5f);
        z1 = end(2, 1.f, 1.5f);
        z0 = end(3, 0.f, -0.5f);
    }

    // Where the point lies: < 0 on the carriageway, 0..1 in the rim, > 1 outside. Local tile coordinates; up to kRoadReach beyond
    // the tile where a building follows.
    struct Field {
        f32 g;     // see above
        f32 inner; // distance to the edge on the carriageway (for shading)
        f32 line;  // distance to the centre line
        f32 strip; // < 0 on the overgrown strip between the ruts
    };
    Field at(f32 lx, f32 lz) const {
        f32 d, line;
        if (turn) {
            d = line = std::abs(std::hypot(lx - turnX, lz - turnZ) - 0.5f);
        } else {
            auto segX = [&] { return std::hypot(lx - std::clamp(lx, x0, x1), lz - 0.5f); };
            auto segZ = [&] { return std::hypot(lx - 0.5f, lz - std::clamp(lz, z0, z1)); };
            if (alongX && alongZ) d = melt(segX(), segZ(), kMelt);
            else if (alongX) d = segX();
            else if (alongZ) d = segZ();
            else d = std::hypot(lx - 0.5f, lz - 0.5f);
            // For the ruts with a larger radius: at a crossing they branch off in a curve, as wheels do.
            line = alongX && alongZ ? melt(segX(), segZ(), 0.30f) : d;
        }
        // Widths run from the middle of the tile to the mean of both tiles at the edge.
        const f32 toward[4] = {lx - 0.5f, 0.5f - lx, lz - 0.5f, 0.5f - lz};
        f32 half = look.half, rim = look.rim;
        for (u32 k = 0; k < 4; ++k) {
            const f32 t = std::clamp(toward[k] * 2.f, 0.f, 1.f);
            half += dHalf[k] * t;
            rim += dRim[k] * t;
        }
        f32 f = d - half;
        for (u32 k = 0; k < 4; ++k) {
            if (!(front & (1u << k))) continue;
            // Rounded rectangle from the centre line to behind the wall. u across, v towards the building.
            const f32 u = k < 2 ? lz : lx, v = toward[k];
            constexpr f32 kRound = 0.10f;
            const f32 u0 = (frontGoesOn[k][1] ? -1.f : kFrontInset) + kRound, u1 = (frontGoesOn[k][0] ? 2.f : 1.f - kFrontInset) - kRound;
            const f32 du = std::max({u0 - u, u - u1, 0.f}), dv = std::max(-v, 0.f);
            const f32 in = std::min(0.f, std::max(u0 - u, u - u1)); // inside: only the distance across matters
            f = melt(f, std::hypot(du, dv) + (du == 0.f && dv == 0.f ? in : 0.f) - kRound, kMelt);
        }
        f += look.wobble * wobble(fx + lx, fz + lz, 2.6f, 60);
        // The strip comes and goes along the way, and it ends before a crossing or the end of the road: there everybody turns.
        f32 strip = line - (0.022f + 0.050f * wobble(fx + lx, fz + lz, 3.1f, 62));
        if (!through) strip += 0.2f * std::clamp((0.46f - std::hypot(lx - 0.5f, lz - 0.5f)) / 0.12f, 0.f, 1.f);
        return {f / rim, -f, line, strip};
    }
    bool reaches(u32 k) const { return (joins & (1u << k)) != 0; } // up to the building in direction k

private:
    static const RoadLook& lookOf(const sim::World& w, i32 x, i32 y) { return kRoadLook[std::min<usize>(w.at(x, y).roadType, sim::kRoadTypes - 1)]; }
    f32 fx, fz;
    const RoadLook& look;
    u32 arms = 0, joins = 0, lead = 0, front = 0; // bit = direction: road, building, road ends at it, road passes it
    bool frontGoesOn[4][2] = {};                  // the area along the building continues on the next tile (towards +, -)
    f32 dHalf[4] = {}, dRim[4] = {};
    bool turn = false, through = false, alongX = false, alongZ = false;
    f32 turnX = 0.f, turnZ = 0.f, x0 = 0.5f, x1 = 0.5f, z0 = 0.5f, z1 = 0.5f;
};

// Colour and texture weights of the ground exactly as its mesh shows them, so that the rim of a road ends in the very same
// colour: the fine grid interpolates the field, a plain tile its fan of four corners and the middle.
class GroundLook {
public:
    GroundLook(const Climate& climate, const TileSurface& surface, i32 tx, i32 ty) : cl(climate), s(surface), fx(static_cast<f32>(tx)), fz(static_cast<f32>(ty)) {
        if (s.fine) return;
        corner[0] = nodeLook(cl, tx * kN, ty * kN);
        corner[1] = nodeLook(cl, (tx + 1) * kN, ty * kN);
        corner[2] = nodeLook(cl, (tx + 1) * kN, (ty + 1) * kN);
        corner[3] = nodeLook(cl, tx * kN, (ty + 1) * kN);
        center = tileLook(cl, tx, ty);
    }
    Look at(f32 lx, f32 lz) const {
        lx = std::clamp(lx, 0.f, 1.f);
        lz = std::clamp(lz, 0.f, 1.f);
        if (s.fine) return lookAt(cl, fx + lx, fz + lz);
        auto bytes = [&](u32 Look::* m) {
            u32 out = 0;
            for (int shift = 0; shift < 24; shift += 8) {
                f32 c[4];
                for (int k = 0; k < 4; ++k) c[k] = static_cast<f32>((corner[k].*m >> shift) & 0xFF);
                out |= static_cast<u32>(std::clamp(fanAt(c, static_cast<f32>((center.*m >> shift) & 0xFF), lx, lz) + 0.5f, 0.f, 255.f)) << shift;
            }
            return out | (center.*m & 0xFF000000u);
        };
        return {bytes(&Look::color), bytes(&Look::mat)};
    }

private:
    const Climate& cl;
    const TileSurface& s;
    f32 fx, fz;
    Look corner[4]{};
    Look center{};
};

// Bakes a small model into the mesh: foot at `foot`, turned by `ang`, scaled (`along` only lengthwise), brightness `shade`.
// `sways`: the vertex shader bends it in the current, the more the higher a vertex lies (gfx::matSway).
void bake(gfx::MeshBuilder& out, const gfx::MeshBuilder& model, gfx::Vec3 foot, f32 ang, f32 scale, f32 shade, f32 along = 1.f, bool sways = false) {
    const f32 ca = std::cos(ang) * scale, sa = std::sin(ang) * scale;
    const u32 base = static_cast<u32>(out.verts.size());
    // The texture hangs on world coordinates here: along the axes instead of in the surface (kMatBox).
    for (const gfx::MeshVertex& v : model.verts) {
        const f32 x = v.x * along;
        out.verts.push_back({foot.x + x * ca - v.z * sa, foot.y + v.y * scale, foot.z + x * sa + v.z * ca,
                             gfx::scaleRgb(v.color | 0xFF000000u, shade), gfx::matLayer(v.mat & 0xFFu, gfx::kMatBox) | (sways ? gfx::matSway(v.y * scale) : 0u)});
    }
    for (const u32 idx : model.indices) out.indices.push_back(base + idx);
}

// Small things on a tile (Devlog 073/074): tufts and drifts of flowers on grass, ferns, logs and mushrooms in the forest, shells,
// driftwood and dune grass on the beach, crags on the mountains. Only where nothing is built: they would grow through floors
// and fields. `dry` (Climate): on a warm island there are fewer flowers, but more shrubs and stones; `look` holds the plants it has.
void addNature(const ChunkLook& look, Terrain terrain, f32 dry, i32 tx, i32 ty, const TileSurface& s, gfx::MeshBuilder& out) {
    const f32 fx = static_cast<f32>(tx), fz = static_cast<f32>(ty);
    u32 salt = 110;
    auto roll = [&] { return hash01(tx, ty, salt++); };
    f32 lowest = -0.03f, highest = 10.f; // heights at which things are put down
    // A place on the tile: away from its edges, where the road, field or house next door begins, and not in the water
    auto put = [&](std::span<const gfx::MeshBuilder> models, f32 pick, f32 scale, f32 light = 1.f) {
        const f32 lx = 0.10f + 0.80f * roll(), lz = 0.10f + 0.80f * roll(), ang = roll() * (2.f * gfx::kPi), shade = light * (0.88f + 0.24f * roll());
        const f32 y = heightAt(s, lx, lz);
        if (models.empty() || y < lowest || y > highest) return;
        bake(out, models[std::min(models.size() - 1, static_cast<usize>(pick * static_cast<f32>(models.size())))], {fx + lx, y - 0.003f, fz + lz}, ang, scale, shade);
    };
    // Each kind has its own range of salts, so that tuning one does not move the others.
    auto maybe = [&](u32 at, f32 chance, std::span<const gfx::MeshBuilder> models, f32 small, f32 large, f32 light = 1.f) {
        salt = at;
        if (roll() >= chance) return;
        const f32 pick = roll();
        put(models, pick, small + (large - small) * roll(), light);
    };
    constexpr f32 kTuftLight = 1.35f; // upright blades catch little light: without this they are dark specks from afar
    switch (terrain) {
    case Terrain::Grass: {
        const f32 lush = 0.5f + 0.5f * wobble(fx, fz, 0.31f, 102);
        for (u32 k = 0; k < 4; ++k) maybe(110 + 8 * k, 0.08f + 0.34f * lush, look.tufts, 0.65f, 1.25f, kTuftLight);
        // Flowers grow in drifts, and neighbouring ones are of the same kind.
        const f32 drift = wobble(fx, fz, 0.37f, 103);
        salt = 150;
        if (roll() < (drift > 0.15f ? 0.30f + drift : 0.02f) * (1.f - 0.75f * dry)) {
            const f32 kind = std::clamp(0.5f + 0.9f * wobble(fx, fz, 0.13f, 104), 0.f, 0.999f);
            const int n = 1 + static_cast<int>(roll() * 2.2f);
            for (int k = 0; k < n; ++k) {
                const f32 scale = 1.15f + 0.6f * roll();
                put(look.flowers, kind, scale, 1.12f);
            }
        }
        maybe(180, 0.035f + 0.085f * dry, look.bushes, 0.8f, 1.4f, 1.1f);
        maybe(190, 0.035f + 0.045f * dry, look.stones, 0.8f, 1.9f);
        break;
    }
    case Terrain::Forest:
        for (u32 k = 0; k < 2; ++k) maybe(110 + 8 * k, 0.12f, look.tufts, 0.65f, 1.25f, kTuftLight);
        for (u32 k = 0; k < 2; ++k) maybe(130 + 8 * k, 0.26f, look.ferns, 0.75f, 1.25f, 1.25f);
        maybe(150, 0.09f, look.mushrooms, 0.9f, 1.4f);
        maybe(160, 0.08f, look.logs, 0.8f, 1.1f);
        maybe(170, 0.03f, look.stones, 1.f, 2.2f);
        maybe(180, 0.16f * dry, look.bushes, 0.8f, 1.3f, 1.1f);
        break;
    case Terrain::Beach:
        // Dune grass grows in the dry sand, the sea leaves the rest along its edge.
        maybe(110, 0.30f * std::max(0.f, wobble(fx, fz, 0.41f, 108)) + 0.04f, look.duneGrass, 0.9f, 1.6f, kTuftLight);
        maybe(120, 0.45f * std::max(0.f, wobble(fx, fz, 0.41f, 108)), look.duneGrass, 0.9f, 1.6f, kTuftLight);
        lowest = -0.10f; // wet sand, but above the water line
        for (u32 k = 0; k < 2; ++k) maybe(130 + 8 * k, 0.14f, look.shells, 1.3f, 2.1f, 1.1f);
        maybe(150, 0.05f, look.driftwood, 1.0f, 1.5f);
        maybe(160, 0.05f, look.stones, 0.7f, 1.6f);
        break;
    case Terrain::Mountain:
        highest = 1.95f; // below the snow: crags would poke dark through it
        for (u32 k = 0; k < 2; ++k) maybe(110 + 8 * k, 0.30f, look.crags, 0.6f, 1.5f);
        highest = 0.7f; // boulders and grass gather at the foot
        for (u32 k = 0; k < 2; ++k) maybe(130 + 8 * k, 0.5f, look.stones, 1.5f, 4.f);
        for (u32 k = 0; k < 2; ++k) maybe(150 + 8 * k, 0.5f, look.tufts, 0.8f, 1.2f, kTuftLight);
        maybe(170, 0.15f, look.bushes, 0.8f, 1.3f, 1.1f);
        break;
    default: break;
    }
}

// Lumps of ore on the tile of a deposit (Devlog 080), around its middle and no two in one place.
void addOre(const ChunkLook& look, const sim::Deposit& o, const TileSurface& s, gfx::MeshBuilder& out) {
    if (look.ore.empty()) return;
    const i32 tx = o.tile.x, ty = o.tile.y;
    const int n = oreStep(o);
    const f32 turn = 2.f * gfx::kPi * hash01(tx, ty, 300);
    for (int k = 0; k < n; ++k) {
        const u32 salt = 301u + static_cast<u32>(k) * 8u;
        const f32 a = turn + 2.f * gfx::kPi * (static_cast<f32>(k) + 0.4f * hash01(tx, ty, salt)) / static_cast<f32>(kOreSteps - 1);
        const f32 away = k == 0 ? 0.f : 0.30f + 0.12f * hash01(tx, ty, salt + 1); // the last one to go is the one in the middle
        const f32 lx = 0.5f + away * std::cos(a), lz = 0.5f + away * std::sin(a);
        const gfx::MeshBuilder& m = look.ore[static_cast<usize>(k + static_cast<int>(4.f * hash01(tx, ty, 299))) % look.ore.size()];
        const f32 scale = (k == 0 ? 1.35f : 0.75f) + 0.35f * hash01(tx, ty, salt + 2);
        bake(out, m, {static_cast<f32>(tx) + lx, heightAt(s, lx, lz) - 0.01f, static_cast<f32>(ty) + lz}, 2.f * gfx::kPi * hash01(tx, ty, salt + 3), scale, 0.95f + 0.2f * hash01(tx, ty, salt + 4));
    }
}

// Life under water (Devlog 077): coral reefs and meadows of seagrass, both in patches many tiles wide, and on the sand between
// them shells, starfish and giant clams. Kelp grows where the ground falls off to the deep sea. Rivers have a little weed and stones.
void addReef(const ChunkLook& look, Terrain terrain, i32 tx, i32 ty, const TileSurface& s, gfx::MeshBuilder& out) {
    const f32 fx = static_cast<f32>(tx), fz = static_cast<f32>(ty);
    u32 salt = 0;
    auto roll = [&] { return hash01(tx, ty, salt++); };
    // `kind` picks the variant: < 0 at random. What would reach the surface is made smaller, or left out where it is too shallow.
    // Upright faces catch little light down there: without `kLight` they are dark specks from afar.
    constexpr f32 kLight = 1.3f;
    f32 cx = 0.5f, cz = 0.5f, spread = 0.90f; // where on the tile: in a square of this size around that point
    auto maybe = [&](u32 at, f32 chance, std::span<const gfx::MeshBuilder> models, f32 small, f32 large, f32 kind = -1.f, bool sways = false, f32 highest = 0.f) {
        salt = at;
        if (roll() >= chance || models.empty()) return;
        const f32 lx = std::clamp(cx + spread * (roll() - 0.5f), 0.02f, 0.98f), lz = std::clamp(cz + spread * (roll() - 0.5f), 0.02f, 0.98f);
        const f32 ang = roll() * (2.f * gfx::kPi), shade = kLight * (0.88f + 0.24f * roll()), size = roll(), any = roll();
        const gfx::MeshBuilder& m = models[std::min(models.size() - 1, static_cast<usize>((kind < 0.f ? any : kind) * static_cast<f32>(models.size())))];
        const f32 y = heightAt(s, lx, lz), room = kWaterY - 0.035f - y;
        if (y > highest || room < 0.07f) return;
        f32 top = 0.01f;
        for (const gfx::MeshVertex& v : m.verts) top = std::max(top, v.y);
        bake(out, m, {fx + lx, y - 0.004f, fz + lz}, ang, std::min(small + (large - small) * size, room / top), shade, 1.f, sways);
    };
    if (terrain == Terrain::River) {
        for (u32 k = 0; k < 2; ++k) maybe(200 + 8 * k, 0.22f, look.seagrass, 0.7f, 1.1f, -1.f, true);
        maybe(220, 0.16f, look.reefRocks, 0.35f, 0.6f);
        return;
    }
    const f32 reef = wobble(fx, fz, 0.17f, 190), meadow = wobble(fx, fz, 0.21f, 191);
    if (reef > 0.05f) {
        // A clump of corals around a point of the tile, with bare sand between the clumps. Neighbours are mostly of the same kind,
        // with strangers in between.
        cx = 0.25f + 0.5f * hash01(tx, ty, 256);
        cz = 0.25f + 0.5f * hash01(tx, ty, 257);
        spread = 0.62f;
        const f32 dense = std::min(0.35f + 1.1f * reef, 0.9f);
        maybe(232, 0.55f * dense, look.reefRocks, 0.8f, 1.4f);
        for (u32 k = 0; k < 4; ++k) {
            const f32 group = 0.5f + 0.8f * wobble(fx, fz, 0.45f, 192) + 0.8f * (hash01(tx, ty, 260 + k) - 0.5f);
            maybe(200 + 8 * k, dense, look.corals, 0.6f, 1.15f, std::clamp(group, 0.f, 0.999f));
        }
        spread = 0.90f;
        maybe(240, 0.22f, look.urchins, 0.8f, 1.3f);
        maybe(248, 0.10f, look.clams, 0.9f, 1.4f);
    } else if (meadow > -0.1f) {
        for (u32 k = 0; k < 5; ++k) maybe(200 + 8 * k, std::min(0.45f + 0.8f * meadow, 0.90f), look.seagrass, 1.1f, 1.8f, -1.f, true);
        maybe(248, 0.06f, look.reefRocks, 0.6f, 1.0f);
    } else {
        for (u32 k = 0; k < 2; ++k) maybe(200 + 8 * k, 0.16f, look.shells, 1.3f, 2.2f);
        maybe(216, 0.10f, look.reefRocks, 0.5f, 1.1f);
        maybe(224, 0.06f, look.clams, 0.9f, 1.4f);
        maybe(232, 0.10f, look.seagrass, 0.8f, 1.2f, -1.f, true);
    }
    for (u32 k = 0; k < 3; ++k) maybe(270 + 8 * k, 0.45f, look.weed, 1.0f, 1.7f, -1.f, true, kShallowY - 0.06f); // only on the slope to the deep
}

// What stands along a road (Devlog 072): kerb stones on a stone road, tufts of grass and field stones on a dirt road.
// `edge` = pieces of the outline in this tile (local coordinates). They are joined to lines first, so that kerb stones can be
// spaced evenly: each line gets a whole number of them, which makes them continue on the next tile without a gap.
class RoadDresser {
public:
    struct Piece {
        Vec2 a, b;
    };
    RoadDresser(const ChunkLook& l, bool isGrass, i32 tx, i32 ty, gfx::MeshBuilder& mesh) : look(l), grass(isGrass), o{static_cast<f32>(tx), static_cast<f32>(ty)}, out(mesh) {}

    template <class Height, class Outward>
    void alongEdge(std::vector<Piece>& edge, bool stone, Height&& height, Outward&& outward) {
        static thread_local std::vector<Vec2> line;
        auto near = [](Vec2 p, Vec2 q) { return std::abs(p.x - q.x) + std::abs(p.y - q.y) < 1e-4f; };
        while (!edge.empty()) {
            line.assign({edge.back().a, edge.back().b});
            edge.pop_back();
            for (bool grown = true; grown;) {
                grown = false;
                for (usize k = 0; k < edge.size(); ++k) {
                    const Piece e = edge[k];
                    if (near(e.a, line.back())) line.push_back(e.b);
                    else if (near(e.b, line.back())) line.push_back(e.a);
                    else if (near(e.a, line.front())) line.insert(line.begin(), e.b);
                    else if (near(e.b, line.front())) line.insert(line.begin(), e.a);
                    else continue;
                    edge[k] = edge.back();
                    edge.pop_back();
                    grown = true;
                    break;
                }
            }
            f32 total = 0.f;
            for (usize k = 1; k < line.size(); ++k) total += length(line[k] - line[k - 1]);
            constexpr f32 kKerb = 0.138f; // length of a kerb stone with its joint
            const int n = std::max(1, static_cast<int>(std::lround(total / (stone ? kKerb : 0.09f))));
            if (total < 0.04f) continue;
            const f32 step = total / static_cast<f32>(n);
            usize seg = 1;
            f32 before = 0.f; // length of the line up to line[seg - 1]
            for (int k = 0; k < n; ++k) {
                const f32 at = (static_cast<f32>(k) + 0.5f) * step;
                while (seg + 1 < line.size() && before + length(line[seg] - line[seg - 1]) < at) before += length(line[seg] - line[seg - 1]), ++seg;
                const Vec2 d = line[seg] - line[seg - 1];
                const f32 l = std::max(length(d), 1e-5f);
                const Vec2 p = line[seg - 1] + d * ((at - before) / l);
                // Side of the line away from the road
                Vec2 side{-d.y / l, d.x / l};
                if (!outward(p + side * 0.02f)) side = side * -1.f;
                if (stone) kerb(p + side * 0.012f, std::atan2(d.y, d.x), step / kKerb, height);
                else wild(p, side, height);
            }
        }
    }
    // Grass on the strip between the ruts
    template <class Height>
    void onStrip(Vec2 p, Height&& height) {
        if (!grass || roll(p, 70) > 0.55f) return;
        const Vec2 q{p.x + 0.05f * (roll(p, 71) - 0.5f), p.y + 0.02f * (roll(p, 72) - 0.5f)};
        put(look.tufts, q, height(q), 0.55f + 0.3f * roll(p, 73), 74);
    }

private:
    // Hash of the place, so that the same road looks the same after every rebuild.
    f32 roll(Vec2 p, u32 salt) const { return hash01(static_cast<i32>(std::lround((o.x + p.x) * 256.f)), static_cast<i32>(std::lround((o.y + p.y) * 256.f)), salt); }
    void put(std::span<const gfx::MeshBuilder> models, Vec2 p, f32 y, f32 scale, u32 salt) {
        if (models.empty()) return;
        const usize k = static_cast<usize>(roll(p, salt) * static_cast<f32>(models.size())) % models.size();
        bake(out, models[k], {o.x + p.x, y, o.y + p.y}, roll(p, salt + 1) * (2.f * gfx::kPi), scale, 0.85f + 0.3f * roll(p, salt + 2));
    }
    template <class Height>
    void kerb(Vec2 p, f32 ang, f32 stretch, Height&& height) {
        if (look.kerbs.empty()) return;
        const usize k = static_cast<usize>(roll(p, 80) * static_cast<f32>(look.kerbs.size())) % look.kerbs.size();
        const f32 turn = (roll(p, 81) < 0.5f ? 0.f : gfx::kPi) + 0.10f * (roll(p, 82) - 0.5f);
        bake(out, look.kerbs[k], {o.x + p.x, height(p) + kRoadLift, o.y + p.y}, ang + turn, 1.f, 0.82f + 0.3f * roll(p, 83), stretch);
    }
    template <class Height>
    void wild(Vec2 p, Vec2 side, Height&& height) {
        const f32 what = roll(p, 84);
        const Vec2 q = p + side * (0.005f + 0.05f * roll(p, 85));
        if (what < (grass ? 0.42f : 0.06f)) put(look.tufts, q, height(q) - 0.004f, 0.7f + 0.5f * roll(p, 86), 87);
        else if (what > (grass ? 0.90f : 0.84f)) put(look.stones, q, height(q) - 0.004f, 0.7f + 0.6f * roll(p, 90), 91);
    }
    const ChunkLook& look;
    bool grass;
    Vec2 o;
    gfx::MeshBuilder& out;
};

// Carriageway and rim of one road tile (not a bridge): a grid of kRoadCells x kRoadCells cells, cut along the lines 0 and 1
// of the field. Where a building follows, one more row reaches into its footprint. A dirt road is cut further along its
// centre line: into the two ruts, which are real dents, and the overgrown strip between them.
void addRoad(const Climate& cl, sim::BuildingDefs defs, i32 tx, i32 ty, const TileSurface& s, gfx::MeshBuilder& out, const ChunkLook& chunk) {
    const sim::World& w = cl.world;
    const RoadShape shape(w, defs, tx, ty);
    const GroundLook ground(cl, s, tx, ty);
    const usize type = std::min<usize>(w.at(tx, ty).roadType, sim::kRoadTypes - 1);
    const RoadLook& look = kRoadLook[type];
    const u32 layer = chunk.road[type];
    const f32 fx = static_cast<f32>(tx), fz = static_cast<f32>(ty);

    constexpr i32 kSide = kRoadCells + 3; // nodes per edge with the extra row on both sides
    constexpr int kNodes = kSide * kSide;
    struct Pt {
        f32 x = 0.f, z = 0.f; // local position
        RoadShape::Field f{};
    };
    enum Surface { Core, Rim, Strip, kSurfaces };
    Pt pts[kNodes];
    u32 shared[kSurfaces][kNodes]; // vertices of the uncut nodes, one per surface
    std::fill(&shared[0][0], &shared[0][0] + kSurfaces * kNodes, ~0u);
    auto coord = [](i32 i) { return i == 0 ? -kRoadReach : i == kSide - 1 ? 1.f + kRoadReach : static_cast<f32>(i - 1) / static_cast<f32>(kRoadCells); };
    for (i32 j = 0; j < kSide; ++j)
        for (i32 i = 0; i < kSide; ++i) {
            Pt& p = pts[j * kSide + i];
            p.x = coord(i);
            p.z = coord(j);
            const bool unused = (i == kSide - 1 && !shape.reaches(0)) || (i == 0 && !shape.reaches(1)) || (j == kSide - 1 && !shape.reaches(2)) || (j == 0 && !shape.reaches(3));
            if (!unused) p.f = shape.at(p.x, p.z); // the row into a footprint only where there is a building
        }

    auto groundAt = [&](f32 x, f32 z) { return heightAt(s, std::clamp(x, 0.f, 1.f), std::clamp(z, 0.f, 1.f)); };
    auto emit = [&](const Pt& p, Surface surface) {
        // The carriageway follows the ground just above it but never sinks below zero: towards a bank the beach falls away,
        // the road runs on level up to the bridge. The rim slopes down and ends just below the ground: a step there, however
        // small, would throw a dark line of shadow along the road.
        const f32 y0 = groundAt(p.x, p.z), y = std::max(y0, 0.f) + kRoadLift;
        const gfx::Vec3 at{fx + p.x, y, fz + p.z};
        const f32 shade = 1.f + 0.06f * wobble(at.x, at.z, 1.7f, 61);
        if (surface == Core) {
            out.setMaterial(gfx::matLayer(layer, gfx::kMatPlanar));
            const u32 c = gfx::mixRgb(look.edge, look.color, std::clamp(p.f.inner / 0.06f, 0.f, 1.f));
            const f32 rut = look.ruts ? std::max(0.f, 1.f - std::abs(p.f.line - kRutAt) / kRutHalf) : 0.f;
            return out.v({at.x, y - kRutDepth * rut, at.z}, gfx::scaleRgb(gfx::mixRgb(c, kRutColor, rut), shade));
        }
        const Look l = ground.at(p.x, p.z);
        if (surface == Strip) {
            out.setMaterial(l.mat);
            return out.v({at.x, y + 0.002f, at.z}, gfx::scaleRgb(l.color, 0.95f));
        }
        const f32 fade = std::clamp(p.f.g, 0.f, 1.f);
        const f32 blend = std::min(1.f, fade * 1.2f); // fully the ground before the rim dips into it
        out.setMaterial(gfx::mixRgb(gfx::matSplat(255, 0, 0), l.mat, blend)); // the weights are bytes like a colour, the kind stays
        return out.v({at.x, y * (1.f - fade) + (y0 - kRimDip) * fade, at.z}, gfx::mixRgb(gfx::scaleRgb(look.edge, shade), l.color, blend));
    };

    // Cutting polygons along lines of the field. Uncut corners are shared between the cells.
    struct Corner {
        Pt p;
        int node; // -1 = point on a cutting line
    };
    struct Poly {
        Corner c[12];
        int n = 0;
        Poly() {} // the corners stay uninitialised: there are many of these
        Poly(const Poly& o) : n(o.n) { std::copy(o.c, o.c + o.n, c); }
        Poly& operator=(const Poly&) = delete;
    };
    auto keep = [](const Poly& in, f32 RoadShape::Field::* value, f32 limit, f32 sign) { // the part with sign * (value - limit) >= 0
        Poly res;
        bool all = true, none = true; // most polygons are not touched by the line at all
        for (int k = 0; k < in.n; ++k) (sign * (in.c[k].p.f.*value - limit) >= 0.f ? none : all) = false;
        if (all) return in;
        if (none) return res;
        for (int k = 0; k < in.n; ++k) {
            const Corner &a = in.c[k], &b = in.c[(k + 1) % in.n];
            const f32 da = sign * (a.p.f.*value - limit), db = sign * (b.p.f.*value - limit);
            if (da >= 0.f) res.c[res.n++] = a;
            if ((da >= 0.f) != (db >= 0.f)) {
                const f32 t = da / (da - db);
                auto mix = [t](f32 u, f32 v) { return u + (v - u) * t; };
                Corner m{{mix(a.p.x, b.p.x), mix(a.p.z, b.p.z),
                          {mix(a.p.f.g, b.p.f.g), mix(a.p.f.inner, b.p.f.inner), mix(a.p.f.line, b.p.f.line), mix(a.p.f.strip, b.p.f.strip)}}, -1};
                m.p.f.*value = limit;
                res.c[res.n++] = m;
            }
        }
        return res;
    };
    auto add = [&](const Poly& p, Surface surface) {
        if (p.n < 3) return;
        u32 v[12];
        for (int k = 0; k < p.n; ++k) {
            if (p.c[k].node < 0) {
                v[k] = emit(p.c[k].p, surface);
                continue;
            }
            u32& slot = shared[surface][p.c[k].node];
            if (slot == ~0u) slot = emit(p.c[k].p, surface);
            v[k] = slot;
        }
        for (int k = 1; k + 1 < p.n; ++k) out.tri(v[0], v[k], v[k + 1]);
    };

    using F = RoadShape::Field;
    static thread_local std::vector<RoadDresser::Piece> edge;
    edge.clear();
    for (i32 j = 0; j + 1 < kSide; ++j)
        for (i32 i = 0; i + 1 < kSide; ++i) {
            const bool left = i == 0, right = i == kSide - 2, up = j == 0, down = j == kSide - 2;
            const bool beyond = left || right || up || down;
            if ((left || right) && (up || down)) continue;
            if ((right && !shape.reaches(0)) || (left && !shape.reaches(1)) || (down && !shape.reaches(2)) || (up && !shape.reaches(3))) continue;
            const int a = j * kSide + i, b = a + 1, c = b + kSide, d = a + kSide; // corners (0,0), (1,0), (1,1), (0,1)
            if (std::min({pts[a].f.g, pts[b].f.g, pts[c].f.g, pts[d].f.g}) >= 1.f) continue;
            // Split the cells the way the ground is folded, so that it does not poke through: a plain tile along its own diagonals.
            const bool main = s.fine || ((i - 1 < kRoadCells / 2) == (j - 1 < kRoadCells / 2));
            const int t0[3] = {a, b, main ? c : d}, t1[3] = {main ? a : b, c, d};
            for (const auto* t : {&t0, &t1}) {
                Poly cell;
                for (const int k : *t) cell.c[cell.n++] = {pts[k], k};
                const Poly core = keep(cell, &F::g, 0.f, -1.f);
                if (!look.ruts) {
                    add(core, Core);
                } else {
                    const Poly rest = keep(core, &F::strip, 0.f, 1.f);
                    add(keep(core, &F::strip, 0.f, -1.f), Strip);
                    // Cut at both edges and at the bottom of the rut
                    add(keep(rest, &F::line, kRutAt - kRutHalf, -1.f), Core);
                    add(keep(keep(rest, &F::line, kRutAt - kRutHalf, 1.f), &F::line, kRutAt, -1.f), Core);
                    add(keep(keep(rest, &F::line, kRutAt, 1.f), &F::line, kRutAt + kRutHalf, -1.f), Core);
                    add(keep(rest, &F::line, kRutAt + kRutHalf, 1.f), Core);
                }
                if (beyond) continue; // in front of the wall there is a yard, no grass to pass into
                add(keep(keep(cell, &F::g, 0.f, 1.f), &F::g, 1.f, -1.f), Rim);
                for (int k = 0; k < core.n; ++k) {
                    const Corner &p = core.c[k], &q = core.c[(k + 1) % core.n];
                    if (p.node < 0 && q.node < 0 && p.p.f.g == 0.f && q.p.f.g == 0.f) edge.push_back({{p.p.x, p.p.z}, {q.p.x, q.p.z}});
                }
            }
        }

    const Terrain terrain = w.at(tx, ty).terrain;
    RoadDresser dresser(chunk, terrain == Terrain::Grass || terrain == Terrain::Forest, tx, ty, out);
    auto foot = [&](Vec2 p) { return std::max(groundAt(p.x, p.y), 0.f); };
    dresser.alongEdge(edge, type == sim::kRoadStone, foot, [&](Vec2 p) { return shape.at(p.x, p.y).g > 0.f; });
    if (look.ruts)
        for (i32 j = 1; j + 2 < kSide; ++j)
            for (i32 i = 1; i + 2 < kSide; ++i) // each node once: the last row and column belong to the next tile
                if (const Pt& p = pts[j * kSide + i]; p.f.strip < -0.008f && p.f.g < -2.f) dresser.onStrip({p.x, p.z}, [&](Vec2 q) { return foot(q) + kRoadLift; });
    out.setMaterial(0);
}

// A bridge is a straight level deck above the river; its planks lie across the direction of travel.
void addBridge(const sim::World& w, sim::BuildingDefs defs, i32 tx, i32 ty, gfx::MeshBuilder& out, const ChunkLook& tex) {
    const u8 type = std::min<u8>(w.at(tx, ty).roadType, sim::kRoadTypes - 1);
    const u32 joins = roadJoins(w, defs, tx, ty);
    auto open = [&](u32 k) { return sim::isRoadAt(w, tx + kDir4[k].x, ty + kDir4[k].y) || (joins & (1u << k)); };
    const bool alongX = open(0) || open(1);
    out.setMaterial(type == sim::kRoadDirt ? gfx::matLayer(tex.bridge, gfx::kMatPlanar, alongX) : gfx::matLayer(tex.road[type], gfx::kMatPlanar));
    const f32 fx = static_cast<f32>(tx), fz = static_cast<f32>(ty);
    auto piece = [&](f32 lx0, f32 lz0, f32 lx1, f32 lz1) {
        auto p = [&](f32 lx, f32 lz) { return gfx::Vec3{fx + lx, kBridgeY, fz + lz}; };
        out.quad(p(lx0, lz0), p(lx0, lz1), p(lx1, lz1), p(lx1, lz0), kRoadLook[type].bridge);
    };
    constexpr f32 a = 0.5f - kBridgeHalf, b = 0.5f + kBridgeHalf;
    auto far = [&](u32 k) { return 1.f + ((joins & (1u << k)) ? kRoadReach : 0.f); };
    piece(a, a, b, b);
    if (open(0)) piece(b, a, far(0), b);
    if (open(1)) piece(1.f - far(1), a, a, b);
    if (open(2)) piece(a, b, b, far(2));
    if (open(3)) piece(a, 1.f - far(3), b, a);
    out.setMaterial(0);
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
    // Weights of the three corners of the triangle (at a node exactly 1 and 0: there the value of the node comes out bit for bit).
    if (splitsMainDiagonal(h00, h10, h11, h01)) // triangles 00-10-11 (u >= v) and 00-11-01
        return u >= v ? (1.f - u) * h00 + (u - v) * h10 + v * h11 : (1.f - v) * h00 + (v - u) * h01 + u * h11;
    // triangles 00-10-01 (u + v <= 1) and 10-11-01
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
    if (sim::isRiver(w.at(tx, ty).terrain)) return kBridgeY + kRoadLift; // on the deck, not in the river bed below it
    return std::max(ground, 0.f) + kRoadLift;
}

bool rayHit(const sim::World& w, gfx::Vec3 o, gfx::Vec3 d, Vec2& out) {
    if (!(d.y < -1e-6f)) return false;
    // Between the top of all terrain and the water line the ray can hit land; if it falls through, it hits the water. It
    // falls monotonically, so the first triangle hit along the way is the nearest.
    const f32 t0 = std::max(0.f, (kMaxY - o.y) / d.y), t1 = (kWaterY - o.y) / d.y;
    const gfx::Vec3 end = o + d * t1;
    out = {end.x, end.z};
    if (t1 <= t0) return true; // eye below the water line: cannot happen within the limits of the camera
    const gfx::Vec3 start = o + d * t0;
    // Grid traversal (Amanatides/Woo) over the tiles below the piece of ray [t0, t1], s = share of it.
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
                        if (std::max(std::max(h00, h10), std::max(h01, h11)) <= kWaterY) continue; // entirely under water: the water surface wins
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
    return true; // no land in the way: water surface (or open sea off the map)
}

u64 chunkHash(const sim::World& w, i32 cx, i32 cy, sim::BuildingDefs defs) {
    u64 h = 1469598103934665603ull; // FNV-1a
    constexpr i32 kRim = 2;
    // The height of a range depends on tiles further away (the fine mesh next door, plus kRangeReach) — on whether they are mountain.
    constexpr i32 kFar = 1 + kRangeReach;
    for (i32 y = cy * kChunk - kFar; y < (cy + 1) * kChunk + kFar; ++y)
        for (i32 x = cx * kChunk - kFar; x < (cx + 1) * kChunk + kFar; ++x) {
            if (x == cx * kChunk - kRim && y >= cy * kChunk - kRim && y < (cy + 1) * kChunk + kRim) x = (cx + 1) * kChunk + kRim; // covered below
            if (terrainAt(w, x, y) == Terrain::Mountain) h = (h ^ static_cast<u64>((x - cx * kChunk + kFar) * 64 + y - cy * kChunk + kFar)) * 1099511628211ull;
        }
    for (i32 y = cy * kChunk - kRim; y < (cy + 1) * kChunk + kRim; ++y)
        for (i32 x = cx * kChunk - kRim; x < (cx + 1) * kChunk + kRim; ++x) {
            u8 v = 0xFF;
            if (w.inBounds(x, y)) {
                const sim::Tile& t = w.at(x, y);
                v = static_cast<u8>(static_cast<u8>(t.terrain) | (t.roadOwner != 0 ? 0x80 : 0));
            }
            h = (h ^ v) * 1099511628211ull;
            // Roads also depend on their surface and on the buildings they lead to (Devlog 071).
            // Small things grow only where nothing is built (Devlog 073).
            if (v != 0xFF && !(v & 0x80) && w.at(x, y).building != 0 && sim::isLand(w.at(x, y).terrain)) h = (h ^ 0x100) * 1099511628211ull;
            if (v != 0xFF && (v & 0x80)) h = (h ^ (w.at(x, y).roadType | (roadJoins(w, defs, x, y) << 4))) * 1099511628211ull;
        }
    for (const sim::Deposit& o : w.deposits) { // the patch around a deposit reaches into the next tiles (Devlog 080)
        const i32 x = o.tile.x - cx * kChunk + kRim, y = o.tile.y - cy * kChunk + kRim;
        if (x < 0 || y < 0 || x >= kChunk + 2 * kRim || y >= kChunk + 2 * kRim) continue;
        h = (h ^ static_cast<u64>(0x1000000 + (x * 64 + y) * 16 + oreStep(o))) * 1099511628211ull;
    }
    return h;
}

void buildChunk(const sim::World& w, i32 cx, i32 cy, gfx::MeshBuilder& out, std::span<const gfx::MeshBuilder> trees, ChunkLook tex,
                sim::BuildingDefs defs) {
    const i32 x0 = cx * kChunk, y0 = cy * kChunk;
    const i32 x1 = std::min(x0 + kChunk, w.size.x), y1 = std::min(y0 + kChunk, w.size.y);
    if (x0 >= x1 || y0 >= y1 || x0 < 0 || y0 < 0) return;

    const Climate climate(w, cx, cy, tex.warm ? tex.warmGoods : 0u);
    // A node of the fine grid as a vertex.
    auto node = [&](i32 gi, i32 gj, f32 h) {
        const Look l = nodeLook(climate, gi, gj);
        out.mat = l.mat;
        return out.v({static_cast<f32>(gi) * kInvN, h, static_cast<f32>(gj) * kInvN}, l.color);
    };

    for (i32 ty = y0; ty < y1; ++ty)
        for (i32 tx = x0; tx < x1; ++tx) {
            const sim::Tile& tile = w.at(tx, ty);
            const Terrain t = tile.terrain;
            const TileSurface s = tileSurface(w, tx, ty);
            const f32 fx = static_cast<f32>(tx), fz = static_cast<f32>(ty);
            const i32 gx = tx * kN, gy = ty * kN;
            const bool warm = climate.warm(tx, ty);
            const ChunkLook& look = warm ? *tex.warm : tex; // what grows here

            if (s.fine && raised(s)) {
                addMountain(climate, tx, ty, s, out);
            } else if (s.fine) {
                // Grid of kFine x kFine cells; each is split along the flatter diagonal.
                const u32 first = static_cast<u32>(out.verts.size());
                for (i32 j = 0; j <= kN; ++j)
                    for (i32 i = 0; i <= kN; ++i) {
                        const f32 h = s.grid[j * (kN + 1) + i];
                        node(gx + i, gy + j, h);
                    }
                for (i32 j = 0; j < kN; ++j)
                    for (i32 i = 0; i < kN; ++i) {
                        const u32 q[4] = {first + static_cast<u32>(j * (kN + 1) + i), first + static_cast<u32>(j * (kN + 1) + i + 1),
                                          first + static_cast<u32>((j + 1) * (kN + 1) + i + 1), first + static_cast<u32>((j + 1) * (kN + 1) + i)};
                        const CellTris tr = cellTris(out.verts[q[0]].y, out.verts[q[1]].y, out.verts[q[2]].y, out.verts[q[3]].y);
                        out.tri(q[tr.a[0]], q[tr.a[1]], q[tr.a[2]]);
                        out.tri(q[tr.b[0]], q[tr.b[1]], q[tr.b[2]]);
                    }
            } else if (kindOf(t) != Kind::Deep) { // deep sea without a coast nearby: covered by the ground plane, no mesh
                // Fan around the middle. Where the neighbour has the fine mesh, the common edge gets its nodes — otherwise one
                // long edge would meet three short ones (T-junction) and gaps would flash when rasterising.
                const Look mid = tileLook(climate, tx, ty);
                out.mat = mid.mat;
                const u32 center = out.v({fx + 0.5f, s.center, fz + 0.5f}, mid.color);
                auto face = [&](u32 a, u32 b) { out.tri(a, b, center); };
                // Corners (0,0), (1,0), (1,1), (0,1) as nodes; edges in this order: z = 0, x = 1, z = 1, x = 0.
                constexpr struct {
                    i32 si, sj, di, dj, nx, ny; // start node, step along the edge, neighbour across it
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
                            face(prev, v);
                            prev = v;
                        }
                    face(prev, cornerV[(e + 1) & 3]);
                }
            }
            out.mat = 0;

            if (t == Terrain::Forest && tile.roadOwner == 0) {
                // Two or three trees per tile; position, size and shade of green from the hash of the coordinate.
                const int n = 2 + (hash01(tx, ty, 10) > 0.5f ? 1 : 0);
                for (int k = 0; k < n; ++k) {
                    const u32 salt = 20u + static_cast<u32>(k) * 8u;
                    // Each in its own sector around the middle, so that no tree stands inside another.
                    const f32 angle = (2.f * gfx::kPi) * (hash01(tx, ty, 11) + (static_cast<f32>(k) + 0.5f * hash01(tx, ty, salt)) / static_cast<f32>(n));
                    const f32 away = 0.23f + 0.13f * hash01(tx, ty, salt + 1);
                    f32 lx = 0.5f + away * std::cos(angle), lz = 0.5f + away * std::sin(angle);
                    // At the coast the tip of a tile is cut off: whoever would stand in the water there moves towards the middle.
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
                    // Kinds stand together (Devlog 075): stretches of conifers and of broadleaf trees, and within them groups of the same
                    // variant; a few stragglers everywhere and now and then something special. Everything from the hash and the
                    // place: the same forest looks the same on every rebuild.
                    const f32 chance = hash01(tx, ty, salt + 4), px = foot.x, pz = foot.z;
                    std::span<const gfx::MeshBuilder> kind = trees;
                    if (!look.rareTrees.empty() && hash01(tx, ty, salt + 6) < 0.014f) kind = look.rareTrees;
                    else if (warm) { // palms towards the sea, umbrella pines, olives and cypresses inland (Devlog 104)
                        const f32 palms = std::clamp(1.45f - 0.16f * climate.sea(tx, ty), 0.17f, 0.95f);
                        const bool palm = 0.5f + 0.42f * wobble(px, pz, 0.16f, 122) + 0.5f * (hash01(tx, ty, salt + 7) - 0.5f) < palms;
                        kind = (palm && !look.palms.empty()) || look.leafTrees.empty() ? look.palms : look.leafTrees;
                        if (kind.empty()) kind = trees;
                    } else if (!look.leafTrees.empty() && wobble(px, pz, 0.14f, 120) + 0.7f * (hash01(tx, ty, salt + 7) - 0.5f) > 0.f) kind = tex.leafTrees;
                    const f32 group = std::clamp(0.5f + 0.75f * wobble(px, pz, 0.27f, 121) + 0.7f * (chance - 0.5f), 0.f, 0.999f);
                    const gfx::MeshBuilder& tree = kind[static_cast<usize>((kind.data() != look.rareTrees.data() ? group : chance) * static_cast<f32>(kind.size())) % kind.size()];
                    bake(out, tree, foot, hash01(tx, ty, salt + 5) * (2.f * gfx::kPi), 0.8f + 0.45f * r, shade);
                }
            }

            // Lone palms on the beach (Devlog 104), in loose groups, leaning out over the water. They are scenery like the trees on the slopes:
            // no forest for a woodcutter, and gone as soon as something is built there or right beside it.
            if (warm && t == Terrain::Beach && !look.beachPalms.empty() && hash01(tx, ty, 160) < 0.10f + 0.20f * wobble(fx, fz, 0.30f, 161)) {
                bool free = tile.roadOwner == 0 && tile.building == 0;
                for (const IVec2 d : kDir4)
                    if (w.inBounds(tx + d.x, ty + d.y)) free = free && !(sim::isLand(w.at(tx + d.x, ty + d.y).terrain) && w.at(tx + d.x, ty + d.y).building != 0);
                const f32 lx = 0.3f + 0.4f * hash01(tx, ty, 162), lz = 0.3f + 0.4f * hash01(tx, ty, 163), y = heightAt(s, lx, lz);
                if (free && y > kWaterY + 0.05f) {
                    const f32 dx = climate.sea(tx - 1, ty) - climate.sea(tx + 1, ty), dz = climate.sea(tx, ty - 1) - climate.sea(tx, ty + 1); // towards the sea
                    const f32 ang = std::atan2(dz, dx) + 1.4f * (hash01(tx, ty, 164) - 0.5f);
                    const usize kind = static_cast<usize>(hash01(tx, ty, 165) * static_cast<f32>(look.beachPalms.size())) % look.beachPalms.size();
                    bake(out, look.beachPalms[kind], {fx + lx, y - 0.02f, fz + lz}, ang, 0.8f + 0.4f * hash01(tx, ty, 166), 0.9f + 0.25f * hash01(tx, ty, 167));
                }
            }

            // Conifers climb the lower slopes in loose groups and get smaller on the way up (Devlog 076). On a warm island shrubs do, with
            // a dry tree here and there (Devlog 104).
            // Not in front of the ore: it has to be seen (Devlog 080).
            const i32 deposit = t == Terrain::Mountain ? sim::depositAt(w, tx, ty) : -1;
            if (t == Terrain::Mountain && deposit < 0 && tile.building == 0 && !trees.empty())
                for (u32 k = 0; k < 3; ++k) {
                    const u32 salt = 140u + k * 8u;
                    const f32 lx = 0.1f + 0.8f * hash01(tx, ty, salt), lz = 0.1f + 0.8f * hash01(tx, ty, salt + 1), y = heightAt(s, lx, lz);
                    if (y > 1.35f || oreAt(w, fx + lx, fz + lz).near > 0.f || hash01(tx, ty, salt + 2) > 0.40f + 0.55f * wobble(fx + lx, fz + lz, 0.33f, 138)) continue;
                    const std::span<const gfx::MeshBuilder> pool = !warm ? trees : k == 0 ? look.leafTrees : look.bushes;
                    if (pool.empty()) continue;
                    const usize kind = static_cast<usize>(hash01(tx, ty, salt + 3) * static_cast<f32>(pool.size())) % pool.size();
                    bake(out, pool[kind], {fx + lx, y - 0.05f, fz + lz}, hash01(tx, ty, salt + 4) * (2.f * gfx::kPi), 0.85f - 0.28f * y + 0.2f * hash01(tx, ty, salt + 5),
                         0.85f + 0.3f * hash01(tx, ty, salt + 6));
                }

            if (deposit >= 0) addOre(look, w.deposits[static_cast<usize>(deposit)], s, out);
            else if (sim::isLand(t) && tile.roadOwner == 0 && tile.building == 0) addNature(look, t, climate.dry(tx, ty), tx, ty, s, out);

            if (t == Terrain::Water || t == Terrain::River) addReef(tex, t, tx, ty, s, out);

            if (tile.roadOwner != 0) {
                if (sim::isRiver(t)) addBridge(w, defs, tx, ty, out, tex);
                else addRoad(climate, defs, tx, ty, s, out, look);
            }
        }
}

} // namespace neuland::terrain3d
