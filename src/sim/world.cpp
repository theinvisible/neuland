#include "sim/world.h"

namespace anno::sim {

void step(World& w) {
    ++w.tick;
}

} // namespace anno::sim
