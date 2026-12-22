#include "sim/deposits.h"

#include "core/log.h"
#include "sim/trade.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace neuland::sim {

namespace {

constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
// Origins of the eight 2x2 sites that share an edge with the tile (0, 0)
constexpr IVec2 kSites[8] = {{1, -1}, {1, 0}, {-2, -1}, {-2, 0}, {-1, 1}, {0, 1}, {-1, -2}, {0, -2}};
constexpr i32 kOpenRadius = 4; // how far around a deposit the free ground counts

bool level(Terrain t) { return t == Terrain::Grass || t == Terrain::Forest || t == Terrain::Beach; }

// Scatters equally good places. Depends on the place alone.
i32 scatter(IVec2 p, i32 range) {
    u32 h = static_cast<u32>(p.x) * 374761393u + static_cast<u32>(p.y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return static_cast<i32>(h % static_cast<u32>(range));
}

// `land` = mark of the tiles a site may use (empty = all), `free` = only a site on which nothing stands.
bool hasSite(const World& w, IVec2 tile, const std::vector<u32>& land, u32 mark, bool free) {
    const u8 island = w.at(tile.x, tile.y).island;
    return std::any_of(std::begin(kSites), std::end(kSites), [&](IVec2 s) {
        for (i32 y = tile.y + s.y; y < tile.y + s.y + 2; ++y)
            for (i32 x = tile.x + s.x; x < tile.x + s.x + 2; ++x) {
                if (!w.inBounds(x, y)) return false;
                const Tile& t = w.at(x, y);
                if (t.island != island || !level(t.terrain) || (free && (t.building != 0 || t.roadOwner != 0))) return false;
                if (!land.empty() && land[static_cast<usize>(y) * static_cast<usize>(w.size.x) + static_cast<usize>(x)] != mark) return false;
            }
        return true;
    });
}

// Marks the connected pieces of land roads can cover (a river can be bridged, a mountain cannot be crossed) in `land`, counting
// on from `last`. Returns the mark of the largest piece, 0 = the island has none.
u32 mainLand(const World& w, const Island& isl, std::vector<u32>& land, u32& last) {
    std::vector<IVec2> open;
    u32 best = 0;
    usize bestSize = 0;
    auto visit = [&](IVec2 p, u32 mark) {
        if (!w.inBounds(p.x, p.y)) return;
        const Tile& t = w.at(p.x, p.y);
        u32& m = land[static_cast<usize>(p.y) * static_cast<usize>(w.size.x) + static_cast<usize>(p.x)];
        if (m != 0 || t.island != isl.id || !(level(t.terrain) || isRiver(t.terrain))) return;
        m = mark;
        open.push_back(p);
    };
    for (i32 y = isl.bbox.y; y < isl.bbox.bottom(); ++y)
        for (i32 x = isl.bbox.x; x < isl.bbox.right(); ++x) {
            open.clear();
            visit({x, y}, last + 1);
            if (open.empty()) continue;
            ++last;
            for (usize i = 0; i < open.size(); ++i)
                for (const IVec2 d : kN4) visit(open[i] + d, last);
            if (open.size() > bestSize) {
                bestSize = open.size();
                best = last;
            }
        }
    return best;
}

} // namespace

bool depositHasSite(const World& w, IVec2 tile) { return w.inBounds(tile.x, tile.y) && hasSite(w, tile, {}, 0, true); }

i32 depositAt(const World& w, i32 x, i32 y) {
    for (usize i = 0; i < w.deposits.size(); ++i)
        if (w.deposits[i].tile.x == x && w.deposits[i].tile.y == y) return static_cast<i32>(i);
    return -1;
}

namespace {
bool touches(IVec2 tile, IVec2 origin, IVec2 fp) { // shares an edge with the rectangle, corners do not count
    const i32 dx = std::max({0, origin.x - tile.x, tile.x - (origin.x + fp.x - 1)}), dy = std::max({0, origin.y - tile.y, tile.y - (origin.y + fp.y - 1)});
    return dx + dy == 1;
}

// The mine a deposit belongs to, 0 = none.
BuildingHandle minerOf(const World& w, BuildingDefs defs, const Deposit& o) {
    BuildingHandle best = 0;
    for (const IVec2 d : kN4) { // whatever touches the tile stands on one of its neighbours
        const IVec2 p = o.tile + d;
        if (!w.inBounds(p.x, p.y)) continue;
        const BuildingHandle h = w.at(p.x, p.y).building;
        const Building* b = w.building(h);
        if (!b || b->def >= defs.size() || defs[b->def].depositGood != o.good) continue;
        if (best == 0 || b->builtTick < w.buildings[best].builtTick || (b->builtTick == w.buildings[best].builtTick && h < best)) best = h;
    }
    return best;
}
} // namespace

PlaceError mineSite(const World& w, BuildingDefs defs, const BuildingDef& d, IVec2 origin, IVec2 fp, i32* index) {
    PlaceError err = PlaceError::NoDeposit;
    for (usize i = 0; i < w.deposits.size(); ++i) {
        const Deposit& o = w.deposits[i];
        if (o.good != d.depositGood || !touches(o.tile, origin, fp)) continue;
        if (index) *index = static_cast<i32>(i);
        if (o.amount <= 0) err = PlaceError::DepositEmpty;
        else if (minerOf(w, defs, o) != 0) err = PlaceError::DepositTaken;
        else return PlaceError::None;
    }
    return err;
}

namespace {
// Could d stand here as far as the ground goes: free and level, on this island, a tile away from every building and, with a
// `player`, in reach of one of its hubs? Looks neither at the road nor at the cost.
bool siteUsable(const World& w, BuildingDefs defs, const BuildingDef& d, IVec2 origin, u8 island, u8 player) {
    const IVec2 fp = d.footprint;
    for (i32 y = origin.y; y < origin.y + fp.y; ++y)
        for (i32 x = origin.x; x < origin.x + fp.x; ++x) {
            if (!w.inBounds(x, y)) return false;
            const Tile& t = w.at(x, y);
            if (t.island != island || t.building != 0 || t.roadOwner != 0 || !(d.terrainMask & terrainBit(t.terrain == Terrain::Forest ? Terrain::Grass : t.terrain))) return false; // a forest is felled
        }
    for (i32 y = origin.y - 1; y <= origin.y + fp.y; ++y) // the AI leaves a tile between two buildings (findBuildSpot)
        for (i32 x = origin.x - 1; x <= origin.x + fp.x; ++x)
            if (const Building* b = w.buildingAt(x, y); b && b->def < defs.size() && !defs[b->def].field) return false;
    if (player == 0) return true;
    // The oldest hub that covers the site has to be one of the party, as in territoryCheck: a river site in the building area
    // of a native village is no site (Devlog 097). Whether the hub has a road is the business of the caller.
    usize oldest = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& h = w.buildings[i];
        if (!h.alive || h.island != island || h.def >= defs.size() || !defs[h.def].hub || footprintDistance(origin, fp, h.origin, footprintOf(defs, h)) > defs[h.def].radius) continue;
        if (oldest == 0 || h.builtTick < w.buildings[oldest].builtTick) oldest = i;
    }
    return oldest != 0 && w.buildings[oldest].owner == player;
}

// Calls `found` with every free site for a mine of d beside o, in a fixed order, until it returns true.
template <class F> void eachMineSite(const World& w, BuildingDefs defs, const BuildingDef& d, const Deposit& o, u8 player, F&& found) {
    const IVec2 fp = d.footprint;
    if (o.good != d.depositGood || o.amount <= 0 || !w.inBounds(o.tile.x, o.tile.y)) return;
    const u8 island = w.at(o.tile.x, o.tile.y).island;
    for (i32 y = o.tile.y - fp.y; y <= o.tile.y + 1; ++y)
        for (i32 x = o.tile.x - fp.x; x <= o.tile.x + 1; ++x)
            if (mineSite(w, defs, d, {x, y}, fp) == PlaceError::None && siteUsable(w, defs, d, {x, y}, island, player) && found(IVec2{x, y})) return;
}
} // namespace

