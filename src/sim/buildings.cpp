#include "sim/buildings.h"

#include "core/log.h"
#include "sim/deposits.h"
#include "sim/roads.h"

#include <algorithm>

namespace neuland::sim {

namespace {

constexpr IVec2 kNeighbors4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

// Arbeitsspeicher der Pruefpfade (canPlace, kontorSpot, inHubReach ohne hubActive). Thread-gebunden,
// nie geteilt (R7 in THREADING.md). Wer eine Spanne auf rs.hubActive haelt, darf roadReach nicht erneut
// aufrufen — deshalb reichen die inneren Helfer die Spanne durch, statt selbst neu zu rechnen.
RoadScratch& checkScratch() {
    static thread_local RoadScratch rs;
    return rs;
}

bool hasWaterNeighbor(const World& w, IVec2 p) {
    for (const IVec2 n : kNeighbors4) {
        const IVec2 q = p + n;
        if (w.inBounds(q.x, q.y) && isWater(w.at(q.x, q.y).terrain)) return true;
    }
    return false;
}

bool hasRiverNeighbor(const World& w, IVec2 p, u8 island) {
    for (const IVec2 n : kNeighbors4) {
        const IVec2 q = p + n;
        if (w.inBounds(q.x, q.y) && isRiver(w.at(q.x, q.y).terrain) && w.at(q.x, q.y).island == island) return true;
    }
    return false;
}

u8 adjacentLandIsland(const World& w, IVec2 p) {
    for (const IVec2 n : kNeighbors4) {
        const IVec2 q = p + n;
        if (w.inBounds(q.x, q.y) && isLand(w.at(q.x, q.y).terrain)) return w.at(q.x, q.y).island;
    }
    return 0;
}

PlaceError canPlaceDef(const World& w, BuildingDefs defs, const BuildingDef& d, IVec2 origin, u8 player,
                       std::span<const u8> hubActive, u8* islandOut, u8 rot = 0) {
    if (!unlocked(w, d, player)) return PlaceError::Locked; // first: no place in the world would do
    u8 island = 0;
    bool coastOk = !d.coast;
    bool riverOk = !d.river;
    const IVec2 fp = rotFootprint(d.footprint, rot); // M23.5: an odd rotation transposes (shipyard 3x2 -> 2x3)
    for (i32 dy = 0; dy < fp.y; ++dy) {
        for (i32 dx = 0; dx < fp.x; ++dx) {
            const IVec2 p{origin.x + dx, origin.y + dy};
            if (!w.inBounds(p.x, p.y)) return PlaceError::OutOfBounds;
            const Tile& t = w.at(p.x, p.y);
            // Clearing: forest counts as grass if the def allows grass; the tile is cleared when it is placed (placeBuilding/
            // placeRoad). Mountains stay closed, pure water defs (pier) are not affected.
            const Terrain eff = (t.terrain == Terrain::Forest && (d.terrainMask & terrainBit(Terrain::Grass))) ? Terrain::Grass : t.terrain;
            if (!(d.terrainMask & terrainBit(eff))) return PlaceError::BadTerrain;
            // Bridge (Devlog 029): only roads with `bridge` have River in their mask; for the bank rule see hasBank
            if (isRiver(t.terrain) && !hasBank(w, p, t.island)) return PlaceError::NoBank;
            // A better road over an own one is an upgrade (Devlog 071); any other road or building blocks (M19).
            const bool upgrade = d.road && t.roadOwner != 0 && t.roadOwner == player && t.roadType < d.roadLevel;
            if (t.building != 0 || (t.roadOwner != 0 && !upgrade)) return PlaceError::Occupied;
            if (isLand(t.terrain)) {
                if (island == 0) island = t.island;
                else if (island != t.island) return PlaceError::MixedIsland;
            }
            if (!coastOk && hasWaterNeighbor(w, p)) coastOk = true;
            if (!riverOk && hasRiverNeighbor(w, p, t.island)) riverOk = true;
        }
    }
    if (island == 0) {
        // Pure water building (pier): the island of the land beside it
        for (i32 dy = 0; dy < fp.y && island == 0; ++dy)
            for (i32 dx = 0; dx < fp.x && island == 0; ++dx)
                island = adjacentLandIsland(w, {origin.x + dx, origin.y + dy});
        if (island == 0) return PlaceError::NoIsland;
    }
    if (d.fertilityGood >= 0) {
        const u32 bit = 1u << static_cast<u32>(d.fertilityGood);
        if (!(w.islands[island - 1].fertilityMask & bit)) return PlaceError::NoFertility;
    }
    if (!coastOk) return PlaceError::NoCoast;
    if (!riverOk) return PlaceError::NoRiver;
    if (d.depositGood >= 0)
        if (const PlaceError e = mineSite(w, defs, d, origin, fp); e != PlaceError::None) return e; // Devlog 082
    // Fields and pastures only in the resource radius of a matching farm of one's *own*
    if (d.field && d.fieldFor >= 0 && !coveredByResourceOwner(w, defs, origin, island, player, d.fieldFor, 0))
        return PlaceError::NoResourceOwner;
    // Territory (M12): a foreign building area always blocks, also trading post and pier, which are exempt from the own
    // build radius (buildable=false). The positive radius applies to buildable defs only, see buildings.h.
    const Territory terr = territoryCheck(w, defs, island, player, origin, fp, hubActive);
    if (terr == Territory::Foreign) return PlaceError::ForeignTerritory;
    if (d.buildable && terr == Territory::NoOwnHub) return PlaceError::OutOfReach;
    // Materials last (errors of the place come first in the ghost text)
    if (d.buildable && !hasMaterials(w, d, island, player, origin)) return PlaceError::NoMaterials;
    if (islandOut) *islandOut = island;
    return PlaceError::None;
}

// Erstes Wasser-Tile 4-adjazent zum Footprint, auf das der Anleger passt; (-1,-1) wenn keins.
// Water connected to the edge of the map, the open sea (Devlog 091): 1 per tile. A lake or a closed lagoon is not, a ship
// there can go nowhere. Thread-bound like checkScratch: kontorSpot also runs on the planner threads of the AI.
std::span<const u8> openSea(const World& w) {
    static thread_local std::vector<u8> sea;
    static thread_local std::vector<IVec2> todo;
    sea.assign(static_cast<usize>(w.size.x) * static_cast<usize>(w.size.y), 0);
    todo.clear();
    auto visit = [&](i32 x, i32 y) {
        if (!w.inBounds(x, y) || !isWater(w.at(x, y).terrain)) return;
        u8& s = sea[static_cast<usize>(y) * static_cast<usize>(w.size.x) + static_cast<usize>(x)];
        if (s) return;
        s = 1;
        todo.push_back({x, y});
    };
    for (i32 x = 0; x < w.size.x; ++x) {
        visit(x, 0);
        visit(x, w.size.y - 1);
    }
    for (i32 y = 0; y < w.size.y; ++y) {
        visit(0, y);
        visit(w.size.x - 1, y);
    }
    for (usize i = 0; i < todo.size(); ++i)
        for (const IVec2 n : kNeighbors4) visit(todo[i].x + n.x, todo[i].y + n.y);
    return sea;
}

bool isSea(const World& w, std::span<const u8> sea, IVec2 q) {
    return !sea.empty() && w.inBounds(q.x, q.y) && sea[static_cast<usize>(q.y) * static_cast<usize>(w.size.x) + static_cast<usize>(q.x)] != 0;
}

// Does the footprint touch the open sea on one of its sides?
bool touchesSea(const World& w, std::span<const u8> sea, IVec2 origin, IVec2 fp) {
    for (i32 dy = 0; dy < fp.y; ++dy)
        for (i32 dx = 0; dx < fp.x; ++dx)
            for (const IVec2 n : kNeighbors4)
                if (isSea(w, sea, {origin.x + dx + n.x, origin.y + dy + n.y})) return true;
    return false;
}

// The water tile for the pier beside a footprint; with `sea`, one on the open sea first (Devlog 091).
IVec2 pierSpot(const World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, u16 pierDef, u8 player,
               std::span<const u8> hubActive, std::span<const u8> sea = {}) {
    if (pierDef >= defs.size()) return {-1, -1};
    for (int pass = sea.empty() ? 1 : 0; pass < 2; ++pass)
        for (i32 dy = 0; dy < fp.y; ++dy)
            for (i32 dx = 0; dx < fp.x; ++dx)
                for (const IVec2 n : kNeighbors4) {
                    const IVec2 q{origin.x + dx + n.x, origin.y + dy + n.y};
                    if (q.x >= origin.x && q.x < origin.x + fp.x && q.y >= origin.y && q.y < origin.y + fp.y) continue;
                    if (pass == 0 && !isSea(w, sea, q)) continue;
                    u8 found = 0;
                    if (canPlaceDef(w, defs, defs[pierDef], q, player, hubActive, &found) == PlaceError::None && found == island) return q;
                }
    return {-1, -1};
}

} // namespace

bool footprintHasTerrain(const World& w, IVec2 origin, IVec2 fp, Terrain t) {
    for (i32 dy = 0; dy < fp.y; ++dy)
        for (i32 dx = 0; dx < fp.x; ++dx)
            if (w.inBounds(origin.x + dx, origin.y + dy) && w.at(origin.x + dx, origin.y + dy).terrain == t) return true;
    return false;
}

bool hasBank(const World& w, IVec2 p, u8 island) {
    auto bank = [&](IVec2 q) {
        if (!w.inBounds(q.x, q.y)) return false;
        const Tile& t = w.at(q.x, q.y);
        return t.island == island && isLand(t.terrain) && !isRiver(t.terrain);
    };
    for (const IVec2 n : kNeighbors4)
        if (bank(p + n)) return true;
    for (const IVec2 n : kNeighbors4) {
        const IVec2 q = p + n;
        if (!w.inBounds(q.x, q.y) || !isRiver(w.at(q.x, q.y).terrain) || w.at(q.x, q.y).island != island) continue;
        for (const IVec2 m : kNeighbors4)
            if (bank(q + m)) return true;
    }
    return false;
}

const char* placeErrorName(PlaceError e) {
    switch (e) {
    case PlaceError::None: return "ok";
    case PlaceError::BadDef: return "unknown building type";
    case PlaceError::NotBuildable: return "cannot be built";
    case PlaceError::OutOfBounds: return "off the map";
    case PlaceError::BadTerrain: return "unsuitable ground";
    case PlaceError::Occupied: return "occupied";
    case PlaceError::MixedIsland: return "more than one island";
    case PlaceError::NoIsland: return "no adjacent land";
    case PlaceError::NoFertility: return "fertility missing";
    case PlaceError::NoCoast: return "needs a coast";
    case PlaceError::NoRiver: return "needs a river";
    case PlaceError::OutOfReach: return "outside the build radius";
    case PlaceError::ForeignTerritory: return "foreign territory";
    case PlaceError::NoResourceOwner: return "no matching workshop in range";
    case PlaceError::NoMaterials: return "materials missing";
    case PlaceError::IslandSettled: return "you already have a trading post here";
    case PlaceError::ShipTooFar: return "ship too far away";
    case PlaceError::NotOwner: return "belongs to another party";
    case PlaceError::NoBank: return "a bridge needs a bank";
    case PlaceError::NoDeposit: return "needs an ore deposit beside it";
    case PlaceError::DepositTaken: return "another mine works this deposit";
    case PlaceError::DepositEmpty: return "the deposit is exhausted";
    case PlaceError::Locked: return "not unlocked yet";
    }
    return "?";
}

PlaceError canPlace(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 player, bool allowUnbuildable, u8* islandOut,
                    u8 rot) {
    if (def >= defs.size()) return PlaceError::BadDef;
    const BuildingDef& d = defs[def];
    if (!allowUnbuildable && !d.buildable) return PlaceError::NotBuildable;
    RoadScratch& rs = checkScratch();
    roadReach(w, defs, rs);
    return canPlaceDef(w, defs, d, origin, player, rs.hubActive, islandOut, rot);
}

PlaceError canPlace(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 player, std::span<const u8> hubActive,
                    bool allowUnbuildable, u8* islandOut, u8 rot) {
    if (def >= defs.size()) return PlaceError::BadDef;
    const BuildingDef& d = defs[def];
    if (!allowUnbuildable && !d.buildable) return PlaceError::NotBuildable;
    return canPlaceDef(w, defs, d, origin, player, hubActive, islandOut, rot);
}

i32 footprintDistance(IVec2 aOrigin, IVec2 aSize, IVec2 bOrigin, IVec2 bSize) {
    const i32 gapX = std::max({0, bOrigin.x - (aOrigin.x + aSize.x - 1), aOrigin.x - (bOrigin.x + bSize.x - 1)});
    const i32 gapY = std::max({0, bOrigin.y - (aOrigin.y + aSize.y - 1), aOrigin.y - (bOrigin.y + bSize.y - 1)});
    return std::max(gapX, gapY);
}

Territory territoryCheck(const World& w, BuildingDefs defs, u8 island, u8 player, IVec2 origin, IVec2 fp,
                         std::span<const u8> hubActive) {
    // Wer zuerst da war, bekommt das Gebiet (M20, Entscheidung 2026-09-02): unter allen aktiven Hubs, deren Radius den
    // Footprint deckt, entscheidet der aelteste (Building::builtTick, bei Gleichstand das kleinere Handle). Gehoert er
    // der Partei, darf sie bauen, sonst nicht. Bis M19 war der Schnitt zweier Radien fuer *beide* Parteien tote Zone —
    // mit jeder weiteren Partei waeren die toten Zonen gewachsen. Migrierte Staende tragen builtTick 0 fuer alles, dort
    // entscheidet das Handle; das Kontor des Menschen wird in setupMatch zuerst gesetzt und gewinnt Gleichstaende.
    usize oldest = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& h = w.buildings[i];
        if (!h.alive || h.island != island || h.def >= defs.size() || !defs[h.def].hub) continue;
        if (i >= hubActive.size() || !hubActive[i]) continue;
        if (footprintDistance(origin, fp, h.origin, footprintOf(defs, h)) > defs[h.def].radius) continue;
        if (oldest == 0 || h.builtTick < w.buildings[oldest].builtTick) oldest = i; // strikt: gleiches Alter -> kleineres Handle
    }
    if (oldest == 0) return Territory::NoOwnHub;
    return w.buildings[oldest].owner == player ? Territory::Ok : Territory::Foreign;
}

