#pragma once
#include "core/math.h"
#include "data/defs.h"
#include "game/build_mode.h"
#include "game/carts.h"
#include "game/ships.h"
#include "gfx/iso.h"
#include "gfx/sprite_batch.h"
#include "gfx/sprite_library.h"
#include "gfx/svg_raster.h"
#include "platform/app.h"
#include "sim/commands.h"
#include "sim/roads.h"
#include "sim/scenario.h"
#include "sim/world.h"

#include <memory>
#include <vector>

namespace anno {

struct GameOptions {
    int zoomLevel = gfx::kDefaultZoomLevel;
    bool overview = false; // Kamera auf Kartenmitte statt erster Insel
    bool demo = false;     // Demo-Siedlung per Commands um das Kontor setzen (Sichtpruefung)
    int skipTicks = 0;     // so viele Sim-Ticks beim Start vorspulen (Sichtpruefung spaeter Zustaende, z.B. --demo --skip 2000)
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
    // Auswahl: lebendes Gebaeude zu selected_ (Handle-Reuse nach Abriss wird ueber origin erkannt), sonst nullptr + reset.
    const sim::Building* selectedBuilding();
    void selectTile(IVec2 t);
    void buildOverlayMask(); // overlay_ pro Frame aus Auswahl + Baumodus
    void orderShip(IVec2 target); // MoveShip fuer das ausgewaehlte Schiff einreihen
    void selectNextShip();        // Tab: naechstes Schiff waehlen + Kamera zentrieren
    void focusNextIsland();       // N: Kamera auf das Kontor der naechsten besiedelten Insel

    GameOptions opts_;
    App* app_ = nullptr;

    data::Defs defs_;
    sim::World world_;
    std::vector<sim::Command> commands_; // gesammelt pro Frame, angewendet am naechsten Tick
    sim::Scenario demo_;                 // --demo: Szenario inkl. Zeitleiste (Schiff 1), pro Tick abgefragt
    bool demoActive_ = false;
    u8 stockIsland_ = 1;                 // im Lager-Panel gezeigte Insel (folgt der Auswahl)
    BuildMode buildMode_;
    CartRenderer carts_;
    ShipRenderer ships_;
    ShipRenderer::Sprites shipSprites_;
    u16 selectedShip_ = 0; // ausgewaehltes Schiff (Nr. + 1), exklusiv zu selected_

    std::unique_ptr<gfx::ISvgRasterizer> raster_;
    gfx::SpriteLibrary sprites_;
    gfx::SpriteBatch batch_;
    gfx::Camera cam_;
    gfx::SpriteId tileSprite_[6]{}; // Index = sim::Terrain
    gfx::SpriteId cursorSprite_ = gfx::kInvalidSprite;
    std::vector<gfx::SpriteId> buildingSprite_; // Index = Def-Index
    gfx::SpriteId roadArm_[4]{};                // +x, -x, +y, -y
    gfx::SpriteId iconWarn_ = gfx::kInvalidSprite;  // ui/status_warn (Rohstoff fehlt, Lager voll)
    gfx::SpriteId iconError_ = gfx::kInvalidSprite; // ui/status_error (nicht verbunden, kein Rohstoff)
    gfx::SpriteId cartSprite_ = gfx::kInvalidSprite;
    gfx::SpriteId walkerSprite_ = gfx::kInvalidSprite;  // units/walker (Einwohner)
    std::vector<gfx::SpriteId> tierSprite_;            // Index = Bevoelkerungsstufe (Wohnhaus-Sprite je Stufe)
    gfx::SpriteId overlaySprite_ = gfx::kInvalidSprite; // ui/tile_overlay (Radius-Flaechen)

    std::vector<u8> overlay_; // pro Tile: Overlay-Bits (game.cpp kOv*), pro Frame neu
    sim::RoadScratch roads_;  // Strassen-Erreichbarkeit / aktive Hubs fuer das Overlay (pro Frame neu)
    u16 selected_ = 0;        // ausgewaehltes Gebaeude (Handle), 0 = nichts
    IVec2 selectedOrigin_{};

    f32 tickAlpha_ = 0.f; // Anteil des laufenden Sim-Ticks (aus App::frame), fuer die Karren-Interpolation

    bool showDebug_ = true;
    bool dragging_ = false;
    Vec2 rmbDownPx_;
    Vec2 mousePx_;
    u32 visibleBuildings_ = 0;
    u32 visibleTiles_ = 0;
    f64 prepareMs_ = 0;
};

} // namespace anno