void freeRiverSites(const World& w, BuildingDefs defs, u16 def, u8 island, u8 player, std::vector<IVec2>& out) {
    out.clear();
    if (def >= defs.size() || island == 0 || island > w.islands.size() || !defs[def].river) return;
    const BuildingDef& d = defs[def];
    const IVec2 fp = d.footprint;
    const IRect box = w.islands[island - 1].bbox;
    auto river = [&](i32 x, i32 y) { return w.inBounds(x, y) && isRiver(w.at(x, y).terrain) && w.at(x, y).island == island; };
    struct Site {
        i32 tiles;
        IVec2 at;
    };
    static thread_local std::vector<Site> sites; // scratch only (THREADING.md R7)
    sites.clear();
    for (i32 y = box.y - fp.y; y < box.bottom(); ++y)
        for (i32 x = box.x - fp.x; x < box.right(); ++x) {
            bool beside = false; // the cheap test first: most of an island is nowhere near its river
            for (i32 k = 0; k < fp.x && !beside; ++k) beside = river(x + k, y - 1) || river(x + k, y + fp.y);
            for (i32 k = 0; k < fp.y && !beside; ++k) beside = river(x - 1, y + k) || river(x + fp.x, y + k);
            if (!beside || !siteUsable(w, defs, d, {x, y}, island, player)) continue;
            const i32 tiles = std::min(d.resource.tiles, claimableResourceTiles(w, defs, def, {x, y}, player, 0));
            if (d.resource.active() && tiles * 2 < d.resource.tiles) continue;
            sites.push_back({tiles, {x, y}});
        }
    std::stable_sort(sites.begin(), sites.end(), [](const Site& a, const Site& b) { return a.tiles > b.tiles; });
    for (const Site& s : sites) out.push_back(s.at);
}

