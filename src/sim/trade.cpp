#include "sim/trade.h"

#include "sim/pathfind.h"
#include "sim/population.h"
#include "sim/ship.h"

#include <algorithm>

namespace neuland::sim {

i64 tradePrice(const SimDefs& d, i32 good) {
    if (!d.trade || good < 0 || good >= static_cast<i32>(kMaxGoods)) return 0;
    return d.trade->price[static_cast<usize>(good)];
}

void bookTrade(World& w, u8 payer, u8 payee, i64 gold) {
    if (gold <= 0) return;
    if (validPlayer(payer) && w.player(payer).economic()) w.player(payer).money -= gold;
    if (validPlayer(payee) && w.player(payee).economic()) w.player(payee).money += gold;
}

u8 nativePlayer(const World& w) {
    for (u8 p = 1; p <= kMaxPlayers; ++p)
        if (w.player(p).kind == PlayerKind::Neutral) return p;
    return 0;
}

BuildingHandle villageOf(const World& w, BuildingDefs defs, u8 island) {
    if (island == 0) return 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (b.alive && b.island == island && b.def < defs.size() && defs[b.def].village.active) return static_cast<BuildingHandle>(i);
    }
    return 0;
}

bool villageLinked(const World& w, BuildingDefs defs, const RoadScratch& rs, const Building& village, u8 player) {
    if (!validPlayer(player) || village.def >= defs.size() || rs.reach.size() != w.tiles.size()) return false;
    const BuildingDef& d = defs[village.def];
    if (!d.village.active || village.owner == player) return false;
    const IRect r = reachRect(village.origin, footprintOf(defs, village), d.village.roads + 1);
    const i32 x0 = std::max(0, r.x), x1 = std::min(w.size.x - 1, r.right() - 1);
    const i32 y0 = std::max(0, r.y), y1 = std::min(w.size.y - 1, r.bottom() - 1);
    constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    auto idx = [&](i32 x, i32 y) { return static_cast<usize>(y) * static_cast<usize>(w.size.x) + static_cast<usize>(x); };
    for (i32 y = y0; y <= y1; ++y)
        for (i32 x = x0; x <= x1; ++x) {
            const Tile& a = w.at(x, y);
            if (a.roadOwner != player || rs.reach[idx(x, y)] != village.island) continue;
            for (const IVec2 n : kN4) {
                const i32 bx = x + n.x, by = y + n.y;
                if (!w.inBounds(bx, by)) continue;
                const Tile& b = w.at(bx, by);
                if (b.roadOwner == village.owner && rs.reach[idx(bx, by)] == village.island) return true;
            }
        }
    return false;
}

bool villageLinked(const World& w, BuildingDefs defs, const Building& village, u8 player) {
    static thread_local RoadScratch rs; // nur Arbeitsspeicher (THREADING.md R7)
    roadReach(w, defs, rs);
    return villageLinked(w, defs, rs, village, player);
}

namespace {
// Erstes befahrbares Wasser-Tile 4-adjazent zum Footprint (feste Reihenfolge: obere Kante, untere Kante, links, rechts).
IVec2 waterNextTo(const World& w, IVec2 origin, IVec2 fp) {
    for (i32 dx = 0; dx < fp.x; ++dx)
        for (const i32 y : {origin.y - 1, origin.y + fp.y})
            if (isNavigable(w, origin.x + dx, y)) return {origin.x + dx, y};
    for (i32 dy = 0; dy < fp.y; ++dy)
        for (const i32 x : {origin.x - 1, origin.x + fp.x})
            if (isNavigable(w, x, origin.y + dy)) return {x, origin.y + dy};
    return {-1, -1};
}
} // namespace

void updateTrade(World& w, const SimDefs& d) {
    const BuildingDefs defs = d.buildings;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        Building& b = w.buildings[i];
        if (!b.alive || b.def >= defs.size() || !validPlayer(b.owner)) continue;
        const BuildingDef& bd = defs[b.def];
        // Dorf: Nachwuchs der verkauften, Verbrauch der gekauften Waren — je cycleTicks um eins, bis zum Limit
        if (bd.village.active && b.island != 0 && b.island <= w.islands.size()) {
            IslandCity& c = w.city(b.island, b.owner);
            for (const BuildingDef::Village::Good& g : bd.village.goods) {
                if (g.good < 0 || g.good >= static_cast<i32>(kMaxGoods) || g.cycleTicks <= 0 || w.tick % static_cast<u64>(g.cycleTicks) != 0) continue;
                i32& st = c.stock[static_cast<usize>(g.good)];
                st = g.sell ? std::min(g.limit, st + 1) : std::max(0, st - 1);
            }
        }
        // Werft: Stapellauf, wenn der Zyklus voll ist und ein Auftrag offen (produce() haelt progress bei goal)
        if (bd.production.ship >= 0 && b.residents > 0 && static_cast<usize>(bd.production.ship) < d.ships.size()) {
            const u32 goal = static_cast<u32>(bd.production.cycleTicks) * kProgressScale;
            if (b.progress < goal) continue;
            const IVec2 wfp = footprintOf(defs, b); // gedrehte Werft (M23.5): 3x2 oder 2x3
            const IVec2 tile = waterNextTo(w, b.origin, wfp);
            if (tile.x < 0) continue; // kein Wasser nebenan (bei coast-Defs unmoeglich): Auftrag bleibt stehen
            const IVec2 c{b.origin.x * 2 + wfp.x, b.origin.y * 2 + wfp.y}; // Werft-Mitte, verdoppelt
            const u8 heading = dirIndex(tile.x * 2 + 1 - c.x, tile.y * 2 + 1 - c.y);       // von der Werft weg
            if (spawnShip(w, d.ships, static_cast<u16>(bd.production.ship), tile, heading, b.owner) == 0) continue;
            --b.residents;
            b.progress = 0;
        }
    }
}

} // namespace neuland::sim