Territory territoryCheck(const World& w, BuildingDefs defs, u8 island, u8 player, IVec2 origin, IVec2 fp) {
    RoadScratch& rs = checkScratch();
    roadReach(w, defs, rs);
    return territoryCheck(w, defs, island, player, origin, fp, rs.hubActive);
}

bool inHubReach(const World& w, BuildingDefs defs, u8 island, u8 player, IVec2 origin, IVec2 fp) {
    RoadScratch& rs = checkScratch();
    roadReach(w, defs, rs);
    return inHubReach(w, defs, island, player, origin, fp, rs.hubActive);
}

bool inHubReach(const World& w, BuildingDefs defs, u8 island, u8 player, IVec2 origin, IVec2 fp, std::span<const u8> hubActive) {
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& h = w.buildings[i];
        if (!h.alive || h.island != island || h.owner != player || h.def >= defs.size() || !defs[h.def].hub) continue;
        if (i >= hubActive.size() || !hubActive[i]) continue;
        if (footprintDistance(origin, fp, h.origin, footprintOf(defs, h)) <= defs[h.def].radius) return true;
    }
    return false;
}

// --- Landgewinn eines neuen Hubs (KI-Erweiterung, Devlog 033) -------------------------------------
//
// Der Zaehler laeuft ueber Tiles und braucht je Tile die Frage "wem gehoert das Gebiet hier". Ueber alle
// Gebaeude zu laufen waere je Tile O(Gebaeude); stattdessen wird einmal die kleine Liste der aktiven Hubs
// der Insel eingesammelt (Kontore + Markthaeuser, in der Praxis eine Handvoll).

