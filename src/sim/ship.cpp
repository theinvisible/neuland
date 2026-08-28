#include "sim/ship.h"

#include "core/log.h"

#include <algorithm>
#include <cmath>

namespace anno::sim {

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
    case ShipState::Moving: return "Faehrt";
    case ShipState::Docked: return "Liegt am Anleger";
    }
    return "?";
}

u16 pierNear(const World& w, BuildingDefs bdefs, IVec2 tile) {
    for (i32 dy = -1; dy <= 1; ++dy)
        for (i32 dx = -1; dx <= 1; ++dx) {
            const Building* b = w.buildingAt(tile.x + dx, tile.y + dy);
            if (b && b->def < bdefs.size() && bdefs[b->def].pier) return w.at(tile.x + dx, tile.y + dy).building;
        }
    return 0;
}

u16 spawnShip(World& w, ShipDefs defs, u16 def, IVec2 tile, u8 heading) {
    if (def >= defs.size() || !isNavigable(w, tile.x, tile.y) || w.ships.size() >= 0xFFFE) return 0;
    Ship s;
    s.def = def;
    s.state = ShipState::Idle;
    s.pos = tileCenterQ(tile);
    s.heading = s.targetHeading = static_cast<u8>(heading % 8);
    w.ships.push_back(std::move(s));
    return static_cast<u16>(w.ships.size());
}

u16 placeStartShip(World& w, BuildingDefs bdefs, ShipDefs sdefs, u16 def, u8 island) {
    if (island == 0 || island > w.islands.size()) return 0;
    const Building* kontor = w.building(w.islands[island - 1].kontor);
    if (!kontor || kontor->def >= bdefs.size()) return 0;
    const IVec2 kfp = bdefs[kontor->def].footprint;
    const IVec2 kc{kontor->origin.x * 2 + kfp.x, kontor->origin.y * 2 + kfp.y}; // Kontor-Mitte, verdoppelt (Integer)

    // Anleger der Insel (erster lebender Pier-Handle)
    u16 pier = 0;
    for (usize i = 1; i < w.buildings.size() && !pier; ++i) {
        const Building& b = w.buildings[i];
        if (b.alive && b.island == island && b.def < bdefs.size() && bdefs[b.def].pier) pier = static_cast<u16>(i);
    }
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
    const u16 h = spawnShip(w, sdefs, def, tile, heading);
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

} // namespace anno::sim