void freeSeaSites(const World& w, BuildingDefs defs, u16 def, u8 island, u8 player, IVec2 near, usize limit, std::vector<IVec2>& out) {
    out.clear();
    if (def >= defs.size() || island == 0 || island > w.islands.size() || defs[def].production.ship < 0) return;
    const BuildingDef& d = defs[def];
    const IVec2 fp = d.footprint;
    const IRect box = w.islands[island - 1].bbox;
    static thread_local std::vector<IVec2> coast; // scratch only (THREADING.md R7)
    coast.clear();
    for (i32 y = box.y; y < box.bottom(); ++y)
        for (i32 x = box.x; x < box.right(); ++x)
            if (w.at(x, y).island == island && waterNextTo(w, {x, y}, fp).x >= 0) coast.push_back({x, y});
    std::stable_sort(coast.begin(), coast.end(), [&](IVec2 p, IVec2 q) { return footprintDistance(p, fp, near, {1, 1}) < footprintDistance(q, fp, near, {1, 1}); });
    // Water all the way to the edge of the map in one of the four directions is the open sea. Only where that does not settle it
    // the whole sea is flooded, once: on a large map that alone costs a millisecond.
    std::span<const u8> sea;
    auto open = [&](IVec2 q) {
        for (const IVec2 n : kN4) {
            IVec2 p = q;
            while (w.inBounds(p.x, p.y) && isWater(w.at(p.x, p.y).terrain)) p = {p.x + n.x, p.y + n.y};
            if (!w.inBounds(p.x, p.y)) return true;
        }
        if (sea.empty()) sea = openSea(w);
        return sea[static_cast<usize>(q.y) * static_cast<usize>(w.size.x) + static_cast<usize>(q.x)] != 0;
    };
    for (const IVec2 at : coast) {
        if (out.size() >= limit) break;
        if (siteUsable(w, defs, d, at, island, player) && open(waterNextTo(w, at, fp))) out.push_back(at);
    }
}

