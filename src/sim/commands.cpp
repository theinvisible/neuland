#include "sim/commands.h"

#include "core/log.h"
#include "sim/economy.h"
#include "sim/logistics.h"
#include "sim/population.h"
#include "sim/production.h"

#include <algorithm>

namespace anno::sim {

namespace {

struct Applier {
    World& w;
    BuildingDefs defs;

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
};

} // namespace

void applyCommands(World& w, BuildingDefs defs, std::span<const Command> cmds) {
    const Applier apply{w, defs};
    for (const Command& c : cmds) std::visit(apply, c);
}

// Tick-Reihenfolge: Commands -> Produktion -> Karren/Einwohner (Logistik) -> Bevoelkerung -> Wirtschaft -> (M6: Schiffe) -> tick++
void step(World& w, const SimDefs& defs, std::span<const Command> cmds) {
    static thread_local ProduceScratch scratch; // nur Arbeitsspeicher, kein Sim-Zustand
    applyCommands(w, defs.buildings, cmds);
    produce(w, defs.buildings, scratch);
    runCarts(w, defs, scratch);
    updatePopulation(w, defs, scratch);
    updateEconomy(w, defs);
    ++w.tick;
}

void step(World& w, BuildingDefs defs, std::span<const Command> cmds) { step(w, SimDefs{defs, nullptr}, cmds); }

} // namespace anno::sim
