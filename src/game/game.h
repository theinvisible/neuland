#pragma once
#include "core/math.h"
#include "data/defs.h"
#include "game/build_mode.h"
#include "gfx/iso.h"
#include "gfx/sprite_batch.h"
#include "gfx/sprite_library.h"
#include "gfx/svg_raster.h"
#include "platform/app.h"
#include "sim/commands.h"
#include "sim/world.h"

#include <memory>
#include <vector>

namespace anno {

struct GameOptions {
    int zoomLevel = gfx::kDefaultZoomLevel;
    bool overview = false; // Kamera auf Kartenmitte statt erster Insel
    bool demo = false;     // Demo-Siedlung per Commands um das Kontor setzen (Sichtpruefung)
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
    void prepareBuildings(const gfx::Frame& f, Vec2 org);
    void queueDemoSettlement();

    GameOptions opts_;
    App* app_ = nullptr;

    data::Defs defs_;
    sim::World world_;
    std::vector<sim::Command> commands_; // gesammelt pro Frame, angewendet am naechsten Tick
    BuildMode buildMode_;

    std::unique_ptr<gfx::ISvgRasterizer> raster_;
    gfx::SpriteLibrary sprites_;
    gfx::SpriteBatch batch_;
    gfx::Camera cam_;
    gfx::SpriteId tileSprite_[6]{}; // Index = sim::Terrain
    gfx::SpriteId cursorSprite_ = gfx::kInvalidSprite;
    std::vector<gfx::SpriteId> buildingSprite_; // Index = Def-Index
    gfx::SpriteId roadArm_[4]{};                // +x, -x, +y, -y

    bool showDebug_ = true;
    bool dragging_ = false;
    Vec2 rmbDownPx_;
    Vec2 mousePx_;
    u32 visibleBuildings_ = 0;
    u32 visibleTiles_ = 0;
    f64 prepareMs_ = 0;
};

} // namespace anno