namespace {

struct HubRef {
    IVec2 origin{}, fp{};
    i32 radius = 0;
    u8 owner = 0;
    u32 builtTick = 0;
};

std::vector<HubRef>& hubScratch() {
    static thread_local std::vector<HubRef> hubs;
    return hubs;
}

void collectHubs(const World& w, BuildingDefs defs, u8 island, std::span<const u8> hubActive, std::vector<HubRef>& out) {
    out.clear();
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& h = w.buildings[i];
        if (!h.alive || h.island != island || h.def >= defs.size() || !defs[h.def].hub) continue;
        if (i >= hubActive.size() || !hubActive[i]) continue;
        out.push_back({h.origin, footprintOf(defs, h), defs[h.def].radius, h.owner, h.builtTick});
    }
}

// Wem gehoert das Gebiet an `tile`? Dieselbe Regel wie territoryCheck (aeltester deckender Hub, bei
// Gleichstand das kleinere Handle — die Liste steht in Handle-Reihenfolge, `<` haelt den ersten).
// 0 = niemand.
u8 territoryOwnerAt(std::span<const HubRef> hubs, IVec2 tile) {
    const HubRef* oldest = nullptr;
    for (const HubRef& h : hubs) {
        if (footprintDistance(tile, {1, 1}, h.origin, h.fp) > h.radius) continue;
        if (oldest == nullptr || h.builtTick < oldest->builtTick) oldest = &h;
    }
    return oldest != nullptr ? oldest->owner : u8{0};
}

// Bauland im Sinne der beiden Zaehler: freies Tile der Insel, auf dem eine Def mit dem Standardterrain
// (Gras|Strand, Wald wird gerodet) stehen koennte. Berg, Fluss und Wasser fallen raus.
bool buildableGround(const Tile& t, u8 island) {
    if (t.island != island || t.building != 0 || t.roadOwner != 0) return false;
    return t.terrain == Terrain::Grass || t.terrain == Terrain::Beach || t.terrain == Terrain::Forest;
}

IRect clipToWorld(IRect r, IVec2 size) {
    const i32 x0 = std::max(0, r.x), y0 = std::max(0, r.y);
    const i32 x1 = std::min(size.x, r.right()), y1 = std::min(size.y, r.bottom());
    return {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
}

} // namespace

i32 hubGain(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island, std::span<const u8> hubActive) {
    if (def >= defs.size()) return 0;
    const BuildingDef& d = defs[def];
    if (!d.hub || d.radius <= 0) return 0;
    std::vector<HubRef>& hubs = hubScratch();
    collectHubs(w, defs, island, hubActive, hubs);
    const IRect box = clipToWorld(reachRect(origin, d.footprint, d.radius), w.size);
    i32 n = 0;
    for (i32 y = box.y; y < box.bottom(); ++y)
        for (i32 x = box.x; x < box.right(); ++x) {
            if (!buildableGround(w.at(x, y), island)) continue;
            if (territoryOwnerAt(hubs, {x, y}) != 0) continue; // schon vergeben — der Neubau ist der juengste
            ++n;
        }
    return n;
}

i32 hubRelief(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island, u8 player,
              const std::vector<u8>& roadReach, i32 islandCap) {
    if (def >= defs.size() || !validPlayer(player)) return 0;
    const BuildingDef& d = defs[def];
    if (!d.hub || d.radius <= 0) return 0;
    const IslandCity& city = w.city(island, player);
    i32 n = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.island != island || b.owner != player || b.def >= defs.size()) continue;
        if (b.status != WorkStatus::StorageFull) continue; // nur echter Stau, nicht "laeuft gerade"
        const BuildingDef& pd = defs[b.def];
        if (!pd.production.active()) continue;
        // Ueberproduktion zaehlt nicht: bei vollem Insel-Lager holt auch ein neuer Hub nichts ab.
        if (city.stock[static_cast<usize>(pd.production.outputGood)] >= islandCap) continue;
        const IVec2 bfp = footprintOf(defs, b);
        if (footprintDistance(origin, d.footprint, b.origin, bfp) > d.radius) continue;
        if (!hasRoadAccess(w, roadReach, island, player, b.origin, bfp)) continue;
        ++n;
    }
    return n;
}

namespace {
// Eigene aktive Hubs der Insel mit Karren (Doerfer gehoeren einer anderen Partei und fallen ueber `owner` heraus).
template <class F>
void forEachOwnHub(const World& w, BuildingDefs defs, u8 island, u8 player, std::span<const u8> hubActive, F&& f) {
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& h = w.buildings[i];
        if (!h.alive || h.island != island || h.owner != player || h.def >= defs.size()) continue;
        const BuildingDef& hd = defs[h.def];
        if (!hd.hub || hd.carts <= 0 || hd.radius <= 0) continue;
        if (i >= hubActive.size() || !hubActive[i]) continue;
        f(h, hd);
    }
}
} // namespace

