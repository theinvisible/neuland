#include "sim/commands.h"

#include "core/log.h"
#include "sim/logistics.h"
#include "sim/production.h"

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

// Tick-Reihenfolge: Commands -> Produktion -> Karren (Logistik) -> (M5: Verbrauch/Bevoelkerung) -> (M6: Schiffe) -> tick++
void step(World& w, BuildingDefs defs, std::span<const Command> cmds) {
    static thread_local ProduceScratch scratch; // nur Arbeitsspeicher, kein Sim-Zustand
    applyCommands(w, defs, cmds);
    produce(w, defs, scratch);
    runCarts(w, defs, scratch);
    ++w.tick;
}

} // namespace anno::sim
