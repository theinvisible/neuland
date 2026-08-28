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

} // namespace anno::sim
