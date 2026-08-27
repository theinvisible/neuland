#pragma once

namespace anno {
class App;
namespace sim { struct World; }

namespace ui {

// F1-Overlay: FPS, Frametime-Graph, GPU-Backend, DPI, Sim-Ticks.
void drawDebugOverlay(const App& app, const sim::World& world);

} // namespace ui
} // namespace anno
