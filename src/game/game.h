#pragma once
#include "core/math.h"
#include "data/defs.h"
#include "gfx/iso.h"
#include "gfx/sprite_batch.h"
#include "gfx/sprite_library.h"
#include "gfx/svg_raster.h"
#include "platform/app.h"
#include "sim/world.h"

#include <memory>

namespace anno {

struct GameOptions {
    int zoomLevel = gfx::kDefaultZoomLevel;
    bool overview = false; // Kamera auf Kartenmitte statt erster Insel
};

class Game final : public IGame {
public:
    explicit Game(const GameOptions& opts = {}) : opts_(opts) {}

    bool init(App& app) override;
    void shutdown() override;
    void tick(f64 dt) override;
    void frame(f64 dt, f32 alpha) override;
    void prepare(gfx::Frame& f) override;
    void render(gfx::Frame& f) override;
    void gui() override;
    void event(const SDL_Event& e) override;

private:
    Vec2 mouseToPixels(f32 x, f32 y) const;
    IVec2 hoveredTile() const; // (-1,-1) wenn ausserhalb der Karte
    void drawRenderPanel();
    void drawIslandPanel();

    GameOptions opts_;
    App* app_ = nullptr;

    data::Defs defs_;
    sim::World world_;

    std::unique_ptr<gfx::ISvgRasterizer> raster_;
    gfx::SpriteLibrary sprites_;
    gfx::SpriteBatch batch_;
    gfx::Camera cam_;
    gfx::SpriteId tileSprite_[6]{}; // Index = sim::Terrain
    gfx::SpriteId cursorSprite_ = gfx::kInvalidSprite;

    bool showDebug_ = true;
    bool dragging_ = false;
    Vec2 mousePx_;
    u32 visibleTiles_ = 0;
    f64 prepareMs_ = 0;
};

} // namespace anno
