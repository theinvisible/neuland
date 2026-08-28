#include "sim/commands.h"

#include "core/log.h"
#include "sim/economy.h"
#include "sim/logistics.h"
#include "sim/population.h"
#include "sim/production.h"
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
        if (c.tier >= kMaxTiers) return;
        w.taxRate[c.tier] = static_cast<u8>(std::min<int>(c.percent, 200));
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

    void operator()(const MoveShip& c) const { orderMove(w, defs, sd.ships, sd.navDef(), c.ship, c.target, nav); }

    void operator()(const Transfer& c) const {
        if (c.ship == 0 || c.ship > w.ships.size() || c.good < 0 || c.good >= static_cast<i32>(kMaxGoods) || c.amount == 0) return;
        Ship& s = w.ships[c.ship - 1];
        if (s.def >= sd.ships.size()) return;
        const ShipDef& d = sd.ships[s.def];
        const u8 island = dockedIsland(w, defs, s);
        if (island == 0) {
            log::debug("cmd Transfer Schiff {}: nicht an einem Kontor-Anleger", c.ship);
            return;
        }
        i32& stock = w.islands[island - 1].stock[static_cast<usize>(c.good)];
        if (c.amount > 0) {
            const i32 n = std::min({c.amount, stock, holdFree(s, d, c.good)});
            if (n <= 0) return;
            stock -= loadHold(s, d, c.good, n);
        } else {
            const i32 room = std::max(0, islandCapacity(w, defs, island) - stock);
            const i32 n = std::min({-c.amount, holdTotal(s, c.good), room});
            if (n <= 0) return;
            stock += unloadHold(s, c.good, n);
        }
    }

    void operator()(const FoundKontor& c) const { foundKontor(w, defs, sd.ships, sd.navDef(), c.ship, c.origin); }
};

} // namespace

void applyCommands(World& w, const SimDefs& defs, std::span<const Command> cmds) {
    static thread_local NavScratch nav; // nur Arbeitsspeicher
    const Applier apply{w, defs, defs.buildings, nav};
    for (const Command& c : cmds) std::visit(apply, c);
}

void applyCommands(World& w, BuildingDefs defs, std::span<const Command> cmds) { applyCommands(w, SimDefs{defs, nullptr}, cmds); }

// Tick-Reihenfolge: Commands -> Produktion -> Karren/Einwohner (Logistik) -> Bevoelkerung -> Wirtschaft -> Schiffe -> tick++
void step(World& w, const SimDefs& defs, std::span<const Command> cmds) {
    static thread_local ProduceScratch scratch; // nur Arbeitsspeicher, kein Sim-Zustand
    applyCommands(w, defs, cmds);
    produce(w, defs.buildings, scratch);
    runCarts(w, defs, scratch);
    updatePopulation(w, defs, scratch);
    updateEconomy(w, defs);
    updateShips(w, defs.buildings, defs.ships);
    ++w.tick;
}

void step(World& w, BuildingDefs defs, std::span<const Command> cmds) { step(w, SimDefs{defs, nullptr}, cmds); }

} // namespace anno::sim
