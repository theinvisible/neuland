#include "sim/snapshot.h"

#include "sim/economy.h"
#include "sim/production.h"

namespace neuland::sim {

void publish(const World& w, const SimDefs& d, u8 viewPlayer, RoadScratch& scratch, Snapshot& out) {
    out.world = w; // Zuweisung statt Neuanlage: die Vektoren behalten ihre Kapazitaet
    out.viewPlayer = viewPlayer;

    // Strassen-Erreichbarkeit einmal — ohne sie rechnet jeder canPlace/islandCapacity seinen eigenen BFS.
    // Gelesen wird die *Kopie*: sonst zeigten Handles aus hubActive auf eine andere buildings-Liste.
    roadReach(out.world, d.buildings, scratch);
    out.hubActive = scratch.hubActive;

    tierStats(out.world, d, out.tiers, 0, viewPlayer);
    out.taxH = taxPerMinuteH(out.world, d, viewPlayer);
    out.upkeepH = upkeepPerMinuteH(out.world, d.buildings, viewPlayer);

    // Lagerkapazitaet je Insel: Summe `storage` aller aktiven eigenen Hubs — Regel wie in produce().
    out.capacity.assign(out.world.islands.size() + 1, 0);
    for (const Island& isl : out.world.islands)
        if (isl.id < out.capacity.size())
            out.capacity[isl.id] = islandCapacity(out.world, d.buildings, isl.id, viewPlayer, out.hubActive);
}

} // namespace neuland::sim
