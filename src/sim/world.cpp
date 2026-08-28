#include "sim/world.h"

#include "core/hash.h"

namespace anno::sim {

void step(World& w) {
    ++w.tick;
}

u64 terrainHash(const World& w) {
    u64 h = fnv1a(&w.size, sizeof w.size);
    for (const Tile& t : w.tiles) {
        h = fnv1a(&t.terrain, sizeof t.terrain, h);
        h = fnv1a(&t.island, sizeof t.island, h);
    }
    return h;
}

u64 worldHash(const World& w) {
    // Feldweise hashen (kein sizeof(Building) — Padding waere nicht deterministisch initialisiert).
    u64 h = terrainHash(w);
    h = fnv1a(&w.tick, sizeof w.tick, h);
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive) continue;
        const u16 handle = static_cast<u16>(i);
        h = fnv1a(&handle, sizeof handle, h);
        h = fnv1a(&b.def, sizeof b.def, h);
        h = fnv1a(&b.island, sizeof b.island, h);
        h = fnv1a(&b.rot, sizeof b.rot, h);
        h = fnv1a(&b.origin.x, sizeof b.origin.x, h);
        h = fnv1a(&b.origin.y, sizeof b.origin.y, h);
    }
    for (const Island& isl : w.islands) h = fnv1a(&isl.kontor, sizeof isl.kontor, h);
    return h;
}

} // namespace anno::sim
