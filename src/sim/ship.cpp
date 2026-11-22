#include "sim/ship.h"

#include "core/log.h"
#include "sim/route.h"

#include <algorithm>
#include <cmath>

namespace neuland::sim {

i64 isqrt(i64 n) {
    if (n <= 0) return 0;
    i64 x = static_cast<i64>(std::sqrt(static_cast<f64>(n))); // Startwert; die Korrektur macht das Ergebnis exakt
    while (x > 0 && x * x > n) --x;
    while ((x + 1) * (x + 1) <= n) ++x;
    return x;
}

const char* shipStateName(ShipState s) {
    switch (s) {
    case ShipState::Idle: return "Wartet";
    case ShipState::Moving: return "Fährt";
    case ShipState::Docked: return "Liegt am Anleger";
    }
    return "?";
}

BuildingHandle pierNear(const World& w, BuildingDefs bdefs, IVec2 tile) {
    for (i32 dy = -1; dy <= 1; ++dy)
        for (i32 dx = -1; dx <= 1; ++dx) {
            const Building* b = w.buildingAt(tile.x + dx, tile.y + dy);
            if (b && b->def < bdefs.size() && bdefs[b->def].pier) return w.at(tile.x + dx, tile.y + dy).building;
        }
    return 0;
}

u16 spawnShip(World& w, ShipDefs defs, u16 def, IVec2 tile, u8 heading, u8 owner) {
    if (def >= defs.size() || !isNavigable(w, tile.x, tile.y) || w.ships.size() >= 0xFFFE) return 0;
    Ship s;
    s.def = def;
    s.owner = owner;
    s.state = ShipState::Idle;
    s.pos = tileCenterQ(tile);
    s.heading = s.targetHeading = static_cast<u8>(heading % 8);
    w.ships.push_back(std::move(s));
    return static_cast<u16>(w.ships.size());
}

u16 placeStartShip(World& w, BuildingDefs bdefs, ShipDefs sdefs, u16 def, u8 island, u8 owner) {
    if (island == 0 || island > w.islands.size() || !validPlayer(owner)) return 0;
    const Building* kontor = w.building(w.city(island, owner).kontor);
    if (!kontor || kontor->def >= bdefs.size()) return 0;
    const IVec2 kfp = footprintOf(bdefs, *kontor);
    const IVec2 kc{kontor->origin.x * 2 + kfp.x, kontor->origin.y * 2 + kfp.y}; // Kontor-Mitte, verdoppelt (Integer)

    const BuildingHandle pier = islandPier(w, bdefs, island, owner); // eigener Anleger der Insel
    IVec2 tile{-1, -1};
    if (pier) tile = w.buildings[pier].origin;
    else {
        for (i32 dy = -1; dy <= kfp.y && tile.x < 0; ++dy)
            for (i32 dx = -1; dx <= kfp.x && tile.x < 0; ++dx) {
                const IVec2 q{kontor->origin.x + dx, kontor->origin.y + dy};
                if (isNavigable(w, q.x, q.y)) tile = q;
            }
    }
    if (tile.x < 0) return 0;
    const u8 heading = dirIndex(tile.x * 2 + 1 - kc.x, tile.y * 2 + 1 - kc.y); // vom Kontor weg
    const u16 h = spawnShip(w, sdefs, def, tile, heading, owner);
    if (h && pier) {
        w.ships[h - 1].state = ShipState::Docked;
        w.ships[h - 1].dockedAt = pier;
    }
    return h;
}

namespace {
// Angekommen / angehalten: Pfad weg, Docked, wenn ein Anleger nebenan liegt.
void arrive(World& w, BuildingDefs bdefs, Ship& s) {
    s.path.clear();
    s.pathIdx = 0;
    s.target = {-1, -1};
    s.dockedAt = pierNear(w, bdefs, posTile(s.pos));
    s.state = s.dockedAt ? ShipState::Docked : ShipState::Idle;
}
} // namespace

void orderMove(World& w, BuildingDefs bdefs, ShipDefs sdefs, const NavDef& nav, u16 ship, IVec2 target, NavScratch& s) {
    if (ship == 0 || ship > w.ships.size()) return;
    Ship& sh = w.ships[ship - 1];
    if (sh.def >= sdefs.size()) return;
    const IVec2 from = posTile(sh.pos);
    std::vector<IVec2> path;
    if (!findWaterPath(w, nav, from, target, s, path)) {
        log::debug("cmd MoveShip {} -> {}/{}: kein Weg", ship, target.x, target.y);
        sh.noPath = true;
        return;
    }
    sh.noPath = false;
    if (path.empty()) { // Ziel = eigenes Tile: anhalten, wo das Schiff steht (Bedienung "Stopp")
        arrive(w, bdefs, sh);
        return;
    }
    // Liegt das Schiff nicht auf der Linie Tile-Mitte -> erster Wegpunkt (Neuplanung quer zur Fahrt), faehrt es zuerst
    // zur Tile-Mitte zurueck (< 0,5 Tile) — die direkte Linie koennte sonst ueber ein Land-Tile fuehren. Auf der Linie
    // (gleiche oder entgegengesetzte Richtung) geht es ohne Ruck direkt weiter.
    const IVec2 c = tileCenterQ(from);
    const IVec2 o = sh.pos - c;
    const IVec2 v = tileCenterQ(path[0]) - c;
    const i64 cross = static_cast<i64>(o.x) * v.y - static_cast<i64>(o.y) * v.x;
    if (cross != 0) path.insert(path.begin(), from);
    sh.path = std::move(path);
    sh.pathIdx = 0;
    sh.target = sh.path.back();
    sh.state = ShipState::Moving;
    sh.dockedAt = 0;
    const IVec2 d = tileCenterQ(sh.path[0]) - sh.pos;
    if (!(d == IVec2{})) sh.targetHeading = dirIndex(d.x, d.y);
}

void updateShips(World& w, BuildingDefs bdefs, ShipDefs sdefs) {
    for (Ship& s : w.ships) {
        if (s.state != ShipState::Moving || s.def >= sdefs.size()) continue;
        const ShipDef& d = sdefs[s.def];
        i64 rest = d.speedQ;
        while (rest > 0 && s.pathIdx < s.path.size()) {
            const IVec2 wp = tileCenterQ(s.path[s.pathIdx]);
            const i64 dx = wp.x - s.pos.x, dy = wp.y - s.pos.y;
            const i64 dist = isqrt(dx * dx + dy * dy);
            if (dist <= rest) {
                s.pos = wp;
                rest -= dist;
                if (++s.pathIdx < s.path.size()) {
                    const IVec2 nd = tileCenterQ(s.path[s.pathIdx]) - s.pos;
                    s.targetHeading = dirIndex(nd.x, nd.y);
                }
            } else {
                s.pos.x += static_cast<i32>(dx * rest / dist);
                s.pos.y += static_cast<i32>(dy * rest / dist);
                rest = 0;
            }
        }
        // Heading schrittweise ueber den kuerzeren Weg drehen
        if (s.heading != s.targetHeading) {
            if (++s.turnAcc >= std::max(1, d.turnTicks)) {
                s.turnAcc = 0;
                const u8 diff = static_cast<u8>((s.targetHeading + 8 - s.heading) % 8);
                s.heading = static_cast<u8>((s.heading + (diff <= 4 ? 1 : 7)) % 8);
            }
        } else {
            s.turnAcc = 0;
        }
        if (s.pathIdx >= s.path.size()) arrive(w, bdefs, s);
    }
}

// --- Laderaum -----------------------------------------------------------------------------------------------

i32 holdSlotsUsable(const ShipDef& d) { return std::clamp<i32>(d.holdSlots, 0, static_cast<i32>(kMaxHoldSlots)); }

i32 holdTotal(const Ship& s, i32 good) {
    i32 n = 0;
    for (const HoldSlot& h : s.hold)
        if (h.good == good) n += h.amount;
    return n;
}

i32 holdFree(const Ship& s, const ShipDef& d, i32 good) {
    i32 n = 0;
    for (i32 k = 0; k < holdSlotsUsable(d); ++k) {
        const HoldSlot& h = s.hold[static_cast<usize>(k)];
        if (h.good == good) n += std::max(0, d.slotCapacity - h.amount);
        else if (h.good < 0 || h.amount == 0) n += d.slotCapacity;
    }
    return n;
}

i32 loadHold(Ship& s, const ShipDef& d, i32 good, i32 amount) {
    if (good < 0 || amount <= 0) return 0;
    i32 left = amount;
    // erst gleiche Slots auffuellen, dann leere belegen
    for (int pass = 0; pass < 2 && left > 0; ++pass)
        for (i32 k = 0; k < holdSlotsUsable(d) && left > 0; ++k) {
            HoldSlot& h = s.hold[static_cast<usize>(k)];
            const bool empty = h.good < 0 || h.amount == 0;
            if (pass == 0 ? h.good != good || empty : !empty) continue;
            h.good = good;
            const i32 take = std::min(left, d.slotCapacity - h.amount);
            if (take <= 0) continue;
            h.amount += take;
            left -= take;
        }
    return amount - left;
}

i32 unloadHold(Ship& s, i32 good, i32 amount) {
    if (good < 0 || amount <= 0) return 0;
    i32 left = amount;
    for (HoldSlot& h : s.hold) {
        if (h.good != good || left <= 0) continue;
        const i32 take = std::min(left, h.amount);
        h.amount -= take;
        left -= take;
        if (h.amount == 0) h.good = -1;
    }
    return amount - left;
}

bool holdHas(const Ship& s, std::span<const GoodAmount> mats) {
    for (const GoodAmount& m : mats)
        if (holdTotal(s, m.first) < m.second) return false;
    return true;
}

u8 dockedIsland(const World& w, BuildingDefs bdefs, const Ship& s) {
    if (s.state != ShipState::Docked || !validPlayer(s.owner)) return 0;
    const Building* pier = w.building(s.dockedAt);
    if (!pier || pier->def >= bdefs.size() || !bdefs[pier->def].pier || pier->island == 0) return 0;
    // Umgeschlagen wird nur am *eigenen* Anleger einer Insel, auf der die Partei ein Kontor hat (M12).
    if (pier->owner != s.owner) return 0;
    return w.city(pier->island, s.owner).kontor ? pier->island : 0;
}

void dockShip(World& w, BuildingDefs bdefs, Ship& s) { arrive(w, bdefs, s); }

// --- Kontor gruenden ----------------------------------------------------------------------------------------

PlaceError canFoundKontor(const World& w, BuildingDefs bdefs, ShipDefs sdefs, const NavDef& nav, u16 ship, IVec2 origin, u8* islandOut,
                          u8 rot) {
    const i32 kontorDef = kontorDefIndex(bdefs);
    if (kontorDef < 0 || ship == 0 || ship > w.ships.size() || w.ships[ship - 1].def >= sdefs.size()) return PlaceError::BadDef;
    const Ship& s = w.ships[ship - 1];
    const BuildingDef& d = bdefs[static_cast<usize>(kontorDef)];
    u8 island = 0;
    if (!validPlayer(s.owner)) return PlaceError::NotOwner;
    const PlaceError err = canPlace(w, bdefs, static_cast<u16>(kontorDef), origin, s.owner, true, &island, rot);
    if (err != PlaceError::None) return err;
    if (islandOut) *islandOut = island;
    // Mehrere Parteien duerfen dieselbe Insel besiedeln — nur ein *zweites eigenes* Kontor ist verboten.
    if (island == 0 || w.city(island, s.owner).kontor != 0) return PlaceError::IslandSettled;
    if (s.state == ShipState::Moving || footprintDistance(posTile(s.pos), {1, 1}, origin, rotFootprint(d.footprint, rot)) > nav.foundRadius)
        return PlaceError::ShipTooFar;
    if (!holdHas(s, d.cost.materials)) return PlaceError::NoMaterials;
    return PlaceError::None;
}

bool foundKontor(World& w, BuildingDefs bdefs, ShipDefs sdefs, const NavDef& nav, u16 ship, IVec2 origin, u8 rot) {
    u8 island = 0;
    const PlaceError err = canFoundKontor(w, bdefs, sdefs, nav, ship, origin, &island, rot);
    if (err != PlaceError::None) {
        log::debug("cmd FoundKontor @ {}/{} abgelehnt: {}", origin.x, origin.y, placeErrorName(err));
        return false;
    }
    const i32 kontorDef = kontorDefIndex(bdefs), pierDef = pierDefIndex(bdefs);
    const BuildingDef& d = bdefs[static_cast<usize>(kontorDef)];
    Ship& s = w.ships[ship - 1];
    for (const GoodAmount& m : d.cost.materials) unloadHold(s, m.first, m.second); // Material verbaut
    w.player(s.owner).money -= d.cost.money;
    const BuildingHandle h = placeBuilding(w, bdefs, static_cast<u16>(kontorDef), origin, island, s.owner, rot);
    BuildingHandle pier = 0;
    if (pierDef >= 0) pier = placePierNextTo(w, bdefs, origin, rotFootprint(d.footprint, rot), island, static_cast<u16>(pierDef), s.owner);
    log::info("Kontor gegruendet auf '{}' bei {}/{} (Handle {}, Anleger {})", w.islands[island - 1].name, origin.x, origin.y, h, pier);
    dockShip(w, bdefs, s); // Docked, wenn der neue Anleger nebenan liegt, sonst Idle
    return true;
}

} // namespace neuland::sim
