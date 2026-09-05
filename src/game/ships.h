#pragma once
#include "core/math.h"
#include "gfx/iso.h"
#include "gfx/sprite_batch.h"
#include "gfx/sprite_library.h"
#include "sim/ship.h"
#include "sim/world.h"

#include <array>

namespace anno {

// Zeichnet die Schiffe (World::ships): Sprite je Heading (units/<sprite>_0..7), Position zwischen zwei Ticks in Richtung
// des naechsten Wegpunkts weitergeschoben (alpha * speedQ, gekappt auf die Restdistanz — Muster CartRenderer),
// Zielmarker auf dem Ziel-Tile, Auswahlmarkierung unter dem gewaehlten Schiff. Seit M20 traegt jedes Schiff einen
// Wimpel in der Parteifarbe (ui/party_colors.h) und die Auswahl leuchtet in derselben Farbe — mehrere Parteien
// haben Schiffe, und Fog-of-War gibt es nicht. Kein Sim-Zustand.
class ShipRenderer {
public:
    struct Sprites {
        std::array<gfx::SpriteId, 8> heading{}; // Index = Ship::heading
        gfx::SpriteId marker = gfx::kInvalidSprite;   // ui/move_marker
        gfx::SpriteId select = gfx::kInvalidSprite;   // ui/tile_overlay
        gfx::SpriteId pennant = gfx::kInvalidSprite;  // ui/pennant — Wimpel in Parteifarbe ueber dem Mast (M20)
    };

    // Interpolierte Tile-Position (kontinuierlich) eines Schiffs.
    static Vec2 position(const sim::Ship& s, sim::ShipDefs defs, f32 alpha);

    // `view` = Kartendrehung (Devlog 034): Position/Tiefe in View-Tiles, Sprite-Index ueber ViewRot::heading8 —
    // Ship::heading selbst ist Sim-Zustand und bleibt unangetastet.
    void draw(gfx::SpriteBatch& batch, gfx::SpriteLibrary& lib, const Sprites& sp, const gfx::Camera& cam, Vec2 org, gfx::ViewRot view,
              const sim::World& w, sim::ShipDefs defs, f32 alpha, u16 selected) const;

    // Schiff unter dem Bildschirm-Pixel (Sprite-Rechteck um den Fuss), 0 = keins. Bei Ueberlappung das zuletzt gezeichnete.
    u16 hit(gfx::SpriteLibrary& lib, const Sprites& sp, const gfx::Camera& cam, Vec2 org, gfx::ViewRot view, const sim::World& w,
            sim::ShipDefs defs, f32 alpha, Vec2 screenPx) const;

private:
    static Rect spriteRect(const gfx::SpriteRegion& r, const gfx::Camera& cam, Vec2 org, Vec2 pos);
};

} // namespace anno