i32 hubJam(const World& w, BuildingDefs defs, const Building& hub, const std::vector<u8>& roadReach, i32 islandCap) {
    if (hub.def >= defs.size() || !validPlayer(hub.owner)) return 0;
    const BuildingDef& hd = defs[hub.def];
    const IVec2 hfp = footprintOf(defs, hub);
    const IslandCity& city = w.city(hub.island, hub.owner);
    i32 n = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.island != hub.island || b.owner != hub.owner || b.def >= defs.size()) continue;
        if (b.status != WorkStatus::StorageFull) continue;
        const BuildingDef& pd = defs[b.def];
        if (!pd.production.active()) continue;
        if (city.stock[static_cast<usize>(pd.production.outputGood)] >= islandCap) continue; // Ueberproduktion, kein Stau
        const IVec2 bfp = footprintOf(defs, b);
        if (footprintDistance(hub.origin, hfp, b.origin, bfp) > hd.radius) continue;
        if (!hasRoadAccess(w, roadReach, hub.island, hub.owner, b.origin, bfp)) continue;
        ++n;
    }
    return n;
}

namespace {
bool overloaded(const World& w, BuildingDefs defs, const Building& h, const std::vector<u8>& roadReach, const HubLoadRule& rule) {
    return rule.minLoad > 0 && hubCartLoad(h) >= rule.minLoad && hubJam(w, defs, h, roadReach, rule.islandCap) >= rule.minJam;
}
} // namespace

bool hubOverloaded(const World& w, BuildingDefs defs, u8 island, u8 player, const std::vector<u8>& roadReach,
                   std::span<const u8> hubActive, const HubLoadRule& rule) {
    bool any = false;
    forEachOwnHub(w, defs, island, player, hubActive, [&](const Building& h, const BuildingDef&) { any = any || overloaded(w, defs, h, roadReach, rule); });
    return any;
}

i32 hubLoadRelief(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island, u8 player,
                  const std::vector<u8>& roadReach, std::span<const u8> hubActive, const HubLoadRule& rule) {
    if (def >= defs.size() || !validPlayer(player)) return 0;
    const BuildingDef& d = defs[def];
    if (!d.hub || d.radius <= 0) return 0;
    // Die eigenen Hubs einmal einsammeln und einstufen — die Stau-Zaehlung je Hub ist ein Lauf ueber alle Gebaeude.
    struct Hub {
        IVec2 origin, size;
        i32 radius;
        bool over;
    };
    static thread_local std::vector<Hub> hubs;
    hubs.clear();
    bool anyOver = false;
    forEachOwnHub(w, defs, island, player, hubActive, [&](const Building& h, const BuildingDef& hd) {
        hubs.push_back({h.origin, footprintOf(defs, h), hd.radius, overloaded(w, defs, h, roadReach, rule)});
        anyOver = anyOver || hubs.back().over;
    });
    if (!anyOver) return 0;
    i32 n = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.island != island || b.owner != player || b.def >= defs.size()) continue;
        const BuildingDef& pd = defs[b.def];
        if (!pd.production.active() || pd.hub) continue;
        const IVec2 bfp = footprintOf(defs, b);
        if (footprintDistance(origin, d.footprint, b.origin, bfp) > d.radius) continue;
        if (!hasRoadAccess(w, roadReach, island, player, b.origin, bfp)) continue;
        bool over = false, spare = false;
        for (const Hub& h : hubs) {
            if (footprintDistance(h.origin, h.size, b.origin, bfp) > h.radius) continue;
            (h.over ? over : spare) = true;
        }
        if (over && !spare) ++n;
    }
    return n;
}

BuildingHandle placeBuilding(World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island, u8 owner, u8 rot) {
    if (def < defs.size() && defs[def].road) {
        log::error("placeBuilding: '{}' ist eine Strasse und kein Gebaeude — placeAny/placeRoad verwenden", defs[def].id);
        return 0;
    }
    BuildingHandle h = 0;
    if (w.freeHead != 0) {
        h = w.freeHead;
        w.freeHead = w.buildings[h].next;
    } else {
        // u32-Handles seit M12: praktisch unerreichbar, aber der Slot-Index muss in BuildingHandle passen.
        if (w.buildings.size() >= 0xFFFFFFFFull) {
            log::warn("buildings: Handle-Raum voll");
            return 0;
        }
        h = static_cast<BuildingHandle>(w.buildings.size());
        w.buildings.emplace_back();
    }
    Building& b = w.buildings[h];
    b = {};
    b.def = def;
    b.island = island;
    b.owner = owner;
    b.origin = origin;
    b.rot = siteRot(w, defs[def], origin, static_cast<u8>(rot & 3)); // before resourceEfficiencyOf, which uses footprintOf
    b.alive = true;
    b.builtTick = static_cast<u32>(w.tick); // M20: Alter fuer territoryCheck und die Abriss-Karenz der KI

    const BuildingDef& d = defs[def];
    const IVec2 fp = footprintOf(defs, b);
    b.efficiency = resourceEfficiencyOf(w, defs, h);
    for (i32 dy = 0; dy < fp.y; ++dy)
        for (i32 dx = 0; dx < fp.x; ++dx) {
            Tile& t = w.at(origin.x + dx, origin.y + dy);
            t.building = h;
            if (t.terrain == Terrain::Forest) t.terrain = Terrain::Grass; // Rodung unter dem Footprint
        }
    if (d.kontor && island != 0 && validPlayer(owner)) w.city(island, owner).kontor = h;
    for (i32 k = 0; k < d.carts; ++k) {
        Cart c;
        c.home = h;
        w.carts.push_back(std::move(c));
    }
    return h;
}

bool placeAny(World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island, u8 owner, u8 rot) {
    if (def >= defs.size()) return false;
    if (defs[def].road) return placeRoad(w, origin, owner, defs[def].roadLevel); // Strassen sind richtungslos, `rot` faellt weg
    return placeBuilding(w, defs, def, origin, island, owner, rot) != 0;
}

void releaseCartReservation(World& w, const Cart& c) {
    // fromStock: der Anspruch ans Insel-Lager (Devlog 043) haengt an keinem Gebaeude — er lebt nur im
    // ProduceScratch und ist mit dem naechsten Tick ohnehin weg. Hier gibt es nichts freizugeben.
    if (c.state != CartState::ToSource || c.fromStock || c.reserved <= 0) return;
    if (const Building* s = w.building(c.source); s && s->origin == c.sourceOrigin)
        w.buildings[c.source].outReserved = std::max(0, s->outReserved - c.reserved);
}

bool demolish(World& w, BuildingDefs defs, BuildingHandle handle) {
    if (handle == 0 || handle >= w.buildings.size()) return false;
    Building& b = w.buildings[handle];
    if (!b.alive || b.def >= defs.size()) return false;
    const BuildingDef& d = defs[b.def];
    if (d.indestructible) return false;

    const IVec2 fp = footprintOf(defs, b);
    for (i32 dy = 0; dy < fp.y; ++dy)
        for (i32 dx = 0; dx < fp.x; ++dx) {
            Tile& t = w.at(b.origin.x + dx, b.origin.y + dy);
            if (t.building == handle) t.building = 0;
        }
    if (d.kontor && b.island != 0 && validPlayer(b.owner) && w.city(b.island, b.owner).kontor == handle)
        w.city(b.island, b.owner).kontor = 0;
    // Eigene Karren verschwinden (Reservierungen bei Quellen freigeben); fremde Karren, die hierher unterwegs
    // sind, merken den Abriss bei Ankunft (sourceOrigin/alive) und fahren leer zurueck. Pufferinhalt geht verloren.
    std::erase_if(w.carts, [&](const Cart& c) {
        if (c.home != handle) return false;
        releaseCartReservation(w, c);
        return true;
    });
    b.alive = false;
    b.next = w.freeHead;
    w.freeHead = handle;
    return true;
}

