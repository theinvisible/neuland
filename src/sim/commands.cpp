#include "sim/commands.h"

#include "core/log.h"
#include "sim/economy.h"
#include "sim/logistics.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/route.h"
#include "sim/ship.h"

#include <algorithm>

namespace anno::sim {

namespace {

struct Applier {
    World& w;
    const SimDefs& sd;
    BuildingDefs defs;
    NavScratch& nav;

    void operator()(const PlaceBuilding& c) const {
        u8 island = 0;
        const PlaceError err = canPlace(w, defs, c.def, c.origin, false, &island);
        if (err != PlaceError::None) {
            log::debug("cmd PlaceBuilding {} @ {}/{} abgelehnt: {}", c.def, c.origin.x, c.origin.y, placeErrorName(err));
            return;
        }
        placeBuilding(w, defs, c.def, c.origin, island);
        payCost(w, defs[c.def], island);
    }

    void operator()(const SetTax& c) const {
        if (c.tier >= kMaxTiers || c.island == 0 || c.island > w.islands.size()) return;
        w.islands[c.island - 1].taxRate[c.tier] = static_cast<u8>(std::min<int>(c.percent, 200));
    }

    void operator()(const Demolish& c) const {
        if (!w.inBounds(c.tile.x, c.tile.y)) return;
        const u16 h = w.at(c.tile.x, c.tile.y).building;
        if (h == 0) return;
        if (!demolish(w, defs, h)) log::debug("cmd Demolish @ {}/{} abgelehnt", c.tile.x, c.tile.y);
    }

    void operator()(const PlantForest& c) const {
        const PlaceError err = canPlantForest(w, defs, c.tile);
        if (err != PlaceError::None) {
            log::debug("cmd PlantForest @ {}/{} abgelehnt: {}", c.tile.x, c.tile.y, placeErrorName(err));
            return;
        }
        w.at(c.tile.x, c.tile.y).terrain = Terrain::Forest; // Effizienz der Holzfaeller folgt im selben Tick (produce)
    }

    void operator()(const MoveShip& c) const {
        if (c.ship != 0 && c.ship <= w.ships.size()) w.ships[c.ship - 1].route.active = false; // manueller Befehl stoppt die Route
        orderMove(w, defs, sd.ships, sd.navDef(), c.ship, c.target, nav);
    }

    void operator()(const Transfer& c) const {
        if (c.ship == 0 || c.ship > w.ships.size() || c.good < 0 || c.good >= static_cast<i32>(kMaxGoods) || c.amount == 0) return;
        Ship& s = w.ships[c.ship - 1];
        if (s.def >= sd.ships.size()) return;
        const u8 island = dockedIsland(w, defs, s);
        if (island == 0) {
            log::debug("cmd Transfer Schiff {}: nicht an einem Kontor-Anleger", c.ship);
            return;
        }
        transferAtDock(w, defs, sd.ships[s.def], s, island, c.good, c.amount);
    }

    void operator()(const FoundKontor& c) const {
        if (c.ship != 0 && c.ship <= w.ships.size()) w.ships[c.ship - 1].route.active = false;
        foundKontor(w, defs, sd.ships, sd.navDef(), c.ship, c.origin);
    }

    void operator()(const SetRoute& c) const {
        const char* why = nullptr;
        if (!validateRoute(w, sd, c.ship, c.route, &why)) {
            log::debug("cmd SetRoute Schiff {} abgelehnt: {}", c.ship, why ? why : "?");
            return;
        }
        Ship& s = w.ships[c.ship - 1];
        s.route = c.route;
        s.route.timer = 0;
        s.route.next = dockedIsland(w, defs, s) == c.route.stops[1].island ? 1 : 0; // liegt es schon an Stop 2, dort beginnen
    }

    void operator()(const ClearRoute& c) const {
        if (c.ship == 0 || c.ship > w.ships.size()) return;
        w.ships[c.ship - 1].route = TradeRoute{};
    }
};

} // namespace

void applyCommands(World& w, const SimDefs& defs, std::span<const Command> cmds) {
    static thread_local NavScratch nav; // nur Arbeitsspeicher
    const Applier apply{w, defs, defs.buildings, nav};
    for (const Command& c : cmds) std::visit(apply, c);
}

void applyCommands(World& w, BuildingDefs defs, std::span<const Command> cmds) { applyCommands(w, SimDefs{defs, nullptr}, cmds); }

// Tick-Reihenfolge: Commands -> Produktion -> Karren/Einwohner (Logistik) -> Bevoelkerung -> Wirtschaft -> Schiffe -> Routen -> tick++
void step(World& w, const SimDefs& defs, std::span<const Command> cmds) {
    static thread_local ProduceScratch scratch; // nur Arbeitsspeicher, kein Sim-Zustand
    static thread_local NavScratch routeNav;
    applyCommands(w, defs, cmds);
    produce(w, defs.buildings, scratch);
    runCarts(w, defs, scratch);
    updatePopulation(w, defs, scratch);
    updateEconomy(w, defs);
    updateShips(w, defs.buildings, defs.ships);
    updateRoutes(w, defs, routeNav);
    ++w.tick;
}

void step(World& w, BuildingDefs defs, std::span<const Command> cmds) { step(w, SimDefs{defs, nullptr}, cmds); }

} // namespace anno::sim