IVec2 freeMineSite(const World& w, BuildingDefs defs, const BuildingDef& d, const Deposit& o, u8 player) {
    IVec2 at{-1, -1};
    eachMineSite(w, defs, d, o, player, [&](IVec2 p) { at = p; return true; });
    return at;
}

void freeMineSites(const World& w, BuildingDefs defs, const BuildingDef& d, const Deposit& o, u8 player, std::vector<IVec2>& out) {
    eachMineSite(w, defs, d, o, player, [&](IVec2 p) { out.push_back(p); return false; });
}

bool depositInReach(const World& w, BuildingDefs defs, const BuildingDef& d, u8 island, u8 player) {
    return std::any_of(w.deposits.begin(), w.deposits.end(), [&](const Deposit& o) {
        return w.inBounds(o.tile.x, o.tile.y) && w.at(o.tile.x, o.tile.y).island == island && freeMineSite(w, defs, d, o, player).x >= 0;
    });
}

i32 depositOf(const World& w, BuildingDefs defs, BuildingHandle h) {
    const Building* b = w.building(h);
    if (!b || b->def >= defs.size() || defs[b->def].depositGood < 0) return -1;
    i32 empty = -1;
    for (usize i = 0; i < w.deposits.size(); ++i) {
        const Deposit& o = w.deposits[i];
        if (o.good != defs[b->def].depositGood || !touches(o.tile, b->origin, footprintOf(defs, *b)) || minerOf(w, defs, o) != h) continue;
        if (o.amount > 0) return static_cast<i32>(i);
        if (empty < 0) empty = static_cast<i32>(i);
    }
    return empty;
}

u8 siteRot(const World& w, const BuildingDef& d, IVec2 origin, u8 rot) {
    if (d.river) { // a paper mill turns its front (the water wheel) to the side with the most river beside it (Devlog 092)
        const IVec2 fp = rotFootprint(d.footprint, rot);
        i32 count[4] = {0, 0, 0, 0}; // south, east, north, west: the way the front looks at rotation 0..3
        auto add = [&](i32 side, i32 x, i32 y) {
            if (w.inBounds(x, y) && isRiver(w.at(x, y).terrain)) ++count[side];
        };
        for (i32 x = origin.x; x < origin.x + fp.x; ++x) {
            add(0, x, origin.y + fp.y);
            add(2, x, origin.y - 1);
        }
        for (i32 y = origin.y; y < origin.y + fp.y; ++y) {
            add(1, origin.x + fp.x, y);
            add(3, origin.x - 1, y);
        }
        i32 best = 0;
        for (i32 k = 1; k < 4; ++k)
            if (count[k] > count[best]) best = k;
        return count[best] > 0 ? static_cast<u8>(best) : rot;
    }
    if (d.depositGood < 0) return rot;
    const IVec2 fp = rotFootprint(d.footprint, rot);
    const Deposit* at = nullptr;
    for (const Deposit& o : w.deposits) // the one it will work; an empty one only if there is no other
        if (o.good == d.depositGood && touches(o.tile, origin, fp) && (!at || (at->amount <= 0 && o.amount > 0))) at = &o;
    if (!at) return rot;
    // The front of a building looks south at rotation 0, east at 1, north at 2, west at 3 (gfx::Xform::footprint).
    if (at->tile.y < origin.y) return 0;
    if (at->tile.x < origin.x) return 1;
    return at->tile.y >= origin.y + fp.y ? 2 : 3;
}

