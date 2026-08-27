#pragma once
#include "platform/app.h"
#include "sim/world.h"

namespace anno {

class Game final : public IGame {
public:
    bool init(App& app) override;
    void shutdown() override;
    void tick(f64 dt) override;
    void frame(f64 dt, f32 alpha) override;
    void render(gfx::Frame& f) override;
    void gui() override;
    void event(const SDL_Event& e) override;

private:
    App* app_ = nullptr;
    sim::World world_;
    bool showDebug_ = true;
};

} // namespace anno