i32 kontorDefIndex(BuildingDefs defs) {
    for (usize i = 0; i < defs.size(); ++i)
        if (defs[i].kontor) return static_cast<i32>(i);
    return -1;
}

i32 pierDefIndex(BuildingDefs defs) {
    for (usize i = 0; i < defs.size(); ++i)
        if (defs[i].pier) return static_cast<i32>(i);
    return -1;
}

bool kontorSpot(const World& w, BuildingDefs defs, u8 island, u8 player, IVec2& origin, IVec2& pier, i32 minLand) {
    origin = pier = {-1, -1};
    const i32 kontorDef = kontorDefIndex(defs);
    if (kontorDef < 0) return false;
    return hubSpot(w, defs, static_cast<u16>(kontorDef), island, player, origin, pier, minLand);
}

// Fluss im Umkreis kRiverKeepOut um den Footprint (nur Tiles dieser Insel) — Devlog 029, siehe hubSpot.
constexpr i32 kRiverKeepOut = 5;
bool riverNear(const World& w, IVec2 origin, IVec2 fp, u8 island) {
    const IRect r = reachRect(origin, fp, kRiverKeepOut);
    for (i32 y = std::max(0, r.y); y < std::min(w.size.y, r.bottom()); ++y)
        for (i32 x = std::max(0, r.x); x < std::min(w.size.x, r.right()); ++x)
            if (w.at(x, y).island == island && isRiver(w.at(x, y).terrain)) return true;
    return false;
}

// Would a hub there take the ground in front of an ore deposit (Devlog 080)? A trading post only stands in the way, a village
// also keeps everybody else out of its area and off its roads — for good, and some islands have a single deposit.
bool oreNear(const World& w, const BuildingDef& d, IVec2 origin, u8 island) {
    const i32 reach = 2 + (d.village.active ? std::max(d.radius, d.village.roads) : 0); // 2 = footprint of a mine
    return std::any_of(w.deposits.begin(), w.deposits.end(), [&](const Deposit& o) {
        return w.at(o.tile.x, o.tile.y).island == island && footprintDistance(origin, d.footprint, o.tile, {1, 1}) <= reach;
    });
}

bool hubSpot(const World& w, BuildingDefs defs, u16 kontorDef, u8 island, u8 player, IVec2& origin, IVec2& pier, i32 minLand) {
    origin = pier = {-1, -1};
    if (kontorDef >= defs.size() || island == 0 || island > w.islands.size()) return false;
    const Island& isl = w.islands[island - 1];
    const IVec2 center{isl.bbox.x + isl.bbox.w / 2, isl.bbox.y + isl.bbox.h / 2};

    // Strassen-Erreichbarkeit einmal fuer den ganzen Suchlauf — canPlaceDef laeuft hier ueber die komplette
    // Insel-BBox, ein roadReach je Kandidat waere eine BFS ueber die ganze Karte je Tile.
    RoadScratch& rs = checkScratch();
    roadReach(w, defs, rs);

    // Zwei Durchgaenge: erst mit Kuestenpflicht (wie Def), dann als Fallback ohne. Innerhalb eines Durchgangs zaehlt
    // ein Platz ohne Wald unter dem Footprint vor jedem mit Wald (Rodung, Devlog 027): das Kontor rodet nur, wenn es
    // an der Kueste sonst keinen Platz gibt — so bleiben Start- und Koloniekontore dort, wo sie vor der Rodung standen.
    // Fluesse (Devlog 029): ein Platz ohne Fluss im Umkreis kRiverKeepOut zaehlt vor jedem an einer Muendung. Fluesse
    // laufen zur naechsten Kueste, und genau dort (kuestennaechster Punkt zur Inselmitte) laege sonst das Kontor — die
    // Siedlung waere von der ersten Minute an geteilt und jede zweite Strasse eine Bruecke. Ohne Fluss auf der Insel
    // aendert die Regel nichts (Kontrollkarte --no-rivers).
    BuildingDef d = defs[static_cast<usize>(kontorDef)];
    // A coast on a lake or a closed lagoon counts only when there is no other (Devlog 091): a ship there goes nowhere. Only
    // for hubs that need a coast; villages do not, and they stay where they were.
    const std::span<const u8> sea = d.coast ? openSea(w) : std::span<const u8>{};
    const i32 pierDef = pierDefIndex(defs);
    auto pierAt = [&](IVec2 at) {
        return pierDef >= 0 ? pierSpot(w, defs, at, d.footprint, island, static_cast<u16>(pierDef), player, rs.hubActive, sea) : IVec2{-1, -1};
    };
    // What a colony needs on top (minLand > 0): a pier beside it and ground of its own. Asked last, and only of a site that would
    // win, because it costs the most to count.
    auto fitsColony = [&](IVec2 at) {
        return minLand <= 0 || ((pierDef < 0 || pierAt(at).x >= 0) && hubGain(w, defs, kontorDef, at, island, rs.hubActive) >= minLand);
    };
    IVec2 best{-1, -1};
    for (int pass = 0; pass < 2 && best.x < 0; ++pass) {
        if (pass == 1) {
            if (minLand > 0) return false; // a colony nobody can sail to is none
            log::warn("kontorSpot: kein Kuestenplatz auf '{}', Fallback ohne Kueste", isl.name);
            d.coast = false;
        }
        constexpr int kClasses = 16; // bit 0: forest below the footprint, bit 1: river nearby, bit 2: ore nearby, bit 3: no open sea
        i64 bestDist[kClasses];
        IVec2 bestAt[kClasses];
        std::fill(std::begin(bestDist), std::end(bestDist), INT64_MAX);
        std::fill(std::begin(bestAt), std::end(bestAt), IVec2{-1, -1});
        for (i32 y = isl.bbox.y; y < isl.bbox.bottom(); ++y) {
            for (i32 x = isl.bbox.x; x < isl.bbox.right(); ++x) {
                if (w.at(x, y).island != island) continue;
                u8 found = 0;
                if (canPlaceDef(w, defs, d, {x, y}, player, rs.hubActive, &found) != PlaceError::None || found != island) continue;
                const i64 cx = x + d.footprint.x / 2 - center.x, cy = y + d.footprint.y / 2 - center.y;
                const i64 dist = cx * cx + cy * cy;
                const int k = (footprintHasTerrain(w, {x, y}, d.footprint, Terrain::Forest) ? 1 : 0) + (riverNear(w, {x, y}, d.footprint, island) ? 2 : 0) +
                              (oreNear(w, d, {x, y}, island) ? 4 : 0) + (d.coast && !touchesSea(w, sea, {x, y}, d.footprint) ? 8 : 0);
                if (dist < bestDist[k] && fitsColony({x, y})) {
                    bestDist[k] = dist;
                    bestAt[k] = {x, y};
                }
            }
        }
        for (int k = 0; k < kClasses && best.x < 0; ++k) best = bestAt[k];
    }
    if (best.x < 0) return false;
    origin = best;
    pier = pierAt(best);
    return true;
}