void placeDeposits(World& w, std::span<const DepositRule> rules, BuildingDefs defs) {
    if (rules.empty()) return;
    const usize before = w.deposits.size();
    std::vector<u32> land(w.tiles.size(), 0);
    u32 marks = 0;
    struct Candidate {
        IVec2 tile;
        i32 score;
    };
    std::vector<Candidate> found;
    for (const Island& isl : w.islands) {
        if (std::any_of(w.deposits.begin(), w.deposits.begin() + static_cast<std::ptrdiff_t>(before),
                        [&](const Deposit& o) { return w.inBounds(o.tile.x, o.tile.y) && w.at(o.tile.x, o.tile.y).island == isl.id; }))
            continue;
        const u32 main = mainLand(w, isl, land, marks);
        for (const Building& b : w.buildings) { // nobody may ever build in the area of a village
            if (!b.alive || b.island != isl.id || b.def >= defs.size() || !defs[b.def].village.active) continue;
            const IVec2 fp = footprintOf(defs, b);
            const i32 r = defs[b.def].radius;
            for (i32 y = std::max(0, b.origin.y - r); y < std::min(w.size.y, b.origin.y + fp.y + r); ++y)
                for (i32 x = std::max(0, b.origin.x - r); x < std::min(w.size.x, b.origin.x + fp.x + r); ++x)
                    land[static_cast<usize>(y) * static_cast<usize>(w.size.x) + static_cast<usize>(x)] = 0;
        }
        found.clear();
        for (i32 y = isl.bbox.y; y < isl.bbox.bottom(); ++y)
            for (i32 x = isl.bbox.x; x < isl.bbox.right(); ++x) {
                const Tile& t = w.at(x, y);
                if (t.island != isl.id || t.terrain != Terrain::Mountain || t.building != 0) continue;
                // Best with a free site on the main land; on a crowded or odd island one that must be cleared first, then any
                // mountain at all: an island with mountains is never without ore.
                const i32 site = hasSite(w, {x, y}, land, main, true) ? 2 : hasSite(w, {x, y}, land, main, false) ? 1 : 0;
                i32 open = 0, rock = 0;
                for (i32 dy = -kOpenRadius; dy <= kOpenRadius; ++dy)
                    for (i32 dx = -kOpenRadius; dx <= kOpenRadius; ++dx) {
                        if (!w.inBounds(x + dx, y + dy)) continue;
                        const Tile& n = w.at(x + dx, y + dy);
                        if (n.island != isl.id) continue;
                        if (level(n.terrain) && n.building == 0 && n.roadOwner == 0) ++open;
                        if (std::max(std::abs(dx), std::abs(dy)) == 1 && n.terrain == Terrain::Mountain) ++rock;
                    }
                // Wide open ground in front, and more than a speck of rock behind it
                found.push_back({{x, y}, site * 1000 + std::min(open, 45) + (rock >= 3 ? 30 : 0) + scatter({x, y}, 25)});
            }
        if (found.empty()) {
            log::info("deposits: island {} '{}' has no mountain, no ore there", isl.id, isl.name);
            continue;
        }
        const usize first = w.deposits.size();
        for (const DepositRule& r : rules) {
            if (r.good < 0 || r.amount <= 0) continue;
            const i32 count = isl.landTiles >= r.largeFrom ? r.countLarge : r.count;
            for (i32 k = 0; k < count; ++k) {
                const Candidate* best = nullptr;
                i32 bestScore = -1;
                for (const Candidate& c : found) {
                    i32 apart = 4 * kDepositDistance;
                    for (usize i = first; i < w.deposits.size(); ++i)
                        apart = std::min(apart, std::max(std::abs(c.tile.x - w.deposits[i].tile.x), std::abs(c.tile.y - w.deposits[i].tile.y)));
                    if (apart == 0) continue;
                    // Two deposits side by side would be one large one: too close is worse than a site that must be cleared.
                    const i32 score = c.score + (apart >= kDepositDistance ? 2000 : 0) + apart;
                    if (score > bestScore) { // a tie goes to the first one in row order
                        best = &c;
                        bestScore = score;
                    }
                }
                if (!best) break; // a single mountain tile
                w.deposits.push_back({best->tile, r.good, r.amount, r.amount});
                log::info("deposits: island {} '{}' — good {} at {}/{}", isl.id, isl.name, r.good, best->tile.x, best->tile.y);
            }
        }
    }
}

} // namespace neuland::sim
