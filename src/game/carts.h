#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/iso.h"
#include "gfx/sprite_batch.h"
#include "gfx/sprite_library.h"
#include "sim/buildings.h"
#include "sim/world.h"

#include <vector>

namespace anno {

// Zeichnet die Sim-Karren (sim::World::carts): Position = Bogenlaenge entlang Home-Mitte -> Strassen-Mitten ->
// Ziel-Mitte, skaliert mit progress/total (Rueckweg umgekehrt). Kein eigener Zustand — die Sim bestimmt alles.
// `alpha` (0..1, Anteil des laufenden 10-Hz-Ticks) schiebt den Fortschritt um alpha*cartSpeed vor, damit die
// Bewegung bei hoher Framerate glatt statt in 10-Hz-Spruengen erscheint (am Wegende geclampt).
class CartRenderer {
public:
    // `sprite` = Karren (Hubs/Verarbeiter), `walker` = Einwohner (Karren von Wohnhaeusern; Fallback: sprite).
    // `visible` = sichtbarer Kachelbereich in *Welt*-Tiles; alles ausserhalb wird vor der Positionsrechnung verworfen.
    // `view` = Kartendrehung (Devlog 034): Positionen werden erst fuer Projektion und Tiefe in View-Tiles gedreht.
    void draw(gfx::SpriteBatch& batch, gfx::SpriteLibrary& lib, gfx::SpriteId sprite, gfx::SpriteId walker, const gfx::Camera& cam,
              Vec2 org, gfx::ViewRot view, const sim::World& w, sim::BuildingDefs defs, f32 alpha, IRect visible) const;

    // Tile-Position eines Karrens (fuer Tests/Panel), false wenn er nicht unterwegs ist.
    static bool position(const sim::World& w, sim::BuildingDefs defs, const sim::Cart& c, f32 alpha, Vec2& out);
};

} // namespace anno