BuildingHandle placePierNextTo(World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, u16 pierDef, u8 owner) {
    RoadScratch& rs = checkScratch();
    roadReach(w, defs, rs);
    const IVec2 q = pierSpot(w, defs, origin, fp, island, pierDef, owner, rs.hubActive, openSea(w));
    if (q.x < 0) return 0;
    return placeBuilding(w, defs, pierDef, q, island, owner);
}

bool placeStartKontor(World& w, BuildingDefs defs, u16 kontorDef, u16 pierDef, u8 island, u8 owner) {
    if (kontorDef >= defs.size() || island == 0 || island > w.islands.size()) return false;
    const Island& isl = w.islands[island - 1];
    IVec2 best, pier;
    if (!kontorSpot(w, defs, island, owner, best, pier)) {
        log::error("startkontor: kein Platz fuer das Kontor auf '{}'", isl.name);
        return false;
    }
    const BuildingHandle h = placeBuilding(w, defs, kontorDef, best, island, owner);
    log::info("startkontor: '{}' bei {}/{} (Handle {}, Partei {})", isl.name, best.x, best.y, h, owner);
    if (pierDef < defs.size() && !placePierNextTo(w, defs, best, defs[kontorDef].footprint, island, pierDef, owner))
        log::warn("startkontor: kein Platz fuer den Anleger auf '{}'", isl.name);
    return true;
}

namespace {

// Anspruchs-Gitter: Tile-Index -> Handle des Betriebs, der das Tile beansprucht. Statt es pro Durchgang
// zu leeren, traegt jedes Tile einen Epochen-Stempel; nur Eintraege der laufenden Epoche gelten. Das
// One grid for all workshops (Devlog 084): whoever counts the same tiles competes for them, whatever it makes of them. A fisher
// takes nothing from a woodcutter because no tile counts for both. Bound to its thread, never shared (R7 in THREADING.md).
struct ClaimGrid {
    std::vector<BuildingHandle> owner;
    std::vector<u32> stamp;
    u32 epoch = 0;

    void begin(IVec2 size) {
        const usize n = static_cast<usize>(size.x) * static_cast<usize>(size.y);
        if (owner.size() != n) {
            owner.assign(n, 0);
            stamp.assign(n, 0);
            epoch = 0;
        }
        if (++epoch == 0) { // all old claims lapse without touching the grid; after 2^32 times it is really cleared once
            std::fill(stamp.begin(), stamp.end(), 0u);
            epoch = 1;
        }
    }
    BuildingHandle held(usize i) const { return stamp[i] == epoch ? owner[i] : BuildingHandle{0}; }
    void claim(usize i, BuildingHandle h) {
        owner[i] = h;
        stamp[i] = epoch;
    }
};

ClaimGrid& claimGrid() {
    static thread_local ClaimGrid g;
    return g;
}

// Anspruchs-Reihenfolge (builtTick, Handle) — wer zuerst gebaut hat, nimmt zuerst; dieselbe Rangfolge,
// mit der territoryCheck ueberlappende Baugebiete entscheidet. Zwei getrennte Listen, weil der Tick-Durchgang
// (resolveResourceClaims) und die Einzelabfrage (claimGroupInto) sich sonst gegenseitig die Liste unter den
// Iteratoren wegraeumten, sobald eine der beiden aus der anderen heraus aufgerufen wird.
std::vector<BuildingHandle>& claimOrder() {
    static thread_local std::vector<BuildingHandle> v;
    return v;
}

std::vector<BuildingHandle>& groupOrder() {
    static thread_local std::vector<BuildingHandle> v;
    return v;
}

bool claimBefore(const World& w, BuildingHandle a, BuildingHandle b) {
    const Building& ba = w.buildings[a];
    const Building& bb = w.buildings[b];
    if (ba.builtTick != bb.builtTick) return ba.builtTick < bb.builtTick;
    return a < b;
}

// Zaehlt die Tiles im Radius, die fuer `res` gelten. Mit `grid` werden Tiles uebersprungen, die ein
// anderer Betrieb schon beansprucht, und die eigenen Treffer fuer `self` eingetragen.
// `limit > 0` bricht ab, sobald so viele Tiles beisammen sind: ein Betrieb belegt nur, was er fuer
// 100 % braucht — der Rest der Bucht bleibt fuer den Nachbarn frei.
i32 walkResourceTiles(const World& w, BuildingDefs defs, IVec2 origin, IVec2 footprint,
                      const BuildingDef::Resource& res, u8 player, ClaimGrid* grid, BuildingHandle self, i32 limit,
                      std::vector<IVec2>* out = nullptr) {
    const IRect r = reachRect(origin, footprint, res.radius);
    const i32 x0 = std::max(0, r.x), x1 = std::min(w.size.x - 1, r.right() - 1);
    const i32 y0 = std::max(0, r.y), y1 = std::min(w.size.y - 1, r.bottom() - 1);
    i32 count = 0;
    for (i32 y = y0; y <= y1; ++y)
        for (i32 x = x0; x <= x1; ++x) {
            if (x >= origin.x && x < origin.x + footprint.x && y >= origin.y && y < origin.y + footprint.y) continue;
            const Tile& t = w.at(x, y);
            bool hit = (res.terrainMask & terrainBit(t.terrain)) != 0;
            if (!hit && !res.buildingDefs.empty()) {
                // Nur eigene Felder/Weiden zaehlen — sonst speisten fremde Felder die eigene Effizienz (M12).
                const Building* b = w.building(t.building);
                hit = b && b->owner == player && b->def < defs.size() &&
                      std::find(res.buildingDefs.begin(), res.buildingDefs.end(), b->def) != res.buildingDefs.end();
            }
            if (!hit) continue;
            if (grid) {
                const usize idx = static_cast<usize>(y) * static_cast<usize>(w.size.x) + static_cast<usize>(x);
                const BuildingHandle owner = grid->held(idx);
                if (owner != 0 && owner != self) continue; // belongs to an older workshop
                grid->claim(idx, self);
            }
            ++count;
            if (out) out->push_back({x, y});
            if (limit > 0 && count >= limit) return count;
        }
    return count;
}

u8 efficiencyFromTiles(i32 claimed, i32 tiles) {
    if (claimed <= 0) return 0;
    return static_cast<u8>(std::clamp(claimed * 100 / std::max(1, tiles), 1, 100));
}

// Can both count the same tile? Then the older one gets it: woodcutter and charcoal burner share no tree (Devlog 084). Assumes
// that whoever competes with one of them competes with the other too, which holds as long as no def counts several terrains.
bool competes(const BuildingDef::Resource& a, const BuildingDef::Resource& b) {
    return (a.terrainMask & b.terrainMask) != 0 ||
           std::any_of(a.buildingDefs.begin(), a.buildingDefs.end(), [&](u16 d) { return std::find(b.buildingDefs.begin(), b.buildingDefs.end(), d) != b.buildingDefs.end(); });
}

// Ansprueche der Konkurrenten, die **vor** `self` an der Reihe sind, ins Gitter eintragen.
// `self == 0` heisst "Neubau": der ist immer der juengste, also nehmen alle vorhandenen zuerst. Fuer ein
// bestehendes Gebaeude zaehlen nur die aelteren — ein spaeter gebauter Nachbar nimmt ihm nichts weg.
void claimGroupInto(const World& w, BuildingDefs defs, u16 def, ClaimGrid& g, BuildingHandle self) {
    std::vector<BuildingHandle>& order = groupOrder();
    order.clear();
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        const auto h = static_cast<BuildingHandle>(i);
        if (!b.alive || b.def >= defs.size() || h == self || !defs[b.def].resource.active()) continue;
        if (b.def != def && !competes(defs[def].resource, defs[b.def].resource)) continue;
        if (self != 0 && !claimBefore(w, h, self)) continue; // juenger als self: kommt erst nach ihm
        order.push_back(h);
    }
    std::sort(order.begin(), order.end(), [&](BuildingHandle a, BuildingHandle b) { return claimBefore(w, a, b); });
    for (const BuildingHandle h : order) {
        const BuildingDef::Resource& res = defs[w.buildings[h].def].resource;
        walkResourceTiles(w, defs, w.buildings[h].origin, footprintOf(defs, w.buildings[h]), res, w.buildings[h].owner, &g, h,
                          res.tiles);
    }
}

} // namespace

