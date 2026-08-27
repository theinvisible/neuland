#include "game/game.h"

#include "core/log.h"
#include "ui/debug_panels.h"

#include <SDL3/SDL.h>

namespace anno {

bool Game::init(App& app) {
    app_ = &app;
    log::info("Game init");
    return true;
}

void Game::shutdown() {
    log::info("Game shutdown after {} ticks", world_.tick);
}

void Game::tick(f64 /*dt*/) {
    sim::step(world_);
}

void Game::frame(f64 /*dt*/, f32 /*alpha*/) {}

void Game::render(gfx::Frame& /*f*/) {
    // M1: Sprite-Batch hier
}

void Game::gui() {
    if (showDebug_) ui::drawDebugOverlay(*app_, world_);
}

void Game::event(const SDL_Event& e) {
    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
        switch (e.key.key) {
        case SDLK_F1: showDebug_ = !showDebug_; break;
        case SDLK_ESCAPE: app_->requestQuit(); break;
        default: break;
        }
    }
}

} // namespace anno
