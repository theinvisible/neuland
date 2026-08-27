#pragma once
#include "core/types.h"

// Simulation. Darf nichts aus platform/, gfx/, ui/ oder SDL includen — laeuft headless in Tests.
namespace anno::sim {

constexpr f64 kTickSeconds = 0.1; // 10 Hz fixed tick

struct World {
    u64 tick = 0;
};

// Ein Simulationsschritt.
void step(World& w);

} // namespace anno::sim