i32 countResourceTiles(const World& w, BuildingDefs defs, IVec2 origin, IVec2 footprint, const BuildingDef::Resource& res,
                       u8 player) {
    return walkResourceTiles(w, defs, origin, footprint, res, player, nullptr, 0, 0);
}

void resolveResourceClaims(World& w, BuildingDefs defs) {
    ClaimGrid& g = claimGrid();
    g.begin(w.size);
    // One order for all of them, by (builtTick, handle): tiles that count for different workshops go to the older one.
    std::vector<BuildingHandle>& all = claimOrder();
    all.clear();
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (b.alive && b.def < defs.size() && defs[b.def].resource.active())
            all.push_back(static_cast<BuildingHandle>(i));
    }
    std::sort(all.begin(), all.end(), [&](BuildingHandle a, BuildingHandle b) { return claimBefore(w, a, b); });
    for (const BuildingHandle h : all) {
        Building& b = w.buildings[h];
        const BuildingDef& d = defs[b.def];
        const i32 claimed = walkResourceTiles(w, defs, b.origin, footprintOf(defs, b), d.resource, b.owner, &g, h, d.resource.tiles);
        b.efficiency = efficiencyFromTiles(claimed, d.resource.tiles);
    }
}

i32 claimableResourceTiles(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 player, BuildingHandle self, u8 rot) {
    if (def >= defs.size() || !defs[def].resource.active()) return 0;
    const BuildingDef& d = defs[def];
    ClaimGrid& g = claimGrid();
    g.begin(w.size);
    claimGroupInto(w, defs, def, g, self); // the others take theirs first
    return walkResourceTiles(w, defs, origin, rotFootprint(d.footprint, rot), d.resource, player, &g, self, d.resource.tiles);
}

i32 claimedResourceTiles(const World& w, BuildingDefs defs, BuildingHandle h) {
    const Building* b = w.building(h);
    if (!b || b->def >= defs.size() || !defs[b->def].resource.active()) return 0;
    // Sich selbst auslassen und dann fragen, was noch frei ist: fuer den Betrieb selbst ist das genau
    // das, was er beansprucht — aeltere Nachbarn haben ihren Teil schon weg.
    return claimableResourceTiles(w, defs, b->def, b->origin, b->owner, h, b->rot);
}

i32 takenResourceTiles(const World& w, BuildingDefs defs, BuildingHandle h) {
    const Building* b = w.building(h);
    if (!b || b->def >= defs.size() || !defs[b->def].resource.active()) return 0;
    const BuildingDef& d = defs[b->def];
    const IVec2 fp = footprintOf(defs, *b);
    ClaimGrid& g = claimGrid();
    g.begin(w.size);
    claimGroupInto(w, defs, b->def, g, h); // the older ones take theirs first
    const i32 all = walkResourceTiles(w, defs, b->origin, fp, d.resource, b->owner, nullptr, 0, 0);
    return all - walkResourceTiles(w, defs, b->origin, fp, d.resource, b->owner, &g, h, 0); // what is left without a limit
}

u8 resourceEfficiency(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 player, u8 rot) {
    if (def >= defs.size()) return 100;
    if (!defs[def].resource.active()) return 100;
    return efficiencyFromTiles(claimableResourceTiles(w, defs, def, origin, player, 0, rot), defs[def].resource.tiles);
}

void claimedResourceTileList(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 player, BuildingHandle self,
                             std::vector<IVec2>& out, u8 rot) {
    out.clear();
    if (def >= defs.size() || !defs[def].resource.active()) return;
    const BuildingDef& d = defs[def];
    ClaimGrid& g = claimGrid();
    g.begin(w.size);
    claimGroupInto(w, defs, def, g, self);
    walkResourceTiles(w, defs, origin, rotFootprint(d.footprint, rot), d.resource, player, &g, self, d.resource.tiles, &out);
}

u8 resourceEfficiencyOf(const World& w, BuildingDefs defs, BuildingHandle h) {
    const Building* b = w.building(h);
    if (!b || b->def >= defs.size()) return 100;
    const BuildingDef& d = defs[b->def];
    if (!d.resource.active()) return 100;
    return efficiencyFromTiles(claimedResourceTiles(w, defs, h), d.resource.tiles);
}

bool coveredByResourceOwner(const World& w, BuildingDefs defs, IVec2 tile, u8 island, u8 player, i32 ownerDef,
                            u32 ownerTerrain) {
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.island != island || b.owner != player || b.def >= defs.size()) continue;
        const BuildingDef& d = defs[b.def];
        if (!d.resource.active()) continue;
        const bool matches = (ownerDef >= 0 && b.def == static_cast<u16>(ownerDef)) || (ownerTerrain != 0 && (d.resource.terrainMask & ownerTerrain) != 0);
        if (!matches) continue;
        if (footprintDistance(b.origin, footprintOf(defs, b), tile, {1, 1}) <= d.resource.radius) return true;
    }
    return false;
}

const BuildingDef::Cost& costAt(const World& w, const BuildingDef& d, IVec2 origin) {
    return d.bridge && w.inBounds(origin.x, origin.y) && isRiver(w.at(origin.x, origin.y).terrain) ? d.bridgeCost : d.cost;
}

bool hasMaterials(const World& w, const BuildingDef::Cost& cost, u8 island, u8 player) {
    if (island == 0 || island > w.islands.size() || !validPlayer(player)) return cost.materials.empty();
    const IslandCity& c = w.city(island, player);
    for (const GoodAmount& m : cost.materials)
        if (m.first < 0 || static_cast<usize>(m.first) >= kMaxGoods || c.stock[static_cast<usize>(m.first)] < m.second) return false;
    return true;
}

bool hasMaterials(const World& w, const BuildingDef& d, u8 island, u8 player, IVec2 origin) {
    return hasMaterials(w, costAt(w, d, origin), island, player);
}

void payCost(World& w, const BuildingDef::Cost& cost, u8 island, u8 player) {
    if (!validPlayer(player)) return;
    w.player(player).money -= cost.money;
    if (island == 0 || island > w.islands.size()) return;
    IslandCity& c = w.city(island, player);
    for (const GoodAmount& m : cost.materials)
        if (m.first >= 0 && static_cast<usize>(m.first) < kMaxGoods)
            c.stock[static_cast<usize>(m.first)] = std::max(0, c.stock[static_cast<usize>(m.first)] - m.second);
}

void payCost(World& w, const BuildingDef& d, u8 island, u8 player, IVec2 origin) { payCost(w, costAt(w, d, origin), island, player); }

// --- Ausbaustufen (Devlog 065) ------------------------------------------------------------------------

const char* upgradeErrorName(UpgradeError e) {
    switch (e) {
    case UpgradeError::None: return "ok";
    case UpgradeError::BadBuilding: return "cannot be upgraded";
    case UpgradeError::NotOwner: return "belongs to another party";
    case UpgradeError::MaxLevel: return "highest level reached";
    case UpgradeError::NeedsTier: return "too few residents of the required tier";
    case UpgradeError::NoMaterials: return "materials missing";
    }
    return "?";
}

i32 residentsAtLeast(const World& w, BuildingDefs defs, u8 player, i32 tier) {
    i32 n = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.owner != player || b.def >= defs.size() || !defs[b.def].residence) continue;
        if (static_cast<i32>(b.tier) >= tier) n += b.residents;
    }
    return n;
}

void unlockFromWorld(World& w, BuildingDefs defs, bool count) {
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || !validPlayer(b.owner) || b.def >= defs.size()) continue;
        const BuildingDef& d = defs[b.def];
        if (d.reqTier < 0 || static_cast<usize>(d.reqTier) >= kMaxTiers) continue;
        i32& peak = w.player(b.owner).peakResidents[static_cast<usize>(d.reqTier)];
        peak = std::max(peak, d.reqResidents);
    }
    for (u8 p = 1; p <= kMaxPlayers; ++p) {
        std::array<i32, kMaxTiers>& peak = w.player(p).peakResidents;
        for (usize t = kMaxTiers; t-- > 0;) {
            if (count) peak[t] = std::max(peak[t], residentsAtLeast(w, defs, p, static_cast<i32>(t)));
            if (t + 1 < kMaxTiers) peak[t] = std::max(peak[t], peak[t + 1]); // who lives in a higher tier counts for the lower ones too
        }
    }
}

UpgradeError canUpgrade(const World& w, BuildingDefs defs, BuildingHandle h, u8 player) {
    const Building* b = w.building(h);
    if (!b || b->def >= defs.size() || defs[b->def].upgrades.empty()) return UpgradeError::BadBuilding;
    if (b->owner != player) return UpgradeError::NotOwner;
    const BuildingDef& d = defs[b->def];
    const BuildingDef::Upgrade* next = nextUpgrade(d, b->level);
    if (!next) return UpgradeError::MaxLevel;
    if (next->reqTier >= 0 && next->reqResidents > 0 && residentsAtLeast(w, defs, player, next->reqTier) < next->reqResidents)
        return UpgradeError::NeedsTier;
    if (!hasMaterials(w, next->cost, b->island, player)) return UpgradeError::NoMaterials;
    return UpgradeError::None;
}

void applyUpgrade(World& w, BuildingDefs defs, BuildingHandle h) {
    if (h == 0 || h >= w.buildings.size() || !w.buildings[h].alive || w.buildings[h].def >= defs.size()) return;
    Building& b = w.buildings[h];
    const BuildingDef& d = defs[b.def];
    if (static_cast<i32>(b.level) >= maxLevel(d)) return;
    const i32 before = cartsAt(d, b.level);
    ++b.level;
    // Neue Karren hinten anhaengen, wie placeBuilding: die Reihenfolge in w.carts ist Erzeugungsreihenfolge und
    // damit deterministisch. Weniger Karren als vorher sieht keine Def vor — es wird dann nichts entfernt.
    for (i32 k = before; k < cartsAt(d, b.level); ++k) {
        Cart c;
        c.home = h;
        w.carts.push_back(std::move(c));
    }
}

bool footprintOnOwnForest(const World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, u8 player) {
    for (i32 dy = 0; dy < fp.y; ++dy)
        for (i32 dx = 0; dx < fp.x; ++dx) {
            const IVec2 t{origin.x + dx, origin.y + dy};
            if (!w.inBounds(t.x, t.y) || w.at(t.x, t.y).terrain != Terrain::Forest) continue;
            if (coveredByResourceOwner(w, defs, t, island, player, -1, terrainBit(Terrain::Forest))) return true;
        }
    return false;
}

PlaceError canPlantForest(const World& w, BuildingDefs defs, IVec2 tile, u8 player) {
    if (!w.inBounds(tile.x, tile.y)) return PlaceError::OutOfBounds;
    const Tile& t = w.at(tile.x, tile.y);
    if (t.terrain != Terrain::Grass) return PlaceError::BadTerrain;
    if (t.building != 0 || t.roadOwner != 0) return PlaceError::Occupied;
    if (t.island == 0) return PlaceError::NoIsland;
    if (!coveredByResourceOwner(w, defs, tile, t.island, player, -1, terrainBit(Terrain::Forest))) return PlaceError::NoResourceOwner;
    return PlaceError::None;
}

PlaceError canClearForest(const World& w, BuildingDefs defs, IVec2 tile, u8 player, std::span<const u8> hubActive) {
    if (!w.inBounds(tile.x, tile.y)) return PlaceError::OutOfBounds;
    const Tile& t = w.at(tile.x, tile.y);
    if (t.terrain != Terrain::Forest) return PlaceError::BadTerrain;
    if (t.building != 0 || t.roadOwner != 0) return PlaceError::Occupied;
    if (t.island == 0) return PlaceError::NoIsland;
    const Territory terr = territoryCheck(w, defs, t.island, player, tile, {1, 1}, hubActive);
    if (terr == Territory::Foreign) return PlaceError::ForeignTerritory;
    if (terr == Territory::NoOwnHub) return PlaceError::OutOfReach;
    return PlaceError::None;
}

PlaceError canClearForest(const World& w, BuildingDefs defs, IVec2 tile, u8 player) {
    RoadScratch& rs = checkScratch();
    roadReach(w, defs, rs);
    return canClearForest(w, defs, tile, player, rs.hubActive);
}

} // namespace neuland::sim
